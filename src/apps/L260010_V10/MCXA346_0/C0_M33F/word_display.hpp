// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "display_layout.hpp"
#include <cstddef>

namespace nsWordClock {

constexpr size_t matrixSide = 15;
constexpr size_t cellCount = matrixSide * matrixSide;
constexpr size_t pixelCount = cellCount * 2;

struct sRgb { uint8_t r, g, b; };

enum class ecLedRole : uint8_t { top, bottom };
struct sTexturePoint {
    uint64_t elapsedMs;
    size_t position;
    size_t length;
    ecLedRole role;
};

class vTexture {
public:
    virtual ~vTexture() = default;
    virtual sRgb sample(const sTexturePoint&) const noexcept = 0;
};

class vShader {
public:
    virtual ~vShader() = default;
    virtual sRgb filter(sRgb input, const sTexturePoint&) const noexcept = 0;
};

class cSolidTexture final : public vTexture {
public:
    explicit constexpr cSolidTexture(sRgb color) noexcept : color_(color) {}
    sRgb sample(const sTexturePoint&) const noexcept override { return color_; }
private:
    sRgb color_;
};

class cRainbowTexture final : public vTexture {
public:
    sRgb sample(const sTexturePoint&) const noexcept override;
    // Sample a single spectrum or a seamless repeating palette, in turns.
    static sRgb gradient(const sRgb (&palette)[7], float phase, bool repeat) noexcept;
};

class cBreathTexture final : public vTexture {
public:
    explicit constexpr cBreathTexture(sRgb color) noexcept : color_(color) {}
    static uint8_t level(const sTexturePoint&) noexcept;
    sRgb sample(const sTexturePoint&) const noexcept override;
private:
    sRgb color_;
};

class cFlickerShader final : public vShader {
public:
    sRgb filter(sRgb input, const sTexturePoint&) const noexcept override;
};

class cFireShader final : public vShader {
public:
    // Reuse the three time divisions across all samples of a frame.
    struct sTime { uint32_t step, fraction; };
    struct sFrame { sTime top, bottom, ember; };
    static sFrame prepare(uint64_t ms) noexcept;
    static sRgb shade(sRgb input, const sFrame&, size_t cell, bool bottom) noexcept;
    sRgb filter(sRgb input, const sTexturePoint&) const noexcept override;
};

enum class ecDisplayMode : uint8_t { clock, setup, logo, simulation };
inline constexpr size_t wordCount = sizeof(layout::offsets) / sizeof(*layout::offsets) - 1;
struct sSelection {
    int8_t owner[cellCount];
    uint64_t words, actions;
    ecDisplayMode mode;
    int minute;
};

class cWordDisplay {
public:
    static constexpr int noTime = -1;
    cWordDisplay() noexcept;
    void select(int minute, ecDisplayMode mode = ecDisplayMode::clock, unsigned second = 0) noexcept;
    unsigned remainingMs() const noexcept { return remainingMs_; }
    bool planningWindow() const noexcept { return planningWindow_; }
    const sSelection& selection() const noexcept { return state_; }
    bool beforeChange() const noexcept { return beforeChange_; }
    void capture(sSelection& out) const noexcept { out = state_; }
private:
    void assign(uint64_t mask) noexcept;
    sSelection state_{};
    unsigned remainingMs_ = 0;
    bool beforeChange_ = false, planningWindow_ = false;
};

} // namespace nsWordClock
