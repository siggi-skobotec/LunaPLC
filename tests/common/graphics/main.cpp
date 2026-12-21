// SPDX-License-Identifier: Apache-2.0
#include "common/graphics/frame_queue.hpp"
#include "pipeline.hpp"
#include "matrix.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

using namespace nsWordClock;
using namespace nsGraphics;

static bool near(float a, float b) { return std::abs(a-b) < .0001f; }
static sColor sample(const Scene& scene, float x, float y)
{
    sVec p{x,y};
    sColor c;
    scene.rasterize(&p,&c,1);
    return c;
}

static void core()
{
    cPool<int,2> pool;
    assert(pool.add(1) && pool.add(2) && !pool.add(3));
    pool.erase(0);
    assert(pool.size()==1 && pool[0]==2 && pool.peak()==2);
    assert(near(blend({0,1,0},{{1,0,0},.25f},ecBlend::over).g,.75f));
    assert(blend({1,1,1},{{1,0,0},.25f},ecBlend::add).r==1);
    assert(near(mix({0,0,0},{1,0,0},.25f).r,.25f));
    assert(near(pointCoverage({.5f,.25f},{{1,.5f}}),.25f));
    Scene scene;
    scene.reset(123);
    sObject o;
    o.material.color = {1,0,0};
    o.scale = {4,1};
    o.rotation = 1.57079633f;
    o.position = {4,4};
    o.layer = 2;
    o.prepare = [](sObject& obj,uint64_t t) { assert(t==123); obj.opacity=.5f; };
    assert(scene.add(o));
    o = {};
    o.position = {4,4};
    o.material.color = {0,1,0};
    assert(scene.add(o));
    o.position = {-1,-1};
    assert(scene.add(o));
    scene.prepare({{0,0},{8,8}});
    assert(near(sample(scene,4,4).g,.5f) && near(sample(scene,4,5.5f).r,.5f));
    assert(!sample(scene,5,4).r && !sample(scene,-1,-1).g);
    // Reuse a formerly rotated slot, then sample both inclusive edges,
    // duplicate X coordinates and a backend that visits X out of order.
    scene.reset(124);
    o = {};
    o.position = {2,1};
    o.material.color = {1,0,0};
    assert(scene.add(o));
    scene.prepare({{0,0},{8,8}});
    sVec points[]={{0,1},{1.5f,1},{1.5f,1.25f},{2.5f,1},{4,1}};
    sColor colors[5];
    for (unsigned pass=0;pass<2;++pass) {
        scene.rasterize(points,colors,5);
        for (size_t i=0;i<5;++i)
            assert(colors[i].r==float(points[i].x>=1.5f && points[i].x<=2.5f));
        std::swap(points[0],points[3]);
    }
    sParticle p;
    p.acceleration.y=10;
    p.step(.02f);
    assert(near(p.position.y,.004f));
    float t;
    assert(intersects({1,0},{1,10},{{0,3},{2,4}},t) && near(t,.3f));
    assert(!intersects({3,0},{3,10},{{0,3},{2,4}},t));
    cFrameQueue<3> q;
    assert(q.begin()==0 && q.begin()==-1 && q.publish() && q.take()==0);
    assert(q.begin()==1 && q.publish() && q.begin()==2 && q.take()==-1);
    assert(q.state(0)==ecBuffer::transmitting && q.state(1)==ecBuffer::ready);
    assert(q.publish() && q.state(1)==ecBuffer::free);
    q.complete();
    assert(q.take()==2 && q.begin()==0);
    q.cancel();
    assert(!q.publish() && q.busy());
    q.complete();
    assert(!q.busy());
    puts("PASS transforms, layering, clipping, coverage, pools, swept collision and late DMA");
}

