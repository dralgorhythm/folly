#ifndef __AUDIO_INSTRUMENT_H
#define __AUDIO_INSTRUMENT_H

#include <stdint.h>

#include "core/capacity/Voices.h"
#include "app/CostBridge.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/LockShelf.h"
#include "app/Sequencer.h"
#include "app/Transport.h"
#include "audio/AheadLoad.h"
#include "audio/AudioRenderer.h"
#include "audio/Resolver.h"
#include "audio/Sampler.h"
#include "audio/Sounds.h"
#include "cost/Governor.h"
#include "audio/Loudness.h"
#include "fx/FxLimit.h"
#include "fx/FxSection.h"
#include "audio/VoicePool.h"
#include "audio/ChordCap.h"
#include "audio/EngineLanes.h"
#include "audio/Movers.h"
namespace engines {
struct EngineDesc;
}
#include "midi/Echo.h"
#include "midi/MidiOutRing.h"
#include "midi/MidiTypes.h"

// The whole instrument behind the audio interrupt: parts, sequencer, live MIDI, the mix, one degrade ladder and its
// governor. No HAL: the board passes in the load, the clocks and the sockets.
namespace audio {

// A bit per cost::Action applied to a part.
using ActionMask = uint16_t;
class Instrument : public AudioRenderer, public app::NoteSink {
   public:
    // Allocates (SDRAM on the board): call before the audio starts.
    void init(double sampleRate, app::Project& pj, app::Transport& tp, const app::SampleLib& lib);
    ~Instrument() override;
    // `fn`: the share of the last block's budget rendering took (0..1+)
    void setLoadSource(float (*fn)()) { loadFn_ = fn; }
    // For DBOY_AUDIO_AHEAD. The load source must then give AheadLoad::block(), `steady` AheadLoad::steady().
    void setAhead(float (*steady)()) {
        steadyFn_ = steady;
        onceLoad_ = kUnitLoad * AheadLoad::kOnce;
    }
    // A PRISM lane recompiles when their gen() moves.
    void setBanks(const WaveBanks* banks);
    // What Folly hears, for engines with kReadsStrip: call after init. Nothing is heard while nobody feeds it.
    // `late`: samples from what the song does to when the strip hears it by the line input. A lane is heard at once.
    // Main loop, the audio held. Null: listens() says no.
    void setStrip(const Strip* strip, int late = 0);
    // Main loop: some lane plays what Folly hears, so the host must feed the strip. Not while a song is rendered.
    bool listens() const;
    // Main loop: which lane the strip is fed from, before its effects, sends and LEVEL. -1: none. A lane that plays the
    // strip is silence there.
    void hearLane(int lane) { heardLane_ = (int8_t)lane; }
    const float* heardLane() const override { return tapped_ ? tap_ : nullptr; }
    // Main loop: the gain from what it hears to the outputs
    float heardGain() const { return heardLane_ < 0 ? 1.0f : fader(heardLane_) * main_; }
    int hearsLane() const { return heardLane_; }
    void giveTake(LaneTake* take) override { take_ = take; }
    void laneGoesOut(bool yes) override { goesOut_ = yes; }
    int hears() const { return pj_->hears - 1; }   // main loop: what the song asks hearLane for. -1: the line input
    int lineGain() const { return pj_->lineGain; }   // and how: the hosts' keepListening
    int lineSide() const { return pj_->lineSide; }
    void setClockMs(uint32_t (*fn)()) { msFn_ = fn; }
    // `in`: the UART fills it, every block drains it first. `out`: called from the audio interrupt; queues a whole
    // message or returns false, and must always take a note-off while fewer than 64 notes are out (midi/MidiOutRing.h).
    void setMidi(midi::SpscQueue<64>* in, bool (*out)(const uint8_t* bytes, int n)) {
        midiIn_ = in;
        midiOut_ = out;
    }
    // To the main loop (Ui::midiControl): the messages midi::ControlMap names, never given to a lane. Null: dropped.
    void setControlOut(midi::SpscQueue<64>* q) { ctlOut_ = q; }
    // Notes on the CHORDS ON channel, or with `all` on every channel, go to the control queue and play no lane.
    // chordKeys: a bit per note held so.
    void setChordKeys(bool all) { chordAll_ = all; }
    void chordKeys(uint32_t down[4]) const {
        for (int i = 0; i < 4; ++i) down[i] = chordDown_[i];
    }
    // Main loop, after a project load: empties delay lines and reverb tails. The interrupt skips the effects meanwhile
    // (a few ms).
    void clearFx(bool sameSong = false);   // the same song goes on: its AMPs keep the level they learned
    const fx::FxSection& effects() const { return fx_; }
    fx::FxSection& effects() { return fx_; }   // for the browser's A/B; settings go through apply()
    bool fxFault() const { return fx_.fault(); }   // the main loop must then call clearFx()
    // times a lane's voices were ended by EngineLanes::endGone; should be 0
    uint32_t voicesGone() const { return lanes_ ? lanes_->goneEnded() : 0; }
    // The part on screen plays the notes of a channel no lane uses.
    void setLivePart(int part) { livePart_ = part; }
    const VoicePool& voicePool() const { return voicePool_; }
    const SamplerPool& samplerPool() const { return samplerPool_; }

