#include <new>

#include "core/capacity/Screen.h"
#include "views/WorldView.h"

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/roles/ViewSource.h"
#include "gfx/Names.h"
#include "gfx/Pets.h"
#include "gfx/fonts/Fonts.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

namespace views {

using app::Str;

namespace {
const gfx::BackdropShelf* gShelf = nullptr;

struct State {
    worlds::SlotView v;          // the slot, copied whole
    const gfx::Backdrop* bd;     // its world's backdrop, or null
    uint8_t channel;             // the selected lane's channel on it, or worlds::kNoChannel
    bool choosing;               // the top knobs pick the world (B10)
    uint32_t lane[cap::kWorldChannels], part[cap::kWorldChannels];   // FaceIn::lane and ::part
    int8_t preset;               // the preset its setup is, or -1
    int8_t slot;                 // A or B
    const char* up;              // the key that chooses, as it is printed
    gfx::Pets pets;              // sheet null: not on the card
    uint32_t hears;              // FaceIn::hears
    const char* why;             // WorldDesc::why, or null
    uint16_t rest;               // FaceIn::rest
#if DBOY_RIDE
    uint8_t loud;                // FaceIn::loud
    bool plays;
#endif
};
static_assert(sizeof(State) <= cap::kViewStateBytes, "the WORLD view's state over C4's cap");

// `d` as PLAY starts it: reset, and its first tick run (what it draws from is worked out there)
void startView(worlds::SlotView& v, const worlds::WorldDesc& d, const uint8_t* knobs, uint32_t seed) {
    v.desc = &d;
    memcpy(v.knobs, knobs, sizeof(v.knobs));
    d.reset(v.state, seed, v.knobs);
    worlds::WorldHit hits[cap::kWorldChannels];
    worlds::WorldIn in{};
    worlds::WorldOut out{};
    in.knobs = v.knobs;
    in.seed = seed;
    out.hits = hits;
    out.cap = cap::kWorldChannels;
    d.tick(v.state, in, out);
    for (int i = 0; i < cap::kReadings; ++i) v.readings[i] = out.readings[i];
}

// Energy's ghosts: a channel whose hits rank over the Energy playing still flashes in its scene, but greyed, and turns solid as Energy lets it sound.
uint32_t ghost(uint32_t c) {
    constexpr uint32_t kGrey = 0x6c6c70, kLow7 = 0x7f7f7f, kLow6 = 0x3f3f3f;
    return (c >> 2 & kLow6) + (kGrey >> 1 & kLow7) + (kGrey >> 2 & kLow6);   // a quarter of the lane's colour
}

void frame(const app::ViewSource& ui, void* st) {
    State& s = *new (st) State();
    int slot = 0;
    int gives = -1;
    worldOnShow(ui, s.v, slot, s.channel);
    s.slot = (int8_t)slot;
    s.up = ui.upKey();
    for (int ch = 0; ch < cap::kWorldChannels; ++ch) {
        const int l = ui.worldLane(slot, ch);
        s.part[ch] = l < 0 ? 0 : app::kPartHex[l];
        s.lane[ch] = l < 0 || worlds::sounds(s.v.rank[ch], ui.worldEnergy()) ? s.part[ch] : ghost(s.part[ch]);
    }
    s.choosing = ui.worldChoosing(gives);
    s.preset = s.v.desc && !s.choosing && !ui.worldTurning() ? (int8_t)worlds::presetOf(*s.v.desc, ui.worldSetup(slot).knobs) : -1;
    if (s.v.desc) ui.easedWorld(s.v);
    s.pets = {backdropOf(core::unit::Loom + gfx::kCast), ui.moves()};
    const uint8_t ear = ui.worldSetup(slot).hear;
    s.hears = ear < cap::kLanes ? app::kPartHex[ear] : 0;
    s.rest = ui.rest();
    s.why = s.v.desc && s.v.desc->why ? s.v.desc->why(ui.worldSetup(slot).knobs, s.channel, ui.worldSetup(slot).cycle) : nullptr;
#if DBOY_RIDE
    s.loud = ui.worldLoud(slot);
    s.plays = ui.plays();
    if (!s.plays && s.v.desc && s.v.desc->ride) memcpy(s.v.knobs, ui.worldSetup(slot).knobs, sizeof s.v.knobs);   // (stopped no tick reads them, and the yard shows them. Another world's picture is its state: it would jump to knobs it has not played yet)
#endif
    s.bd = s.v.desc && gShelf ? gShelf->find(s.v.desc->id) : nullptr;
}

const gfx::Backdrop* backdrop(const void* st) { return static_cast<const State*>(st)->bd; }

constexpr uint32_t kAccent = 0xf0c060;

// Over the scene: what world and preset it is, or why it is silent, and the key that changes it (choosing, the names are the page's: gfx/Screen.cpp)
void drawTitle(gfx::Canvas& c, const State& s, const worlds::WorldDesc* d) {
    Str<64> t;
    t.add(s.up).add("  ").ch((char)('A' + s.slot)).add(GLYPH_DOT).add(d->name);
    if (s.why) t.add(GLYPH_DOT).add(s.why);
    else if (s.preset >= 0) t.add(GLYPH_DOT).add(d->preset[s.preset].name);
    for (int i = 0; i < t.n; ++i) if (t.s[i] >= 'a' && t.s[i] <= 'z') t.s[i] = (char)(t.s[i] - 'a' + 'A');
    gfx::names::title(c, t.c_str(), gfx::names::kInk);
}

void drawScene(gfx::Canvas& c, const State& s, const worlds::WorldDesc* d, Rect a) {
    if (d->face) {
        worlds::FaceIn in{s.v.state, s.v.knobs, {}, s.v.cycle, s.channel, s.v.mischiefFired, kAccent, {}, {}, s.pets.sheet ? &s.pets : nullptr, s.bd, backdropOf(d->id + gfx::kCast), s.hears, s.rest};
        memcpy(in.lane, s.lane, sizeof in.lane);
        memcpy(in.part, s.part, sizeof in.part);
        for (int i = 0; i < cap::kReadings; ++i) in.readings[i] = s.v.readings[i];
#if DBOY_RIDE
        in.loud = s.loud;
        in.plays = s.plays;
        in.now = s.v.ran();
        in.hand = &s.v.hand;
#endif
        d->face(in, c, a);
    } else if (d->draw) {
        d->draw(s.v.state, c, a, kAccent);
    }
}
void draw(gfx::Canvas& c, const void* st, Rect a) {
    const State& s = *static_cast<const State*>(st);
    const worlds::WorldDesc* d = s.v.desc;
    if (!d) return;   // (an empty slot's place is the page's)
    drawScene(c, s, d, a);
    if (!s.choosing) drawTitle(c, s, d);
}
}  // namespace

const ViewDesc kWorld = {"WORLD", sizeof(State), frame, draw, backdrop};

void worldOnShow(const app::ViewSource& ui, worlds::SlotView& v, int& slot, uint8_t& channel) {
    if (!ui.worldView(v, slot, channel)) v = worlds::SlotView();   // (no sequencer to copy from: the setup's own)
    const app::WorldSetup& w = ui.worldSetup(slot);
    const worlds::WorldDesc* d = worlds::find(w.type);
    if (d == v.desc) return;
    v = worlds::SlotView();
    if (d) startView(v, *d, w.knobs, w.seed);
}

const worlds::WorldDesc* drawWorldScene(gfx::Canvas& c, const app::ViewSource& ui, uint8_t& channel) {
    State s;
    frame(ui, &s);
    channel = s.channel;
    if (s.v.desc) drawScene(c, s, s.v.desc, Rect{0, 0, gfx::kWidth, gfx::kHeight});
    return s.v.desc;
}

void setBackdrops(const gfx::BackdropShelf* shelf) { gShelf = shelf; }
const gfx::Backdrop* backdropOf(core::UnitId unit) { return gShelf ? gShelf->find(unit) : nullptr; }

}  // namespace views