template<unsigned Bits, unsigned Zero, unsigned One>
static void mapping()
{
    using M = cMatrix<Bits,Zero,One>;
    M m;
    m.setup();
    uint8_t bytes[M::bytes]{};
    bool lit = false;
    Scene scene;
    scene.reset(0);
    sObject o;
    o.position = {7.5f,7.5f};
    o.geometry.half = {7.5f,7.5f};
    o.material.shade = [](const sSample& s) -> sFragment {
        return {rgb(uint8_t(s.global.x)+1,uint8_t(s.global.y)+1,
            s.global.y-int(s.global.y)<.5f ? 0x55 : 0xaa)};
    };
    assert(scene.add(o));
    scene.prepare({{0,0},{15,15}});
    for (unsigned y=0;y<15;++y) m.row(scene,y,1,bytes,lit);
    assert(lit);
    for (unsigned i=0;i<450;++i) {
        const unsigned x=i/30, j=x%2 ? 29-i%30 : i%30;
        const unsigned expected[] = {j/2+1,x+1,j%2 ? 0xaaU : 0x55U};
        for (unsigned ch=0;ch<3;++ch) {
            uint64_t raw=0;
            for (unsigned b=0;b<Bits;++b) raw=(raw<<8)|bytes[(3*i+ch)*Bits+b];
            for (unsigned b=0;b<8;++b) {
                assert((raw&((1u<<Bits)-1))==((expected[ch]&(1u<<b)) ? One : Zero));
                raw>>=Bits;
            }
        }
    }
    printf("PASS all 450 serpentine addresses, roles, GRB and %u-bit symbols\n",Bits);
}

struct Sink {
    int rows=0, produced=0, dropped=0;
    bool begin() { rows=0; return true; }
    void cancel() { ++dropped; }
    bool publish() { assert(rows==15); ++produced; return true; }
    void row(const Scene&,int y,float) { assert(y==rows++); }
};

static void commissioning()
{
    cAnimations a;
    cWordDisplay d;
    d.select(720);
    a.config.ambient = false;
    a.test.startup();
    constexpr uint64_t base = 0x100000000ULL;
    for (unsigned ms=0;ms<=14000;ms+=20) {
        if (ms==7500) d.select(725); // Cross a real minute boundary during the wipe.
        a.advance(d,base+ms);
        assert(a.plan());
        const auto phase=ms<500 ? ecLedTestPhase::blackout : ms<2000 ? ecLedTestPhase::fill :
                         ms<14000 ? ecLedTestPhase::wave : ecLedTestPhase::off;
        assert(a.test.phase()==phase && a.test.commissioning()==(ms<14000));
        assert(a.transitioning()==(ms>=2000 && ms<14000));
        const float level=a.test.brightness(a.config.brightness);
        assert(near(level,(ms<2000 ? 32.f : 64.f)/255.f));
        assert(near(a.test.brightness(.01f),.01f));
        if (ms<=2000) {
            const unsigned count=ms<500 ? 0 : std::min(30u,(ms-500)/50+1);
            for (size_t i=0;i<pixelCount;++i) {
                const auto c=sample(a.scene(),(i/2)%15+.5f,i/30+(i%2 ? .75f : .25f));
                assert(c.r==c.g && c.b==0);
                assert(near(c.r*level,i<count ? 32.f/255.f : 0));
            }
        }
        if (ms==8000) {
            // Wave at the centre, top left still yellow, no moving yellow bars.
            assert(near(sample(a.scene(),7.5f,7.25f).g,1));
            const auto corner=sample(a.scene(),.5f,.25f);
            assert(near(corner.r,.5f) && near(corner.g,.5f) && !corner.b);
            assert(!sample(a.scene(),.5f,1.25f).r);
        }
    }
    assert(!a.test.active() && !a.transitioning());
    const auto& selection=d.selection();
    uint8_t actual[cellCount*2];
    a.stable(actual);
    for (size_t i=0;i<cellCount;++i) {
        const bool logo=selection.owner[i]==layout::logoWord;
        const auto c=sample(a.scene(),i%15+.5f,i/15+.25f);
        const auto expected=cRainbowTexture::gradient(a.rainbowWave().config.palette,float(i/15*2)/29,false);
        const auto word=rgb(expected.r,expected.g,expected.b);
        const bool on=selection.owner[i]>=0;
        const auto packed=on ? (uint16_t(word.r*31+.5f)<<11) |
            (uint16_t(word.g*63+.5f)<<5) | uint16_t(word.b*31+.5f) : 0;
        assert((actual[2*i] | actual[2*i+1]<<8)==packed);
        const auto target=on && !logo ? word : sColor{};
        assert(near(c.r,target.r) && near(c.g,target.g) && near(c.b,target.b));
    }
    puts("PASS 25 black frames, 50 ms LED steps, seamless yellow row wipe, current RTC mask at 14 s");

    a.test.startRainbow();
    for (uint64_t t : {0ULL,1000ULL,2000ULL,8999ULL,9000ULL,4294967350ULL}) {
        a.advance(d,base+30000+t);
        assert(a.plan() && a.test.phase() == ecLedTestPhase::rainbow);
        assert(near(a.test.brightness(1),t<2000 ? float(t)/2000 : 1));
        for (size_t i = 0; i < pixelCount; ++i) {
            const auto x = (i/2)%15, y = i/30;
            const auto role = i%2 ? ecLedRole::bottom : ecLedRole::top;
            const auto color = cRainbowTexture().sample({t,x+y,29,ecLedRole::top});
            const auto filtered = cFireShader().filter(color,{t,i/2,cellCount,role});
            const auto c = sample(a.scene(),x+.5f,y+(i%2 ? .75f : .25f));
            assert(near(c.r,filtered.r/255.f) && near(c.g,filtered.g/255.f) && near(c.b,filtered.b/255.f));
        }
    }
    a.test.stop();
    a.advance(d,base+30000+4294967370ULL);
    assert(a.plan() && !a.transitioning() && !a.test.active());
    puts("PASS scanline rainbow, both roles, rollover, ramp and return");
}

