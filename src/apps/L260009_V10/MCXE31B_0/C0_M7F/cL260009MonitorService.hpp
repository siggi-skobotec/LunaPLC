/*
 * LunaPLC 0.1.1 - L260009 application monitor service
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef APPS_L260009_V10_MCXE31B_0_C0_M7F_CL260009MONITORSERVICE_HPP_
#define APPS_L260009_V10_MCXE31B_0_C0_M7F_CL260009MONITORSERVICE_HPP_

#include "luna_os/monitor/cLunaMonitor.hpp"
#include "cDewpointSettings.hpp"

#include <atomic>
#include <cstdint>

namespace nsL260009
{
enum class ecM4LinkState : uint8_t { probing = 0U, online, offline };

namespace MonitorSubId
{
inline constexpr uint8_t sensor_snapshot = 0x01U;
inline constexpr uint8_t sensor_snapshot_request = 0x02U;
inline constexpr uint8_t can_bus_snapshot = 0x03U;
inline constexpr uint8_t can_bus_snapshot_request = 0x04U;
inline constexpr uint8_t settings_snapshot = 0x05U;
inline constexpr uint8_t settings_request = 0x06U;
inline constexpr uint8_t set_dewpoint_temperature = 0x14U;
inline constexpr uint8_t activate_sensor = 0x10U;
inline constexpr uint8_t deactivate_sensor = 0x11U;
inline constexpr uint8_t set_dewpoint_override = 0x12U;
inline constexpr uint8_t clear_dewpoint_override = 0x13U;
}

namespace MonitorSensorFlag
{
inline constexpr uint16_t powered = 1U << 0U;
inline constexpr uint16_t can_communication = 1U << 1U;
inline constexpr uint16_t process_values_valid = 1U << 2U;
inline constexpr uint16_t dewpoint_requested = 1U << 3U;
inline constexpr uint16_t dewpoint_condition_met = 1U << 4U;
inline constexpr uint16_t dewpoint_released = 1U << 5U;
inline constexpr uint16_t dewpoint_override = 1U << 6U;
inline constexpr uint16_t malfunction = 1U << 7U;
inline constexpr uint16_t temperature_valid = 1U << 8U;
}

enum class ecL260009MonitorCommand : uint8_t
{
    activate = 0U,
    deactivate,
	set_dewpoint_override,
	clear_dewpoint_override,
    set_dewpoint_temperature,
};

struct sDewpointMonitorSnapshot {
    sDewpointSettings settings{};
    uint32_t host_session = 0U;
    uint16_t sequence = 0U;
    bool has_result = false;
};

struct sL260009MonitorSnapshot
{
    uint8_t port = 0U;
    uint8_t sensor_state = 0U;
    uint16_t flags = 0U;
    int16_t temperature_tenths_c = 0;
    int16_t oxygen_tenths_percent = 0;
    int16_t nox_tenths_ppm = 0;
    uint16_t thermocouple_age_ms = UINT16_MAX;
    uint16_t can_age_ms = UINT16_MAX;
    uint32_t accepted_can_frames = 0U;
    /** P/H/N/O DATA1 states, least-significant pair first. */
    uint8_t report_status_bits = 0xFFU;
};

struct sL260009MonitorCanSnapshot
{
    uint8_t bus = 0U;
    uint8_t state = 0U;
    uint8_t transmit_error_counter = 0U;
    uint8_t receive_error_counter = 0U;
    uint32_t received_frames = 0U;
    uint32_t receive_drops = 0U;
    uint32_t transmitted_drw_frames = 0U;
    uint32_t transmit_errors = 0U;
    bool tx_pending = false;
    uint8_t recovery_state = 0U;
    uint32_t pending_age_ms = 0U;
    uint32_t maximum_pending_ms = 0U;
    uint32_t recovery_count = 0U;
    uint32_t recovery_errors = 0U;
    uint32_t ack_errors = 0U;
    int32_t last_tx_error = 0;
    uint32_t recovery_max_us = 0U;
    int32_t last_recovery_error = 0;
    uint8_t recovery_tx_counter = 0U;
    uint8_t recovery_rx_counter = 0U;
};

class vL260009MonitorOwner
{
public:
    virtual ~vL260009MonitorOwner() = default;
    /** FastRun-safe fixed mailbox publication. */
    [[nodiscard]] virtual bool enqueueMonitorCommand(
        ecL260009MonitorCommand command, uint8_t port) noexcept = 0;
    /** FastRun mailbox only. Persistence and readback run in Processing. */
    virtual bool enqueueDewpoint(int16_t, uint16_t, uint32_t) noexcept { return false; }
    virtual sDewpointMonitorSnapshot monitorSettings() const noexcept { return {}; }
    /** Processing-only immutable application/device snapshot. */
    [[nodiscard]] virtual bool monitorSnapshot(
        uint8_t port, uint32_t now_ms, sL260009MonitorSnapshot& snapshot) const noexcept = 0;
    /** Processing-only CAN controller/callback snapshot; never called from RX/FastRun. */
    [[nodiscard]] virtual bool monitorCanSnapshot(
        uint8_t bus, sL260009MonitorCanSnapshot& snapshot) const noexcept = 0;
};

struct sL260009MonitorDiagnostics
{
    uint32_t accepted_commands = 0U;
    uint32_t invalid_packets = 0U;
    uint32_t mailbox_full = 0U;
    uint32_t published_snapshots = 0U;
    uint32_t dropped_snapshots = 0U;
};

class cL260009MonitorService final : public nsLunaPLC::nsMonitor::vLunaMonitorService
{
public:
    [[nodiscard]] bool setup(
        vL260009MonitorOwner& owner,
        nsLunaPLC::nsMonitor::vLunaMonitorPublisher& publisher) noexcept;
    nsLunaPLC::nsMonitor::ecLunaMonitorProcessId processId() const noexcept override
    { return nsLunaPLC::nsMonitor::ecLunaMonitorProcessId::l260009; }
    nsLunaPLC::nsMonitor::sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {0x47U}; }
    void handlePacket(
        const nsLunaPLC::nsMonitor::sLunaMonitorPacketView& packet) noexcept override;
    /** Called by the owning App in its normal Processing phase. */
    void process(uint32_t now_ms) noexcept;
    [[nodiscard]] sL260009MonitorDiagnostics diagnostics() const noexcept;

private:
    void publishPort(uint8_t port, uint32_t now_ms) noexcept;
    void publishCanBus(uint8_t bus) noexcept;
    void publishSettings() noexcept;
    static void encode(const sL260009MonitorSnapshot& snapshot, uint8_t* payload) noexcept;
    vL260009MonitorOwner* owner_ = nullptr;
    nsLunaPLC::nsMonitor::vLunaMonitorPublisher* publisher_ = nullptr;
    std::atomic<uint16_t> pending_snapshot_ports_{0U};
    std::atomic<uint8_t> pending_can_buses_{0U};
    std::atomic<bool> pending_settings_{false};
    uint32_t next_publication_ms_ = 0U;
    uint8_t next_port_ = 2U;
    std::atomic<uint32_t> accepted_commands_{0U};
    std::atomic<uint32_t> invalid_packets_{0U};
    std::atomic<uint32_t> mailbox_full_{0U};
    uint32_t published_snapshots_ = 0U;
    uint32_t dropped_snapshots_ = 0U;
};
} // namespace nsL260009
#endif
