// SPDX-License-Identifier: Apache-2.0
#include "battle.hpp"
#include <cmath>

namespace nsWordClock {
using namespace nsGraphics;

void cBattle::advance(const sFrame& f) noexcept
{
    // One absolute playhead for motion, shots, blasts and color. The last
    // 60 ms are an exact hold, even if a render interval was skipped.
    time_=uint32_t(std::min(f.elapsed,p_.duration))*p_.end/p_.duration;
    previous_=&f.old;
    target_=&f.current;
}

sColor cBattle::burst(float t) const noexcept
{
    if (t<.35f) return mix(config.flash,config.flame,t/.35f);
    if (t<.72f) return mix(config.flame,config.ember,(t-.35f)/.37f);
    return scale(config.ember,unit((1-t)/.28f));
}

sFragment cBattle::sprite(const sSample& s) noexcept
{
    const auto& self=*static_cast<const cBattle*>(s.object.material.data);
    const auto& a=*static_cast<const Actor*>(s.object.geometry.data);
    const auto& p=self.p_;
    if (self.event_ && !self.free(int(s.global.x),int(s.global.y))) return {{},0};
    const auto& c=self.config;
    const auto t=self.time_;
    const bool lower=s.global.y-int(s.global.y)>.5f;
    const unsigned cell=15*a.y+a.x;
    const auto hue=c.fleets[a.paint];
    const auto hit=a.hit ? a.hit : p.decision;
    if (t<hit) {
        if (a.kind==Kind::letter) return {self.previous_->color(cell,lower)};
        // Translate both LEDs of a glyph together, including during descent.
        const sVec delta{s.local.x,int(s.global.y)+.5f-s.object.position.y};
        return {hue,pointCoverage(delta,{{1,1}})};
    }
    if (!a.permanent()) {
        float age=float(t-hit)/c.blastMs;
        if (self.event_) age=gfx::unit(age*(1.f+.06f*a.paint));
        return {self.burst(age)};
    }
    if (t>=p.recolor) {
        const float u=smooth(float(t-p.recolor)/c.colorMs);
        return {mix(c.disabled,self.target_->color(cell,lower),u)};
    }
    const float u=unit(float(t-hit)/c.disableMs);
    if (!a.hit) return {mix(hue,c.disabled,smooth(u))};
    const auto spark=mix(c.flash,c.flame,smooth(u*3));
    return {mix(spark,c.disabled,smooth((u-.24f)/.76f))};
}

sFragment cBattle::vehicle(const sSample& s) noexcept
{
    const float dx=std::abs(s.local.x);
    const bool muzzle=s.global.y<14;
    const float coverage=unit((muzzle ? 1.f : 2.f)-dx);
    return {muzzle ? s.object.material.color :
        static_cast<const cBattle*>(s.object.material.data)->config.player,coverage};
}

sFragment cBattle::projectile(const sSample& s) noexcept
{
    const auto& self=*static_cast<const cBattle*>(s.object.material.data);
    const auto& bolt=*static_cast<const Shot*>(s.object.geometry.data);
    if (self.event_ && s.global.y<13 && !self.free(int(s.global.x),int(s.global.y))) return {{},0};
    const float behind=s.local.y*(bolt.from==13 ? 1 : -1);
    float intensity=unit(1-std::abs(behind)/.82f);
    if (self.config.trails && behind>0)
        intensity=std::max(intensity,.4f*unit(1-behind/1.65f));
    // Patrol misses burn out in open sky, before the protected lettering.
    if (self.event_ && bolt.actor<0) intensity*=smooth(float(bolt.impact-self.time_)/60);
    return {s.object.material.color,intensity};
}

sFragment cBattle::explosion(const sSample& s) noexcept
{
    const auto& self=*static_cast<const cBattle*>(s.object.material.data);
    const float age=float(self.time_-self.p_.decision)/self.config.wreckMs;
    const float d=std::abs(s.local.x)+std::abs(s.local.y);
    const float u=(age-d*.095f)*1.5f;
    if (u<0 || u>=1) return {{},0};
    const auto color=(s.local.x*s.local.y>0 && u<.36f) ?
        mix(self.config.flash,self.config.enemy,u*2.7f) : self.burst(u);
    return {color,unit(1.43f-.27f*d)};
}

bool cBattle::plan(const sFrame&, Scene& scene) noexcept
{
    const auto t=time_;
    const auto& c=config;
    size_t count=0;
    const auto* e=event_;
    const size_t first=e ? e->ship : 0;
    const size_t end=e ? first+(e->type!=Activity::ground) : p_.actors.size();
    for (size_t i=first;i<end;++i) {
        const auto& a=p_.actors[i];
        if (t<a.spawn || (!a.permanent() && t>=a.hit+c.blastMs)) continue;
        auto v=e ? p_.path(e->flight,e->end,t) : p_.position(a,t);
        if (!c.subpixel) v={std::round(v.x),std::round(v.y)};
        sObject o;
        o.position={v.x+.5f,v.y+.5f};
        o.geometry={t<a.ready ? sVec{1,1.25f} : sVec{.5f,.5f},nullptr,&a};
        o.material={{},sprite,this,ecBlend::add};
        if (!scene.add(o)) return false;
        ++count;
    }
    const bool driving=!e || e->type!=Activity::visit;
    float x=!e ? p_.vehicle(t) : driving ? p_.path(e->drive,e->flight,t).x : 0;
    if (!c.subpixel) x=std::round(x);
    auto gun=c.player;
    if (!e && c.victoryFlash && p_.victory && t>=p_.decision && t<p_.depart) {
        const float u=float(t-p_.decision)/(p_.depart-p_.decision);
        gun=mix(gun,c.flash,4*u*(1-u));
    }
    const size_t lastShot=e ? e->shots+e->count : p_.shots.size();
    for (size_t i=e ? e->shots : 0;i<lastShot;++i) {
        const auto& s=p_.shots[i];
        if (t<s.fire) break;
        if (t>=s.impact) continue;
        const bool up=s.from==13;
        if (up && c.muzzle && t-s.fire<62) gun=c.flash;
        const float u=float(t-s.fire)/(s.impact-s.fire);
        float y=s.from+(s.to-s.from)*u;
        if (!c.subpixel) y=std::round(y);
        sObject o;
        o.position={s.x+.5f,y+.5f};
        o.geometry={{.48f,1.65f},nullptr,&s};
        o.material={up ? c.bullet : c.enemy,projectile,this,ecBlend::add};
        if (!scene.add(o)) return false;
        ++count;
    }
    if (e ? driving : (p_.victory ? t<p_.recolor : t<p_.decision)) {
        sObject o;
        o.position={x+.5f,14};
        o.geometry.half={2,1};
        o.material={gun,vehicle,this};
        if (!scene.add(o)) return false;
        ++count;
    } else if (!e && !p_.victory && t<p_.decision+c.wreckMs) {
        sObject o;
        o.position={x+.5f,14};
        o.geometry.half={2.5f,1};
        o.material={{},explosion,this};
        if (!scene.add(o)) return false;
        ++count;
    }
    peak_=std::max(peak_,count);
    return true;
}
} // namespace nsWordClock
