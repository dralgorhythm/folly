#ifndef __FX_SECTION_H
#define __FX_SECTION_H

#include "core/capacity/Voices.h"
#include "app/FxSettings.h"
#include "app/Mover.h"
#include "core/Capacity.h"
#include "cost/Degrade.h"
#include "fx/FxAmp.h"
#include "fx/FxChorus.h"
#include "fx/FxComp.h"
#include "fx/Duck.h"
#include "fx/FxDelay.h"
#include "fx/FxPunch.h"
#include "fx/FxReverb.h"
#include "fx/FxTone.h"
#include "fx/MixGrit.h"
#include "fx/lane/LaneRack.h"
#include "fx/lane/LaneScope.h"
#include "fx/lane/LaneStrip.h"

// The effects section. A pair of buffers per part:
// part -> [AMP, if it holds an amp slot] -> [its three slots, fx/lane] -> dry bus
// part -> x send -> DELAY, REVERB, CHORUS (100% wet) -> x return -> bus
// bus -> [PUNCH] -> [LOW MID HIGH] -> [COMP] -> [WIDTH] -> out
// An effect with no input and no tail left sleeps. While active() is false the instrument sums the parts itself.
namespace fx {

class FxSection {
   public:
    static constexpr int kSounds = app::kFxParts;
    static constexpr int kChunk = 64;
    enum Eff { DELAY, REVERB, CHORUS, EFFECTS };

