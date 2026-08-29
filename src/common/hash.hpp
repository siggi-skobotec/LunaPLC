// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

namespace nsCommon
{
class cCrc32c final
{
public:
    constexpr cCrc32c() noexcept = default;
    void reset() noexcept { state_ = 0xFFFFFFFFU; }
    void update(uint8_t byte) noexcept
    {
        state_ ^= byte;
        for (uint8_t bit = 0U; bit < 8U; ++bit)
        {
            const uint32_t mask = 0U - (state_ & 1U);
            state_ = (state_ >> 1U) ^ (0x82F63B78U & mask);
        }
    }
    void update(const uint8_t* data, std::size_t size) noexcept
    {
        if (data == nullptr) { return; }
        for (std::size_t index = 0U; index < size; ++index) { update(data[index]); }
    }
    [[nodiscard]] uint32_t value() const noexcept { return state_ ^ 0xFFFFFFFFU; }
private:
    uint32_t state_ = 0xFFFFFFFFU;
};

[[nodiscard]] inline uint32_t crc32c(const uint8_t* data, std::size_t size) noexcept
{
    cCrc32c crc;
    crc.update(data, size);
    return crc.value();
}
} // namespace nsCommon