static void timing()
{
    cWordDisplay d;
    d.select(720);
    cPipeline p;
    Sink s;
    unsigned cycles=0;
    auto tick=[&](unsigned ms){p.tick(ms,d,s,[&](){return ++cycles;},180000);};
    for (int i=0;i<1000;++i) {
        tick(i);
        assert(s.rows==std::clamp(i%20-1,0,15));
        assert(s.produced==(i+1)/20);
    }
    assert(p.stats.rendered==50 && !p.stats.missed && !p.stats.late);
    assert(p.stats.row.count==750 && p.stats.frame.average()==19);
    tick(1000);
    tick(1019);
    tick(1020);
    assert(s.dropped==1 && p.stats.missed==1 && s.produced==50);
    for (int i=1023;i<=1039;++i) tick(i);
    assert(s.produced==51 && p.stats.late==16);
    tick(1040);
    tick(1100);
    assert(s.dropped==2 && p.stats.missed==4);
    p.suspend(s);
    assert(s.dropped==3);
    for (unsigned ms=1103;ms<1140;++ms) { tick(ms); tick(ms); }
    assert(s.produced==52 && p.stats.missed==4);
    puts("PASS 50 Hz, tick plan, reserve, deadline drops and suspend");
}

static void fallback()
{
    cWordDisplay d;
    cAnimations a;
    a.config.master=false;
    a.theme(1).enabled=false; // Isolate the two test colors below.
    a.theme(3).enabled=false;
    a.theme(5).enabled=false;
    a.theme(2).enabled=false;
    a.theme(0).colors.sun={1,0,0};
    d.select(60);
    a.advance(d,0);
    a.theme(0).colors.sun={0,1,0};
    d.select(65);
    for (unsigned i=0;i<=100;++i) {
        a.advance(d,20+i*20);
        assert(a.plan());
        const auto shared=sample(a.scene(),.5f,.25f);
        assert(near(shared.r+shared.g,1) && near(shared.g,smooth(i/100.f)));
        assert(near(sample(a.scene(),6.5f,.25f).g,shared.g));
    }
    d.select(720,ecDisplayMode::simulation);
    a.advance(d,3000);
    // Both modes have a visible logo. Switching modes alone must not restart it.
    assert(a.plan() && near(sample(a.scene(),7.5f,7.25f).g,
        cBreathTexture::level({980,7,matrixSide,ecLedRole::top})/255.f));
    a.advance(d,4000);
    assert(a.plan() && near(sample(a.scene(),7.5f,7.25f).g,
        cBreathTexture::level({1980,7,matrixSide,ecLedRole::top})/255.f));
    d.select(720,ecDisplayMode::clock);
    a.advance(d,4020);
    assert(a.plan() && near(sample(a.scene(),7.5f,7.25f).g,
        cBreathTexture::level({2000,7,matrixSide,ecLedRole::top})/255.f));
    d.select(cWordDisplay::noTime);
    a.advance(d,4040);
    assert(a.plan() && !sample(a.scene(),7.5f,7.25f).g);
    puts("PASS 100-frame fade with shared cells, palette change and simulation");
}

