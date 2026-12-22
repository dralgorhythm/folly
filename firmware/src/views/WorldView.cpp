#include <new>

#include "core/capacity/Screen.h"
#include "views/WorldView.h"

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/roles/ViewSource.h"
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
    int8_t slot;
    uint8_t channel;             // the selected lane's channel on it, or worlds::kNoChannel
    bool choosing;               // the top knobs pick the world (B10)
    int8_t gives;                // the lane three bars gives it to, or -1
    uint32_t lane[cap::kWorldChannels], part[cap::kWorldChannels];   // FaceIn::lane and ::part
    int8_t preset;               // the preset its setup is, or -1
    gfx::Pets pets;              // sheet null: not on the card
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
    for (int ch = 0; ch < cap::kWorldChannels; ++ch) {
        const int l = ui.worldLane(slot, ch);
        s.part[ch] = l < 0 ? 0 : app::kPartHex[l];
        s.lane[ch] = l < 0 || worlds::sounds(s.v.rank[ch], ui.worldEnergy()) ? s.part[ch] : ghost(s.part[ch]);
    }
    s.choosing = ui.worldChoosing(gives);
    s.gives = (int8_t)gives;
    s.preset = s.v.desc && (s.choosing || !ui.worldTurning()) ? (int8_t)worlds::presetOf(*s.v.desc, ui.worldSetup(slot).knobs) : -1;
    s.pets = {backdropOf(core::unit::Loom + gfx::kCast), ui.moves()};
    s.bd = s.v.desc && gShelf ? gShelf->find(s.v.desc->id) : nullptr;
}

const gfx::Backdrop* backdrop(const void* st) { return static_cast<const State*>(st)->bd; }

constexpr uint32_t kAccent = 0xf0c060, kDim = 0x9a8d7c, kPaper = 0x14100c, kInk = 0xf2ead8;
constexpr int kTopY = 62, kLine = 24, kPadX = 16;   // under the top knobs

int upperWidth(Str<32>& t, const char* s) {
    t.clear();
    t.add(s);
    for (int i = 0; i < t.n; ++i) if (t.s[i] >= 'a' && t.s[i] <= 'z') t.s[i] = (char)(t.s[i] - 'a' + 'A');
    return gfx::Canvas::measure(gfx::fonts::kDisplay600_16, t.c_str(), 5);
}

// Names in a row, centred, the one that is on lit
template <class NameAt>
void drawNames(gfx::Canvas& c, int cx, int y, int n, int on, int gap, NameAt nameAt) {
    Str<32> t;
    int w = -gap;
    for (int i = 0; i < n; ++i) w += upperWidth(t, nameAt(i)) + gap;
    int x = cx - w / 2;
    for (int i = 0; i < n; ++i) {
        const int tw = upperWidth(t, nameAt(i));
        if (i == on) c.fill(x - 7, y - 1, tw + 14, kLine - 3, kAccent, 255, 4);
        c.text(gfx::fonts::kDisplay600_16, x, y, t.c_str(), i == on ? kPaper : kInk, gfx::Align::Left, 5);
        x += tw + gap;
    }
}

// Over the scene: what world and preset it is and the key that changes it; or, choosing, every world, the presets of the one on show, and what
// that key does now
void drawChoice(gfx::Canvas& c, const State& s, const worlds::WorldDesc* d) {
    const int cx = gfx::kWidth / 2;
    Str<64> t;
    t.add(GLYPH_OK "  ");
    if (!s.choosing) {
        t.add(d->name);
        if (s.preset >= 0) t.add(GLYPH_DOT).add(d->preset[s.preset].name);
        for (int i = 0; i < t.n; ++i) if (t.s[i] >= 'a' && t.s[i] <= 'z') t.s[i] = (char)(t.s[i] - 'a' + 'A');
        const int w = gfx::Canvas::measure(gfx::fonts::kDisplay600_16, t.c_str(), 5) + 2 * kPadX;
        c.fill(cx - w / 2, kTopY, w, kLine + 2, kPaper, 190, 13);
        c.text(gfx::fonts::kDisplay600_16, cx, kTopY + 3, t.c_str(), kInk, gfx::Align::Center, 5);
        return;
    }
    c.fill(kPadX, kTopY, gfx::kWidth - 2 * kPadX, 2 * kLine + 4, kPaper, 215, 12);
    drawNames(c, cx, kTopY + 5, worlds::places(), worlds::placeOf(d->id) - 1, 26, [](int i) { return worlds::atPlace(i + 1)->name; });
    drawNames(c, cx - 100, kTopY + 5 + kLine, d->presets, s.preset, 26, [d](int i) { return d->preset[i].name; });
    if (s.gives >= 0) t.add("LANE ").num(s.gives + 1).add(" PLAYS IT");
    else t.add("DONE");
    c.text(gfx::fonts::kDisplay600_16, gfx::kWidth - 3 * kPadX, kTopY + 5 + kLine, t.c_str(), kAccent, gfx::Align::Right, 5);
}