    ~FxSection() {
        delete rack_;
        delete[] ownLines_;
        delete scope_;
    }
    // Before init(): `n` lines of cap::kFxLineBytes for the lanes' effects (0: every lane plays dry). Without it init
    // allocates them.
    void setLaneLines(uint32_t* lines, int n) {
        laneLines_ = lines;
        laneLinesN_ = n;
    }
    void init(float sampleRate);   // allocates: boot only
    // Control rate. `made`: Resolver::made (0: unknown). True: call moveMix next
    bool apply(const app::FxSettings& fx, int bpm, uint32_t made = 0);
    // before process()
    void setPlace(float beat, bool playing, int frames) { rack_->setPlace(beat, playing, frames); }
    void struck(uint32_t lanes);   // the lanes whose notes start in the coming process()
    void sound(int lane, int midi, bool with) { rack_->sound(lane, midi, with); }
    void forget(int lane) { rack_->forget(lane); }
    void setKey(uint8_t key, uint8_t scale) { rack_->setSong({rack_->song().bpm, key, scale}); }   // once a block
    // What the CPU governor has shed (bit n = cost::Action n): shared effects in `fxMask`, each part's amp in
    // `ampMask[p]`. They fade out and stop.
    void setDegrade(uint16_t fxMask, const uint16_t ampMask[kSounds]);
    float asleepUnits() const;   // voice units: what is on but asleep, once something sounds
    bool active() const;
    // Adds to `out`.
    // `gain`: each part's fader, after the amp and before the sends
    // `sounding`: a bit per part whose buffers hold anything
    void process(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding,
                 float* outL, float* outR, int n);
    // control rate
    void setLane(int part, const lane::Settings& s) { rack_->set(part, s); }
    void moveLane(int part, int record, int k, float by) { rack_->move(part, record, k, by); }
    const lane::LaneRack& lanes() const { return *rack_; }
    float laneLevel(int part, int record, int k) const { return rack_->level(part, record, k); }
    float laneSweep(int part, int record) const { return rack_->sweep(part, record); }
    lane::Pan& lanePan(int part) { return rack_->pan[part]; }
    // for one process() of at most kChunk samples: a bit per lane, its line in lanePan
    void setPanned(uint32_t which) { rack_->panned = which; }
    // the EQ's two corners in Hz
    void setStrip(int part, const int16_t v[lane::LaneStrip::kKnobs], int lowHz = (int)FxTone::kLowHz,
                  int highHz = (int)FxTone::kHighHz);
    void moveMix(const app::FxSettings& fx, uint8_t off, const float by[app::kMixTargets]);
    void shapeStrip(int part, const int16_t v[lane::LaneStrip::kTurns]);   // its LOW CUT, TILT and WIDTH
    // its movers, -1..1 of each knob's travel
    void moveStrip(int part, const float by[lane::LaneStrip::kKnobs],
                   const float turned[lane::LaneStrip::kTurns] = nullptr);
    void flatStrips(bool on);   // LOW, MID and HIGH off; COMP stays
    const lane::LaneStrip& strip(int part) const { return rack_->strip[part]; }
    // look(): once a block, before deciding whether the section runs; true while a page asks, and then it must run
    lane::LaneScope* scope() { return scope_; }
    bool look(int n) { return scoped_ = scope_ && scope_->running(n); }
    void shedLane(int part, uint8_t records, uint8_t lite) { rack_->shed(part, records, lite); }
    // The source lane starts `offset` samples into the coming process()
    void duckHit(int offset) { duck_.hit(offset); }
    void duckSourceIsNew() { duck_.newSource(); }   // before the first start of another source or sound
    void noteHit(int offset) { punch_.hit(offset); }
    void setDuckAmount(int part, float a01) { duckAmt_[part] = a01; }   // COLOUR DUCK, 0..1
    void setDuckSource(int part) { duckKey_ = (int8_t)part; }   // the part FOLLOW listens to
    float duckLevel() const { return duck_.level(); }   // 0..1: a part keeps 1 - its amount x this
    // for a block the section did not run in
    void satOut(uint32_t sounding) {
        duck_.endCall();
        rack_->hear(sounding);
    }
    // A stem: `part` alone (-1: the whole mix), without COMP. Where FOLLOW listens the source still plays for it but
    // stays out of the stem (unheard()).
    void setOnly(int part) {
        const bool on = part >= 0;
        only_ = (int8_t)part;
        constexpr uint16_t bit = cost::bit(cost::Action::CompOff);
        compOut_ = on;
        degFx_ = (uint16_t)(on ? degFx_ | bit : degFx_ & ~bit);
        degDirty_ = true;
    }
    bool unheard() const { return only_ >= 0 && only_ != duckKey_ && duck_.follows(); }
    // For the browser and tests: the next apply() overwrites it
    void setPunchModel(int model) { punch_.setModel(model); }   // FxPunch::Model
    float compHeld() const { return comp_.held(); }
    // Straight to the engines, for the browser's A/B and tests. apply() sets them only when the project's own values
    // move.
    void setDelayModel(int model) { delay_.setModel(model); }
    void setDelayCharacter(float c01) { delay_.setCharacter(c01); }
    int delayModel() const { return delay_.model(); }
    void setReverbModel(int model) { reverb_.setModel(model); }
    int reverbModel() const { return reverb_.model(); }
    FxReverb& reverb() { return reverb_; }
    // Slots A and B each hold one of DELAY, REVERB and CHORUS. There is one instance of each, so asking for the other
    // slot's effect swaps them. A part's send column s feeds slot s. An effect taken out rings out.
    void setSlot(int slot, int eff);
    int slotEffect(int slot) const { return slotEff_[slot]; }
    // THROW: while on, the part's send on the slot is full whatever its knob says
    void setThrow(int part, int slot, bool on);
    bool thrown(int part, int slot) const { return (throw_[slot] >> part) & 1u; }
    // -1..1 of the knob's travel, once a block
    void moveSend(int part, int slot, float by);
    // MIDI's switches (midi/ControlMap.h), not the project's; on at boot. A slot off hears no throw either. An insert
    // off keeps its amp slot.
    void setSlotOn(int slot, bool on);
    void setInsertOn(int part, bool on);
    bool slotOn(int slot) const { return !((slotOff_ >> slot) & 1u); }
    bool insertOn(int part) const { return !((insertOff_ >> part) & 1u); }
    void clear();   // empties every line and tail: the audio must not run

    float tailPeak(int e) const { return peak_[e]; }
    bool asleep(int e) const { return sleeping_[e]; }
    // an echo or a tail still sounds
    bool ringing() const {
        return !(sleeping_[DELAY] && sleeping_[REVERB] && sleeping_[CHORUS]) || (inited_ && rack_->ringing());
    }
    bool ampResting(int part) const { return slotOf_[part] < 0 || amp_[slotOf_[part]].resting(); }
    uint32_t heard() const { return heard_; }   // a bit per part in the last block's mix
    float sendLevel(int part, int e) const { return send_[part][e].tgt; }
    bool ampRunning(int p) const { return slotOf_[p] >= 0 && amp_[slotOf_[p]].running(); }
    // A part whose amp is on takes a free amp slot, the lowest parts first, and keeps it until its amp is off and faded
    // out. With none free (-1) it plays dry.
    int ampSlot(int part) const { return slotOf_[part]; }
    uint8_t ampHeld() const;
    // Running sums of cycles, written by the audio interrupt; 0 without a counter
    struct Cycles {
        uint64_t mix = 0, amp = 0, eff[EFFECTS] = {}, comp = 0, punch = 0;
    };
    // Allocated with the counter: a build without one spends no RAM
    void setCycleCounter(uint32_t (*fn)()) {
        if (fn && !cycles_) cycles_ = new Cycles;
        cyc_ = fn;
    }
    const Cycles& cycles() const {
        static const Cycles kNone;
        return cycles_ ? *cycles_ : kNone;
    }
    // A return went non-finite or ran away: only clear() (main loop) mends it.
    bool fault() const { return fault_; }

