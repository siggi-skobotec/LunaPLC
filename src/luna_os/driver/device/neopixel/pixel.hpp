// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace nsLunaPLC::nsNeoPixel {
/** Requested RGB and the next pixel in physical wire order. */
struct sNeoPixel {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    sNeoPixel* next = nullptr;
};

} // namespace nsLunaPLC::nsNeoPixel