    // AudioRenderer (audio interrupt)
    void beginBlock() override;
    BarNow barNow(int frames) const override;
    void render(float* left, float* right, int frames) override;

    // app::NoteSink (called by the sequencer inside render)
    int32_t noteOn(const app::NoteStart& n, int offset) override;
    uint8_t reserveAhead(int lane, const app::Lock* locks, int n) override;
    void releaseAhead(uint8_t handle) override;
    int aheadHeld() const;   // tests
    void noteOff(int part, int32_t handle, int offset) override;
    // a sampler's hit took its values at its start
    void keepSounding(uint32_t sounds) override {
        for (; sounds; sounds &= sounds - 1) lanes_->keepPatch(__builtin_ctz(sounds));
    }
    void sliceCut(int part, int lane) override { sampler_[part].cut(lane + 1); }
    // for the step's length
    void fxSet(int lane, int part, const app::Lock* locks, int n, uint32_t token, int offset) override;
    void fxRelease(int lane, uint32_t token, int offset) override;
    void fxReleaseAll() override;

    // ---- requests from the main loop: a lock-free queue the interrupt drains
    void auditionSample(int sample);
    void auditionSlice(int sample, int slice);   // the project must have sliced it
    // ---- a sound on trial: main loop, under an AudioHold.
    // From the block after next `part` plays it, held notes too; the project is never written. A lane with nothing to
    // play for a beat (at once when stopped) plays three notes. Loading the same preset goes on without a break.
    // A sampler lane tries only a sampler's sound: a hit whose sample has no audio is the lane's own, and with nothing
    // to play for a beat the sample is heard by itself.
    void trySound(int part, const app::Sound& so, const app::FxSettings& fx);
    // does nothing if the preset is not read yet (presetReady)
    void previewPreset(int part, int preset);
    void trySample(int part, int sample);   // the lane's own sound with this sample. One with no audio ends the trial
    void endTrial();
    void stopAllSound();
    void stopSamplers();   // whatever reads sample memory fades out (6 ms); other synths play on
    // fades (6 ms) the sampler hits that read [lo, hi), and with `engines` every engine that plays samples
    void stopReading(const int16_t* lo, const int16_t* hi, bool engines = true);
    // The interrupt has taken every stop asked for (voices still fade, 6 ms). Wait for this before overwriting sample
    // memory.
    bool stopsTaken() const { return stopsTaken_ == stopsAsked_; }
    void setAutoDegrade(bool on) { autoDegrade_ = on; }
    // THROW: a bit per lane per send slot. The panel sets it, the next block applies it.
    void throwSend(int lane, int slot, bool on) {
        if (lane < 0 || lane >= app::kSounds || slot < 0 || slot >= cap::kSendSlots) return;
        const uint32_t bit = 1u << lane;
        throwWant_[slot] = on ? (throwWant_[slot] | bit) : (throwWant_[slot] & ~bit);
    }
    // MIDI's switches: a bit per send slot or lane that is OFF. The main loop sets it, the next block applies it.
    void slotOn(int slot, bool on) {
        if (slot < 0 || slot >= cap::kSendSlots) return;
        slotOffWant_ = on ? (slotOffWant_ & ~(1u << slot)) : (slotOffWant_ | (1u << slot));
    }
    void insertOn(int lane, bool on) {
        if (lane < 0 || lane >= app::kSounds) return;
        insertOffWant_ = on ? (insertOffWant_ & ~(1u << lane)) : (insertOffWant_ | (1u << lane));
    }
    // SYNC: `in` the input's level, `out` the output's pulse. Called from the audio block: be quick.
    void setSyncPins(bool (*in)(), void (*out)(bool pulse)) {
        syncIn_ = in;
        syncOut_ = out;
    }
    void setClockInput(bool on) { clockIn_ = on; }   // Off in a browser, or PLAY would wait for a clock that can't come
    // Memory for the lanes' effects: call before init, or init takes it. 0: every lane plays dry.
    void setLaneLines(uint32_t* lines, int n) { fx_.setLaneLines(lines, n); }
    // A render: only this lane is heard (-1: all). The sequencer still plays every lane, so its chances fall the same.
    void setOnlyLane(int lane) {
        onlyLane_ = lane;
        fx_.setOnly(lane);
    }
    // no note starts at the MIDI socket; incoming MIDI is dropped but for the end of a note THRU passed on
    void setRendering(bool on) { rendering_ = on; }
    bool rendering() const { return rendering_; }
    bool autoDegrade() const { return autoDegrade_; }
    void reseed() {
        if (seq_) seq_->reseed();
    }
    const app::HitRing* hitRing() const { return ring_; }   // read under an AudioHold
    app::MoverNow moverNow(int lane, int i) const { return movers_.view(lane, i); }
    float slotLevel(int lane, int record, int k) const { return fx_.laneLevel(lane, record, k); }
    float slotSweep(int lane, int record) const { return fx_.laneSweep(lane, record); }
    // not the ones the player switched off
    uint8_t slotsResting(int lane) const { return (uint8_t)(fx_.lanes().resting(lane) & ~offOf(lane)); }
    // -1..1, from the last block. Any thread: one word, a block stale at worst.
    float listenOut(int lane, int point) const {
        if (lane >= 0 && lane < cap::kLanes && point >= 0 && point < cap::kListenPoints)
            return mod_[lane].listen[point];
        (void)lane;
        (void)point;
        return 0.0f;
    }
    // 0..1 of full scale. Asking keeps the meters running for kMeterRest; they cost a pass over every sounding lane.
    float laneLevel(int lane) {
        meterAsked_ = true;
        return lane >= 0 && lane < app::kSounds ? laneLevel_[lane] : 0.0f;
    }
    // Runs only while asked, as the meters do.
    const int16_t* laneScope(int lane, int& head) {
        fx::lane::LaneScope* s = scopeOf(lane);
        return s ? s->ring(lane, head) : nullptr;
    }
    float laneLoud(int lane) {
        fx::lane::LaneScope* s = scopeOf(lane);
        return s ? s->loud(lane) : 0.0f;
    }
    app::MixNow mixNow() const {
        return {1.0f - fx_.duckLevel(), fx_.compHeld(),
                fx_.asleep(fx::FxSection::REVERB) ? 0.0f : fx_.tailPeak(fx::FxSection::REVERB)};
    }
    // under an AudioHold
    bool worldView(int slot, worlds::SlotView& out) const {
        if (!seq_ || slot < 0 || slot >= cap::kWorldSlots) return false;
        seq_->worldView(slot, out);
        return true;
    }

