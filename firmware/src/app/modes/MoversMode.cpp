#include "app/modes/MoversMode.h"

#include <math.h>
#include <string.h>

#include "app/FxParams.h"
#include "app/ListenFrom.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/WorldWord.h"
#include "app/modes/MixPages.h"
#include "app/modes/SlotPages.h"
#include "app/modes/SoundMode.h"
#include "core/Id.h"
#include "engines/ColourParams.h"
#include "engines/Points.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"
#include "worlds/Registry.h"

namespace app {

namespace {
static_assert(2 * cap::kMovers <= cap::kPageKnobs, "four DEPTH knobs over four RATE knobs");
const char* const kWaveNames[audio::kWaves] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "PLUCK", "RANDOM", "WANDER"};
const char* const kStartNames[audio::kWaveStarts] = {"WITH SONG", "EACH NOTE", "ONCE", "HOLD"};
const char* const kFollowNames[kMoverFollows] = {"SMOOTH", "PER HIT", "PER BAR"};

// TO's order: every sound's, then the engine's points, then its effects' (targetAt).
constexpr uint8_t kTargets[] = {MTGT_FILTER, MTGT_RESO, MTGT_PITCH, MTGT_PAN,  MTGT_LEVEL, MTGT_SEND_A,
                                MTGT_SEND_B, MTGT_LOW,  MTGT_MID,   MTGT_HIGH, MTGT_TILT,  MTGT_LOW_CUT,
                                MTGT_WIDTH,  MTGT_COMP, MTGT_PUMP,  0,         1,          2,
                                3,           4,         5};
constexpr int kTargetCount = sizeof kTargets;
static_assert(kTargetCount == kLaneTargets + cap::kListenPoints, "every target is on TO");
constexpr uint8_t kMixOrder[] = {MIX_FILTER, MIX_RESO, MIX_LOW, MIX_MID, MIX_HIGH, MIX_WIDTH, MIX_INTO, MIX_PUMP};
static_assert(sizeof kMixOrder == kMixTargets, "every one is on TO");
constexpr int kAllTargets = kTargetCount + cap::kLaneFx * kSlotReach;
constexpr uint8_t targetAt(int i) {
    return i < kTargetCount ? kTargets[i]
                            : slotTarget((i - kTargetCount) / kSlotReach, (i - kTargetCount) % kSlotReach);
}

// SOURCE: the waves, then app/ListenFrom.h's without OFF.
constexpr int kFroms = audio::kWaves + kListenFroms - 1;
constexpr uint8_t sourceAt(int k) {
    return k < audio::kWaves ? moverWave((audio::Wave)k) : listenSource(k - audio::kWaves + 1);
}
int sourcePlace(uint8_t source) { return isWave(source) ? source - MSRC_WAVE : audio::kWaves - 1 + listenFrom(source); }

// RATE in one travel: beats, then Hz from 0.1, doubling every six clicks.
struct Beat {
    int16_t ticks;
    const char* name;
};
constexpr Beat kBeats[] = {{3072, "8 BARS"}, {1536, "4 BARS"}, {768, "2 BARS"}, {384, "1 BAR"}, {192, "1/2"},
                           {144, "1/4."},    {96, "1/4"},      {72, "1/8."},    {64, "1/4T"},   {48, "1/8"},
                           {32, "1/8T"},     {24, "1/16"},     {16, "1/16T"},   {12, "1/32"}};
constexpr int kBeatCount = sizeof kBeats / sizeof kBeats[0], kHzSteps = 52, kRates = kBeatCount + kHzSteps;
constexpr float kFirstCentiHz = 10.0f, kStepsAnOctave = 6.0f;
static_assert(kBeats[0].ticks == kSlowestTicks && kBeats[kBeatCount - 1].ticks == kFastestTicks &&
                  kBeats[3].ticks == core::kTicksPerBar,
              "RATE's ends (app/Mover.h)");
int16_t rateAt(int k) {
    if (k < kBeatCount) return kBeats[k].ticks;
    const long c = lroundf(kFirstCentiHz * exp2f((float)(k - kBeatCount) / kStepsAnOctave));
    return (int16_t) - (c < kMostCentiHz ? c : kMostCentiHz);
}
int ratePlace(int16_t rate) {
    if (rate <= 0)
        return clampi(kBeatCount + (int)lroundf(kStepsAnOctave * log2f((float)(rate ? -rate : 100) / kFirstCentiHz)),
                      kBeatCount, kRates - 1);
    int k = 0;
    while (k < kBeatCount - 1 && 2 * rate < kBeats[k].ticks + kBeats[k + 1].ticks) ++k;
    return k;
}
// FADE: 4 ms to 10 s, in growing clicks.
constexpr int kFades = 50, kFadeStep = kMoverFade / (kFades * kFades);
int fadePlace(uint16_t ms) { return clampi((int)lroundf(sqrtf((float)ms / (float)kFadeStep)), 0, kFades); }

}   // namespace

