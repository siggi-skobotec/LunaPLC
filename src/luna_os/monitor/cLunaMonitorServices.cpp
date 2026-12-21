/* SPDX-License-Identifier: Apache-2.0 */
#include "cLunaMonitorServices.hpp"
#include <zephyr/version.h>
#include "config/luna_version.hpp"
#include "luna_os/cLunaFatal.hpp"
#include "luna_os/core/cPitDiagnostics.hpp"

#include "luna_os/cLuna.hpp"

#include <algorithm>
#include <cstring>

namespace nsLunaPLC::nsMonitor
{
namespace
{
class cWriter
{
public:
    cWriter(uint8_t* data, std::size_t capacity) noexcept : data_(data), capacity_(capacity) {}
    bool u8(uint8_t value) noexcept { return bytes(&value, 1U); }
    bool u16(uint16_t value) noexcept
    {
        const uint8_t raw[]{static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8U)};
        return bytes(raw, sizeof(raw));
    }
    bool u32(uint32_t value) noexcept
    {
        const uint8_t raw[]{static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8U),
            static_cast<uint8_t>(value >> 16U), static_cast<uint8_t>(value >> 24U)};
        return bytes(raw, sizeof(raw));
    }
    bool u64(uint64_t value) noexcept
    { return u32(static_cast<uint32_t>(value)) && u32(static_cast<uint32_t>(value >> 32U)); }
    bool bytes(const uint8_t* source, std::size_t size) noexcept
    {
        if ((source == nullptr && size != 0U) || size > capacity_ - size_) { return false; }
        if (size != 0U) { std::memcpy(data_ + size_, source, size); }
        size_ += size;
        return true;
    }
    std::size_t size() const noexcept { return size_; }
private:
    uint8_t* data_;
    std::size_t capacity_;
    std::size_t size_ = 0U;
};

uint32_t readLe32(const uint8_t* data) noexcept
{
    return static_cast<uint32_t>(data[0]) |
        (static_cast<uint32_t>(data[1]) << 8U) |
        (static_cast<uint32_t>(data[2]) << 16U) |
        (static_cast<uint32_t>(data[3]) << 24U);
}

uint16_t readLe16(const uint8_t* data) noexcept
{ return static_cast<uint16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8U)); }

uint32_t cyclesToMicroseconds(uint32_t cycles, uint32_t frequency) noexcept
{
    return frequency == 0U ? 0U : static_cast<uint32_t>(
        (static_cast<uint64_t>(cycles) * 1000000ULL) / frequency);
}

void countPublish(ecLunaMonitorTxResult result, sLunaMonitorServiceCounters& counters) noexcept
{
    if (result == ecLunaMonitorTxResult::accepted) { ++counters.published; }
    else { ++counters.dropped; }
}
}

cLunaMonitorCoreService::cLunaMonitorCoreService(
    cLunaMonitorManager& manager, cLuna& luna) noexcept : manager_(manager), luna_(luna) {}

void cLunaMonitorCoreService::setup(const sLunaMonitorSystemSetup& setup) noexcept
{
    setup_ = setup;
    next_heartbeat_ms_ = 0U;
    hardware_uid_size_ = static_cast<uint8_t>(luna_.mcu().uniqueId(
        hardware_uid_.data(), hardware_uid_.size()));
}

bool cLunaMonitorCoreService::acceptHostSequence(
    uint32_t session, uint16_t sequence) noexcept
{
    if (!host_sequence_valid_ || session != last_host_session_)
    {
        last_host_session_ = session;
        last_host_sequence_ = sequence;
        host_sequence_valid_ = true;
        return true;
    }
    const uint16_t delta = static_cast<uint16_t>(sequence - last_host_sequence_);
    if (delta == 0U || delta > 32767U) { return false; }
    last_host_sequence_ = sequence;
    return true;
}