    // ---- the main loop
    // Call every pass. Compiles the patch of each lane whose next step starts locked notes, for the interrupt to copy.
    // Used only if the locks and the sound's generation still match; else the interrupt builds its own (counted as
    // late).
    void prebuild();
    // Call once a pass, after what the pass turned: the interrupt then compares only what this names for kWatchHolds
    // blocks. Without it, it looks for itself, a few sounds a block (findMoved).
    void watch();
    // (tests, after a block) moved, but the next block won't look: a bit a sound, and Resolver::kFx
    uint32_t unnamed() const {
        const bool all = wasStep_ || found_ || syncAll_ || res_.laid() || nev_ > 0 || binding_ > 0 ||
            tp_->temp.spread || tp_->temp.gliding;
        const uint32_t m = fxHoldReq_ ? res_.moved() & ~Resolver::kFx : res_.moved();
        return all ? m & Resolver::kFx : m & ~((told_ | tp_->knobs.touched) & ~Resolver::kFx);
    }
    void lookEverywhere(bool on) { everywhere_ = on; }   // tests
    struct AheadCounts {
        uint32_t used = 0, late = 0;   // prebuilt; built in the interrupt
    };
    const AheadCounts& aheadCounts() const { return ahead_; }

    // ---- status for the UI: any thread, a word each
    int activeVoices(int part) const { return active_[part]; }
    // Where the block's cycles go; 0 without a counter. The interrupt writes the sums; a torn read is harmless in a
    // statistic.
    struct SectionCycles {
        uint64_t part[app::kSounds] = {}, sampler = 0, fx = 0, seq = 0, patchSum = 0, noteOnSum = 0;
        // builds: the starts that compiled their own patch
        uint32_t blocks = 0, starts = 0, builds = 0, noteOnMax = 0, patchMax = 0;
    };
    void setCycleCounter(uint32_t (*fn)()) {   // call after init, which makes the sequencer
        if (fn && !worst_) worst_ = new WorstBlock;
        cyclesFn_ = fn;
        fx_.setCycleCounter(fn);
        if (seq_) seq_->setCycleCounter(fn);
    }
    const app::Sequencer* sequencer() const { return seq_; }
    void resetSequencerWorst() {
        if (seq_) seq_->resetWorstCycles();
    }
    const SectionCycles& sectionCycles() const { return sec_; }
    // The dearest block since resetWorstBlock().
    struct WorstBlock {
        SectionCycles sec;
        fx::FxSection::Cycles fx;
        uint64_t total = 0;
    };
    const WorstBlock& worstBlock() const {
        static const WorstBlock kNone;
        return worst_ ? *worst_ : kNone;
    }
    void resetWorstBlock() {
        if (worst_) worst_->total = 0;
    }
    // ---- the block clock. Any thread but the audio interrupt: the block whose span holds `cycles`, and the sample in
    // it in `frame`. Before two blocks, or without a cycle counter: the current block and frame 0.
    uint32_t blockAt(uint32_t cycles, uint16_t* frame) const;
    // For DBOY_AUDIO_AHEAD: the cycle a block starts at. Null: the render's own start.
    void setBlockStart(uint32_t (*fn)()) { blockStartFn_ = fn; }
    uint32_t blocks() const { return bc_.n; }
    float cpuLoad() const { return governor_.smoothedLoad(); }
    int degradeLevel() const { return level_; }
    const app::Ladder& ladder() const { return ladder_; }
    // a voice unit's load: the budget's plain voices take the board from idle, 3.9%, to 85% (CostTable.h)
    static constexpr float kUnitLoad = (0.85f - 0.039f) / (float)cost::kVoiceBudget;
    static constexpr int kTraceLevels = 8;   // the last also counts any deeper
    // DBOY_SEQ_CYCLES builds only
    struct LevelTrace {
        uint32_t changes = 0;
        int deepest = 0;
        uint32_t blocks[kTraceLevels] = {};
    };
    const LevelTrace& levelTrace() const { return trace_; }
    void resetLevelTrace() { trace_ = LevelTrace{}; }
    float peak(int ch) const { return peak_[ch]; }
    void clearPeaks() { peak_[0] = peak_[1] = 0.0f; }

