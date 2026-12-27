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

// The effects section. The parts' signals come in on one buffer pair each:
//   part -> [AMP insert, if on and it holds an amp slot] -> [its three slots, fx/lane] -> dry bus
//   part -> x send -> DELAY, REVERB, CHORUS (100% wet) -> x return -> bus
//   bus -> [PUNCH] -> [LOW MID HIGH] -> [COMP] -> [WIDTH] -> out
// A part's send is smoothed, so a knob or a p-lock never clicks. An effect with nothing coming in and nothing left in its tail goes to sleep
// (no processing at all); `active()` says whether the section has anything to do, and the instrument skips it (and keeps its old
// summing, bit for bit) when it has not.
namespace fx {

class FxSection {
   public:
    static constexpr int kSounds = app::kFxParts;
    static constexpr int kChunk = 64;
    enum Eff { DELAY, REVERB, CHORUS, EFFECTS };

    ~FxSection() { delete rack_; delete[] ownLines_; delete scope_; }   // (the board never does; the host tests make hundreds)
    // The lines of the lanes' own effects, `n` of cap::kFxLineBytes, before init, for a bench short of memory (0: every lane plays dry). Without this call init takes room for a song's most.
    void setLaneLines(uint32_t* lines, int n) { laneLines_ = lines; laneLinesN_ = n; }
    void init(float sampleRate);   // allocates the delay lines and the reverb network: boot only
    bool apply(const app::FxSettings& fx, int bpm, uint32_t made = 0);   // control rate: only what changed is pushed on. `made`: which composition `fx` is (Resolver::made; 0: not known), so the same one is not compared again. True: it laid the knobs, bare of what the mix's movers add (moveMix follows)
    void setPlace(float beat, bool playing, int frames) { rack_->setPlace(beat, playing, frames); }   // LaneRack::setPlace, before process()
    void struck(uint32_t lanes);   // the lanes whose notes start in the coming process(), a bit each
    void sound(int lane, int midi, bool with) { rack_->sound(lane, midi, with); }   // LaneRack::sound
    void forget(int lane) { rack_->forget(lane); }
    void setKey(uint8_t key, uint8_t scale) { rack_->setSong({rack_->song().bpm, key, scale}); }   // the song's, for the lanes' effects: once a block, a compare while it stays
    // What the CPU governor has taken from the effects (bit n = cost::Action n; cost/Degrade.h): the shared ones in `fxMask`, each part's amp in
    // `ampMask[p]`. The settings stay as they are; the effect is bypassed (faded out and not run) until the ladder gives it back.
    void setDegrade(uint16_t fxMask, const uint16_t ampMask[kSounds]);
    float asleepUnits() const;      // what the amps and effects now asleep, but switched on, will cost a block once something sounds (voice units)
    bool active() const;
    // `out` is added to (it holds nothing of the parts yet)
    // `gain` is each part's level fader: applied AFTER the amp (the fader must not change how hard the amp is driven) and before the sends
    // `sounding`: a bit per part whose buffers hold anything (the others are all zeros and cost nothing here)
    void process(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding, float* outL, float* outR, int n);
    void setReverbProbe(int probe) { reverb_.setProbe(probe); }   // board K2 only: FxReverb::setProbe
    void setAmpLiteProbe(bool on) { FxAmp::setLiteProbe(on); degDirty_ = true; }   // board K6 only: every amp held at LITE (its cost)
    // A lane's own effects (fx/lane/LaneFx.h), control rate. The project does not hold them yet (#1240): tests and the board's timing build set them.
    void setLane(int part, const lane::Settings& s) { rack_->set(part, s); }
    void moveLane(int part, int record, int k, float by) { rack_->move(part, record, k, by); }
    const lane::LaneRack& lanes() const { return *rack_; }
    // The lanes' PAN after their own effects, for one process() of at most kChunk samples: a bit per lane in `which`, its line in lanePan
    float laneLevel(int part, int record, int k) const { return rack_->level(part, record, k); }
    float laneSweep(int part, int record) const { return rack_->sweep(part, record); }
    lane::Pan& lanePan(int part) { return rack_->pan[part]; }
    void setPanned(uint32_t which) { rack_->panned = which; }
    // A lane's LOW, MID, HIGH and COMP (LaneStrip::set), and the two corners
    void setStrip(int part, const int16_t v[lane::LaneStrip::kKnobs], int lowHz = (int)FxTone::kLowHz, int highHz = (int)FxTone::kHighHz);
    void moveMix(const app::FxSettings& fx, uint8_t off, const float by[app::kMixTargets]);   // what the mix's movers add, after apply() has laid what `fx` says. `off`: a Ground's (FxOff)
    void shapeStrip(int part, const int16_t v[lane::LaneStrip::kTurns]);               // ... and its LOW CUT, TILT and WIDTH
    void moveStrip(int part, const float by[lane::LaneStrip::kKnobs], const float turned[lane::LaneStrip::kTurns] = nullptr);                 // what its movers add, -1..1 of each knob's whole way
    void flatStrips(bool on);   // every lane's LOW, MID and HIGH switched off (app::OFF_EQ), COMP as it is
    const lane::LaneStrip& strip(int part) const { return rack_->strip[part]; }
    // What pages read of the lanes' sound and the mix's. `look`: once a block, before the section is or is not run: true while a page asks, and then it has to run
    lane::LaneScope* scope() { return scope_; }
    bool look(int n) { return scoped_ = scope_ && scope_->running(n); }
    void shedLane(int part, uint8_t records, uint8_t lite) { rack_->shed(part, records, lite); }   // the governor's (LaneChain::shed)
    // DUCK (fx/Duck.h): a start of the source lane `offset` samples into the coming process(); each part's amount (its COLOUR DUCK, 0..1);
    // RELEASE and master DEPTH (control rate)
    void duckHit(int offset) { duck_.hit(offset); }
    void duckSourceIsNew() { duck_.newSource(); }   // before the first start of another source, or of another sound on it
    void noteHit(int offset) { punch_.hit(offset); }   // any lane's start, for PUNCH's REPEAT
    void setDuckAmount(int part, float a01) { duckAmt_[part] = a01; }
    void setDuckSource(int part) { duckKey_ = (int8_t)part; }   // the part FOLLOW listens to, before its amp and its fader
    float duckLevel() const { return duck_.level(); }   // the dip now, 0..1: a part is left with 1 - its amount x this
    void satOut(uint32_t sounding) { duck_.endCall(); rack_->hear(sounding); }   // a block the section sat out: its starts are over, and which lanes played
    // A stem, `part` alone (-1: the whole mix). COMP is the mix's, and one lane alone would work it differently: taken out as the governor's CompOff
    // takes it. The pump goes on, so where FOLLOW listens the source plays for it and is kept out of the stem (unheard()).
    void setOnly(int part) {
        const bool on = part >= 0;
        only_ = (int8_t)part;
        constexpr uint16_t bit = cost::bit(cost::Action::CompOff);
        compOut_ = on;
        degFx_ = (uint16_t)(on ? degFx_ | bit : degFx_ & ~bit);
        degDirty_ = true;
    }
    bool unheard() const { return only_ >= 0 && only_ != duckKey_ && duck_.follows(); }
    // PUNCH on the whole mix, after the returns and before COMP (fx/FxPunch.h): amount -1000..1000, 0 off; reso 0..1000
    // (the project's PUNCH arrives through apply(): this one is the browser's and the tests', overwritten by the next apply)
    void setPunchModel(int model) { punch_.setModel(model); }   // FxPunch::Model (setup)
    float compHeld() const { return comp_.held(); }   // what COMP leaves of the mix now, 1 all of it (the screen's)
    // The slots' models (fx/FxModels.h) and CHARACTER, control rate, straight to the engines: the browser's A/B, the debug hook and tests. The
    // project's own MODEL and CHARACTER (FxSettings values 8 and 9, X10) arrive through apply(), which sets them only when they move.
    void setDelayModel(int model) { delay_.setModel(model); }
    void setDelayCharacter(float c01) { delay_.setCharacter(c01); }
    int delayModel() const { return delay_.model(); }
    void setReverbModel(int model) { reverb_.setModel(model); }   // fx/FxReverb.h kReverbModels, the same way
    int reverbModel() const { return reverb_.model(); }
    FxReverb& reverb() { return reverb_; }   // tests (fx_switch's clear probe)
    // The send slots (X10b, design 12.1): A and B each hold one shared effect, DELAY, REVERB or CHORUS (one instance each, so the two never
    // hold the same: asking a slot for the other's effect swaps them). A part's send column s feeds the effect in slot s; an effect taken out
    // of its slot hears nothing more and its tail rings out. Control rate. The project's own slots (FxSettings::slots, X10b) arrive through
    // apply() whenever they move; this is the direct hook (tests, the browser). Defaults A = DELAY, B = REVERB.
    void setSlot(int slot, int eff);
    int slotEffect(int slot) const { return slotEff_[slot]; }
    // THROW (design 12.2, T24): while held, part `part`'s send on slot `slot` is full whatever its knob says; let go, the send glides back to
    // the knob and the echoes ring out. It plays no hit and never clears a line. Control rate; any number of parts and both slots at once.
    void setThrow(int part, int slot, bool on);
    bool thrown(int part, int slot) const { return (throw_[slot] >> part) & 1u; }
    // What a mover adds to the part's send on `slot`, -1..1 of the knob's whole way (W100). Once a block; the send glides to it as to a knob.
    void moveSend(int part, int slot, float by);
    // MIDI DIN control (#400, midi/ControlMap.h): a send slot switched off hears nothing (a throw neither) and its tail rings out; a part's
    // insert switched off fades its amp out as the ladder's AmpOff does (it keeps its amp slot). The device's switches, not the project's:
    // control rate, both on at boot.
    void setSlotOn(int slot, bool on);
    void setInsertOn(int part, bool on);
    bool slotOn(int slot) const { return !((slotOff_ >> slot) & 1u); }
    bool insertOn(int part) const { return !((insertOff_ >> part) & 1u); }
    void clear();                  // empties every line and tail: the audio must not run (the instrument holds it)

