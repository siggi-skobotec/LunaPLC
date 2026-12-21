// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include "display_layout.hpp"

namespace nsWordClock {

// Values 0..7 are the monitor's mode commands. Only the next transition is
// overridden. Ordinary simulation and the wall clock use automatic selection.
enum class ecPreview : uint8_t { automatic, summerRain, fade, fire, blocks, digitalRain, battle, rainbowWave };

class cSimulation {
public:
    static constexpr uint16_t off = UINT16_MAX;

    bool active() const noexcept { return startMinute_ != off; }
    ecPreview preview(uint64_t ms) const noexcept
    {
        // The second boundary returns to automatic selection. Keep the
        // original time offset so the simulated clock advances continuously.
        return elapsed(ms) < 60000 + 5*60000 ? preview_ : ecPreview::automatic;
    }
    uint16_t minute(uint64_t ms) const noexcept
    {
        return active() ? (startMinute_ + elapsed(ms)/60000) % 1440 : off;
    }
    uint8_t second(uint64_t ms) const noexcept
    {
        return active() ? (elapsed(ms)/1000)%60 : UINT8_MAX;
    }
    void set(uint16_t minute, uint64_t ms) noexcept
    {
        startMinute_ = minute;
        anchor_ = ms;
        preview_ = ecPreview::automatic;
    }
    // Preserve the currently displayed five-minute block on repeat. A new
    // simulation may start in any block, including the last one of the day.
    void prepare(ecPreview effect, uint64_t now, uint64_t firstFrame) noexcept
    {
        const unsigned block = active() ? minute(now)/5 : (now/1000)%288;
        startMinute_ = (effect==ecPreview::battle ? layout::battleBlock[block] : block)*5 + 4;
        anchor_ = firstFrame;
        preview_ = effect;
    }
    uint8_t phase(uint64_t ms, bool transitioning) const noexcept
    {
        if (preview(ms) == ecPreview::automatic) return 0;
        if (elapsed(ms) < 60000) return 1;
        return transitioning ? 2 : 3;
    }
private:
    uint64_t elapsed(uint64_t ms) const noexcept
    {
        return (ms > anchor_ ? ms-anchor_ : 0) + (preview_ == ecPreview::automatic ? 0 : 55000);
    }
    uint64_t anchor_ = 0;
    uint16_t startMinute_ = off;
    ecPreview preview_ = ecPreview::automatic;
};
} // namespace nsWordClock
