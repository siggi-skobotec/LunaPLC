// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstddef>

namespace nsL260009 {
struct sDewpointSettings {
    int16_t temperature_c = 140;
    bool persisted = false;
    int32_t error = 0;
    uint32_t writes = 0, failures = 0, maximum_us = 0;
};
/** Small project-specific store, not the future generic EEPROM API.
 * Exclusive Setup/Processing owner. Never call from ISR/FastRun.
 * Backend operations must have finite timeouts. No runtime allocation.
 * Failed saves keep the previous active threshold; persisted becomes false
 * because a failed write can have modified nonvolatile storage partially.
 */
class cDewpointSettings {
public:
    struct Backend {
        int (*read)(std::size_t, void*, std::size_t);
        int (*write)(std::size_t, const void*, std::size_t);
        uint32_t (*microseconds)();
    };
    void setup(Backend backend, uint32_t identity_crc, bool identity_valid) noexcept;
    bool save(int16_t temperature) noexcept;
    const sDewpointSettings& snapshot() const noexcept { return state_; }
    static constexpr bool valid(int value) noexcept { return value >= 30 && value <= 500; }
private:
    int writeVerified(std::size_t offset, const uint8_t* bytes, std::size_t size) noexcept;
    bool store(int16_t temperature) noexcept;
    void finish(uint32_t started, int error) noexcept;
    Backend backend_{};
    sDewpointSettings state_{};
    uint32_t identity_ = 0;
    bool identity_valid_ = false, marker_valid_ = false;
};
/** Zephyr M24C01 binding and platform unique-ID CRC. Setup only. */
void setupDewpointSettings(cDewpointSettings&) noexcept;
}
