// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <cmath>

#include "word_display.hpp"

namespace nsWordClock {
namespace {

constexpr uint32_t hueSteps = 6 * 256;
constexpr uint32_t rainbowPeriodMs = 9000;
constexpr uint32_t flickerIntervalMs = 75;
constexpr uint32_t flameIntervalMs = 150;
constexpr uint32_t flameRiseMs = 65;
constexpr uint32_t emberIntervalMs = 70;
sRgb rainbow(size_t index, size_t length, uint64_t elapsedMs) noexcept
{
    const uint32_t travel = (elapsedMs % rainbowPeriodMs) * hueSteps / rainbowPeriodMs;
    const uint32_t hue = (index * hueSteps / length + travel) % hueSteps;
    const auto rising = static_cast<uint8_t>(hue % 256);
    const auto falling = static_cast<uint8_t>(255 - rising);

    switch (hue / 256) {
        case 0: return {255, rising, 0};
        case 1: return {falling, 255, 0};
        case 2: return {0, 255, rising};
        case 3: return {0, falling, 255};
        case 4: return {rising, 0, 255};
        default: return {255, 0, falling};
    }
}

uint32_t noiseSample(uint32_t step, uint32_t seed) noexcept
{
    uint32_t hash = step ^ ((seed + 1U) * 0x9E3779B9U);
    hash ^= hash >> 16;
    hash *= 0x7FEB352DU;
    hash ^= hash >> 15;
    return hash;
}

cFireShader::sTime noiseTime(uint64_t ms, uint32_t interval) noexcept
{
    return {uint32_t(ms / interval), uint32_t(ms % interval)};
}

uint32_t noise(size_t seed, cFireShader::sTime time, uint32_t intervalMs, uint32_t range) noexcept
{
    const auto [step, fraction] = time;
    const uint32_t current = noiseSample(step, seed) % range;
    const uint32_t next = noiseSample(step + 1, seed) % range;
    return (current * (intervalMs - fraction) + next * fraction) / intervalMs;
}

uint8_t scaleChannel(uint32_t channel, uint32_t level) noexcept
{
    return (channel * level + 127) / 255;
}

sRgb scale(sRgb color, uint32_t level) noexcept
{
    return {scaleChannel(color.r, level), scaleChannel(color.g, level), scaleChannel(color.b, level)};
}

uint8_t mixChannel(uint32_t base, uint32_t warm, uint32_t amount) noexcept
{
    return (base * (255 - amount) + warm * amount + 127) / 255;
}

constexpr uint64_t wordBit(size_t index) noexcept { return uint64_t{1} << index; }

} // namespace

sRgb cRainbowTexture::sample(const sTexturePoint& point) const noexcept
{
    return rainbow(point.position, point.length, point.elapsedMs);
}

sRgb cRainbowTexture::gradient(const sRgb (&palette)[7], float phase, bool repeat) noexcept
{
    const float u=repeat ? phase-std::floor(phase) : std::clamp(phase,0.f,1.f);
    const float pos=u*(repeat ? 7 : 6);
    const unsigned i=std::min(unsigned(pos),6u);
    const float t=pos-i;
    const unsigned amount=unsigned(255*t*t*(3-2*t)+.5f);
    const auto a=palette[i], b=palette[i==6 ? 0 : i+1];
    return {mixChannel(a.r,b.r,amount),mixChannel(a.g,b.g,amount),mixChannel(a.b,b.b,amount)};
}

sRgb cBreathTexture::sample(const sTexturePoint& point) const noexcept
{
    return scale(color_, level(point));
}

uint8_t cBreathTexture::level(const sTexturePoint& point) noexcept
{
    // Send the crest outwards in mirrored pairs. Delay the first crest too,
    // so the edges never show the end of an imaginary previous cycle.
    const size_t center = point.length / 2;
    const unsigned distance = point.position > center ? point.position - center : center - point.position;
    const unsigned delay = 380 * distance;
    // Three pulses in 20 s. The crest reaches the center after 2 s.
    const unsigned phase = point.elapsedMs < delay ? 0 : ((point.elapsedMs-delay)%20000)*3%20000;
    const auto smooth = [](unsigned t) { return t*t*(3000-2*t)/1000000; };
    const unsigned wave = smooth(phase < 6000 ? phase/6 : phase < 13200 ? (13200-phase)*5/36 : 0);
    // Fade in the bed of light only once. Even the outer pair retains 12%.
    const unsigned edge = std::min(distance,7u);
    const unsigned base = (52-3*edge)*smooth(std::min<uint64_t>(point.elapsedMs,1000));
    const unsigned peak = 255-8*edge;
    return (base*(1000-wave) + peak*wave*1000 + 500000)/1000000;
}

sRgb cFlickerShader::filter(sRgb input, const sTexturePoint& point) const noexcept
{
    const size_t seed = 2 * point.position + (point.role == ecLedRole::bottom);
    return scale(input, 204 + noise(seed, noiseTime(point.elapsedMs, flickerIntervalMs), flickerIntervalMs, 52));
}

sRgb cFireShader::filter(sRgb input, const sTexturePoint& point) const noexcept
{
    return shade(input, prepare(point.elapsedMs), point.position, point.role == ecLedRole::bottom);
}

cFireShader::sFrame cFireShader::prepare(uint64_t ms) noexcept
{
    return {noiseTime(ms, flameIntervalMs), noiseTime(ms + flameRiseMs, flameIntervalMs),
            noiseTime(ms, emberIntervalMs)};
}

sRgb cFireShader::shade(sRgb input, const sFrame& frame, size_t cell, bool bottom) noexcept
{
    const auto flame = noise(cell, bottom ? frame.bottom : frame.top, flameIntervalMs, 256);
    const auto ember = noise(2 * cell + bottom, frame.ember, emberIntervalMs, 256);
    const auto heat = (3 * flame + ember) / 4;
    const auto level = bottom ? 165 + 90 * heat / 255 : 138 + 108 * heat / 255;
    const auto warmth = bottom ? 17 + heat / 7 : 9 + heat / 15;
    const auto peak = std::max({input.r, input.g, input.b});
    return scale({mixChannel(input.r, peak, warmth),
                  mixChannel(input.g, scaleChannel(peak, 115), warmth),
                  mixChannel(input.b, scaleChannel(peak, 20), warmth)}, level);
}

cWordDisplay::cWordDisplay() noexcept
{
    state_.minute = noTime;
    std::fill_n(state_.owner, cellCount, -1);
}

void cWordDisplay::assign(uint64_t mask) noexcept
{
    state_.words |= mask;
    for (size_t id = 0; id < wordCount; ++id) {
        if (!(mask & wordBit(id))) continue;
        for (auto k = layout::offsets[id]; k < layout::offsets[id+1]; ++k)
            state_.owner[layout::cells[k]] = id;
    }
}

void cWordDisplay::select(int minute, ecDisplayMode mode, unsigned second) noexcept
{
    remainingMs_ = minute>=0 && second<60 ? ((5-minute%5)*60-second)*1000 : 0;
    planningWindow_ = minute%5 == 4 && second>=55 && second<60;
    beforeChange_ = minute%5 == 4 && second == 59;
    if (state_.minute == minute && state_.mode == mode) {
        return;
    }
    state_.minute = minute;
    state_.mode = mode;
    state_.words = state_.actions = 0;
    std::fill_n(state_.owner, cellCount, -1);
    if (mode == ecDisplayMode::setup) {
        assign(wordBit(layout::setupWord));
    } else if (mode == ecDisplayMode::logo) {
        assign(wordBit(layout::logoWord));
    } else if (0 <= minute && minute < 1440) {
        // Clock index 2 reads 01:00. Timed action indices separately start at midnight.
        assign(layout::times[((minute + 1440 - 60) % 1440) / 5]);
        for (const auto& action : layout::actions) {
            if ((minute + 1440 - action.start) % 1440 < action.duration) {
                state_.actions |= action.words;
                assign(action.words);
            }
        }
        assign(wordBit(layout::logoWord));
    }
}

} // namespace nsWordClock