   private:
    // Each allocation of a slot gets a new generation; an event or a handle with an older one does nothing.
    struct Note {
        bool used = false, live = false;
        uint16_t gen = 0;
        int8_t midi = 0, voice = -1;
        uint64_t group = 0;
        uint32_t order = 0;
        uint32_t at = 0;   // a live note's sample, any other's tick (a strummed chord shares it)
    };
    static constexpr int kNotes = 24;
    static constexpr int32_t kLaneTag = 1 << 30;   // set in an engine-lane note's handle, clear in a sampler hit's
    struct EvHead {
        uint8_t on = 0, part = 0, note = 0;   // note: index into notes_[part]
        uint8_t live = 0;   // a key, MIDI or a preview: it has no tick, so DRIFT draws from the lane's clock
        uint16_t gen = 0;
        int16_t offset = 0;
        core::Tick tick = 0;
        float vel = 0.0f;
        uint8_t nLocks = 0;
        uint8_t hand = 0;
        uint8_t value = 0;   // NoteEvent::value
        uint8_t rest = 0;   // unused: whole words are copied by less code
    };
    static_assert(sizeof(EvHead) == 20, "a block copies dozens of these");
    struct Ev : EvHead {
        // only the first nLocks are set or copied: a block can queue dozens
        app::Lock locks[app::kLocksPerStep];
        Ev() {}
        Ev(const Ev& o) { *this = o; }
        Ev& operator=(const Ev& o) {
            EvHead::operator=(o);
            for (int i = 0; i < o.nLocks; ++i) locks[i] = o.locks[i];
            return *this;
        }
    };
    struct Req {
        uint8_t type, part;
        int16_t a;
    };
    enum : uint8_t { ReqAudition = 1, ReqStop, ReqStopSamplers, ReqAuditionSlice, ReqStopReading };
    struct MidiHeld {
        bool used = false;
        uint8_t ch = 0, note = 0, part = 0;
        bool engine = false;
        int32_t handle = -1;   // a sampler hit's, an engine-lane note's slot, or sendOn()'s (sent)
        uint16_t gen = 0;
        bool sustained = false;   // key up, held by the pedal
        bool kept = false;   // REC wrote it; its length is to come
        bool sent = false;   // only passed on to another machine
        int8_t pitch = 0;
    };
    // A note sent out, so its end goes where it went even if the table changes. The slot stays taken until the
    // sequencer ends the note, also after STOP has sent the note-off (`flushed`): reused sooner, the old note's end
    // would end the new one.
    struct MidiSent {
        bool used = false, flushed = false;
        uint8_t ch = 0, note = 0;
        bool passed = false;   // a key's: proves no loop (midi/Echo.h)
    };
    static constexpr int kMidiSent = midi::kMaxNotesOut;   // the out ring keeps room for all their note-offs
    static_assert(kMidiSent < 64, "a sent note's slot + 1 must fit the handle's 6 bits");
    static constexpr int kSentShift = 23;   // bits 23..28: the sent note's slot + 1
    static constexpr int32_t kNoInternal = 1 << 29;   // the note was only sent out
    struct PreviewNote {
        uint64_t at = 0, off = 0;
        int8_t midi = -1;
        int8_t slot = -1;
        uint16_t gen = 0;
        uint8_t state = 2;   // 0 waiting, 1 sounding, 2 done
    };

