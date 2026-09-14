// SPDX-License-Identifier: Apache-2.0
#include "cThermocoupleMonitor.hpp"
#include <cstring>
#include <zephyr/drivers/eeprom.h>
#include <zephyr/sys/byteorder.h>

namespace nsThermocouple {
using namespace nsLunaPLC::nsMonitor;
namespace {
// Two independent 16-byte EEPROM pages; legacy float at address zero is read
// only when neither versioned record is valid. CRC covers the complete body.
constexpr uint32_t magic = 0x3743544c;
float getFloat(const uint8_t* p) { uint32_t u = sys_get_le32(p); float f; std::memcpy(&f, &u, 4); return f; }
void putFloat(float f, uint8_t* p) { uint32_t u; std::memcpy(&u, &f, 4); sys_put_le32(u, p); }
bool validZero(float value) { return std::isfinite(value) && value >= 0 && value <= 2000; }
bool validPage(const uint8_t* p) {
    return sys_get_le32(p) == magic && validZero(getFloat(p + 8)) &&
        cLunaMonitorManager::crc16(p, 14) == sys_get_le16(p + 14);
}
}
bool Monitor::setup(cLunaMonitorManager& owner, const device* storage, float& zero) noexcept {
    manager = &owner; eeprom = storage; calibration = &zero;
    if (!device_is_ready(eeprom)) return false;
    for (int slot = 0; slot < 2; ++slot) {
        uint8_t page[16]{};
        if (eeprom_read(eeprom, 16 + slot * 16, page, sizeof(page)) != 0) return false;
        const uint32_t rev = sys_get_le32(page + 4);
        if (validPage(page) && (active_slot < 0 || static_cast<int32_t>(rev - revision) > 0)) {
            active_slot = slot; revision = rev; zero = getFloat(page + 8);
        }
    }
    if (active_slot < 0) {
        if (eeprom_read(eeprom, 0, &zero, sizeof(zero)) != 0) return false;
        if (!validZero(zero)) zero = baseline;
    }
    return offset.load([&](int address, uint8_t* data, size_t size) {
        return eeprom_read(eeprom, address, data, size);
    }, cLunaMonitorManager::crc16);
}
void Monitor::handlePacket(const sLunaMonitorPacketView& packet) noexcept {
    if (packet.sub_id == 2 && packet.payload.size == 0) { live_request.store(true); return; }
    if (packet.sub_id == 4 && packet.payload.size == 0) { history_request.store(true); return; }
    if (!packet.host_session_id) return;
    if (!((packet.sub_id == 0x12 && packet.payload.size == 12) ||
          (packet.sub_id == 0x13 && packet.payload.size == 12) ||
          (packet.sub_id == 0x11 && packet.payload.size == 5 && packet.payload.data[4] <= 1))) return;
    if (last_host != packet.host_session_id) { last_host = packet.host_session_id; sequence_valid = false; }
    if (sequence_valid && static_cast<int16_t>(packet.sender_sequence - last_sequence) <= 0) return;
    last_sequence = packet.sender_sequence; sequence_valid = true;
    if (pending.load(std::memory_order_acquire)) return;
    const auto* p = packet.payload.data;
    if (packet.sub_id == 0x11)
        command = {0, 0, sys_get_le32(p), packet.host_session_id, 0x11, p[4] != 0};
    else if (packet.sub_id == 0x13)
        command = {sys_get_le32(p), 0, sys_get_le32(p + 4), packet.host_session_id, 0x13, false, getFloat(p + 8)};
    else
        command = {sys_get_le32(p), sys_get_le32(p + 4), sys_get_le32(p + 8), packet.host_session_id, 0x12, false};
    pending.store(true, std::memory_order_release);
}
bool Monitor::publishRecord(uint8_t sub, const Record& record) noexcept {
    uint8_t data[80]{};
    sys_put_le32(record.end, data); sys_put_le32(record.count, data + 4);
    const double fields[] = {record.signal, record.board, record.a, record.b, record.aa,
                            record.bb, record.ab, record.ta, record.tb};
    for (unsigned i = 0; i < 9; ++i) {
        uint64_t bits; std::memcpy(&bits, &fields[i], 8); sys_put_le64(bits, data + 8 + 8 * i);
    }
    return manager->tryPublish(processId(), sub, {data, sizeof(data)}) == ecLunaMonitorTxResult::accepted;
}
void Monitor::publishStatus() noexcept {
    uint8_t data[20]{};
    putFloat(*calibration, data); sys_put_le32(revision, data + 4);
    sys_put_le32(result, data + 8); sys_put_le32(request_id, data + 12);
    sys_put_le32(history.live.count ? history.live.end : 0, data + 16);
    (void)manager->tryPublish(processId(), 5, {data, sizeof(data)});
}
void Monitor::publishOffset() noexcept {
    uint8_t data[20]{};
    putFloat(offset.value, data); sys_put_le32(offset.revision, data + 4);
    sys_put_le32(offset_result, data + 8); sys_put_le32(offset_request, data + 12);
    sys_put_le32(offset_host, data + 16);
    (void)manager->tryPublish(processId(), 8, {data, sizeof(data)});
}
void Monitor::switchCal(bool enabled, uint32_t second) noexcept {
    lab.abort();
    if (!cal_pin || gpio_pin_set_dt(cal_pin, enabled ? 1 : 0) != 0) { cal_result = 3; return; }
    cal_enabled = enabled; cal_result = 1;
    settle_until = second + 3; // discard transition and ADC averaging intervals
    voltage_mv = NAN;
    history.live = {}; history.accumulator = {};
}
void Monitor::publishCal() noexcept {
    uint8_t data[20]{};
    sys_put_le32(voltage_second, data); sys_put_le32(cal_enabled, data + 4);
    sys_put_le32(cal_result, data + 8); sys_put_le32(cal_id, data + 12);
    putFloat(voltage_mv, data + 16);
    (void)manager->tryPublish(processId(), 6, {data, sizeof(data)});
}
bool Monitor::labReady(uint32_t second) const noexcept {
    return cal_enabled && cal_result == 1 && !lab.active() && second >= settle_until &&
        voltage_second == second && validZero(voltage_mv) &&
        manager->isClientInterested(processId()) && cal_host == manager->hostSessionId();
}
void Monitor::publishLab(uint32_t second) noexcept {
    uint8_t data[24]{};
    sys_put_le32(lab.request, data); sys_put_le32(lab.result, data + 4);
    sys_put_le32(lab.count, data + 8); sys_put_le32(LaboratoryZero::target, data + 12);
    sys_put_le32(labReady(second), data + 16);
    putFloat(lab.count ? static_cast<float>(lab.mean) : NAN, data + 20);
    (void)manager->tryPublish(processId(), 7, {data, sizeof(data)});
}
bool Monitor::storeZero(float zero) noexcept {
    result = 3;
    if (!validZero(zero)) return false;
    uint8_t page[16]{}, check[16]{};
    sys_put_le32(magic, page); sys_put_le32(revision + 1, page + 4);
    putFloat(zero, page + 8);
    sys_put_le16(cLunaMonitorManager::crc16(page, 14), page + 14);
    const int slot = active_slot == 0 ? 1 : 0;
    if (eeprom_write(eeprom, 16 + slot * 16, page, sizeof(page)) != 0 ||
        eeprom_read(eeprom, 16 + slot * 16, check, sizeof(check)) != 0 ||
        std::memcmp(page, check, sizeof(page)) != 0 || !validPage(check)) return false;
    *calibration = zero; ++revision; active_slot = slot; result = 1;
    return true;
}
void Monitor::process(uint32_t second) noexcept {
    if (cal_enabled && (cal_host != manager->hostSessionId() || !manager->isClientInterested(processId())))
        switchCal(false, second);
    if (pending.load(std::memory_order_acquire)) {
        const auto work = command;
        pending.store(false, std::memory_order_release);
        if (work.sub == 0x11) {
            cal_id = work.id; cal_result = 2;
            if (work.host == manager->hostSessionId() && manager->isClientInterested(processId())) {
                cal_host = work.host;
                switchCal(work.enabled, second);
            }
            publishCal();
        } else if (work.sub == 0x13) {
            offset_request = work.id; offset_host = work.host; offset_result = 2;
            if (work.host == manager->hostSessionId() && manager->isClientInterested(processId()) &&
                work.revision == offset.revision && !cal_enabled && !lab.active() &&
                second >= settle_until && TemperatureOffset::valid(work.offset)) {
                const bool stored = offset.save(work.offset,
                    [&](int address, uint8_t* data, size_t size) { return eeprom_read(eeprom, address, data, size); },
                    [&](int address, const uint8_t* data, size_t size) { return eeprom_write(eeprom, address, data, size); },
                    cLunaMonitorManager::crc16);
                offset_result = stored ? 1 : 3;
            }
            publishOffset();
        } else if (!lab.active()) {
            lab.request = work.id; lab.result = 3; lab.count = 0; lab.mean = 0;
            if (work.host == manager->hostSessionId() && work.revision == revision &&
                work.cal == cal_id && labReady(second))
                lab.start(work.id, work.host, second);
            publishLab(second);
        }
    }
    if (lab.active()) {
        if (!cal_enabled || cal_host != lab.host || lab.host != manager->hostSessionId() ||
            !manager->isClientInterested(processId()) || second - lab.last > 1) {
            lab.abort();
        } else if (voltage_second > lab.last && lab.sample(voltage_second, voltage_mv)) {
            request_id = lab.request;
            const bool stored = storeZero(static_cast<float>(lab.mean));
            lab.result = stored ? 2 : 4;
            publishStatus();
        }
    }
    if (live_request.exchange(false)) {
        publishCal();
        publishLab(second);
        (void)publishRecord(1, history.live);
        publishStatus();
        publishOffset();
    }
    if (history_request.exchange(false)) cursor = 0;
    if (cursor < 180 && manager->isClientInterested(processId())) {
        const auto& record = history.records[cursor];
        if (record.count == 0 || publishRecord(3, record)) ++cursor;
    }
}
}
