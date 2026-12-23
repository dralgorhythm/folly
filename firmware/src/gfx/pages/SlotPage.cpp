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
    constexpr int kBits = 2, kRate = 3, kDrive = 4, kTone = 5;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    scenes::Crush c;
    c.wet = (float)v[fx::lane::WET] * 0.001f;
    c.coarse = (float)v[kBits] * 0.001f;
    c.held = fx::lane::expo(v[kRate], 1.0f, 64.0f);
    c.drive = (float)v[kDrive] * 0.001f;
    c.corner = fx::lane::expo(v[kTone], 700.0f, 20000.0f);
    const Heard heard(0x4300u + (uint32_t)ui.part(), f.nowMs, nullptr);   // (the lane's sound comes with #1241)
    scenes::riceHill(cv, heard, c, f.moves);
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
};
const EffectPlace* placeOf(const Ui& ui) {
    const fx::lane::EffectDesc* const d = ui.slotPages().desc();
    for (const EffectPlace& p : kPlaces) if (d && p.effect == d->id) return &p;
    return nullptr;
}

const char* chainName(const SlotPages& s, int i) {
    const fx::lane::EffectDesc* const d = s.inPlace(i);
    return d ? d->name : "-";
}

}  // namespace

const Backdrop* slotBackdrop(const Ui& ui) {
    const EffectPlace* const p = placeOf(ui);
    return p ? views::backdropOf(p->still) : byNight(views::backdropOf(ui.sound().engine));   // nothing there: the sound as it comes in
}

void drawSlots(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    const SlotPages& s = ui.slotPages();
    const uint32_t acc = kPartHex[ui.part()];
    if (const EffectPlace* const p = placeOf(ui)) {
        int16_t v[cap::kFxValues];
        memcpy(v, s.record().v, sizeof v);
        ui.easedSlot(v);
        p->draw(cv, ui, f, v);
    }
    const int on = s.place();
    if (!s.choosing()) {   // the chain in its order, the one on show with its model and preset
        Text t;
        t.add(GLYPH_OK "  ");
        s.title(t);
        names::draw(cv, acc, kWidth / 2, names::kTopY + 3, cap::kLaneFx, on, 26, [&](int i) { return i == on ? t.c_str() : chainName(s, i); }, true);
        return;
    }
    cv.fill(names::kPadX, names::kTopY, kWidth - 2 * names::kPadX, 2 * names::kLine + 4, names::kPaper, 215, 12);
    const int n = s.choices();
    names::draw(cv, acc, kWidth / 2, names::kTopY + 5, n, s.choice(), n > cap::kPageKnobs ? 14 : 26, [&](int i) { return s.choiceName(i); });
    const int y = names::kTopY + 5 + names::kLine;
    if (!s.choosesPlace()) names::draw(cv, mix(acc, names::kPaper, 150), kWidth / 2, y, cap::kLaneFx, on, 26, [&](int i) { return chainName(s, i); });
    if (s.desc()) cv.text(F::kDisplay600_16, kWidth - 3 * names::kPadX, y, GLYPH_OK "  DONE", acc, Align::Right, 5);
}

}  // namespace gfx::page
