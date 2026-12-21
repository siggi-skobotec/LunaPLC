// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace nsGraphics;
using namespace nsWordClock;
using namespace nsWordClock::blocks;

namespace {
void geometry()
{
    const uint16_t masks[]={0x000f,0x0033,0x0027,0x0036,0x0063,0x0071,0x0074};
    Board board;
    for (unsigned k=0;k<7;++k) {
        for (unsigned r=0;r<4;++r) {
            Pose p{Kind(k),0,0,r};
            const auto& g=p.geometry();
            const auto& next=shape(p.kind,r+1);
            unsigned mask=0;
            for (auto c:g.cells) {
                assert(g.has(c.x,c.y) && next.has(g.height-1-c.y,c.x));
                const auto bit=1u<<(4*c.y+c.x);
                assert(!(mask&bit));
                mask|=bit;
            }
            if (!r) assert(mask==masks[k]);
            assert(board.landing(p)==side-g.height);
            p.x=side-g.width;
            assert(board.fits(p));
            ++p.x;
            assert(!board.fits(p));
            p.x=-1;
            assert(!board.fits(p));
            p.x=0;
            p.y=-1;
            assert(!board.fits(p));
        }
    }
    Pose left{Kind::O,0,13,0}, right{Kind::O,2,13,0}, drop{Kind::I,1,0,1};
    board.reserve(left,true);
    assert(board.fits(right) && !board.fits(left) && board.landing(drop)==9);
    board.reserve(left,false);
    board.lock(left);
    assert(!board.fits(left) && board.landing(drop)==9);
    Pose edge{Kind::I,14,0,1};
    assert(board.fits(edge));
    ++edge.rotation;
    assert(!board.fits(edge));
    for (unsigned lines : {1u<<14, (1u<<10)|(1u<<13), 15u<<11}) {
        Board b;
        for (int y=0;y<side;++y) {
            b.rows[y]=(lines & (1u<<y)) ? full : 1;
            b.cells[y][0]=y+1;
        }
        assert(b.complete()==lines);
        b.compact(lines);
        int dest=side-1;
        for (int y=side-1;y>=0;--y) {
            if (lines & (1u<<y)) continue;
            assert(b.rows[dest]==1 && b.cells[dest][0]==y+1);
            --dest;
        }
        for (;dest>=0;--dest) assert(!b.rows[dest] && !b.cells[dest][0]);
    }
    puts("PASS seven masks, rotations, walls, active and locked collisions, single and multi-row collapse");
}

sColor sampleAt(const Scene& scene,int cell,bool bottom)
{
    sVec pos{cell%side+.5f,cell/side+(bottom?.75f:.25f)};
    sColor c;
    scene.rasterize(&pos,&c,1);
    return c;
}
void equal(sColor a,sColor b)
{
    assert(std::abs(a.r-b.r)<.0001f && std::abs(a.g-b.g)<.0001f && std::abs(a.b-b.b)<.0001f);
}
void checkView(const Scene& scene,const sView& view)
{
    for (int cell=0;cell<side*side;++cell)
        for (bool lower:{false,true}) equal(sampleAt(scene,cell,lower),view.color(cell,lower));
}

void paths()
{
    unsigned multi=0,vertical=0,success=0,minTime=UINT32_MAX,maxTime=0,occupied=0,peak=0;
    for (unsigned k=0;k<8*288;++k) {
        cAnimations a;
        auto& b=a.blocks();
        b.config.fixedSeed=k/288+1;
        cWordDisplay d;
        const int minute=k%288*5;
        a.resume(ecPreview::blocks);
        d.select((minute+1435)%1440);
        a.advance(d,0);
        sView old,goal;
        d.capture(old.selection);
        d.select(minute);
        d.capture(goal.selection);
        unsigned seen=0,end=0;
        for (unsigned t=0;t<=b.config.maximum;t+=20) {
            a.advance(d,20+t);
            if (!a.transitioning()) {
                end=t;
                assert(a.plan() && !b.active() && b.phase()==Phase::done);
                checkView(a.scene(),goal);
                for (auto row:b.board().rows) assert(!row);
                break;
            }
            if (!t) {
                assert(a.plan());
                checkView(a.scene(),old);
            }
            seen|=1u<<unsigned(b.phase());
            unsigned moving=0,settled=0;
            for (int y=0;y<side;++y) {
                assert(!(b.board().moving[y]&b.board().rows[y]));
                moving+=__builtin_popcount(b.board().moving[y]);
                settled+=__builtin_popcount(b.board().rows[y]);
            }
            assert(moving==4*b.active() && b.active()<=b.config.activeLimit);
            const auto& s=b.stats();
            const auto uncollapsed=b.phase()==Phase::forming ? 0 : __builtin_popcount(b.board().complete());
            assert(settled+side*(s.lines-uncollapsed)==4*s.locked);
            if (t==s.topOut && s.blocked) {
                assert(!b.board().fits(s.rejected) && s.rejected.y==0 && !moving);
                for (int i=0;i<side*side;++i)
                    if (goal.active(i)) assert(b.board().cells[i/side][i%side]);
                occupied+=settled;
            }
            if (s.blocked && t+20==s.topOut+b.config.gameOver) {
                assert(a.plan());
                for (int i=0;i<side*side;++i) {
                    const auto id=b.board().cells[i/side][i%side];
                    const auto expected=goal.active(i) ? b.config.colors[id-1] :
                        scale(b.config.overColor,b.config.overBrightness);
                    for (bool lower:{false,true}) equal(sampleAt(a.scene(),i,lower),expected);
                }
            }
            if (s.blocked && t+20==b.duration(a.config)) {
                assert(a.plan());
                checkView(a.scene(),goal);
            }
        }
        const auto& s=b.stats();
        assert(seen==63 && s.blocked && s.lines && s.grouped && s.letters>=2*s.grouped);
        assert(s.turns && s.slides && s.drops && end>=17000 && end<=b.config.maximum);
        minTime=std::min(minTime,end);
        maxTime=std::max(maxTime,end);
        peak=std::max(peak,s.grouped);
        success+=s.successLines>0;
        multi+=s.multi>0;
        vertical+=s.verticalClears>0;
    }
    assert(success==2304 && multi && vertical);
    printf("PASS 2304 runs, %u..%u ms, %u successful phases with clears, %u multi / %u vertical, "
           "%.1f cells at top-out, peak %u pieces\n",minTime,maxTime,success,multi,vertical,occupied/2304.,peak);
}

void previewAndTiming()
{
    for (unsigned interval : {20u,33u}) {
        cSimulation sim;
        cAnimations a;
        cWordDisplay d;
        a.blocks().config.fixedSeed=1;
        sim.set(915,0);
        sim.prepare(ecPreview::blocks,0,20);
        a.resume(sim.preview(20));
        bool seen=false;
        for (unsigned ms=20;ms<30000;ms+=interval) {
            d.select(sim.minute(ms),ecDisplayMode::simulation,sim.second(ms));
            a.advance(d,ms);
            assert(a.plan());
            const auto& b=a.blocks();
            if (ms<5020) assert(!a.transitioning() && sim.phase(ms,false)==1);
            if (b.phase()==Phase::frozen) {
                seen=true;
                assert(b.stats().blocked && b.stats().verticalClears);
                // Even the 30 Hz preview must replay the same logical moves.
                assert(b.stats().topOut==17360 && b.stats().locked==61);
            }
            if (b.phase()==Phase::reveal) {
                sView view;
                d.capture(view.selection);
                for (int i=0;i<side*side;++i) if (view.active(i)) {
                    const auto c=sampleAt(a.scene(),i,false);
                    assert(c.r+c.g+c.b>.1f);
                }
            }
        }
        assert(seen && sim.phase(30000,a.transitioning())==3 && !a.blocks().active());
    }
    puts("PASS 5 s preview, 50/30 Hz replay, vertical double and uninterrupted target letters");
}

void replay()
{
    cAnimations a,b;
    cWordDisplay d;
    d.select(535);
    for (auto* engine:{&a,&b}) {
        engine->resume(ecPreview::blocks);
        engine->blocks().config.fixedSeed=1;
        engine->advance(d,0);
    }
    d.select(540);
    for (unsigned ms=0;ms<23000;ms+=20) {
        a.advance(d,1000+ms);
        b.advance(d,7000+ms);
        assert(a.plan() && b.plan());
        assert(a.blocks().phase()==b.blocks().phase());
        for (int y=0;y<side;++y) {
            assert(a.blocks().board().rows[y]==b.blocks().board().rows[y]);
            for (int x=0;x<side;++x) {
                const int cell=y*side+x;
                const auto c=sampleAt(a.scene(),cell,false);
                equal(c,sampleAt(b.scene(),cell,false));
                assert(c.r>=0 && c.r<=1 && c.g>=0 && c.g<=1 && c.b>=0 && c.b<=1);
            }
        }
    }
    assert(a.blocks().stats().blocked && a.scene().peak()<=15);
    for (unsigned stop:{1260,4200,10000,15200,18000,20400}) {
        a.resume(ecPreview::blocks);
        d.select(535);
        a.advance(d,0);
        d.select(540);
        for (unsigned ms=0;ms<=stop;ms+=20) a.advance(d,100+ms);
        assert(a.plan() && a.transitioning());
        a.resume();
        assert(!a.blocks().active() && !a.transitioning());
        a.advance(d,25000);
        assert(a.plan() && !a.transitioning());
    }
    puts("PASS deterministic replay, draw budget, cancel and restart in all six phases");
}
} // namespace

void blockCases()
{
    geometry();
    paths();
    previewAndTiming();
    replay();
}
