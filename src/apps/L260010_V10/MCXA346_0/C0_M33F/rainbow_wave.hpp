// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "theme.hpp"

namespace nsWordClock {

// One full-screen material. The scene borrows its state through the last row.
class cRainbowWave final : public vTheme {
public:
    enum class Direction { upLeft, upRight, downLeft, downRight };
    struct Curve { float begin, end; };
    struct Settings {
        uint32_t transitionMs=12000, localMs=4000, holdPeriodMs=20000;
        Direction direction=Direction::upLeft;
        float bandWidth=.76f, intensity=1; // Fraction of the local interval, peak gain.
        sRgb palette[7]={{255,0,0},{255,112,0},{255,255,0},{0,255,0},
                         {0,255,255},{0,0,255},{171,0,255}};
        Curve fadeOut{0,.32f}, fadeIn{.68f,1};
        float glitter=.95f;
        unsigned holdRows=5;
        float holdMax=.15f;
        float holdCurve[matrixSide]={1,.60f,.40f,.25f,.10f}; // Bottom first.
    } config;
    void reset(uint32_t) noexcept override { yellow_=-1; }
    void fromYellowRow(float level) noexcept { yellow_=level; }
    uint32_t duration(const sConfiguration&) const noexcept override
    { return std::max(1u,config.transitionMs); }
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    size_t peak() const noexcept override { return 1; }
private:
    struct Spark {
        float u, v, light;
        gfx::sColor tint;
    };
    void prepareSparks(uint32_t elapsed, uint32_t total, float speed) noexcept;
    static gfx::sFragment shade(const gfx::sSample&) noexcept;
    gfx::sColor glow_[2*matrixSide-1]{};
    static constexpr unsigned interval=220, lifetime=600;
    static constexpr unsigned slots=(lifetime+interval-1)/interval;
    Spark sparks_[slots]{};
    unsigned count_=0;
    float center_=0, radius_=0, inverseWidth_=0, yellow_=-1;
    const sView *old_=nullptr, *current_=nullptr;
    float gain_[matrixSide]{};
};
} // namespace nsWordClock
