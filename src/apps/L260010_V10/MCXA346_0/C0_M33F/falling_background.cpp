// SPDX-License-Identifier: Apache-2.0
#include "falling_background.hpp"
#include "digital_rain.hpp"

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr blocks::Shape letter{{},1,1,{1}};
constexpr int tailRows=2;
constexpr float brightness=.60f;
}

void cFallingBackground::launch(const blocks::Config* palette) noexcept
{
    pieces_=palette!=nullptr;
    count_=1+rng_.next()%4;
    duration_=0;
    unsigned width=0;
    const unsigned lead=rng_.next()%count_;
    for (unsigned i=0;i<count_;++i) {
        auto& d=drops_[i];
        d.shape=&letter;
        d.color=cDigitalRain::front;
        if (pieces_) {
            const unsigned kind=rng_.next()%7;
            const unsigned turn=rng_.next()%4;
            d.shape=&blocks::shape(blocks::Kind(kind),turn);
            // Only four horizontal bars could exceed the 15 columns.
            if (width+d.shape->width>matrixSide)
                d.shape=&blocks::shape(blocks::Kind(kind),turn+1);
            d.color=palette->colors[kind];
        }
        d.color=scale(d.color,brightness);
        d.period=160+10*(rng_.next()%9);
        d.delay=i==lead ? 0 : 20*(1+rng_.next()%30);
        d.x=width;
        width+=d.shape->width;
        const unsigned rows=matrixSide+d.shape->height+(pieces_ ? 0 : tailRows);
        duration_=std::max(duration_,d.delay+rows*d.period);
    }
    // Place the spare columns in random gaps, including both outer margins.
    // Tracks never overlap, so a group cannot brighten a cell twice.
    unsigned spare=matrixSide-width;
    for (unsigned i=0;i<count_;++i) {
        while (spare && rng_.next()%(spare+count_-i)<spare) --spare;
        drops_[i].x+=matrixSide-width-spare;
    }
}

void cFallingBackground::advance(uint64_t now,unsigned remainingMs,uint32_t seed,
                                 const blocks::Config* palette) noexcept
{
    if (!next_) {
        rng_=cRandom(seed ^ uint32_t(now) ^ uint32_t(now>>32));
        next_=now+interval();
    }
    if (now>=next_) {
        start_=next_;
        next_+=interval();
        if (now>=next_) next_=now+interval(); // Skip stale groups after a long pause.
        // Leave a full second for the logo fade plus RTC second quantization.
        if (remainingMs<=7000) { count_=0; return; }
        launch(palette);
    }
    if (!count_) return;
    if (now-start_>=duration_) { count_=0; return; }
    const unsigned age=unsigned(now-start_);
    for (unsigned i=0;i<count_;++i) {
        auto& d=drops_[i];
        const unsigned t=age>d.delay ? age-d.delay : 0;
        d.top=int(t/d.period)-d.shape->height;
        d.fraction=float(t%d.period)/d.period;
    }
}

sFragment cFallingBackground::sample(const sSample& s) noexcept
{
    const int row=int(s.global.y);
    // Occlude the centre only at sampling time. The original timeline and
    // both adjacent rows are identical to a fall across an empty matrix.
    if (row==int(matrixSide/2)) return {{},0};
    const auto& d=*static_cast<const Drop*>(s.object.material.data);
    const int x=int(s.global.x)-int(d.x);
    const int y=row-d.top;
    const float f=d.fraction;
    if (d.shape==&letter) {
        // The head moves from y=0 to y=1. Each vacated letter passes
        // through both greens before fading out, including at the bottom.
        const auto mid=scale(cDigitalRain::mid,brightness);
        const auto back=scale(cDigitalRain::back,brightness);
        if (y==1) return {d.color,f};
        if (y==0) return {mix(d.color,mid,f)};
        if (y==-1) return {mix(mid,back,f)};
        return {back,1-f};
    }
    return {d.color,(1-f)*d.shape->has(x,y)+f*d.shape->has(x,y-1)};
}

bool cFallingBackground::plan(Scene& scene) const noexcept
{
    for (unsigned i=0;i<count_;++i) {
        const auto& d=drops_[i];
        const int tail=pieces_ ? 0 : tailRows;
        if (d.top-tail>=int(matrixSide) || (d.top==-d.shape->height && !d.fraction)) continue;
        sObject o;
        o.geometry.half={d.shape->width*.5f,(d.shape->height+1+tail)*.5f};
        o.position={d.x+o.geometry.half.x,d.top-tail+o.geometry.half.y};
        o.material={d.color,sample,&d};
        if (!scene.add(o)) return false;
    }
    return true;
}
} // namespace nsWordClock