void cLunaMonitorCoreService::handlePacket(const sLunaMonitorPacketView& packet) noexcept
{
    switch (packet.sub_id)
    {
        case CoreSubId::manifest_request:
            if (packet.payload.size == 0U)
            { manifest_request_.store(packet.sender_sequence, std::memory_order_release); }
            else { ++diagnostics_.invalid_packets; }
            break;
        case CoreSubId::identity_request:
            if (packet.payload.size == 0U)
            { identity_request_.store(packet.sender_sequence, std::memory_order_release); }
            else { ++diagnostics_.invalid_packets; }
            break;
        case CoreSubId::metadata_request:
            if (packet.payload.size == 0U)
            { metadata_request_.store(packet.sender_sequence, std::memory_order_release); }
            else { ++diagnostics_.invalid_packets; }
            break;
        case CoreSubId::mcu_request:
            if (packet.payload.size == 0U)
            { mcu_request_.store(packet.sender_sequence, std::memory_order_release); }
            else { ++diagnostics_.invalid_packets; }
            break;
        case CoreSubId::rtc_request:
            if(packet.payload.size==0)rtc_request_.store(packet.sender_sequence,std::memory_order_release);
            else ++diagnostics_.invalid_packets;
            break;
        case CoreSubId::rtc_set:
        case CoreSubId::rtc_acknowledge_fault:
        {
            const bool acknowledge=packet.sub_id==CoreSubId::rtc_acknowledge_fault;
            if(packet.payload.size!=(acknowledge?8U:16U) || rtc_set_pending_ || rtc_ack_pending_) {++diagnostics_.invalid_packets;break;}
            rtc_acknowledge_fault_=acknowledge;
            rtc_set_target_=readLe32(packet.payload.data);
            rtc_set_host_=readLe32(packet.payload.data+4);
            rtc_set_timestamp_=acknowledge?0:static_cast<int64_t>(uint64_t(readLe32(packet.payload.data+8)) |
                (uint64_t(readLe32(packet.payload.data+12))<<32));
            rtc_set_sequence_=packet.sender_sequence;
            rtc_deadline_ms_=luna_.ms()+3000;
            rtc_set_result_=static_cast<uint8_t>(nsRTC::ecResult::invalid);
            if(rtc_set_target_==setup_.target_session_id && rtc_set_host_==manager_.hostSessionId() &&
               acceptHostSequence(rtc_set_host_,packet.sender_sequence))rtc_set_pending_=true;
            else rtc_ack_pending_=true;
            break;
        }
        case CoreSubId::host_heartbeat:
            if (packet.payload.size != 7U) { ++diagnostics_.invalid_packets; break; }
            {
                const uint32_t session = readLe32(packet.payload.data);
                if (!acceptHostSequence(session, packet.sender_sequence))
                { ++diagnostics_.invalid_packets; break; }
                manager_.updateClientInterest(session, packet.payload.data[4],
                    static_cast<ecLunaMonitorProcessId>(packet.payload.data[5]),
                    packet.payload.data[6]);
            }
            break;
        default: ++diagnostics_.invalid_packets; break;
    }
}

void cLunaMonitorCoreService::process(uint32_t now_ms) noexcept
{
    if (static_cast<int32_t>(now_ms - next_heartbeat_ms_) >= 0)
    {
        next_heartbeat_ms_ = now_ms + 1000U;
        publishHeartbeat();
        return;
    }
    // At most one frame per callback, including simultaneous host requests.
    if (manager_.pendingFlowEvent() != ecLunaMonitorFlowEvent::none)
    { processFlowControl(); return; }
    if(rtc_set_pending_ || rtc_ack_pending_) {processRtcSet();return;}
    const uint32_t manifest = manifest_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (manifest != UINT32_MAX) { publishManifest(static_cast<uint16_t>(manifest)); return; }
    const uint32_t identity = identity_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (identity != UINT32_MAX) { publishIdentity(static_cast<uint16_t>(identity)); return; }
    const uint32_t metadata = metadata_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (metadata != UINT32_MAX) { publishMetadata(static_cast<uint16_t>(metadata)); return; }
    const uint32_t mcu = mcu_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (mcu != UINT32_MAX) { publishMcu(static_cast<uint16_t>(mcu)); return; }
    const auto rtc=rtc_request_.exchange(UINT32_MAX,std::memory_order_acq_rel);
    if(rtc!=UINT32_MAX)publishRtc(static_cast<uint16_t>(rtc));
}

