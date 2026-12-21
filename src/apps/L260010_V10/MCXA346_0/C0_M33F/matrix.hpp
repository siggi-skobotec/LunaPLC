// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "animation.hpp"

namespace nsWordClock {

// One byte of channel data encodes to exactly Bits bytes. Both supported
// profiles use GRB. The caller validates this against the device tree.
template<unsigned Bits, unsigned Zero, unsigned One>
class cMatrix {
public:
    static_assert(Bits >= 3 && Bits <= 8 && Zero < (1u<<Bits) && One < (1u<<Bits));
    static constexpr size_t bytes = pixelCount*3*Bits;
    static constexpr size_t samples = matrixSide*2;
    void setup() noexcept
    {
        // Serpentine columns reverse both row order and LED roles.
        for (size_t i = 0; i < pixelCount; ++i) {
            const size_t column = (i/2)%matrixSide;
            const size_t offset = (i/2)/matrixSide*2 + i%2;
            wire_[i] = column*samples + (column%2 ? samples-1-offset : offset);
        }
        for (unsigned c = 0; c < 256; ++c) {
            uint64_t value = 0;
            for (unsigned bit = 128; bit; bit >>= 1)
                value = (value<<Bits) | ((c & bit) ? One : Zero);
            for (unsigned b = 0; b < Bits; ++b)
                encoded_[c][Bits-1-b] = uint8_t(value>>(8*b));
        }
    }
    void row(const Scene& scene, size_t y, float level, uint8_t* output, bool& lit) noexcept
    {
        for (size_t i = 0; i < samples; ++i)
            positions_[i] = {float(i/2)+.5f,y+(i%2 ? .75f : .25f)};
        scene.rasterize(positions_,colors_,samples);
        for (size_t i = 0; i < samples; ++i) {
            auto* p = output+wire_[y*samples+i]*3*Bits;
            auto channel = [&](float value) {
                const auto c = uint8_t(gfx::unit(value*level)*255.f+.5f);
                lit |= c != 0;
                p = std::copy_n(encoded_[c],Bits,p);
            };
            const auto c = colors_[i];
            channel(c.g);
            channel(c.r);
            channel(c.b);
        }
    }
private:
    uint16_t wire_[pixelCount]{};
    uint8_t encoded_[256][Bits]{};
    gfx::sVec positions_[samples]{};
    gfx::sColor colors_[samples]{};
};
} // namespace nsWordClock