// name: the pages' word, where it is not the table's
struct MixKnob {
    uint8_t view, index;
    const char* name;
};
static MixKnob mixKnob(uint8_t target) {
    static constexpr MixKnob k[] = {{FX_PUNCH, kPunchAmount, "FILTER"}, {FX_PUNCH, kPunchReso, nullptr},
                                    {FX_PUNCH, kPunchWidth, nullptr},   {FX_PUNCH, kPunchLow, nullptr},
                                    {FX_PUNCH, kPunchMid, nullptr},     {FX_PUNCH, kPunchHigh, nullptr},
                                    {FX_PUNCH, kPunchInto, "REVERB"},   {FX_COMP, kFxDuckDepth, "PUMP"}};
    static_assert(sizeof k / sizeof k[0] == kMixTargets, "a row each, in MixTarget's order");
    return k[target - MIX_FILTER];
}

static const core::ParamDef* slotDef(const Sound& sound, uint8_t target) {
    if (!isSlotTarget(target)) return nullptr;
    const fx::lane::Record& r = sound.slots.rec[slotRecord(target)];
    const fx::lane::EffectDesc* d = fx::lane::find(r.effect);
    if (!d) return nullptr;
    const int k = slotPoint(target), at = k ? d->points[k - 1].value : (int)fx::lane::WET;
    if (at >= d->nParams) return nullptr;
    return &d->params[at];
}

static bool bends(const Sound& sound) {
    const engines::EngineDesc* d = engines::find(sound.engine);
    return d ? (d->flags & engines::kBends) != 0 : sound.engine == core::unit::Sampler;
}

bool MoversMode::reaches(uint8_t target, bool ofMix) const {
    // REPEAT and TAPE are held at a place, not swept
    if (isMixTarget(target)) return target > MIX_RESO || p_.project().fx.punch[kPunchModel] == 0;
    if (ofMix) return false;
    const engines::ListenPoint* pt = engines::pointsOf(p_.sound().engine);
    if (target < cap::kListenPoints) return pt && pt[target].name;
    if (target == MTGT_PITCH) return bends(p_.sound());
    if (target >= MTGT_SLOT) return slotDef(p_.sound(), target) != nullptr;
    // the lane that pumps the others has no PUMP itself
    if (target == MTGT_PUMP && p_.curSound() == duckSource(p_.project())) return false;
    return target > MTGT_PITCH && target < kMoverTargetsEnd;
}

static void targetName(const Project& pj, const Sound& sound, uint8_t target, Text& out) {
    static const char* const kNames[] = {"PITCH", "FILTER", "LEVEL", "PAN"};
    const engines::ListenPoint* pt = engines::pointsOf(sound.engine);
    if (isMixTarget(target)) {
        const MixKnob k = mixKnob(target);
        out.add(k.name ? k.name : fxDef(k.view, k.index).name);
        return;
    }
    if (target < cap::kListenPoints) out.add(pt && pt[target].name ? pt[target].name : "-");
    else if (target == MTGT_PUMP) out.add("PUMP");
    else if (target == MTGT_RESO) out.add("RESO");
    else if (target >= MTGT_LOW_CUT && target <= MTGT_WIDTH)
        out.add(engines::colour::kParamDefs[engines::colour::LOW_CUT + target - MTGT_LOW_CUT].name);
    else if (target >= MTGT_LOW && target <= MTGT_COMP)
        out.add(engines::colour::kParamDefs[engines::colour::LOW + target - MTGT_LOW].name);
    else if (target >= MTGT_SEND_A && target < MTGT_LOW) {
        const int s = target - MTGT_SEND_A;
        out.add(fxDef(FX_SLOTS, s).list[clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1)]);
    } else if (target >= MTGT_PITCH && target < MTGT_SEND_A) out.add(kNames[target - MTGT_PITCH]);
    // FEEDBACK is too long for a knob
    else if (const core::ParamDef* def = slotDef(sound, target))
        out.add(fx::lane::find(sound.slots.rec[slotRecord(target)].effect)->name)
            .ch(' ')
            .add(strcmp(def->name, "FEEDBACK") ? def->name : "FDBK");
    else out.ch('-');
}

