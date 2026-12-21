// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr uint32_t blackMs = 500, stepMs = 50;
constexpr uint32_t waveStart = blackMs + 2 * matrixSide * stepMs;

bool yellow(Scene& scene, float left, float width, float height)
{
    sObject o;
    o.geometry.half = {width*.5f, height*.5f};
    o.position = {left + o.geometry.half.x, o.geometry.half.y};
    o.material.color = {1,1,0};
    return scene.add(o);
}
} // namespace

void cTestScene::advance(uint64_t ms) noexcept
{
    if (!active()) return;
    if (start_ == UINT64_MAX) start_ = ms;
    elapsed_ = ms - start_;
    if (phase_ == ecLedTestPhase::rainbow) {
        fire_ = cFireShader::prepare(elapsed_);
        for (size_t i = 0; i < diagonals; ++i)
            colors_[i] = cRainbowTexture().sample({elapsed_,i,diagonals,ecLedRole::top});
    } else if (elapsed_ >= waveStart) phase_ = ecLedTestPhase::wave;
    else if (elapsed_ >= blackMs) phase_ = ecLedTestPhase::fill;
}

sFragment cTestScene::rainbow(const sSample& s) noexcept
{
    const auto& test = *static_cast<const cTestScene*>(s.object.material.data);
    const size_t x = size_t(s.global.x), y = size_t(s.global.y);
    const auto c = cFireShader::shade(test.colors_[x+y],test.fire_,y*matrixSide+x,s.global.y-y > .5f);
    return {rgb(c.r,c.g,c.b)};
}

bool cTestScene::plan(Scene& scene) const noexcept
{
    constexpr float side = matrixSide;
    if (phase_ == ecLedTestPhase::rainbow) {
        sObject o;
        o.position = o.geometry.half = {side*.5f,side*.5f};
        o.material = {{},rainbow,this};
        return scene.add(o);
    }
    if (phase_ == ecLedTestPhase::fill) {
        const unsigned count = 1 + (elapsed_ - blackMs)/stepMs;
        // A cell has two samples. Expose its upper half first.
        if (count >= 2 && !yellow(scene,0,count/2,1)) return false;
        return !(count%2) || yellow(scene,count/2,1,.5f);
    }
    // Blackout deliberately submits an empty scene on every frame.
    return true;
}
} // namespace nsWordClock