// An empty slot: every world's own scene at a third, as it starts (one with no painting, its plain face), for the WORLD knob to pick from
void drawShelf(gfx::Canvas& c, const State& s) {
    constexpr int kCols = 4, kW = 212, kH = 142, kGapX = 20, kGapY = 32, kX = (gfx::kWidth - kCols * kW - (kCols - 1) * kGapX) / 2, kY = 92;
    constexpr uint16_t kNoon = 32768;   // half way through the cycle
    c.text(gfx::fonts::kDisplay600_16, gfx::kWidth / 2, kTopY + 3, s.slot ? "WORLD B IS EMPTY: TURN WORLD TO CHOOSE" : "WORLD A IS EMPTY: TURN WORLD TO CHOOSE", kAccent,
           gfx::Align::Center, 10);
    for (int i = 0; i < worlds::places(); ++i) {
        const worlds::WorldDesc* d = worlds::atPlace(i + 1);
        const int x = kX + i % kCols * (kW + kGapX), y = kY + i / kCols * (kH + kGapY);
        if (y + kH > gfx::kHeight) return;
        c.fill(x, y, kW, kH, kPaper, 255, 6);
        const gfx::Backdrop* bd = gShelf ? gShelf->find(d->id) : nullptr;
        worlds::SlotView v;
        if (d->presets) startView(v, *d, d->preset[0].knobs, 0);
        c.pushClip(x, y, kW, kH);
        if (bd && d->face && v.desc) {   // the page at a third, its middle in the frame
            const int left = x - (gfx::kWidth / 3 - kW) / 2, top = y - (gfx::kHeight / 3 - kH) / 2;
            worlds::FaceIn in{v.state, v.knobs, {}, kNoon, worlds::kNoChannel, 0, kAccent, {}, {}, s.pets.sheet ? &s.pets : nullptr};
            for (int ch = 0; ch < cap::kWorldChannels; ++ch) in.lane[ch] = in.part[ch] = app::kPartHex[ch];
            for (int k = 0; k < cap::kReadings; ++k) in.readings[k] = v.readings[k];
            c.picture(left, top, bd->w, bd->h, *bd, 0, 0);
            c.beginSmall(left, top, 1);
            d->face(in, c, worlds::WorldRect{0, 0, gfx::kWidth, gfx::kHeight});
            c.endSmall();
        } else if (d->draw && v.desc) {
            d->draw(v.state, c, worlds::WorldRect{(int16_t)x, (int16_t)y, kW, kH}, kAccent);
        }
        c.popClip();
        c.stroke(x, y, kW, kH, 1, kDim, false, 90, 6);
        Str<32> t;
        upperWidth(t, d->name);
        c.text(gfx::fonts::kDisplay600_16, x + kW / 2, y + kH + 3, t.c_str(), kInk, gfx::Align::Center, 5);
    }
}

void drawScene(gfx::Canvas& c, const State& s, const worlds::WorldDesc* d, Rect a) {
    if (d->face) {
        worlds::FaceIn in{s.v.state, s.v.knobs, {}, s.v.cycle, s.channel, s.v.mischiefFired, kAccent, {}, {}, s.pets.sheet ? &s.pets : nullptr};
        memcpy(in.lane, s.lane, sizeof in.lane);
        memcpy(in.part, s.part, sizeof in.part);
        for (int i = 0; i < cap::kReadings; ++i) in.readings[i] = s.v.readings[i];
        d->face(in, c, a);
    } else if (d->draw) {
        d->draw(s.v.state, c, a, kAccent);
    }
}
void draw(gfx::Canvas& c, const void* st, Rect a) {
    const State& s = *static_cast<const State*>(st);
    const worlds::WorldDesc* d = s.v.desc;
    if (!d) { drawShelf(c, s); return; }
    drawScene(c, s, d, a);
    drawChoice(c, s, d);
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
