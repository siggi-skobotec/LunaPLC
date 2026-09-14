// SPDX-License-Identifier: Apache-2.0
#include "cDewpointSettings.hpp"
#include <cerrno>
#include <cstring>

namespace nsL260009 {
int cDewpointSettings::writeVerified(std::size_t offset, const uint8_t* bytes,
                                    std::size_t size) noexcept {
    uint8_t actual[4]{};
    int rc = backend_.write(offset, bytes, size);
    ++state_.writes;
    if (rc == 0) { rc = backend_.read(offset, actual, size); }
    return rc != 0 ? rc : (std::memcmp(bytes, actual, size) == 0 ? 0 : -EIO);
}
void cDewpointSettings::finish(uint32_t started, int error) noexcept {
    const uint32_t elapsed = backend_.microseconds() - started;
    if (elapsed > state_.maximum_us) { state_.maximum_us = elapsed; }
    state_.error = error;
    if (error != 0) { ++state_.failures; }
}
void cDewpointSettings::setup(Backend backend, uint32_t identity, bool valid_id) noexcept {
    backend_ = backend; identity_ = identity; identity_valid_ = valid_id;
    const uint32_t started = backend_.microseconds();
    if (!valid_id) { finish(started, -ENODATA); return; }
    uint8_t bytes[6]{};
    const int rc = backend_.read(0U, bytes, sizeof(bytes));
    if (rc != 0) { finish(started, rc); return; }
    const uint32_t marker = uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8U) |
        (uint32_t(bytes[2]) << 16U) | (uint32_t(bytes[3]) << 24U);
    marker_valid_ = marker == identity_;
    const int16_t temperature = static_cast<int16_t>(bytes[4] | (uint16_t(bytes[5]) << 8U));
    if (marker_valid_ && valid(temperature)) {
        state_.temperature_c = temperature; state_.persisted = true;
        finish(started, 0); return;
    }
    (void)store(140);
    finish(started, state_.error);
}
bool cDewpointSettings::store(int16_t temperature) noexcept {
    uint8_t value[2] = {static_cast<uint8_t>(temperature), static_cast<uint8_t>(temperature >> 8)};
    int rc = writeVerified(4U, value, sizeof(value));
    if (rc == 0 && !marker_valid_) {
        uint8_t marker[4] = {static_cast<uint8_t>(identity_), static_cast<uint8_t>(identity_ >> 8U),
            static_cast<uint8_t>(identity_ >> 16U), static_cast<uint8_t>(identity_ >> 24U)};
        rc = writeVerified(0U, marker, sizeof(marker));
        marker_valid_ = rc == 0;
    }
    state_.error = rc;
    if (rc == 0) { state_.temperature_c = temperature; state_.persisted = true; }
    else { state_.persisted = false; }
    return rc == 0;
}
bool cDewpointSettings::save(int16_t temperature) noexcept {
    const uint32_t started = backend_.microseconds();
    if (!valid(temperature)) { finish(started, -ERANGE); return false; }
    if (!identity_valid_) { finish(started, -ENODATA); return false; }
    if (state_.persisted && temperature == state_.temperature_c) {
        finish(started, 0); return true;
    }
    const bool success = store(temperature);
    finish(started, state_.error);
    return success;
}
}