    void takeRequests();
    void takeMidi();
    void leaderStops();
    void fromTheTop();
    void locate(uint32_t step);
    bool songOver() const;
    void goOn();
    void midiNoteOn(int ch, int note, int vel);
    void midiNoteOff(int ch, int note);
    void keepKey(MidiHeld& m, int vel, int pitch);
    int sendOn(const app::NoteStart& n, bool passed = false);   // a sent-note slot + 1, or 0. `passed`: a key's
    void sendOff(int slot);
    void sendAllOff();
    // The ladder `level` rungs up. actions: the last is the shared effects'.
    struct Taken {
        cost::PartState sound[app::kSounds];
        ActionMask actions[app::kSounds + 1];
    };
    void takenAt(int level, Taken& out);
    uint32_t slotMoved_[cap::kLanes] = {};   // what a mover holds off its knob (MoverSum::slots)
    uint8_t slotOpened_[cap::kLanes] = {};
    uint32_t slotsMoved_ = 0;   // set since syncParts last costed them
    void findMoved();
    void syncParts();
    void laySlots();
    uint32_t panAfter_ = 0;
    uint32_t slotsOff_ = 0;   // the playing Ground's laneFxOff, as laid
    uint8_t offOf(int lane) const { return (uint8_t)(slotsOff_ >> (lane * cap::kLaneFx) & ((1u << cap::kLaneFx) - 1)); }
    void setLaneFx(int lane, const fx::lane::Settings& s) {
        if (memcmp(&s, &fx_.lanes().settings(lane), sizeof s)) {
            fx_.setLane(lane, s);
            slotsMoved_ |= 1u << lane;
        }
    }
    uint32_t slotsDue_ = 0;   // set when slots or movers moved
    int allocNote(int part, int midi, bool live);   // -1: none
    bool queue(const Ev& e);
    void startLaneNote(const Ev& e);
    void hear(int sample, int slice);   // by itself. slice -1: all of it
    bool trialHit(const app::NoteStart& ns, const app::Lock* locks, int nLocks, int pitch, SampleHit& hit);
    void dropSurplusStarts();
    void endLaneNote(int part, int note, int gen = -1);
    void endPreview();
    void stopSamples();
    void endSampleEngines();
    void renderLanes(int from, int to);
    uint32_t enginesGoing();
    void ringsOn(int p);
    void setStrip(int p, const int16_t* colour);   // tone, corners and COMP
    void keepLast(int frames);
    void toOthers(const app::NoteStart& ns, const app::Lock* locks, int nLocks, int offset);
    void choke(int part, int group);
    void renderSamplers(int frames);
    void trimNotes(int part, int most);
    int slideMs(int part) { return res_.colour(part)[engines::colour::SLIDE]; }   // a step's lock holds
    bool maySlide(int part) const;
    // Samples late a note ends on a lane that may slide: two touching notes can round a sample apart, and the first
    // must still be held.
    static constexpr int kTouch = 2;
    bool slideNote(int part, Note& n);   // a held note glides to `n` and becomes it: `n` is not struck
    void countStart(uint32_t onCycles, uint32_t patchCycles, bool built);
    bool push(const Req& r);

    app::Project* pj_ = nullptr;
    app::Transport* tp_ = nullptr;
    const app::SampleLib* lib_ = nullptr;
    app::Sequencer* seq_ = nullptr;
    // an outside clock's, the playing Ground's or the project's
    int bpm() const { return seq_ ? seq_->bpm() : pj_->bpm; }
    app::HitRing* ring_ = nullptr;   // heap (20 KB, SDRAM)
    volatile int onlyLane_ = -1;
    volatile bool rendering_ = false;
    void runClock();
    void clockTick();
    void addExtStep();
    void releaseHeld(MidiHeld& m);
    uint32_t stamp() const;
    void sendByte(uint8_t b, bool passed = false);
    void pulseTick(uint32_t n, uint32_t frames);
    bool hears(app::Wire w) const;
    bool clockRuns() const { return sinceTick_ < (uint32_t)(sr_ / 4); }   // the slowest clock ticks every 63 ms
    int mayLead() const;
    void leadBy(int source);
    void hearPulses();
    bool follows();
    bool (*syncIn_)() = nullptr;
    void (*syncOut_)(bool) = nullptr;
    uint16_t sustain_ = 0;   // pedals down (bit 0: channel 1)
    uint32_t tick_ = 0, outTicks_ = 0, sinceTick_ = 0x10000000u, sincePulse_ = 0, pulsePeriod_ = 0, beatFrames_ = 0,
             beatTicks_ = 0;
    uint32_t pulseAt_ = 0;
    // SYNC under four pulses a beat: samples to the next step, and the steps still to fall
    int32_t nextIn_ = 0, restIn_ = 0;
    // samples the pulse out is still up; at 48 a beat, samples to the tick's second one
    int32_t pulseLeft_ = 0, halfOut_ = 0;
    uint32_t pulseWide_ = 0, pulsesDue_ = 0;   // the next pulse's length, and the pulses not out yet
    bool pulseUp_ = false;
    uint32_t idle_ = 0;   // ticks since STOP, for PULSES OUT ALWAYS
    float idleAt_ = 0.0f;
    uint32_t runSeen_ = 0;
    double outAt_ = -1.0;   // the next tick out, on the sequencer's clock; under 0: not known yet
    uint32_t outRun_ = 0;
    uint32_t pulsesIn_ = 0, endsHeard_ = 0;
    bool outOn_ = false;   // START or CONTINUE sent to the next machine, no STOP since
    bool syncHigh_ = false, socketHigh_ = false, wasPlaying_ = false, fxRuns_ = false, tickSeen_ = false,
         clockIn_ = false, runOn_ = false;
    int source_ = 0;   // 0 Folly, 1 the MIDI clock, 2 the pulses
    uint32_t blockFrames_ = 32;
    void setFollowed(int bpm);
    void clockReset();
    void chainRun();
    double sr_ = 44100.0;
    float (*loadFn_)() = nullptr;
    float (*steadyFn_)() = nullptr;   // null: every block has only its own time
    float onceLoad_ = kUnitLoad;
    uint32_t (*msFn_)() = nullptr;

