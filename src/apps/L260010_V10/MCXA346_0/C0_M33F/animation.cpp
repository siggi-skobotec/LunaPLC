// SPDX-License-Identifier: Apache-2.0
#include "animation.hpp"
#include "block_variants.hpp"

namespace nsWordClock {
using namespace nsGraphics;
namespace {
constexpr uint64_t bit(size_t id) { return uint64_t{1} << id; }
bool clockMode(ecDisplayMode mode)
{
    return mode == ecDisplayMode::clock || mode == ecDisplayMode::simulation;
}
size_t cellAt(const sWordObject& word, sVec local, sVec half)
{
    return (word.top + size_t(local.y+half.y))*matrixSide + word.left + size_t(local.x+half.x);
}
float mask(sVec local, const sGeometry& g)
{
    if (local.x >= g.half.x || local.y >= g.half.y) return 0;
    const auto& word = *static_cast<const sWordObject*>(g.data);
    const auto cell = cellAt(word,local,g.half);
    return word.view->selection.owner[cell] == int(word.id) &&
           (!word.outgoingOnly || !word.target->active(cell)) ? 1.f : 0.f;
}
bool plant(const sView& view, size_t id)
{
    return clockMode(view.selection.mode) && id != layout::logoWord && (view.selection.words & bit(id));
}
} // namespace

void cAnimations::sPulse::advance(uint64_t ms, bool closing) noexcept
{
    if (closing) {
        // Freeze the wave at its last displayed position. Every LED fades
        // monotonically, even when its crest would otherwise be rising.
        if (fade == UINT64_MAX) fade = ms;
        gain = 1-smooth(float(ms-fade)/680);
    } else {
        if (start == UINT64_MAX || fade != UINT64_MAX) start = ms;
        fade = UINT64_MAX;
        elapsed = ms-start;
        gain = 1;
    }
}

sFragment cAnimations::specialShader(const sSample& s) noexcept
{
    const auto& self = *static_cast<const cAnimations*>(s.object.material.data);
    const auto& view = self.current_;
    const auto& sel = view.selection;
    const size_t index = size_t(s.local.x+s.object.geometry.half.x);
    const auto role = s.local.y < 0 ? ecLedRole::top : ecLedRole::bottom;
    const bool breathing = clockMode(sel.mode);
    const sTexturePoint p{breathing ? self.pulse_.elapsed : s.ms, index, matrixSide, role};
    if (sel.mode == ecDisplayMode::setup) return {rgb(90,168,255)};
    if (breathing) {
        const auto color = view.palette.logoColor(size_t(s.global.y),role == ecLedRole::bottom);
        return {scale(color,self.pulse_.gain*cBreathTexture::level(p)/255.f)};
    }
    const auto c = cFireShader().filter(cRainbowTexture().sample(p),p);
    return {rgb(c.r,c.g,c.b)};
}

bool sView::active(size_t cell) const noexcept
{
    const int id = selection.owner[cell];
    return id >= 0 && plant(*this,id);
}

sColor sView::color(size_t cell, bool bottom) const noexcept
{
    if (!active(cell)) return palette.background;
    return palette.wordColor(cell/matrixSide,bottom,selection.actions & bit(selection.owner[cell]));
}

sBox sLetterObject::bounds() const noexcept
{
    const float x = cell%matrixSide, y = cell/matrixSide;
    return {{x,y},{x+1,y+1}};
}
sObject sLetterObject::object(sMaterial material) const noexcept
{
    const auto b = bounds();
    sObject o;
    o.position = {b.min.x+.5f,b.min.y+.5f};
    o.material = material;
    return o;
}

sObject sWordObject::object() noexcept
{
    left = top = matrixSide;
    size_t right = 0, bottom = 0;
    for (auto k = layout::offsets[id]; k < layout::offsets[id+1]; ++k) {
        const size_t cell = layout::cells[k];
        left = std::min(left,cell%matrixSide);
        right = std::max(right,cell%matrixSide);
        top = std::min(top,cell/matrixSide);
        bottom = std::max(bottom,cell/matrixSide);
    }
    sObject o;
    o.position = {float(left+right+1)*.5f,float(top+bottom+1)*.5f};
    o.geometry = {{float(right-left+1)*.5f,float(bottom-top+1)*.5f},mask,this};
    o.layer = 1;
    return o;
}

cAnimations::cAnimations() noexcept
{
    static constexpr sColor yellow{1,1,0};
    sPalette summer;
    summer.logo = &yellow;
    registerTheme(summer_,summer);
    sPalette iron;
    iron.rowColor = cFire::iron;
    registerTheme(fire_,iron);
    registerTheme(blocks_,{});
    static constexpr sColor neon{0,1,65.f/255.f};
    sPalette digital;
    digital.logo = &neon;
    registerTheme(digital_,digital);
    static constexpr sColor cyan{0,1,1};
    sPalette space;
    space.logo = &cyan;
    registerTheme(battle_,space);
    sPalette arc;
    arc.spectrum=&rainbow_.config.palette;
    registerTheme(rainbow_,arc);
}

bool cAnimations::registerTheme(vTheme& effect, sPalette colors, bool enabled) noexcept
{
    if (count_ == 10) return false;
    themes_[count_++] = {&effect,colors,enabled};
    return true;
}

size_t cAnimations::particlePeak() const noexcept
{
    size_t peak = 0;
    for (size_t i = 0; i < count_; ++i) peak = std::max(peak,themes_[i].effect->peak());
    return peak;
}

sFrame cAnimations::frame() const noexcept
{
    const uint32_t elapsed = std::min<uint64_t>(now_-start_,UINT32_MAX);
    return {old_,current_,now_,elapsed,duration_,elapsed < duration_,ambient_,config};
}

void cAnimations::advance(const cWordDisplay& display, uint64_t ms) noexcept
{
    now_ = ms;
    test.advance(ms);
    const bool startup=test.startingWave();
    if (test.active() && !startup) {
        initialized_ = false;
        pulse_ = {};
        falling_.clear();
        battle_.release();
        return;
    }
    sSelection incoming;
    display.capture(incoming);
    // A clock update during the boot sweep changes its destination in place.
    // Never start a second theme on a five-minute boundary during boot.
    if (startup && initialized_) current_.selection=incoming;
    const auto& last = current_.selection;
    const bool restart = !initialized_ || incoming.mode != last.mode ||
        (incoming.minute < 0) != (last.minute < 0);
    const bool requested = incoming.minute/5 != last.minute/5 || last.words != incoming.words;
    // Normal changes are announced in the final second. For an unexpected
    // time jump keep the old scene until a dark logo frame has been shown.
    const bool waiting = !restart && requested && pulse_.lit();
    const bool changed = requested && !waiting;
    if (restart || changed) {
        falling_.clear();
        if (themes_[selected_].effect == &blocks_) blocks_.release();
        if (themes_[selected_].effect == &digital_) digital_.release();
        old_ = current_;
        current_.selection = incoming;
        start_ = now_;
        // The first static scene arms the preview. Consume it only when
        // the simulated clock actually crosses the five-minute boundary.
        const auto choice = startup ? ecPreview::rainbowWave : restart ? ecPreview::automatic : next_;
        if (!restart) next_ = ecPreview::automatic;
        const bool available = !restart && battle_.matches(old_.selection,incoming);
        battleFallback_ = choice==ecPreview::battle && (!available || !config.master || !config.transitions);
        for (size_t n = 0; n < count_; ++n) {
            const size_t i = (selected_ + n + (restart ? 0 : 1)) % count_;
            if (choice == ecPreview::summerRain && themes_[i].effect != &summer_) continue;
            if (choice == ecPreview::fire && themes_[i].effect != &fire_) continue;
            if (choice == ecPreview::blocks && themes_[i].effect != &blocks_) continue;
            if (choice == ecPreview::digitalRain && themes_[i].effect != &digital_) continue;
            if (choice==ecPreview::battle && themes_[i].effect!=&battle_) continue;
            if (choice==ecPreview::rainbowWave && themes_[i].effect!=&rainbow_) continue;
            if (themes_[i].effect==&battle_ && !restart && !available) continue;
            if (startup || themes_[i].enabled) { selected_ = i; break; }
        }
        auto& theme = themes_[selected_];
        current_.palette = theme.colors;
        if (choice==ecPreview::battle && (theme.effect!=&battle_ || !theme.enabled)) battleFallback_=true;
        complex_ = (!restart || startup) && choice != ecPreview::fade && config.master && config.transitions && theme.enabled &&
                   !battleFallback_ && (theme.effect!=&battle_ || available);
        if (!complex_ || theme.effect!=&battle_) battle_.release();
        else battleDeadline_=now_+display.remainingMs();
        auto seed = config.seed ^ uint32_t(incoming.minute/5);
        if (theme.effect == &blocks_ && complex_) {
            // The tested variants depend on the preceding five-minute mask.
            // A manual time jump has a different starting board.
            const bool adjacent = clockMode(incoming.mode) && incoming.minute>=0 && incoming.minute<1440 &&
                (old_.selection.minute/5+1)%288 == incoming.minute/5;
            if (adjacent) {
                gfx::cRandom random(seed ^ uint32_t(ms) ^ uint32_t(ms>>32));
                const auto fixed = blocks_.config.fixedSeed;
                const auto slot = fixed ? (fixed-1)%8 : (random.next()>>16)%8;
                seed = blocks::variants[incoming.minute/5][slot]*0x9e3779b9u;
            } else complex_ = false;
        }
        theme.effect->reset(seed);
        if (startup) {
            // The first wave frame uses the normal output limit. Keep the
            // completed row at exactly its preceding physical brightness.
            const float normal=unit(config.brightness);
            rainbow_.fromYellowRow(normal ? test.yellowLevel(normal)/normal : 0);
        }
        duration_ = complex_ ? theme.effect->duration(config) : restart ? 0 : config.fadeMs;
        initialized_ = true;
    }
    auto& theme = themes_[selected_];
    const bool enabled = config.master && theme.enabled;
    if (complex_ && frame().transition && (!enabled || !config.transitions)) {
        // A partially washed scene must not replay old words.
        complex_ = false;
        duration_ = 0;
        start_ = now_;
        theme.effect->reset(config.seed);
    }
    if (startup && !frame().transition) test.stop();
    // The three overlay themes keep the regular word mask in the foreground.
    const bool ambient = enabled && config.ambient && theme.effect != &blocks_ && theme.effect != &digital_ && theme.effect != &battle_ &&
        clockMode(incoming.mode) && incoming.minute >= 0;
    if (!frame().transition && !restart && !changed && ambient != ambient_) {
        // Do not resume a stale drop or replay a disabled ambient interval.
        theme.effect->reset(config.seed);
        start_ = now_;
        duration_ = 0;
    }
    ambient_ = ambient;
    if (frame().transition ? complex_ : ambient_) theme.effect->advance(frame());
    if (complex_ && frame().transition) duration_ = theme.effect->duration(config);
    if (theme.effect == &blocks_ && !(complex_ && frame().transition) &&
        blocks_.phase() != blocks::Phase::done) blocks_.release();
    if (!frame().transition && complex_ && enabled && config.ambient && !waiting &&
        clockMode(incoming.mode) && (theme.effect==&blocks_ || theme.effect==&digital_))
        falling_.advance(now_,display.remainingMs(),config.seed,
                         theme.effect==&blocks_ ? &blocks_.config : nullptr);
    else falling_.clear();
    if (!frame().transition) {
        const bool patrol=theme.effect==&battle_ && complex_ && enabled && config.ambient &&
            clockMode(incoming.mode) && !waiting && !display.planningWindow() && now_<battleDeadline_;
        if (patrol && battle_.status()==cBattle::Status::ready) {
            // Use the actual first hold frame, including a delayed final scan.
            const unsigned left=std::min<unsigned>(display.remainingMs(),battleDeadline_-now_);
            battle_.startHold(incoming,left,config.seed ^ uint32_t(now_) ^ uint32_t(now_>>32));
            start_=now_;
            duration_=0;
        } else if (battle_.hold().state!=cBattle::HoldState::off) {
            if (patrol) battle_.advanceHold(frame().elapsed);
            else battle_.release();
        }
        if (display.planningWindow() && config.master && config.transitions &&
            (next_==ecPreview::battle || (next_==ecPreview::automatic &&
             themes_[(selected_+1)%count_].effect==&battle_))) {
            if (battle_.status()==cBattle::Status::idle) {
                cWordDisplay future;
                future.select((incoming.minute+1)%1440,incoming.mode);
                battle_.begin(incoming,future.selection(),config.seed ^ uint32_t(ms) ^ uint32_t(ms>>32));
            }
            battle_.step();
        } else if (battle_.status()!=cBattle::Status::idle) battle_.release();
    }
    if (!showLogo() || !clockMode(incoming.mode)) pulse_ = {};
    else pulse_.advance(now_,waiting || display.beforeChange());
}

sFragment cAnimations::fadeShader(const sSample& s) noexcept
{
    const auto& self = *static_cast<const cAnimations*>(s.object.material.data);
    const auto& word = *static_cast<const sWordObject*>(s.object.geometry.data);
    const auto cell = cellAt(word,s.local,s.object.geometry.half);
    const bool bottom = s.global.y-size_t(s.global.y) > .5f;
    const float t = self.duration_ ? smooth(float(self.now_-self.start_)/self.duration_) : 1;
    return {mix(self.old_.color(cell,bottom),self.current_.color(cell,bottom),t)};
}

bool cAnimations::fade() noexcept
{
    for (size_t i = 0; i < wordCount; ++i) {
        for (int outgoing = 0; outgoing < 2; ++outgoing) {
            const auto& view = outgoing ? old_ : current_;
            if (!plant(view,i) || (outgoing && !frame().transition)) continue;
            auto& m = masks_[i+outgoing*wordCount];
            m = {&view,i,0,0,bool(outgoing),&current_};
            auto o = m.object();
            o.material = {{},fadeShader,this};
            if (!scene_.add(o)) return false;
        }
    }
    return true;
}

bool cAnimations::showLogo() const noexcept
{
    return (current_.selection.words & bit(layout::logoWord)) && !transitioning();
}

bool cAnimations::special() noexcept
{
    const bool setup = current_.selection.mode == ecDisplayMode::setup;
    if (!setup && !showLogo()) return true;
    const size_t i = setup ? layout::setupWord : layout::logoWord;
    auto& m = masks_[i];
    m = {&current_,i,0,0,false,nullptr};
    auto o = m.object();
    o.material = {{},specialShader,this};
    o.layer = 4;
    return scene_.add(o);
}

bool cAnimations::plan() noexcept
{
    if (test.active() && !test.startingWave()) {
        scene_.reset(now_);
        if (!test.plan(scene_)) return false;
        scene_.prepare({{0,0},{matrixSide,matrixSide}});
        return true;
    }
    const auto f = frame();
    const float t = f.transition ? smooth(float(f.elapsed)/f.duration) : 1;
    scene_.reset(now_,mix(old_.palette.background,current_.palette.background,t));
    if ((f.transition ? complex_ : ambient_)) {
        if (!themes_[selected_].effect->plan(f,scene_)) return false;
    } else {
        if (!f.transition && !falling_.plan(scene_)) return false;
        if (!fade()) return false;
        if (!f.transition && battle_.event() && !battle_.plan(f,scene_)) return false;
    }
    if (!special()) return false;
    scene_.prepare({{0,0},{matrixSide,matrixSide}});
    return true;
}

void cAnimations::stable(uint8_t (&output)[cellCount*2]) const noexcept
{
    const bool logo = showLogo();
    for (size_t i = 0; i < cellCount; ++i) {
        auto c = current_.color(i,false);
        if (logo && current_.selection.owner[i] == layout::logoWord)
            c = clockMode(current_.selection.mode) ?
                current_.palette.logoColor(i/matrixSide,false) : rgb(220,220,220);
        if (current_.selection.mode == ecDisplayMode::setup && current_.selection.owner[i] == layout::setupWord)
            c = rgb(90,168,255);
        const uint16_t packed = (uint16_t(unit(c.r)*31+.5f)<<11) |
            (uint16_t(unit(c.g)*63+.5f)<<5) | uint16_t(unit(c.b)*31+.5f);
        output[2*i] = packed;
        output[2*i+1] = packed>>8;
    }
}
} // namespace nsWordClock
