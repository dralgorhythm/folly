#include <math.h>

#include "gfx/Heard.h"
#include "gfx/Names.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/EffectScenes.h"
#include "views/WorldView.h"

// FX (app/modes/SlotPages.h): an effect of the lane, as a place edge to edge under the names of the chain.
namespace gfx::page {

namespace {

void crushSet(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kBits = 2, kRate = 3, kDrive = 4, kTone = 5, kLowCut = 6;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    scenes::Crush c;
    c.wet = (float)v[fx::lane::WET] * 0.001f;
    c.coarse = (float)v[kBits] * 0.001f;
    c.held = fx::lane::expo(v[kRate], 1.0f, 64.0f);
    c.drive = (float)v[kDrive] * 0.001f;
    c.corner = fx::lane::expo(v[kTone], 700.0f, 20000.0f);
    c.lowCut = fx::lane::expo(v[kLowCut], 20.0f, 1200.0f);
    const Heard heard = hear(ui, f, 0x4300u, ui.part());
    scenes::television(cv, views::backdropOf(core::unit::Television + kCast), kPartHex[ui.part()], heard, c, f.moves);
}

void ampForge(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kDrive = 2, kBass = 3, kPresence = 6, kCab = 7, kLevel = 8, kLargest = 3;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    scenes::Amp a;
    a.wet = (float)v[fx::lane::WET] * 0.001f;
    a.drive = (float)v[kDrive] * 0.001f;
    for (int i = 0; i < (int)(sizeof(a.tone) / sizeof(a.tone[0])); ++i) a.tone[i] = (float)v[kBass + i] * 0.1f;
    a.presence = (float)v[kPresence] * 0.001f;
    a.cab = (float)v[kCab] / (float)kLargest;
    a.levelDb = (float)v[kLevel] * 0.1f;
    const Heard heard = hear(ui, f, 0x4400u, ui.part());
    scenes::forge(cv, views::backdropOf(core::unit::Forge), views::backdropOf(core::unit::Forge + kCast), kPartHex[ui.part()], heard, a, f.moves);
}

void phaserField(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kRate = 2, kDepth = 3, kCentre = 4, kFeedback = 5, kWidthOf = 6, kTone = 7;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    scenes::Phaser p;
    p.wet = (float)v[fx::lane::WET] * 0.001f;
    p.rateHz = fx::lane::expo(v[kRate], 0.05f, 6.0f);
    p.depth = (float)v[kDepth] * 0.001f;
    p.centreHz = fx::lane::expo(v[kCentre], 200.0f, 4000.0f);
    p.feedback = (float)v[kFeedback] * 0.001f;
    p.width = (float)v[kWidthOf] * 0.001f;
    p.corner = fx::lane::expo(v[kTone], 700.0f, 20000.0f);
    p.place = ui.slotSweep(ui.part(), ui.slotPages().recordAt());
    const Heard heard = hear(ui, f, 0x4600u, ui.part());
    scenes::lavender(cv, *views::backdropOf(core::unit::Lavender), views::backdropOf(core::unit::Lavender + kCast), heard, p, f.moves);
}

constexpr int kSinceLast = 740;   // samples of a lane's ring in a picture's time
// What a list's word says in beats: "1/8T", "1/2 BEAT", "4 BARS"
float beatsOf(const char* t) {
    const auto number = [&] { int n = 0; while (*t >= '0' && *t <= '9') n = 10 * n + *t++ - '0'; return (float)n; };
    const float n = number(), of = *t == '/' ? (++t, number()) : 1.0f;
    const bool third = *t == 'T';
    while (*t == ' ') ++t;
    return n / of * (t[0] == 'B' && t[1] == 'E' ? 1.0f : 4.0f) * (third ? 2.0f / 3.0f : 1.0f);   // (without a word it is a part of a bar)
}
void stutterRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kSize = 2, kEvery = 3, kLength = 4, kSpeed = 5, kFade = 6, kTone = 7;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const core::ParamDef* const defs = ui.slotPages().onShow()->params;
    const auto beats = [&](int k) { return beatsOf(defs[k].list[v[k]]); };
    scenes::Stutter t;
    t.wet = (float)v[fx::lane::WET] * 0.001f;
    t.size = beats(kSize);
    t.every = beats(kEvery);
    t.length = fminf(beats(kLength), t.every);
    t.speed = v[kSpeed];
    t.fade = (float)v[kFade] * 0.001f;
    t.corner = fx::lane::expo(v[kTone], 300.0f, 20000.0f);
    t.playing = f.tp.playing && f.tp.gstep >= 0;
    if (t.playing) t.beat = ((float)(f.tp.gstep % (16 * cap::kStepsPerBeat)) + (float)f.tp.stepPart * (1.0f / 256.0f)) / (float)cap::kStepsPerBeat;   // count-ok: fx::lane::kPlaceBeats
    t.bpm = fmaxf((float)f.tp.bpm, 20.0f);
    t.share = ui.slotSweep(ui.part(), ui.slotPages().recordAt());
    t.turning = f.turnMs < 400;
    int head = 0, peak = 0;
    if (const int16_t* const ring = ui.laneScope(ui.part(), head))
        for (int i = 1; i <= kSinceLast; ++i) { const int a = abs(ring[(head - i) & (spectrum::kSamples - 1)]); peak = a > peak ? a : peak; }
    t.peakDb = 20.0f * log10f((float)peak * (1.0f / 32768.0f) + 1e-5f);
    scenes::orchard(cv, views::backdropOf(core::unit::Orchard + kCast), 0x4700u + (uint32_t)ui.part(), kPartHex[ui.part()], f.nowMs, t);
}

void lake(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) { drawLanePlace(cv, ui, f, SLOT_DELAY, v); }
void fjord(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) { drawLanePlace(cv, ui, f, SLOT_REVERB, v); }
void reef(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) { drawLanePlace(cv, ui, f, SLOT_CHORUS, v); }

// An effect's place: its picture on the card, and what moves on it
struct EffectPlace { core::UnitId effect, still; void (*draw)(Canvas&, const Ui&, const UiFrameState&, const int16_t*); };
constexpr EffectPlace kPlaces[] = {
    {core::unit::LaneDelay, core::unit::FxDelay, lake},
    {core::unit::LaneRoom, core::unit::FxReverb, fjord},
    {core::unit::LaneChorus, core::unit::FxChorus, reef},
    {core::unit::LaneCrush, core::unit::Television, crushSet},
    {core::unit::LaneAmp, core::unit::Forge, ampForge},
    {core::unit::LanePhaser, core::unit::Lavender, phaserField},
    {core::unit::LaneStutter, core::unit::Orchard, stutterRecord},
};
const EffectPlace* placeOf(const Ui& ui) {
    const fx::lane::EffectDesc* const d = ui.slotPages().onShow();
    for (const EffectPlace& p : kPlaces) if (d && p.effect == d->id) return &p;
    return nullptr;
}

// The chain in its order, the way the sound goes; the one on show lit, as `shown` says it. An empty place is dim, and so is an effect that rests.
void chain(Canvas& cv, const SlotPages& s, uint32_t acc, int y, const char* shown) {
    constexpr int kGap = 30, kLit = 7;   // kLit: the lit one's box stands out so far
    Str<48> t;   // (the longest title there is)
    int w[cap::kLaneFx], all = kGap * (cap::kLaneFx - 1);
    const auto name = [&](int i) { const fx::lane::EffectDesc* const d = s.inPlace(i); return i == s.place() && shown ? shown : d ? d->name : "EMPTY"; };
    for (int i = 0; i < cap::kLaneFx; ++i) all += w[i] = names::upperWidth(t, name(i));
    int x = kWidth / 2 - all / 2;
    cv.fill(x - names::kPadX, y - 3, all + 2 * names::kPadX, names::kLine + 2, names::kPaper, 190, 13);
    for (int i = 0; i < cap::kLaneFx; ++i) {
        const bool on = i == s.place();
        names::upperWidth(t, name(i));
        if (on) cv.fill(x - kLit, y - 1, w[i] + 2 * kLit, names::kLine - 3, acc, 255, 4);
        cv.text(F::kDisplay600_16, x, y, t.c_str(), on ? names::kPaper : names::kInk, Align::Left, 5, 0, on || (s.inPlace(i) && !s.rests(i)) ? 255 : 120);
        x += w[i] + kGap;
        if (i < cap::kLaneFx - 1) cv.text(F::kDisplay600_16, x - kGap / 2 + (on ? kLit / 2 : i + 1 == s.place() ? -kLit / 2 : 0), y, ">", names::kInk, Align::Center, 0, 0, 150);
    }
}

}  // namespace

