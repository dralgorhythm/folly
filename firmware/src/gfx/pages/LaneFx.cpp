// FX: what the lane picked is put through, on the paper theatre's stage (gfx/scenes/TheatrePlay.h). The front ridge is the lane's own sound, taken after
// its effects, so what they do to it is seen because it is heard.
#include "gfx/pages/LaneFx.h"

#include "engines/ColourParams.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/TheatrePlay.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
enum { DRIVE, LOW, MID, HIGH, COMP, PUMP, SEND_A, SEND_B, KNOBS };   // the page's knobs, in order

}  // namespace

const Backdrop* laneFxBackdrop(const Ui& ui) { return theatre::inColour(views::backdropOf(core::unit::Theatre), kPartHex[ui.part()]); }

void drawLaneFx(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const FxSettings& fx = pj.fx;
    const int lane = ui.part(), source = clampi(fx.comp[kFxDuckSource], 0, kLanes - 1);
    int16_t v[col::kParams];
    for (int i = 0; i < col::kParams; ++i) v[i] = (int16_t)ui.fxLaneColour(i);
    if (!ui.lockOpen()) ui.easedColour(v);
    float k[KNOBS];
    for (int i = 0; i < KNOBS; ++i) k[i] = FxMode::kLane[i] < 0 ? 0.0f : (float)v[FxMode::kLane[i]] * 0.001f;

    uint8_t now[spectrum::kPitches];
    if (f.scope) spectrum::of(f.scope, f.scopeHead, now);
    const Heard heard(0x7ea70000u | (uint32_t)lane, f.nowMs, f.scope ? now : nullptr);

    theatre::Play p;
    p.c = kPartHex[lane];
    p.moves = f.moves;
    p.heat = (k[DRIVE] - 0.05f) * 1.35f;
    constexpr float kToneDb = 15.0f;
    for (int i = 0; i < theatre::Play::kParts; ++i) p.tone[i] = kToneDb * k[LOW + i];
    p.turned = f.active >= LOW && f.active <= HIGH && f.turnMs < 900 ? f.active - LOW : -1;
    p.comp = k[COMP];
    if (lane != source) p.pump = k[PUMP], p.dip = k[PUMP] * f.duck, p.pumps = kPartHex[source];
    for (int s = 0; s < cap::kSendSlots; ++s) {
        using theatre::Back;
        switch (clampi(fx.slots[s], 0, SLOT_EFFECTS - 1)) {
            case SLOT_DELAY: p.back[s] = {Back::Echo, k[SEND_A + s], (float)delayMs(fx.delay[0], fx.delay[1], f.tp.bpm ? f.tp.bpm : 120), 0.3f + 0.6f * (float)fx.delay[2] / 127.0f}; break;   // count-ok: MODE, TIME, FEEDBACK
            case SLOT_REVERB: p.back[s] = {Back::Room, k[SEND_A + s], (float)fxReal(fxDef(FX_REVERB, 1), fx.reverb[1]) * 1000.0f, 0.0f}; break;   // count-ok: DECAY
            default: p.back[s] = {Back::Swim, k[SEND_A + s], 2300.0f, 0.0f}; break;
        }
    }
    theatre::play(cv, heard, p);
    Str<40> whose;
    whose.add("LANE ").num(lane + 1);
    int others = 0;
    for (int l = 0; l < kLanes; ++l) others += l != ui.sel() && f.group >> l & 1;
    if (others) whose.add(" AND ").num(others).add(" MORE");   // lane keys held: they turn together
    const Sound& so = pj.sounds[lane];
    theatre::sign(cv, whose.c_str(), others || samplerOf(pj, lane) ? "" : soundName(so.engine, so.preset, so.role), p.c);
    if (f.active == PUMP && lane == source) says(cv, "THIS IS THE KICK");
    else if (f.active == PUMP && !lanePlaysOn(pj, ui.pattern(), source)) says(cv, "NO KICK YET");
}

}  // namespace gfx::page