    float tailPeak(int e) const { return peak_[e]; }
    bool asleep(int e) const { return sleeping_[e]; }
    bool ringing() const { return !(sleeping_[DELAY] && sleeping_[REVERB] && sleeping_[CHORUS]) || (inited_ && rack_->ringing()); }   // an echo, or a tail that has not died away
    bool ampResting(int part) const { return slotOf_[part] < 0 || amp_[slotOf_[part]].resting(); }
    uint32_t heard() const { return heard_; }   // a bit per part that was in the last block's mix: it sounded, or its own effects ring on
    float sendLevel(int part, int e) const { return send_[part][e].tgt; }
    bool ampRunning(int p) const { return slotOf_[p] >= 0 && amp_[slotOf_[p]].running(); }
    // The amps are cap::kAmpSlots inserts, not one per part: a part whose amp is on takes a free slot (the lowest parts first) and keeps it
    // until its amp is off and has faded out. A part with its amp on and no slot free plays dry until one frees. -1: no slot.
    int ampSlot(int part) const { return slotOf_[part]; }
    uint8_t ampHeld() const;   // a bit per part holding a slot (its amp sounding or fading): the one home of the binding, which the cost reads
    // Where the section's cycles go (the board hands in the cycle counter; the host leaves it null and every number stays 0). Running sums
    // written by the audio interrupt: mix = the faders and the dry sum, amp = the parts' amps and their slots, eff = each shared effect with its send bus.
    struct Cycles { uint64_t mix = 0, amp = 0, eff[EFFECTS] = {}, comp = 0, punch = 0; };
    // The sums live on the heap (SDRAM on the board), allocated with the counter: a build that never sets one spends no internal RAM.
    void setCycleCounter(uint32_t (*fn)()) { if (fn && !cycles_) cycles_ = new Cycles; cyc_ = fn; }
    const Cycles& cycles() const { static const Cycles kNone; return cycles_ ? *cycles_ : kNone; }
    // A non-finite or runaway sample was seen in a return: the effects hold garbage that only clear() removes (main loop).
    bool fault() const { return fault_; }

