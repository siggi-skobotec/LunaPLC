/*
 * LunaPLC 0.1.1 - common Luna Monitor services
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef LUNA_OS_MONITOR_CLUNAMONITORSERVICES_HPP_
#define LUNA_OS_MONITOR_CLUNAMONITORSERVICES_HPP_

#include "cLunaMonitor.hpp"
#include "luna_os/core/cTaskManager.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace nsLunaPLC { class cLuna; }

namespace nsLunaPLC::nsMonitor
{
class cLunaMonitorLoggingService;
struct sLunaMonitorMemorySnapshot
{
    bool valid = false;
    uint32_t free_bytes = 0U;
    uint32_t total_bytes = 0U;
};

using tLunaMonitorMemoryProvider = sLunaMonitorMemorySnapshot (*)(void*) noexcept;

struct sLunaMonitorIdentity
{
    uint32_t application_id = 0U;
    const char* application_name = "unknown";
    const char* build_identity = "unknown";
    const char* firmware_version = "unknown";
};

/** Counts supplied by hardware owners, not registry population or sensor count.
 * UINT16_MAX means unavailable. Provider runs in Processing, no allocations. */
struct sLunaMonitorResources { uint16_t uart = UINT16_MAX, i2c = UINT16_MAX, can = UINT16_MAX; };
using tLunaMonitorResourceProvider = sLunaMonitorResources (*)(void*) noexcept;

struct sLunaMonitorSystemSetup
{
    sLunaMonitorIdentity identity{};
    uint32_t target_session_id = 0U;
    tLunaMonitorMemoryProvider memory_provider = nullptr;
    void* memory_context = nullptr;
    tLunaMonitorResourceProvider resource_provider = nullptr;
    void* resource_context = nullptr;
};

namespace CoreSubId
{
inline constexpr uint8_t target_heartbeat = 0x01U;
inline constexpr uint8_t manifest_request = 0x02U;
inline constexpr uint8_t manifest_snapshot = 0x03U;
inline constexpr uint8_t identity_request = 0x04U;
inline constexpr uint8_t identity_snapshot = 0x05U;
inline constexpr uint8_t metadata_request = 0x0BU;
inline constexpr uint8_t metadata_snapshot = 0x0CU;
inline constexpr uint8_t mcu_request = 0x0DU;
inline constexpr uint8_t mcu_snapshot = 0x0EU;
inline constexpr uint8_t rtc_request = 0x0FU;
inline constexpr uint8_t rtc_snapshot = 0x10U;
inline constexpr uint8_t rtc_set = 0x11U;
inline constexpr uint8_t rtc_set_result = 0x12U;
inline constexpr uint8_t rtc_acknowledge_fault = 0x13U;
inline constexpr uint8_t rx_pause = 0x06U;
inline constexpr uint8_t rx_resume = 0x07U;
inline constexpr uint8_t host_heartbeat = 0x08U;
}

namespace HealthSubId
{
inline constexpr uint8_t snapshot = 0x01U;
inline constexpr uint8_t snapshot_request = 0x02U;
}

namespace RuntimeSubId
{
inline constexpr uint8_t summary = 0x01U;
inline constexpr uint8_t summary_request = 0x02U;
inline constexpr uint8_t entry_request = 0x03U;
inline constexpr uint8_t entry_snapshot = 0x04U;
inline constexpr uint8_t interrupt_request = 0x05U;
inline constexpr uint8_t interrupt_snapshot = 0x06U;
inline constexpr uint8_t monitor_service_request = 0x07U;
inline constexpr uint8_t monitor_service_snapshot = 0x08U;
}

namespace LoggingSubId
{
inline constexpr uint8_t zephyr_text = 0x01U;
inline constexpr uint8_t luna_event = 0x02U;
}

struct sLunaMonitorServiceCounters
{
    uint32_t invalid_packets = 0U;
    uint32_t published = 0U;
    uint32_t dropped = 0U;
};

class cLunaMonitorCoreService final : public vLunaMonitorService
{
public:
    cLunaMonitorCoreService(cLunaMonitorManager& manager, cLuna& luna) noexcept;
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::core; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {0x75U}; } // bit 4 metadata, bit 5 MCU/watchdog, bit 6 RTC snapshot/set.
    void handlePacket(const sLunaMonitorPacketView& packet) noexcept override;
    void setup(const sLunaMonitorSystemSetup& setup) noexcept;
    void process(uint32_t now_ms) noexcept;
    const sLunaMonitorServiceCounters& diagnostics() const noexcept { return diagnostics_; }

private:
    void publishHeartbeat() noexcept;
    void publishManifest(uint16_t request_sequence) noexcept;
    void publishIdentity(uint16_t request_sequence) noexcept;
    void publishMetadata(uint16_t request_sequence) noexcept;
    void publishMcu(uint16_t request_sequence) noexcept;
    void publishRtc(uint16_t request_sequence) noexcept;
    void processRtcSet() noexcept;
    void processFlowControl() noexcept;
    [[nodiscard]] bool acceptHostSequence(uint32_t session, uint16_t sequence) noexcept;

    cLunaMonitorManager& manager_;
    cLuna& luna_;
    sLunaMonitorSystemSetup setup_{};
    uint32_t next_heartbeat_ms_ = 0U;
    std::array<uint8_t, 16U> hardware_uid_{};
    uint8_t hardware_uid_size_ = 0U;
    std::atomic<uint32_t> manifest_request_{UINT32_MAX};
    std::atomic<uint32_t> identity_request_{UINT32_MAX};
    std::atomic<uint32_t> metadata_request_{UINT32_MAX};
    std::atomic<uint32_t> mcu_request_{UINT32_MAX};
    std::atomic<uint32_t> rtc_request_{UINT32_MAX};
    // Input and Processing share the one Luna scheduler thread. Capture only in Input.
    bool rtc_set_pending_=false,rtc_ack_pending_=false;
    bool rtc_acknowledge_fault_=false;
    uint16_t rtc_set_sequence_=0;
    uint32_t rtc_set_host_=0,rtc_set_target_=0;
    int64_t rtc_set_timestamp_=0;
    uint64_t rtc_deadline_ms_=0;
    uint8_t rtc_set_result_=0;
    uint32_t last_host_session_ = 0U;
    uint16_t last_host_sequence_ = 0U;
    bool host_sequence_valid_ = false;
    sLunaMonitorServiceCounters diagnostics_{};
};

