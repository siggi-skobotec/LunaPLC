// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "block_fall.hpp"

namespace nsWordClock {

// One group at a time. The scene borrows the four placements until the last
// scanline. A null palette selects individual green letters.
class cFallingBackground {
public:
    void clear() noexcept { next_=0; count_=0; }
    void advance(uint64_t now, unsigned remainingMs, uint32_t seed,
                 const blocks::Config* palette) noexcept;
    bool plan(Scene&) const noexcept;
    unsigned count() const noexcept { return count_; }
    bool pieces() const noexcept { return pieces_; }
private:
    struct Drop {
        const blocks::Shape* shape;
        gfx::sColor color;
        unsigned delay, period, x;
        int top;
        float fraction;
    } drops_[4]{};
    static gfx::sFragment sample(const gfx::sSample&) noexcept;
    void launch(const blocks::Config*) noexcept;
    unsigned interval() noexcept { return 10000+20*(rng_.next()%501); }
    gfx::cRandom rng_;
    uint64_t next_=0, start_=0;
    unsigned count_=0, duration_=0;
    bool pieces_=false;
};
} // namespace nsWordClock
