// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "common/graphics/graphics.hpp"
#include "word_display.hpp"
#include "simulation.hpp"

namespace nsWordClock {
namespace gfx = nsGraphics;
using Scene = gfx::cScene<96>;

struct sPalette {
    gfx::sColor sun = gfx::rgb(140,255,37), shade = gfx::rgb(0,139,88);
    gfx::sColor water = gfx::rgb(0,143,255), background{};
    gfx::sColor action = gfx::rgb(255,134,30);
    // Optional stable row color, also used by fades and the monitor snapshot.
    gfx::sColor (*rowColor)(size_t row) = nullptr;
    // A vertical spectrum spans both LED roles, including action words.
    const sRgb (*spectrum)[7] = nullptr;
    // Optional constant with theme lifetime. Both LEDs use it exclusively for the logo.
    const gfx::sColor* logo = nullptr;
    gfx::sColor logoColor(size_t row, bool bottom) const noexcept
    {
        return logo ? *logo : wordColor(row,bottom);
    }
    gfx::sColor wordColor(size_t row, bool bottom, bool actionWord = false) const noexcept
    {
        if (spectrum) {
            const float position=float(2*row+bottom)/(2*matrixSide-1);
            const auto c=cRainbowTexture::gradient(*spectrum,position,false);
            return gfx::rgb(c.r,c.g,c.b);
        }
        if (rowColor) return rowColor(row);
        return actionWord ? action : (bottom ? shade : sun);
    }
};
struct sConfiguration {
    bool master = true, transitions = true, ambient = true;
    uint32_t durationMs = 10000, fadeMs = 2000;
    float washEnd = .35f, growthEnd = .90f;
    float brightness = 64.f/255.f;
    uint32_t seed = 0x71540;
};

struct sView {
    sSelection selection{};
    sPalette palette;
    bool active(size_t cell) const noexcept;
    gfx::sColor color(size_t cell, bool bottom) const noexcept;
};
struct sFrame {
    const sView& old;
    const sView& current;
    uint64_t ms;
    uint32_t elapsed, duration;
    bool transition, ambient;
    const sConfiguration& config;
};

struct sLetterObject {
    size_t cell;
    gfx::sBox bounds() const noexcept;
    gfx::sObject object(gfx::sMaterial material) const noexcept;
};
struct sWordObject {
    const sView* view;
    size_t id;
    size_t left, top;
    bool outgoingOnly;
    const sView* target;
    gfx::sObject object() noexcept;
};

// Themes live for the lifetime of the manager. advance owns all simulation
// writes. plan emits objects and borrows only stable state through row 15.
class vTheme {
public:
    virtual void reset(uint32_t seed) noexcept = 0;
    // A theme can close its timeline on a simulation event. Return the
    // maximum on reset and the settled duration after the event.
    virtual uint32_t duration(const sConfiguration& c) const noexcept { return c.durationMs; }
    virtual void advance(const sFrame&) noexcept = 0;
    virtual bool plan(const sFrame&, Scene&) noexcept = 0;
    virtual size_t peak() const noexcept = 0;
protected:
    ~vTheme() = default;
};

} // namespace nsWordClock
