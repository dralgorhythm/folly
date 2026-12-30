#include <math.h>
#include <string.h>

#include <algorithm>

#include "app/Spelling.h"
#include "fx/lane/BadLine.h"
#include "fx/lane/Resonator.h"
#include "fx/lane/Shortwave.h"
#include "fx/lane/Singer.h"
#include "fx/lane/VoiceTune.h"
#include "gfx/Heard.h"
#include "gfx/Names.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/EffectScenes.h"
#include "views/WorldView.h"

// FX (app/modes/SlotPages.h).
namespace gfx::page {

namespace {

constexpr uint32_t kLookMs = 1500;   // how long a knob that turns shows while nothing sounds

void crushSet(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    // every effect's values: tests/core/ids/lane_fx.ids
    constexpr int kBits = 2, kRate = 3, kDrive = 4, kTone = 5, kLowCut = 6, kDrift = 7, kCompand = 8;
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneCrush);
    scenes::Crush c;
    c.wet = (float)v[fx::lane::WET] * 0.001f;
    c.coarse = (float)v[kBits] * 0.001f;
    c.held = fx::lane::expo(v[kRate], 1.0f, 64.0f);
    c.drive = (float)v[kDrive] * 0.001f;
    c.corner = d.real(v, kTone).x;
    c.lowCut = d.real(v, kLowCut).x;
    const float drift = (float)v[kDrift] * 0.001f;
    c.lean = f.turnMs < kLookMs ? drift
        : f.plays               ? drift * (2.0f * ui.slotSweep(ui.part(), ui.slotPages().recordAt()) - 1.0f)
                                : 0.0f;
    c.grain = (float)v[kCompand] * 0.001f;
    const Heard heard = hear(ui, f, 0x4300u, ui.part());
    scenes::television(cv, views::backdropOf(core::unit::Television + kCast), kPartHex[ui.part()], heard, c, f.moves);
}

void ampForge(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kDrive = 2, kBass = 3, kPresence = 6, kCab = 7, kLevel = 8, kLargest = 3;
    scenes::Amp a;
    a.wet = (float)v[fx::lane::WET] * 0.001f;
    a.drive = (float)v[kDrive] * 0.001f;
    for (int i = 0; i < (int)(sizeof(a.tone) / sizeof(a.tone[0])); ++i) a.tone[i] = (float)v[kBass + i] * 0.1f;
    a.presence = (float)v[kPresence] * 0.001f;
    a.cab = (float)v[kCab] / (float)kLargest;
    a.levelDb = (float)v[kLevel] * 0.1f;
    const Heard heard = hear(ui, f, 0x4400u, ui.part());
    scenes::forge(cv, views::backdropOf(core::unit::Forge), views::backdropOf(core::unit::Forge + kCast),
                  kPartHex[ui.part()], heard, a, f.moves);
}

void phaserField(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kRate = 2, kDepth = 3, kCentre = 4, kFeedback = 5, kWidthOf = 6, kTone = 7, kStages = 8;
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
    scenes::lavender(cv, *views::backdropOf(core::unit::Lavender), views::backdropOf(core::unit::Lavender + kCast),
                     heard, p, f.moves);
}

constexpr int kSinceLast = 740;   // samples of a lane's ring in a picture's time
void stutterRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kSize = 2, kEvery = 3, kLength = 4, kSpeed = 5, kFade = 6, kTone = 7, kLuck = 8;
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
    // fx::lane::kPlaceBeats
    if (t.playing)
        t.beat = ((float)(f.tp.gstep % (16 * cap::kStepsPerBeat)) + (float)f.tp.stepPart * (1.0f / 256.0f)) /
            (float)cap::kStepsPerBeat;
    t.bpm = fmaxf((float)f.tp.bpm, 20.0f);
    t.share = ui.slotSweep(ui.part(), ui.slotPages().recordAt());
    t.luck = (float)v[kLuck] * 0.001f;
    t.fails = ui.slotLevel(ui.part(), ui.slotPages().recordAt(), 0) > 0.0f;
    t.turning = f.turnMs < 400;
    int head = 0, peak = 0;
    if (const int16_t* const ring = ui.laneScope(ui.part(), head))
        for (int i = 1; i <= kSinceLast; ++i) {
            const int a = abs(ring[(head - i) & (spectrum::kSamples - 1)]);
            peak = a > peak ? a : peak;
        }
    t.peakDb = 20.0f * log10f((float)peak * (1.0f / 32768.0f) + 1e-5f);
    scenes::orchard(cv, views::backdropOf(core::unit::Orchard + kCast), 0x4700u + (uint32_t)ui.part(),
                    kPartHex[ui.part()], f.nowMs, t);
}

