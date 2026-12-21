// SPDX-License-Identifier: Apache-2.0
#include "graphics.hpp"
#include <cmath>

namespace nsGraphics {
sColor blend(sColor dst, sFragment src, ecBlend mode) noexcept
{
    const float a = unit(src.alpha);
    const float keep = mode == ecBlend::over ? 1.f-a : 1.f;
    return {unit(dst.r*keep + src.color.r*a), unit(dst.g*keep + src.color.g*a),
            unit(dst.b*keep + src.color.b*a)};
}

float valueNoise(sVec p) noexcept
{
    const int x = int(std::floor(p.x)), y = int(std::floor(p.y));
    const float u = smooth(p.x-x), v = smooth(p.y-y);
    auto hash = [](uint32_t i, uint32_t j) {
        uint32_t h = (i*0x9e3779b9U) ^ (j*0x85ebca6bU);
        h = (h ^ (h >> 16))*0x7feb352dU;
        h = (h ^ (h >> 15))*0x846ca68bU;
        return float(h >> 8)/16777216.f;
    };
    auto row = [&](int j) { return hash(x,j)*(1-u) + hash(x+1,j)*u; };
    return row(y)*(1-v) + row(y+1)*v;
}

float pointCoverage(sVec p, const sGeometry& g) noexcept
{
    return unit(1-std::abs(p.x)/g.half.x)*unit(1-std::abs(p.y)/g.half.y);
}

bool sPrepared::plan(uint64_t ms, sBox viewport) noexcept
{
    auto& o = object;
    if (o.prepare) o.prepare(o, ms);
    const auto h = o.geometry.half;
    if (!o.visible || o.opacity <= 0 || !o.scale.x || !o.scale.y || h.x <= 0 || h.y <= 0)
        return false;
    float dx=h.x, dy=h.y;
    if (o.rotation == 0 && o.scale.x == 1 && o.scale.y == 1) {
        inverseX = {1,0};
        inverseY = {0,1};
    } else {
        const float c = std::cos(o.rotation), s = std::sin(o.rotation);
        inverseX = {c/o.scale.x, s/o.scale.x};
        inverseY = {-s/o.scale.y, c/o.scale.y};
        dx = std::abs(c*o.scale.x)*h.x + std::abs(s*o.scale.y)*h.y;
        dy = std::abs(s*o.scale.x)*h.x + std::abs(c*o.scale.y)*h.y;
    }
    bounds = {{o.position.x-dx, o.position.y-dy}, {o.position.x+dx, o.position.y+dy}};
    return bounds.max.x >= viewport.min.x && bounds.min.x <= viewport.max.x &&
           bounds.max.y >= viewport.min.y && bounds.min.y <= viewport.max.y;
}

sColor sPrepared::sample(sColor dst, sVec p, uint64_t ms) const noexcept
{
    if (!bounds.contains(p)) return dst;
    const float x = p.x-object.position.x, y = p.y-object.position.y;
    const sVec local{x*inverseX.x+y*inverseX.y, x*inverseY.x+y*inverseY.y};
    const auto& g = object.geometry;
    if (std::abs(local.x) > g.half.x || std::abs(local.y) > g.half.y) return dst;
    const float coverage = g.coverage ? unit(g.coverage(local,g)) : 1.f;
    if (coverage <= 0) return dst;
    const auto& m = object.material;
    auto f = m.shade ? m.shade({object,p,local,ms,coverage}) : sFragment{m.color};
    f.alpha *= coverage * unit(object.opacity);
    return blend(dst,f,m.blend);
}

sVec sParticle::step(float dt) noexcept
{
    const auto old = position;
    age += dt;
    velocity.x += acceleration.x*dt;
    velocity.y += acceleration.y*dt;
    position.x += velocity.x*dt;
    position.y += velocity.y*dt;
    return old;
}

sObject sParticle::object(int layer) const noexcept
{
    sObject o;
    o.position = position;
    o.geometry = {radius, pointCoverage};
    o.material.color = color;
    o.opacity = opacity;
    o.layer = layer;
    return o;
}

// Clip the segment parameter against each axis of a closed AABB.
bool intersects(sVec a, sVec b, sBox box, float& fraction) noexcept
{
    float enter = 0, exit = 1;
    auto clip = [&](float p, float d, float lo, float hi) {
        if (d == 0) return p >= lo && p <= hi;
        float t = (lo-p)/d, u = (hi-p)/d;
        if (t > u) std::swap(t,u);
        enter = std::max(enter,t);
        exit = std::min(exit,u);
        return enter <= exit;
    };
    if (!clip(a.x,b.x-a.x,box.min.x,box.max.x) ||
        !clip(a.y,b.y-a.y,box.min.y,box.max.y)) return false;
    fraction = enter;
    return true;
}
} // namespace nsGraphics