static void overlap()
{
    // DREHBANK and KLINGELT both contain field (14,8). One owner must
    // survive the union even when the owner changes in a fade.
    sView old, current;
    constexpr size_t shared = 13*15+7;
    size_t ids[2]{}, count=0;
    for (size_t i=0;i<wordCount;++i)
        for (auto k=layout::offsets[i];k<layout::offsets[i+1];++k)
            if (layout::cells[k]==shared) { assert(count<2); ids[count++]=i; }
    assert(count==2);
    old.selection.owner[shared]=ids[0];
    current.selection.owner[shared]=ids[1];
    old.selection.words=uint64_t{1}<<ids[0];
    current.selection.words=uint64_t{1}<<ids[1];
    sWordObject a{&old,ids[0],0,0,true,&current}, b{&current,ids[1],0,0,false,nullptr};
    Scene scene;
    scene.reset(0);
    for (auto* word : {&a,&b}) {
        auto o=word->object();
        o.material.color={1,0,0};
        o.opacity=.5f;
        assert(scene.add(o));
    }
    scene.prepare({{0,0},{15,15}});
    assert(near(sample(scene,7.5f,13.25f).r,.5f));
    puts("PASS overlapping word masks with changing owner");
}

static void summer()
{
    cWordDisplay display;
    sView old, current;
    display.select(955);
    display.capture(old.selection);
    display.select(960);
    display.capture(current.selection);
    cSummerRain rain, repeat;
    rain.reset(42);
    repeat.reset(42);
    sConfiguration config;
    Scene scene;
    bool sawGlow=false, sawDrip=false, sawSplash=false, grew=false;
    for (unsigned ms=0;ms<=55000;ms+=20) {
        const sFrame frame{old,current,ms,ms,10000,ms<10000,true,config};
        rain.advance(frame);
        repeat.advance(frame);
        scene.reset(ms);
        assert(rain.plan(frame,scene));
        scene.prepare({{0,0},{15,15}});
        auto& pool=rain.particles();
        assert(pool.size()==repeat.particles().size());
        for (size_t j=0;j<pool.size();++j) {
            assert(pool[j].position.x==repeat.particles()[j].position.x);
            assert(pool[j].position.y==repeat.particles()[j].position.y);
        }
        if (ms==3480) {
            for (size_t i=0;i<cellCount;++i)
                if (old.active(i)) assert(rain.hit(i)<3160);
            assert(rain.hit(0)!=rain.hit(1));
        }
        if (ms>3500 && ms<9000) {
            auto c=sample(scene,.5f,.25f);
            if (c.r>0 && c.r<current.palette.sun.r && c.b<.15f) grew=true;
        }
        if (ms==10000) assert(!pool.size());
        if (ms>=10000 && !pool.size() && ms%100==0) {
            for (size_t i=0;i<cellCount;++i) {
                auto c=sample(scene,i%15+.5f,i/15+.25f);
                if (current.active(i)) assert(c.g>.3f);
                else { assert(c.g<.5f); sawGlow |= c.g>0; }
            }
        }
        if (ms>=10000 && pool.size()==1) {
            assert(ms>=30000);
            sawDrip=true;
        }
        if (ms>=10000 && pool.size()==3) {
            assert(sawDrip);
            assert(pool[0].velocity.x<0 && pool[1].velocity.x==0 && pool[2].velocity.x>0);
            if (!sawSplash) assert(pool[0].velocity.y<0 && pool[1].velocity.y<0 && pool[2].velocity.y<0);
            sawSplash=true;
        }
    }
    assert(sawGlow && sawDrip && sawSplash && grew);
    printf("PASS deterministic wash, growth, ambient glow and splash, peaks %zu objects / %zu particles\n",
           scene.peak(),rain.peak());
}

