// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cThermocoupleHistory.hpp"
#include "cLaboratoryZero.hpp"
#include "cTemperatureOffset.hpp"
#include "luna_os/monitor/cLunaMonitor.hpp"
#include <atomic>
#include <zephyr/drivers/gpio.h>

struct device;
namespace nsThermocouple {
/** App-owned monitor. FastRun copies a single command mailbox only; Processing
 * owns history, publications and EEPROM. Borrowed objects live for all runtime.
 * EEPROM writes are rare explicit Processing operations, never ISR work.
 * Manual CAL GPIO is borrowed for runtime, assigned after GPIO setup. Only
 * Processing switches it; this path never modifies the stored/RAM zero.
 * Voltage diagnostics include settling values; normal temperature records do not. */
class Monitor final : public nsLunaPLC::nsMonitor::vLunaMonitorService {
public:
    History history{};
    float temperatureOffset() const noexcept { return offset.value; }
    const gpio_dt_spec* cal_pin = nullptr;
    bool measurementAllowed(uint32_t second) const noexcept { return !cal_enabled && second >= settle_until; }
    void observeVoltage(uint32_t second, float voltage, bool valid) noexcept {
        voltage_second = second; voltage_mv = valid ? voltage : NAN;
    }
    bool setup(nsLunaPLC::nsMonitor::cLunaMonitorManager&, const device*, float&) noexcept;
    nsLunaPLC::nsMonitor::ecLunaMonitorProcessId processId() const noexcept override {
        return static_cast<nsLunaPLC::nsMonitor::ecLunaMonitorProcessId>(0x80);
    }
    nsLunaPLC::nsMonitor::sLunaMonitorServiceCapabilities capabilities() const noexcept override { return {0x47}; }
    void handlePacket(const nsLunaPLC::nsMonitor::sLunaMonitorPacketView&) noexcept override;
    void process(uint32_t second) noexcept;
private:
    TemperatureOffset offset{};
    uint32_t offset_result = 0, offset_request = 0, offset_host = 0;
    void publishOffset() noexcept;
    LaboratoryZero lab{};
    bool labReady(uint32_t second) const noexcept;
    void publishLab(uint32_t second) noexcept;
    bool storeZero(float zero) noexcept;
    bool cal_enabled = false;
    uint32_t settle_until = 0, cal_host = 0, cal_id = 0, cal_result = 0, voltage_second = 0;
    float voltage_mv = NAN;
    void switchCal(bool enabled, uint32_t second) noexcept;
    void publishCal() noexcept;
    nsLunaPLC::nsMonitor::cLunaMonitorManager* manager = nullptr;
    const device* eeprom = nullptr;
    float* calibration = nullptr;
    uint32_t revision = 0, result = 0, request_id = 0, last_host = 0;
    uint16_t last_sequence = 0;
    bool sequence_valid = false;
    int active_slot = -1, cursor = 180;
    std::atomic<bool> live_request{false}, history_request{false}, pending{false};
    struct Command { uint32_t revision, cal, id, host; uint8_t sub; bool enabled; float offset = 0; } command{};
    bool publishRecord(uint8_t sub, const Record&) noexcept;
    void publishStatus() noexcept;
};
}
