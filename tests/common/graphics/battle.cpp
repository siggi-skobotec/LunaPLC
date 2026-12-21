// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace nsWordClock;
using namespace nsGraphics;

void prepare(cBattle& b,const sView& old,const sView& goal,unsigned seed)
{
    b.begin(old.selection,goal.selection,seed);
    for (unsigned i=0;i<225 && (b.status()==cBattle::Status::building ||
                              b.status()==cBattle::Status::checking);++i) b.step();
}

void audit(const cBattle& battle,const sView& old,const sView& goal)
{
    const auto& p=battle.script();
    assert(p.duration<=20000 && p.end<=p.duration && p.recolor>p.decision);
    bool letters[cellCount]{},destinations[cellCount]{},hit[84]{};
    unsigned hostile=0,kill=0;
    for (size_t i=0;i<p.shots.size();++i) {
        const auto& s=p.shots[i];
        const int dir=s.to>s.from ? 1 : -1;
        if (dir<0) {
            assert(p.vehicle(s.fire)==s.x);
            if (s.actor>=0) {
                const auto& a=p.actors[unsigned(s.actor)];
                assert(!hit[unsigned(s.actor)] && a.x==s.x && a.y==s.to && a.hit==s.impact && a.ready<=a.hit);
                hit[unsigned(s.actor)]=true;
            } else assert(s.to==-1);
        } else {
            const auto& a=p.actors[unsigned(s.actor)];
            assert(a.x==s.x && a.y==s.from && a.ready<=s.fire && (!a.hit || s.fire<a.hit));
            ++hostile;
            if (s.to==13) {
                assert(p.vehicle(s.impact)==s.x && s.impact==p.decision && s.actor==p.survivor);
                ++kill;
            } else assert(s.to==15 && std::abs(p.vehicle(s.impact)-s.x)>=2);
        }
        // Independent of the renderer and of the planner's lane reservations:
        // evaluate each crossed half-row against the actual moving actors.
        const int steps=2*std::abs(s.to-s.from);
        for (int k=1;k<=steps;++k) {
            const unsigned t=s.fire+((s.impact-s.fire)*k+steps/2)/steps;
            const float y=s.from+dir*.5f*k;
            for (size_t j=0;j<p.actors.size();++j) {
                const auto& a=p.actors[j];
                if (int(j)==s.actor || t<a.spawn || (!a.permanent() && t>=a.hit+battle.config.blastMs)) continue;
                if (t>=a.ready && a.x!=s.x) continue;
                const auto v=p.position(a,t);
                assert(std::abs(v.x-s.x)>=.5f || std::abs(v.y-y)>=.5f);
            }
        }
    }
    assert(hostile>=2 && kill==unsigned(!p.victory));
    for (size_t i=0;i<p.actors.size();++i) {
        const auto& a=p.actors[i];
        assert(hit[i] || (!p.victory && int(i)==p.survivor));
        const int cell=a.y*15+a.x;
        assert(a.y<13 && a.x<15);
        if (a.kind==cBattle::Kind::letter) {
            assert(!letters[cell] && a.hit);
            letters[cell]=true;
        } else if (a.permanent()) {
            assert(!destinations[cell] && a.ready<=p.decision);
            destinations[cell]=true;
            auto v=p.position(a,p.decision);
            assert(v.x==a.x && v.y==a.y);
        } else assert(a.hit && a.hit+battle.config.blastMs<=p.decision);
    }
    for (size_t i=0;i<cellCount;++i) {
        assert(letters[i]==old.active(i));
        assert(destinations[i]==goal.active(i));
    }
}

void sampleEnd(cBattle& b,sView& old,sView& goal)
{
    Scene scene;
    sConfiguration c;
    unsigned duration=b.script().duration;
    for (auto ms : {0u,duration-20}) {
        const sFrame f{old,goal,ms,ms,duration,true,false,c};
        b.advance(f);
        scene.reset(ms);
        assert(b.plan(f,scene));
        scene.prepare({{0,0},{15,15}});
        for (unsigned i=0;i<cellCount;++i) for (bool lower : {false,true}) {
            sVec v{float(i%15)+.5f,float(i/15)+(lower ? .75f : .25f)};
            sColor value;
            scene.rasterize(&v,&value,1);
            const auto ref=(ms ? goal : old).color(i,lower);
            assert(std::abs(value.r-ref.r)<.0001f && std::abs(value.g-ref.g)<.0001f &&
                   std::abs(value.b-ref.b)<.0001f);
        }
    }
}

void day()
{
    unsigned valid=0,runs=0,slices=0,maximum=0,simple=0;
    for (int m=0;m<1440;m+=5) {
        cWordDisplay d;
        sView old,goal;
        d.select((m+1439)%1440);
        d.capture(old.selection);
        d.select(m);
        d.capture(goal.selection);
        bool clear=true;
        for (size_t i=195;i<225;++i) clear&=!old.active(i) && !goal.active(i);
        assert(clear==cBattle::eligible(old.selection,goal.selection));
        const unsigned block=(m+1435)%1440/5;
        assert((layout::battleBlock[block]==block)==clear);
        if (!clear) continue;
        ++valid;
        for (unsigned k=1;k<=32;++k) {
            cBattle b;
            b.config.victoryPercent=k%2 ? 100 : 0;
            prepare(b,old,goal,0x5979f1u*k+39*m);
            assert(b.matches(old.selection,goal.selection) && b.script().victory==bool(k%2));
            audit(b,old,goal);
            if (k<=2) sampleEnd(b,old,goal);
            slices=std::max(slices,b.slices());
            maximum=std::max(maximum,b.script().duration);
            simple+=b.slices()>45;
            ++runs;
        }
    }
    assert(valid==212 && simple>0);
    printf("PASS Battle %u eligible, %u plans, both winners, max %u ms, %u planning frames, 450 LED endpoints\n",
           valid,runs,maximum,slices);
}

