// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace nsWordClock;
using namespace nsGraphics;

void expect(const Scene& scene, size_t i, bool lower, sColor target)
{
    sVec pos{float(i%matrixSide)+.5f,float(i/matrixSide)+(lower ? .75f : .25f)};
    sColor c;
    scene.rasterize(&pos,&c,1);
    assert(std::abs(c.r-target.r)<.0001f && std::abs(c.g-target.g)<.0001f && std::abs(c.b-target.b)<.0001f);
}

void fastHeads()
{
    cAnimations a;
    auto& rain=a.digitalRain();
    auto& cfg=rain.config;
    cfg.staggerMs=cfg.taperMs=0;
    cfg.speedMin=cfg.speedMax=100;
    cfg.tailMin=cfg.tailMax=3;
    cfg.gapMinMs=cfg.gapMaxMs=900;
    cWordDisplay d;
    sView old,goal;
    d.select(535);
    d.capture(old.selection);
    a.resume(ecPreview::digitalRain);
    a.advance(d,0);
    d.select(540);
    d.capture(goal.selection);
    auto step=[&](unsigned t) {
        // All 15 launches coincide in this stress case. Consume the bounded
        // backlog at the same timestamp and verify that no hit is duplicated.
        a.advance(d,t+20);
        a.advance(d,t+20);
        assert(a.plan());
    };
    step(0);
    for (size_t i=0;i<cellCount;++i) expect(a.scene(),i,false,old.color(i,false));
    step(250);
    for (size_t i=0;i<cellCount;++i) if (old.active(i))
        expect(a.scene(),i,false,mix(old.color(i,false),{1,1,1},.5f));
    unsigned categories=0;
    for (unsigned n=1;n<=5;++n) {
        const unsigned start=500+(n-1)*900;
        step(start+85);
        for (size_t i=0;i<cellCount;++i)
            assert(rain.passes(i)==n-1+(i/matrixSide<8));
        step(start+150);
        assert(rain.completed(0)==n-1 && rain.passes(224)==n);
        step(start+155);
        assert(rain.completed(0)==n && rain.active()==15);
        step(start+230);
        assert(!rain.active());
        assert(std::abs(rain.progress(224)-(n-.5f)/5)<.0001f);
        step(start+320);
        for (size_t i=0;i<cellCount;++i) {
            const bool before=old.active(i), after=goal.active(i);
            categories|=1u<<(2*before+after);
            const float light=before==after ? float(before) : after ? n/5.f : 1-n/5.f;
            expect(a.scene(),i,false,{light,light,light});
        }
    }
    assert(categories==15);
    puts("PASS Digital Rain 100 rows/s, 4 masks, single crossings, head exit and local interpolation");
}

void allTimes()
{
    unsigned shortest=UINT32_MAX,longest=0,least=UINT32_MAX,most=0;
    size_t peak=0;
    for (int minute=0;minute<1440;minute+=5) {
        cAnimations a;
        auto& rain=a.digitalRain();
        cWordDisplay d;
        d.select((minute+1435)%1440);
        a.resume(ecPreview::digitalRain);
        a.advance(d,0);
        d.select(minute);
        sView goal;
        d.capture(goal.selection);
        unsigned elapsed=0;
        bool lateRain=false;
        for (;elapsed<=20000;elapsed+=20) {
            a.advance(d,20+elapsed);
            if (!a.transitioning()) break;
            if (elapsed>=18000 && rain.active()) lateRain=true;
            if (elapsed>=19360) assert(!rain.active());
            if (elapsed+20>=rain.duration(a.config)) {
                assert(!rain.active() && a.plan());
                for (size_t i=0;i<cellCount;++i)
                    for (bool lower:{false,true}) expect(a.scene(),i,lower,goal.color(i,lower));
            }
        }
        assert(lateRain && elapsed==20000 && !rain.active() && a.plan());
        shortest=std::min(shortest,elapsed);
        longest=std::max(longest,elapsed);
        peak=std::max(peak,rain.peak());
        for (size_t x=0;x<matrixSide;++x) {
            assert(rain.completed(x)>=5);
            least=std::min(least,rain.completed(x));
            most=std::max(most,rain.completed(x));
        }
        for (size_t i=0;i<cellCount;++i) {
            assert(rain.passes(i)==5 && rain.progress(i)==1);
            for (bool lower:{false,true}) expect(a.scene(),i,lower,goal.color(i,lower));
        }
    }
    assert(most>5 && peak>matrixSide && peak<=32);
    printf("PASS Digital Rain 288 changes, %u..%u ms, %u..%u full passes, peak %zu streams\n",
           shortest,longest,least,most,peak);
}

void skippedFrames()
{
    cAnimations fast,slow;
    cWordDisplay d;
    d.select(535);
    for (auto* a:{&fast,&slow}) {
        a->resume(ecPreview::digitalRain);
        a->advance(d,0);
    }
    d.select(540);
    for (unsigned t=0;t<=20000;t+=20) {
        fast.advance(d,20+t);
        if (t%200) continue;
        slow.advance(d,20+t);
        auto& a=fast.digitalRain();
        auto& b=slow.digitalRain();
        assert(a.active()==b.active() && fast.transitioning()==slow.transitioning());
        for (size_t x=0;x<matrixSide;++x) assert(a.completed(x)==b.completed(x));
        for (size_t i=0;i<cellCount;++i)
            assert(a.passes(i)==b.passes(i) && a.progress(i)==b.progress(i));
    }
    fast.resume(ecPreview::digitalRain);
    d.select(544,ecDisplayMode::clock,59);
    fast.advance(d,21000);
    fast.advance(d,21980);
    d.select(545);
    fast.advance(d,22000);
    fast.advance(d,25000);
    assert(fast.digitalRain().active());
    fast.resume();
    assert(!fast.digitalRain().active() && !fast.transitioning());
    puts("PASS Digital Rain identical at 5 and 50 Hz, cancellation releases the stream pool");
}
} // namespace

void digitalRainCases()
{
    fastHeads();
    allTimes();
    skippedFrames();
}
