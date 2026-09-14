// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace nsThermocouple {
/** Independent, two-page temperature correction. No allocation. Call only from
 * setup/Processing; adapters return zero on successful EEPROM read/write.
 * Blank/corrupt pages default to 0 K without writing; I/O errors fail loading.
 * A verified inactive-page write is required before changing the active value.
 * The CRC function is the existing Monitor CRC16, covering bytes 0..13. */
class TemperatureOffset {
public:
    float value = 0.0f;
    uint32_t revision = 0;
    static bool valid(float v) { return std::isfinite(v) && v >= -20 && v <= 20; }
    template<class Read, class Crc> bool load(Read read, Crc crc) {
        value = 0; revision = 0; active = -1;
        for (int slot = 0; slot < 2; ++slot) {
            uint8_t page[16]{};
            if (read(48 + slot * 16, page, sizeof(page)) != 0) return false;
            const uint32_t rev = u32(page + 4);
            if (validPage(page, crc) && (active < 0 || static_cast<int32_t>(rev - revision) > 0)) {
                active = slot; revision = rev; value = number(page + 8);
            }
        }
        return true;
    }
    template<class Read, class Write, class Crc> bool save(float next, Read read, Write write, Crc crc) {
        if (!valid(next)) return false;
        uint8_t page[16]{}, check[16]{};
        put(0x464f544c, page); put(revision + 1, page + 4);
        uint32_t bits; std::memcpy(&bits, &next, 4); put(bits, page + 8);
        const uint16_t sum = crc(page, 14); page[14] = sum; page[15] = sum >> 8;
        const int slot = active == 0 ? 1 : 0;
        if (write(48 + slot * 16, page, sizeof(page)) != 0 ||
            read(48 + slot * 16, check, sizeof(check)) != 0 ||
            std::memcmp(page, check, sizeof(page)) || !validPage(check, crc)) return false;
        active = slot; ++revision; value = next;
        return true;
    }
private:
    int active = -1;
    static uint32_t u32(const uint8_t* p) {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    static void put(uint32_t v, uint8_t* p) { for (int i=0; i<4; ++i) p[i] = v >> (8*i); }
    static float number(const uint8_t* p) { auto bits=u32(p); float f; std::memcpy(&f,&bits,4); return f; }
    template<class Crc> static bool validPage(const uint8_t* p, Crc crc) {
        return u32(p)==0x464f544c && valid(number(p+8)) &&
            crc(p,14)==(uint16_t(p[14]) | uint16_t(p[15])<<8);
    }
};
}
