#include <math.h>
#include <string.h>

#include <algorithm>

#include "fx/lane/BadLine.h"
#include "fx/lane/Resonator.h"
#include "fx/lane/Singer.h"
#include "gfx/Heard.h"
#include "gfx/Names.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/EffectScenes.h"
#include "views/WorldView.h"

// FX (app/modes/SlotPages.h): an effect of the lane, as a place edge to edge under the names of the chain.
namespace gfx::page {

namespace {

constexpr uint32_t kLookMs = 1500;   // a knob that turns while nothing sounds is shown for so long, and then the place comes to rest

void crushSet(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kBits = 2, kRate = 3, kDrive = 4, kTone = 5, kLowCut = 6, kDrift = 7, kCompand = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneCrush);
    scenes::Crush c;
    c.wet = (float)v[fx::lane::WET] * 0.001f;
    c.coarse = (float)v[kBits] * 0.001f;
    c.held = fx::lane::expo(v[kRate], 1.0f, 64.0f);
    c.drive = (float)v[kDrive] * 0.001f;
    c.corner = d.real(v, kTone).x;
    c.lowCut = d.real(v, kLowCut).x;
    const float drift = (float)v[kDrift] * 0.001f;
    c.lean = f.turnMs < kLookMs ? drift : f.tp.playing ? drift * (2.0f * ui.slotSweep(ui.part(), ui.slotPages().recordAt()) - 1.0f) : 0.0f;   // (a turn shows how far it goes)
    c.grain = (float)v[kCompand] * 0.001f;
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
    constexpr int kRate = 2, kDepth = 3, kCentre = 4, kFeedback = 5, kWidthOf = 6, kTone = 7, kStages = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LanePhaser);
    scenes::Phaser p;
    p.wet = (float)v[fx::lane::WET] * 0.001f;
    p.rateHz = d.real(v, kRate).x;
    p.depth = (float)v[kDepth] * 0.001f;
    p.centreHz = d.real(v, kCentre).x;
    p.feedback = (float)v[kFeedback] * 0.001f;
    p.width = (float)v[kWidthOf] * 0.001f;
    p.corner = d.real(v, kTone).x;
    p.notches = v[kStages] + 1;
    p.place = ui.slotSweep(ui.part(), ui.slotPages().recordAt());
    const Heard heard = hear(ui, f, 0x4600u, ui.part());
    scenes::lavender(cv, *views::backdropOf(core::unit::Lavender), views::backdropOf(core::unit::Lavender + kCast), heard, p, f.moves);
}

constexpr int kSinceLast = 740;   // samples of a lane's ring in a picture's time
void stutterRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kSize = 2, kEvery = 3, kLength = 4, kSpeed = 5, kFade = 6, kTone = 7, kLuck = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneStutter);
    const auto real = [&](int k) { return d.real(v, k).x; };
    scenes::Stutter t;
    t.wet = (float)v[fx::lane::WET] * 0.001f;
    t.size = real(kSize);
    t.every = real(kEvery);
    t.length = fminf(real(kLength), t.every);
    t.speed = v[kSpeed];
    t.fade = (float)v[kFade] * 0.001f;
    t.corner = real(kTone);
    t.playing = f.tp.playing && f.tp.gstep >= 0;
    if (t.playing) t.beat = ((float)(f.tp.gstep % (16 * cap::kStepsPerBeat)) + (float)f.tp.stepPart * (1.0f / 256.0f)) / (float)cap::kStepsPerBeat;   // count-ok: fx::lane::kPlaceBeats
    t.bpm = fmaxf((float)f.tp.bpm, 20.0f);
    t.share = ui.slotSweep(ui.part(), ui.slotPages().recordAt());
    t.luck = (float)v[kLuck] * 0.001f;
    t.fails = ui.slotLevel(ui.part(), ui.slotPages().recordAt(), 0) > 0.0f;
    t.turning = f.turnMs < 400;
    int head = 0, peak = 0;
    if (const int16_t* const ring = ui.laneScope(ui.part(), head))
        for (int i = 1; i <= kSinceLast; ++i) { const int a = abs(ring[(head - i) & (spectrum::kSamples - 1)]); peak = a > peak ? a : peak; }
    t.peakDb = 20.0f * log10f((float)peak * (1.0f / 32768.0f) + 1e-5f);
    scenes::orchard(cv, views::backdropOf(core::unit::Orchard + kCast), 0x4700u + (uint32_t)ui.part(), kPartHex[ui.part()], f.nowMs, t);
}

