// SPDX-License-Identifier: Apache-2.0
#include "battle.hpp"
#include <cmath>

namespace nsWordClock {
namespace {
constexpr unsigned limit=20000;
unsigned travel(int delta,unsigned speed)
{
    return (1000u*unsigned(std::abs(delta))+speed-1)/speed;
}
bool occupied(const sSelection& s,unsigned i)
{
    return s.owner[i]>=0 && s.owner[i]!=layout::logoWord;
}
}

bool cBattle::eligible(const sSelection& from,const sSelection& to) noexcept
{
    if (from.minute<0 || to.minute<0) return false;
    for (unsigned i=13*matrixSide;i<cellCount;++i)
        if (occupied(from,i) || occupied(to,i)) return false;
    return true;
}

bool cBattle::matches(const sSelection& from,const sSelection& to) const noexcept
{
    return status_==Status::ready && before_==from.words && after_==to.words && eligible(from,to);
}

unsigned cBattle::random(unsigned lo,unsigned hi) noexcept
{
    return hi>lo ? lo+rng_.next()%(hi-lo+1) : lo;
}

void cBattle::release() noexcept
{
    hold_={};
    event_=nullptr;
    notice_=false;
    p_.actors.clear();
    p_.shots.clear();
    p_.route.clear();
    status_=Status::idle;
    p_.duration=time_=0;
}

void cBattle::begin(const sSelection& from,const sSelection& to,uint32_t seed) noexcept
{
    release();
    slices_=attempt_=0;
    status_=Status::unavailable;
    const auto& c=config;
    if (!eligible(from,to) || !c.drive || !c.entry || !c.exit || !c.shipMin ||
        !c.bulletSpeed || !c.enemySpeed || !c.colorMs || !c.disableMs || !c.wreckMs ||
        !c.blastMs || c.extraMin>c.extraMax || c.extraMin>10 || c.fireMax>2000 ||
        c.fireMin>c.fireMax || c.enemyMin>c.enemyMax || c.enemyMax>limit ||
        c.shipMin>c.shipMax || c.shipMax>1000 || c.drive>1000 || c.entry>1000 ||
        c.exit>1000 || c.bulletSpeed>1000 || c.enemySpeed>1000 || c.colorMs>limit ||
        c.disableMs>limit || c.wreckMs>limit || c.blastMs>limit) return;
    before_=from.words;
    after_=to.words;
    unsigned letters=0,ships=0;
    // Reserve every destination before assigning expendable actors or shots.
    for (unsigned y=0;y<13;++y) {
        goal_[y]=old_[y]=0;
        for (unsigned x=0;x<15;++x) {
            if (occupied(to,15*y+x)) { goal_[y]|=1u<<x; ++ships; }
            if (occupied(from,15*y+x)) { old_[y]|=1u<<x; ++letters; }
        }
    }
    if (!ships || !letters || ships>c.maxShips || ships+letters>82) return;
    rng_=gfx::cRandom(c.fixedSeed ? c.fixedSeed : seed);
    p_.victory=random(0,99)<c.victoryPercent;
    retry();
}

void cBattle::retry() noexcept
{
    release();
    if (++attempt_>std::min(config.attempts,4u)) { status_=Status::unavailable; return; }
    b_={};
    b_.simple=attempt_>1;
    b_.reverse=random(0,1);
    b_.split=random(7,8);
    while (b_.bottom<12 && !goal_[12-b_.bottom]) ++b_.bottom;
    b_.bottom=12-b_.bottom;
    p_.survivor=-1;
    p_.drift=random(0,1) ? 1 : -1;
    p_.route.add({0,int8_t(b_.reverse ? 16 : -2)});
    status_=Status::building;
}

bool cBattle::move(int x,unsigned earliest,unsigned speed) noexcept
{
    const auto prev=p_.route[p_.route.size()-1];
    const unsigned dt=travel(x-prev.x,speed);
    const unsigned t=std::max(earliest,prev.t+dt);
    if (t>limit) return false;
    // Hold at the previous station until the drive really has to start.
    if (p_.route.size()>1 && dt && t>prev.t+dt && !p_.route.add({uint16_t(t-dt),prev.x})) return false;
    return t==prev.t || p_.route.add({uint16_t(t),int8_t(x)});
}

bool cBattle::shoot(int id,unsigned earliest) noexcept
{
    auto& a=p_.actors[id];
    const auto& c=config;
    unsigned interval=b_.simple ? c.fireMin : random(c.fireMin,c.fireMax);
    const auto prev=p_.route[p_.route.size()-1];
    if (prev.x==a.x) interval=std::max(interval,c.blastMs+80);
    const unsigned flight=std::max(80u,travel(13-a.y,c.bulletSpeed));
    // A formation may still be arriving when the gun fires. A bolt must
    // stay below its row until the formation has fully docked.
    const unsigned lead=flight>60 ? flight-60 : 0;
    earliest=std::max(earliest,a.ready>lead ? a.ready-lead : 0u);
    if (!move(a.x,std::max(earliest,b_.lastFire+interval),c.drive)) return false;
    b_.lastFire=p_.route[p_.route.size()-1].t;
    const unsigned impact=b_.lastFire+flight;
    if (impact>limit) return false;
    a.hit=uint16_t(impact);
    b_.safe=std::max(b_.safe,impact);
    return p_.shots.add({uint16_t(b_.lastFire),a.hit,int8_t(a.x),13,int8_t(a.y),int8_t(id)});
}

bool cBattle::sector(bool first) noexcept
{
    const unsigned begin=first ? 0 : b_.split, end=first ? b_.split : 15;
    auto column=[&](unsigned i){ return b_.reverse ? 14-i : i; };
    if (first && !move(int(column(0)),random(670,920),config.entry)) return false;
    // Mix short local sweeps and reversals. In each stack clear the closest
    // obstacle first, including letters shared with the destination mask.
    unsigned order[15];
    for (unsigned i=begin;i<end;++i) order[i]=column(i);
    if (!b_.simple) for (unsigned i=begin;i+1<end;i+=2)
        std::swap(order[i],order[random(i,std::min(i+2,end-1))]);
    for (unsigned i=begin;i<end;++i) {
        const auto x=order[i];
        for (int y=12;y>=0;--y) if (old_[y]&(1u<<x)) {
            const int id=int(p_.actors.size());
            if (!p_.actors.add({0,0,0,uint8_t(x),uint8_t(y),Kind::letter,0}) || !shoot(id)) return false;
        }
    }
    if (first) {
        // A stray bolt in a cleared lane, before the invasion crosses it.
        if (!b_.simple) {
            const int x=column(end-1);
            if (!move(x,std::max(b_.lastFire+config.fireMax,b_.safe+config.blastMs),config.drive)) return false;
            b_.lastFire=p_.route[p_.route.size()-1].t;
            b_.safe=b_.lastFire+travel(14,config.bulletSpeed);
            if (b_.safe>limit || !p_.shots.add({uint16_t(b_.lastFire),uint16_t(b_.safe),int8_t(x),13,-1,-1})) return false;
        }
        b_.cleared=std::max(2820u,b_.safe+config.blastMs);
    }
    return true;
}

bool cBattle::dodge(int id,int reply) noexcept
{
    const auto& a=p_.actors[id];
    const unsigned start=std::max({unsigned(a.ready)+60,b_.nextEnemy,b_.safe});
    if (!move(a.x,start,config.drive)) return false;
    const unsigned t=p_.route[p_.route.size()-1].t;
    const unsigned end=t+travel(15-a.y,config.enemySpeed);
    if (end>limit || !p_.shots.add({uint16_t(t),uint16_t(end),int8_t(a.x),int8_t(a.y),15,int8_t(id)})) return false;
    b_.nextEnemy=t+random(config.enemyMin,config.enemyMax);
    const int side=a.x<3 ? 1 : a.x>11 ? -1 : (random(0,1) ? 1 : -1);
    const int escape=reply<0 ? a.x+side*int(random(2,3)) : p_.actors[reply].x;
    if (!move(a.x,t+random(55,115),config.drive) || !move(escape,0,config.drive) ||
        p_.route[p_.route.size()-1].t>t+travel(12-a.y,config.enemySpeed)) return false;
    // Shoot back from the neighbouring lane while the hostile shot is
    // still falling. Stay clear of its entire sweep, including the chassis.
    if (reply>=0 && !shoot(reply)) return false;
    return move(escape,end,config.drive);
}

bool cBattle::scouts() noexcept
{
    const unsigned lanes=b_.split-2;
    const unsigned capacity=std::min(config.extraMax,lanes*2);
    const unsigned n=b_.simple ? config.extraMin : random(std::max(config.extraMin,std::min(5u,capacity)),capacity);
    if (n<2 || n>capacity || n>config.maxShips) return false;
    const unsigned width=n<=3 ? n : (n+1)/2;
    const unsigned spacing=width==3 && lanes>=5 ? 2 : 1;
    const unsigned base=b_.reverse ? 16-b_.split : 1;
    const unsigned ready=std::max(b_.cleared+random(1580,2100),b_.safe);
    if (ready>limit) return false;
    b_.clearedTop=std::max(b_.clearedTop,ready+10);
    b_.first=p_.actors.size();
    b_.scouts=n;
    const unsigned paint=random(0,2);
    // Offset rows enter nose first. Shared steering keeps both ranks clear.
    for (unsigned i=0;i<n;++i) {
        const auto x=base+(i%width)*spacing;
        if (!p_.actors.add({uint16_t(b_.cleared),uint16_t(ready),0,uint8_t(x),
                           uint8_t(i<width ? 6 : 3),Kind::scout,uint8_t((paint+i/width)%3)})) return false;
    }
    const bool right=p_.route[p_.route.size()-1].x>int(base+width/2);
    const unsigned cols=std::min(n,width);
    const unsigned aim=b_.first+(right ? cols-1 : 0);
    const unsigned reply=right ? aim-2/spacing : aim+2/spacing;
    if (!dodge(aim,cols>=3 ? int(reply) : -1)) return false;
    for (unsigned i=0;i<cols;++i) {
        const unsigned k=right ? cols-i-1 : i;
        if (!p_.actors[b_.first+k].hit && !shoot(b_.first+k)) return false;
        if (k+width<n && !shoot(b_.first+k+width)) return false;
    }
    return true;
}

bool cBattle::wave(unsigned y) noexcept
{
    if (!goal_[y]) return true;
    const unsigned first=p_.actors.size();
    const unsigned speed=random(config.shipMin,config.shipMax);
    const bool drop=!(goal_[y]&b_.occupied);
    const unsigned flight=drop ? travel(y+1,speed) : travel(8,speed);
    // The top rank can enter behind the scouts, above every firing lane.
    // Later ranks approach from the flanks if a parked ship blocks descent.
    const unsigned spawn=y==0 ? b_.clearedTop : b_.safe+16;
    const unsigned ready=y==0 ? std::max(spawn+flight,b_.safe) : spawn+flight+random(70,170);
    if (ready>limit) return false;
    const bool reverse=p_.route[p_.route.size()-1].x>7;
    const unsigned paint=random(0,2);
    for (unsigned i=0;i<15;++i) {
        const unsigned x=reverse ? 14-i : i;
        if (!(goal_[y]&(1u<<x))) continue;
        if (!p_.actors.add({uint16_t(spawn),uint16_t(ready),0,uint8_t(x),uint8_t(y),
                            drop ? Kind::drop : Kind::flank,uint8_t(paint)})) return false;
        ++b_.ships;
    }
    const unsigned count=p_.actors.size()-first;
    if (y==0) {
        if (count+b_.scouts>config.maxShips) return false;
        const int rightmost=reverse ? p_.actors[first].x : p_.actors[first+count-1].x;
        p_.patrol=std::min(3,14-rightmost);
    }
    if (y<=6 && (b_.rank==0 || (!b_.simple && b_.rank==2 && random(0,1)))) {
        if (!dodge(first+random(0,std::min(2u,count-1)))) return false;
    }
    ++b_.rank;
    b_.occupied|=goal_[y];
    // Choose the final duelist among the last few columns of the lowest row.
    const bool last=y==b_.bottom;
    const unsigned pick=last ? random(count-std::min(3u,count),count-1) : count-1;
    for (unsigned k=0;k<count;++k) {
        const unsigned id=first+(k==count-1 ? pick : k==pick ? count-1 : k);
        if (last && k==count-1 && !p_.victory) {
            p_.survivor=int(id);
            break;
        }
        if (!shoot(id)) return false;
    }
    return true;
}

bool cBattle::finish() noexcept
{
    const auto& c=config;
    if (p_.victory) {
        p_.decision=b_.safe;
        const int x=p_.route[p_.route.size()-1].x;
        p_.depart=p_.decision+random(240,420);
        if (!move(x,p_.depart,c.drive) || !move(random(0,1) ? 16 : -2,0,c.exit)) return false;
        p_.recolor=std::max<unsigned>(p_.route[p_.route.size()-1].t,p_.decision+c.disableMs);
    } else {
        const auto& a=p_.actors[p_.survivor];
        if (!move(a.x,std::max({b_.safe+140,b_.nextEnemy,unsigned(a.ready)+80}),c.drive)) return false;
        const unsigned t=p_.route[p_.route.size()-1].t;
        p_.decision=t+std::max(120u,travel(13-a.y,c.enemySpeed));
        if (p_.decision>limit || !p_.shots.add({uint16_t(t),uint16_t(p_.decision),int8_t(a.x),
                                                int8_t(a.y),13,int8_t(p_.survivor)})) return false;
        p_.recolor=p_.decision+std::max(c.wreckMs,c.disableMs);
    }
    p_.end=p_.recolor+c.colorMs+60;
    if (p_.end>std::min(limit,c.maximumMs)) return false;
    p_.duration=std::max(p_.end,std::min({limit,c.maximumMs,c.preferredMs}));
    status_=Status::checking;
    return true;
}

bool cBattle::build() noexcept
{
    const auto phase=b_.phase++;
    if (phase==0) return sector(true);
    if (phase==1) {
        if (!sector(false)) return false;
        b_.clearedTop=std::max(b_.cleared+850,b_.safe+config.blastMs);
        return true;
    }
    if (phase==2) {
        if (!scouts()) return false;
        b_.safe+=config.blastMs;
        return true;
    }
    if (phase<16) return wave(phase-3);
    return finish();
}

gfx::sVec cBattle::Plan::path(unsigned first,unsigned end,unsigned t) const noexcept
{
    size_t lo=first,hi=end;
    while (lo+1<hi) {
        const auto mid=(lo+hi)/2;
        if (route[mid].t<=t) lo=mid; else hi=mid;
    }
    const auto& a=route[lo];
    if (hi==end || t<=a.t) return {float(a.x),float(a.y)};
    const auto& b=route[hi];
    const float u=gfx::smooth(float(t-a.t)/(b.t-a.t));
    return {a.x+(b.x-a.x)*u,a.y+(b.y-a.y)*u};
}

gfx::sVec cBattle::Plan::position(const Actor& a,unsigned t) const noexcept
{
    gfx::sVec v{float(a.x),float(a.y)};
    if (t>=a.ready) return v;
    const float u=gfx::unit(float(int(t)-a.spawn)/(a.ready-a.spawn));
    if (a.kind==Kind::scout) {
        // Each rank follows the same stair-step and reverses twice.
        const float side=gfx::smooth((u-.14f)*7)-2*gfx::smooth((u-.43f)*7)+gfx::smooth((u-.76f)*7);
        v.x+=side*drift;
        v.y+=-7+4*gfx::smooth(u*4)+gfx::smooth((u-.32f)*10)+gfx::smooth((u-.62f)*10)+gfx::smooth((u-.88f)*9);
    } else if (a.kind==Kind::drop && a.y==0) {
        v.y=-1+gfx::smooth(u*5);
        // The vanguard patrols the free top row while the scouts fight.
        v.x+=patrol*(gfx::smooth((u-.12f)*5)-gfx::smooth((u-.43f)*5))
             +std::min(1,patrol)*(gfx::smooth((u-.67f)*6)-gfx::smooth((u-.84f)*6.25f));
    } else if (a.kind==Kind::drop) v.y=-1+(a.y+1)*gfx::smooth(u);
    else v.x+=(a.x<8 ? -8 : 8)*(1-gfx::smooth(u));
    return v;
}

// Check the entire swept segment, including the time at which it crosses
// each intervening cell. The same test applies to rising and falling bolts.
bool cBattle::check(unsigned index) const noexcept
{
    const auto& s=p_.shots[index];
    const bool up=s.from==13;
    if (s.fire>=s.impact || s.impact>p_.decision || s.x<0 || s.x>=15) return false;
    if (up && p_.vehicle(s.fire)!=s.x) return false;
    if (!up && s.to==13 && (s.impact!=p_.decision || p_.vehicle(s.impact)!=s.x)) return false;
    if (!up && s.to==15) {
        // The entire vehicle must have left the hostile lane before impact.
        const unsigned at=s.fire+travel(12-s.from,config.enemySpeed);
        const float dx=p_.vehicle(at)-s.x;
        if (std::abs(dx)<2 || (p_.vehicle(s.impact)-s.x)*dx<4) return false;
    }
    unsigned live=1;
    for (unsigned j=0;j<index;++j) {
        const auto& q=p_.shots[j];
        if (q.fire>s.fire) return false;
        if (q.impact>s.fire) {
            ++live;
            if (s.x==q.x && (q.from==13)!=up) return false;
        }
    }
    if (live>config.maxShots) return false;
    for (unsigned j=0;j<p_.actors.size();++j) {
        const auto& a=p_.actors[j];
        if (int(j)==s.actor) {
            if (a.x!=s.x || a.y!=(up ? s.to : s.from)) return false;
            if (up ? (a.hit!=s.impact || a.ready>s.impact) :
                (a.ready>s.fire || (a.hit && a.hit<=s.fire))) return false;
            continue;
        }
        if (a.spawn>=s.impact || (!a.permanent() && a.hit+config.blastMs<=s.fire)) continue;
        // Scout airspace is reserved during its approach. No shots in that
        // sector before the ranks stop. Flank arrivals occupy a single row.
        if (a.kind==Kind::scout && s.fire<a.ready && std::abs(int(a.x)-s.x)<=1) return false;
        if (a.x!=s.x && !(a.kind==Kind::flank && s.fire<a.ready)) continue;
        if (a.y<std::min(s.from,s.to) || a.y>std::max(s.from,s.to)) continue;
        const unsigned at=s.fire+travel(int(a.y)-s.from,up ? config.bulletSpeed : config.enemySpeed);
        if (at<a.spawn || (!a.permanent() && at>=a.hit+config.blastMs)) continue;
        if (a.x==s.x || at<a.ready) return false;
    }
    return true;
}

bool cBattle::checkEnd() const noexcept
{
    uint16_t old[13]{},goal[13]{};
    unsigned missing=0,scouts=0;
    bool struck[84]{};
    for (size_t i=0;i<p_.shots.size();++i) {
        const auto& s=p_.shots[i];
        if (s.actor<0) continue;
        if (unsigned(s.actor)>=p_.actors.size()) return false;
        if (s.from==13) {
            if (struck[unsigned(s.actor)]) return false;
            struck[unsigned(s.actor)]=true;
        }
    }
    for (unsigned i=0;i<p_.actors.size();++i) {
        const auto& a=p_.actors[i];
        if (bool(a.hit)!=struck[i] || a.y>=13 || a.x>=15 || a.spawn>a.ready || (a.hit && a.hit<a.ready)) return false;
        if (!a.hit) {
            if (!a.permanent() || int(i)!=p_.survivor || a.ready>p_.decision) return false;
            ++missing;
        }
        if (a.kind==Kind::scout) { ++scouts; continue; }
        auto& row=a.permanent() ? goal[a.y] : old[a.y];
        if (row&(1u<<a.x)) return false;
        row|=1u<<a.x;
    }
    for (unsigned i=0;i<13;++i) if (goal[i]!=goal_[i] || old[i]!=old_[i]) return false;
    for (unsigned i=1;i+1<p_.route.size();++i)
        if (p_.route[i].x<0 || p_.route[i].x>14 || p_.route[i].t<=p_.route[i-1].t) return false;
    return scouts==b_.scouts && missing==unsigned(!p_.victory) && b_.ships<=config.maxShips &&
           p_.duration<=limit && p_.end<=p_.duration && p_.recolor>p_.decision;
}

void cBattle::step() noexcept
{
    if (status_!=Status::checking && status_!=Status::building) return;
    if (++slices_>std::min(config.planningBudget,220u)) {
        release();
        status_=Status::unavailable;
    } else if (status_==Status::building) {
        if (!build()) retry();
    } else {
        for (unsigned n=0;n<3 && b_.verify<p_.shots.size();++n)
            if (!check(b_.verify++)) { retry(); return; }
        if (b_.verify==p_.shots.size()) {
            if (checkEnd()) status_=Status::ready;
            else retry();
        }
    }
}
} // namespace nsWordClock
