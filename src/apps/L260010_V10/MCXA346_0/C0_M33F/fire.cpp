// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cmath>

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr sColor yellow{1,244.f/255,117.f/255};
constexpr float arrival(size_t group) { return .63f+.065f*group/6; }
float ramp(float x, float start, float length) { return smooth((x-start)/length); }
float burnAt(float phase, size_t i)
{
    return unit((phase-.38f-.035f*float((i*7)%11)/10)/.16f);
}
float stripCoverage(sVec p, const sGeometry&) { return unit(1-std::abs(p.x)); }

// A dim red fringe, orange body and a short yellow core. Word highlights
// retain headroom above the brightest part of the background.
sColor combustion(float heat)
{
    return {smooth(heat*2.7f), .79f*ramp(heat,.22f,.78f), .15f*ramp(heat,.7f,.3f)};
}
} // namespace

sColor cFire::iron(size_t row) noexcept
{
    const float h = float(row)/(matrixSide-1);
    const auto red = rgb(255,9,1), orange = rgb(255,99,3);
    const auto gold = rgb(255,222,39), white = rgb(255,255,242);
    if (h < .38f) return mix(red,orange,h/.38f);
    if (h < .72f) return mix(orange,gold,(h-.38f)/.34f);
    return mix(gold,white,(h-.72f)/.28f);
}

void cFire::reset(uint32_t seed) noexcept
{
    rng_ = cRandom(seed);
    airborne_ = false;
    nextSpark_ = 0;
}

void cFire::advance(const sFrame& f) noexcept
{
    phase_ = f.transition ? float(f.elapsed)/f.duration : 1;
    time_ = f.elapsed*.001f;
    const float rise = ramp(phase_,0,.38f);
    const float ebb = ramp(phase_,.62f,.38f);
    const float embers = f.ambient ? .27f : 0;
    height_ = rise*(19.f-16.f*ebb);
    intensity_ = rise*(.78f-(.78f-embers)*ebb);

    if (f.transition) {
        for (size_t group = 0; group < 7; ++group)
            heat_[group] = ramp(phase_,arrival(group),.14f);
        return;
    }
    if (!f.ambient) return;
    if (!nextSpark_) nextSpark_ = f.elapsed + 3200 + rng_.next()%4201;
    if (f.elapsed >= nextSpark_) {
        nextSpark_ = f.elapsed + 6500 + rng_.next()%8501;
        sparkStart_ = f.elapsed;
        sparkSeen_ = airborne_ = true;
        spark_.position = {.5f+float(rng_.next()%matrixSide),matrixSide-.25f};
        if (rng_.next() & 1) {
            unsigned count = 0;
            for (size_t i = matrixSide; i < cellCount; ++i) {
                if (f.current.active(i) && rng_.next()%++count == 0)
                    spark_.position = {i%matrixSide+.5f,i/matrixSide+.25f};
            }
        }
        spark_.velocity = {rng_.uniform()*1.8f-.9f,-3.6f-rng_.uniform()*1.6f};
        spark_.lifetime = 1.4f+rng_.uniform();
        spark_.radius = {1,.5f};
    }
    if (airborne_) {
        spark_.age = (f.elapsed-sparkStart_)*.001f;
        airborne_ = spark_.age < spark_.lifetime;
    }
}

sFragment cFire::flame(const sSample& s) noexcept
{
    const auto& fire = *static_cast<const cFire*>(s.object.material.data);
    const float x = s.global.x, y = s.global.y;
    const float h = (matrixSide-y)/fire.height_;
    // Both noise fields move upwards. The slower one bends the tongues
    // sideways, the faster one breaks their tips into small wisps.
    const float t = fire.time_;
    const float curl = valueNoise({x*.41f+t*.33f,y*.24f+t*1.76f});
    const float tips = valueNoise({x*.85f+1.6f*curl,y*.51f+t*3.9f});
    const float heat = unit(.92f-h*1.2f + .78f*(curl-.5f) + .52f*(tips-.5f));
    return {scale(combustion(heat),fire.intensity_*(.58f+.42f*tips))};
}

sFragment cFire::flare(const sSample& s) noexcept
{
    // One plume grows out of each disappearing letter, then detaches.
    const auto& fire = *static_cast<const cFire*>(s.object.material.data);
    const float u = (s.local.y+1.5f)/3;
    const float flicker = valueNoise({s.global.x*1.13f,s.global.y*.72f+fire.time_*5});
    return {mix(rgb(255,52,1),yellow,u),smooth(u*1.3f+flicker*.65f-.38f)};
}

