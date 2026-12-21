// SPDX-License-Identifier: Apache-2.0
#include "rainbow_wave.hpp"
#include <cmath>
#include <iterator>

namespace nsWordClock {
using namespace nsGraphics;

namespace {
// Rotate into travel (u) and transverse (v) axes without dividing by sqrt(2).
// The 15x15 display becomes a diamond with its first corner at u=v=0.
constexpr float span=2*(matrixSide-1);
// In these coordinates the full panel diagonal (including cell edges)
// is 30. A chord no longer than the radius subtends at most 60 degrees.
constexpr float innerRadius=2*matrixSide;
}

void cRainbowWave::prepareSparks(uint32_t elapsed, uint32_t total, float speed) noexcept
{
    // Transverse offsets along the trailing arc. Reconstruct only living
    // sparks from their birth times, even after skipped frames.
    constexpr float offsets[]={-6,9,0,-10,5,-3,2,-8,7};
    const unsigned last=elapsed/interval;
    for (unsigned n=0;n<slots && n<=last;++n) {
        const unsigned id=last-n, birth=id*interval;
        if (total-birth<lifetime || elapsed-birth>=lifetime) continue;
        const float t=float(elapsed-birth)/lifetime;
        const float offset=offsets[id%std::size(offsets)];
        const float r=radius_-.30f/inverseWidth_;
        const float u=center_-speed*(elapsed-birth)+std::sqrt(r*r-offset*offset)-2.f*t;
        const float v=offset+(id%2 ? 1.f : -1.f)*t;
        const float light=unit(config.glitter)*smooth(t*6)*(1-smooth((t-.18f)/.82f));
        sparks_[count_++]={u,v,light,id%2 ? rgb(255,244,184) : rgb(211,228,255)};
    }
}

void cRainbowWave::advance(const sFrame& f) noexcept
{
    old_=&f.old;
    current_=&f.current;
    const auto& c=config;
    count_=0;
    inverseWidth_=0;
    if (f.transition) {
        const unsigned total=duration(f.config);
        const unsigned local=std::clamp(c.localMs,1u,total);
        const float speed=span/std::max(1u,total-local);
        const float width=local*speed;
        radius_=innerRadius+.5f*width;
        center_=(float(f.elapsed)-.5f*local)*speed-radius_;
        inverseWidth_=1.f/width;
        if (c.glitter>0) prepareSparks(f.elapsed,total,speed);
    }
    for (unsigned y=0;y<matrixSide;++y) {
        const unsigned fromBottom=matrixSide-1-y;
        gain_[y]=f.ambient && fromBottom<c.holdRows ?
            unit(c.holdMax)*unit(c.holdCurve[fromBottom]) : 0;
    }
    if (!f.ambient) return;
    // Keep the same moving background under the trailing edge and in hold.
    const unsigned period=std::max(1u,c.holdPeriodMs);
    const float phase=float(f.elapsed%period)/period;
    for (unsigned i=0;i<2*matrixSide-1;++i) {
        const auto v=cRainbowTexture::gradient(c.palette,phase-float(i)/span,true);
        const float peak=std::max({v.r,v.g,v.b});
        glow_[i]=peak ? sColor{v.r/peak,v.g/peak,v.b/peak} : sColor{};
    }
}

sFragment cRainbowWave::shade(const sSample& s) noexcept
{
    const auto& wave=*static_cast<const cRainbowWave*>(s.object.material.data);
    const auto& c=wave.config;
    const unsigned x=unsigned(s.global.x), y=unsigned(s.global.y);
    const unsigned dx=c.direction==Direction::upLeft || c.direction==Direction::downLeft ? matrixSide-1-x : x;
    const unsigned dy=c.direction==Direction::upLeft || c.direction==Direction::upRight ? matrixSide-1-y : y;
    const unsigned cell=y*matrixSide+x;
    const bool lower=s.global.y-y>.5f;
    const unsigned u=dx+dy;
    const float v=float(dx)-dy;
    float p=1, letter=1;
    if (wave.inverseWidth_) {
        // The circle centre stays outside the matrix for the entire sweep.
        // Each cell crosses the annulus once, with no caps or return arc.
        const float a=float(u)-wave.center_;
        const float r=std::sqrt(a*a+v*v);
        p=unit(.5f+(wave.radius_-r)*wave.inverseWidth_);
        const auto ramp=[p](Curve curve) {
            return smooth((p-curve.begin)/std::max(.001f,curve.end-curve.begin));
        };
        letter=ramp(c.fadeOut)+ramp(c.fadeIn)-1;
    }
    if (!wave.inverseWidth_ && !wave.gain_[y]) return {wave.current_->color(cell,lower)};
    const bool active=letter>0 && wave.current_->active(cell);
    sColor base{};
    if (letter<0) {
        if (wave.yellow_<0) base=wave.old_->color(cell,lower);
        else if (!y) base={wave.yellow_,wave.yellow_,0};
    } else if (letter>0) {
        if (wave.gain_[y] && !active) base=scale(wave.glow_[u],wave.gain_[y]);
        else base=wave.current_->color(cell,lower);
    }
    if (std::abs(letter)<1) {
        const auto b=cRainbowTexture::gradient(c.palette,.5f+(p-.5f)/std::clamp(c.bandWidth,.01f,1.f),false);
        base=mix(scale(rgb(b.r,b.g,b.b),unit(c.intensity)),base,std::abs(letter));
    }
    if (wave.count_ && letter>0 && !active) {
        for (unsigned i=0;i<wave.count_;++i) {
            const auto& spark=wave.sparks_[i];
            const float du=u-spark.u, dv=v-spark.v;
            const float spot=1-(du*du+dv*dv)/2.5f;
            if (spot>0) base=mix(base,spark.tint,spark.light*smooth(spot)*smooth(letter*4));
        }
    }
    return {base};
}

bool cRainbowWave::plan(const sFrame&,Scene& scene) noexcept
{
    sObject o;
    o.position=o.geometry.half={matrixSide*.5f,matrixSide*.5f};
    o.material={{},shade,this};
    return scene.add(o);
}
} // namespace nsWordClock