    const WaveBanks* banks_ = nullptr;
    uint32_t banksSeen_ = 0;
    void hearStrip(int frames);
    void tellFound(uint32_t lanes);
    void tapLane(int lane, float* left, float* right, int frames);   // and plays a take of it into the sum
    volatile int8_t heardLane_ = -1;
    LaneTake* take_ = nullptr;
    bool tapped_ = false, goesOut_ = true;
    uint16_t loudFrom_ = 0;   // lanes whose loudness a mover follows: here it fills a gap
    float outShare_ = 1.0f;   // of the heard lane
    const Strip* strip_ = nullptr;
    uint32_t stripEnd_ = 0, stripAt_ = 0, toldAt_ = 0;
    int late_ = 0;
    float bar_ = 0.0f, beatWas_ = 0.0f;   // samples a bar, set on its line; the last block's beat in it
    VoicePool voicePool_;
    EngineLanes* lanes_ = nullptr;   // made in init (DTCM on the board, 20 KB)
    engines::ModIn mod_[app::kSounds] = {};
    uint32_t laneGen_[app::kSounds] = {};   // moves with a sound's values or the banks: its lane recompiles
    uint32_t parted_ = 0;   // lanes with a note that moves apart
    uint32_t movable_ = 0;
    uint32_t moving_ = 0;   // in the last block (bit kMixLane: the mix)
    core::Tick moverTick_ = 0;   // where a stopped song's waves stand
    float moverPart_ = 0.0f;
    float wheelBend_[app::kSounds] = {}, moverBend_[app::kSounds] = {};   // octaves, summed for the lane
    float duckMoved_[app::kSounds] = {};
    uint16_t lastBarPos_ = 0;   // a fall is a bar line
    bool barPosValid_ = false;
    void updateMovers(int frames);
    void hearLanes(int frames);
    void findGuides(bool any);   // lanes whose loudness a mover wants
    bool guides(int p) const;   // a stem's lane or the mix follows how loud it is
    void readForMovers(MoverHost::Block& b, int frames);
    void updateMixMovers(MoverHost::Block& b);
    void layBend(int p);
    void moverHit(int p, const app::NoteStart& ns);
    void layDuck(int p);
    void moveMix(uint8_t rests);
    void ctlBend(int p, float v);
    void ctlWheel(int p, float v);
    void ctlPressure(int p, float v);
    SamplerPool samplerPool_;
    Sampler sampler_[app::kSounds];
    Sampler audition_;
    sounds::Table locked_;
    // What the spare patch was built from. state: 0 none, 1 the main loop is writing it, 2 ready. The interrupt reads
    // it only at 2, and it can't change meanwhile: the main loop can't run inside the interrupt. engine: a lane can be
    // rebound without a new generation, so never copy a patch made for another row.
    struct Ahead {
        volatile uint8_t state = 0;
        uint8_t n = 0;
        uint32_t gen = 0;
        const engines::EngineDesc* engine = nullptr;
        app::Lock locks[app::kLocksPerStep];
    };
    Ahead aheadOf_[app::kSounds];
    AheadCounts ahead_;
    // Two steps in flight per lane: the sounding one and the one read ahead. Audio interrupt only.
    app::LockShelf<cap::kLanes * 2> reserved_;
    sounds::Table aheadTable_;   // main loop only
    bool aheadFits(int p, const app::Lock* locks, int n) const;
    core::UnitId type_[app::kSounds];
    static constexpr core::UnitId kTypeUnset = 0xFFFF;
    Note notes_[app::kSounds][kNotes];
    uint32_t noteOrder_ = 0;
    Ev ev_[kChordNotes];
    int lateEnds_ = 0;   // ends kTouch carried over
    int nev_ = 0;   // between blocks: the starts that wait
    float startRoom_ = 1e9f;   // voice units this block's starts may cost; no limit without a load source
    float startsCost_ = 0.0f;   // what the last block's starts took, once
    float waitUnits_ = 0.0f;   // what the waiting notes will add
    // units: effects asleep, and the section's cost in the last two blocks
    float fxAsleep_ = 0.0f, fxUnits_ = 0.0f, fxWas_ = 0.0f;
    float stepUnits_ = 0.0f;   // the dearest recent step line
    uint32_t blockFrom_ = 0;
    int samplersIn_ = 0;
    float spentUnits(int queued, float changed, float* stays);
    float stays(int part, float voice) const;
    int rungsFor(float load) const;
    int nextLevel(int goal, float load);
    int waitBlocks_ = 0;   // blocks in a row that ended with a note waiting
    int laneWait_ = 0;   // blocks the next detail rung has waited
    bool wasStep_ = true;
    bool lookedAhead_ = false;   // the last block compared every sound for this one's line
    bool everywhere_ = false;
    bool found_ = false;   // a sound moved that nobody named
    bool looked_ = true, landed_ = false;   // findMoved has sounds to go through; another song or kit came in
    uint32_t moved_ = 0;
    static constexpr uint8_t kWatchHolds = 32;   // blocks, 23 ms: a slow pass of the main loop
    volatile uint8_t watched_ = 0;   // watch() sets it, the interrupt counts it down; 0: it looks for itself
    volatile uint32_t told_ = 0;   // watch() adds, the interrupt clears: sounds to look at, and Resolver::kFx
    int seenGoal_ = -1;
    static constexpr int kBinding = 2;   // blocks a note waits when its step line changed the sounds
    int binding_ = 0;
    uint8_t soundsFrom_ = 0;   // landings, as last seen