static void fire()
{
    cAnimations a;
    a.theme(3).enabled=false;
    a.theme(5).enabled=false;
    a.theme(2).enabled=false; // isolate the original two-theme rotation
    cWordDisplay d;
    sView old, current;
    d.select(955);
    d.capture(old.selection);
    a.advance(d,0);
    d.select(960);
    d.capture(current.selection);
    current.palette.rowColor = cFire::iron;
    bool sliding=false, spark=false, flicker=false;
    float last=-1;
    auto led = [&](size_t i, bool bottom=false) {
        return sample(a.scene(),i%15+.5f,i/15+(bottom ? .75f : .25f));
    };
    for (unsigned ms=0; ms<32000; ms+=20) {
        a.advance(d,ms+20);
        assert(a.plan() && a.transitioning()==(ms<10000));
        if (ms==0) assert(near(led(0).g,1) && near(led(0,true).g,139.f/255));
        if (ms==1800) {
            assert(led(0).b<.2f && led(224).b>.4f);
            assert(led(2).r==0 && led(214).r>0);
        }
        if (ms==3800) {
            for (size_t i=0;i<cellCount;++i)
                if (old.active(i)) assert(led(i).r==1 && led(i).g>.94f && led(i).b>.44f);
        }
        if (ms>5200 && ms<6300) {
            for (size_t i=0;i<cellCount;++i) {
                if (old.active(i) && !current.active(i)) assert(led(i).g<.9f);
                if (led(i).b>.33f && led(i).b>led(i).r && !current.active(i)) {
                    assert(i/15==8 || i/15==14);
                    sliding=true;
                }
            }
        }
        if (ms==7000 || ms==8400) {
            for (size_t i=0;i<cellCount;++i)
                if (current.active(i) && !old.active(i)) {
                    if (ms==7000) assert(led(i).b>led(i,true).b);
                    else assert(led(i).g>.94f && led(i).r==1);
                }
        }
        if (ms==10000) {
            uint8_t snapshot[cellCount*2];
            a.stable(snapshot);
            for (size_t i=0;i<cellCount;++i) {
                const auto c=led(i);
                if (current.active(i)) {
                    const auto iron=cFire::iron(i/15);
                    assert(near(c.r,1) && near(c.g,iron.g) && near(c.b,iron.b));
                    assert((snapshot[2*i+1]>>3)==31);
                } else if (current.selection.owner[i]==layout::logoWord) {
                    assert(!c.r && !c.g && !c.b);
                    assert((snapshot[2*i+1]>>3)==31);
                } else {
                    assert(c.r<.5f && (i/15>=12 || c.r==0));
                    assert(!snapshot[2*i] && !snapshot[2*i+1]);
                }
            }
        }
        if (ms>=10000 && ms<13000) {
            const float floor=led(224).r;
            flicker |= last>=0 && floor!=last;
            last=floor;
            assert(floor<=.271f);
        }
        if (ms>13000 && ms%100==0) {
            for (size_t i=0;i<12*15;++i)
                if (current.selection.owner[i]<0 && led(i).r>0) spark=true;
        }
    }
    assert(sliding && flicker && spark);
    for (size_t y=1;y<15;++y) {
        const auto prev=cFire::iron(y-1), row=cFire::iron(y);
        assert(row.g>=prev.g && row.b>=prev.b);
    }
    assert(cFire::iron(0).g<.05f && cFire::iron(14).b>.94f);
    d.select(964,ecDisplayMode::clock,59);
    a.advance(d,32020);
    a.advance(d,32980);
    d.select(965);
    a.advance(d,33000);
    a.advance(d,43000);
    assert(a.plan() && led(0).g>.85f); // automatic rotation back to rain
    a.resume(ecPreview::fire);
    a.advance(d,45000);
    d.select(969,ecDisplayMode::clock,59);
    a.advance(d,49000);
    a.advance(d,49980);
    d.select(970);
    a.advance(d,50000);
    a.advance(d,54000);
    assert(a.plan() && led(0).g>.9f && led(0).r==1);
    a.config.ambient=false;
    a.advance(d,60000);
    assert(a.plan() && led(0).g<.05f && led(224).r==0);
    printf("PASS fire rise, hot words, moving iron, cooling, low fire, sparks and rotation, peak %zu objects\n",
           a.scene().peak());
}