void MoversMode::targetName(uint8_t target, Text& out) const { app::targetName(p_.project(), p_.sound(), target, out); }

void MoversMode::targetRest(uint8_t target, Text& out) const {
    namespace colour = engines::colour;
    targetName(target, out);
    if (isMixTarget(target)) {
        const MixKnob k = mixKnob(target);
        out.ch(' ');
        const int v = fxValues(p_.project().fx, k.view, 0)[k.index];
        if (target == MIX_FILTER && !punchAmount(v)) out.add("OFF");
        else formatFx(out, fxDef(k.view, k.index), v);
        return;
    }
    const Sound& s = p_.sound();
    const engines::EngineDesc* d = engines::find(s.engine);
    const core::ParamDef* def = nullptr;
    int v = 0;
    if (s.engine == core::unit::Sampler && target < cap::kListenPoints) {
        out.ch(' ');
        formatParam(out, PG_SFLT, engines::kSamplerCutoff % kParamsPerPage, s.params[engines::kSamplerCutoff], nullptr);
        return;
    }
    if (target < cap::kListenPoints) {
        const int knob = d && d->listen[target].name ? d->listen[target].knob[0] : engines::kNoParam;
        if (knob != engines::kNoParam) {
            def = &d->params[knob];
            v = s.params[knob];
        }
    } else if (target >= MTGT_SLOT) {
        if ((def = slotDef(p_.sound(), target)) == nullptr) return;
        const fx::lane::Record& r = s.slots.rec[slotRecord(target)];
        const fx::lane::EffectDesc& e = *fx::lane::find(r.effect);
        out.ch(' ');
        SlotPages::formatValue(out, e, r.v, (int)(def - e.params));
        return;
    } else if (target != MTGT_PITCH && target < kMoverTargetsEnd) {
        // a send slot's knob keeps its first effect's id
        static constexpr uint8_t kKnob[] = {
            colour::FILTER, colour::LEVEL, colour::PAN,  colour::DELAY,   colour::REVERB, colour::LOW,   colour::MID,
            colour::HIGH,   colour::COMP,  colour::DUCK, colour::LOW_CUT, colour::TILT,   colour::WIDTH, colour::RESO};
        def = &colour::kParamDefs[kKnob[target - MTGT_FILTER]];
        v = s.colour[kKnob[target - MTGT_FILTER]];
    }
    if (def) {
        out.ch(' ');
        formatDisplay(out, *def, v);
    }
}

// `sound` null: the whole mix's
static Mover readied(const Sound* sound, int i) {
    using audio::Wave;
    Mover m{};
    m.rate = core::kTicksPerBar;
    m.source = moverWave(Wave::Sine);
    m.target = MTGT_FILTER;
    // a slow filter sweep, the width, a World on the treble, and ENERGY sending more echo into the reverb
    if (!sound) {
        static constexpr uint8_t kTo[cap::kMovers] = {MIX_FILTER, MIX_WIDTH, MIX_HIGH, MIX_INTO};
        m.target = kTo[i];
        m.rate = (int16_t)(core::kTicksPerBar * (i ? 2 : 4));
        if (i == 2) m.source = moverWorld(0, 0);
        else if (i == 3) m.source = MSRC_ZERO + 2;   // ENERGY (app/ListenFrom.h)
        return m;
    }
    if (i == 1) {   // a vibrato on each note; a tremolo if the sound can't bend
        m.target = bends(*sound) ? MTGT_PITCH : MTGT_LEVEL;
        m.rate = rateAt(ratePlace(-550));   // 5.5 Hz
        m.start = (uint8_t)audio::WaveStart::EachNote;
        m.fade = 256;   // ms
    } else if (i == 2) {
        m.source = moverWorld(0, 0);
        m.target = MTGT_PAN;
    } else if (i == 3) {
        m.source = MSRC_VEL;
        m.target = MTGT_SEND_B;
        m.follow = MFOL_PER_HIT;
    }
    return m;
}