    // With no effect in use the parts sum straight into the output; otherwise each has its own buffers, which the
    // section mixes. The board's block (I2S_BLOCK_SIZE 32): a longer render goes in pieces.
    static constexpr int kFxFrames = 32;
    float tap_[kFxFrames];   // heardLane()
    fx::FxSection fx_;
    int duckSource_ = 0;   // as of the last syncParts()
    uint32_t duckSound_ = 0;
    void duckStart(int offset);
    float partL_[app::kSounds][kFxFrames], partR_[app::kSounds][kFxFrames];
    // lanes whose engine goes at the next block; last_: their last samples
    uint32_t leaving_ = 0;
    float last_[app::kSounds][2] = {};
    float* outL_[app::kSounds] = {};
    float* outR_[app::kSounds] = {};
    volatile uint8_t fxHoldReq_ = 0, fxHoldAck_ = 0;
    volatile uint32_t throwWant_[cap::kSendSlots] = {};   // written by the panel only
    volatile uint32_t slotOffWant_ = 0, insertOffWant_ = 0;   // written by the main loop only
    uint32_t slotOffOn_ = 0, insertOffOn_ = 0;
    void laySwitches();
    midi::SpscQueue<64>* ctlOut_ = nullptr;
    bool chordNote(const midi::Event& e);
    volatile bool chordAll_ = false;   // written by the main loop
    volatile uint32_t chordDown_[4] = {};   // written by the interrupt
    uint32_t throwOn_[cap::kSendSlots] = {};   // interrupt only
    bool mixDue_ = false;   // the section must take the mix movers' values, or let go of them
    bool useFx_ = false;
    uint32_t struck_ = 0;
    uint32_t soundAt_[app::kSounds] = {};
    static constexpr uint32_t kTogether = 1323;   // samples, 30 ms: keys this close are one chord
    uint32_t heardRun_ = 0;
    bool hearsNotes() const { return fx_.lanes().timed(); }
    app::Follow followOf(int lane, int role) const;
    // a lane that struck in this block did so after the change
    void forgetNotes(uint32_t lanes) {
        for (int p = 0; p < app::kSounds; ++p)
            if (((lanes & ~starts_) >> p) & 1u) fx_.forget(p);
    }
    void tellNote(int p, int midi, uint32_t at, uint32_t within);
    void tellHit(int p, const SampleHit& hit, uint32_t at, uint32_t within);
    uint32_t starts_ = 0;   // for the lanes' effects, told once each (struck_ may stand for two blocks)
    uint32_t sounding_ = 0;
    uint32_t wrote_ = ~0u;   // lanes whose buffers may hold more than zeros

    app::Ladder ladder_;
    uint32_t ladderSig_ = 0;
    cost::Governor governor_;
    int level_ = 0;
    uint8_t shedColour_[app::kSounds] = {}, shedEngine_[app::kSounds] = {};   // rungs taken
    uint8_t cap_[app::kSounds];
    Resolver res_;
    uint8_t seenAmp_[app::kSounds];
    uint8_t seenHeld_ = 0;
    cost::PartDesc desc_[app::kSounds];
    uint32_t owed_ = 0;   // desc_ has no price of it yet
    uint8_t seenFx_ = 0xFF;
    uint32_t seenIdle_ = ~0u;
    int seenLevel_ = -1;
    uint32_t colourLaid_[app::kSounds] = {};   // what a step's lock holds (bit: colour::Param)
    void recolour();
    bool syncAll_ = true;   // every sound, moved or not
    bool autoDegrade_ = true;
    LevelTrace trace_;

    // The main loop writes the half not playing and asks; the block after next takes it. The one between keeps its
    // lanes' last samples, so a note that ends with its engine fades from there.
    struct Trial {
        alignas(4) app::Sound sound;
        app::FxSettings fx;
    };   // aligned: Resolver::lay reads it by words
    enum : uint8_t { kTrialRests, kTrialAsked, kTrialKept };
    Trial trial_[2];
    uint8_t trialAt_ = 0, trialStep_ = kTrialRests;
    int8_t trialOn_ = -1, trialNext_ = -1;   // the lane that plays it, and the one asked for (-1: none)
    int8_t trialShift_ = 0;   // semitones: loading it will move the lane's ROOT
    // once loaded, the ROOT itself has moved
    int trialNote(int p, int midi) const {
        return p == trialOn_ && pj_->sounds[p].preset != trial_[trialAt_].sound.preset
            ? app::clampi(midi + trialShift_, 0, 127)
            : midi;
    }
    const app::Sound& sound(int p) const { return p == trialOn_ ? trial_[trialAt_].sound : pj_->sounds[p]; }
    // then its steps' locks name another engine's knobs
    bool otherEngine(int p) const { return sound(p).engine != pj_->sounds[p].engine; }
    void placeFx(int frames);   // for lane effects that keep time with the song
    void takeTrial();
    int previewPart_ = -1;   // -1: none
    int16_t seenTrim_[app::kSounds] = {};
    float laneGain(int p, const int16_t* colour) const;
    PreviewNote preview_[3];
    uint64_t clock_ = 0;