static void fireDay()
{
    cAnimations a;
    a.theme(3).enabled=false;
    a.theme(5).enabled=false;
    a.theme(2).enabled=false;
    a.theme(0).enabled=false;
    cWordDisplay display;
    display.select(1435,ecDisplayMode::simulation);
    a.advance(display,0);
    for (unsigned minute=0;minute<1440;minute+=5) {
        display.select(minute,ecDisplayMode::simulation);
        for (unsigned ms : {0,1800,3900,4400,4800,5100,5500,6200,7300,9999,10000})
        {
            a.advance(display,20+minute*60000+ms);
            assert(a.plan());
        }
    }
    printf("PASS all 288 five-minute boundaries with fire, peak %zu objects\n",a.scene().peak());
}

static void day()
{
    cAnimations a;
    cWordDisplay d;
    a.config.ambient=false;
    for (int minute=0;minute<1440;++minute) {
        const uint64_t ms=uint64_t(minute)*60000;
        if (minute && minute%5==0) {
            d.select(minute-1,ecDisplayMode::clock,59);
            a.advance(d,ms-1000);
            a.advance(d,ms-20);
        }
        d.select(minute);
        a.advance(d,ms);
        a.advance(d,ms+25000);
        // A 25-second scheduler gap exceeds the bounded launch work of one
        // tick. All pending crossings must still be processed before settling.
        for (unsigned tick=1;a.transitioning() && tick<=20;++tick)
            a.advance(d,ms+25000+20*tick);
        assert(!a.transitioning() && a.plan());
        sSelection selection;
        d.capture(selection);
        for (size_t i=0;i<cellCount;++i) {
            const auto c=sample(a.scene(),i%15+.5f,i/15+.25f);
            if (selection.owner[i]!=layout::logoWord) assert((std::max({c.r,c.g,c.b})>0)==(selection.owner[i]>=0));
        }
    }
    a.theme(1).enabled=false;
    d.select(1439,ecDisplayMode::clock,59);
    a.advance(d,86399000);
    a.advance(d,86399980);
    d.select(0);
    a.advance(d,86400000);
    a.config.master=false;
    a.advance(d,86400500);
    assert(a.plan() && sample(a.scene(),.5f,.25f).g==1);
    puts("PASS all 1440 minutes and disabling animation during wash");
}

static void pulseWave()
{
    auto level=[](unsigned t,unsigned x) {
        return cBreathTexture::level({t,x,matrixSide,ecLedRole::top});
    };
    for (unsigned t=0;t<=21000;t+=20) {
        for (unsigned x=0;x<=7;++x) {
            assert(level(t,x)==level(t,14-x));
            if (t>=1000) assert(level(t,x)>=31);
            if (t>=3000) assert(level(t,x)==level(t+20000,x));
        }
    }
    for (unsigned d=0;d<=7;++d) {
        const unsigned peak=2000+380*d;
        assert(level(peak,7+d)==255-8*d);
        assert(level(peak,7+d)>level(peak-380,7+d));
        assert(level(peak,7+d)>level(peak+380,7+d));
        assert(level(peak,7+d)==level(peak+20000,7+d));
    }
    assert(level(2000,0)==31 && level(4660,7)==52);
    for (auto mode : {ecDisplayMode::clock,ecDisplayMode::simulation}) {
        for (bool announced : {false,true}) {
            cAnimations a;
            cWordDisplay d;
            a.resume(ecPreview::digitalRain);
            d.select(1439,mode,58);
            a.advance(d,0);
            a.advance(d,3980);
            assert(a.plan());
            float previous[30];
            for (unsigned i=0;i<30;++i)
                previous[i]=sample(a.scene(),i/2+.5f,i%2 ? 7.75f : 7.25f).g;
            if (announced) d.select(1439,mode,59);
            else d.select(0,mode,0); // unexpected jump, no warning
            const unsigned change=announced ? 5000 : 4700;
            for (unsigned t=4000;t<change;t+=20) {
                a.advance(d,t);
                assert(!a.transitioning() && a.plan());
                for (unsigned i=0;i<30;++i) {
                    auto c=sample(a.scene(),i/2+.5f,i%2 ? 7.75f : 7.25f);
                    assert(c.g<=previous[i] && c.r==c.g && !c.b);
                    if (t==4340) assert(c.g>0);
                    if (t>=4680) assert(c.g==0);
                    previous[i]=c.g;
                }
            }
            d.select(0,mode,0);
            a.advance(d,change);
            assert(a.transitioning() && a.plan());
        }
    }
    puts("PASS 0.15 Hz mirrored wave, sustained edges, 30 LEDs dark before scheduled and unexpected changes");
}