void resonatorSill(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kModel = 1, kNote = 2, kRing = 4, kTone = 5, kWidthOf = 6, kLowCut = 7, kDetune = 8;
    const core::ParamDef& note = fx::lane::find(core::unit::LaneResonator)->params[kNote];
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::Sill s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.pipes = v[kModel] != 0;
    s.note = f.plays ? ui.slotSweep(lane, record) : (float)(v[kNote] - note.lo) / (float)(note.hi - note.lo);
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
    // A above middle C; the first two are fifteen cents apart at the top
    s.beatHz = 440.0f * exp2f((float)(notes[0] - 69) * (1.0f / 12.0f)) * 0.0087f * s.apart;
    int low = notes[0];
    for (const uint8_t n : notes) low = n < low ? n : low;
    for (int k = 0; k < scenes::Sill::kBottles; ++k) {
        s.up[k] = notes[k] - low;
        s.level[k] = 1.0f + 20.0f * log10f(ui.slotLevel(lane, record, k) + 1e-4f) * (1.0f / 36.0f);
    }
    const Since last = since(0x4800u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::windowSill(cv, views::backdropOf(core::unit::Sill + kCast), kPartHex[lane], last.opened, last.dtMs, s,
                       f.moves);
}

void badLineWharf(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kLoss = 2, kPiece = 4, kTone = 7, kLuck = 8;
    constexpr int kBands = scenes::BadLine::kBands;
    static_assert(kBands == fx::lane::badline::kBands, "a house a band");
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneBadLine);
    const auto part = [&](int k) { return (float)(v[k] - d.params[k].lo) / (float)(d.params[k].hi - d.params[k].lo); };
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::BadLine s;
    s.wet = part(fx::lane::WET);
    for (int k = kLoss; k <= kTone; ++k) (&s.loss)[k - kLoss] = part(k);   // BadLine has them in the same order
    constexpr uint32_t kShowsMs = 1500;
    s.luck = f.plays || f.turnMs < kShowsMs ? v[kLuck] : -1.0f;
    // The sound says what becomes of each band; if all is lost, or nothing runs, the same deal is worked out here.
    // After a silence nothing is lost, but a knob being turned shows what it would do.
    float some = 0.0f;
    if (f.plays)
        for (int k = 0; k < kBands; ++k)
            some += s.through[k] = ui.slotLevel(lane, record, k), s.stuck[k] = ui.slotLevel(lane, record, kBands + k);
    if (some <= 0.0f && ((f.plays && f.moves.past[0] < kShowsMs) || f.turnMs < kShowsMs)) {
        // fx::lane::kPlaceBeats
        const float beat =
            f.tp.gstep >= 0 ? (float)(f.tp.gstep % (16 * cap::kStepsPerBeat)) / (float)cap::kStepsPerBeat : 0.0f;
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
    constexpr int kDistance = 2, kShore = 5, kTone = 8;
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneIce);
    const auto part = [&](int k) { return (float)v[k] / (float)d.params[k].hi; };
    scenes::Ice s;
    s.wet = part(fx::lane::WET);
    for (int k = kDistance; k <= kTone; ++k) (&s.far)[k - kDistance] = part(k);   // Ice has them in the same order
    s.shoreMs = d.real(v, kShore).x * 60000.0f / fmaxf((float)f.tp.bpm, 20.0f);
    const Since last = since(0x4a00u + (uint32_t)ui.part(), f.nowMs, f.arrives);
    scenes::iceShip(cv, views::backdropOf(core::unit::IceShip + kCast), kPartHex[ui.part()], last.opened, last.dtMs, s,
                    f.moves);
}