    // Lifts the reverb's return to about -5 dB of a 100% send of noise (delay -1 dB, chorus -4 dB); test_audio.cpp
    static constexpr float kReverbTrim = 1.4f;

   private:
    void block(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding,
               float* outL, float* outR, int n, int base);
    float sr_ = 44100.0f;
    FxDelay delay_;
    FxReverb reverb_;
    FxChorus chorus_;
    FxComp comp_;
    void bindAmps();   // frees faded slots, hands out free ones
    AmpSettings ampSet_[kSounds];
    bool wantsAmp_[kSounds] = {};   // on in the project, whatever the governor bypassed
    FxAmp amp_[cap::kAmpSlots];
    int8_t slotOf_[kSounds] = {};   // -1: no slot, set by init()
    int8_t partOf_[cap::kAmpSlots] = {};   // -1: free, -2: lent to a lane's AMP (lane::LaneFxPool)
    int8_t lastOf_[cap::kAmpSlots] = {};   // a slot that changes hands starts clean
    bool ampWaiting_ = false;   // apply() must bind again
    void pushSends(const app::FxSettings& fx);
    int8_t slotEff_[cap::kSendSlots] = {DELAY, REVERB};
    float moved_[kSounds][cap::kSendSlots] = {};
    uint32_t throw_[cap::kSendSlots] = {};   // a bit per part
    uint32_t slotOff_ = 0, insertOff_ = 0;
    Smooth send_[kSounds][EFFECTS];
    bool sleeping_[EFFECTS] = {true, true, true};
    int quiet_[EFFECTS] = {};
    volatile bool fault_ = false;
    float peak_[EFFECTS] = {};
    bool inited_ = false;
    app::FxSettings applied_;
    uint32_t made_ = 0;   // the composition applied (Resolver::made)
    int bpm_ = 0;
    bool haveApplied_ = false;
    uint16_t degFx_ = 0, degAmp_[kSounds] = {};
    bool degDirty_ = false;
    bool compOut_ = false;   // setOnly. Keep it here: a longer section moves render()'s offsets, and ITCM is full.
    Smooth byp_[EFFECTS];   // 1: in use, 0: bypassed by the governor
    Smooth width_;   // 1 runs nothing
    bool wasByp_[EFFECTS] = {};
    float busL_[kChunk], busR_[kChunk], retL_[kChunk], retR_[kChunk];
    bool ducking() const;
    Duck duck_;
    FxPunch punch_;
    FxTone tone_;
    void layMix(const app::FxSettings& fx, uint8_t off, const float by[app::kMixTargets]);
    MixGrit grit_;
    void bowTails(const float* env, float* l, float* r, int n) const;
    LowCut cut_, mono_, keep_;
    float tails_ = 0.0f, tailsNow_ = 0.0f;   // as set, and at the end of the last piece
    Ramp into_;
    float duckAmt_[kSounds] = {}, duckWas_[kSounds] = {};   // now, and at the end of the last piece
    int8_t duckKey_ = 0, only_ = -1;
    uint32_t (*cyc_)() = nullptr;
    Cycles* cycles_ = nullptr;
    void wantStrip(int p);
    void playStrip(int p, float* l, float* r, int n);
    void playPan(int p, float* l, float* r, int n);
    lane::LaneStrip::Law stripLaw_ = {};
    bool flat_ = false;
    uint32_t strips_ = 0;   // a bit per lane whose strip has something to do
    lane::LaneRack* rack_ = nullptr;   // made in init()
    lane::LaneScope* scope_ = nullptr;
    bool scoped_ = false;
    uint32_t* laneLines_ = nullptr;
    int laneLinesN_ = -1;   // -1: none handed over
    uint32_t* ownLines_ = nullptr;   // 1.5 MB of SDRAM on the board, taken before the samples' share is sized
    void aim(int p, int e, float v) {
        send_[p][e].set(v);
        if (v > 0.0f || send_[p][e].cur != 0.0f) open_[e] |= 1u << p;
    }
    uint32_t open_[EFFECTS] = {};
    uint32_t heard_ = 0;
};

}   // namespace fx

#endif