Mover MoversMode::readied(int i) const { return app::readied(mix_ ? nullptr : &p_.sound(), i); }

void depthLabel(const Project& pj, int lane, int i, Text& out) {
    const bool mix = lane >= kMixLane;
    const Sound& sound = pj.sounds[mix ? 0 : lane];
    const Mover& m = (mix ? pj.mixMovers : sound.movers)[i];
    const uint8_t target = m.source == MSRC_OFF ? readied(mix ? nullptr : &sound, i).target : m.target;
    if (target < MTGT_SLOT || mix) out.add("TO ");   // an effect and its knob fill the label
    targetName(pj, sound, target, out);
}

Mover MoversMode::mover(int i) const {
    const Mover& m = all(lane())[i];
    return m.source == MSRC_OFF ? readied(i) : m;
}

float MoversMode::cycleMs(int bpm) const {
    const Mover m = mover(pick_);
    if (isWave(m.source) && m.rate < 0) return 100000.0f / (float)-m.rate;   // hundredths of a Hz
    const int ticks = (isWave(m.source) || fromLane(m.source) >= 0) && m.rate > 0
        ? m.rate
        : (int)(m.follow == MFOL_PER_HIT       ? core::kTicksPerBeat
                    : m.follow == MFOL_PER_BAR ? core::kTicksPerBar
                                               : 2 * core::kTicksPerBar);
    return (float)ticks * 60000.0f / (float)((int)core::kTicksPerBeat * (bpm > 0 ? bpm : 120));   // 120: no tempo yet
}

float MoversMode::shape(int i) const {
    const Mover m = all(lane())[i];
    if (m.source == MSRC_OFF || !m.depth || !reaches(m.target)) return 0.0f;
    const float v = p_.status().moverNow(lane(), i).out, d = fabsf((float)m.depth) * 0.001f;
    return m.target == MTGT_PITCH ? v / d : v;   // PITCH takes the square of its DEPTH (audio/Movers.h reach)
}

void MoversMode::bindings(Bind b[8]) const {
    if (face_ == ALL) {
        for (int i = 0; i < cap::kMovers; ++i) {
            setBind(b, i, p_.ps.knobKey ? To : Depth, i);
            setBind(b, cap::kMovers + i, p_.ps.knobKey ? Source : Rate, i);
        }
        return;
    }
    static constexpr int16_t kOne[] = {To, Depth, Rate, Source, Skew, Phase, Fade, Start};
    for (int i = 0; i < 2 * cap::kMovers; ++i) setBind(b, i, kOne[i], pick_);
}

bool MoversMode::span(const Bind& b, const Mover& m, int& v, int& lo, int& hi) const {
    const bool wave = isWave(m.source);
    lo = 0;
    switch (b.id) {
        case Depth:
            v = m.depth;
            lo = -kMoverDepth;
            hi = kMoverDepth;
            return reaches(m.target);
        case Rate:
            if (wave) {
                v = ratePlace(m.rate);
                hi = kRates - 1;
            } else if (fromLane(m.source) >= 0) {
                hi = kBeatCount - 1;
                v = clampi(ratePlace(m.rate), 0, hi);
            } else {
                v = moverFollow(m.follow, follows(m.target));
                hi = kMoverFollows - 1;
            }
            return true;
        case To:   // stops at the last one the lane has
            if (mix_) {
                hi = kMixTargets - 1;
                for (v = hi; v && kMixOrder[v] != m.target; --v) {}
                return true;
            }
            for (hi = kAllTargets - 1; hi >= kTargetCount && !reaches(targetAt(hi)); --hi) {}
            for (v = 0; v < hi && targetAt(v) != m.target; ++v) {}
            return true;
        case Source:
            v = sourcePlace(m.source);
            hi = kFroms - 1;
            return true;
        case Skew:
            v = m.skew;
            hi = kMoverDepth;
            if (m.source != moverWave(audio::Wave::Random)) lo = -kMoverDepth;
            else if (v < 0) v = 0;
            return wave;
        case Phase:
            v = m.phase;
            hi = kMoverPhase - kDetent;
            return wave;
        case Fade:
            v = fadePlace(m.fade);
            hi = kFades;
            return true;
        case Start:
            v = m.start < audio::kWaveStarts ? m.start : 0;
            hi = audio::kWaveStarts - 1;
            return wave && !mix_;
        default: return false;
    }
}

