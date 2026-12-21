// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace nsWordClock;
using namespace nsGraphics;
using State=cBattle::HoldState;
using Activity=cBattle::Activity;
void prepare(cBattle& b,const sSelection& s,unsigned duration,unsigned seed)
{
    b.startHold(s,duration,seed);
    for (unsigned ms=20;ms<=4500 && b.hold().state==State::building;ms+=20) b.advanceHold(ms);
}

void audit(const cBattle& b,const sSelection& s)
{
    const auto& h=b.hold();
    const auto& p=b.script();
    unsigned drives=0,visits=0,meetings=0;
    for (unsigned i=0;i<h.count;++i) {
        const auto& e=h.events[i];
        const bool duel=e.type==Activity::encounter;
        assert(e.start>=(i ? h.events[i-1].finish()+b.holdConfig.spacing : b.holdConfig.quietStart));
        assert(e.finish()+b.holdConfig.quietEnd<=h.available);
        assert(e.duration>=(duel ? 6000 : 4000) && e.duration<=(duel ? 10000 : 7000));
        assert(duel ? e.count>=1 && e.count<=4 : !e.count);
        drives+=e.type!=Activity::visit;
        visits+=e.type!=Activity::ground;
        meetings+=duel;
        if (e.type==Activity::ground) continue;
        // Check every integer cell between consecutive waypoints, including
        // both neighbours lit during interpolation.
        for (unsigned k=e.flight+1;k<e.end;++k) {
            const auto& a=p.route[k-1];
            const auto& z=p.route[k];
            assert(a.t<z.t && (a.x==z.x || a.y==z.y));
            for (int y=std::min(a.y,z.y);y<=std::max(a.y,z.y);++y)
                for (int x=std::min(a.x,z.x);x<=std::max(a.x,z.x);++x)
                    if (x>=0 && x<15 && y>=0) assert(y<13 && s.owner[15*y+x]<0);
        }
        for (unsigned k=0;k<e.count;++k) {
            const auto& q=p.shots[e.shots+k];
            assert(p.path(e.drive,e.flight,q.fire).x==q.x);
            for (int y=q.to;y<13;++y) assert(s.owner[15*y+q.x]<0);
            const auto ship=p.path(e.flight,e.end,q.impact);
            assert((q.x==ship.x && q.to==ship.y)==(k+1==e.count));
            if (k+1==e.count) assert(p.actors[e.ship].hit==q.impact && q.impact+b.config.blastMs<e.duration);
        }
    }
    assert(drives==h.ground && visits==h.visits && meetings==h.encounters && meetings<=1);
}

void statistics()
{
    unsigned ground[4]{},air[3]{},meetings=0,ok=0,failed=0,maxSlices=0,shots[5]{};
    uint64_t motion=0,total=0;
    cRandom seeds(0x711ef);
    for (unsigned minute=0;minute<1440;minute+=5) {
        cWordDisplay d;
        d.select((minute+1435)%1440);
        const auto old=d.selection();
        d.select(minute);
        const auto& s=d.selection();
        if (!cBattle::eligible(old,s)) continue;
        for (unsigned i=0;i<256;++i) {
            cBattle b;
            prepare(b,s,280000+20*(i%71),seeds.next());
            const auto& h=b.hold();
            if (h.state!=State::ready) { ++failed; continue; }
            audit(b,s);
            ++ground[h.ground-3];
            ++air[h.visits-1];
            meetings+=h.encounters;
            maxSlices=std::max(maxSlices,h.slices);
            total+=h.available;
            for (unsigned k=0;k<h.count;++k) {
                motion+=h.events[k].duration;
                ++shots[h.events[k].count];
            }
            ++ok;
        }
    }
    const double quiet=100.*(1.-double(motion)/total);
    printf("Patrol %u ready, %u failed, max %u slices, %.2f%% quiet, drives %u/%u/%u/%u, visits %u/%u/%u, meetings %u (%.2f%%), 0..3 misses %u/%u/%u/%u\n",
           ok,failed,maxSlices,quiet,ground[0],ground[1],ground[2],ground[3],air[0],air[1],air[2],
           meetings,100.*meetings/ok,shots[1],shots[2],shots[3],shots[4]);
    assert(ok==212*256 && !failed && quiet>=85 && quiet<=90);
    auto close=[&](unsigned n,unsigned percent){ return std::abs(n*100./ok-percent)<1.; };
    assert(close(ground[0],5) && close(ground[1],20) && close(ground[2],55) && close(ground[3],20));
    assert(close(air[0],20) && close(air[1],60) && close(air[2],20) && close(meetings,50));
    for (int i=1;i<=4;++i) assert(shots[i]>0);
}

void compare(const Scene& moving,const Scene& base,const sSelection& s,bool active)
{
    for (unsigned y=0;y<30;++y) {
        sVec v[15];
        sColor actual[15],ref[15];
        for (unsigned x=0;x<15;++x) v[x]={x+.5f,y*.5f+.25f};
        moving.rasterize(v,actual,15);
        base.rasterize(v,ref,15);
        for (unsigned x=0;x<15;++x) {
            if (active && s.owner[(y/2)*15+x]<0) continue;
            assert(actual[x].r==ref[x].r && actual[x].g==ref[x].g && actual[x].b==ref[x].b);
        }
    }
}