void lampRoom(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kSpeed = 2, kWeight = 3, kBend = 4, kDepth = 5, kWidthOf = 6, kDrive = 7, kLow = 8;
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
    s.speed = fx::lane::find(core::unit::LaneLamp)->real(v, kSpeed).x;
    s.lit = f.plays || f.turnMs < kLookMs;
    const Since last = since(0x4b00u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::lampRoom(cv, views::backdropOf(core::unit::Forge + kCast), last.opened, last.dtMs, s, f.moves);
}

void singerChapel(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kVoices = 2, kVowel = 4, kSay = 5, kOpen = 6, kHold = 7, kBreath = 8;
    // what its level() says after the voices and the vowel
    constexpr int kSingers = fx::lane::kSingers, kSpoken = kSingers + 1, kPlayed = kSpoken + 1;
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::Singer s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.voices = (float)v[kVoices] * 0.001f;
    s.say = (float)v[kSay] * 0.001f;
    s.open = (float)v[kOpen] * 0.001f;
    s.breath = (float)v[kBreath] * 0.001f;
    const Project& pj = ui.project();
    const fx::lane::Song song = {(float)f.tp.bpm, (uint8_t)pj.key, (uint8_t)pj.scale};
    const uint8_t none[kSingers] = {};
    int16_t plain[cap::kFxValues] = {};   // OCTAVES: its first voice is the note itself
    uint8_t played[kSingers], notes[kSingers], home[kSingers];
    for (int k = 0; k < kSingers; ++k)
        played[k] = (uint8_t)scenes::nearest(ui.slotLevel(lane, record, kPlayed + k) * 128.0f);
    fx::lane::singerNotes(v, song, played, notes);
    fx::lane::singerNotes(plain, song, none, home);
    std::sort(notes, notes + kSingers);
    const int at = played[0] ? played[0] : home[0];
    for (int k = 0; k < kSingers; ++k) {
        const float up = (float)(notes[k] - at + 2) * (1.0f / 11.0f) + (float)(at - home[0]) * (1.0f / 60.0f);
        s.high[k] = 0.5f + 0.714f * up / (1.0f + fabsf(up));
    }
    s.loud = f.plays ? ui.slotLevel(lane, record, 0) + ui.slotLevel(lane, record, kSpoken) : 0.0f;
    s.vowel = ui.slotLevel(lane, record, kSingers);
    if (s.loud < 0.005f && f.turnMs < kLookMs) {   // nothing sounds: as a hit would have it, a fifth of a second after
        s.loud = 0.5f * expf(-200.0f / fx::lane::find(core::unit::LaneSinger)->real(v, kHold).x);
        s.vowel = ((float)v[kVowel] * 0.8f + (float)v[kSay] * 0.4f) * 0.001f;
    }
    const Since last = since(0x4c00u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::chapel(cv, views::backdropOf(core::unit::Chapel + kCast), last.opened, last.dtMs, s, f.moves);
}

void creaseCliff(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kModel = 1, kFold = 2, kUnfold = 3, kTime = 4, kLean = 5, kEdge = 6, kKeepLow = 7, kTone = 8;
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
    if (now < 0.02f && f.turnMs < kLookMs) {   // as above
        const float ride = expf(-200.0f / fx::lane::find(core::unit::LaneCrease)->real(v, kTime).x),
                    unfold = (float)v[kUnfold] * 0.001f, much = fabsf(unfold);
        now = fold * (1.0f - much + much * (unfold >= 0.0f ? ride : 1.0f - ride));
    }
    s.now = fminf(now / fmaxf(fold, 0.125f), 1.0f);   // FOLD is how many folds there are; this is how far they are up
    const Since last = since(0x4d00u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::foldCliff(cv, kPartHex[lane], last.opened, last.dtMs, s, f.moves);
}

void shortwaveSet(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kChord = 2, kValves = 3, kVoice = 4, kStatic = 5, kAfterglow = 6;
    static_assert(scenes::Shortwave::kValves == fx::lane::kVoiceBands, "a valve a band");
    const int lane = ui.part(), record = ui.slotPages().recordAt();
    scenes::Shortwave s;
    s.wet = (float)v[fx::lane::WET] * 0.001f;
    s.own = v[kChord] != 0;
    s.in = v[kValves];
    s.mouth = (float)(v[kVoice] - 2);
    s.rain = (float)v[kStatic] * 0.001f;
    s.ember = (float)v[kAfterglow] * 0.001f;
    float most = 0.0f;
    if (f.plays)
        for (int k = 0; k < scenes::Shortwave::kValves; ++k) most += s.loud[k] = ui.slotLevel(lane, record, k);
    if (most < 0.02f && f.turnMs < kLookMs) {   // nothing sounds: a word, as long ago as the turn
        static constexpr uint8_t kWord[scenes::Shortwave::kValves] = {95, 100, 90, 70, 80, 95, 100, 70, 50, 60, 40};
        const float left =
            expf(-(float)(f.turnMs + 60) / fx::lane::find(core::unit::LaneShortwave)->real(v, kAfterglow).x);
        s.shown = true;
        for (int k = 0; k < scenes::Shortwave::kValves; ++k) s.loud[k] = (float)kWord[k] * 0.01f * left;
    }
    for (int k = 0; k < scenes::Shortwave::kNotes; ++k)
        if (const float n = ui.slotLevel(lane, record, fx::lane::kVoiceNotes + k) * 128.0f; n > 0.0f) s.note[k] = n;
    const Since last = since(0x4e00u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::wireless(cv, views::backdropOf(core::unit::Wireless + kCast), kPartHex[lane], last.opened, last.dtMs, s,
                     f.moves);
}

// The notes of the song's chord at a step of the Ground, a bit a pitch class
uint32_t chordBits(const Project& pj, const Ground& g, int step) {
    int iv[kMaxChordNotes];
    const lens::Chord c = chordAtStep(pj, g, step, iv);
    uint32_t bits = 1u << mod(c.root + pj.key, 12);
    for (int i = 0; i < (c.all ? c.all : c.tri); ++i) bits |= 1u << mod(c.root + iv[i] + pj.key, 12);
    return bits;
}

void voiceTown(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    constexpr int kTunes = 2, kSpeed = 3, kMouth = 4, kHarmony = 5, kLevel = 6, kWidthOf = 7, kToChord = 1, kToLane = 2;
    const SlotPages& pages = ui.slotPages();
    const int lane = ui.part(), record = pages.recordAt();
    const Project& pj = ui.project();
    const Ground& g = ui.pattern();
    scenes::Tune t;
    t.barMs = 240000.0f / fmaxf((float)f.tp.bpm, 20.0f);
    const bool on = f.tp.playing && f.tp.gstep >= 0;
    if (on) t.at = f.tp.through(cap::kStepsPerBar);
    if (!pages.offHere() && !pages.rests(pages.place())) {
        const auto note = [&](int k) { return 128.0f * ui.slotLevel(lane, record, k); };
        t.heard = note(fx::lane::kTuneHeard);
        t.lead = note(fx::lane::kTuneLead);
        t.other[0] = note(fx::lane::kTuneOther);
        t.other[1] = note(fx::lane::kTuneOther2);
        t.to = scenes::nearest(note(fx::lane::kTuneTo));
        t.loud = (20.0f * log10f(ui.slotLevel(lane, record, fx::lane::kTuneLoud) + 1e-5f) + 36.0f) * (1.0f / 30.0f);
    }
    t.runs = f.tp.playing || t.heard > 0.0f;
    t.turned = f.turnMs < kLookMs && t.heard <= 0.0f;
    t.key = (uint8_t)pj.key;
    t.scale = (uint8_t)pj.scale;
    if (const Scale& s = kScales[pj.scale]; s.count) {
        t.own = 0;
        for (int i = 0; i < s.count; ++i) t.own |= 1u << (s.deg[i] + pj.key) % 12;
    }
    const uint32_t chord = chordBits(pj, g, on ? f.tp.shownStep : 0);
    const int may = t.runs ? (int)(4096.0f * ui.slotLevel(lane, record, fx::lane::kTuneMay)) : 0;
    t.may = may ? (uint32_t)may : v[kTunes] == kToChord ? chord : t.own;
    t.lane = v[kTunes] == kToLane;
    if (const int len = ui.lane().len; t.lane && ui.lane().under == SRC_STEPS && len) {
        const int bar = on ? f.tp.gstep / scenes::Tune::kSteps * scenes::Tune::kSteps : 0;
        int last = 0;
        for (int i = 0; i < scenes::Tune::kSteps; ++i) {   // a note holds until the next
            const int at = (bar + i) % len;
            if (const StepCore& s = stepAt(g, lane, at); stepOn(s))
                last = clampi(stepSounds(pj, g, lane, at, s, nullptr), 0, 127);
            t.next[i] = (uint8_t)last;
        }
    }
    for (int k = 0; k < 12; ++k) {
        int far[2];
        fx::lane::tuneOthers(v[kHarmony], k, chord, far);
        for (int i = 0; i < 2; ++i) t.far[k][i] = (int8_t)far[i];
    }
    t.pull = (float)v[fx::lane::WET] * 0.001f;
    t.slowMs = fx::lane::find(core::unit::LaneVoiceTune)->real(v, kSpeed).x;
    t.mouth = (float)v[kMouth] * 0.01f;
    t.level = (float)v[kLevel] * 0.001f;
    t.width = (float)v[kWidthOf] * 0.001f;
    const Since last = since(0x4f00u + (uint32_t)lane, f.nowMs, f.arrives);
    scenes::hillTown(cv, views::backdropOf(core::unit::HillTown + kCast), kPartHex[lane], last.opened, last.dtMs, t,
                     f.moves);
    // Under -50 dB no note is heard, so a singer who stays under -40 loses the ends of words. Only sung notes count: a
    // rest or a breath asks for nothing
    constexpr float kSoft = 0.01f, kAtFirst = 0.03f, kForgets = 0.0005f;   // 10 dB in 2.3 s of singing
    static float loudest;
    if (last.opened) loudest = kAtFirst;
    if (t.heard > 0.0f)
        loudest = fmaxf(ui.slotLevel(lane, record, fx::lane::kTuneLoud), loudest * (1.0f - kForgets * last.dtMs));
    if (loudest < kSoft && pj.sounds[lane].engine == core::unit::Live && !pj.hears && pj.lineGain < 15 &&
        !pages.choosing() && !pages.waitsFor(f.active))
        drawNeeds(cv, "GAIN", kPartHex[lane]);
}

void lake(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    drawLanePlace(cv, ui, f, SLOT_DELAY, v);
}
void fjord(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    drawLanePlace(cv, ui, f, SLOT_REVERB, v);
}
void reef(Canvas& cv, const Ui& ui, const UiFrameState& f, const int16_t* v) {
    drawLanePlace(cv, ui, f, SLOT_CHORUS, v);
}

struct EffectPlace {
    core::UnitId effect, still;
    void (*draw)(Canvas&, const Ui&, const UiFrameState&, const int16_t*);
};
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
    {core::unit::LaneShortwave, core::unit::Wireless, shortwaveSet},
    {core::unit::LaneVoiceTune, core::unit::HillTown, voiceTown},
};
const EffectPlace* placeOf(const Ui& ui) {
    const fx::lane::EffectDesc* const d = ui.slotPages().onShow();
    for (const EffectPlace& p : kPlaces)
        if (d && p.effect == d->id) return &p;
    return nullptr;
}

// In the order the sound goes, the one on show as `shown` says it. An empty place is dim, and so is an effect that
// rests.
void chain(Canvas& cv, const SlotPages& s, uint32_t acc, int y, const char* shown) {
    constexpr int kGap = 30, kLit = 7;
    Str<48> t;
    int w[cap::kLaneFx], all = kGap * (cap::kLaneFx - 1);
    const auto name = [&](int i) {
        const fx::lane::EffectDesc* const d = s.inPlace(i);
        return i == s.place() && shown ? shown : d ? d->name : "EMPTY";
    };
    for (int i = 0; i < cap::kLaneFx; ++i) all += w[i] = names::upperWidth(t, name(i));
    int x = kWidth / 2 - all / 2;
    cv.fill(x - names::kPadX, y - 3, all + 2 * names::kPadX, names::kLine + 2, names::kPaper, 190, 13);
    for (int i = 0; i < cap::kLaneFx; ++i) {
        const bool on = i == s.place();
        names::upperWidth(t, name(i));
        if (on) cv.fill(x - kLit, y - 1, w[i] + 2 * kLit, names::kLine - 3, acc, 255, 4);
        cv.text(F::kDisplay600_16, x, y, t.c_str(), on ? names::kPaper : names::kInk, Align::Left, 5, 0,
                on || (s.inPlace(i) && !s.rests(i)) ? 255 : 120);
        x += w[i] + kGap;
        if (i < cap::kLaneFx - 1)
            cv.text(F::kDisplay600_16,
                    x - kGap / 2 +
                        (on                       ? kLit / 2
                             : i + 1 == s.place() ? -kLit / 2
                                                  : 0),
                    y, ">", names::kInk, Align::Center, 0, 0, 150);
    }
}

}   // namespace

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
        // a song or a kit that lands meanwhile has another effect's values here
        if (const fx::lane::EffectDesc* const d = fx::lane::find(p->effect))
            for (int i = 0; i < d->nParams; ++i) v[i] = (int16_t)clampi(v[i], d->params[i].lo, d->params[i].hi);
        p->draw(cv, ui, f, v);
    } else drawEmpty(cv, ui, f);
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
        drawNeeds(cv, s.waitsFor(f.active), acc);
        return;
    }
    if (s.choosesPlace()) chain(cv, s, acc, kY, nullptr);
    else names::pick(cv, acc, s.choices(), [&](int i) { return s.choiceName(i); });
    if (s.desc() || s.darkFor()) names::level(cv, acc);
}

}   // namespace gfx::page