    // The wet signal of a 100% send of noise through each effect, against the noise itself (test_audio.cpp measures it): the reverb's
    // network is quieter than its input, so its return is lifted to about -5 dB (delay -1 dB, chorus -4 dB).
    static constexpr float kReverbTrim = 1.4f;

   private:
    void block(float* const partL[kSounds], float* const partR[kSounds], const float gain[kSounds], uint32_t sounding, float* outL, float* outR, int n, int base);
    float sr_ = 44100.0f;
    FxDelay delay_;
    FxReverb reverb_;
    FxChorus chorus_;
    FxComp comp_;
    void bindAmps();   // frees the slots whose amp is off and faded, gives free slots to the parts that want one, pushes the settings
    AmpSettings ampSet_[kSounds];   // each part's amp as the settings and the ladder ask for it
    bool wantsAmp_[kSounds] = {};   // the project turns the part's amp on (whatever the ladder has bypassed)
    FxAmp amp_[cap::kAmpSlots];
    int8_t slotOf_[kSounds] = {};   // set to -1 (no slot) by init()
    int8_t partOf_[cap::kAmpSlots] = {};   // -1: free, -2: lent to a lane's AMP (lane::LaneFxPool)
    int8_t lastOf_[cap::kAmpSlots] = {};   // the part that last played through the slot: a slot that changes hands starts clean
    bool ampWaiting_ = false;              // a part wants an amp and has no slot, or one is about to be free: apply() binds again
    void pushSends(const app::FxSettings& fx);   // each effect's send target from the column of the slot that holds it
    int8_t slotEff_[cap::kSendSlots] = {DELAY, REVERB};
    float moved_[kSounds][cap::kSendSlots] = {};   // the movers', on the sends
    uint32_t throw_[cap::kSendSlots] = {};       // a bit per part
    uint32_t slotOff_ = 0, insertOff_ = 0;       // MIDI's switches: a bit per send slot, a bit per part
    Smooth send_[kSounds][EFFECTS];
    bool sleeping_[EFFECTS] = {true, true, true};
    int quiet_[EFFECTS] = {};
    volatile bool fault_ = false;
    float peak_[EFFECTS] = {};
    bool inited_ = false;
    app::FxSettings applied_;
    uint32_t made_ = 0;   // the composition it was (apply)
    int bpm_ = 0;
    bool haveApplied_ = false;
    uint16_t degFx_ = 0, degAmp_[kSounds] = {};
    bool degDirty_ = false;
    bool compOut_ = false;   // setOnly (here it fits beside the others: a longer section moves render()'s offsets, and ITCM is full)
    Smooth byp_[EFFECTS];
    Smooth width_;              // the master WIDTH's side gain (app::mixWidth): 1 is no stage at all       // 1: in use, 0: bypassed by the degrade ladder
    bool wasByp_[EFFECTS] = {};
    float busL_[kChunk], busR_[kChunk], retL_[kChunk], retR_[kChunk];
    bool ducking() const;
    Duck duck_;
    FxPunch punch_;
    FxTone tone_;   // the mix's LOW, MID and HIGH
    void layMix(const app::FxSettings& fx, uint8_t off, const float by[app::kMixTargets]);
    MixGrit grit_;
    void bowTails(const float* env, float* l, float* r, int n) const;
    LowCut cut_, mono_, keep_;   // the mix's LOW CUT, MONO LOW, and what KEEP LOW leads round PUNCH
    float tails_ = 0.0f, tailsNow_ = 0.0f;   // TAILS as set, and at the end of the last piece
    Ramp into_;               // INTO REVERB, as a gain on what DELAY gave back in this block
    float duckAmt_[kSounds] = {}, duckWas_[kSounds] = {};   // each lane's PUMP now, and at the end of the last piece
    int8_t duckKey_ = 0, only_ = -1;
    uint32_t (*cyc_)() = nullptr;
    Cycles* cycles_ = nullptr;
    void wantStrip(int p);
    void playStrip(int p, float* l, float* r, int n);
    void playPan(int p, float* l, float* r, int n);
    lane::LaneStrip::Law stripLaw_ = {};
    bool flat_ = false;       // flatStrips
    uint32_t strips_ = 0;   // a bit per lane: its strip has something to do
    lane::LaneRack* rack_ = nullptr;   // made in init (LaneRack's operator new says where)
    lane::LaneScope* scope_ = nullptr;   // on the heap (SDRAM on the board)
    bool scoped_ = false;
    uint32_t* laneLines_ = nullptr;
    int laneLinesN_ = -1;            // -1: nobody handed any
    uint32_t* ownLines_ = nullptr;   // 1.5 MB of SDRAM on the board, taken before the samples' share is sized
    void aim(int p, int e, float v) { send_[p][e].set(v); if (v > 0.0f || send_[p][e].cur != 0.0f) open_[e] |= 1u << p; }
    uint32_t open_[EFFECTS] = {};    // a bit per part whose send is not at rest at 0: only those are looked at
    uint32_t heard_ = 0;
};

}  // namespace fx

#endif
