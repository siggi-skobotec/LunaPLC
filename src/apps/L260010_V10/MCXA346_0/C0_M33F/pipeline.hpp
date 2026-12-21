// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "animation.hpp"

namespace nsWordClock {
struct sDuration {
    uint64_t sum = 0, count = 0;
    uint32_t maximum = 0;
    void add(uint32_t cycles) noexcept
    {
        sum += cycles;
        ++count;
        maximum = std::max(maximum,cycles);
    }
    uint32_t average() const noexcept { return count ? sum/count : 0; }
};
struct sPerformance {
    sDuration simulation, plan, row, frame;
    uint32_t rendered = 0, missed = 0, late = 0;
};

// One call per current FastRun tick. No ISR work or replay of stale ticks.
// The sink owns the back slot until cancel or the deadline publication.
class cPipeline {
public:
    cAnimations animations;
    sPerformance stats;
    template<class Sink>
    void suspend(Sink& sink) noexcept
    {
        if (active_) sink.cancel();
        active_ = false;
        epoch_ = lastMs_ = UINT64_MAX;
        animations.resume();
    }
    template<class Sink, class Clock>
    void tick(uint64_t ms, const cWordDisplay& display, Sink& sink, Clock clock,
              uint32_t cyclesPerMs) noexcept
    {
        if (ms == lastMs_) return;
        lastMs_ = ms;
        const auto epoch = ms/20;
        const unsigned slot = ms%20;
        // Mode changes can finish halfway through a frame. Arm only on
        // tick 1. No frame has been requested in the preceding partial window.
        if (epoch_ == UINT64_MAX && slot != 0) return;
        if (epoch != epoch_) {
            if (epoch_ != UINT64_MAX) {
                if (active_) sink.cancel();
                stats.missed += uint32_t(epoch-epoch_-1) + !released_;
            }
            epoch_ = epoch;
            released_ = active_ = false;
            phase_ = frameCycles_ = 0;
            if (slot <= 2) {
                const auto start = clock();
                active_ = sink.begin();
                frameCycles_ = clock()-start;
            }
        }
        if (!active_) return;
        if (slot == 19) {
            if (phase_ == 17) {
                const auto start = clock();
                released_ = sink.publish();
                frameCycles_ += clock()-start;
                if (cyclesPerMs) stats.frame.add(frameCycles_);
            } else sink.cancel();
            active_ = false;
            return;
        }
        if (phase_ == 17) return;
        const auto start = clock();
        auto* timing = &stats.row;
        if (phase_ == 0) {
            animations.advance(display,ms);
            level_ = animations.test.brightness(gfx::unit(animations.config.brightness));
            timing = &stats.simulation;
        } else if (phase_ == 1) {
            if (!animations.plan()) {
                sink.cancel();
                active_ = false;
                return;
            }
            timing = &stats.plan;
        } else {
            sink.row(animations.scene(),phase_-2,level_);
        }
        const uint32_t cycles = clock()-start;
        if (cyclesPerMs) timing->add(cycles);
        if (phase_ != slot || (cyclesPerMs && cycles >= cyclesPerMs)) ++stats.late;
        frameCycles_ += cycles;
        if (++phase_ == 17) ++stats.rendered;
    }
private:
    uint64_t epoch_ = UINT64_MAX, lastMs_ = UINT64_MAX;
    unsigned phase_ = 0;
    uint32_t frameCycles_ = 0;
    float level_ = 0;
    bool active_ = false, released_ = false;
};
} // namespace nsWordClock