void cLunaMonitorCoreService::processRtcSet() noexcept {
    if(luna_.ms()>rtc_deadline_ms_){rtc_set_pending_=false;rtc_ack_pending_=false;return;}
    if(rtc_set_pending_) {
        nsRTC::sRtcSnapshot snapshot;
        auto result=nsRTC::ecResult::invalid;
        if(luna_.rtc() && luna_.rtcSnapshot(snapshot) && snapshot.hardware &&
           rtc_set_target_==setup_.target_session_id && rtc_set_host_==manager_.hostSessionId()){
            if(rtc_acknowledge_fault_){luna_.rtc()->acknowledgeFault();result=nsRTC::ecResult::ok;}
            else result=luna_.rtc()->set(rtc_set_timestamp_,nsRTC::ecSource::manual_monitor,luna_.ms());
        }
        if(result==nsRTC::ecResult::busy)return;
        rtc_set_pending_=false;
        rtc_set_result_=static_cast<uint8_t>(result);rtc_ack_pending_=true;
    }
    std::array<uint8_t,20> payload{};cWriter w(payload.data(),payload.size());
    w.u16(rtc_set_sequence_);w.u8(1);w.u8(rtc_set_result_);w.u32(rtc_set_target_);w.u32(rtc_set_host_);w.u64(rtc_set_timestamp_);
    auto r=manager_.tryPublish(processId(),CoreSubId::rtc_set_result,{payload.data(),w.size()});
    countPublish(r,diagnostics_);
    if(r==ecLunaMonitorTxResult::accepted)rtc_ack_pending_=false;
}
void cLunaMonitorCoreService::publishRtc(uint16_t sequence) noexcept {
    nsRTC::sRtcSnapshot r;if(!luna_.rtcSnapshot(r))return;
    nsRTC::cDateTime d;
    const auto conversion=r.quality==nsRTC::ecQuality::uninitialized?nsRTC::ecResult::invalid:
        nsRTC::fromTimestamp(r.timestamp,r.zone,d);
    std::array<uint8_t,256> payload{};cWriter w(payload.data(),payload.size());
    w.u16(sequence);w.u8(1);w.u8(r.hardware | (r.battery<<1) | (r.seconds_irq<<2) |
                              (r.oscillator_failed<<3) | (r.fault_unacknowledged<<4));
    w.u8(static_cast<uint8_t>(r.quality));w.u8(static_cast<uint8_t>(r.source));w.u8(static_cast<uint8_t>(r.source_error));
    w.u16(static_cast<uint16_t>(r.zone));w.u32(r.generation);w.u64(r.sampled_ms);w.u64(r.timestamp);w.u64(r.correction);
    w.u64(r.last_source_ms);w.u64(r.last_tick_ms);w.u32(r.corrections);w.u32(r.dropped_events);
    w.u16(d.year);w.u8(d.month);w.u8(d.day);w.u8(d.hour);w.u8(d.minute);w.u8(d.second);w.u8(d.weekday);
    w.u32(d.utc_offset);w.u8(d.daylight_saving);w.u8(static_cast<uint8_t>(conversion));
    const auto& b=r.battery_report;
    w.u8(static_cast<uint8_t>(r.battery?b.state:nsRTC::ecBatteryState::unknown));
    w.u8(static_cast<uint8_t>(b.reason));w.u8(static_cast<uint8_t>(b.error));
    w.u8(b.voltage_valid | (b.load_valid<<1));w.u16(b.unloaded_mv);w.u16(b.loaded_mv);w.u64(b.measured_ms);
    for(const char* text:{r.model,r.bus,r.battery_model}) {
        const auto n=std::strlen(text);w.u8(n);w.bytes(reinterpret_cast<const uint8_t*>(text),n);
    }
    countPublish(manager_.tryPublish(processId(),CoreSubId::rtc_snapshot,{payload.data(),w.size()}),diagnostics_);
}