bool MoversMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    return span(b, mover(b.arg), value, lo, hi);
}

float MoversMode::bar(const Bind& b) const {
    int v, lo, hi;
    return place(b, v, lo, hi) ? (float)(v - lo) / (float)(hi - lo) : -1.0f;
}

float MoversMode::live(const Bind& b) const {
    return b.id == Depth && all(lane())[b.arg].depth ? 0.5f + 0.5f * shape(b.arg) : -1.0f;
}

void MoversMode::depthText(const Mover& m, Text& out) const {
    if (!m.depth) {
        out.add("OFF");
        return;
    }
    if (m.depth > 0) out.ch('+');
    if (m.target != MTGT_PITCH) {
        out.num(m.depth / kDetent).ch('%');
        return;
    }
    const float ct = (float)m.depth * fabsf((float)m.depth) * 0.0012f;
    if (fabsf(ct) < 100.0f) out.fixed(ct, fabsf(ct) < 10.0f ? 1 : 0).add(" ct");
    else out.fixed(ct * 0.01f, 1).add(" st");
}

bool MoversMode::describe(const Bind& b, int, Cell& c) const {
    if (b.id < Depth || b.id > Start) return false;
    const Mover m = mover(b.arg);
    const bool wave = isWave(m.source);
    c.bar = bar(b);
    if (mix_) c.col = MixPages::kEverything;
    c.middle = b.id == Depth || (b.id == Skew && m.source != moverWave(audio::Wave::Random));
    if (c.bar < 0.0f) {
        c.dis = true;
        c.why = b.id == Depth       ? mix_ ? Toast::ModelNotFilter : Toast::SoundLacksIt
            : b.id == Start && wave ? Toast::MixHasNoHits
                                    : Toast::OnlyAWave;
    }
    switch (b.id) {
        case Depth:
            if (face_ == ALL) {
                Text to;
                depthLabel(p_.project(), lane(), b.arg, to);
                c.label.add(to.c_str());
            } else c.label.add("DEPTH");
            if (c.dis) c.value.ch('-');
            else depthText(m, c.value);
            break;
        case Rate:
            if (fromLane(m.source) >= 0) {
                c.label.add("FALL");
                if (face_ == ALL) {
                    Text from;
                    sourceName(m.source, from);
                    c.tag.add(from.c_str());
                }
                c.value.add(kBeats[clampi(ratePlace(m.rate), 0, kBeatCount - 1)].name);
                break;
            }
            if (!wave) {
                int v, lo, hi;
                span(b, m, v, lo, hi);
                c.label.add("FOLLOW");
                if (face_ == ALL) {   // SOURCE names the reading
                    const int slot = moverSlot(m.source);
                    if (slot >= 0) c.tag.add(worldWord(p_.pattern(), slot).c_str());
                    else {
                        Text from;
                        sourceName(m.source, from);
                        c.tag.add(from.c_str());
                    }
                }
                c.value.add(kFollowNames[clampi(v, 0, kMoverFollows - 1)]);
                break;
            }
            c.label.add("RATE");
            if (face_ == ALL) c.tag.add(kWaveNames[m.source - MSRC_WAVE]);
            if (m.rate > 0) c.value.add(kBeats[ratePlace(m.rate)].name);
            else {
                const float hz = m.rate ? (float)-m.rate * 0.01f : 1.0f;
                c.value.fixed(hz, hz < 1.0f ? 2 : 1).add(" Hz");
            }
            break;
        case To:
            c.label.add("TO");
            targetName(m.target, c.value);
            break;
        case Source:
            c.label.add("SOURCE");
            sourceName(m.source, c.value);
            break;
        case Skew: {
            const bool square = m.source == moverWave(audio::Wave::Square),
                       random = m.source == moverWave(audio::Wave::Random);
            c.label.add(square ? "WIDTH" : random ? "SMOOTH" : "SKEW");
            if (c.dis) c.value.ch('-');
            else if (square) c.value.num(clampi(50 + m.skew / 20, 2, 98)).ch('%');   // audio/MoverWave.h kEdge
            else {
                if (m.skew > 0 && !random) c.value.ch('+');
                c.value.num((random && m.skew < 0 ? 0 : m.skew) / kDetent).ch('%');
            }
            break;
        }
        case Phase:
            c.label.add("PHASE");
            if (c.dis) c.value.ch('-');
            else c.value.num(m.phase / kDetent).ch('%');
            break;
        case Fade:
            c.label.add(wave ? "FADE" : "GLIDE");
            if (!m.fade) c.value.add("OFF");
            else if (m.fade < 1000) c.value.num(m.fade).add(" ms");
            else c.value.fixed((float)m.fade * 0.001f, 1).add(" s");
            // a wave with the song has no beginning to fade from
            if (wave && m.start != (uint8_t)audio::WaveStart::EachNote && m.start != (uint8_t)audio::WaveStart::Once) {
                c.dis = true;
                c.why = mix_ ? Toast::MixHasNoHits : Toast::FadeNeedsNote;
            }
            if (!wave && !glides(m)) {
                c.dis = true;
                c.why = Toast::GlideNeedsSmooth;
            }
            break;
        default:
            c.label.add("START");
            c.value.add(!wave ? "-" : kStartNames[mix_ ? 0 : m.start < audio::kWaveStarts ? m.start : 0]);
            break;
    }
    return true;
}

