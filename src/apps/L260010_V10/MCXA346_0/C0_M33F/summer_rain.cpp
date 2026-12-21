// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cmath>

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr uint32_t rainDrop = 1, drip = 2, splash = 3;
constexpr uint32_t stepMs = 20;
constexpr float dt = .020f;
constexpr float floorY = matrixSide + .05f;
constexpr uint32_t untouched = UINT32_MAX;
constexpr uint64_t bit(size_t i) { return uint64_t{1} << i; }

float washEnd(const sFrame& f) { return std::clamp(f.config.washEnd,.1f,.75f); }
float growthEnd(const sFrame& f) { return std::clamp(f.config.growthEnd,washEnd(f)+.1f,.98f); }

sFragment glow(const sSample& s)
{
    const auto& colors = *static_cast<const sPalette*>(s.object.material.data);
    return {s.local.y > 0 ? colors.shade : colors.sun};
}
void evaporate(sObject& o, uint64_t)
{
    const auto& p = *static_cast<const sParticle*>(o.material.data);
    o.opacity *= 1-smooth(p.age/p.lifetime);
}
} // namespace

void cSummerRain::reset(uint32_t seed) noexcept
{
    rng_ = cRandom(seed);
    particles_.clear();
    std::fill_n(hits_,cellCount,untouched);
    targeted_ = nextRain_ = simulated_ = nextDrip_ = nextGlow_ = glowAt_ = 0;
    glowCell_ = cellCount;
    progressing_ = false;
}

void cSummerRain::rain(const sFrame& f, size_t x, float speed) noexcept
{
    sParticle p;
    p.position = {x+.5f,-.25f};
    p.velocity.y = speed;
    p.color = f.current.palette.water;
    p.radius = {1,.5f};
    p.lifetime = (matrixSide+1)/speed;
    p.mask = rainDrop;
    particles_.add(p);
}

void cSummerRain::ambient(const sFrame& f, uint32_t elapsed) noexcept
{
    if (!nextDrip_) nextDrip_ = elapsed + 20000 + rng_.next()%20001;
    if (!nextGlow_) nextGlow_ = elapsed + 1800 + rng_.next()%2600;
    const bool water = elapsed >= nextDrip_;
    if (!water && elapsed < nextGlow_) return;
    // Reservoir sampling gives every eligible leaf the same chance.
    size_t chosen = cellCount;
    unsigned candidates = 0;
    for (size_t i = 0; i < cellCount; ++i) {
        if (!f.current.active(i)) continue;
        if (water) {
            if (i+matrixSide < cellCount && f.current.active(i+matrixSide)) continue;
            if (rng_.next()%++candidates == 0) chosen = i;
        } else {
            for (int d : {-1,1,-int(matrixSide),int(matrixSide)}) {
                if ((d == -1 && i%matrixSide == 0) || (d == 1 && i%matrixSide == matrixSide-1)) continue;
                const size_t j = i+d;
                if (j >= cellCount || f.current.selection.owner[j] >= 0) continue;
                if (rng_.next()%++candidates == 0) chosen = j;
            }
        }
    }
    if (water) {
        nextDrip_ = elapsed + 20000 + rng_.next()%20001;
        if (chosen == cellCount) return;
        sParticle p;
        p.position = {float(chosen%matrixSide)+.5f,float(chosen/matrixSide)+1};
        p.velocity.y = .8f;
        p.acceleration.y = 5;
        p.color = f.current.palette.water;
        p.radius = {1,.5f};
        p.lifetime = 4;
        p.mask = drip;
        particles_.add(p);
    } else {
        glowCell_ = chosen;
        glowAt_ = elapsed;
        nextGlow_ = elapsed + 3600 + rng_.next()%5200;
    }
}

void cSummerRain::step(const sFrame& f, uint32_t elapsed) noexcept
{
    const float wash = washEnd(f)*f.duration;
    const float growth = growthEnd(f)*f.duration;
    if (elapsed < growth) {
        // Stagger a guaranteed pass in every occupied column. Even the last
        // pass reaches row 15 before the wash interval's fade margin.
        if (elapsed < wash) {
            for (size_t x = 0; x < matrixSide; ++x) {
                if ((targeted_ & bit(x)) || elapsed < wash*.27f*((x*7)%matrixSide)/matrixSide) continue;
                targeted_ |= bit(x);
                for (size_t i = x; i < cellCount; i += matrixSide) {
                    if (!f.old.active(i)) continue;
                    rain(f,x,(8.1f+1.6f*rng_.uniform())*3500.f/wash);
                    break;
                }
            }
        }
        if (elapsed >= nextRain_) {
            rain(f,rng_.next()%matrixSide,6.6f+2.6f*rng_.uniform());
            nextRain_ = elapsed + 85 + rng_.next()%120;
        }
    } else if (elapsed >= f.duration && f.ambient) {
        ambient(f,elapsed);
    }
    for (size_t n = particles_.size(); n-- > 0;) {
        auto& p = particles_[n];
        const auto prev = p.step(dt);
        if (p.mask == rainDrop && elapsed < wash) {
            const size_t x = size_t(p.position.x);
            for (size_t i = x; i < cellCount; i += matrixSide) {
                float t;
                if (hits_[i] == untouched && f.old.active(i) &&
                    intersects(prev,p.position,sLetterObject{i}.bounds(),t)) hits_[i] = elapsed;
            }
        }
        if (p.mask == drip) {
            float impact = floorY;
            for (size_t i = size_t(p.position.x); i < cellCount; i += matrixSide) {
                if (!f.current.active(i)) continue;
                const auto box = sLetterObject{i}.bounds();
                float t;
                if (box.min.y > prev.y && intersects(prev,p.position,box,t))
                    impact = std::min(impact,box.min.y);
            }
            if (p.position.y >= impact) {
                auto child = p;
                particles_.erase(n);
                child.position.y = impact;
                child.mask = splash;
                child.age = 0;
                child.lifetime = .86f;
                child.acceleration.y = 12.f;
                for (int d : {-1,0,1}) {
                    child.velocity = {d*2.7f,d == 0 ? -5.8f : -4.4f};
                    particles_.add(child);
                }
                continue;
            }
        }
        if (p.age >= p.lifetime || (p.mask == rainDrop && (p.position.y > floorY+.5f || elapsed >= f.duration)))
            particles_.erase(n);
    }
}