sFragment cFire::stationary(const sSample& s) noexcept
{
    const auto& fire = *static_cast<const cFire*>(s.object.material.data);
    const auto& word = *static_cast<const sWordObject*>(s.object.geometry.data);
    const size_t row = size_t(s.global.y), cell = row*matrixSide+size_t(s.global.x);
    if (!word.target) return {word.view->color(cell,false)};
    const float heat = ramp(fire.phase_,.21f*(1-float(row)/(matrixSide-1)),.16f);
    if (heat < 1)
        return {mix(word.view->color(cell,s.global.y-row>.5f),yellow,heat)};
    if (!word.target->active(cell))
        return {yellow,1-ramp(burnAt(fire.phase_,cell),.12f,.45f)};
    return {mix(yellow,word.target->color(cell,false),ramp(fire.phase_,.76f,.24f))};
}

sFragment cFire::metal(const sSample& s) noexcept
{
    const auto cold = s.local.y < 0 ? rgb(157,181,205) : rgb(60,79,103);
    const float heat = *static_cast<const float*>(s.object.material.data);
    const auto hot = s.object.material.color;
    return {heat < .5f ? mix(cold,rgb(255,65,4),2*heat) :
                         mix(rgb(255,65,4),hot,2*heat-1)};
}

bool cFire::plan(const sFrame& f, Scene& scene) noexcept
{
    if (intensity_ > 0) {
        sObject o;
        o.geometry.half = {matrixSide*.5f,height_*.5f};
        o.position = {matrixSide*.5f,matrixSide-o.geometry.half.y};
        o.material = {{},flame,this};
        if (!scene.add(o)) return false;
    }
    // Order effects by layer so the scene does not have to move every
    // previously prepared letter when a new tongue of flame is added.
    if (f.transition && phase_ > .38f) {
        for (size_t i = 0; i < cellCount; ++i) {
            const bool old = f.old.active(i), current = f.current.active(i);
            if (old == current) continue;
            auto o = sLetterObject{i}.object({});
            o.layer = 1;
            if (old) {
                const float burn = burnAt(phase_,i);
                if (burn <= 0 || burn >= 1) continue;
                o.position.y = o.position.y-.75f-1.6f*burn;
                o.geometry.half = {.5f,1.5f};
                o.material = {{},flare,this,ecBlend::add};
                o.opacity = ramp(burn,0,.24f)*(1-ramp(burn,.45f,.55f));
            } else {
                const unsigned id = f.current.selection.owner[i];
                const size_t group = (id*5+i%matrixSide/2)%7;
                const float travel = ramp(phase_,arrival(group)-.22f,.22f);
                if (!travel) continue;
                o.position.x += (id%2 ? -1.f : 1.f)*matrixSide*(1-travel);
                if (o.position.x <= -.5f || o.position.x >= matrixSide+.5f) continue;
                o.geometry = {{1,.5f},stripCoverage};
                const auto hot = mix(yellow,f.current.color(i,false),ramp(phase_,.84f,.16f));
                o.material = {hot,metal,&heat_[group]};
            }
            if (!scene.add(o)) return false;
        }
    }
    // A word mask owns both LED samples. Shared cells stay fixed even when
    // two different words own them before and after the switch.
    const auto& view = f.transition ? f.old : f.current;
    for (size_t id = 0; id < wordCount; ++id) {
        if (id == layout::logoWord || !(view.selection.words & (uint64_t{1}<<id))) continue;
        auto& word = words_[id];
        word = {&view,id,0,0,false,f.transition ? &f.current : nullptr};
        auto o = word.object();
        o.material = {{},stationary,this};
        o.layer = 2;
        if (!scene.add(o)) return false;
    }
    if (airborne_ && f.ambient && !f.transition) {
        auto o = spark_.object(3);
        const float age = spark_.age, u = age/spark_.lifetime;
        o.position.x += age*spark_.velocity.x + .7f*(valueNoise({age*1.8f,spark_.position.x})-.5f);
        o.position.y += age*(spark_.velocity.y+.52f*age);
        o.material.color = mix(rgb(255,236,96),rgb(255,55,2),u);
        o.material.blend = ecBlend::add;
        o.opacity = ramp(u,0,.08f)*(1-ramp(u,.48f,.52f));
        if (!scene.add(o)) return false;
    }
    return true;
}
} // namespace nsWordClock