static void transitionLogo()
{
    for (auto effect : {ecPreview::summerRain,ecPreview::fire,ecPreview::blocks,ecPreview::digitalRain,ecPreview::rainbowWave,ecPreview::fade}) {
        cAnimations clock, simulation;
        cWordDisplay real, simulated;
        clock.resume(effect);
        simulation.resume(effect);
        bool rainInMiddle=false;
        unsigned hold=0;
        float previous=0;
        for (unsigned ms=0;ms<=30000;ms+=20) {
            const int minute=ms ? 920 : 919;
            real.select(minute);
            simulated.select(minute,ecDisplayMode::simulation);
            clock.advance(real,ms);
            simulation.advance(simulated,ms);
            assert(clock.plan() && simulation.plan());
            const bool changing=simulation.transitioning();
            assert(changing==clock.transitioning());
            if (ms<=20) assert(changing==(ms==20));
            if (ms && !changing && !hold) hold=ms;
            const auto elapsed=ms-hold;
            // Fade from the initial summer theme targets the next palette (fire).
            const bool iron=ms && (effect==ecPreview::fire || effect==ecPreview::fade);
            const bool summer=!ms || effect==ecPreview::summerRain;
            const bool digital=ms && effect==ecPreview::digitalRain;
            const bool wave=ms && effect==ecPreview::rainbowWave;
            const auto upper=wave ? rgb(8,255,0) : summer ? rgb(255,255,0) : digital ? rgb(0,255,65) : iron ? cFire::iron(matrixSide/2) : sPalette{}.sun;
            const auto lower=wave ? rgb(0,255,8) : summer || digital || iron ? upper : sPalette{}.shade;
            const uint16_t packed=changing ? 0 : (uint16_t(upper.r*31+.5f)<<11) |
                (uint16_t(upper.g*63+.5f)<<5) | uint16_t(upper.b*31+.5f);
            uint8_t snapshot[cellCount*2], regular[cellCount*2];
            simulation.stable(snapshot);
            clock.stable(regular);
            assert(!std::memcmp(regular,snapshot,sizeof(regular)));
            for (size_t x=0;x<matrixSide;++x) {
                const size_t i=(matrixSide/2)*matrixSide+x;
                assert((snapshot[2*i] | snapshot[2*i+1]<<8)==packed);
                for (float y : {7.25f,7.75f}) {
                    const auto c=sample(simulation.scene(),x+.5f,y);
                    const auto actual=sample(clock.scene(),x+.5f,y);
                    assert(near(c.r,actual.r) && near(c.g,actual.g) && near(c.b,actual.b));
                    if (changing) {
                        if (c.b>0) rainInMiddle=true;
                    } else {
                        const bool bottom=y>7.5f;
                        const sTexturePoint p{elapsed,x,matrixSide,bottom ? ecLedRole::bottom : ecLedRole::top};
                        const auto ref=scale(bottom ? lower : upper,cBreathTexture::level(p)/255.f);
                        assert(near(c.r,ref.r) && near(c.g,ref.g) && near(c.b,ref.b));
                        if (!elapsed) assert(!c.r && !c.g && !c.b);
                    }
                }
            }
            if (!hold) continue;
            const auto center=sample(clock.scene(),7.5f,7.25f);
            const float light=iron ? center.r : center.g;
            if (elapsed<=2000) assert(light>=previous && light-previous<.025f);
            if (elapsed==2000) assert(near(light,1));
            previous=light;
            if (elapsed==6660) {
                assert(near(light,52.f/255));
                break;
            }
        }
        assert(hold && !simulation.transitioning());
        if (effect==ecPreview::summerRain || effect==ecPreview::rainbowWave) assert(rainInMiddle);
    }
    puts("PASS clock and simulation, 30 middle LEDs, dark restart, smooth rise, sustained glow");
}