void MoversMode::sourceName(uint8_t source, Text& out) const {
    if (isWave(source)) {
        out.add(kWaveNames[source - MSRC_WAVE]);
        return;
    }
    if (const int lane = fromLane(source); lane >= 0) {
        out.add(source < MSRC_LOUD ? "LANE " : "LOUD ").num(lane + 1);
        return;
    }
    static constexpr const char* kHand[] = {"VEL", "VALUE", "WHEEL", "TOUCH"};
    if (source >= MSRC_VEL && source <= MSRC_TOUCH) {
        out.add(kHand[source - MSRC_VEL]);
        return;
    }
    const int slot = moverSlot(source), index = slot >= 0 ? (source - MSRC_WORLD) % kReadingsRoom : source - MSRC_ZERO;
    if (index < 0 || index >= cap::kReadings) {
        out.ch('-');
        return;
    }
    const worlds::WorldDesc* w = worlds::find(slot < 0 ? core::unit::Transport : p_.pattern().worlds[slot].type);
    if (slot >= 0 && w && manyWorlds(p_.pattern())) out.add(worldWord(p_.pattern(), slot).c_str()).ch(' ');
    if (w && w->readingName[index]) out.add(w->readingName[index]);
    else if (w) out.num(index + 1);
    else out.add("WORLD");
}

int MoversMode::aim(uint8_t target, int d) {
    mix_ = isMixTarget(target);
    Mover* const all = this->all(lane());
    const auto rests = [&](int i) { return all[i].source == MSRC_OFF || !all[i].depth; };
    int at = -1;
    for (int i = 0; i < cap::kMovers && at < 0; ++i)
        if (!rests(i) && all[i].target == target) at = i;
    for (int i = 0; i < cap::kMovers && at < 0; ++i)
        if (rests(i) && mover(i).target == target) at = i;
    for (int i = 0; i < cap::kMovers && at < 0; ++i)
        if (rests(i)) {
            at = i;
            all[i] = target == MTGT_PITCH && reaches(target) ? readied(1) : readied(0);
            all[i].target = target;
        }
    if (at >= 0) apply(Bind::of(Depth, at), d);
    return at;
}