void resonatorSill(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kModel = 1, kNote = 2, kRing = 4, kTone = 5, kWidthOf = 6, kLowCut = 7, kDetune = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const core::ParamDef& note = fx::lane::find(core::unit::LaneResonator)->params[kNote];
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::Sill s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.pipes = v[kModel] != 0;
    s.note = f.tp.playing ? ui.slotSweep(lane, record) : (float)(v[kNote] - note.lo) / (float)(note.hi - note.lo);   // (as a mover or a step has it)
    s.ring = (float)v[kRing] * 0.001f;
    s.tone = (float)v[kTone] * 0.001f;
    s.width = (float)v[kWidthOf] * 0.001f;
    s.lowCut = (float)v[kLowCut] * 0.001f;
    int16_t plain[cap::kFxValues];
    memcpy(plain, v, sizeof plain);
    plain[kNote] = 0;
    uint8_t notes[scenes::Sill::kBottles];
    const Project& pj = ui.project();
    fx::lane::stringNotes(plain, {(float)f.tp.bpm, (uint8_t)pj.key, (uint8_t)pj.scale}, notes);
    s.apart = (float)v[kDetune] * 0.001f;
    s.beatHz = 440.0f * exp2f((float)(notes[0] - 69) * (1.0f / 12.0f)) * 0.0087f * s.apart;   // count-ok: A above middle C; the first two are fifteen cents apart at the top
    int low = notes[0];
    for (const uint8_t n : notes) low = n < low ? n : low;
    for (int k = 0; k < scenes::Sill::kBottles; ++k) {
        s.up[k] = notes[k] - low;
        s.level[k] = 1.0f + 20.0f * log10f(ui.slotLevel(lane, record, k) + 1e-4f) * (1.0f / 36.0f);   // count-ok: what is 36 dB down is dark
    }
    const Heard heard = hear(ui, f, 0x4800u, lane);
    scenes::windowSill(cv, views::backdropOf(core::unit::Sill + kCast), kPartHex[lane], heard.opened(), heard.dtMs(), s, f.moves);
}

void badLineWharf(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kLoss = 2, kPiece = 4, kTone = 7, kLuck = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    constexpr int kBands = scenes::BadLine::kBands;
    static_assert(kBands == fx::lane::badline::kBands, "a house a band");
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneBadLine);
    const auto part = [&](int k) { return (float)(v[k] - d.params[k].lo) / (float)(d.params[k].hi - d.params[k].lo); };
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::BadLine s;
    s.wet = part(fx::lane::WET);
    for (int k = kLoss; k <= kTone; ++k) (&s.loss)[k - kLoss] = part(k);   // (BadLine has them in the same order)
    constexpr uint32_t kShowsMs = 1500;
    s.luck = f.tp.playing || f.turnMs < kShowsMs ? v[kLuck] : -1.0f;
    // What becomes of each band is what the sound says; if all of it is lost, or nothing runs that could say it, the same deal is worked out here. Where nothing has
    // sounded for a while nothing is lost, and every house comes home, but a knob being turned shows what it would do
    float some = 0.0f;
    if (f.tp.playing) for (int k = 0; k < kBands; ++k) some += s.through[k] = ui.slotLevel(lane, record, k), s.stuck[k] = ui.slotLevel(lane, record, kBands + k);
    if (some <= 0.0f && ((f.tp.playing && f.moves.past[0] < kShowsMs) || f.turnMs < kShowsMs)) {
        const float beat = f.tp.gstep >= 0 ? (float)(f.tp.gstep % (16 * cap::kStepsPerBeat)) / (float)cap::kStepsPerBeat : 0.0f;   // count-ok: fx::lane::kPlaceBeats
        const fx::lane::badline::Odds odds = fx::lane::badline::odds(v);
        for (int k = 0; k < kBands; ++k) {
            const auto fate = fx::lane::badline::dealt(odds, (int)(beat / d.real(v, kPiece).x), k);
            s.through[k] = fate != fx::lane::badline::LOST;
            s.stuck[k] = fate == fx::lane::badline::STUCK;
        }
    }
    const Heard heard = hear(ui, f, 0x4900u, lane);
    scenes::wharf(cv, views::backdropOf(core::unit::Wharf + kCast), kPartHex[lane], heard, s, f.moves);
}