void playback()
{
    unsigned activities=0;
    for (unsigned win : {0u,100u}) {
        cAnimations a,quiet,replay;
        cWordDisplay d;
        for (auto* engine : {&a,&quiet,&replay}) {
            engine->battle().config.victoryPercent=engine==&replay ? 100-win : win;
            engine->battle().config.fixedSeed=5147;
            engine->battle().holdConfig.fixedSeed=8761;
            engine->resume(ecPreview::battle);
        }
        quiet.config.ambient=false;
        auto frame=[&](int t) {
            d.select(t<0 ? 564 : 565+t/60000,ecDisplayMode::simulation,(t+60000)/1000%60);
            for (auto* engine : {&a,&quiet,&replay}) engine->advance(d,t+5000);
        };
        for (int t=-5000;t<=0;t+=20) frame(t);
        const auto duration=a.battle().script().duration;
        assert(duration && a.battle().script().victory==bool(win));
        assert(replay.battle().script().victory!=bool(win));
        // A late first hold frame shortens the available time, not the quiet tail.
        const unsigned start=duration+180;
        for (unsigned t=start;t<start+3000;t+=20) frame(t);
        const auto& h=a.battle().hold();
        assert(h.state==State::ready && h.available==300000-start && h.encounters==1);
        const auto& other=replay.battle().hold();
        assert(other.state==State::ready && h.count==other.count);
        assert(quiet.battle().hold().state==State::off);
        for (unsigned i=0;i<h.count;++i) {
            const auto& e=h.events[i];
            const auto& same=other.events[i];
            assert(e.type==same.type && e.start==same.start && e.duration==same.duration);
            activities|=1u<<unsigned(e.type);
            for (unsigned ms=e.start-20;ms<=e.finish()+20;ms+=20) {
                const unsigned t=start+ms;
                d.select(565+t/60000,ecDisplayMode::simulation,t/1000%60);
                a.advance(d,t+5000);
                quiet.advance(d,t+5000);
                const bool active=ms>=e.start && ms<e.finish();
                assert(bool(a.battle().event())==active && a.plan() && quiet.plan());
                compare(a.scene(),quiet.scene(),d.selection(),active);
                // The same seed must reproduce every sampled LED even when
                // the previous battle had the other outcome and frames skip.
                if ((ms-e.start+20)%60==0) {
                    replay.advance(d,t+5000);
                    assert(replay.plan());
                    compare(replay.scene(),a.scene(),d.selection(),false);
                }
            }
        }
        frame(295000);
        assert(a.battle().hold().state==State::off && !a.battle().event());
        frame(299000);
        frame(299980);
        frame(300000);
        assert(a.transitioning() && a.plan());
    }
    assert(activities==7);
    puts("PASS Patrol 50 Hz protected words and logo, same seed across winners and skipped frames, next transition");
}

void cancel()
{
    cAnimations a;
    cWordDisplay d;
    a.battle().config.fixedSeed=5147;
    a.battle().holdConfig.fixedSeed=8761;
    a.resume(ecPreview::battle);
    for (int t=-5000;t<=24000;t+=20) {
        d.select(t<0 ? 564 : 565,ecDisplayMode::simulation,(t+60000)/1000%60);
        a.advance(d,t+5000);
    }
    auto& b=a.battle();
    const auto& h=b.hold();
    assert(h.state==State::ready);
    for (unsigned i=0;i<h.count;++i) if (h.events[i].type==Activity::encounter) {
        const auto& e=h.events[i];
        const unsigned t=18600+e.start+b.script().shots[e.shots].fire+40;
        d.select(565+t/60000,ecDisplayMode::simulation,t/1000%60);
        a.advance(d,t+5000);
        assert(a.plan() && b.event());
        a.resume();
        assert(!b.event() && !b.script().actors.size() && !b.script().route.size() && !b.script().shots.size());
        d.select(565);
        a.advance(d,t+5020);
        assert(a.plan() && !a.transitioning());
        sVec v{7.5f,14.25f};
        sColor color;
        a.scene().rasterize(&v,&color,1);
        assert(!color.r && !color.g && !color.b);
        puts("PASS Patrol cancellation during a live shot clears the entire event plan");
        return;
    }
    assert(false);
}

void failures()
{
    cBattle b;
    cWordDisplay d;
    d.select(425);
    prepare(b,d.selection(),280000,9);
    assert(b.hold().state==State::blocked);
    d.select(565);
    prepare(b,d.selection(),11000,9);
    assert(b.hold().state==State::schedule && b.takeNotice() && !b.takeNotice());
    b.holdConfig.encounterPercent=100;
    b.holdConfig.planningBudget=1;
    prepare(b,d.selection(),280000,9);
    assert(b.hold().state==State::budget);
    b.holdConfig.planningBudget=200;
    auto blocked=d.selection();
    for (unsigned i=0;i<195;++i) blocked.owner[i]=0;
    prepare(b,blocked,280000,9);
    assert(b.hold().state==State::path && !b.event() && !b.script().route.size());
    const auto failed=b.hold();
    prepare(b,d.selection(),280000,9);
    assert(b.hold().state==State::ready && failed.ground==b.hold().ground &&
           failed.visits==b.hold().visits && failed.encounters==b.hold().encounters);
    b.holdConfig.maxEncounters=0;
    prepare(b,d.selection(),280000,9);
    assert(b.hold().state==State::ready && !b.hold().encounters);
    puts("PASS Patrol blocked lanes, no safe path, short hold, budget, fixed draw and diagnostics");
}
}

void patrolCases()
{
    statistics();
    failures();
    playback();
    cancel();
}
