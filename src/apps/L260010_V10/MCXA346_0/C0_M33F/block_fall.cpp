// SPDX-License-Identifier: Apache-2.0
#include "block_fall.hpp"
#include <cstdlib>

namespace nsWordClock {
namespace blocks {
namespace {
constexpr Shape make(Cell a, Cell b, Cell c, Cell d)
{
    Shape s{{a,b,c,d},0,0,{}};
    for (auto p:s.cells) {
        if (p.x>=s.width) s.width=p.x+1;
        if (p.y>=s.height) s.height=p.y+1;
        s.rows[p.y] |= 1u<<p.x;
    }
    return s;
}
constexpr Shape turn(Shape s)
{
    auto rotate=[&](Cell p) { return Cell{int8_t(s.height-1-p.y),p.x}; };
    return make(rotate(s.cells[0]),rotate(s.cells[1]),rotate(s.cells[2]),rotate(s.cells[3]));
}
struct Atlas {
    Shape shapes[7][4]{};
    constexpr Atlas()
    {
        shapes[0][0]=make({0,0},{1,0},{2,0},{3,0});
        shapes[1][0]=make({0,0},{1,0},{0,1},{1,1});
        shapes[2][0]=make({0,0},{1,0},{2,0},{1,1});
        shapes[3][0]=make({1,0},{2,0},{0,1},{1,1});
        shapes[4][0]=make({0,0},{1,0},{1,1},{2,1});
        shapes[5][0]=make({0,0},{0,1},{1,1},{2,1});
        shapes[6][0]=make({2,0},{0,1},{1,1},{2,1});
        for (auto& kind:shapes)
            for (int r=1;r<4;++r) kind[r]=turn(kind[r-1]);
    }
};
constexpr Atlas atlas;
constexpr unsigned orientations[]={2,1,4,2,2,4,4};
}
const Shape& shape(Kind kind, unsigned rotation) noexcept
{
    return atlas.shapes[unsigned(kind)][rotation%4];
}
bool Board::fits(const Pose& p, bool checkMoving) const noexcept
{
    const auto& g=p.geometry();
    if (p.x<0 || p.y<0 || p.x+g.width>side || p.y+g.height>side) return false;
    for (int i=0;i<g.height;++i) {
        const int row=p.y+i;
        if ((rows[row] | (checkMoving ? moving[row] : 0)) & (g.rows[i]<<p.x)) return false;
    }
    return true;
}
int Board::landing(Pose p) const noexcept
{
    if (!fits(p)) return -1;
    do { ++p.y; } while (fits(p));
    return p.y-1;
}
void Board::reserve(const Pose& p, bool occupied) noexcept
{
    const auto& g=p.geometry();
    for (int i=0;i<g.height;++i) {
        const uint16_t bits=g.rows[i]<<p.x;
        if (occupied) moving[p.y+i]|=bits;
        else moving[p.y+i]&=~bits;
    }
}
void Board::lock(const Pose& p) noexcept
{
    for (auto c:p.geometry().cells) {
        rows[p.y+c.y]|=1u<<(p.x+c.x);
        cells[p.y+c.y][p.x+c.x]=unsigned(p.kind)+1;
    }
}
uint16_t Board::complete() const noexcept
{
    uint16_t mask=0;
    for (int y=0;y<side;++y) if (rows[y]==full) mask|=1u<<y;
    return mask;
}
void Board::compact(uint16_t lines) noexcept
{
    int dest=side-1;
    for (int y=side-1;y>=0;--y) {
        if (lines & (1u<<y)) continue;
        if (dest!=y) {
            rows[dest]=rows[y];
            std::copy_n(cells[y],side,cells[dest]);
        }
        --dest;
    }
    for (;dest>=0;--dest) {
        rows[dest]=0;
        std::fill_n(cells[dest],side,0);
    }
}
} // namespace blocks

using namespace blocks;
using namespace nsGraphics;

void cBlockFall::release() noexcept
{
    active_=count_=scan_=trials_=lines_=0;
    board_={};
    old_=target_=nullptr;
    phase_=Phase::done;
}
void cBlockFall::reset(uint32_t seed) noexcept
{
    release();
    rng_=cRandom(seed);
    stats_={};
    time_=nextSpawn_=lastLock_=peak_=0;
    std::fill_n(origins_,cellCount,0);
    std::fill_n(goal_,side,0);
    std::fill_n(ceiling_,side,side);
    std::fill_n(flash_,side,0);
    phase_=Phase::forming;
    finish_=config.maximum;
    const auto tail=config.gameOver+config.reveal;
    const auto scheduled=config.transform+config.opening+config.success+config.losing;
    endPlay_=std::min(scheduled,finish_>tail ? finish_-tail : 0u);
}

// One anchor per tick bounds the setup cost. Score only the 19 distinct
// orientations touching the anchor, with a bonus for long horizontal words.
void cBlockFall::group() noexcept
{
    if (count_>=std::clamp(config.activeLimit,1u,capacity)) return;
    while (scan_<cellCount && (origins_[scan_] || !old_->active(scan_))) ++scan_;
    if (scan_==cellCount) return;
    const int x=scan_%side, y=scan_/side;
    ++scan_;
    Choice best;
    const unsigned offset=rng_.next()%7;
    for (unsigned i=0;i<7;++i) {
        const auto k=(offset+i)%7;
        for (unsigned r=0;r<orientations[k];++r) {
            const auto& g=shape(Kind(k),r);
            for (auto anchor:g.cells) {
                Pose p{Kind(k),x-anchor.x,y-anchor.y,r};
                if (!board_.fits(p)) continue;
                int score=0;
                for (auto c:g.cells) {
                    const auto cell=(p.y+c.y)*side+p.x+c.x;
                    if (old_->active(cell))
                        score+=old_->selection.owner[cell]==old_->selection.owner[scan_-1] ? 10 : 2;
                }
                // Prefer a complete four-letter run, but break up adjacent
                // cyan runs into contrasting elbows, tees or squares.
                if (g.width==4 && score==40) score+=3;
                if (count_ && pieces_[count_-1].pose.kind==p.kind) score-=14;
                if (g.width==4 && score<40) score-=4;
                if (score>best.score) best={p,score};
            }
        }
    }
    if (best.score<16) return;
    auto& p=pieces_[count_];
    p={};
    p.pose=best.pose;
    p.speed=std::max(1u,config.initialSpeed);
    // Let some fragments drift apart before gravity takes over.
    p.targetX=std::clamp(p.pose.x+int(rng_.next()%5)-2,0,side-p.pose.geometry().width);
    p.color=config.colors[unsigned(p.pose.kind)];
    p.releaseAt=config.transform*(59+3*count_)/100;
    board_.reserve(p.pose,true);
    for (auto c:p.pose.geometry().cells) {
        const int cell=(p.pose.y+c.y)*side+p.pose.x+c.x;
        origins_[cell]=count_+1;
        stats_.letters+=old_->active(cell);
    }
    ++count_;
    stats_.grouped=peak_=active_=count_;
}

// Search one kind per tick. The skyline directly gives the first contact
// on a vertical path. Only columns touched by the piece change height,
// cavities or adjacent height differences. Constant terms cancel in ranking.
void cBlockFall::evaluate(Kind kind, int loss) noexcept
{
    auto weight=[&](int a,int b) { return (a*(100-loss)+b*loss); };
    const auto& a=config.skilled;
    const auto& b=config.reckless;
    const Weights w{weight(a.lines,b.lines),weight(a.holes,b.holes),weight(a.height,b.height),
                    weight(a.roughness,b.roughness),weight(a.peak,b.peak),weight(a.random,b.random)};
    const int highest=*std::max_element(heights_,heights_+side);
    for (unsigned r=0;r<orientations[unsigned(kind)];++r) {
        const auto& g=shape(kind,r);
        for (int x=0;x<=side-g.width;++x) {
            int y=side;
            for (auto c:g.cells) y=std::min(y,side-1-heights_[x+c.x]-c.y);
            if (y<0) continue;
            int lines=0;
            for (int i=0;i<g.height;++i)
                lines+=(board_.rows[y+i] | (g.rows[i]<<x))==full;
            const bool final=phase_==Phase::losing;
            if (final && lines) continue;
            int tops[4]{};
            for (auto c:g.cells) tops[c.x]=std::max(tops[c.x],side-y-c.y);
            int added=0,rough=0,goalScore=0;
            for (int i=0;i<g.width;++i) {
                const int col=x+i;
                added+=tops[i]-heights_[col];
                if (final) {
                    const int top=side-heights_[col], dest=side-tops[i];
                    // Once a target letter is under a roof it can no longer
                    // be reached from above. Preserve a clear entry lane.
                    for (int row=dest;row<top;++row) {
                        if (goal_[row]&(1u<<col))
                            goalScore+=g.has(i,row-y) ? 3200 : -500000;
                    }
                    if (dest>ceiling_[col] && dest<4) goalScore-=500000;
                    if (top>ceiling_[col]) goalScore+=1050*(top-dest);
                    if (dest<4 && time_+config.ceilingLead<endPlay_) goalScore-=25000;
                }
                if (col) rough+=std::abs(tops[i]-(i ? tops[i-1] : heights_[col-1]))
                               -std::abs(heights_[col]-heights_[col-1]);
            }
            const int last=x+g.width-1;
            if (last+1<side) rough+=std::abs(tops[g.width-1]-heights_[last+1])
                                    -std::abs(heights_[last]-heights_[last+1]);
            const int holes=added-4;
            int score=w.lines*lines-w.holes*holes-w.height*added-w.roughness*rough
                     -w.peak*std::max(highest,side-y)+w.random*int(rng_.next()%100)/100;
            if (final) score+=goalScore;
            else if (y<4) score-=200000;
            if (score>choice_.score) choice_={{kind,x,y,r},score};
        }
    }
}

void cBlockFall::spawn(Pose target, bool rush) noexcept
{
    auto& p=pieces_[0];
    p={};
    p.targetX=target.x;
    p.targetY=target.y;
    target.y=0;
    if (!board_.fits(target)) {
        stats_.rejected=target;
        freeze();
        return;
    }
    p.pose=target;
    p.color=config.colors[unsigned(target.kind)];
    // Fixed-point timing keeps PC and Cortex-M replays identical.
    const auto span=std::max(endPlay_,config.transform+1)-config.transform;
    const auto fall=std::min(1000u,(time_-config.transform)*1140/span);
    p.fast=rush || (phase_!=Phase::opening && rng_.next()%5==0);
    p.speed=p.fast ? config.dropSpeed :
        (config.initialSpeed*(1000000-fall*fall)+config.maximumSpeed*fall*fall)/1000000;
    if (p.fast) ++stats_.drops;
    p.trail=p.fast && config.trail;
    p.motion=Motion::falling;
    // Construct the approach backwards. Every edge traversed in reverse
    // below is checked before accepting the spawn, including the turn.
    if (!rush && p.targetY>2 && time_+config.panicLead<endPlay_) {
        const int dir=rng_.next()%2 ? 1 : -1;
        const int distance=rng_.next()%4;
        for (int n=0;n<distance;++n) {
            auto q=p.pose;
            q.x+=dir;
            if (!board_.fits(q)) break;
            p.pose=q;
            p.motion=Motion::sliding;
        }
        if (target.kind!=Kind::O && rng_.next()%3==0) {
            auto q=p.pose;
            q.rotation=(q.rotation+3)%4;
            if (board_.fits(q)) {
                p.pose=q;
                p.motion=Motion::turning;
                p.releaseAt=time_+config.rotation;
            }
        }
    }
    board_.reserve(p.pose,true);
    peak_=std::max(peak_,1u);
    active_=count_=1;
    const auto pace=std::min(1000u,(time_-config.transform)*1350/span);
    nextSpawn_=time_+(config.spawn*(1000-pace)+config.minimumSpawn*pace)/1000;
    trials_=0;
}

void cBlockFall::touchdown(Piece& p) noexcept
{
    board_.lock(p.pose);
    p.motion=Motion::settled;
    --active_;
    ++stats_.locked;
    lastLock_=time_;
    std::fill_n(flash_,side,0);
    for (auto c:p.pose.geometry().cells) flash_[p.pose.y+c.y]|=1u<<(p.pose.x+c.x);
}

void cBlockFall::move(Piece& p) noexcept
{
    if (p.motion==Motion::settled || time_<p.releaseAt) return;
    board_.reserve(p.pose,false);
    if (p.motion==Motion::turning) {
        auto q=p.pose;
        q.rotation=(q.rotation+1)%4;
        if (board_.fits(q)) { p.pose=q; ++stats_.turns; }
    }
    const bool slide=p.pose.x!=p.targetX && p.motion!=Motion::falling;
    p.motion=slide ? Motion::sliding : Motion::falling;
    p.fraction+=std::clamp(slide ? config.horizontalSpeed : p.speed,1u,250u)*20;
    // A hard drop also checks every intermediate row. Never tunnel through
    // another active piece or lock permanently against temporary support.
    for (int n=0;n<5 && p.fraction>=1000;++n) {
        auto q=p.pose;
        if (slide) q.x+=p.targetX>q.x ? 1 : -1;
        else ++q.y;
        if (!board_.fits(q)) {
            p.fraction=0;
            if (slide) { p.targetX=p.pose.x; p.motion=Motion::falling; }
            if (!slide && !board_.fits(q,false)) { touchdown(p); return; }
            break;
        }
        p.pose=q;
        p.fraction-=1000;
        if (slide) {
            ++stats_.slides;
            if (q.x==p.targetX) { p.fraction=0; p.motion=Motion::falling; break; }
        }
    }
    board_.reserve(p.pose,true);
}

void cBlockFall::checkLines() noexcept
{
    lines_=board_.complete();
    if (!lines_) return;
    clearStart_=time_;
    unsigned n=0;
    for (int y=0;y<side;++y) n+=(lines_>>y)&1;
    stats_.lines+=n;
    stats_.multi+=n>1;
    const auto& last=pieces_[0].pose;
    if (n>1 && count_==1 && last.kind==Kind::I && last.geometry().width==1)
        ++stats_.verticalClears;
    if (phase_==Phase::success) stats_.successLines+=n;
}

void cBlockFall::freeze() noexcept
{
    stats_.blocked=true;
    stats_.topOut=time_;
    phase_=Phase::frozen;
    finish_=std::min(config.maximum,time_+config.gameOver+config.reveal);
    std::fill_n(flash_,side,0);
}

bool cBlockFall::covered() const noexcept
{
    for (int y=0;y<side;++y) if ((board_.rows[y]&goal_[y])!=goal_[y]) return false;
    return true;
}

void cBlockFall::stackBar() noexcept
{
    // A real drop in the tallest column, or a rejected spawn at its mouth.
    const int col=std::max_element(heights_,heights_+side)-heights_;
    spawn({Kind::I,col,side-4-heights_[col],1},true);
}

void cBlockFall::play() noexcept
{
    const uint32_t good=config.transform+config.opening, bad=good+config.success;
    if (lines_) {
        if (time_-clearStart_<config.lineFlash+config.lineFade+config.collapse) return;
        board_.compact(lines_);
        lines_=0;
        std::fill_n(flash_,side,0);
    }
    if (active_) {
        for (unsigned n=count_;n>0;--n) move(pieces_[n-1]);
        if (!active_) checkLines();
        return;
    }
    phase_=time_<good ? Phase::opening : time_<bad ? Phase::success : Phase::losing;
    const bool rush=time_+config.rushLead>=endPlay_;
    if (time_<nextSpawn_ && !rush) return;
    if (!trials_) {
        for (int x=0;x<side;++x) {
            int y=0;
            while (y<side && !board_.cells[y][x]) ++y;
            heights_[x]=side-y;
        }
        choice_={};
        firstKind_=rng_.next()%7;
    }
    if (rush && (covered() || time_>=endPlay_)) {
        stackBar();
        return;
    }
    const int loss=time_<=bad ? 0 : std::min(100u,(time_-bad)*120/std::max(1u,config.losing));
    evaluate(Kind((firstKind_+trials_)%7),loss);
    const unsigned options=phase_==Phase::success ? 5 : phase_==Phase::opening ? 2 : 1;
    ++trials_;
    if (trials_<options || (choice_.score < -100000 && trials_<7)) return;
    if (choice_.score < -100000) {
        stackBar();
        return;
    }
    spawn(choice_.pose,time_+config.panicLead>=endPlay_);
}

void cBlockFall::step() noexcept
{
    if (phase_==Phase::forming) {
        if (time_<config.transform/2) group();
        for (unsigned n=count_;n>0;--n) move(pieces_[n-1]);
        if (time_<config.transform || active_) return;
        phase_=Phase::opening;
        checkLines();
        return;
    }
    play();
}

void cBlockFall::advance(const sFrame& f) noexcept
{
    if (!f.transition) { if (phase_!=Phase::done) release(); return; }
    if (!target_) {
        for (int y=0;y<side;++y)
            for (int x=0;x<side;++x) if (f.current.active(y*side+x)) {
                goal_[y]|=1u<<x;
                ceiling_[x]=std::min<int>(ceiling_[x],y);
            }
    }
    old_=&f.old;
    target_=&f.current;
    if (phase_==Phase::frozen || phase_==Phase::reveal) {
        time_=f.elapsed;
        if (time_>=stats_.topOut+config.gameOver) phase_=Phase::reveal;
        return;
    }
    // Place on a fixed grid so a delayed frame never changes the chosen
    // moves. Bound recovery to one extra step, including 30 Hz previews.
    const uint32_t due=(f.elapsed+10)/20*20;
    for (unsigned n=0;n<2 && time_<due;++n) {
        time_+=20;
        step();
        if (phase_==Phase::frozen) break;
    }
}
} // namespace nsWordClock
