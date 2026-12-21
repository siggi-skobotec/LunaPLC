// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "theme.hpp"

namespace nsWordClock {

// A plan is immutable from the first visible frame to the last scanline.
// Milliseconds and cells, speed settings in cells per second.
class cBattle final : public vTheme {
public:
    struct Settings {
        unsigned maximumMs=20000, preferredMs=18600, planningBudget=200, attempts=3;
        unsigned victoryPercent=50, fixedSeed=0;
        unsigned drive=18, entry=7, exit=15, fireMin=116, fireMax=198;
        unsigned shipMin=12, shipMax=18, enemyMin=760, enemyMax=1450;
        unsigned extraMin=3, extraMax=9, maxShips=48, maxShots=6;
        unsigned bulletSpeed=31, enemySpeed=16;
        unsigned blastMs=168, wreckMs=680, disableMs=360, colorMs=980;
        gfx::sColor player=gfx::rgb(64,255,64);
        gfx::sColor fleets[3]={gfx::rgb(0,255,255),gfx::rgb(160,64,255),gfx::rgb(48,96,255)};
        gfx::sColor bullet=gfx::rgb(255,255,192), enemy=gfx::rgb(255,32,96), disabled{1,1,1};
        gfx::sColor flash=gfx::rgb(255,255,128), flame=gfx::rgb(255,128,0), ember=gfx::rgb(128,0,0);
        bool subpixel=true, trails=true, muzzle=true, victoryFlash=true;
    } config;
    struct HoldSettings {
        unsigned groundWeights[4]={5,20,55,20}, visitWeights[3]={20,60,20};
        unsigned encounterPercent=50, maxEncounters=1, fixedSeed=0;
        unsigned groundMin=4000, groundMax=7000, visitMin=4000, visitMax=7000;
        unsigned encounterMin=6000, encounterMax=10000;
        unsigned spacing=10000, jitter=7600, quietStart=5000, quietEnd=5000;
        unsigned maxMisses=3, attempts=8, planningBudget=100;
    } holdConfig;
    enum class Activity : uint8_t { ground, visit, encounter };
    struct Event {
        uint32_t start;
        uint16_t duration;
        Activity type;
        // Indices into the shared battle plan. Times in those pools are
        // relative to this event so they still fit in 16 bits.
        uint8_t drive, flight, end, ship, shots, count;
        unsigned finish() const noexcept { return start+duration; }
    };
    enum class HoldState : uint8_t { off, building, ready, blocked, schedule, path, budget };
    struct Hold {
        Event events[9]{};
        unsigned available=0, ground=0, visits=0, encounters=0, count=0;
        unsigned slices=0, attempt=0, built=0, cursor=0;
        HoldState state=HoldState::off;
    };
    enum class Kind : uint8_t { letter, scout, drop, flank };
    struct Actor {
        uint16_t spawn, ready, hit;
        uint8_t x,y;
        Kind kind;
        uint8_t paint;
        bool permanent() const noexcept { return kind==Kind::drop || kind==Kind::flank; }
    };
    struct Shot {
        uint16_t fire, impact;
        int8_t x,from,to,actor; // actor is the target for upward shots, source otherwise, -1 for a miss
    };
    struct Key { uint16_t t; int8_t x, y=0; };
    struct Plan {
        gfx::cPool<Actor,84> actors;
        gfx::cPool<Shot,96> shots;
        gfx::cPool<Key,180> route;
        unsigned decision=0, depart=0, recolor=0, end=0, duration=0;
        int survivor=-1, drift=1, patrol=0;
        bool victory=false;
        gfx::sVec path(unsigned first,unsigned end,unsigned t) const noexcept;
        float vehicle(unsigned t) const noexcept { return path(0,route.size(),t).x; }
        gfx::sVec position(const Actor&,unsigned t) const noexcept;
    };
    enum class Status { idle, building, checking, ready, unavailable };
    static bool eligible(const sSelection&,const sSelection&) noexcept;
    void begin(const sSelection&,const sSelection&,uint32_t seed) noexcept;
    void step() noexcept; // One bounded planning slice per frame, before the time change.
    bool matches(const sSelection&,const sSelection&) const noexcept;
    Status status() const noexcept { return status_; }
    const Plan& script() const noexcept { return p_; }
    unsigned slices() const noexcept { return slices_; }
    void release() noexcept;
    // The transition pools are reused after its final frame. Build in the
    // quiet lead-in, then play only the current event at absolute hold time.
    void startHold(const sSelection&,unsigned remainingMs,uint32_t seed) noexcept;
    void advanceHold(unsigned elapsed) noexcept;
    const Hold& hold() const noexcept { return hold_; }
    const Event* event() const noexcept { return event_; }
    bool takeNotice() noexcept { const bool n=notice_; notice_=false; return n; }
    static const char* reason(HoldState) noexcept;
    void reset(uint32_t) noexcept override { time_=0; }
    uint32_t duration(const sConfiguration&) const noexcept override { return p_.duration; }
    void advance(const sFrame&) noexcept override;
    bool plan(const sFrame&, Scene&) noexcept override;
    size_t peak() const noexcept override { return peak_; }
private:
    struct Builder {
        unsigned phase=0, lastFire=0, nextEnemy=0, cleared=0, clearedTop=0, safe=0, scouts=0, ships=0;
        unsigned first=0, split=0, bottom=0, rank=0, verify=0;
        uint16_t occupied=0;
        bool reverse=false, simple=false;
    } b_;
    Plan p_;
    Hold hold_;
    const Event* event_=nullptr;
    bool notice_=false;
    void failHold(HoldState) noexcept;
    bool scheduleHold() noexcept;
    bool buildEvent(Event&) noexcept;
    bool visit(Event&) noexcept;
    bool encounter(Event&) noexcept;
    bool validate(const Event&) const noexcept;
    bool free(int x,int y) const noexcept;
    bool clear(int x,int y,int tx,int ty) const noexcept;
    bool key(unsigned at,int x,int y=0) noexcept;
    const sView *previous_=nullptr, *target_=nullptr;
    uint16_t old_[13]{}, goal_[13]{};
    uint64_t before_=0, after_=0;
    gfx::cRandom rng_;
    unsigned attempt_=0, slices_=0, time_=0;
    size_t peak_=0;
    Status status_=Status::idle;
    unsigned random(unsigned lo,unsigned hi) noexcept;
    void retry() noexcept;
    bool build() noexcept;
    bool sector(bool first) noexcept;
    bool scouts() noexcept;
    bool wave(unsigned y) noexcept;
    bool finish() noexcept;
    bool move(int x,unsigned earliest,unsigned speed) noexcept;
    bool shoot(int id,unsigned earliest=0) noexcept;
    bool dodge(int id,int reply=-1) noexcept;
    bool check(unsigned index) const noexcept;
    bool checkEnd() const noexcept;
    static gfx::sFragment sprite(const gfx::sSample&) noexcept;
    static gfx::sFragment vehicle(const gfx::sSample&) noexcept;
    static gfx::sFragment projectile(const gfx::sSample&) noexcept;
    static gfx::sFragment explosion(const gfx::sSample&) noexcept;
    gfx::sColor burst(float t) const noexcept;
};
} // namespace nsWordClock