void cSummerRain::advance(const sFrame& f) noexcept
{
    // At most three integration steps. Long interruptions advance the phase
    // clock directly. Never replay a queue of obsolete display frames.
    if (f.elapsed-simulated_ > 3*stepMs)
        simulated_ = (f.elapsed/stepMs-3)*stepMs;
    while (f.elapsed-simulated_ >= stepMs) {
        simulated_ += stepMs;
        step(f,simulated_);
    }
    elapsed_ = f.elapsed;
    const float phase = f.transition ? float(f.elapsed)/f.duration : 1;
    washing_ = phase < washEnd(f);
    progress_ = unit((phase-washEnd(f))/(growthEnd(f)-washEnd(f)));
    wind_ = f.ambient ? smooth((phase-growthEnd(f))/(1-growthEnd(f))) : 0;
    if (!f.transition && !progressing_) wind_ *= smooth(float(f.elapsed-f.duration)/1000);
    if (f.transition) progressing_ = true;
}

sFragment cSummerRain::leaf(const sSample& s) noexcept
{
    const auto& rain = *static_cast<const cSummerRain*>(s.object.material.data);
    const auto& word = *static_cast<const sWordObject*>(s.object.geometry.data);
    const auto cell = size_t(s.global.y)*matrixSide + size_t(s.global.x);
    const bool bottom = s.global.y-size_t(s.global.y) > .5f;
    auto color = word.view->color(cell,bottom);
    if (rain.washing_) {
        const auto hit = rain.hits_[cell];
        return {color,hit == untouched ? 1.f : 1-smooth(float(rain.elapsed_-hit)/320.f)};
    }
    float alpha = 1;
    if (rain.progress_ < 1) {
        const auto half = s.object.geometry.half;
        const float u = .5f+.5f*s.local.x/half.x, v = .5f-.5f*s.local.y/half.y;
        const float irregular = valueNoise({s.global.x*.8f,s.global.y*1.6f});
        const float threshold = .55f*u + .15f*v + .09f*irregular + .06f*float(word.id%7)/6;
        alpha = smooth((rain.progress_-threshold)/.15f);
    }
    if (rain.wind_ > 0) {
        const float t = float(rain.elapsed_)*.00023f;
        const float light = valueNoise({s.global.x*.39f+t,s.global.y*.72f-t*.53f});
        const float shimmer = valueNoise({s.global.x*.78f-t*.63f,s.global.y*.9f+t});
        color = mix(color,scale(mix(color,word.view->palette.sun,.09f*shimmer),.86f+.14f*light),rain.wind_);
    }
    return {color,alpha};
}

bool cSummerRain::plan(const sFrame& f, Scene& scene) noexcept
{
    const auto& view = washing_ ? f.old : f.current;
    for (size_t i = 0; i < wordCount; ++i) {
        if (i == layout::logoWord || !(view.selection.words & bit(i))) continue;
        words_[i] = {&view,i,0,0,false,nullptr};
        auto o = words_[i].object();
        o.material = {{},leaf,this};
        if (!scene.add(o)) return false;
    }
    // A single pooled glow envelope is shared by all leaves. No accumulation.
    if (f.ambient && glowCell_ < cellCount && f.elapsed-glowAt_ < 2600) {
        auto o = sLetterObject{glowCell_}.object({{},glow,&view.palette});
        const float t = float(f.elapsed-glowAt_)/2600;
        o.opacity = .18f*smooth(1-std::abs(2*t-1));
        if (!scene.add(o)) return false;
    }
    for (size_t i = 0; i < particles_.size(); ++i) {
        const auto& p = particles_[i];
        auto o = p.object(3);
        if (p.mask == splash) {
            o.prepare = evaporate;
            o.material.data = &p;
        } else if (p.mask == rainDrop) {
            o.opacity *= smooth(float(f.duration-std::min(f.elapsed,f.duration))/550.f);
        }
        if (!scene.add(o)) return false;
    }
    return true;
}
} // namespace nsWordClock