void stacks()
{
    sView old,goal;
    cWordDisplay d;
    d.select(295);
    d.capture(old.selection);
    d.capture(goal.selection);
    // Eight ships in one lane. All eight old occupants must be removed,
    // starting with the nearest. The survivors lock in the reverse order.
    for (unsigned i=0;i<cellCount;++i)
        old.selection.owner[i]=goal.selection.owner[i]=(i%15==6 && i/15<=7) ? 0 : -1;
    for (unsigned win : {0u,100u}) {
        cBattle b;
        b.config.victoryPercent=win;
        prepare(b,old,goal,115);
        assert(b.status()==cBattle::Status::ready);
        audit(b,old,goal);
        int row=7;
        unsigned next=0;
        const auto& p=b.script();
        for (unsigned j=0;j<p.actors.size();++j) {
            const auto& a=p.actors[j];
            if (a.kind==cBattle::Kind::letter) assert(a.y==row--);
            if (a.permanent()) assert(a.y==next++);
        }
        assert(row==-1 && next==8);
    }
    for (int i : {195,224}) {
        old.selection.owner[i]=0;
        assert(!cBattle::eligible(old.selection,goal.selection));
        assert(!cBattle::eligible(goal.selection,old.selection));
        old.selection.owner[i]=-1;
    }
    for (unsigned limit : {0u,1u,5000u}) {
        cBattle b;
        b.config.maximumMs=limit;
        prepare(b,old,goal,77);
        assert(b.status()==cBattle::Status::unavailable && !b.script().actors.size());
    }
    puts("PASS Battle stacked lane, blocked old/new rows and impossible deadlines");
}

void deterministic()
{
    cWordDisplay d;
    sView old,goal;
    d.select(290);
    d.capture(old.selection);
    d.select(295);
    d.capture(goal.selection);
    cBattle a,b,c;
    prepare(a,old,goal,5147);
    prepare(b,old,goal,5147);
    prepare(c,old,goal,5148);
    assert(a.status()==cBattle::Status::ready && b.status()==a.status() && c.status()==a.status());
    assert(a.script().decision!=c.script().decision);
    sConfiguration config;
    Scene full,skipped;
    const auto duration=a.script().duration;
    for (unsigned t=0;t<duration;t+=20) {
        const sFrame f{old,goal,t,t,duration,true,false,config};
        a.advance(f);
        full.reset(t);
        assert(a.plan(f,full));
        if (t%260) continue;
        b.advance(f);
        skipped.reset(t);
        assert(b.plan(f,skipped));
        full.prepare({{0,0},{15,15}});
        skipped.prepare({{0,0},{15,15}});
        for (int y=0;y<30;++y) {
            sVec points[15];
            sColor x[15],z[15];
            for (int i=0;i<15;++i) points[i]={i+.5f,y*.5f+.25f};
            full.rasterize(points,x,15);
            skipped.rasterize(points,z,15);
            for (int i=0;i<15;++i)
                assert(x[i].r==z[i].r && x[i].g==z[i].g && x[i].b==z[i].b);
        }
    }
    puts("PASS Battle fixed seed replay, seed variation, identical colors across skipped frames");
}

void replay()
{
    cAnimations a;
    cWordDisplay d;
    cSimulation sim;
    sim.set(430,0); // action in the bottom rows
    sim.prepare(ecPreview::battle,0,0);
    assert(sim.minute(0)!=434);
    a.resume(ecPreview::battle);
    for (unsigned ms=0;ms<5000;ms+=20) {
        d.select(sim.minute(ms),ecDisplayMode::simulation,sim.second(ms));
        a.advance(d,ms);
        assert(!a.transitioning());
    }
    assert(a.battle().status()==cBattle::Status::ready);
    unsigned duration=a.battle().script().duration;
    for (unsigned ms=0;ms<duration;ms+=20) {
        d.select(sim.minute(ms+5000),ecDisplayMode::simulation,sim.second(ms+5000));
        a.advance(d,ms+5000);
        assert(a.transitioning() && !a.battleFallback() && a.plan());
    }
    a.advance(d,5000+duration);
    assert(!a.transitioning() && a.battle().script().actors.size()==0 && a.plan());
    a.battle().config.planningBudget=1;
    a.resume(ecPreview::battle);
    for (unsigned ms=0;ms<=5000;ms+=20) {
        d.select(ms<5000 ? 294 : 295,ecDisplayMode::simulation,(55000+ms)/1000%60);
        a.advance(d,ms+30000);
    }
    assert(a.battleFallback() && a.transitioning() && a.plan());
    a.advance(d,37000);
    assert(!a.transitioning());
    a.battle().config.planningBudget=200;
    a.resume(ecPreview::battle);
    d.select(294,ecDisplayMode::clock,55);
    for (unsigned ms=40000;ms<43500;ms+=20) a.advance(d,ms);
    assert(a.battle().status()==cBattle::Status::ready);
    a.resume();
    assert(!a.battle().script().shots.size() && !a.battle().script().route.size());
    puts("PASS Battle preview, blocked block bypass, planning limit, fallback and cancellation");
}
} // namespace

void battleCases()
{
    day();
    stacks();
    deterministic();
    replay();
}
