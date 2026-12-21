// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
using namespace nsWordClock;
using namespace nsGraphics;

float peak(sColor c) { return std::max({c.r,c.g,c.b}); }

void rainTail()
{
    cFallingBackground bg;
    Scene scene;
    // At the last LED the head and both trailing shades must pass in
    // sequence. Detect the actual period from the head crossing row 13.
    unsigned head[15]{},period[15]{},finished=0;
    for (unsigned t=0;t<26000;t+=10) {
        bg.advance(t,300000,2135,nullptr);
        scene.reset(t);
        assert(bg.plan(scene));
        scene.prepare({{0,0},{15,15}});
        for (int x=0;x<15;++x) {
            sVec points[]={{x+.5f,13.25f},{x+.5f,14.25f},{x+.5f,14.75f}};
            sColor out[3];
            scene.rasterize(points,out,3);
            assert(out[1].g==out[2].g && out[1].b==out[2].b);
            if (out[0].g==.6f) head[x]=t;
            if (out[1].g==.6f) {
                assert(head[x] && t>head[x]);
                period[x]=t-head[x];
            }
            if (!period[x]) continue;
            const unsigned dt=t-head[x]-period[x];
            if (dt==period[x]) assert(std::abs(out[1].g-.60f*153/255)<1e-6f);
            if (dt==2*period[x]) assert(std::abs(out[1].g-.60f*59/255)<1e-6f);
            if (dt==3*period[x]) {
                assert(!peak(out[1]));
                ++finished;
                period[x]=0;
            }
        }
    }
    assert(finished);
    puts("PASS Digital Rain two trailing greens fade completely below row 15");
}

void crossing(bool pieces)
{
    blocks::Config colors;
    cFallingBackground bg;
    Scene scene;
    unsigned groups=0, sizes=0, previous=0;
    unsigned active=0;
    // Track the leading edge in each column. It takes exactly twice as
    // long to go from row 6 to 8 as from 5 to 6, even across the hidden row.
    int first[15][15]{};
    for (unsigned t=0;t<=600000;t+=10) {
        bg.advance(t,300000,2135,pieces ? &colors : nullptr);
        if (!bg.count()) {
            if (active) {
                unsigned columns=0;
                for (auto& x:first) {
                    if (!x[5]) continue;
                    ++columns;
                    const int period=x[6]-x[5];
                    assert(period>=160 && period<=240);
                    assert(!x[7] && x[8]-x[6]==2*period && x[9]-x[8]==period);
                    for (int& v:x) v=0;
                }
                assert(pieces ? columns>=active : columns==active);
            }
            active=0;
            continue;
        }
        if (!active) {
            assert(bg.count()<=4 && bg.pieces()==pieces);
            sizes|=1u<<bg.count();
            ++groups;
            assert(t-previous>=10000 && t-previous<=20000);
            previous=t;
            active=bg.count();
        }
        scene.reset(t);
        assert(bg.plan(scene));
        scene.prepare({{0,0},{15,15}});
        for (int y=5;y<=9;++y) {
            sVec points[15];
            sColor out[15];
            for (int x=0;x<15;++x) points[x]={x+.5f,y+.25f};
            scene.rasterize(points,out,15);
            for (int x=0;x<15;++x) {
                const float v=peak(out[x]);
                assert(v<=.60001f && (y!=7 || v==0));
                if (v>0 && !first[x][y]) first[x][y]=int(t);
            }
        }
    }
    assert(groups>=30 && sizes==0b11110); // Counts 1, 2, 3 and 4 all occurred.
    bg.clear();
    for (unsigned t=0;t<21000;t+=20) {
        bg.advance(t,6000,2135,pieces ? &colors : nullptr);
        assert(!bg.count());
    }
}

void interrupt(ecPreview effect)
{
    cAnimations a;
    cWordDisplay d;
    a.resume(effect);
    unsigned interrupted=0;
    for (int ms=-5000;ms<80000;ms+=20) {
        d.select(ms<0 ? 564 : 565+ms/60000,ecDisplayMode::simulation,(ms+60000)/1000%60);
        a.advance(d,5000+ms);
        if (!a.falling().count()) continue;
        if (!interrupted) {
            interrupted=ms;
            a.config.ambient=false;
            a.advance(d,5000+ms+1);
            assert(!a.falling().count() && a.plan());
            a.config.ambient=true;
        } else {
            assert(ms-interrupted>=10000);
            a.resume(ecPreview::fade);
            assert(!a.falling().count());
            a.advance(d,5000+ms+1);
            assert(a.plan() && !a.falling().count());
            return;
        }
    }
    assert(false);
}

void background(ecPreview effect)
{
    cAnimations a,quiet;
    cWordDisplay d;
    for (auto* engine:{&a,&quiet}) {
        engine->blocks().config.fixedSeed=1;
        engine->resume(effect);
    }
    quiet.config.ambient=false;
    unsigned hold=0,groups=0,above=0,below=0;
    bool moving=false;
    float brightest=0;
    for (int ms=-5000;ms<300000;ms+=20) {
        d.select(ms<0 ? 564 : 565+ms/60000,ecDisplayMode::simulation,(ms+60000)/1000%60);
        for (auto* engine:{&a,&quiet}) engine->advance(d,5000+ms);
        assert(!quiet.falling().count());
        if (ms<0 || a.transitioning()) {
            assert(!a.falling().count());
            continue;
        }
        if (!hold) hold=ms;
        if (ms>=299000) assert(!a.falling().count());
        if (!moving && a.falling().count()) {
            if (!groups) assert(ms-hold>=10000 && ms-hold<=20000);
            ++groups;
        }
        moving=a.falling().count()!=0;
        if (!moving && ms%1000) continue;
        assert(a.plan() && quiet.plan());
        for (unsigned y=0;y<30;++y) {
            sVec points[15];
            sColor out[15],ref[15];
            for (int x=0;x<15;++x) points[x]={x+.5f,y*.5f+.25f};
            a.scene().rasterize(points,out,15);
            quiet.scene().rasterize(points,ref,15);
            for (int x=0;x<15;++x) {
                auto c=out[x],r=ref[x];
                if (!moving || y/2==7 || d.selection().owner[15*(y/2)+x]>=0) {
                    assert(c.r==r.r && c.g==r.g && c.b==r.b);
                } else if (peak(c)>0) {
                    if (y<14) ++above; else ++below;
                    brightest=std::max(brightest,peak(c));
                    if (effect==ecPreview::digitalRain) assert(!c.r && c.g>c.b);
                }
            }
        }
    }
    assert(hold>=20000 && groups>=13 && above && below && std::abs(brightest-.6f)<.00001f);
    printf("PASS %s hold: %u groups, 60%% peak, protected words and logo, quiet exit\n",
           effect==ecPreview::blocks ? "Blockfall" : "Digital Rain",groups);
}
}

void fallingCases()
{
    rainTail();
    crossing(false);
    crossing(true);
    for (auto effect:{ecPreview::digitalRain,ecPreview::blocks}) {
        background(effect);
        interrupt(effect);
    }
}
