// SPDX-License-Identifier: Apache-2.0
#include "cDewpointSettings.hpp"
#include "luna_os/driver/mcu/vLunaMcu.hpp"
#include <zephyr/device.h>
#include <zephyr/drivers/eeprom.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/crc.h>
#include <cerrno>
namespace nsL260009 {
namespace {
const device* const eeprom = DEVICE_DT_GET(DT_NODELABEL(dewpoint_eeprom));
int read(std::size_t offset, void* data, std::size_t size) {
    return device_is_ready(eeprom) ? eeprom_read(eeprom, offset, data, size) : -ENODEV;
}
int write(std::size_t offset, const void* data, std::size_t size) {
    return device_is_ready(eeprom) ? eeprom_write(eeprom, offset, data, size) : -ENODEV;
}
uint32_t microseconds() { return k_cyc_to_us_floor64(k_cycle_get_64()); }
}
void setupDewpointSettings(cDewpointSettings& store) noexcept {
    uint8_t id[16]{};
    const auto length = nsLunaPLC::platformMcu().uniqueId(id, sizeof(id));
    store.setup({read, write, microseconds}, crc32_ieee(id, length), length != 0U);
}
}