void cLunaMonitorCoreService::publishMcu(uint16_t sequence) noexcept
{
    std::array<uint8_t, 112U> payload{};
    cWriter writer(payload.data(), payload.size());
    const auto w = luna_.mcu().watchdogSnapshot();
    const auto hardware = luna_.mcu().hardwareSnapshot();
    writer.u16(sequence); writer.u8(hardware.cores ? 2U : 1U);
    writer.u8(static_cast<uint8_t>(w.recovery)); writer.u8(w.armed ? 1U : 0U);
    writer.u32(w.feeds); writer.u32(w.failures);
    const char* name = luna_.mcu().name();
    const auto size = std::min<std::size_t>(std::strlen(name), 63U);
    writer.u8(static_cast<uint8_t>(size));
    writer.bytes(reinterpret_cast<const uint8_t*>(name), size);
    if (hardware.cores) {
        writer.u8(hardware_uid_size_);
        writer.bytes(hardware_uid_.data(), hardware_uid_size_);
        writer.u32(hardware.cpu_hz); writer.u32(hardware.ram_bytes);
        writer.u32(hardware.flash_bytes); writer.u8(hardware.cores);
    }
    countPublish(manager_.tryPublish(processId(), CoreSubId::mcu_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorCoreService::publishMetadata(uint16_t request_sequence) noexcept
{
    std::array<uint8_t, 140U> payload{};
    cWriter writer(payload.data(), payload.size());
    writer.u16(request_sequence);
    writer.u8(1U);
    for (const char* value : {setup_.identity.firmware_version, KERNEL_VERSION_STRING})
    {
        if (value == nullptr) { value = "unknown"; }
        const auto size = std::min<std::size_t>(std::strlen(value), 63U);
        writer.u8(static_cast<uint8_t>(size));
        writer.bytes(reinterpret_cast<const uint8_t*>(value), size);
    }
    const auto resources = setup_.resource_provider == nullptr ? sLunaMonitorResources{}
        : setup_.resource_provider(setup_.resource_context);
    writer.u16(resources.uart); writer.u16(resources.i2c); writer.u16(resources.can);
    countPublish(manager_.tryPublish(processId(), CoreSubId::metadata_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorCoreService::publishHeartbeat() noexcept
{
    std::array<uint8_t, 48U> payload{};
    cWriter writer(payload.data(), payload.size());
    const auto runtime = luna_.scheduleManager.runtimeSnapshot();
    const auto memory = setup_.memory_provider == nullptr
        ? sLunaMonitorMemorySnapshot{} : setup_.memory_provider(setup_.memory_context);
    const auto retained = retainedFatalSnapshot();
    uint16_t flags = 0U;
    if (runtime.valid) { flags |= 1U << 0U; }
    if (runtime.cpu_valid) { flags |= 1U << 1U; }
    if (memory.valid) { flags |= 1U << 2U; }
#if !defined(CONFIG_LUNA_MONITOR_CONCURRENT)
    if (manager_.isBusy()) { flags |= 1U << 3U; }
#endif
    writer.u8(nsLunaVersion::major); writer.u8(nsLunaVersion::minor); writer.u8(nsLunaVersion::patch);
    writer.u32(setup_.identity.application_id);
    writer.u32(setup_.target_session_id);
    writer.u64(luna_.ms());
    writer.u16(runtime.cpu_average_permille);
    writer.u16(runtime.cpu_peak_permille);
    writer.u32(memory.free_bytes);
    writer.u32(memory.total_bytes);
    writer.u32(runtime.dropped_fast_run_count);
    writer.u16(flags);
    const uint32_t current_error = luna_.lastSystemMessageCode();
    writer.u32(current_error != 0U ? current_error : retained.luna_code);
    writer.u16(static_cast<uint16_t>(retained.boot_sequence > UINT16_MAX
        ? UINT16_MAX : retained.boot_sequence));
    writer.u8(static_cast<uint8_t>(manager_.serviceCount()));
    countPublish(manager_.tryPublish(processId(), CoreSubId::target_heartbeat,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorCoreService::publishManifest(uint16_t request_sequence) noexcept
{
    std::array<uint8_t, 3U + 2U * cLunaMonitorManager::service_capacity_limit> payload{};
    cWriter writer(payload.data(), payload.size());
    writer.u16(request_sequence);
    writer.u8(static_cast<uint8_t>(manager_.serviceCount()));
    for (std::size_t index = 0U; index < manager_.serviceCount(); ++index)
    {
        sLunaMonitorServiceDescriptor descriptor{};
        if (!manager_.serviceDescriptor(index, descriptor)) { ++diagnostics_.invalid_packets; return; }
        writer.u8(static_cast<uint8_t>(descriptor.process_id));
        writer.u8(descriptor.capabilities.bits);
    }
    countPublish(manager_.tryPublish(processId(), CoreSubId::manifest_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorCoreService::publishIdentity(uint16_t request_sequence) noexcept
{
    std::array<uint8_t, 260U> payload{};
    cWriter writer(payload.data(), payload.size());
    const char* const application = setup_.identity.application_name == nullptr
        ? "unknown" : setup_.identity.application_name;
    const char* const build = setup_.identity.build_identity == nullptr
        ? "unknown" : setup_.identity.build_identity;
    const std::size_t application_size = std::min<std::size_t>(std::strlen(application), 127U);
    const std::size_t build_size = std::min<std::size_t>(std::strlen(build), 127U);
    writer.u16(request_sequence);
    writer.u8(static_cast<uint8_t>(application_size));
    writer.bytes(reinterpret_cast<const uint8_t*>(application), application_size);
    writer.u8(static_cast<uint8_t>(build_size));
    writer.bytes(reinterpret_cast<const uint8_t*>(build), build_size);
    countPublish(manager_.tryPublish(processId(), CoreSubId::identity_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorCoreService::processFlowControl() noexcept
{
    const auto event = manager_.pendingFlowEvent();
    if (event == ecLunaMonitorFlowEvent::none) { return; }
    std::array<uint8_t, 8U> payload{};
    cWriter writer(payload.data(), payload.size());
    const auto uart = manager_.transportDiagnostics();
    writer.u16(static_cast<uint16_t>(std::min<std::size_t>(manager_.rxQueued(), UINT16_MAX)));
    writer.u16(static_cast<uint16_t>(std::min<std::size_t>(manager_.rxCapacity(), UINT16_MAX)));
    writer.u32(uart.rx_overruns);
    const auto result = manager_.tryPublishControl(
        event == ecLunaMonitorFlowEvent::pause ? CoreSubId::rx_pause : CoreSubId::rx_resume,
        {payload.data(), writer.size()});
    countPublish(result, diagnostics_);
    if (result == ecLunaMonitorTxResult::accepted) { manager_.confirmFlowEvent(event); }
}

cLunaMonitorHealthService::cLunaMonitorHealthService(
    cLunaMonitorManager& manager, cLuna& luna) noexcept : manager_(manager), luna_(luna) {}

void cLunaMonitorHealthService::handlePacket(const sLunaMonitorPacketView& packet) noexcept
{
    if (packet.sub_id == HealthSubId::snapshot_request && packet.payload.size == 0U)
    { request_.store(packet.sender_sequence, std::memory_order_release); }
    else { ++diagnostics_.invalid_packets; }
}

void cLunaMonitorHealthService::process(uint32_t now_ms) noexcept
{
    const uint32_t request = request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (request != UINT32_MAX)
    { publishSnapshot(static_cast<uint16_t>(request)); return; }
    if (manager_.isClientInterested(processId()) &&
        static_cast<int32_t>(now_ms - next_publication_ms_) >= 0)
    {
        next_publication_ms_ = now_ms + 1000U;
        publishSnapshot(UINT16_MAX);
    }
}

void cLunaMonitorHealthService::publishSnapshot(uint16_t request_sequence) noexcept
{
    std::array<uint8_t, 160U> payload{};
    cWriter writer(payload.data(), payload.size());
    const auto runtime = luna_.scheduleManager.runtimeSnapshot();
    const auto memory = setup_.memory_provider == nullptr
        ? sLunaMonitorMemorySnapshot{} : setup_.memory_provider(setup_.memory_context);
    const auto monitor = manager_.diagnostics();
    const auto uart = manager_.transportDiagnostics();
    writer.u16(request_sequence); writer.u64(luna_.ms());
    writer.u16(runtime.cpu_average_permille); writer.u16(runtime.cpu_peak_permille);
    writer.u16(runtime.scheduler_average_permille); writer.u16(runtime.scheduler_peak_permille);
    writer.u32(runtime.missed_tick_count); writer.u32(runtime.lifetime_task_budget_overrun_count);
    writer.u8(memory.valid ? 1U : 0U); writer.u32(memory.free_bytes); writer.u32(memory.total_bytes);
    writer.u32(monitor.crc_errors); writer.u32(monitor.oversize_frames);
    writer.u32(monitor.parser_timeouts); writer.u32(monitor.unknown_process);
    writer.u32(monitor.tx_busy); writer.u32(monitor.tx_no_space);
    writer.u32(uart.rx_overruns); writer.u32(uart.rx_ring_high_watermark);
    writer.u32(uart.tx_bytes); writer.u32(uart.tx_ring_high_watermark);
    writer.u32(uart.tx_producer_busy); writer.u32(uart.tx_no_space);
    writer.u32(uart.irq_budget_exhaustions);
    const auto logging = logging_ == nullptr
        ? sLunaMonitorServiceCounters{} : logging_->diagnostics();
    writer.u32(logging.published); writer.u32(logging.dropped);
    writer.u32(runtime.dropped_fast_run_count);
    writer.u32(runtime.maximum_fast_run_gap_ticks);
    writer.u32(runtime.phase_budget_overrun_count);
    writer.u32(runtime.reserve_use_count);
    writer.u32(runtime.extended_main_cycle_count);
    writer.u32(runtime.dropped_main_frame_count);
    writer.u32(runtime.main_recovery_frames_remaining);
    writer.u8(runtime.main_recovery_active ? 1U : 0U);
    writer.u32(runtime.third_main_frame_task_count);
    writer.u32(runtime.fourth_main_frame_task_count);
    const auto pit = pitDiagnostics();
    writer.u32(pit.count); writer.u32(pit.gaps); writer.u32(pit.maximum_gap_cycles);
    writer.u32(pit.maximum_cycles); writer.u32(pit.overruns);
    writer.u32(pit.maximum_tenth_cycles); writer.u32(pit.frequency);
    countPublish(manager_.tryPublish(processId(), HealthSubId::snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

cLunaMonitorRuntimeService::cLunaMonitorRuntimeService(
    cLunaMonitorManager& manager, cLuna& luna) noexcept : manager_(manager), luna_(luna) {}

void cLunaMonitorRuntimeService::handlePacket(const sLunaMonitorPacketView& packet) noexcept
{
    std::atomic<uint32_t>* destination = nullptr;
    if (packet.sub_id == RuntimeSubId::summary_request && packet.payload.size == 0U)
    { summary_request_.store(packet.sender_sequence, std::memory_order_release); return; }
    if (packet.payload.size != 2U) { ++diagnostics_.invalid_packets; return; }
    const uint16_t index = readLe16(packet.payload.data);
    if (packet.sub_id == RuntimeSubId::entry_request) { destination = &entry_request_; }
    else if (packet.sub_id == RuntimeSubId::interrupt_request) { destination = &interrupt_request_; }
    else if (packet.sub_id == RuntimeSubId::monitor_service_request) { destination = &monitor_request_; }
    else { ++diagnostics_.invalid_packets; return; }
    destination->store((static_cast<uint32_t>(packet.sender_sequence) << 16U) | index,
        std::memory_order_release);
}

void cLunaMonitorRuntimeService::process(uint32_t now_ms) noexcept
{
    const uint32_t summary = summary_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (summary != UINT32_MAX) { publishSummary(static_cast<uint16_t>(summary)); return; }
    const uint32_t entry = entry_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (entry != UINT32_MAX) { publishEntry(static_cast<uint16_t>(entry >> 16U), static_cast<uint16_t>(entry)); return; }
    const uint32_t irq = interrupt_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (irq != UINT32_MAX) { publishInterrupt(static_cast<uint16_t>(irq >> 16U), static_cast<uint16_t>(irq)); return; }
    const uint32_t monitor = monitor_request_.exchange(UINT32_MAX, std::memory_order_acq_rel);
    if (monitor != UINT32_MAX)
    { publishMonitorService(static_cast<uint16_t>(monitor >> 16U), static_cast<uint16_t>(monitor)); return; }

    if (!manager_.isClientInterested(processId())) { return; }
    if (static_cast<int32_t>(now_ms - next_summary_ms_) >= 0)
    { next_summary_ms_ = now_ms + 1000U; publishSummary(UINT16_MAX); return; }
    if (static_cast<int32_t>(now_ms - next_detail_ms_) >= 0)
    {
        next_detail_ms_ = now_ms + 100U;
        const std::size_t count = luna_.scheduleManager.diagnosticEntryCount();
        if (count != 0U)
        {
            publishEntry(UINT16_MAX, next_entry_);
            next_entry_ = static_cast<uint16_t>((next_entry_ + 1U) % count);
        }
    }
}

void cLunaMonitorRuntimeService::publishSummary(uint16_t request_sequence) noexcept
{
    std::array<uint8_t, 88U> payload{};
    cWriter writer(payload.data(), payload.size());
    const auto runtime = luna_.scheduleManager.runtimeSnapshot();
    writer.u16(request_sequence); writer.u8(runtime.valid ? 1U : 0U);
    writer.u32(runtime.counter_frequency_hz);
    writer.u16(runtime.cpu_average_permille); writer.u16(runtime.cpu_peak_permille);
    writer.u16(runtime.scheduler_average_permille); writer.u16(runtime.scheduler_peak_permille);
    writer.u32(runtime.tick_jitter_max_cycles); writer.u32(runtime.scheduler_wake_max_cycles);
    writer.u32(runtime.missed_tick_count); writer.u32(runtime.lifetime_task_budget_overrun_count);
    writer.u16(static_cast<uint16_t>(runtime.last_budget_overrun_task_id));
    writer.u32(runtime.last_budget_overrun_callback_id);
    writer.u32(runtime.last_budget_overrun_cycles);
    writer.u16(static_cast<uint16_t>(luna_.scheduleManager.diagnosticEntryCount()));
    writer.u16(static_cast<uint16_t>(luna_.scheduleManager.executionTraceCount()));
    writer.u32(runtime.dropped_fast_run_count);
    writer.u32(runtime.maximum_fast_run_gap_ticks);
    writer.u32(runtime.phase_budget_overrun_count);
    writer.u32(runtime.reserve_use_count);
    writer.u32(runtime.extended_main_cycle_count);
    writer.u32(runtime.dropped_main_frame_count);
    writer.u32(runtime.main_recovery_frames_remaining);
    writer.u8(runtime.main_recovery_active ? 1U : 0U);
    writer.u32(runtime.third_main_frame_task_count);
    writer.u32(runtime.fourth_main_frame_task_count);
    countPublish(manager_.tryPublish(processId(), RuntimeSubId::summary,
        {payload.data(), writer.size()}), diagnostics_);
}


void cLunaMonitorRuntimeService::publishEntry(uint16_t request_sequence, uint16_t index) noexcept
{
    sTaskRuntimeSnapshot entry{};
    if (!luna_.scheduleManager.diagnosticEntrySnapshot(index, entry))
    { ++diagnostics_.invalid_packets; return; }
    const auto runtime = luna_.scheduleManager.runtimeSnapshot();
    std::array<uint8_t, 40U> payload{};
    cWriter writer(payload.data(), payload.size());
    writer.u16(request_sequence); writer.u16(index);
    writer.u16(static_cast<uint16_t>(entry.task_id)); writer.u32(entry.callback_id);
    writer.u8(static_cast<uint8_t>(entry.queue));
    writer.u32(cyclesToMicroseconds(entry.average_cycles, runtime.counter_frequency_hz));
    writer.u32(cyclesToMicroseconds(entry.maximum_cycles, runtime.counter_frequency_hz));
    writer.u32(entry.total_cycles); writer.u32(entry.invocation_count);
    writer.u32(entry.budget_overrun_count); writer.u32(entry.lifetime_budget_overrun_count);
    countPublish(manager_.tryPublish(processId(), RuntimeSubId::entry_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorRuntimeService::publishInterrupt(uint16_t request_sequence, uint16_t index) noexcept
{
    const auto interrupts = cLuna::interruptDiagnostics();
    if (index >= interrupts.entry_count) { ++diagnostics_.invalid_packets; return; }
    const auto& entry = interrupts.entries[index];
    std::array<uint8_t, 24U> payload{};
    cWriter writer(payload.data(), payload.size());
    writer.u16(request_sequence); writer.u16(index); writer.u16(entry.vector);
    writer.u32(entry.count); writer.u32(entry.total_cycles); writer.u32(entry.maximum_cycles);
    writer.u32(interrupts.counter_frequency_hz);
    countPublish(manager_.tryPublish(processId(), RuntimeSubId::interrupt_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

void cLunaMonitorRuntimeService::publishMonitorService(
    uint16_t request_sequence, uint16_t index) noexcept
{
    sLunaMonitorServiceDiagnostics service{};
    if (!manager_.serviceDiagnostics(index, service))
    { ++diagnostics_.invalid_packets; return; }
    const auto runtime = luna_.scheduleManager.runtimeSnapshot();
    std::array<uint8_t, 20U> payload{};
    cWriter writer(payload.data(), payload.size());
    writer.u16(request_sequence); writer.u16(index);
    writer.u8(static_cast<uint8_t>(service.process_id));
    writer.u32(service.received_frames);
    writer.u32(cyclesToMicroseconds(service.maximum_dispatch_cycles,
        runtime.counter_frequency_hz));
    writer.u8(service.maximum_dispatch_sub_id);
    countPublish(manager_.tryPublish(processId(), RuntimeSubId::monitor_service_snapshot,
        {payload.data(), writer.size()}), diagnostics_);
}

ecLunaMonitorTxResult cLunaMonitorLoggingService::publishText(
    const uint8_t* data, std::size_t size) noexcept
{
    if ((data == nullptr && size != 0U) || size > payload_.size() - 4U)
    { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); return ecLunaMonitorTxResult::invalid; }
    if (gate_.test_and_set(std::memory_order_acquire))
    { dropped_.fetch_add(1U, std::memory_order_relaxed); return ecLunaMonitorTxResult::busy; }
    const uint32_t now = manager_.runtimeMilliseconds();
    payload_[0] = static_cast<uint8_t>(now); payload_[1] = static_cast<uint8_t>(now >> 8U);
    payload_[2] = static_cast<uint8_t>(now >> 16U); payload_[3] = static_cast<uint8_t>(now >> 24U);
    if (size != 0U) { std::memcpy(payload_.data() + 4U, data, size); }
    const auto result = manager_.tryPublish(processId(), LoggingSubId::zephyr_text,
        {payload_.data(), size + 4U});
    if (result == ecLunaMonitorTxResult::accepted)
    { published_.fetch_add(1U, std::memory_order_relaxed); }
    else { dropped_.fetch_add(1U, std::memory_order_relaxed); }
    gate_.clear(std::memory_order_release);
    return result;
}

sLunaMonitorServiceCounters cLunaMonitorLoggingService::diagnostics() const noexcept
{
    return {invalid_packets_.load(std::memory_order_relaxed),
        published_.load(std::memory_order_relaxed), dropped_.load(std::memory_order_relaxed)};
}

cLunaMonitorSystemServices::cLunaMonitorSystemServices(
    cLunaMonitorManager& manager, cLuna& luna) noexcept
    : cvCycleCallback(ecSchedulerTaskId::luna_monitor_services),
      manager_(manager), core_(manager, luna), health_(manager, luna),
      runtime_(manager, luna), logging_(manager)
#if defined(CONFIG_LUNA_USB_SERVICE)
      , peer_core_(peer_manager_, luna)
#endif
{}

bool cLunaMonitorSystemServices::setupPeer(nsCommunicationBuffer::vUARTByteChannel& channel,
    const sLunaMonitorSystemSetup& setup) noexcept
{
#if defined(CONFIG_LUNA_USB_SERVICE)
    if (!setup_complete_ || peer_ready_ || !peer_manager_.configure(channel)) return false;
    peer_core_.setup(setup);
    peer_ready_ = peer_manager_.registerService(peer_core_) == ecLunaMonitorRegistrationResult::ok &&
        manager_.linkPeer(peer_manager_);
    return peer_ready_;
#else
    (void)channel; (void)setup;
    return false;
#endif
}

bool cLunaMonitorSystemServices::setup(const sLunaMonitorSystemSetup& setup) noexcept
{
    if (setup_complete_) { return false; }
    core_.setup(setup); health_.setup(setup); health_.setLoggingService(logging_);
    if (manager_.registerService(core_) != ecLunaMonitorRegistrationResult::ok ||
        manager_.registerService(health_) != ecLunaMonitorRegistrationResult::ok ||
        manager_.registerService(runtime_) != ecLunaMonitorRegistrationResult::ok ||
        manager_.registerService(logging_) != ecLunaMonitorRegistrationResult::ok)
    { return false; }
    setup_complete_ = true;
    return true;
}

void cLunaMonitorSystemServices::onTaskManagerCycle(
    ecTaskQueue queue, uint32_t callback_id)
{
    if (!setup_complete_ || queue != ecTaskQueue::processing) { return; }
    const uint32_t now_ms = manager_.runtimeMilliseconds();
    switch (callback_id)
    {
        case core_callback:
            core_.process(now_ms);
            break;
#if defined(CONFIG_LUNA_USB_SERVICE)
        case peer_core_callback:
            if (peer_ready_) peer_core_.process(now_ms);
            break;
#endif
        case health_callback: health_.process(now_ms); break;
        case runtime_callback: runtime_.process(now_ms); break;
        default: break;
    }
}
} // namespace nsLunaPLC::nsMonitor
