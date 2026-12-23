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

void crushHill(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kBits = 2, kRate = 3, kDrive = 4, kTone = 5, kLowCut = 6;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    scenes::Crush c;
    c.wet = (float)v[fx::lane::WET] * 0.001f;
    c.coarse = (float)v[kBits] * 0.001f;
    c.held = fx::lane::expo(v[kRate], 1.0f, 64.0f);
    c.drive = (float)v[kDrive] * 0.001f;
    c.corner = fx::lane::expo(v[kTone], 700.0f, 20000.0f);
    c.lowCut = fx::lane::expo(v[kLowCut], 20.0f, 1200.0f);
    const Heard heard(0x4300u + (uint32_t)ui.part(), f.nowMs, nullptr);   // (the lane's sound comes with #1241)
    scenes::riceHill(cv, heard, c, f.moves);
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
    const Heard heard(0x4400u + (uint32_t)ui.part(), f.nowMs, nullptr);
    scenes::forge(cv, heard, a, f.moves);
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
    {core::unit::LaneCrush, core::unit::RiceHill, crushHill},
    {core::unit::LaneAmp, core::unit::Forge, ampForge},
};
const EffectPlace* placeOf(const Ui& ui) {
    const fx::lane::EffectDesc* const d = ui.slotPages().desc();
    for (const EffectPlace& p : kPlaces) if (d && p.effect == d->id) return &p;
    return nullptr;
}

uint32_t hillOf(const Ui& ui) { return mix(kPartHex[ui.part()], 0x1c2c4c, 120); }

// The rice hill's country late in the evening, its foreground the lane's own hill: what lies under the picture's last row is its foot
const Backdrop* dusk(const Backdrop* bd, uint32_t hill) {
    static Backdrop late;
    if (!bd) return nullptr;
    const uint32_t hash = (bd->hash ^ hill) * 16777619u + 1u;
    if (late.hash == hash) return &late;
    late = *bd;
    late.hash = hash;
    const int ground = bd->px[bd->w * bd->h / 2 - 1] & 15;
    for (int i = 0; i < kBackdropColours; ++i) {
        const uint16_t c = bd->pal[i];
        const uint32_t full = (uint32_t)((c >> 11) * 255 / 31) << 16 | (uint32_t)((c >> 5 & 63) * 255 / 63) << 8 | (uint32_t)((c & 31) * 255 / 31);
        late.pal[i] = rgb565(i == ground ? hill : mix(0x202c60, full, 120));
    }
    return &late;
}

// Nothing in the place: the lane's own sound as one hill in its colour, under an evening sky (its real shape comes with #1241)
void emptyHill(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kAcross = kWidth / scenes::kPx, kRise = 78, kFoot = 420, kEachEdge = 6;
    constexpr uint32_t kHaze = 0x47497a;
    const Heard heard(0x4500u + (uint32_t)ui.part(), f.nowMs, nullptr);
    const float leap = 1.0f + 0.45f * scenes::ringing(f.moves, 90.0f, 260.0f);
    int16_t *const top = gColumns.a, *const foot = gColumns.b;
    for (int x = 0; x < kAcross; ++x) {   // a hill in the haze before the mountains: the terraces and the herons belong to CRUSH
        const float u = (float)x / (float)kAcross;
        top[x] = (int16_t)(scenes::nearest(82.0f + 3.0f * sinf(5.0f * u + 0.6f) + 1.5f * sinf(13.0f * u)) * scenes::kPx);
        foot[x] = kHeight;
        gColumns.pick[x] = 0;
    }
    cv.columns(0, top, foot, gColumns.pick, kAcross, kHaze, kHaze, scenes::kPx);
    for (int x = 0; x < kAcross; ++x) {
        const float at = (float)x * (float)(Heard::kSpan * 2 - 1) / (float)kAcross;
        const int i = (int)at;
        const float db = heard.rest(i) + (at - (float)i) * (heard.rest(i + 1) - heard.rest(i));
        top[x] = (int16_t)(kFoot - scenes::nearest((db + 72.0f) * (float)kRise / 12.0f * leap / scenes::kPx) * scenes::kPx);
        foot[x] = kHeight;
        gColumns.pick[x] = 0;
    }
    const uint32_t body = hillOf(ui), edge = mix(kPartHex[ui.part()], kWhite, 150);
    cv.columns(0, top, foot, gColumns.pick, kAcross, body, body, scenes::kPx);
    for (int x = 0; x < kAcross; ++x) foot[x] = (int16_t)(top[x] + kEachEdge);
    cv.columns(0, top, foot, gColumns.pick, kAcross, edge, edge, scenes::kPx);
}

// The chain in its order, the way the sound goes; the one on show lit, as `shown` says it. An empty place is dim.
void chain(Canvas& cv, const SlotPages& s, uint32_t acc, int y, const char* shown) {
    constexpr int kGap = 30;
    Str<48> t;
    int w[cap::kLaneFx], all = kGap * (cap::kLaneFx - 1);
    const auto name = [&](int i) { const fx::lane::EffectDesc* const d = s.inPlace(i); return i == s.place() && shown ? shown : d ? d->name : "EMPTY"; };
    for (int i = 0; i < cap::kLaneFx; ++i) all += w[i] = names::upperWidth(t, name(i));
    int x = kWidth / 2 - all / 2;
    cv.fill(x - names::kPadX, y - 3, all + 2 * names::kPadX, names::kLine + 2, names::kPaper, 190, 13);
    for (int i = 0; i < cap::kLaneFx; ++i) {
        const bool on = i == s.place();
        names::upperWidth(t, name(i));
        if (on) cv.fill(x - 7, y - 1, w[i] + 14, names::kLine - 3, acc, 255, 4);
        cv.text(F::kDisplay600_16, x, y, t.c_str(), on ? names::kPaper : names::kInk, Align::Left, 5, 0, on || s.inPlace(i) ? 255 : 120);
        x += w[i] + kGap;
        if (i < cap::kLaneFx - 1) cv.text(F::kDisplay600_16, x - kGap / 2, y, ">", names::kInk, Align::Center, 0, 0, 150);
    }
}

}  // namespace

const Backdrop* slotBackdrop(const Ui& ui) {
    const EffectPlace* const p = placeOf(ui);
    return p ? views::backdropOf(p->still) : dusk(views::backdropOf(core::unit::RiceHill), hillOf(ui));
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
    else emptyHill(cv, ui, f);
    if (s.offHere()) offHere(cv, ui);
    constexpr int kY = names::kTopY + 3;
    if (!s.choosing()) {
        Text t;
        t.add(GLYPH_OK "  ");
        s.title(t);
        chain(cv, s, acc, kY, t.c_str());
        return;
    }
    if (s.choosesPlace()) chain(cv, s, acc, kY, nullptr);
    else {
        const int n = s.choices();
        names::draw(cv, acc, kWidth / 2, kY, n, s.choice(), n > cap::kPageKnobs ? 14 : 26, [&](int i) { return s.choiceName(i); }, true);
    }
    if (s.desc()) names::draw(cv, acc, kWidth - 86, kY, 1, -1, 0, [](int) { return GLYPH_OK "  DONE"; }, true);
}

}  // namespace gfx::page
