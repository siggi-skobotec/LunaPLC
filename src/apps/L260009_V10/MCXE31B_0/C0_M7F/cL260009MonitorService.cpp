/* SPDX-License-Identifier: Apache-2.0 */
#include "cL260009MonitorService.hpp"

namespace nsL260009
{
namespace
{
void putLe16(uint8_t* data, uint16_t value) noexcept
{ data[0] = static_cast<uint8_t>(value); data[1] = static_cast<uint8_t>(value >> 8U); }
void putLe32(uint8_t* data, uint32_t value) noexcept
{
    data[0] = static_cast<uint8_t>(value); data[1] = static_cast<uint8_t>(value >> 8U);
    data[2] = static_cast<uint8_t>(value >> 16U); data[3] = static_cast<uint8_t>(value >> 24U);
}
}

bool cL260009MonitorService::setup(
    vL260009MonitorOwner& owner,
    nsLunaPLC::nsMonitor::vLunaMonitorPublisher& publisher) noexcept
{
    if (owner_ != nullptr || publisher_ != nullptr) { return false; }
    owner_ = &owner; publisher_ = &publisher; return true;
}

void cL260009MonitorService::handlePacket(
    const nsLunaPLC::nsMonitor::sLunaMonitorPacketView& packet) noexcept
{
    if (packet.sub_id == MonitorSubId::settings_request && packet.payload.size == 0U) {
        pending_settings_.store(true, std::memory_order_release); return;
    }
    if (packet.sub_id == MonitorSubId::set_dewpoint_temperature) {
        if (packet.payload.size != 2U || !packet.payload.data) {
            invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return;
        }
        const int16_t value = static_cast<int16_t>(packet.payload.data[0] |
            (uint16_t(packet.payload.data[1]) << 8U));
        if (!cDewpointSettings::valid(value)) {
            invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return;
        }
        if (!owner_ || !owner_->enqueueDewpoint(value, packet.sender_sequence, packet.host_session_id)) {
            mailbox_full_.fetch_add(1U, std::memory_order_relaxed); return;
        }
        accepted_commands_.fetch_add(1U, std::memory_order_relaxed);
        pending_settings_.store(true, std::memory_order_release); return;
    }
    if (packet.payload.size != 1U || packet.payload.data == nullptr)
    { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return; }
    if (packet.sub_id == MonitorSubId::can_bus_snapshot_request)
    {
        const uint8_t bus = packet.payload.data[0];
        if (bus >= 4U)
        { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return; }
        pending_can_buses_.fetch_or(static_cast<uint8_t>(1U << bus),
            std::memory_order_release);
        return;
    }
    const uint8_t port = packet.payload.data[0];
    if (port < 2U || port > 9U)
    { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return; }
    if (packet.sub_id == MonitorSubId::sensor_snapshot_request)
    {
        pending_snapshot_ports_.fetch_or(
            static_cast<uint16_t>(1U << (port - 2U)), std::memory_order_release);
        return;
    }
    ecL260009MonitorCommand command{};
    if (packet.sub_id == MonitorSubId::activate_sensor)
    { command = ecL260009MonitorCommand::activate; }
    else if (packet.sub_id == MonitorSubId::deactivate_sensor)
    { command = ecL260009MonitorCommand::deactivate; }
    else if (packet.sub_id == MonitorSubId::set_dewpoint_override)
    { command = ecL260009MonitorCommand::set_dewpoint_override; }
    else if (packet.sub_id == MonitorSubId::clear_dewpoint_override)
    { command = ecL260009MonitorCommand::clear_dewpoint_override; }
    else { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return; }
    if (owner_ == nullptr || !owner_->enqueueMonitorCommand(command, port))
    { mailbox_full_.fetch_add(1U, std::memory_order_relaxed); return; }
    accepted_commands_.fetch_add(1U, std::memory_order_relaxed);
}

void cL260009MonitorService::process(uint32_t now_ms) noexcept
{
    if (owner_ == nullptr || publisher_ == nullptr) { return; }
    if (pending_settings_.exchange(false, std::memory_order_acq_rel)) {
        publishSettings(); return;
    }
    const uint8_t pending_can = pending_can_buses_.load(std::memory_order_acquire);
    if (pending_can != 0U)
    {
        for (uint8_t bus = 0U; bus < 4U; ++bus)
        {
            const uint8_t bit = static_cast<uint8_t>(1U << bus);
            if ((pending_can & bit) == 0U) { continue; }
            pending_can_buses_.fetch_and(static_cast<uint8_t>(~bit),
                std::memory_order_acq_rel);
            publishCanBus(bus);
            return;
        }
    }
    uint16_t pending = pending_snapshot_ports_.load(std::memory_order_acquire);
    if (pending != 0U)
    {
        for (uint8_t index = 0U; index < 8U; ++index)
        {
            const uint16_t bit = static_cast<uint16_t>(1U << index);
            if ((pending & bit) == 0U) { continue; }
            pending_snapshot_ports_.fetch_and(static_cast<uint16_t>(~bit), std::memory_order_acq_rel);
            publishPort(static_cast<uint8_t>(index + 2U), now_ms);
            return;
        }
    }
    if (!publisher_->isClientInterested(processId()) ||
        static_cast<int32_t>(now_ms - next_publication_ms_) < 0)
    { return; }
    next_publication_ms_ = now_ms + 125U;
    publishPort(next_port_, now_ms);
    next_port_ = next_port_ == 9U ? 2U : static_cast<uint8_t>(next_port_ + 1U);
}

void cL260009MonitorService::publishSettings() noexcept
{
    const auto snapshot = owner_->monitorSettings();
    const auto& s = snapshot.settings;
    uint8_t payload[26]{};
    payload[0] = 1U;
    payload[1] = (s.persisted ? 1U : 0U) | (snapshot.has_result ? 2U : 0U);
    putLe16(payload + 2, static_cast<uint16_t>(s.temperature_c));
    putLe32(payload + 4, snapshot.host_session);
    putLe16(payload + 8, snapshot.sequence);
    putLe32(payload + 10, static_cast<uint32_t>(s.error));
    putLe32(payload + 14, s.writes);
    putLe32(payload + 18, s.failures);
    putLe32(payload + 22, s.maximum_us);
    if (publisher_->tryPublish(processId(), MonitorSubId::settings_snapshot,
            {payload, sizeof(payload)}) == nsLunaPLC::nsMonitor::ecLunaMonitorTxResult::accepted) {
        ++published_snapshots_;
    } else { ++dropped_snapshots_; }
}

void cL260009MonitorService::publishCanBus(uint8_t bus) noexcept
{
    sL260009MonitorCanSnapshot snapshot{};
    if (!owner_->monitorCanSnapshot(bus, snapshot))
    { ++dropped_snapshots_; return; }
    uint8_t payload[56U]{};
    payload[0] = snapshot.bus;
    payload[1] = snapshot.state;
    payload[2] = snapshot.transmit_error_counter;
    payload[3] = snapshot.receive_error_counter;
    putLe32(&payload[4], snapshot.received_frames);
    putLe32(&payload[8], snapshot.receive_drops);
    putLe32(&payload[12], snapshot.transmitted_drw_frames);
    putLe32(&payload[16], snapshot.transmit_errors);
    payload[20] = snapshot.tx_pending ? 1U : 0U;
    payload[21] = snapshot.recovery_state;
    payload[22] = snapshot.recovery_tx_counter;
    payload[23] = snapshot.recovery_rx_counter;
    putLe32(&payload[24], snapshot.pending_age_ms);
    putLe32(&payload[28], snapshot.maximum_pending_ms);
    putLe32(&payload[32], snapshot.recovery_count);
    putLe32(&payload[36], snapshot.recovery_errors);
    putLe32(&payload[40], snapshot.ack_errors);
    putLe32(&payload[44], static_cast<uint32_t>(snapshot.last_tx_error));
    putLe32(&payload[48], snapshot.recovery_max_us);
    putLe32(&payload[52], static_cast<uint32_t>(snapshot.last_recovery_error));
    const auto result = publisher_->tryPublish(processId(), MonitorSubId::can_bus_snapshot,
        {payload, sizeof(payload)});
    if (result == nsLunaPLC::nsMonitor::ecLunaMonitorTxResult::accepted)
    { ++published_snapshots_; }
    else { ++dropped_snapshots_; }
}

void cL260009MonitorService::publishPort(uint8_t port, uint32_t now_ms) noexcept
{
    sL260009MonitorSnapshot snapshot{};
    if (!owner_->monitorSnapshot(port, now_ms, snapshot))
    { ++dropped_snapshots_; return; }
    uint8_t payload[19U]{};
    encode(snapshot, payload);
    const auto result = publisher_->tryPublish(processId(), MonitorSubId::sensor_snapshot,
        {payload, sizeof(payload)});
    if (result == nsLunaPLC::nsMonitor::ecLunaMonitorTxResult::accepted)
    { ++published_snapshots_; }
    else { ++dropped_snapshots_; }
}

void cL260009MonitorService::encode(
    const sL260009MonitorSnapshot& snapshot, uint8_t* payload) noexcept
{
    payload[0] = snapshot.port; payload[1] = snapshot.sensor_state;
    putLe16(&payload[2], snapshot.flags);
    putLe16(&payload[4], static_cast<uint16_t>(snapshot.temperature_tenths_c));
    putLe16(&payload[6], static_cast<uint16_t>(snapshot.oxygen_tenths_percent));
    putLe16(&payload[8], static_cast<uint16_t>(snapshot.nox_tenths_ppm));
    putLe16(&payload[10], snapshot.thermocouple_age_ms);
    putLe16(&payload[12], snapshot.can_age_ms);
    putLe32(&payload[14], snapshot.accepted_can_frames);
    payload[18] = snapshot.report_status_bits;
}

sL260009MonitorDiagnostics cL260009MonitorService::diagnostics() const noexcept
{
    return {accepted_commands_.load(std::memory_order_relaxed),
        invalid_packets_.load(std::memory_order_relaxed),
        mailbox_full_.load(std::memory_order_relaxed),
        published_snapshots_, dropped_snapshots_};
}
} // namespace nsL260009
