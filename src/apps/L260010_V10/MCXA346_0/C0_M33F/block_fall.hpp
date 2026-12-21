// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "theme.hpp"

namespace nsWordClock {
namespace blocks {
constexpr int side = matrixSide;
constexpr uint16_t full = (1u << side)-1;
enum class Kind : uint8_t { I, O, T, S, Z, J, L };
enum class Phase : uint8_t { forming, opening, success, losing, frozen, reveal, done };
struct Cell { int8_t x, y; };
struct Shape {
    Cell cells[4];
    uint8_t width, height;
    uint8_t rows[4];
    bool has(int x, int y) const noexcept
    {
        return unsigned(x)<width && unsigned(y)<height && (rows[y] & (1u<<x));
    }
};
const Shape& shape(Kind kind, unsigned rotation) noexcept;
struct Pose {
    Kind kind{};
    int x=0, y=0;
    unsigned rotation=0;
    const Shape& geometry() const noexcept { return shape(kind,rotation); }
};

// Only settled cells have colors. Moving pieces reserve their four integer
// locations in a separate set of row masks, never in the display buffer.
struct Board {
    uint8_t cells[side][side]{};
    uint16_t rows[side]{}, moving[side]{};
    bool fits(const Pose&, bool checkMoving=true) const noexcept;
    int landing(Pose) const noexcept;
    void reserve(const Pose&, bool occupied) noexcept;
    void lock(const Pose&) noexcept;
    uint16_t complete() const noexcept;
    void compact(uint16_t lines) noexcept;
};

struct Weights { int lines, holes, height, roughness, peak, random; };
struct Config {
    uint32_t transform=2500, opening=3800, success=5100, losing=6900;
    uint32_t gameOver=1600, reveal=2500, maximum=25000;
    // Speeds are cells/s. All durations and spawn intervals are milliseconds.
    unsigned initialSpeed=16, maximumSpeed=128, horizontalSpeed=23, dropSpeed=130;
    unsigned spawn=840, minimumSpawn=75, activeLimit=12;
    unsigned rotation=80, landingFlash=100, lineFlash=100, lineFade=100, collapse=160;
    unsigned panicLead=3300, ceilingLead=2600, rushLead=640;
    gfx::sColor colors[7] = {
        gfx::rgb(0,255,255),gfx::rgb(255,255,0),gfx::rgb(160,0,240),gfx::rgb(0,255,0),
        gfx::rgb(255,0,0),gfx::rgb(0,64,255),gfx::rgb(255,128,0)};
    gfx::sColor overColor=gfx::rgb(122,164,218);
    float overBrightness=.25f;
    bool interpolate=true, trail=true, flash=true;
    Weights skilled{120,33,4,9,10,9}, reckless{-48,-1,1,1,-2,160};
    uint32_t fixedSeed=0; // 1..8 select a verified variant. Zero varies with uptime.
};
struct Stats {
    unsigned grouped=0, letters=0, locked=0, lines=0, multi=0, turns=0, slides=0, drops=0;
    unsigned successLines=0, verticalClears=0, topOut=0;
    bool blocked=false;
    Pose rejected{};
};
} // namespace blocks

// Owned by cAnimations. advance() alone mutates game state. plan() borrows
// the pieces and row descriptors through the last scanline of this frame.
class cBlockFall final : public vTheme {
public:
    blocks::Config config;
    void reset(uint32_t seed) noexcept override;
    void release() noexcept;
    uint32_t duration(const sConfiguration&) const noexcept override { return finish_; }
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    size_t peak() const noexcept override { return peak_; }
    blocks::Phase phase() const noexcept { return phase_; }
    const blocks::Stats& stats() const noexcept { return stats_; }
    const blocks::Board& board() const noexcept { return board_; }
    size_t active() const noexcept { return active_; }
private:
    static constexpr unsigned capacity=12;
    enum class Motion : uint8_t { waiting, turning, sliding, falling, settled };
    struct Piece {
        blocks::Pose pose;
        int targetX=0, targetY=0;
        unsigned speed=0, fraction=0, releaseAt=0;
        Motion motion=Motion::waiting;
        bool fast=false, trail=false;
        gfx::sColor color{};
        float visualX=0, visualY=0;
    };
    struct Choice { blocks::Pose pose; int score=INT32_MIN; };
    struct Strip { const cBlockFall* owner; int source; float y; };
    void group() noexcept;
    void step() noexcept;
    void play() noexcept;
    void evaluate(blocks::Kind, int loss) noexcept;
    bool covered() const noexcept;
    void spawn(blocks::Pose, bool rush) noexcept;
    void move(Piece&) noexcept;
    void touchdown(Piece&) noexcept;
    void checkLines() noexcept;
    void stackBar() noexcept;
    void freeze() noexcept;
    bool drawPiece(Scene&, Piece&) noexcept;
    bool drawRows(Scene&) noexcept;
    static gfx::sFragment field(const gfx::sSample&) noexcept;
    static gfx::sFragment piece(const gfx::sSample&) noexcept;
    static gfx::sFragment strip(const gfx::sSample&) noexcept;
    gfx::sColor tile(int x, int y) const noexcept;
    blocks::Board board_;
    blocks::Stats stats_;
    blocks::Phase phase_=blocks::Phase::done;
    Piece pieces_[capacity]{};
    Strip strips_[matrixSide]{};
    uint8_t origins_[cellCount]{}, heights_[matrixSide]{};
    uint16_t goal_[matrixSide]{};
    uint8_t ceiling_[matrixSide]{};
    float wave_[matrixSide]{};
    uint16_t flash_[matrixSide]{}, lines_=0;
    unsigned active_=0, count_=0, scan_=0, peak_=0, trials_=0, firstKind_=0;
    uint32_t time_=0, finish_=0, clearStart_=0, lastLock_=0, nextSpawn_=0, endPlay_=0;
    const sView *old_=nullptr, *target_=nullptr;
    gfx::cRandom rng_;
    Choice choice_;
};
} // namespace nsWordClock
