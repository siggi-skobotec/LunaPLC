// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace nsWordClock;
using namespace nsGraphics;

void expect(sColor actual, sColor expected, float tolerance=.00001f)
{
    assert(std::abs(actual.r-expected.r)<tolerance);
    assert(std::abs(actual.g-expected.g)<tolerance);
    assert(std::abs(actual.b-expected.b)<tolerance);
}

struct Fixture {
    sConfiguration config;
    sView old, current;
    cRainbowWave wave;
    Scene scene;

    void render(unsigned ms)
    {
        const auto duration=wave.duration(config);
        sFrame frame{old,current,ms,ms,duration,ms<duration,config.ambient,config};
        wave.advance(frame);
        scene.reset(ms);
        assert(wave.plan(frame,scene));
        scene.prepare({{0,0},{15,15}});
    }
    sColor pixel(unsigned x, unsigned y, bool lower=false) const
    {
        sVec point{x+.5f,y+(lower ? .75f : .25f)};
        sColor result;
        scene.rasterize(&point,&result,1);
        return result;
    }
};

constexpr unsigned duration=12000;

void sweep(unsigned (&crest)[cellCount])
{
    Fixture f, plain;
    cWordDisplay d;
    d.select(560);
    d.capture(f.old.selection);
    d.select(565);
    d.capture(f.current.selection);
    plain.old=f.old;
    plain.current=f.current;
    plain.wave.config.glitter=0;
    assert(f.wave.duration(f.config)==duration);
    assert(f.wave.config.localMs==4000);
    // The diagonal of the full 15x15 panel is 30 in rotated coordinates.
    // Even the innermost colour must have a radius at least that large.
    f.render(6000);
    expect(f.pixel(7,7),{0,1,0});
    const float radius=30+7;
    const float delay=radius-std::sqrt(radius*radius-14*14);
    f.render(unsigned(6000+delay*8000/28+.5f));
    expect(f.pixel(0,14),{0,1,0});
    expect(f.pixel(14,0),{0,1,0});
    unsigned litFrames=0, peak=0;
    float best[cellCount]{};
    for (unsigned ms=0;ms<=duration;ms+=20) {
        f.render(ms);
        plain.render(ms);
        unsigned lit=0;
        for (unsigned i=0;i<cellCount;++i) {
            unsigned x=i%15,y=i/15;
            const auto c=f.pixel(x,y), b=plain.pixel(x,y);
            if (c.g==1 && c.r+c.b<.025f && (!crest[i] || c.r+c.b<best[i])) {
                crest[i]=ms;
                best[i]=c.r+c.b;
            }
            float diff=std::max({std::abs(c.r-b.r),std::abs(c.g-b.g),std::abs(c.b-b.b)});
            if (diff<.01f) continue;
            // Sparks stay in the wake and spare the incoming selection.
            assert(!f.current.active(i) && crest[i] && crest[i]<ms && ms<duration);
            if (diff>.2f) ++lit;
        }
        litFrames+=lit>0;
        peak=std::max(peak,lit);
    }
    assert(litFrames>100 && peak<=9);
    for (unsigned i=0;i<cellCount;++i) {
        const float u=28-i%15-i/15, v=float(i/15)-i%15;
        const float crossing=2000+(u+radius-std::sqrt(radius*radius-v*v))*8000/28;
        assert(std::abs(crest[i]-crossing)<17); // 20 ms frames, 8-bit color rounding
    }
    printf("PASS Rainbow Wave continuous arc <=60 degrees, %u frames with bright glitter, peak %u letters, protected target\n",
           litFrames,peak);
}

void day(const unsigned (&crest)[cellCount])
{
    Fixture f;
    cWordDisplay display;
    f.current.palette.spectrum=&f.wave.config.palette;
    display.select(1435);
    display.capture(f.old.selection);
    constexpr float gain[]={0,0,0,0,0,0,0,0,0,0,.015f,.0375f,.06f,.09f,.15f};
    unsigned shared=0;
    for (unsigned minute=0;minute<1440;minute+=5) {
        display.select(minute);
        display.capture(f.current.selection);
        f.render(0);
        for (unsigned i=0;i<cellCount;++i)
            for (bool lower : {false,true})
                expect(f.pixel(i%15,i/15,lower),f.old.color(i,lower));
        for (unsigned i=0;i<cellCount;++i) {
            f.render(crest[i]);
            shared+=f.old.active(i) && f.current.active(i);
            for (bool lower : {false,true}) expect(f.pixel(i%15,i/15,lower),{0,1,0},.025f);
        }
        f.render(duration);
        for (unsigned i=0;i<cellCount;++i) {
            for (bool lower : {false,true}) {
                const auto c=f.pixel(i%15,i/15,lower);
                if (f.current.active(i)) {
                    const auto color=cRainbowTexture::gradient(f.wave.config.palette,
                        float(2*(i/15)+lower)/29,false);
                    expect(c,rgb(color.r,color.g,color.b));
                }
                else assert(std::abs(std::max({c.r,c.g,c.b})-gain[i/15])<.00001f);
            }
        }
        f.old=f.current;
    }
    assert(shared);
    puts("PASS Rainbow Wave all 288 changes, 225 arc crossings, shared letters, both LED roles and five gains");
}
} // namespace

void rainbowWaveCases()
{
    unsigned crest[cellCount]{};
    sweep(crest);
    day(crest);
    Fixture f;
    cWordDisplay d;
    d.select(560);
    d.capture(f.old.selection);
    d.select(565);
    d.capture(f.current.selection);
    for (auto time : {duration,20000u,duration+20000u}) {
        sColor before[cellCount];
        f.render(time-1);
        for (unsigned i=0;i<cellCount;++i) before[i]=f.pixel(i%15,i/15);
        f.render(time);
        for (unsigned i=0;i<cellCount;++i) expect(f.pixel(i%15,i/15),before[i],.002f);
    }
    f.render(duration);
    auto first=f.pixel(14,14);
    f.render(duration+5000);
    auto next=f.pixel(14,14);
    assert(std::abs(next.g-first.g)+std::abs(next.b-first.b)>.05f);
    f.render(duration+20000);
    expect(f.pixel(14,14),first);
    f.config.ambient=false;
    f.render(duration);
    expect(f.pixel(14,14),{});
    auto& c=f.wave.config;
    c.direction=cRainbowWave::Direction::downRight;
    c.intensity=.5f;
    c.transitionMs=5000;
    c.localMs=1000;
    f.render(500);
    expect(f.pixel(0,0),{0,.5f,0});
    f.render(4500);
    expect(f.pixel(14,14),{0,.5f,0});
    puts("PASS Rainbow Wave continuous handover and loop, ambient off, direction, timing and intensity");
}