    Req q_[32];   // main loop -> audio interrupt
    volatile uint32_t qHead_ = 0, qTail_ = 0;

    midi::SpscQueue<64>* midiIn_ = nullptr;
    bool (*midiOut_)(const uint8_t*, int) = nullptr;
    midi::Echo echo_;
    bool outOnly(int lane) const { return pj_->sounds[lane].out.plays == app::PLAYS_OUT; }
    void keyOut(int lane, int ch, int note, int vel, int pitch);
    void tellPatch(int lane);
    MidiHeld* heldPlace(int ch, int note);
    void ctlOnward(int lane, const midi::Event& e);
    void letGo();
    void restThru();
    void startsTurned();
    void lateStart(uint32_t tick);
    bool ledStill(int source) const;
    int patchOf(int lane) const;
    bool ownPatch(const midi::Event& e) const;
    bool backIn_ = false;   // this message has come back
    uint8_t patches_[app::lim::kMidiCh.hi] = {};
    int patchLane_ = 0;
    int rateIn_ = 0;
    uint8_t hush_ = 0;
    bool thruWas_ = false;
    bool startsOut_ = false, lateStart_ = false;   // SENDS lets START out; the next machine waits for a START, on a bar
    uint16_t thruPedals_ = 0, thruBends_ = 0;   // channels THRU has left off rest
    int thruOn_ = 0;   // sent on and not ended
    uint32_t thruKeys_[16][4] = {};   // a bit a key, per channel
    bool sendOwn(const uint8_t* b, int n, bool passed = false);
    void passThru(const midi::Event& e);
    bool keysOnScreen(int ch) const;
    void sendNoteOff(int ch, int note, bool passed = false) {
        const uint8_t m[3] = {(uint8_t)(0x80 | (ch - 1)), (uint8_t)note, 0};
        sendOwn(m, 3, passed);
    }
    // the lanes' and THRU's. At most midi::kMaxNotesOut, or the out ring has no room for their ends
    int notesOut() const;
    bool soundingOut(int ch, int note, int except) const;
    volatile int livePart_ = 0;
    MidiHeld held_[32];
    MidiSent sent_[kMidiSent];

    volatile int active_[app::kSounds] = {};
    uint32_t (*cyclesFn_)() = nullptr;
    uint32_t (*blockStartFn_)() = nullptr;
    SectionCycles sec_;
    WorstBlock* worst_ = nullptr;
    void noteWorst(const SectionCycles& s0, const fx::FxSection::Cycles& f0);
    // stopReading's: written before its request, read when that is taken
    const int16_t *readLo_ = nullptr, *readHi_ = nullptr;
    volatile uint32_t stopsAsked_ = 0, stopsTaken_ = 0;
    // A hit's own level, pitch, tone and start, by the lane's DRIFT and the dice an engine lane's hit draws. DRIFT 0:
    // no draw.
    void driftHit(int part, SampleHit& h, core::Tick t);
    void loopHit(int lane, const sounds::Pages* smp, SampleHit& h);
    // moved: the clock until which a turned loop gets a short join
    struct LoopSeen {
        int16_t knob[7] = {};
        bool any = false;
        uint64_t moved = 0;
    };
    LoopSeen loopSeen_[app::kLanes];
    uint32_t smpLive_ = 0;   // stands in for a live hit's tick
    // The audio interrupt writes it under `seq` (odd while it writes); blockAt reads it.
    struct BlockStamp {
        volatile uint32_t seq = 0, n = 0, cycle = 0, period = 0, frames = 0;
    };
    BlockStamp bc_;
    void stampBlock();
    volatile float peak_[2] = {};
    fx::lane::LaneScope* scopeOf(int lane);   // asks the scope to run; null: no such lane
    volatile bool meterAsked_ = false;
    volatile float laneLevel_[app::kSounds] = {};
    int meterLeft_ = 0;   // samples still to run
    static constexpr float kMeterRest = 0.5f, kMeterFall = 0.13f;   // seconds; to 1/e (20 dB in 0.3 s)
    void meterLanes(int frames);
    void meterStarts();
    void keepTrial();
    void previewNotes(int frames);
    float partGain_[app::kSounds] = {}, partGoal_[app::kSounds] = {};
    static constexpr float kLevelMs = 10.0f;
    float main_ = 0.0f;
    void glideLevels(int frames, float main);
    // GLOB.MASTER: older projects
    float samplerFader(int p) const { return partGain_[p] * (sounds::synthPages(*pj_, p)[app::PG_GLOB][0] / 127.0f); }
    float fader(int p) const { return type_[p] == core::unit::Sampler ? samplerFader(p) : partGain_[p]; }
    float samplerGain_[app::kSounds][2] = {};
    fx::FxLimit limit_;   // after MAIN. Stays down here, so that render()'s offsets stay
    void newSong();
    void hearSong(const float* left, const float* right, int frames);
    Loudness loud_;
    float matchGain_ = 1.0f;
    int8_t matched_ = 0;
    uint8_t loudSong_ = 0;
    // Keep these last: a member after them is reached by longer code.
    MoverHost movers_;
    float mixMoved_[app::kMixTargets] = {};
};

}   // namespace audio

#endif
