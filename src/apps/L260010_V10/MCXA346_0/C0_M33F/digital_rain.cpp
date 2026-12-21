// SPDX-License-Identifier: Apache-2.0
#include "digital_rain.hpp"

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr sColor white{1,1,1};
constexpr unsigned endRow = matrixSide;
unsigned lifetime(unsigned period, unsigned length, unsigned changeMs)
{
    const unsigned tail = ((2*(endRow+length)+1)*period+1)/2;
    return std::max(tail,endRow*period+changeMs);
}
}

// Overtaking heads can reach a cell in a different order than their pool
// indices. Retain the earliest five times, including ties from distinct heads.
void cDigitalRain::Cell::cross(uint32_t when) noexcept
{
    unsigned i = count;
    if (i == Settings::passes) {
        if (when >= hit[i-1]) return;
        --i;
    } else ++count;
    while (i && hit[i-1] > when) {
        hit[i] = hit[i-1];
        --i;
    }
    hit[i] = uint16_t(when);
}

unsigned cDigitalRain::random(unsigned lo, unsigned hi) noexcept
{
    return lo + rng_.next() % (hi-lo+1);
}

void cDigitalRain::reset(uint32_t seed) noexcept
{
    release();
    rng_ = cRandom(seed);
    time_ = 0;
    finish_ = UINT32_MAX;
    // Keep all possible crossing times within the 16-bit history.
    config.whiteMs = std::clamp(config.whiteMs,1u,2000u);
    config.changeMs = std::clamp(config.changeMs,1u,1000u);
    config.colorMs = std::clamp(config.colorMs,1u,2000u);
    config.staggerMs = std::min(config.staggerMs,3000u);
    config.taperMs = std::min(config.taperMs,2000u);
    config.speedMin = std::clamp(config.speedMin,4u,200u);
    config.speedMax = std::clamp(config.speedMax,config.speedMin,200u);
    config.tailMin = std::clamp(config.tailMin,2u,12u);
    config.tailMax = std::clamp(config.tailMax,config.tailMin,12u);
    config.dimmest = std::min(config.dimmest,255u);
    // Even the last column at the slowest speed must fit five complete
    // flights before the final color fade. The first launch needs no gap.
    clear_ = Settings::durationMs - Settings::finalFrameMs - config.colorMs;
    const unsigned slow = (1000+config.speedMin-1)/config.speedMin;
    const unsigned latest = clear_ - lifetime(slow,config.tailMax,config.changeMs);
    const unsigned maxGap = (latest-config.whiteMs-config.staggerMs)/(Settings::passes-1);
    config.gapMinMs = std::clamp(config.gapMinMs,200u,maxGap);
    config.gapMaxMs = std::clamp(config.gapMaxMs,config.gapMinMs,maxGap);
    for (auto& c : columns_) c = {config.whiteMs + random(0,config.staggerMs),0,0};
    for (auto& c : cells_) c.count = 0;
}

void cDigitalRain::sweep(uint32_t time) noexcept
{
    time_ = time;
    for (size_t i=streams_.size(); i-- > 0;) {
        auto& s = streams_[i];
        auto& col = columns_[s.x];
        const unsigned age = time-s.start;
        // The head starts at -0.5. Cross every center swept since the
        // previous event, exactly once, even across a skipped rendering pass.
        const unsigned reached = std::min(endRow,age/s.period);
        while (s.rows < reached) {
            cells_[s.rows*matrixSide+s.x].cross(s.start+(s.rows+1)*s.period);
            ++s.rows;
        }
        if (!s.passed && 2*age >= (2*endRow+1)*s.period) {
            ++col.complete;
            s.passed = true;
        }
        if (2*age >= (2*(endRow+s.length)+1)*s.period) {
            --col.live;
            streams_.erase(i);
        }
    }
}