void iceSea(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kDistance = 2, kShore = 5, kTone = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneIce);
    const auto part = [&](int k) { return (float)v[k] / (float)d.params[k].hi; };
    scenes::Ice s;
    s.wet = part(fx::lane::WET);
    for (int k = kDistance; k <= kTone; ++k) (&s.far)[k - kDistance] = part(k);   // (Ice has them in the same order)
    s.shoreMs = d.real(v, kShore).x * 60000.0f / fmaxf((float)f.tp.bpm, 20.0f);
    const Heard heard = hear(ui, f, 0x4a00u, ui.part());
    scenes::iceShip(cv, views::backdropOf(core::unit::IceShip + kCast), kPartHex[ui.part()], heard.opened(), heard.dtMs(), s, f.moves);
}

void lampRoom(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kSpeed = 2, kWeight = 3, kBend = 4, kDepth = 5, kWidthOf = 6, kDrive = 7, kLow = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const int lane = ui.part();
    scenes::Lamp s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.weight = (float)v[kWeight] * 0.001f;
    s.bend = (float)v[kBend] * 0.001f;
    s.depth = (float)v[kDepth] * 0.001f;
    s.width = (float)v[kWidthOf] * 0.001f;
    s.drive = (float)v[kDrive] * 0.001f;
    s.low = (float)v[kLow] * 0.001f;
    s.sweep = ui.slotSweep(lane, ui.slotPages().recordAt());
    s.speed = fx::lane::find(core::unit::LaneLamp)->real(v, kSpeed).x;   // (it goes round with the player stopped too)
    s.lit = f.tp.playing || f.turnMs < kLookMs;
    const Heard heard = hear(ui, f, 0x4b00u, lane);
    scenes::lampRoom(cv, views::backdropOf(core::unit::Forge + kCast), heard.opened(), heard.dtMs(), s, f.moves);
}

void singerChapel(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kVoices = 2, kVowel = 4, kSay = 5, kOpen = 6, kHold = 7, kBreath = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    constexpr int kSingers = fx::lane::kSingers, kSpoken = kSingers + 1, kPlayed = kSpoken + 1;   // what its level() says after the voices and the vowel
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::Singer s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.voices = (float)v[kVoices] * 0.001f;
    s.say = (float)v[kSay] * 0.001f;
    s.open = (float)v[kOpen] * 0.001f;
    s.breath = (float)v[kBreath] * 0.001f;
    // The four stand as HARMONY has them over the lane's note, from the lowest to the highest, and all go a little with that note
    const Project& pj = ui.project();
    const fx::lane::Song song = {(float)f.tp.bpm, (uint8_t)pj.key, (uint8_t)pj.scale};
    const uint8_t none[kSingers] = {};
    int16_t plain[cap::kFxValues] = {};   // (OCTAVES: its first voice is the note itself)
    uint8_t played[kSingers], notes[kSingers], home[kSingers];
    for (int k = 0; k < kSingers; ++k) played[k] = (uint8_t)scenes::nearest(ui.slotLevel(lane, record, kPlayed + k) * 128.0f);
    fx::lane::singerNotes(v, song, played, notes);
    fx::lane::singerNotes(plain, song, none, home);
    std::sort(notes, notes + kSingers);
    const int at = played[0] ? played[0] : home[0];
    for (int k = 0; k < kSingers; ++k) {
        const float up = (float)(notes[k] - at + 2) * (1.0f / 11.0f) + (float)(at - home[0]) * (1.0f / 60.0f);   // semitones; the middle of the travel has most of the height
        s.high[k] = 0.5f + 0.714f * up / (1.0f + fabsf(up));
    }
    s.loud = f.tp.playing ? ui.slotLevel(lane, record, 0) + ui.slotLevel(lane, record, kSpoken) : 0.0f;
    s.vowel = ui.slotLevel(lane, record, kSingers);
    if (s.loud < 0.005f && f.turnMs < kLookMs) {   // nothing sounds: as a hit would have it, a fifth of a second after
        s.loud = 0.5f * expf(-200.0f / fx::lane::find(core::unit::LaneSinger)->real(v, kHold).x);
        s.vowel = ((float)v[kVowel] * 0.8f + (float)v[kSay] * 0.4f) * 0.001f;   // A to U is four of the five steps round; SAY moves it two at most
    }
    const Heard heard = hear(ui, f, 0x4c00u, lane);
    scenes::chapel(cv, views::backdropOf(core::unit::Chapel + kCast), heard.opened(), heard.dtMs(), s, f.moves);
}