const Backdrop* slotBackdrop(const Ui& ui) {
    const EffectPlace* const p = placeOf(ui);
    return p ? views::backdropOf(p->still) : emptyBackdrop();
}

void drawSlots(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    const SlotPages& s = ui.slotPages();
    const uint32_t acc = kPartHex[ui.part()];
    if (const EffectPlace* const p = placeOf(ui)) {
        int16_t v[cap::kFxValues];
        s.shown(v);
        ui.easedSlot(v);
        p->draw(cv, ui, f, v);
    }
    else drawEmpty(cv, ui, f);
    if (const ToastMsg why = s.darkFor()) {
        Str<48> t;
        toastInto(t, why);
        inTheDark(cv, t.c_str());
    } else if (s.offHere() || s.rests(s.place())) dimmed(cv);
    openEdge(cv, acc);
    constexpr int kY = names::kTopY + 3;
    if (!s.choosing()) {
        Text t;
        t.add(GLYPH_OK "  ");
        s.title(t);
        chain(cv, s, acc, kY, t.c_str());
        return;
    }
    if (s.choosesPlace()) chain(cv, s, acc, kY, nullptr);
    else names::pick(cv, acc, s.choices(), [&](int i) { return s.choiceName(i); });
    if (s.desc() || s.darkFor()) names::sign(cv, acc, GLYPH_OK "  DONE");
}

}  // namespace gfx::page