class cLunaMonitorHealthService final : public vLunaMonitorService
{
public:
    cLunaMonitorHealthService(cLunaMonitorManager& manager, cLuna& luna) noexcept;
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::system_health; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {0x05U}; }
    void handlePacket(const sLunaMonitorPacketView& packet) noexcept override;
    void setup(const sLunaMonitorSystemSetup& setup) noexcept { setup_ = setup; }
    void setLoggingService(cLunaMonitorLoggingService& service) noexcept
    { logging_ = &service; }
    void process(uint32_t now_ms) noexcept;
    const sLunaMonitorServiceCounters& diagnostics() const noexcept { return diagnostics_; }

private:
    void publishSnapshot(uint16_t request_sequence) noexcept;
    cLunaMonitorManager& manager_;
    cLuna& luna_;
    sLunaMonitorSystemSetup setup_{};
    cLunaMonitorLoggingService* logging_ = nullptr;
    std::atomic<uint32_t> request_{UINT32_MAX};
    uint32_t next_publication_ms_ = 0U;
    sLunaMonitorServiceCounters diagnostics_{};
};

class cLunaMonitorRuntimeService final : public vLunaMonitorService
{
public:
    cLunaMonitorRuntimeService(cLunaMonitorManager& manager, cLuna& luna) noexcept;
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::runtime; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {0x05U}; }
    void handlePacket(const sLunaMonitorPacketView& packet) noexcept override;
    void process(uint32_t now_ms) noexcept;
    const sLunaMonitorServiceCounters& diagnostics() const noexcept { return diagnostics_; }

private:
    void publishSummary(uint16_t request_sequence) noexcept;
    void publishEntry(uint16_t request_sequence, uint16_t index) noexcept;
    void publishInterrupt(uint16_t request_sequence, uint16_t index) noexcept;
    void publishMonitorService(uint16_t request_sequence, uint16_t index) noexcept;
    cLunaMonitorManager& manager_;
    cLuna& luna_;
    std::atomic<uint32_t> summary_request_{UINT32_MAX};
    std::atomic<uint32_t> entry_request_{UINT32_MAX};
    std::atomic<uint32_t> interrupt_request_{UINT32_MAX};
    std::atomic<uint32_t> monitor_request_{UINT32_MAX};
    uint32_t next_summary_ms_ = 0U;
    uint32_t next_detail_ms_ = 0U;
    uint16_t next_entry_ = 0U;
    sLunaMonitorServiceCounters diagnostics_{};
};

class cLunaMonitorLoggingService final : public vLunaMonitorService
{
public:
    explicit cLunaMonitorLoggingService(cLunaMonitorManager& manager) noexcept
        : manager_(manager) {}
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::logging; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {0x0CU}; }
    void handlePacket(const sLunaMonitorPacketView&) noexcept override
    { invalid_packets_.fetch_add(1U, std::memory_order_relaxed); }
    [[nodiscard]] ecLunaMonitorTxResult publishText(
        const uint8_t* data, std::size_t size) noexcept;
    [[nodiscard]] sLunaMonitorServiceCounters diagnostics() const noexcept;

private:
    cLunaMonitorManager& manager_;
    std::array<uint8_t, 132U> payload_{};
    std::atomic_flag gate_ = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> invalid_packets_{0U};
    std::atomic<uint32_t> published_{0U};
    std::atomic<uint32_t> dropped_{0U};
};

class cLunaMonitorSystemServices final : public cvCycleCallback
{
public:
    enum : uint32_t { core_callback = 1U, health_callback = 2U, runtime_callback = 3U,
                     peer_core_callback = 4U };
    cLunaMonitorSystemServices(cLunaMonitorManager& manager, cLuna& luna) noexcept;
    [[nodiscard]] bool setup(const sLunaMonitorSystemSetup& setup) noexcept;
    [[nodiscard]] bool setupPeer(nsCommunicationBuffer::vUARTByteChannel& channel,
        const sLunaMonitorSystemSetup& setup) noexcept;
    void onTaskManagerCycle(ecTaskQueue queue, uint32_t callback_id) override;
    cLunaMonitorLoggingService& logging() noexcept { return logging_; }

private:
    cLunaMonitorManager& manager_;
    cLunaMonitorCoreService core_;
    cLunaMonitorHealthService health_;
    cLunaMonitorRuntimeService runtime_;
    cLunaMonitorLoggingService logging_;
    bool setup_complete_ = false;
#if defined(CONFIG_LUNA_USB_SERVICE)
    cLunaMonitorManager peer_manager_{};
    cLunaMonitorCoreService peer_core_;
    bool peer_ready_ = false;
#endif
};
} // namespace nsLunaPLC::nsMonitor

#endif
