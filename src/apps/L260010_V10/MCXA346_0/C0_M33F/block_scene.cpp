// SPDX-License-Identifier: Apache-2.0
#include "block_fall.hpp"
#include <cmath>

namespace nsWordClock {
using namespace nsGraphics;
using namespace blocks;
namespace {
float ratio(unsigned elapsed, unsigned duration)
{
    return unit(float(elapsed)/std::max(1u,duration));
}
constexpr sColor white{1,1,1};
}

sColor cBlockFall::tile(int x, int y) const noexcept
{
    const auto id=board_.cells[y][x];
    if (!id) return {};
    auto color=config.colors[id-1];
    if (config.flash && (flash_[y] & (1u<<x)) && time_-lastLock_<config.landingFlash)
        color=mix(color,white,.28f*(1-ratio(time_-lastLock_,config.landingFlash)));
    return color;
}

sFragment cBlockFall::field(const sSample& s) noexcept
{
    const auto& a=*static_cast<const cBlockFall*>(s.object.material.data);
    const int x=int(s.global.x), y=int(s.global.y), cell=y*side+x;
    const bool bottom=s.global.y-y>.5f;
    const auto& cfg=a.config;
    auto color=a.tile(x,y);
    if (a.phase_==Phase::forming) {
        const auto id=a.origins_[cell];
        const auto t=ratio(a.time_,cfg.transform);
        if (!id) return {mix(a.old_->color(cell,bottom),color,smooth((t-.24f)/.32f))};
        const auto& p=a.pieces_[id-1];
        if (p.motion==Motion::waiting) {
            const float blend=smooth((t-.11f-.024f*(id-1))/.25f);
            return {mix(a.old_->color(cell,bottom),p.color,blend)};
        }
    }
    if (a.lines_ & (1u<<y)) {
        const auto age=a.time_-a.clearStart_;
        if (age<cfg.lineFlash) return {mix(color,white,smooth(3*ratio(age,cfg.lineFlash)))};
        return {scale(white,1-smooth(ratio(age-cfg.lineFlash,cfg.lineFade)))};
    }
    if (a.phase_==Phase::frozen || a.phase_==Phase::reveal) {
        const auto dim=scale(cfg.overColor,unit(cfg.overBrightness));
        const bool keep=(a.goal_[y] & (1u<<x))!=0;
        if (a.phase_==Phase::frozen)
            return {keep ? color : mix(color,dim,a.wave_[y])};
        return {keep ? mix(color,a.target_->color(cell,bottom),a.wave_[y])
                     : scale(dim,1-a.wave_[y])};
    }
    return {color};
}

// Sample a translated four-cell mask once per LED. Both LEDs in the same
// letter share the sample. Adjacent squares within a piece sum to one.
sFragment cBlockFall::piece(const sSample& s) noexcept
{
    const auto& p=*static_cast<const Piece*>(s.object.material.data);
    const auto& g=p.pose.geometry();
    const float u=int(s.global.x)-p.visualX, v=int(s.global.y)-p.visualY;
    const int x=int(std::floor(u)), y=int(std::floor(v));
    const float fx=u-x, fy=v-y;
    auto row=[&](int dy) {
        return (1-fx)*g.has(x,dy)+fx*g.has(x+1,dy);
    };
    float alpha=(1-fy)*row(y)+fy*row(y+1);
    if (p.trail && !alpha && g.has(x,y+1)) alpha=.18f;
    return {p.color,alpha};
}

bool cBlockFall::drawPiece(Scene& scene, Piece& p) noexcept
{
    const auto& g=p.pose.geometry();
    p.visualX=p.pose.x;
    p.visualY=p.pose.y;
    if (config.interpolate && p.fraction) {
        auto q=p.pose;
        if (p.motion==Motion::sliding) q.x+=p.targetX>q.x ? 1 : -1;
        else ++q.y;
        bool free=board_.fits(q,false);
        if (free && active_>1) {
            for (auto c:g.cells) {
                const int x=q.x+c.x,y=q.y+c.y;
                if ((board_.moving[y] & (1u<<x)) && !g.has(x-p.pose.x,y-p.pose.y)) free=false;
            }
        }
        if (free) {
            const float t=p.fraction*.001f;
            p.visualX+=(q.x-p.pose.x)*t;
            p.visualY+=(q.y-p.pose.y)*t;
        }
    }
    sObject o;
    o.position={p.visualX+g.width*.5f,p.visualY+g.height*.5f};
    o.geometry.half={g.width*.5f+1,g.height*.5f+1};
    o.material={{},piece,&p};
    o.layer=1;
    return scene.add(o);
}

sFragment cBlockFall::strip(const sSample& s) noexcept
{
    const auto& r=*static_cast<const Strip*>(s.object.material.data);
    return {r.owner->tile(int(s.global.x),r.source),unit(1-std::abs(int(s.global.y)-r.y))};
}

bool cBlockFall::drawRows(Scene& scene) noexcept
{
    const float t=smooth(ratio(time_-clearStart_-config.lineFlash-config.lineFade,config.collapse));
    int offset=0;
    for (int y=side-1;y>=0;--y) {
        if (lines_ & (1u<<y)) { ++offset; continue; }
        if (!board_.rows[y]) continue;
        auto& r=strips_[y];
        r={this,y,y+(config.interpolate ? offset*t : std::floor(offset*t))};
        sObject o;
        o.position={side*.5f,r.y+.5f};
        o.geometry.half={side*.5f,1.5f};
        o.material={{},strip,&r,ecBlend::add};
        if (!scene.add(o)) return false;
    }
    return true;
}

bool cBlockFall::plan(const sFrame& f, Scene& scene) noexcept
{
    if (!f.transition) return false;
    if (phase_==Phase::frozen || phase_==Phase::reveal) {
        const auto age=time_-stats_.topOut;
        const bool up=phase_==Phase::frozen;
        const float t=up ? ratio(age,config.gameOver) : ratio(age-config.gameOver,config.reveal);
        for (int y=0;y<side;++y)
            wave_[y]=up ? smooth(((t-.22f)*1.62f-(side-1-y)/float(side))/.16f)
                        : smooth((1.24f*t-y/float(side))/.20f);
    }
    if (lines_ && time_-clearStart_>=config.lineFlash+config.lineFade)
        return drawRows(scene);
    sObject o;
    o.position=o.geometry.half={side*.5f,side*.5f};
    o.material={{},field,this};
    if (!scene.add(o)) return false;
    for (unsigned i=0;i<count_;++i) {
        auto& p=pieces_[i];
        if (p.motion!=Motion::settled && p.motion!=Motion::waiting && !drawPiece(scene,p)) return false;
    }
    return true;
}
} // namespace nsWordClock
