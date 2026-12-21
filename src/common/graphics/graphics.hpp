// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace nsGraphics {

struct sVec { float x, y; };
struct sColor { float r, g, b; };
struct sFragment { sColor color; float alpha = 1; };
enum class ecBlend : uint8_t { over, add };
inline float unit(float x) noexcept { return std::clamp(x, 0.f, 1.f); }
inline float smooth(float x) noexcept { x = unit(x); return x*x*(3.f - 2.f*x); }
inline sColor rgb(uint8_t r, uint8_t g, uint8_t b) noexcept
{
    return {r/255.f, g/255.f, b/255.f};
}
inline sColor scale(sColor c, float k) noexcept { return {c.r*k, c.g*k, c.b*k}; }
inline sColor mix(sColor a, sColor b, float t) noexcept
{
    return {a.r+(b.r-a.r)*t, a.g+(b.g-a.g)*t, a.b+(b.b-a.b)*t};
}
sColor blend(sColor dst, sFragment src, ecBlend mode) noexcept;
float valueNoise(sVec p) noexcept;

// A dense pool. clear and erase never allocate. Erasing moves the last element,
// so references handed to a render pass must stay frozen until its last row.
template<class T, size_t Capacity>
class cPool {
public:
    // The slot may contain a previous entry. Initialize it before reading.
    T* acquire() noexcept
    {
        if (count_ == Capacity) return nullptr;
        auto* slot = &items_[count_++];
        peak_ = std::max(peak_, count_);
        return slot;
    }
    T* add(const T& item) noexcept
    {
        auto* slot = acquire();
        if (slot) *slot = item;
        return slot;
    }
    void erase(size_t i) noexcept { if (i < count_) items_[i] = items_[--count_]; }
    void clear() noexcept { count_ = 0; }
    size_t size() const noexcept { return count_; }
    size_t peak() const noexcept { return peak_; }
    T& operator[](size_t i) noexcept { return items_[i]; }
    const T& operator[](size_t i) const noexcept { return items_[i]; }
private:
    T items_[Capacity]{};
    size_t count_ = 0, peak_ = 0;
};

struct sBox {
    sVec min, max;
    bool contains(sVec p) const noexcept
    {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }
};
struct sGeometry {
    // Symmetric local bounds. The optional coverage function refines the box.
    sVec half{.5f, .5f};
    float (*coverage)(sVec local, const sGeometry&) = nullptr;
    const void* data = nullptr;
};
float pointCoverage(sVec local, const sGeometry&) noexcept;
struct sObject;
struct sSample {
    const sObject& object;
    sVec global, local;
    uint64_t ms;
    float coverage;
};
struct sMaterial {
    sColor color{};
    sFragment (*shade)(const sSample&) = nullptr;
    const void* data = nullptr;
    ecBlend blend = ecBlend::over;
};
struct sObject {
    sVec position{}, scale{1,1};
    float rotation = 0; // radians, clockwise in display coordinates
    sGeometry geometry{};
    sMaterial material{};
    float opacity = 1;
    int layer = 0;
    bool visible = true;
    void (*prepare)(sObject&, uint64_t ms) = nullptr;
};
struct sPrepared {
    sObject object;
    sBox bounds;
    sVec inverseX, inverseY;
    bool plan(uint64_t ms, sBox viewport) noexcept;
    sColor sample(sColor dst, sVec p, uint64_t ms) const noexcept;
};

// Single-threaded. Build and prepare a scene, then sample arbitrary backend
// scanlines. Geometry and shader data are borrowed and immutable until reset.
template<size_t Capacity>
class cScene {
public:
    void reset(uint64_t ms, sColor background = {}) noexcept
    {
        ms_ = ms;
        background_ = background;
        objects_.clear();
        visible_ = 0;
    }
    bool add(const sObject& object) noexcept
    {
        auto* slot = objects_.acquire();
        if (!slot) return false;
        // plan() overwrites bounds and both inverse vectors before use.
        slot->object = object;
        return true;
    }
    void prepare(sBox viewport) noexcept
    {
        visible_ = 0;
        for (size_t i = 0; i < objects_.size(); ++i) {
            auto& obj = objects_[i];
            if (!obj.plan(ms_, viewport)) continue;
            size_t j = visible_++;
            while (j && order_[j-1]->object.layer > obj.object.layer) {
                order_[j] = order_[j-1];
                --j;
            }
            order_[j] = &obj;
        }
    }
    void rasterize(const sVec* positions, sColor* output, size_t count) const noexcept
    {
        if (!count) return;
        float lo = positions[0].y, hi = lo;
        bool ordered = true;
        for (size_t i = 0; i < count; ++i) {
            if (i && positions[i].x < positions[i-1].x) ordered = false;
            lo = std::min(lo, positions[i].y);
            hi = std::max(hi, positions[i].y);
            output[i] = background_;
        }
        for (size_t j = 0; j < visible_; ++j) {
            const auto& obj = *order_[j];
            if (obj.bounds.min.y > hi || obj.bounds.max.y < lo) continue;
            // Sorted scanlines may contain several samples per X coordinate.
            // Clip narrow objects to their span, keeping arbitrary sample lists valid.
            size_t i = 0;
            if (ordered && positions[0].x < obj.bounds.min.x)
                i = std::lower_bound(positions,positions+count,obj.bounds.min.x,
                    [](sVec p,float x){return p.x<x;}) - positions;
            for (; i < count && (!ordered || positions[i].x <= obj.bounds.max.x); ++i)
                output[i] = obj.sample(output[i], positions[i], ms_);
        }
    }
    size_t peak() const noexcept { return objects_.peak(); }
private:
    cPool<sPrepared, Capacity> objects_;
    const sPrepared* order_[Capacity]{};
    size_t visible_ = 0;
    uint64_t ms_ = 0;
    sColor background_{};
};

struct sParticle {
    sVec position{}, velocity{}, acceleration{};
    sColor color{};
    sVec radius{1,1};
    float opacity = 1, age = 0, lifetime = 1;
    uint32_t mask = 0;
    sVec step(float dt) noexcept;
    sObject object(int layer) const noexcept;
};
bool intersects(sVec start, sVec end, sBox box, float& fraction) noexcept;

class cRandom {
public:
    explicit cRandom(uint32_t seed = 1) noexcept : state_(seed ? seed : 1) {}
    uint32_t next() noexcept
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    float uniform() noexcept { return float(next() >> 8) / 16777216.f; }
private:
    uint32_t state_;
};
} // namespace nsGraphics
