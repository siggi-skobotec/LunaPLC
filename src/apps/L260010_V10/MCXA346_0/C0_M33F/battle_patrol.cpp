// SPDX-License-Identifier: Apache-2.0
#include "battle.hpp"
#include <cstdlib>

namespace nsWordClock {

const char* cBattle::reason(HoldState state) noexcept
{
    switch (state) {
    case HoldState::blocked: return "occupied lanes";
    case HoldState::schedule: return "insufficient time or invalid settings";
    case HoldState::path: return "no safe path";
    case HoldState::budget: return "planning budget exhausted";
    case HoldState::ready: return "ready";
    default: return "idle";
    }
}

void cBattle::failHold(HoldState reason) noexcept
{
    p_.route.clear();
    p_.actors.clear();
    p_.shots.clear();
    hold_.state=reason;
    hold_.count=0;
    event_=nullptr;
    notice_=true;
}

void cBattle::startHold(const sSelection& s,unsigned remainingMs,uint32_t seed) noexcept
{
    release();
    // Discard both the result and the random stream of the previous fight.
    p_.victory=false;
    p_.survivor=-1;
    p_.decision=p_.depart=p_.end=p_.recolor=0;
    if (!eligible(s,s)) { failHold(HoldState::blocked); return; }
    for (unsigned y=0;y<13;++y) {
        goal_[y]=0;
        for (unsigned x=0;x<15;++x)
            if (s.owner[15*y+x]>=0) goal_[y]|=1u<<x;
    }
    const auto fixed=holdConfig.fixedSeed ? holdConfig.fixedSeed : config.fixedSeed;
    rng_=gfx::cRandom(fixed ? fixed : seed);
    const auto& c=holdConfig;
    const auto weighted=[&](const auto& weights,unsigned first) {
        unsigned sum=0;
        for (auto w:weights) {
            if (w>1000000) return 0u;
            sum+=w;
        }
        if (!sum) return 0u;
        unsigned r=random(0,sum-1);
        for (auto w:weights) {
            if (r<w) return first;
            r-=w;
            ++first;
        }
        return 0u;
    };
    auto& h=hold_;
    h.available=remainingMs;
    attempt_=0;
    h.ground=weighted(c.groundWeights,3);
    h.visits=weighted(c.visitWeights,1);
    h.encounters=c.maxEncounters && random(0,99)<c.encounterPercent;
    if (!h.ground || !h.visits || !c.attempts || remainingMs>300000 ||
        c.quietStart>remainingMs || c.quietEnd>remainingMs-c.quietStart ||
        c.spacing>remainingMs || c.jitter>remainingMs ||
        !c.groundMin || c.groundMin>c.groundMax || c.groundMax>60000 ||
        !c.visitMin || c.visitMin>c.visitMax || c.visitMax>60000 ||
        !c.encounterMin || c.encounterMin>c.encounterMax || c.encounterMax>60000) {
        failHold(HoldState::schedule);
        return;
    }
    h.state=HoldState::building;
}

// Jitter the centre of one drive per time slot, then insert visitors
// into separate gaps. A retry never redraws either count or the encounter.
bool cBattle::scheduleHold() noexcept
{
    auto& h=hold_;
    const auto& c=holdConfig;
    h.count=h.built=0;
    p_.route.clear();
    p_.actors.clear();
    p_.shots.clear();
    const unsigned last=h.available-c.quietEnd;
    const unsigned slot=(last-c.quietStart)/h.ground;
    const unsigned meeting=h.encounters ? random(0,h.ground-1) : h.ground;
    for (unsigned i=0;i<h.ground;++i) {
        Event e{};
        e.type=i==meeting ? Activity::encounter : Activity::ground;
        e.duration=i==meeting ? random(c.encounterMin,c.encounterMax) : random(c.groundMin,c.groundMax);
        if (e.duration>slot) return false;
        const unsigned margin=(slot-e.duration)/2;
        const unsigned jitter=std::min(c.jitter,margin);
        e.start=c.quietStart+i*slot+margin-jitter+random(0,2*jitter);
        if (i && e.start<h.events[i-1].finish()+c.spacing) return false;
        h.events[h.count++]=e;
    }
    for (unsigned n=h.encounters;n<h.visits;++n) {
        Event e{};
        e.type=Activity::visit;
        e.duration=random(c.visitMin,c.visitMax);
        unsigned choices=0,index=0;
        for (unsigned i=0;i<=h.count;++i) {
            if ((i && h.events[i-1].type==Activity::visit) ||
                (i<h.count && h.events[i].type==Activity::visit)) continue;
            const unsigned lo=i ? h.events[i-1].finish()+c.spacing : c.quietStart;
            const unsigned hi=i<h.count ? h.events[i].start : last;
            const unsigned reserve=i<h.count ? c.spacing : 0;
            if (lo+e.duration+reserve>hi) continue;
            if (!random(0,choices++)) {
                index=i;
                e.start=random(lo,hi-reserve-e.duration);
            }
        }
        if (!choices) return false;
        for (unsigned i=h.count;i>index;--i) h.events[i]=h.events[i-1];
        h.events[index]=e;
        ++h.count;
    }
    return true;
}

bool cBattle::free(int x,int y) const noexcept
{
    return x>=0 && x<15 && y>=0 && y<13 && !(goal_[y]&(1u<<x));
}

// Axis-aligned legs between integer centres keep every nonzero sample
// of the bilinear footprint inside the same two neighbouring free cells.
bool cBattle::clear(int x,int y,int tx,int ty) const noexcept
{
    if (x!=tx && y!=ty) return false;
    const int dx=(tx>x)-(tx<x),dy=(ty>y)-(ty<y);
    const int distance=std::abs(tx-x)+std::abs(ty-y);
    for (int i=0;i<=distance;++i,x+=dx,y+=dy) {
        if (free(x,y)) continue;
        if ((i==0 || i==distance) && (x==-1 || x==15 || y==-1 || y==13)) continue;
        return false;
    }
    return true;
}

bool cBattle::key(unsigned t,int x,int y) noexcept
{
    return t<=60000 && p_.route.add({uint16_t(t),int8_t(x),int8_t(y)});
}

bool cBattle::visit(Event& e) noexcept
{
    const unsigned d=e.duration;
    const int edge=random(0,2);
    const int dx=edge==0 ? 1 : edge==1 ? -1 : 0, dy=edge==2;
    const int x=dy ? int(random(0,14)) : dx>0 ? -1 : 15;
    const int y=dy ? -1 : int(random(0,12));
    int depth=0;
    while (depth<15 && free(x+(depth+1)*dx,y+(depth+1)*dy)) ++depth;
    if (depth<3) return false;
    const int reach=random(3,std::min(depth,10));
    const int u=x+dx*reach,v=y+dy*reach;
    int side=random(0,1) ? 1 : -1;
    if (!free(u+side*dy,v+side*dx)) side=-side;
    int a=u,b=v;
    for (unsigned n=random(1,3);n && free(a+side*dy,b+side*dx);--n) {
        a+=side*dy;
        b+=side*dx;
    }
    const int exitX=dy ? a : (random(0,1) ? 15 : -1);
    const int exitY=dy ? -1 : b;
    const bool through=clear(a,b,exitX,exitY);
    if (!key(0,x,y) || !key(d*random(27,34)/100,u,v) || !key(d*40/100,u,v) ||
        !key(d*55/100,a,b) || !key(d*random(59,65)/100,a,b)) return false;
    if (through) return key(d,exitX,exitY);
    return key(d*74/100,u,v) && key(d,x,y);
}

bool cBattle::encounter(Event& e) noexcept
{
    const auto& c=config;
    if (!c.bulletSpeed || c.bulletSpeed>1000 || !c.maxShots || !c.blastMs || c.blastMs>2000) return false;
    const unsigned d=e.duration;
    const int y=random(9,11);
    const int dir=random(0,1) ? 1 : -1;
    const int edge=dir>0 ? -1 : 15;
    // Reserve the entire escape corridor down to the muzzle, including the
    // columns of any missed shots. Approach only from an unobstructed side.
    int lanes[11],count=0;
    for (int x=1;x<=11;++x) {
        if (clear(x,y,x,13) && clear(x+1,y,x+1,13) && clear(x+2,y,x+2,13) &&
            clear(edge,y,x,y)) lanes[count++]=x;
    }
    if (!count) return false;
    const int left=lanes[random(0,count-1)];
    const unsigned misses=random(0,std::min(holdConfig.maxMisses,3u));
    const unsigned detect=d*random(29,35)/100;
    const unsigned first=d*43/100;
    const unsigned step=(d*23/100)/(misses+1);
    const unsigned flight=std::max(120u,(1000u*(13-y)+c.bulletSpeed-1)/c.bulletSpeed);
    if (step<flight+60 || step<c.fireMin) return false;
    auto lane=[&](unsigned i){ return left+int((i+(dir<0))%2)*2; };
    const int entry=lane(0)<7 ? -2 : 16;
    const int inspect=std::clamp(lane(0)+(entry<0 ? -1 : 1)*int(random(1,3)),0,14);
    if (!key(0,entry) || !key(d/5,inspect) || !key(d/4,inspect) ||
        !key(detect,lane(0)) || !key(detect+d/24,lane(0))) return false;
    unsigned hit=0;
    for (unsigned j=0;j<=misses;++j) {
        const unsigned fire=first+(j+1)*step;
        const int x=lane(j+1);
        const bool last=j==misses;
        hit=fire+flight;
        if (hit+c.blastMs>=d || !key(fire-45,x) || !key(fire,x) ||
            !p_.shots.add({uint16_t(fire),uint16_t(hit),int8_t(x),13,int8_t(y),
                          int8_t(last ? int(e.ship) : -1)})) return false;
    }
    const int resume=std::clamp(lane(misses+1)+(random(0,1) ? 1 : -1)*int(random(2,5)),1,13);
    if (!key(hit+d/20,lane(misses+1)) || !key(d*84/100,resume) ||
        !key(d,random(0,1) ? 16 : -2)) return false;
    e.flight=p_.route.size();
    if (!key(random(0,d/10),edge,y) || !key(detect,lane(0),y) || !key(first,lane(0),y)) return false;
    for (unsigned j=0;j<=misses;++j) {
        const unsigned fire=first+(j+1)*step;
        // A feint draws a shot into the abandoned lane. On the final pass
        // the vehicle catches up before the visitor can change direction.
        if (!key(fire-step/2,lane(j+1),y)) return false;
        if (j<misses && !key(fire-10,lane(j+2),y)) return false;
        if (!key(fire+flight,lane(j+1+(j<misses)),y)) return false;
    }
    return true;
}

bool cBattle::buildEvent(Event& e) noexcept
{
    const unsigned d=e.duration;
    e.drive=e.flight=p_.route.size();
    e.shots=p_.shots.size();
    e.ship=p_.actors.size();
    if (e.type==Activity::ground) {
        const int entry=random(0,1) ? -2 : 16;
        const int first=entry<0 ? int(random(2,7)) : int(random(7,12));
        int inspect=first;
        // Prefer a stop underneath one of the stationary letters.
        unsigned choices=0;
        for (int x=1;x<14;++x) {
            if (std::abs(x-first)<3) continue;
            for (int y=12;y>=0;--y) if (y!=7 && !free(x,y)) {
                if (!random(0,choices++)) inspect=x;
                break;
            }
        }
        const int turn=inspect+(inspect>7 ? -1 : 1)*int(random(1,4));
        if (!key(0,entry) || !key(d*random(21,29)/100,first) ||
            !key(d*34/100,first) || !key(d*56/100,inspect) ||
            !key(d*random(60,67)/100,inspect) || !key(d*76/100,turn) ||
            !key(d,random(0,1) ? 16 : -2)) return false;
        e.flight=p_.route.size();
    } else {
        if (e.type==Activity::visit ? !visit(e) : !encounter(e)) return false;
        const auto& last=p_.route[p_.route.size()-1];
        const bool duel=e.type==Activity::encounter;
        const uint16_t hit=duel ? last.t : UINT16_MAX;
        if (!p_.actors.add({p_.route[e.flight].t,last.t,hit,uint8_t(duel ? last.x : 0),
                            uint8_t(duel ? last.y : 0),Kind::scout,uint8_t(random(0,2))})) return false;
    }
    // Reserve travel time at the shared speed limits. Distribute the
    // remaining time across the authored movements and inspection stops.
    if (e.type!=Activity::encounter) {
        const auto first=e.drive;
        const unsigned end=p_.route.size();
        const unsigned cruise=random(config.shipMin,config.shipMax);
        const auto travel=[&](unsigned i) {
            const auto& a=p_.route[i-1];
            const auto& b=p_.route[i];
            const auto speed=e.type==Activity::visit ? cruise :
                i==first+1u ? config.entry : i+1==end ? config.exit : config.drive;
            const unsigned distance=std::abs(a.x-b.x)+std::abs(a.y-b.y);
            return speed ? (1000*distance+speed-1)/speed : d;
        };
        unsigned required=0;
        for (unsigned i=first+1;i<end;++i) required+=travel(i);
        if (required>=d) return false;
        unsigned passed=0;
        for (unsigned i=first+1;i<end;++i) {
            passed+=travel(i);
            auto& at=p_.route[i].t;
            at=passed+at*(d-required)/d;
        }
    }
    e.count=p_.shots.size()-e.shots;
    e.end=p_.route.size();
    return validate(e);
}

bool cBattle::validate(const Event& e) const noexcept
{
    const auto& r=p_.route;
    for (unsigned i=e.drive;i<e.end;++i) {
        if (r[i].t>e.duration) return false;
        if (i==e.drive || i==e.flight) continue;
        if (r[i].t<=r[i-1].t) return false;
        if (i>e.flight && !clear(r[i-1].x,r[i-1].y,r[i].x,r[i].y)) return false;
    }
    if (e.type!=Activity::visit &&
        (r[e.drive].t || std::abs(r[e.drive].x-7)!=9 || std::abs(r[e.flight-1].x-7)!=9 ||
         r[e.flight-1].t!=e.duration)) return false;
    if (e.type==Activity::ground) return !e.count;
    const auto& a=p_.actors[e.ship];
    if (e.type==Activity::visit) {
        const auto end=r[e.end-1];
        return !e.count && end.t==e.duration && (end.x==-1 || end.x==15 || end.y==-1);
    }
    if (!e.count || e.count>4 || a.hit+config.blastMs>=e.duration) return false;
    for (unsigned i=0;i<e.count;++i) {
        const auto& s=p_.shots[e.shots+i];
        const bool hit=i+1==e.count;
        if (!clear(s.x,s.from,s.x,s.to) || p_.path(e.drive,e.flight,s.fire).x!=s.x ||
            s.impact<=s.fire || (i && p_.shots[e.shots+i-1].impact>s.fire)) return false;
        // The visitor holds its lane for the complete flight of each bolt.
        const auto at=p_.path(e.flight,e.end,s.fire);
        if ((at.x==s.x)!=hit || at.y!=s.to) return false;
        for (unsigned k=e.flight;k<e.end;++k)
            if (r[k].t>s.fire && r[k].t<=s.impact && r[k].x!=at.x) return false;
        if (hit && (s.actor!=e.ship || a.hit!=s.impact || a.x!=s.x || a.y!=s.to)) return false;
    }
    return true;
}

void cBattle::advanceHold(unsigned elapsed) noexcept
{
    auto& h=hold_;
    if (h.state==HoldState::building) {
        if (++h.slices>std::min(holdConfig.planningBudget,200u) ||
            (h.count && elapsed>=h.events[0].start)) {
            failHold(HoldState::budget);
            return;
        }
        if (!h.count) {
            ++h.attempt;
            if (!scheduleHold()) {
                h.count=0;
                if (h.attempt>=holdConfig.attempts) failHold(HoldState::schedule);
            }
            return;
        }
        auto& e=h.events[h.built];
        if (!buildEvent(e)) {
            // Retry paths independently so a narrow entrance does not
            // discard the other valid routes or bias the original draw.
            while (p_.route.size()>e.drive) p_.route.erase(p_.route.size()-1);
            while (p_.actors.size()>e.ship) p_.actors.erase(p_.actors.size()-1);
            while (p_.shots.size()>e.shots) p_.shots.erase(p_.shots.size()-1);
            if (++attempt_>=holdConfig.attempts) {
                if (h.attempt>=holdConfig.attempts) failHold(HoldState::path);
                else { h.count=0; attempt_=0; }
            }
            return;
        }
        attempt_=0;
        if (++h.built<h.count) return;
        unsigned drives=0,visits=0,duels=0;
        for (unsigned i=0;i<h.count;++i) {
            const auto& item=h.events[i];
            drives+=item.type!=Activity::visit;
            visits+=item.type!=Activity::ground;
            duels+=item.type==Activity::encounter;
            if (item.start<(i ? h.events[i-1].finish()+holdConfig.spacing : holdConfig.quietStart) ||
                item.finish()+holdConfig.quietEnd>h.available) {
                failHold(HoldState::schedule);
                return;
            }
        }
        if (drives!=h.ground || visits!=h.visits || duels!=h.encounters) {
            failHold(HoldState::schedule);
            return;
        }
        h.state=HoldState::ready;
        notice_=true;
    }
    if (h.state!=HoldState::ready) return;
    const auto previous=event_;
    while (h.cursor<h.count && elapsed>=h.events[h.cursor].finish()) ++h.cursor;
    event_=h.cursor<h.count && elapsed>=h.events[h.cursor].start ? &h.events[h.cursor] : nullptr;
    if (event_) time_=elapsed-event_->start;
    if (previous!=event_) notice_=true;
}
} // namespace nsWordClock
