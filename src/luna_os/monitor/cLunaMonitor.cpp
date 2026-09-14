/* SPDX-License-Identifier: Apache-2.0 */
#include "cLunaMonitor.hpp"

#include <algorithm>

namespace nsLunaPLC::nsMonitor
{
namespace
{
constexpr uint8_t magic0 = 0xA5U;
constexpr uint8_t magic1 = 0x5AU;

uint16_t updateCrc(uint16_t crc, uint8_t byte) noexcept
{
    crc ^= static_cast<uint16_t>(byte) << 8U;
    for (uint8_t bit = 0U; bit < 8U; ++bit)
        crc = (crc & 0x8000U) != 0U
            ? static_cast<uint16_t>((crc << 1U) ^ 0x1021U)
            : static_cast<uint16_t>(crc << 1U);
    return crc;
}

void putLe16(uint8_t* destination, uint16_t value) noexcept
{
    destination[0] = static_cast<uint8_t>(value);
    destination[1] = static_cast<uint8_t>(value >> 8U);
}
}

bool cLunaMonitorManager::configure(
    nsCommunicationBuffer::vUARTByteChannel& channel,
    const sLunaMonitorConfig& config) noexcept
{
    if (channel_ != nullptr || !channel.isBooked() || config.service_capacity == 0U ||
        config.service_capacity > service_capacity_limit || config.maximum_payload == 0U ||
        config.maximum_payload > payload_capacity || config.rx_bytes_per_tick == 0U ||
        config.rx_capacity == 0U || config.rx_pause_threshold == 0U ||
        config.rx_pause_threshold >= config.rx_capacity ||
        config.inter_byte_timeout_ms == 0U || config.client_timeout_ms == 0U)
    { return false; }
    channel_ = &channel;
    config_ = config;
    resetParser();
    return true;
}

ecLunaMonitorRegistrationResult cLunaMonitorManager::registerService(
    vLunaMonitorService& service) noexcept
{
    if (sealed_) { return ecLunaMonitorRegistrationResult::sealed; }
    if (channel_ == nullptr || service.processId() == ecLunaMonitorProcessId::invalid)
    { return ecLunaMonitorRegistrationResult::invalid; }
    if (findService(service.processId()) != nullptr)
    { return ecLunaMonitorRegistrationResult::duplicate; }
    if (service_count_ >= config_.service_capacity)
    { return ecLunaMonitorRegistrationResult::capacity_exhausted; }
    services_[service_count_++].service = &service;
    return ecLunaMonitorRegistrationResult::ok;
}

bool cLunaMonitorManager::seal() noexcept
{
    if (channel_ == nullptr || sealed_) { return false; }
    if (peer_ != nullptr) {
        for (std::size_t i = 0; i < service_count_; ++i) {
            if (services_[i].service->processId() != ecLunaMonitorProcessId::core &&
                peer_->registerService(*services_[i].service) != ecLunaMonitorRegistrationResult::ok)
                return false;
        }
        if (!peer_->seal()) return false;
    }
    sealed_ = true;
    return true;
}

bool cLunaMonitorManager::linkPeer(cLunaMonitorManager& peer) noexcept
{
    if (sealed_ || peer.sealed_ || peer_ || primary_ || &peer == this ||
        !configured() || !peer.configured()) return false;
    peer_ = &peer;
    peer.primary_ = this;
    // Preserve the original aggregate 32-byte FastRun RX budget.
    config_.rx_bytes_per_tick = 16;
    peer.config_.rx_bytes_per_tick = 16;
    return true;
}

cLunaMonitorManager* cLunaMonitorManager::leaseOwner() const noexcept
{
    if (!primary_ && !peer_) return const_cast<cLunaMonitorManager*>(this);
    const auto* root = primary_ ? primary_ : this;
    auto* owner = root->owner_.load(std::memory_order_acquire);
    if (owner && owner->host_active_.load(std::memory_order_acquire) &&
        static_cast<uint32_t>(runtime_ms_.load(std::memory_order_acquire) -
          owner->last_host_heartbeat_ms_.load(std::memory_order_acquire)) <= config_.client_timeout_ms)
        return owner;
    return nullptr;
}

bool cLunaMonitorManager::isBusy() const noexcept
{ auto* owner = leaseOwner(); return owner && owner != this; }

void cLunaMonitorManager::process1kHz(uint64_t authoritative_now_ms) noexcept
{
    const uint32_t now_ms = static_cast<uint32_t>(authoritative_now_ms);
    runtime_ms_.store(now_ms, std::memory_order_release);
    if (peer_ != nullptr) peer_->process1kHz(authoritative_now_ms);
    if (channel_ == nullptr || !sealed_) { return; }
    if (parser_state_ != ecParserState::magic0 &&
        static_cast<uint32_t>(now_ms - candidate_last_byte_ms_) >
            config_.inter_byte_timeout_ms)
    {
        parser_timeouts_.fetch_add(1U, std::memory_order_relaxed);
        resetParser();
    }
    for (std::size_t count = 0U; count < config_.rx_bytes_per_tick; ++count)
    {
        uint8_t byte = 0U;
        if (!channel_->readByte(byte)) { break; }
        rx_bytes_.fetch_add(1U, std::memory_order_relaxed);
        candidate_last_byte_ms_ = now_ms;
        if (consumeByte(byte)) { break; }
    }
    if (host_active_.load(std::memory_order_acquire) &&
        static_cast<uint32_t>(now_ms -
            last_host_heartbeat_ms_.load(std::memory_order_acquire)) >
            config_.client_timeout_ms)
    {
        host_active_.store(false, std::memory_order_release);
        active_process_.store(
            static_cast<uint8_t>(ecLunaMonitorProcessId::invalid),
            std::memory_order_release);
    }
}

bool cLunaMonitorManager::consumeByte(uint8_t byte) noexcept
{
    switch (parser_state_)
    {
        case ecParserState::magic0:
            if (byte == magic0) { parser_state_ = ecParserState::magic1; }
            return false;
        case ecParserState::magic1:
            if (byte == magic1)
            {
                parser_state_ = ecParserState::header;
                header_size_ = 0U;
            }
            else if (byte != magic0) { parser_state_ = ecParserState::magic0; }
            return false;
        case ecParserState::header:
            calculated_crc_ = updateCrc(calculated_crc_, byte);
            header_[header_size_++] = byte;
            if (header_size_ != header_.size()) { return false; }
            payload_size_ = static_cast<std::size_t>(header_[4]) |
                (static_cast<std::size_t>(header_[5]) << 8U);
            payload_received_ = 0U;
            if (payload_size_ > config_.maximum_payload)
            {
                oversize_frames_.fetch_add(1U, std::memory_order_relaxed);
                resetParser();
                return true;
            }
            parser_state_ = payload_size_ == 0U
                ? ecParserState::crc0 : ecParserState::payload;
            return false;
        case ecParserState::payload:
            calculated_crc_ = updateCrc(calculated_crc_, byte);
            payload_[payload_received_++] = byte;
            if (payload_received_ == payload_size_) { parser_state_ = ecParserState::crc0; }
            return false;
        case ecParserState::crc0:
            received_crc_ = byte;
            parser_state_ = ecParserState::crc1;
            return false;
        case ecParserState::crc1:
            received_crc_ |= static_cast<uint16_t>(byte) << 8U;
            finishCandidate();
            resetParser();
            return true;
    }
    resetParser();
    return true;
}

void cLunaMonitorManager::resetParser() noexcept
{
    parser_state_ = ecParserState::magic0;
    header_size_ = 0U;
    payload_size_ = 0U;
    payload_received_ = 0U;
    received_crc_ = 0U;
    calculated_crc_ = 0xFFFFU;
}

void cLunaMonitorManager::finishCandidate() noexcept
{
    if (calculated_crc_ != received_crc_)
    {
        crc_errors_.fetch_add(1U, std::memory_order_relaxed);
        return;
    }
    const auto process_id = static_cast<ecLunaMonitorProcessId>(header_[0]);
    sServiceSlot* const slot = findService(process_id);
    if (slot == nullptr)
    {
        unknown_process_.fetch_add(1U, std::memory_order_relaxed);
        return;
    }
    // An unowned endpoint can only send heartbeats until it acquires the lease.
    if ((primary_ || peer_) && leaseOwner() != this &&
        !(process_id == ecLunaMonitorProcessId::core && header_[1] == 0x08U)) {
#if defined(CONFIG_LUNA_MONITOR_CONCURRENT)
        if (slot->service->capabilities().bits & 2U) return;
#else
        return;
#endif
    }
    const sLunaMonitorPacketView packet{
        process_id, header_[1],
        static_cast<uint16_t>(header_[2] | (static_cast<uint16_t>(header_[3]) << 8U)),
        host_session_id_.load(std::memory_order_acquire),
        {payload_.data(), payload_size_},
    };
    const uint32_t before = config_.timing_counter == nullptr ? 0U : config_.timing_counter();
    slot->service->handlePacket(packet);
    if (config_.timing_counter != nullptr)
    {
        const uint32_t elapsed = config_.timing_counter() - before;
        if (elapsed > slot->maximum_dispatch_cycles)
        {
            slot->maximum_dispatch_cycles = elapsed;
            slot->maximum_dispatch_sub_id = packet.sub_id;
        }
    }
    ++slot->received_frames;
    accepted_frames_.fetch_add(1U, std::memory_order_relaxed);
}

cLunaMonitorManager::sServiceSlot* cLunaMonitorManager::findService(
    ecLunaMonitorProcessId process_id) noexcept
{
    for (std::size_t index = 0U; index < service_count_; ++index)
    { if (services_[index].service->processId() == process_id) { return &services_[index]; } }
    return nullptr;
}

const cLunaMonitorManager::sServiceSlot* cLunaMonitorManager::findService(
    ecLunaMonitorProcessId process_id) const noexcept
{
    for (std::size_t index = 0U; index < service_count_; ++index)
    { if (services_[index].service->processId() == process_id) { return &services_[index]; } }
    return nullptr;
}

ecLunaMonitorTxResult cLunaMonitorManager::tryPublish(
    ecLunaMonitorProcessId process_id, uint8_t sub_id,
    sLunaMonitorPayloadView payload) noexcept
{
    if (peer_ && process_id != ecLunaMonitorProcessId::core) {
#if defined(CONFIG_LUNA_MONITOR_CONCURRENT)
        (void)peer_->publish(process_id, sub_id, payload, false);
#else
        if (leaseOwner() == peer_) return peer_->publish(process_id, sub_id, payload, false);
#endif
    }
    return publish(process_id, sub_id, payload, false);
}

ecLunaMonitorTxResult cLunaMonitorManager::tryPublishControl(
    uint8_t sub_id, sLunaMonitorPayloadView payload) noexcept
{ return publish(ecLunaMonitorProcessId::core, sub_id, payload, true); }

ecLunaMonitorTxResult cLunaMonitorManager::publish(
    ecLunaMonitorProcessId process_id, uint8_t sub_id,
    sLunaMonitorPayloadView payload, bool use_control_reserve) noexcept
{
    if (channel_ == nullptr || !sealed_) { return ecLunaMonitorTxResult::not_ready; }
    if (process_id == ecLunaMonitorProcessId::invalid ||
        (payload.data == nullptr && payload.size != 0U) ||
        payload.size > config_.maximum_payload || findService(process_id) == nullptr)
    {
        tx_invalid_.fetch_add(1U, std::memory_order_relaxed);
        return ecLunaMonitorTxResult::invalid;
    }
    if (tx_gate_.test_and_set(std::memory_order_acquire))
    {
        tx_busy_.fetch_add(1U, std::memory_order_relaxed);
        return ecLunaMonitorTxResult::busy;
    }
    const std::size_t frame_size = payload.size + 10U;
    const std::size_t required = frame_size +
        (use_control_reserve ? 0U : config_.control_tx_reserve);
    if (channel_->txAvailable() < required)
    {
        tx_gate_.clear(std::memory_order_release);
        tx_no_space_.fetch_add(1U, std::memory_order_relaxed);
        return ecLunaMonitorTxResult::no_space;
    }
    tx_frame_[0] = magic0;
    tx_frame_[1] = magic1;
    tx_frame_[2] = static_cast<uint8_t>(process_id);
    tx_frame_[3] = sub_id;
    putLe16(&tx_frame_[4], tx_sequence_);
    putLe16(&tx_frame_[6], static_cast<uint16_t>(payload.size));
    if (payload.size != 0U)
    { std::copy(payload.data, payload.data + payload.size, tx_frame_.begin() + 8U); }
    const uint16_t crc = crc16(&tx_frame_[2], payload.size + 6U);
    putLe16(&tx_frame_[8U + payload.size], crc);
    const auto write_result = channel_->tryWrite(tx_frame_.data(), frame_size);
    ecLunaMonitorTxResult result = ecLunaMonitorTxResult::not_ready;
    switch (write_result)
    {
        case nsCommunicationBuffer::ecUARTAtomicWriteResult::accepted:
            ++tx_sequence_;
            tx_frames_.fetch_add(1U, std::memory_order_relaxed);
            tx_bytes_.fetch_add(static_cast<uint32_t>(frame_size), std::memory_order_relaxed);
            result = ecLunaMonitorTxResult::accepted;
            break;
        case nsCommunicationBuffer::ecUARTAtomicWriteResult::producer_busy:
            tx_busy_.fetch_add(1U, std::memory_order_relaxed);
            result = ecLunaMonitorTxResult::busy;
            break;
        case nsCommunicationBuffer::ecUARTAtomicWriteResult::no_space:
            tx_no_space_.fetch_add(1U, std::memory_order_relaxed);
            result = ecLunaMonitorTxResult::no_space;
            break;
        case nsCommunicationBuffer::ecUARTAtomicWriteResult::invalid:
            tx_invalid_.fetch_add(1U, std::memory_order_relaxed);
            result = ecLunaMonitorTxResult::invalid;
            break;
        case nsCommunicationBuffer::ecUARTAtomicWriteResult::not_ready:
        default: result = ecLunaMonitorTxResult::not_ready; break;
    }
    tx_gate_.clear(std::memory_order_release);
    return result;
}

bool cLunaMonitorManager::isClientInterested(
    ecLunaMonitorProcessId process_id, uint8_t view_id) const noexcept
{
    if (peer_ && leaseOwner() == peer_) return peer_->isClientInterested(process_id, view_id);
    if (!host_active_.load(std::memory_order_acquire) ||
        static_cast<uint32_t>(runtime_ms_.load(std::memory_order_acquire) -
            last_host_heartbeat_ms_.load(std::memory_order_acquire)) > config_.client_timeout_ms)
    { return false; }
    return active_process_.load(std::memory_order_acquire) == static_cast<uint8_t>(process_id) &&
        active_view_.load(std::memory_order_acquire) == view_id;
}

void cLunaMonitorManager::updateClientInterest(
    uint32_t host_session_id, uint8_t flags,
    ecLunaMonitorProcessId process_id, uint8_t view_id) noexcept
{
    if (host_session_id == 0U) return;
    if (primary_ || peer_) {
        auto* root = primary_ ? primary_ : this;
        if (leaseOwner() == nullptr) root->owner_.store(this, std::memory_order_release);
    }
    host_session_id_.store(host_session_id, std::memory_order_relaxed);
    host_flags_.store(flags, std::memory_order_relaxed);
    active_view_.store(view_id, std::memory_order_relaxed);
    active_process_.store(static_cast<uint8_t>(process_id), std::memory_order_relaxed);
    last_host_heartbeat_ms_.store(
        runtime_ms_.load(std::memory_order_acquire), std::memory_order_relaxed);
    host_active_.store(true, std::memory_order_release);
}

ecLunaMonitorFlowEvent cLunaMonitorManager::pendingFlowEvent() const noexcept
{
    if (channel_ == nullptr) { return ecLunaMonitorFlowEvent::none; }
    if (!rx_pause_sent_ && channel_->rxAvailable() >= config_.rx_pause_threshold)
    { return ecLunaMonitorFlowEvent::pause; }
    if (rx_pause_sent_ && channel_->rxAvailable() == 0U && parser_state_ == ecParserState::magic0)
    { return ecLunaMonitorFlowEvent::resume; }
    return ecLunaMonitorFlowEvent::none;
}

void cLunaMonitorManager::confirmFlowEvent(ecLunaMonitorFlowEvent event) noexcept
{
    if (event == ecLunaMonitorFlowEvent::pause) { rx_pause_sent_ = true; }
    else if (event == ecLunaMonitorFlowEvent::resume) { rx_pause_sent_ = false; }
}

sLunaMonitorDiagnostics cLunaMonitorManager::diagnostics() const noexcept
{
    return {rx_bytes_.load(std::memory_order_relaxed),
        accepted_frames_.load(std::memory_order_relaxed),
        crc_errors_.load(std::memory_order_relaxed),
        oversize_frames_.load(std::memory_order_relaxed),
        parser_timeouts_.load(std::memory_order_relaxed),
        unknown_process_.load(std::memory_order_relaxed),
        tx_frames_.load(std::memory_order_relaxed),
        tx_bytes_.load(std::memory_order_relaxed),
        tx_busy_.load(std::memory_order_relaxed),
        tx_no_space_.load(std::memory_order_relaxed),
        tx_invalid_.load(std::memory_order_relaxed)};
}

bool cLunaMonitorManager::serviceDescriptor(
    std::size_t index, sLunaMonitorServiceDescriptor& descriptor) const noexcept
{
    if (index >= service_count_) { return false; }
    descriptor = {services_[index].service->processId(), services_[index].service->capabilities()};
    return true;
}

bool cLunaMonitorManager::serviceDiagnostics(
    std::size_t index, sLunaMonitorServiceDiagnostics& diagnostics) const noexcept
{
    if (index >= service_count_) { return false; }
    const auto& slot = services_[index];
    diagnostics = {slot.service->processId(), slot.received_frames,
        slot.maximum_dispatch_cycles, slot.maximum_dispatch_sub_id};
    return true;
}

std::size_t cLunaMonitorManager::rxQueued() const noexcept
{ return channel_ == nullptr ? 0U : channel_->rxAvailable(); }

uint16_t cLunaMonitorManager::crc16(const uint8_t* data, std::size_t size) noexcept
{
    uint16_t crc = 0xFFFFU;
    if (data == nullptr) { return crc; }
    for (std::size_t index = 0U; index < size; ++index)
    {
        crc = updateCrc(crc, data[index]);
    }
    return crc;
}
} // namespace nsLunaPLC::nsMonitor
