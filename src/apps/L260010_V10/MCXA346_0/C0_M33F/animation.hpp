// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "block_fall.hpp"
#include "digital_rain.hpp"
#include "battle.hpp"
#include "falling_background.hpp"
#include "rainbow_wave.hpp"

namespace nsWordClock {
class cSummerRain final : public vTheme {
public:
    void reset(uint32_t seed) noexcept override;
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    size_t peak() const noexcept override { return particles_.peak(); }
    const auto& particles() const noexcept { return particles_; }
    uint32_t hit(size_t cell) const noexcept { return hits_[cell]; }
private:
    void step(const sFrame&, uint32_t elapsed) noexcept;
    void rain(const sFrame&, size_t column, float speed) noexcept;
    void ambient(const sFrame&, uint32_t elapsed) noexcept;
    static gfx::sFragment leaf(const gfx::sSample&) noexcept;
    gfx::cRandom rng_;
    gfx::cPool<gfx::sParticle, 48> particles_;
    sWordObject words_[wordCount]{};
    uint32_t hits_[cellCount]{}, simulated_ = 0, nextRain_ = 0, nextDrip_ = 0, nextGlow_ = 0;
    uint32_t targeted_ = 0, glowAt_ = 0;
    size_t glowCell_ = cellCount;
    float progress_ = 0, wind_ = 0;
    uint32_t elapsed_ = 0;
    bool washing_ = false, progressing_ = false;
};

// One procedural flame field, one moving piece per new cell and at most
// one airborne spark. All shader references remain stable until the next tick.
class cFire final : public vTheme {
public:
    static gfx::sColor iron(size_t row) noexcept;
    void reset(uint32_t seed) noexcept override;
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    size_t peak() const noexcept override { return sparkSeen_ ? 1 : 0; }
private:
    static gfx::sFragment flame(const gfx::sSample&) noexcept;
    static gfx::sFragment flare(const gfx::sSample&) noexcept;
    static gfx::sFragment stationary(const gfx::sSample&) noexcept;
    static gfx::sFragment metal(const gfx::sSample&) noexcept;
    gfx::cRandom rng_;
    gfx::sParticle spark_{};
    sWordObject words_[wordCount]{};
    float heat_[7]{}; // staggered arrivals of the metal pieces
    uint32_t nextSpark_ = 0, sparkStart_ = 0;
    float phase_ = 1, time_ = 0, height_ = 0, intensity_ = 0;
    bool sparkSeen_ = false, airborne_ = false;
};

// IDs 1..4 belong to the legacy color bands in the monitor protocol.
enum class ecLedTestPhase : uint8_t { off = 0, rainbow = 5, blackout, fill, wave };

class cTestScene {
public:
    void startup() noexcept { phase_ = ecLedTestPhase::blackout; start_ = UINT64_MAX; }
    void startRainbow() noexcept { phase_ = ecLedTestPhase::rainbow; start_ = UINT64_MAX; }
    void stop() noexcept { phase_ = ecLedTestPhase::off; }
    ecLedTestPhase phase() const noexcept { return phase_; }
    bool active() const noexcept { return phase_ != ecLedTestPhase::off; }
    bool commissioning() const noexcept { return phase_ >= ecLedTestPhase::blackout; }
    bool startingWave() const noexcept { return phase_ == ecLedTestPhase::wave; }
    static float yellowLevel(float normal) noexcept { return std::min(normal,32.f/255.f); }
    float brightness(float normal) const noexcept
    {
        if (commissioning() && !startingWave()) return yellowLevel(normal);
        if (phase_ == ecLedTestPhase::rainbow) return normal * gfx::smooth(float(elapsed_)/2000);
        return normal;
    }
    void advance(uint64_t ms) noexcept;
    bool plan(Scene&) const noexcept;
private:
    static gfx::sFragment rainbow(const gfx::sSample&) noexcept;
    static constexpr size_t diagonals = 2*matrixSide-1;
    sRgb colors_[diagonals]{};
    cFireShader::sFrame fire_{};
    uint64_t start_ = UINT64_MAX, elapsed_ = 0;
    ecLedTestPhase phase_ = ecLedTestPhase::off;
};

class cAnimations {
public:
    cAnimations() noexcept;
    // Called at setup. Each registration has its own enable and palette.
    bool registerTheme(vTheme& theme, sPalette colors, bool enabled = true) noexcept;
    struct sTheme { vTheme* effect; sPalette colors; bool enabled; };
    sTheme& theme(size_t index) noexcept { return themes_[index]; }
    sConfiguration config;
    cTestScene test;
    cBlockFall& blocks() noexcept { return blocks_; }
    cBattle& battle() noexcept { return battle_; }
    bool battleFallback() const noexcept { return battleFallback_; }
    cDigitalRain& digitalRain() noexcept { return digital_; }
    cRainbowWave& rainbowWave() noexcept { return rainbow_; }
    const cFallingBackground& falling() const noexcept { return falling_; }
    void resume(ecPreview next = ecPreview::automatic) noexcept
    {
        blocks_.release();
        digital_.release();
        falling_.clear();
        battle_.release();
        battleFallback_ = false;
        initialized_ = false;
        next_ = next;
    }
    bool transitioning() const noexcept { return initialized_ && frame().transition; }
    void advance(const cWordDisplay&, uint64_t ms) noexcept;
    bool plan() noexcept;
    const Scene& scene() const noexcept { return scene_; }
    size_t particlePeak() const noexcept;
    void stable(uint8_t (&output)[cellCount*2]) const noexcept;
private:
    sFrame frame() const noexcept;
    bool fade() noexcept;
    bool showLogo() const noexcept;
    bool special() noexcept;
    static gfx::sFragment specialShader(const gfx::sSample&) noexcept;
    struct sPulse {
        uint64_t start = UINT64_MAX, fade = UINT64_MAX, elapsed = 0;
        float gain = 1;
        bool lit() const noexcept { return elapsed && gain > 0; }
        void advance(uint64_t ms, bool closing) noexcept;
    } pulse_;
    static gfx::sFragment fadeShader(const gfx::sSample&) noexcept;
    Scene scene_;
    cSummerRain summer_;
    cFire fire_;
    cBlockFall blocks_;
    cDigitalRain digital_;
    cFallingBackground falling_;
    cBattle battle_;
    cRainbowWave rainbow_;
    bool battleFallback_ = false;
    sTheme themes_[10]{};
    size_t count_ = 0, selected_ = 0;
    sView old_, current_;
    sWordObject masks_[wordCount*2]{};
    uint64_t now_ = 0, start_ = 0, battleDeadline_ = 0;
    uint32_t duration_ = 0;
    ecPreview next_ = ecPreview::automatic;
    bool initialized_ = false, complex_ = false, ambient_ = false;
};
} // namespace nsWordClock