int MoversMode::lane() const { return mix_ ? kMixLane : p_.curSound(); }
Mover* MoversMode::all(int lane) const {
    return lane == kMixLane ? p_.project().mixMovers : p_.project().sounds[lane].movers;
}

uint8_t MoversMode::follows(uint8_t target) const {
    if (isMixTarget(target)) return engines::kSmooth | engines::kPerBar;   // the mix has no hit of its own
    // null: another song has landed
    const auto* const at = target < cap::kListenPoints ? engines::pointsOf(p_.sound().engine) : nullptr;
    return at ? at[target].modes : (uint8_t)((1u << kMoverFollows) - 1);
}

void MoversMode::setFace(int f) {
    if (f != face_ && p_.ps.mode == Mode::Movers) p_.uncovers(f > face_ ? 1 : -1);
    face_ = (uint8_t)f;
}

bool MoversMode::glides(const Mover& m) const {
    return moverFollow(fromLane(m.source) >= 0 ? (int)MFOL_SMOOTH : m.follow, follows(m.target)) == MFOL_SMOOTH;
}

const void* MoversMode::value(const Bind& b) const { return b.id == Depth ? &all(lane())[b.arg].depth : nullptr; }

void MoversMode::wake(const Bind& b) {
    Mover* const m = all(lane());
    if (b.id != Depth || m[b.arg].source != MSRC_OFF) return;
    m[b.arg] = readied(b.arg);
    woken_[lane()] |= (uint8_t)(1u << b.arg);
}

void MoversMode::sleep() {
    for (int l = 0; l <= kMixLane; ++l) {
        for (uint32_t w = woken_[l]; w; w &= w - 1) {
            Mover& m = all(l)[__builtin_ctz(w)];
            if (!m.depth) m = Mover{};
        }
        woken_[l] = 0;
    }
}

bool MoversMode::apply(const Bind& b, int d) {
    if (b.id < Depth || b.id > Start) return false;
    Mover m = mover(b.arg);
    int v, lo, hi;
    if (!d || !span(b, m, v, lo, hi)) return true;
    pick_ = b.arg;
    reaching_ = b.id == Depth ? b.arg : -1;
    const int was = v;
    v = clampi(v + d * (b.id == Depth || b.id == Skew || b.id == Phase ? kDetent : 1), lo, hi);
    switch (b.id) {
        case Depth: m.depth = (int16_t)v; break;
        case Rate:
            if (isWave(m.source) || fromLane(m.source) >= 0) m.rate = rateAt(v);
            else {
                const uint8_t modes = follows(m.target);
                while (v != was && !(modes >> v & 1)) {
                    const int next = v + (d > 0 ? 1 : -1);
                    v = next < lo || next > hi ? was : next;
                }
                m.follow = (uint8_t)v;
            }
            break;
        case To: {
            const auto to = [&](int i) { return mix_ ? kMixOrder[i] : targetAt(i); };
            while (v != was && !reaches(to(v))) {
                const int next = v + (d > 0 ? 1 : -1);
                v = next < lo || next > hi ? was : next;
            }
            m.target = to(v);
            break;
        }
        case Source: {
            const bool waved = isWave(m.source);
            // skip what only a lane's hit or a keyboard gives
            while (mix_ && !ofMix(sourceAt(v))) v += d > 0 ? 1 : -1;
            m.source = sourceAt(v);
            if (!m.rate || (m.rate < 0 && fromLane(m.source) >= 0)) m.rate = core::kTicksPerBar;
            if (waved && !isWave(m.source)) m.fade = 0;   // a vibrato's slow start is not a reading's GLIDE
            break;
        }
        case Skew: m.skew = (int16_t)v; break;
        case Phase: m.phase = (uint16_t)v; break;
        case Fade: m.fade = (uint16_t)(v * v * kFadeStep); break;
        default: m.start = (uint8_t)v; break;
    }
    if (b.id != Depth) woken_[lane()] &= (uint8_t) ~(1u << b.arg);   // set by hand: it stays
    // the audio interrupt may see half of it for one block, which is safe: every change of these glides
    all(lane())[b.arg] = m;
    return true;
}

}   // namespace app