static void preview()
{
    cSimulation sim;
    cWordDisplay display;
    cAnimations animations;
    auto frame = [&](uint64_t now) {
        display.select(sim.minute(now),ecDisplayMode::simulation,sim.second(now));
        animations.advance(display,now);
        assert(animations.plan());
    };
    assert(!sim.active() && sim.second(0)==255);
    sim.set(1436,0);
    sim.prepare(ecPreview::summerRain,101,120);
    animations.resume(sim.preview(120));
    assert(sim.minute(101)==1439 && sim.second(101)==55);
    assert(sim.minute(5119)==1439 && sim.second(5119)==59);
    for (unsigned ms=120; ms<15120; ms+=20) {
        frame(ms);
        assert(animations.transitioning()==(ms>=5120));
        assert(sim.phase(ms,animations.transitioning())==(ms>=5120 ? 2 : 1));
    }
    assert(sim.minute(5120)==0 && sim.second(5120)==0);
    frame(15120);
    assert(!animations.transitioning() && sim.phase(15120,false)==3);
    assert(animations.particlePeak()>0);

    // Advance the next boundary from the current display without starting
    // an immediate extra transition, then test another selection mid-fade.
    sim.prepare(ecPreview::fade,17100,17120);
    animations.resume(sim.preview(17120));
    frame(17120);
    assert(sim.minute(17120)==4 && sim.second(17120)==55 && !animations.transitioning());
    frame(21120);
    frame(22100);
    frame(22120);
    assert(animations.transitioning() && sim.minute(22120)==5);
    frame(24100);
    assert(animations.transitioning());
    frame(24120);
    assert(!animations.transitioning() && sim.phase(24120,false)==3);
    sim.prepare(ecPreview::fade,24200,24220);
    animations.resume(sim.preview(24220));
    frame(24220);
    frame(28220);
    frame(29200);
    frame(29220);
    assert(animations.transitioning());
    sim.prepare(ecPreview::summerRain,29231,29240);
    animations.resume(sim.preview(29240));
    frame(29240);
    assert(!animations.transitioning() && sim.minute(29240)==14 && sim.second(29240)==55);
    frame(34240);
    assert(animations.transitioning() && sim.minute(34240)==15);
    sim.set(cSimulation::off,34300);
    animations.resume();
    display.select(720);
    animations.advance(display,34320);
    assert(!sim.active() && !animations.transitioning() && animations.plan());
    assert(sample(animations.scene(),7.5f,7.25f).r==0);
    sim.set(60,40000);
    sim.prepare(ecPreview::fade,40000,40020);
    animations.resume(sim.preview(40020));
    frame(40020);
    frame(44020);
    frame(45000);
    frame(45020);
    frame(47020);
    assert(!animations.transitioning() && sim.preview(345019)==ecPreview::fade);
    frame(345020);
    assert(sim.minute(345020)==70 && sim.second(345020)==0);
    assert(sim.preview(345020)==ecPreview::automatic && sim.phase(345020,true)==0);
    frame(347020);
    assert(animations.transitioning()); // Both automatic themes last longer than a fade.
    puts("PASS 5 s preview, midnight, rearming, both durations, ambient and normal mode");
}

void blockCases();
void digitalRainCases();
void battleCases();
void patrolCases();
void fallingCases();
void rainbowWaveCases();

int main()
{
    core();
    mapping<4,8,12>();
    mapping<3,4,6>();
    timing();
    commissioning();
    fallback();
    overlap();
    summer();
    fire();
    fireDay();
    blockCases();
    digitalRainCases();
    battleCases();
    patrolCases();
    fallingCases();
    rainbowWaveCases();
    day();
    pulseWave();
    transitionLogo();
    preview();
}