void creaseCliff(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kModel = 1, kFold = 2, kUnfold = 3, kTime = 4, kLean = 5, kEdge = 6, kKeepLow = 7, kTone = 8;   // count-ok: its values (tests/core/ids/lane_fx.ids)
    const int lane = ui.part();
    scenes::Crease s;
    const float fold = (float)v[kFold] * 0.001f;
    s.folds = 1.0f + 7.0f * fold;
    s.lean = (float)v[kLean] * 0.001f;
    s.edge = (float)v[kEdge] * 0.001f;
    s.keepLow = (float)v[kKeepLow] * 0.001f;
    s.tone = (float)v[kTone] * 0.001f;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.half = v[kModel] != 0 ? 1.0f : 0.0f;
    float now = ui.slotLevel(lane, ui.slotPages().recordAt(), 0);
    if (now < 0.02f && f.turnMs < kLookMs) {   // nothing sounds: as a hit would have it, a fifth of a second after
        const float ride = expf(-200.0f / fx::lane::find(core::unit::LaneCrease)->real(v, kTime).x), unfold = (float)v[kUnfold] * 0.001f, much = fabsf(unfold);
        now = fold * (1.0f - much + much * (unfold >= 0.0f ? ride : 1.0f - ride));
    }
    s.now = fminf(now / fmaxf(fold, 0.125f), 1.0f);   // FOLD is how many folds there are; this is how far they are up
    const Heard heard = hear(ui, f, 0x4d00u, lane);
    scenes::foldCliff(cv, kPartHex[lane], heard.opened(), heard.dtMs(), s, f.moves);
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
    {core::unit::LaneResonator, core::unit::Sill, resonatorSill},
    {core::unit::LaneBadLine, core::unit::Wharf, badLineWharf},
    {core::unit::LaneIce, core::unit::IceShip, iceSea},
    {core::unit::LaneLamp, core::unit::LampRoom, lampRoom},
    {core::unit::LaneSinger, core::unit::Chapel, singerChapel},
    {core::unit::LaneCrease, core::unit::FoldCliff, creaseCliff},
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
        if (const fx::lane::EffectDesc* const d = fx::lane::find(p->effect))   // (a song or a kit that lands meanwhile has another effect's values here)
            for (int i = 0; i < d->nParams; ++i) v[i] = (int16_t)clampi(v[i], d->params[i].lo, d->params[i].hi);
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
        t.add(ui.upKey()).add("  ");
        s.title(t);
        chain(cv, s, acc, kY, t.c_str());
        return;
    }
    if (s.choosesPlace()) chain(cv, s, acc, kY, nullptr);
    else names::pick(cv, acc, s.choices(), [&](int i) { return s.choiceName(i); });
    if (s.desc() || s.darkFor()) names::level(cv, acc);
}

}  // namespace gfx::page