void cDigitalRain::emit(size_t x, uint32_t time) noexcept
{
    auto& col = columns_[x];
    unsigned least = UINT32_MAX;
    for (const auto& c : columns_) least = std::min(least,c.complete);
    if (col.live < perColumn) {
        // Keep the full speed spread during the wash. Faster late heads
        // prevent a lone slow tail from lingering after the last cluster.
        const unsigned fast = (1000+config.speedMax-1)/config.speedMax;
        const unsigned slow = std::max(fast,1000/config.speedMin);
        const unsigned period = random(fast,col.complete+1 >= Settings::passes ? (fast+slow)/2 : slow);
        const unsigned length = random(config.tailMin,config.tailMax);
        // Reject optional late launches, never cut a moving tail short.
        const unsigned end = time + lifetime(period,length,config.changeMs);
        if (end > clear_ || (least >= Settings::passes && end+random(0,config.taperMs) > clear_)) {
            col.next = UINT32_MAX;
            return;
        }
        const unsigned power = random(config.dimmest,255);
        // Capacity covers all six live streams in every column.
        streams_.add({time,uint16_t(period),uint8_t(x),uint8_t(length),uint8_t(power),0,false});
        ++col.live;
    }
    unsigned gap = random(config.gapMinMs,config.gapMaxMs);
    if (col.complete > least) gap = (gap+config.gapMaxMs)/2;
    col.next = time+gap < clear_ ? time+gap : UINT32_MAX;
}

void cDigitalRain::advance(const sFrame& f) noexcept
{
    old_ = &f.old;
    current_ = &f.current;
    // Process launches in exact time order. Bound catch-up work after long
    // stalls; never discard an event or advance a head beyond a pending launch.
    for (unsigned budget=12;; --budget) {
        size_t x = 0;
        for (size_t i=1;i<matrixSide;++i)
            if (columns_[i].next < columns_[x].next) x = i;
        const auto next = columns_[x].next;
        if (next == UINT32_MAX || next > f.elapsed) {
            sweep(f.elapsed);
            if (next == UINT32_MAX && !streams_.size()) finish_ = Settings::durationMs;
            break;
        }
        if (!budget) break;
        sweep(next);
        emit(x,next);
    }
    toWhite_ = smooth(float(time_)/config.whiteMs);
    toColor_ = finish_ == UINT32_MAX || time_ <= clear_ ? 0 :
        smooth(float(time_-clear_)/config.colorMs);
}

float cDigitalRain::progress(size_t cell) const noexcept
{
    const auto& c = cells_[cell];
    float sum = 0;
    for (unsigned i=0;i<c.count;++i)
        sum += smooth(float(time_-c.hit[i])/config.changeMs);
    return sum/Settings::passes;
}

sFragment cDigitalRain::word(const sSample& s) noexcept
{
    const auto& a = *static_cast<const cDigitalRain*>(s.object.material.data);
    const auto y = size_t(s.global.y);
    const size_t cell = y*matrixSide+size_t(s.global.x);
    const bool old = a.old_->active(cell), current = a.current_->active(cell);
    const bool lower = s.global.y-y > .5f;
    if (a.toWhite_ < 1) return {mix(a.old_->color(cell,lower),old ? white : sColor{},a.toWhite_)};
    if (a.toColor_ > 0) return {mix(current ? white : sColor{},a.current_->color(cell,lower),a.toColor_)};
    if (old == current) return {old ? white : sColor{}};
    const float p = a.progress(cell);
    return {scale(white,current ? p : 1-p)};
}

sFragment cDigitalRain::trail(const sSample& s) noexcept
{
    const auto& stream = *static_cast<const Stream*>(s.object.material.data);
    const float behind = stream.length-s.object.geometry.half.y-s.local.y;
    const float head = pointCoverage({0,behind},{{.5f,.86f}});
    const float u = unit(behind/stream.length);
    const auto green = u<.42f ? mix(front,mid,u/.42f) : mix(mid,back,(u-.42f)/.58f);
    const float opacity = behind < 0 ? head : 1-smooth((u-.56f)/.44f);
    return {scale(mix(green,rgb(208,255,218),smooth(head)),stream.power/255.f),opacity};
}

bool cDigitalRain::plan(const sFrame&, Scene& scene) noexcept
{
    sObject words;
    words.position = words.geometry.half = {matrixSide*.5f,matrixSide*.5f};
    words.material = {{},word,this};
    if (!scene.add(words)) return false;
    sObject o;
    o.material.shade = trail;
    for (size_t i=0;i<streams_.size();++i) {
        const auto& s = streams_[i];
        const float y = float(time_-s.start)/s.period-.5f;
        o.geometry.half = {.5f,(s.length+1)*.5f};
        o.position = {s.x+.5f,y-s.length+o.geometry.half.y};
        o.material.data = &s;
        // Draw a following head in front of the preceding tail.
        o.layer = 32-int(y);
        if (!scene.add(o)) return false;
    }
    return true;
}
} // namespace nsWordClock
