#include "core/capacity/Voices.h"
#include "app/FxParams.h"
#include "core/Cold.h"
#include "fx/FxSection.h"

#include <math.h>

#include <string.h>

namespace fx {

static_assert(FxPunch::MODELS == app::kPunchModels, "PUNCH's MODEL list names every model");

static constexpr float kStill[app::kMixTargets] = {};   // what the mix's movers add when there are none
static float duckDepth(const app::FxSettings& fx) { return (float)app::fxReal(app::fxDef(app::FX_COMP, app::kFxDuckDepth), fx.comp[app::kFxDuckDepth]) / 100.0f; }
static const float kSilent = 1e-6f;   // what counts as nothing coming in: -120 dBFS

using namespace app;

void FxSection::init(float sr) {
    sr_ = sr;
    delay_.prepare(sr);
    reverb_.prepare(sr);
    chorus_.prepare(sr);
    duck_.prepare(sr);
    punch_.prepare(sr);
    tone_.prepare(sr);
    into_.setTime(20.0f, sr);
    into_.snap(0.0f);
    comp_.prepare(sr);
    if (!rack_) rack_ = new lane::LaneRack;
    stripLaw_.prepare(sr);
    for (lane::LaneStrip& s : rack_->strip) s.corners(stripLaw_, (int)FxTone::kLowHz, (int)FxTone::kHighHz);   // (a mover may wake one no song has set)
    if (!scope_) scope_ = new lane::LaneScope;
    scope_->init(sr);
    if (laneLinesN_ < 0) {
        ownLines_ = new uint32_t[(size_t)cap::kLaneFxRunning * (cap::kFxLineBytes / sizeof(uint32_t))];
        setLaneLines(ownLines_, cap::kLaneFxRunning);
    }
    for (int a = 0; a < cap::kAmpSlots; ++a) { amp_[a].prepare(sr); partOf_[a] = lastOf_[a] = -1; }
    rack_->setAmps(amp_, partOf_, cap::kAmpSlots);
    rack_->init(sr, laneLines_, laneLinesN_);
    ampWaiting_ = false;
    for (int p = 0; p < kSounds; ++p) {
        slotOf_[p] = -1;
        for (int e = 0; e < EFFECTS; ++e) {
            send_[p][e].setTime(6.0f, sr);
            send_[p][e].snap(0.0f);
        }
    }
    for (int e = 0; e < EFFECTS; ++e) { sleeping_[e] = true; quiet_[e] = 0; peak_[e] = 0.0f; byp_[e].setTime(1.5f, sr); byp_[e].snap(1.0f); }
    width_.setTime(20.0f, sr); width_.snap(1.0f);
    inited_ = true;
    haveApplied_ = false;
}

void FxSection::setDegrade(uint16_t fxMask, const uint16_t ampMask[kSounds]) {
    if (compOut_) fxMask |= cost::bit(cost::Action::CompOff);
    if (fxMask != degFx_) { degFx_ = fxMask; degDirty_ = true; }
    for (int p = 0; p < kSounds; ++p) if (ampMask[p] != degAmp_[p]) { degAmp_[p] = ampMask[p]; degDirty_ = true; }
}

DBOY_COLD bool FxSection::apply(const FxSettings& fx, int bpm, uint32_t made) {
    if (!inited_) return false;
    const bool known = made && made == made_;
    made_ = made;
    if (haveApplied_ && !degDirty_ && bpm == bpm_ && (known || memcmp(&applied_, &fx, sizeof(fx)) == 0)) {
        if (ampWaiting_) bindAmps();   // a part waits for an amp slot: one may have freed since (its amp faded out)
        return false;
    }
    degDirty_ = false;
    // each slot's MODEL and CHARACTER (X10), set only when the stored value moves (after the shared knobs, which CHARACTER's voicing reads):
    // the engine fades and clears on a model change, and the browser's A/B (setDelayModel...) holds until the project's own value changes
    const bool dModel = !haveApplied_ || fx.delay[kFxModel] != applied_.delay[kFxModel];
    const bool dChar = dModel || fx.delay[kFxCharacter] != applied_.delay[kFxCharacter];
    const bool rModel = !haveApplied_ || fx.reverb[kFxModel] != applied_.reverb[kFxModel];
    const bool rChar = rModel || fx.reverb[kFxCharacter] != applied_.reverb[kFxCharacter];
    // the slots (setup): before the sends are pushed; a slot's old effect stops hearing it and rings out
    if (!haveApplied_ || fx.slots[0] != applied_.slots[0] || fx.slots[1] != applied_.slots[1]) {
        for (int s = 0; s < cap::kSendSlots; ++s) {
            const int e = fx.slots[s];
            if (e >= 0 && e < EFFECTS && slotEff_[s] != e) {
                for (int o = 0; o < cap::kSendSlots; ++o) if (slotEff_[o] == e) slotEff_[o] = slotEff_[s];
                slotEff_[s] = (int8_t)e;
            }
        }
    }
    // PUNCH: its MODEL is setup (a change starts it clean), AMOUNT and RESO the knobs
    punch_.setModel(fx.punch[kPunchModel]);
    layMix(fx, 0, kStill);
    tone_.corners(toneHz(kPunchLowFreq, fx.punch[kPunchLowFreq]), toneHz(kPunchHighFreq, fx.punch[kPunchHighFreq]));
    const auto share = [&](int i) { return (float)fx.punch[i] * (1.0f / 127.0f); };
    grit_.set((int)(share(kPunchDrive) * 1000.0f + 0.5f), (int)(share(kPunchBits) * 1000.0f + 0.5f), (int)(share(kPunchRate) * 1000.0f + 0.5f), share(kPunchGritMix));
    const auto low = [&](LowCut& c, int i) { c.set(lowHz(i, fx.punch[i]), sr_); };
    low(cut_, kPunchLowCut);
    low(mono_, kPunchMonoLow);
    low(keep_, kPunchKeepLow);
    applied_ = fx;
    bpm_ = bpm;
    rack_->setSong({(float)bpm, rack_->song().key, rack_->song().scale});
    punch_.setBpm(bpm);   // REPEAT's slices
    haveApplied_ = true;
    auto R = [&](int view, const int16_t* v, int i) { return (float)fxReal(fxDef(view, i), v[i]); };
    pushSends(fx);
    const int16_t* d = fx.delay;
    delay_.set((float)delayMs(d[0], d[1], bpm), R(FX_DELAY, d, 2) / 100.0f, R(FX_DELAY, d, 3), R(FX_DELAY, d, 4) / 100.0f, R(FX_DELAY, d, 5) / 100.0f,
               R(FX_DELAY, d, 6), R(FX_DELAY, d, 7) / 100.0f);
    const int16_t* r = fx.reverb;
    reverb_.set(R(FX_REVERB, r, 0) / 100.0f, R(FX_REVERB, r, 1), R(FX_REVERB, r, 2), R(FX_REVERB, r, 3), R(FX_REVERB, r, 4) / 100.0f,
                R(FX_REVERB, r, 5) / 100.0f, R(FX_REVERB, r, 6), R(FX_REVERB, r, 7) / 100.0f * kReverbTrim);
    const int dm = fx.delay[kFxModel] < 0 ? 0 : fx.delay[kFxModel] >= kDelayModelCount ? kDelayModelCount - 1 : fx.delay[kFxModel];
    const int rm = fx.reverb[kFxModel] < 0 ? 0 : fx.reverb[kFxModel] >= kReverbModelCount ? kReverbModelCount - 1 : fx.reverb[kFxModel];
    if (dModel) delay_.setModel(dm);
    if (dChar) delay_.setCharacter(fxCharacter01(FX_DELAY, dm, fx.delay[kFxCharacter]));
    if (rModel) reverb_.setModel(rm);
    if (rChar) reverb_.setCharacter(fxCharacter01(FX_REVERB, rm, fx.reverb[kFxCharacter]));
    const int16_t* c = fx.chorus;
    chorus_.set(R(FX_CHORUS, c, 0), R(FX_CHORUS, c, 1) / 100.0f, R(FX_CHORUS, c, 2), R(FX_CHORUS, c, 3) / 100.0f, R(FX_CHORUS, c, 4) / 100.0f,
                R(FX_CHORUS, c, 5), R(FX_CHORUS, c, 6), R(FX_CHORUS, c, 7) / 100.0f);
    const int16_t* k = fx.comp;
    // the ladder's bypass: bits are cost::Action
    const auto off = [](uint16_t mask, cost::Action a) { return (mask & cost::bit(a)) != 0; };
    byp_[DELAY].set(off(degFx_, cost::Action::DelayOff) ? 0.0f : 1.0f);
    byp_[REVERB].set(off(degFx_, cost::Action::ReverbOff) ? 0.0f : 1.0f);
    byp_[CHORUS].set(off(degFx_, cost::Action::ChorusOff) ? 0.0f : 1.0f);
    comp_.set(k[0] != 0 && !off(degFx_, cost::Action::CompOff), R(FX_COMP, k, 1), (float)compRatio(k[2]), R(FX_COMP, k, 3), R(FX_COMP, k, 4), R(FX_COMP, k, 5), R(FX_COMP, k, 6) / 100.0f,
              R(FX_COMP, k, 7), compMost(k[kFxMost]));
    duck_.set(R(FX_COMP, k, kFxDuckRelease), duckDepth(fx), R(FX_COMP, k, kFxFollow) / 100.0f);
    duck_.shape(R(FX_COMP, k, kFxDuckAttack), R(FX_COMP, k, kFxDuckHold));
    tails_ = R(FX_COMP, k, kFxDuckTails) / 100.0f;
    for (int p = 0; p < kSounds; ++p) {
        const int16_t* a = fx.amp[p];
        AmpSettings& st = ampSet_[p];
        st.model = a[0];
        st.lite = false;
        wantsAmp_[p] = a[0] != 0;   // the project's amp, before the ladder: a part whose amp the governor bypassed keeps its slot
        if (off(degAmp_[p], cost::Action::AmpOff) || ((insertOff_ >> p) & 1u)) st.model = 0;   // or MIDI switched the insert off
        else if (off(degAmp_[p], cost::Action::AmpLite)) st.lite = true;                    // AmpLite: the same model in the short chain
        st.drive = R(FX_AMP, a, 1) / 100.0f;
        st.bassDb = R(FX_AMP, a, 2);
        st.midDb = R(FX_AMP, a, 3);
        st.trebleDb = R(FX_AMP, a, 4);
        st.presence = R(FX_AMP, a, 5) / 100.0f;
        st.cab = a[6];
        st.levelDb = R(FX_AMP, a, 7);
    }
    bindAmps();
    return true;
}

DBOY_COLD void FxSection::bindAmps() {
    // a slot whose part has its amp off goes back once that amp has faded out (it keeps the part until then: the fade plays through it)
    ampWaiting_ = false;
    for (int k = 0; k < cap::kAmpSlots; ++k) {
        const int p = partOf_[k];
        if (p < 0 || wantsAmp_[p]) continue;
        if (amp_[k].running()) ampWaiting_ = true;   // still fading: look again, a lane's AMP may want it
        else { slotOf_[p] = -1; partOf_[k] = -1; }
    }
    for (int p = 0; p < kSounds; ++p) {   // the lowest parts first
        if (!wantsAmp_[p] || slotOf_[p] >= 0) continue;
        int k = 0;
        while (k < cap::kAmpSlots && partOf_[k] != lane::LaneFxPool::kFreeAmp) ++k;
        if (k == cap::kAmpSlots) { ampWaiting_ = true; continue; }   // no slot free: this part plays dry until one frees
        if (lastOf_[k] != p) amp_[k].reset();   // another part's tail state must not colour this one
        partOf_[k] = (int8_t)p;
        lastOf_[k] = (int8_t)p;
        slotOf_[p] = (int8_t)k;
    }
    for (int k = 0; k < cap::kAmpSlots; ++k) if (partOf_[k] >= 0) amp_[k].set(ampSet_[partOf_[k]]);
}

uint8_t FxSection::ampHeld() const {
    uint8_t m = 0;
    for (int k = 0; k < cap::kAmpSlots; ++k) if (partOf_[k] >= 0) m |= (uint8_t)(1u << partOf_[k]);
    return m;
}

float FxSection::asleepUnits() const {
    constexpr float kCost[EFFECTS] = {cost::kCostDelay, cost::kCostReverb, cost::kCostChorus};
    float u = rack_->asleepCost();
    for (int k = 0; k < cap::kAmpSlots; ++k)
        if (partOf_[k] >= 0 && amp_[k].running() && amp_[k].resting()) u += cost::ampCost(ampSet_[partOf_[k]].model, ampSet_[partOf_[k]].lite);
    for (int e = 0; e < EFFECTS; ++e) {
        if (!sleeping_[e] || byp_[e].tgt < 0.5f) continue;
        bool fed = false;
        for (uint32_t t = open_[e]; t && !fed; t &= t - 1) fed = send_[__builtin_ctz(t)][e].tgt > 0.0f;
        if (e == REVERB && into_.tgt > 0.0f) for (uint32_t t = open_[DELAY]; t && !fed; t &= t - 1) fed = send_[__builtin_ctz(t)][DELAY].tgt > 0.0f;
        if (fed) u += kCost[e];
    }
    return u;
}

bool FxSection::active() const {
    if (!inited_ || !haveApplied_) return false;
    if (rack_->active() || strips_) return true;
    for (int k = 0; k < cap::kAmpSlots; ++k) if (partOf_[k] >= 0 && amp_[k].running()) return true;
    for (int e = 0; e < EFFECTS; ++e) {
        if (byp_[e].tgt < 0.5f && byp_[e].cur < 1e-3f) continue;
        if (!sleeping_[e]) return true;
        for (uint32_t t = open_[e]; t; t &= t - 1) if (send_[__builtin_ctz(t)][e].tgt > 0.0f) return true;   // asleep with a send up: the section has to see the signal that wakes it
    }
    // PUNCH: filtering or looping; REPEAT in the slot records the mix all the time (it grabs what just played)
    if (punch_.running() || punch_.model() == FxPunch::REPEAT) return true;
    if (!(width_.held() && width_.cur == 1.0f) || width_.tgt != 1.0f) return true;   // the master WIDTH off its centre (or gliding home)
    if (ducking() || unheard()) return true;
    return tone_.running() || comp_.running() || grit_.running() || cut_.running() || mono_.running();
}

// DUCK runs while a lane listens to it and it has a depth, or is still letting go of the last hit. (Between two hits too: a dry song that
// went in and out of the section on every kick would change its lanes' gain path each time.)
bool FxSection::ducking() const {
    if (duck_.depth() <= 0.0f && duck_.atRest()) return false;
    if (tails_ > 0.0f) return true;
    for (int p = 0; p < kSounds; ++p) if (duckAmt_[p] > 0.0f) return true;
    return false;
}

void FxSection::process(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding, float* outL, float* outR, int n) {
    for (int off = 0; off < n; off += kChunk) {
        const int m = n - off < kChunk ? n - off : kChunk;
        float* pl[kSounds];
        float* pr[kSounds];
        for (int p = 0; p < kSounds; ++p) { pl[p] = partL[p] + off; pr[p] = partR[p] + off; }
        block(pl, pr, gain, sounding, outL + off, outR + off, m, off);
    }
    duck_.endCall();
    rack_->hear(sounding);
}

// A send from its knob, 0..127, and what moves it
static float sendNow(int16_t knob, float by) { return lean::fclamp((float)knob / 127.0f + by, 0.0f, 1.0f); }

void FxSection::pushSends(const FxSettings& fx) {
    for (int e = 0; e < EFFECTS; ++e) {
        int col = -1;
        uint32_t thrown = 0;
        for (int s = 0; s < cap::kSendSlots; ++s) if (slotEff_[s] == e && !((slotOff_ >> s) & 1u)) { col = s; thrown = throw_[s]; }   // (a slot off: no column)
        for (int p = 0; p < kSounds; ++p) aim(p, e, (thrown >> p) & 1u ? 1.0f : col < 0 ? 0.0f : sendNow(fx.send[p][col], moved_[p][col]));
    }
}

void FxSection::moveSend(int part, int slot, float by) {
    if (moved_[part][slot] == by) return;
    moved_[part][slot] = by;
    if (haveApplied_ && slotOn(slot) && !thrown(part, slot)) aim(part, slotEff_[slot], sendNow(applied_.send[part][slot], by));
}

void FxSection::setSlot(int slot, int eff) {
    if (slot < 0 || slot >= cap::kSendSlots || eff < 0 || eff >= EFFECTS || slotEff_[slot] == eff) return;
    for (int s = 0; s < cap::kSendSlots; ++s) if (slotEff_[s] == eff) slotEff_[s] = slotEff_[slot];   // the other slot held it: they swap
    slotEff_[slot] = (int8_t)eff;
    if (haveApplied_) pushSends(applied_);   // (the sends glide to their new effects; a slot's old effect rings out)
}

void FxSection::setThrow(int part, int slot, bool on) {
    if (part < 0 || part >= kSounds || slot < 0 || slot >= cap::kSendSlots) return;
    const uint32_t bit = 1u << part, was = throw_[slot];
    throw_[slot] = on ? was | bit : was & ~bit;
    if (throw_[slot] != was && haveApplied_) pushSends(applied_);
}

void FxSection::setSlotOn(int slot, bool on) {
    if (slot < 0 || slot >= cap::kSendSlots) return;
    const uint32_t was = slotOff_;
    slotOff_ = on ? was & ~(1u << slot) : was | (1u << slot);
    if (slotOff_ != was && haveApplied_) pushSends(applied_);
}

void FxSection::setInsertOn(int part, bool on) {
    if (part < 0 || part >= kSounds) return;
    const uint32_t was = insertOff_;
    insertOff_ = on ? was & ~(1u << part) : was | (1u << part);
    if (insertOff_ != was) degDirty_ = true;   // (the next apply() lays it on the part's amp settings)
}

void FxSection::setStrip(int part, const int16_t v[lane::LaneStrip::kKnobs], int lowHz, int highHz) {
    rack_->strip[part].corners(stripLaw_, lowHz, highHz);
    rack_->strip[part].set(v);
    wantStrip(part);
}

void FxSection::moveMix(const FxSettings& fx, uint8_t off, const float by[app::kMixTargets]) {
    if (!haveApplied_) return;
    layMix(fx, off, by);
    if (!(off >> app::OFF_DUCK & 1)) duck_.dig(duckDepth(fx) + by[app::MIX_PUMP - app::MIX_FILTER]);
}

// The mix's stages as the knobs have them, with what its movers add
void FxSection::layMix(const FxSettings& fx, uint8_t off, const float by[app::kMixTargets]) {
    const auto at = [&](int t) { return by[t - app::MIX_FILTER]; };
    const auto kept = [](float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; };
    if (!(off >> app::OFF_PUNCH & 1))
        punch_.set(punchAmount(fx.punch[kPunchAmount]) + (int)(at(app::MIX_FILTER) * 1000.0f), (int)(fxReal(fxDef(FX_PUNCH, kPunchReso), fx.punch[kPunchReso]) * 10.0) + (int)(at(app::MIX_RESO) * 1000.0f));
    width_.set(kept(mixWidth(fx.punch[kPunchWidth]) + at(app::MIX_WIDTH), 0.0f, 2.0f));   // the master WIDTH, after COMP   // count-ok: its own ends
    if (!(off >> app::OFF_EQ & 1)) {
        const auto db = [&](int knob, int t) { return kept(toneDb(fx.punch[knob]) + at(t) * kToneDb, -kToneDb, kToneDb); };
        const float tilt = tiltDb(fx.punch[kPunchTilt]);
        tone_.set(db(kPunchLow, app::MIX_LOW) - tilt, db(kPunchMid, app::MIX_MID), db(kPunchHigh, app::MIX_HIGH) + tilt);
    }
    if (!(off >> app::OFF_REVERB & 1)) into_.set(kept((float)fx.punch[kPunchInto] * (1.0f / 127.0f) + at(app::MIX_INTO), 0.0f, 1.0f));
}

void FxSection::shapeStrip(int part, const int16_t v[lane::LaneStrip::kTurns]) {
    rack_->strip[part].shape(stripLaw_, v);
    wantStrip(part);
}

void FxSection::moveStrip(int part, const float by[lane::LaneStrip::kKnobs], const float turned[lane::LaneStrip::kTurns]) {
    rack_->strip[part].move(by);
    if (turned) rack_->strip[part].moveShape(stripLaw_, turned);
    wantStrip(part);
}

void FxSection::struck(uint32_t lanes) {
    rack_->struck(lanes);
    if (lanes) punch_.hold();
}

void FxSection::flatStrips(bool on) {
    if (on == flat_) return;
    flat_ = on;
    for (int p = 0; p < kSounds; ++p) { rack_->strip[p].flat(stripLaw_, on); wantStrip(p); }
}

void FxSection::wantStrip(int part) {
    const uint32_t bit = 1u << part;
    if (rack_->strip[part].running() && !(strips_ & bit)) strips_ |= bit;   // (it glides, whether the lane sounds or not: a silent one lands at the end of the block)
}

__attribute__((noinline)) void FxSection::playStrip(int p, float* l, float* r, int n) {
    lane::LaneStrip& s = rack_->strip[p];
    s.process(stripLaw_, l, r, n);
    if (!s.running()) strips_ &= ~(1u << p);
}

__attribute__((noinline)) void FxSection::playPan(int p, float* l, float* r, int n) {
    const lane::Pan& a = rack_->pan[p];
    const float k = 1.0f / (float)n, dl = (a.toL - a.l) * k, dr = (a.toR - a.r) * k;
    float gl = a.l, gr = a.r;
    for (int i = 0; i < n; ++i) { l[i] *= gl += dl; r[i] *= gr += dr; }
}

__attribute__((noinline)) static bool onlySane(float* l, float* r, int n) {   // true: it dropped a sample
    bool dropped = false;
    for (int i = 0; i < n; ++i) {
        if (!(fabsf(l[i]) < 8.0f)) { l[i] = 0.0f; dropped = true; }   // (-8 < x < 8, one compare; NaN fails it too)
        if (!(fabsf(r[i]) < 8.0f)) { r[i] = 0.0f; dropped = true; }
    }
    return dropped;
}

// The parts into the mix, four a pass: the output is read and written once for all four. Each sample still sums in the parts' order.
static void addParts(float* const part[], const int* live, int count, float* out, int n) {
    int k = 0;
    for (; k + 3 < count; k += 4) {
        const float *const a = part[live[k]], *const b = part[live[k + 1]], *const c = part[live[k + 2]], *const d = part[live[k + 3]];
        for (int i = 0; i < n; ++i) out[i] = out[i] + a[i] + b[i] + c[i] + d[i];
    }
    if (k + 1 < count) {
        const float *const a = part[live[k]], *const b = part[live[k + 1]];
        for (int i = 0; i < n; ++i) out[i] = out[i] + a[i] + b[i];
        k += 2;
    }
    if (k < count) {
        const float* const a = part[live[k]];
        for (int i = 0; i < n; ++i) out[i] += a[i];
    }
}

// TAILS: what an effect gives back bows with the pump, as far as this says
__attribute__((noinline)) void FxSection::bowTails(const float* env, float* l, float* r, int n) const {
    const float step = (tails_ - tailsNow_) / (float)n;
    float a = tailsNow_;
    for (int i = 0; i < n; ++i) {
        a += step;
        const float g = 1.0f - a * env[i];
        l[i] *= g;
        r[i] *= g;
    }
}

void FxSection::block(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding, float* outL, float* outR, int n, int base) {
    float duckEnv[kChunk];
    const bool keyed = (sounding >> duckKey_) & 1u;
    const bool ducking = duck_.render(duckEnv, base, n, keyed ? partL[duckKey_] : nullptr, partR[duckKey_]);   // (false at rest: then nothing below reads it)
    const int kept = unheard() ? duckKey_ : -1;
    int live[kSounds], nLive = 0;   // the parts with anything in their buffers: most of the seven are silent at any moment
    const uint32_t tMix = cyc_ ? cyc_() : 0;
    uint32_t ampC = 0;
    const bool slots = rack_->active();
    if (slots) { rack_->step(); rack_->at(base); }
    for (int p = 0; p < kSounds; ++p) {
        if (p == kept) continue;
        const int slot = slotOf_[p];
        const bool amp = slot >= 0 && amp_[slot].running(), own = slots && rack_->busy(p), plays = (sounding >> p) & 1u;
        if (amp || own) {
            const uint32_t t0 = cyc_ ? cyc_() : 0;
            if (amp) amp_[slot].process(partL[p], partR[p], n);
            if (own) rack_->process(p, partL[p], partR[p], n, plays || amp);
            if (cyc_) ampC += cyc_() - t0;
        }
        else if (!plays) continue;
        live[nLive++] = p;
        if ((strips_ >> p) & 1u) playStrip(p, partL[p], partR[p], n);
        if ((rack_->panned >> p) & 1u) playPan(p, partL[p], partR[p], n);
        if (scoped_) scope_->take(p, partL[p], partR[p], n);
        // the fader after the amp; the buffers then hold what the part contributes to the mix (addParts). A sample that is not a sane number is
        // dropped here, before it can enter a feedback loop (and the effects are flagged for clearing if one got in anyway: below). The block's
        // energy says whether there can be one: a test a block, not one a sample.
        float el = 0.0f, er = 0.0f;
        const float g = gain[p];
        float* const xl = partL[p];
        float* const xr = partR[p];
        if (ducking && (duckAmt_[p] > 0.0f || duckWas_[p] > 0.0f)) {   // DUCK: the fader pumps (1 - amount * envelope), so the part's sends pump with it
            float a = duckWas_[p] * g;
            const float to = (duckAmt_[p] - duckWas_[p]) * g / (float)n;   // (a mover's PUMP goes there over the piece, not in a step)
            for (int i = 0; i < n; ++i) {
                a += to;
                const float gi = g - a * duckEnv[i];
                const float l = xl[i] * gi, r = xr[i] * gi;
                xl[i] = l;
                xr[i] = r;
                el += l * l;
                er += r * r;
            }
        } else
            for (int i = 0; i < n; ++i) {
                const float l = xl[i] * g, r = xr[i] * g;
                xl[i] = l;
                xr[i] = r;
                el += l * l;
                er += r * r;
            }
        duckWas_[p] = duckAmt_[p];
        // under 8 x 8 together, every sample is under 8; a NaN fails it too. One dropped: LOW, MID, HIGH and COMP held it before this, and would for as long as the lane plays
        if (!(el < 64.0f && er < 64.0f) && onlySane(xl, xr, n)) rack_->strip[p].clear();
    }
    uint32_t heard = 0;
    for (int k = 0; k < nLive; ++k) heard |= 1u << live[k];
    heard_ = heard;
    addParts(partL, live, nLive, outL, n);
    addParts(partR, live, nLive, outR, n);
    for (uint32_t t = strips_ & ~heard; t; t &= t - 1) {   // a silent lane's knobs land, and its next hit finds nothing held
        lane::LaneStrip& s = rack_->strip[__builtin_ctz(t)];
        s.wake();
        if (!s.running()) strips_ &= ~(t & -t);
    }
    if (cyc_) { cycles_->amp += ampC; cycles_->mix += (cyc_() - tMix) - ampC; }
    bool echoed = false;   // DELAY ran in this block, and retL_ and retR_ are what it gave back (it comes right before REVERB)
    for (int e = 0; e < EFFECTS; ++e) {
        bool sending = false;
        for (uint32_t t = open_[e]; t; t &= t - 1) {
            const Smooth& s = send_[__builtin_ctz(t)][e];
            if (s.tgt > 0.0f || !s.settled()) { sending = true; break; }
            if (s.cur == 0.0f) open_[e] &= ~(t & -t);
        }
        const bool echo = e == REVERB && echoed && (into_.tgt > 0.0f || !into_.held());   // INTO REVERB
        if (echo) into_.advance(n);
        else if (e == REVERB) into_.snap(into_.tgt);
        sending = sending || echo;
        // bypassed by the ladder: faded out over a few ms, then not run at all (what is in its lines stays frozen until it is given back)
        if (byp_[e].tgt < 0.5f && byp_[e].cur < 1e-3f) { wasByp_[e] = true; continue; }
        if (wasByp_[e]) { wasByp_[e] = false; if (e == DELAY) delay_.wake(); else if (e == REVERB) reverb_.wake(); sleeping_[e] = false; quiet_[e] = 0; }
        if (!sending && sleeping_[e]) continue;
        if (sleeping_[e]) {   // a send up is not enough: something has to reach it. Woken here, so its settings are the ones just applied
            byp_[e].snap(byp_[e].tgt);        // (a bypass taken while asleep needs no fade: it must not wake the effect just to fade it out)
            if (byp_[e].tgt < 0.5f) { wasByp_[e] = true; continue; }
            bool heard = echo && peak_[DELAY] * into_.cur > kSilent;
            for (int k = 0; k < nLive && !heard; ++k) {
                const int p = live[k];
                const float g = send_[p][e].tgt;   // the same measure as `fed` below, or it would wake and fall back asleep
                if (g <= 0.0f) continue;
                const float limit = kSilent / g;
                for (int i = 0; i < n && !heard; ++i) heard = fabsf(partL[p][i]) > limit || fabsf(partR[p][i]) > limit;
            }
            if (!heard) {
                // nothing is going through it, so the sends can land at once and the first sound goes in at its level. With sound there they glide: a send
                // raised on a part already playing must not click
                for (uint32_t t = open_[e]; t; t &= t - 1) { Smooth& s = send_[__builtin_ctz(t)][e]; s.snap(s.tgt); }
                continue;
            }
            sleeping_[e] = false;
            quiet_[e] = 0;
            if (e == DELAY) delay_.wake();    // after the settings: its pointers go to the new time
            else if (e == REVERB) reverb_.wake();
            else chorus_.wake();
        }
        const uint32_t tE = cyc_ ? cyc_() : 0;
        int feed[kSounds], nFeed = 0;   // a silent part's send lands at once: nothing is going through it to click
        for (uint32_t t = open_[e]; t; t &= t - 1) {
            const int p = __builtin_ctz(t);
            Smooth& s = send_[p][e];
            if (((heard >> p) & 1u) && (s.tgt > 0.0f || !s.settled())) feed[nFeed++] = p;
            else s.snap(s.tgt);
        }
        // the bus, part by part (each sample still sums in the parts' order); a send that has landed is one number for the whole block. The
        // reverb is mono in, so its bus is one channel, L + R: half the adds and half the memory traffic of a stereo bus
        const bool mono = e == REVERB;
        for (int i = 0; i < n; ++i) busL_[i] = 0.0f;
        if (!mono) for (int i = 0; i < n; ++i) busR_[i] = 0.0f;
        // two landed sends a pass: the bus is read and written once for both (most sends sit still)
        int k0 = 0;
        for (; k0 + 1 < nFeed && send_[feed[k0]][e].held() && send_[feed[k0 + 1]][e].held(); k0 += 2) {
            const float *const al = partL[feed[k0]], *const ar = partR[feed[k0]], *const bl = partL[feed[k0 + 1]], *const br = partR[feed[k0 + 1]];
            const float ga = send_[feed[k0]][e].cur, gb = send_[feed[k0 + 1]][e].cur;
            if (mono) for (int i = 0; i < n; ++i) busL_[i] += (al[i] + ar[i]) * ga + (bl[i] + br[i]) * gb;
            else for (int i = 0; i < n; ++i) { busL_[i] += al[i] * ga + bl[i] * gb; busR_[i] += ar[i] * ga + br[i] * gb; }
        }
        for (int k = k0; k < nFeed; ++k) {
            const int p = feed[k];
            const float* const xl = partL[p];
            const float* const xr = partR[p];
            Smooth& sm = send_[p][e];
            if (mono) {
                if (sm.held()) { const float g = sm.cur; for (int i = 0; i < n; ++i) busL_[i] += (xl[i] + xr[i]) * g; }
                else for (int i = 0; i < n; ++i) busL_[i] += (xl[i] + xr[i]) * sm.next();
            } else if (sm.held()) {
                const float g = sm.cur;
                for (int i = 0; i < n; ++i) { busL_[i] += xl[i] * g; busR_[i] += xr[i] * g; }
            } else {
                for (int i = 0; i < n; ++i) { const float g = sm.next(); busL_[i] += xl[i] * g; busR_[i] += xr[i] * g; }
            }
        }
        if (echo) {
            const float b = byp_[DELAY].cur;
            for (int i = 0; i < n; ++i) busL_[i] += (retL_[i] + retR_[i]) * (into_.from + into_.step * (float)(i + 1)) * b;
        }
        bool fed = false;   // (the first sample over it says it)
        if (mono) for (int i = 0; i < n && !fed; ++i) fed = fabsf(busL_[i]) * 0.5f > kSilent;   // (the same measure as a channel's: the reverb hears half of L + R)
        else for (int i = 0; i < n && !fed; ++i) fed = fabsf(busL_[i]) > kSilent || fabsf(busR_[i]) > kSilent;
        float pk = 0.0f;
        switch (e) {
            case DELAY: pk = delay_.process(busL_, busR_, retL_, retR_, n); break;
            case REVERB: pk = reverb_.process(busL_, retL_, retR_, n); break;
            default: pk = chorus_.process(busL_, busR_, retL_, retR_, n); break;
        }
        // a return that is not finite or has run away: the loop holds garbage until it is cleared (main loop: the memory is megabytes);
        // until then it is kept out of the mix
        const bool bad = !(pk < 16.0f);
        if (bad) { fault_ = true; pk = 0.0f; }
        else if (ducking && (tails_ > 0.0f || tailsNow_ > 0.0f)) bowTails(duckEnv, retL_, retR_, n);
        if (bad) {}
        else if (byp_[e].held()) { const float b = byp_[e].cur; for (int i = 0; i < n; ++i) { outL[i] += retL_[i] * b; outR[i] += retR_[i] * b; } }
        else for (int i = 0; i < n; ++i) { const float b = byp_[e].next(); outL[i] += retL_[i] * b; outR[i] += retR_[i] * b; }
        peak_[e] = pk;
        if (e == DELAY) echoed = !bad;
        // asleep: nothing coming in and the tail below -100 dBFS for as long as the effect's longest delay plus a second (an echo is silent
        // until it arrives, so a long delay must not fall asleep between two echoes)
        const int need = (int)(sr_ * (e == DELAY ? FxDelay::kMaxMs * 0.001f + 1.5f : 1.0f));
        if (fed || bad || !(pk <= 1e-5f)) quiet_[e] = 0;
        else if ((quiet_[e] += n) > need) { sleeping_[e] = true; quiet_[e] = 0; }
        if (cyc_) cycles_->eff[e] += cyc_() - tE;
    }
    tailsNow_ = tails_;
    const uint32_t tP = cyc_ ? cyc_() : 0;
    const bool split = keep_.running() && (punch_.running() || punch_.model() == FxPunch::REPEAT);   // KEEP LOW: what is under it goes by, and joins again
    if (split) keep_.take(outL, outR, retL_, retR_, n, stripLaw_.turn);
    else keep_.rest();
    punch_.process(outL, outR, n);
    if (split) for (int i = 0; i < n; ++i) { outL[i] += retL_[i]; outR[i] += retR_[i]; }
    if (grit_.running()) grit_.process(outL, outR, retL_, retR_, n, sr_);
    if (cyc_) cycles_->punch += cyc_() - tP;
    const uint32_t tC = cyc_ ? cyc_() : 0;
    if (cut_.running()) cut_.both(outL, outR, n, stripLaw_.turn);
    if (mono_.running()) mono_.sides(outL, outR, n, stripLaw_.turn);
    tone_.process(outL, outR, n);
    comp_.process(outL, outR, n);
    if (cyc_) cycles_->comp += cyc_() - tC;
    // the master WIDTH: mid/side, the side scaled (0 mono, 1 untouched, 2 twice as wide). At 1 and settled, nothing runs (bit-exact)
    if (!(width_.held() && width_.cur == 1.0f))
        for (int i = 0; i < n; ++i) {
            const float w = width_.next(), m = 0.5f * (outL[i] + outR[i]), s = 0.5f * (outL[i] - outR[i]) * w;
            outL[i] = m + s;
            outR[i] = m - s;
        }
    if (scoped_) { scope_->take(lane::LaneScope::kMix, outL, outR, n); scope_->close(n); }
}

DBOY_COLD void FxSection::clear() {
    if (!inited_) return;
    delay_.reset();
    reverb_.reset();
    chorus_.reset();
    comp_.reset();
    duck_.reset();
    punch_.reset();
    tone_.reset();
    for (LowCut* c : {&cut_, &mono_, &keep_}) c->rest();
    for (lane::LaneStrip& p : rack_->strip) p.clear();
    grit_.reset();
    into_.snap(into_.tgt);
    for (int k = 0; k < cap::kAmpSlots; ++k) amp_[k].reset();
    rack_->clear();
    for (int p = 0; p < kSounds; ++p)
        for (int e = 0; e < EFFECTS; ++e) send_[p][e].snap(send_[p][e].tgt);
    for (int e = 0; e < EFFECTS; ++e) { sleeping_[e] = true; quiet_[e] = 0; peak_[e] = 0.0f; }
    fault_ = false;
    for (int e = 0; e < EFFECTS; ++e) wasByp_[e] = false;
    haveApplied_ = false;   // the next apply() pushes everything again
}

}  // namespace fx
