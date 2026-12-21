// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "theme.hpp"

namespace nsWordClock {

// One stream is one scene object. The agent owns its state through scanline 15.
// Times in the hit history are relative to the transition, in milliseconds.
class cDigitalRain final : public vTheme {
public:
    static constexpr gfx::sColor front{0,1,65.f/255};
    static constexpr gfx::sColor mid{0,153.f/255,34.f/255};
    static constexpr gfx::sColor back{0,59.f/255,13.f/255};
    struct Settings {
        static constexpr unsigned passes = 5;
        static constexpr unsigned durationMs = 20000, finalFrameMs = 40;
        unsigned whiteMs = 500, changeMs = 160, colorMs = 600;
        unsigned staggerMs = 2000, gapMinMs = 1350, gapMaxMs = 2600, taperMs = 480;
        unsigned speedMin = 5, speedMax = 10, tailMin = 3, tailMax = 7;
        unsigned dimmest = 205; // 0..255
    } config;
    void reset(uint32_t seed) noexcept override;
    void release() noexcept { streams_.clear(); }
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    uint32_t duration(const sConfiguration&) const noexcept override { return finish_; }
    size_t peak() const noexcept override { return streams_.peak(); }
    size_t active() const noexcept { return streams_.size(); }
    unsigned completed(size_t x) const noexcept { return columns_[x].complete; }
    unsigned passes(size_t cell) const noexcept { return cells_[cell].count; }
    float progress(size_t cell) const noexcept;
private:
    static constexpr unsigned perColumn = 6;
    struct Column { uint32_t next; unsigned complete, live; };
    struct Stream {
        uint32_t start;
        uint16_t period; // milliseconds per row
        uint8_t x, length, power, rows;
        bool passed;
    };
    struct Cell {
        uint16_t hit[Settings::passes];
        uint8_t count;
        void cross(uint32_t when) noexcept;
    };
    static gfx::sFragment word(const gfx::sSample&) noexcept;
    static gfx::sFragment trail(const gfx::sSample&) noexcept;
    unsigned random(unsigned lo, unsigned hi) noexcept;
    void sweep(uint32_t time) noexcept;
    void emit(size_t x, uint32_t time) noexcept;
    gfx::cRandom rng_;
    gfx::cPool<Stream,perColumn*matrixSide> streams_;
    Column columns_[matrixSide]{};
    Cell cells_[cellCount]{};
    const sView *old_ = nullptr, *current_ = nullptr;
    uint32_t time_ = 0, clear_ = 0, finish_ = UINT32_MAX;
    float toWhite_ = 0, toColor_ = 0;
};
} // namespace nsWordClock
