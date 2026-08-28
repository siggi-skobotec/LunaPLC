// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * Test-local host shim for the Zephyr CRC function used by common/hash.hpp.
 * Production code continues to use Zephyr; this file is included only by the
 * standalone host compile command documented with cDeSABStackTest.cpp.
 */

#include <cstddef>
#include <cstdint>


inline uint32_t crc32_c(
    uint32_t initial,
    const uint8_t* data,
    std::size_t size,
    bool first_packet,
    bool last_packet)
{
    (void)first_packet;
    (void)last_packet;

    uint32_t crc = ~initial;

    for (std::size_t index = 0U; index < size; ++index)
    {
        crc ^= data[index];

        for (uint8_t bit = 0U; bit < 8U; ++bit)
        {
            const uint32_t mask =
                static_cast<uint32_t>(
                    -static_cast<int32_t>(crc & 1U));

            crc = (crc >> 1U) ^ (0x82F63B78U & mask);
        }
    }

    return ~crc;
}
