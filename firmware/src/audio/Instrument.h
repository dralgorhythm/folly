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
namespace engines { struct EngineDesc; }
#include "midi/Echo.h"
#include "midi/MidiOutRing.h"
#include "midi/MidiTypes.h"

// The whole instrument behind the audio interrupt: the parts (each a synth or a sampler, as the project says), the
// sequencer that plays them, the previews the UI asks for, live MIDI notes, the mix, and one degrade ladder over all the parts walked
// by one governor (the order the MIXER's second view shows). No HAL in here: the board gives it the CPU load of each block, the host
// tests render it into WAV files.
namespace audio {

// Bitmask of cost::Action that the degrade ladder has applied to a part (1 << action).
using ActionMask = uint16_t;
class Instrument : public AudioRenderer, public app::NoteSink {
   public:
    // Allocates the engines and the tables (SDRAM on the board): before the audio starts.
    void init(double sampleRate, app::Project& pj, app::Transport& tp, const app::SampleLib& lib);
    ~Instrument() override;   // what init allocated (the board never destroys it; the host tests make hundreds)
    // The share of the last block's budget that rendering took (0..1+); the board passes the cycle counter's reading.
    void setLoadSource(float (*fn)()) { loadFn_ = fn; }
    // The sound is made one block ahead and the load control spends that block (DBOY_AUDIO_AHEAD): the load source gives AheadLoad::block(), and `steady` AheadLoad::steady() (audio/AheadLoad.h).
    void setAhead(float (*steady)()) { steadyFn_ = steady; onceLoad_ = kUnitLoad * AheadLoad::kOnce; }
    // The card's wavetable banks (audio/WaveBanks.h) the engine lanes read; a PRISM lane recompiles when their gen() moves (a bank landed or went).
    void setBanks(const WaveBanks* banks);
    void setClockMs(uint32_t (*fn)()) { msFn_ = fn; }
    // MIDI: the queue the UART fills (drained at the start of every block, so a note lands within one block) and the function that
    // sends a 3-byte message (called from the audio interrupt). Lanes play and send on their channels (Project::midi, app/MidiMap.h).
    // `out` queues whole 3-byte messages, all or none, and returns false when it did not (the socket is behind: a note-on is dropped,
    // and its note-off is then never sent). It must always take a note-off while fewer than 64 notes are out (midi/MidiOutRing.h).
    void setMidi(midi::SpscQueue<64>* in, bool (*out)(const uint8_t* bytes, int n)) { midiIn_ = in; midiOut_ = out; }
    // MIDI DIN control (#400): the messages midi::ControlMap names (PC, CC69 and the effects' CCs) go on to this queue for the main loop
    // (Ui::midiControl) instead of the lanes. None set: they are dropped.
    void setControlOut(midi::SpscQueue<64>* q) { ctlOut_ = q; }
    // A keyboard that sets the chord (design 14.6, app/ChordKeys.h): notes on the channel CHORDS ON names, or with `all` (HARMONY held) on every
    // channel, go to the control queue and play no lane. chordKeys: a bit per MIDI note held so now.
    void setChordKeys(bool all) { chordAll_ = all; }
    void chordKeys(uint32_t down[4]) const { for (int i = 0; i < 4; ++i) down[i] = chordDown_[i]; }
    // The effects (fx/FxSection.h): main loop. Empties every delay line and reverb tail after a project load (they hold the old project's
    // sound). The audio interrupt skips the effects for the moment this takes (a few ms); it returns when they are empty.
    void clearFx();
    const fx::FxSection& effects() const { return fx_; }
    fx::FxSection& effects() { return fx_; }   // the browser's effect-model A/B (web_api wb_fx_model); the project reaches it through apply()
    bool fxFault() const { return fx_.fault(); }   // an effect holds garbage: the main loop calls clearFx()
    uint32_t voicesGone() const { return lanes_ ? lanes_->goneEnded() : 0; }   // times a lane ended its voices because their sound was no number (EngineLanes::endGone): a card's log and the long play ask, and it is 0
    // The part on screen: a note on a channel no lane uses plays it.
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
    int aheadHeld() const;   // handles in use (tests: every reserve met its release)
    void noteOff(int part, int32_t handle, int offset) override;
    void keepSounding(uint32_t sounds) override { for (; sounds; sounds &= sounds - 1) lanes_->keepPatch(__builtin_ctz(sounds)); }   // (a sampler's hit has its values from its start)
    void sliceCut(int part, int lane) override { sampler_[part].cut(lane + 1); }
    // a step's effects locks (sends, the amp's knobs): the project's settings with them laid over for the step's length
    void fxSet(int lane, int part, const app::Lock* locks, int n, uint32_t token, int offset) override;
    void fxRelease(int lane, uint32_t token, int offset) override;
    void fxReleaseAll() override;

    // ---- requests from the main loop (a lock-free queue the audio interrupt drains)
    void auditionSample(int sample);
    void auditionSlice(int sample, int slice);   // one slice of a sample the project has cut
    // ---- a sound on trial (the main loop, under an AudioHold): `part` plays it in place of its own from the next block on, the song's notes and the
    // player's keys, and the project is never written. What the lane holds starts over in the new sound; a lane with nothing to play for a beat (at
    // once when stopped) plays three notes. endTrial: its own sound again. Loading the same preset then goes on without a break.
    void trySound(int part, const app::Sound& so, const app::FxSettings& fx);
    void previewPreset(int part, int preset);   // trySound with what loading the preset (read: presetReady) would make of the lane
    void endTrial();
    void stopAllSound();
    void stopSamplers();   // the sampler parts and the audition fade out (6 ms); the synth parts play on
    void stopReading(const int16_t* lo, const int16_t* hi);   // only the hits that read sample memory in [lo, hi) fade out (6 ms)
    // The interrupt has taken every stop asked for so far (and the voices are fading out, 6 ms): what may overwrite sample memory
    // waits for this.
    bool stopsTaken() const { return stopsTaken_ == stopsAsked_; }
    void setAutoDegrade(bool on) { autoDegrade_ = on; }
    // THROW (app::EngineControl::throwSend): a bit per lane per send slot, set by the panel, laid on the section at the next block
    void throwSend(int lane, int slot, bool on) {
        if (lane < 0 || lane >= app::kSounds || slot < 0 || slot >= cap::kSendSlots) return;
        const uint32_t bit = 1u << lane;
        throwWant_[slot] = on ? (throwWant_[slot] | bit) : (throwWant_[slot] & ~bit);
    }
    // MIDI's switches (app::EngineControl::slotOn, insertOn): a bit per send slot or lane that is OFF, laid on the section at the next block
    void slotOn(int slot, bool on) {
        if (slot < 0 || slot >= cap::kSendSlots) return;
        slotOffWant_ = on ? (slotOffWant_ & ~(1u << slot)) : (slotOffWant_ | (1u << slot));
    }
    void insertOn(int lane, bool on) {
        if (lane < 0 || lane >= app::kSounds) return;
        insertOffWant_ = on ? (insertOffWant_ & ~(1u << lane)) : (insertOffWant_ | (1u << lane));
    }
    // A render (SongExport): only this lane's notes and effects locks get through, -1 all of them. The sequencer still plays every lane, so its chances fall the same.
    // The SYNC sockets. `in`: the input's level; `out`: the output's pulse, on the plug's tip. Read and written from the audio block, so they must be quick
    void setSyncPins(bool (*in)(), void (*out)(bool pulse)) { syncIn_ = in; syncOut_ = out; }
    void setClockInput(bool on) { clockIn_ = on; }   // a clock can arrive here. Not in a browser: there CLOCK stays inside, or PLAY would wait for nothing
    // A lane's own effects (fx/lane/LaneFx.h). Their lines before init, for a bench that has less memory than a song may use (0: every lane plays dry); else init takes them
    void setLaneLines(uint32_t* lines, int n) { fx_.setLaneLines(lines, n); }
    void setOnlyLane(int lane) { onlyLane_ = lane; fx_.setOnly(lane); }
    void setRendering(bool on) { rendering_ = on; }   // no note starts at the MIDI socket and what comes in is dropped, but for the end of a note THRU passed on: a render is not a performance
    bool autoDegrade() const { return autoDegrade_; }
    void reseed() { if (seq_) seq_->reseed(); }
    const app::HitRing* hitRing() const { return ring_; }   // PRINT's (app/Print.h): read under an AudioHold
    // What lane `lane`'s listen point `point` got in the last block, -1..1 (a float read across threads: one word, a block stale at worst).
    app::MoverNow moverNow(int lane, int i) const { return movers_.view(lane, i); }
    float slotLevel(int lane, int record, int k) const { return fx_.laneLevel(lane, record, k); }
    float slotSweep(int lane, int record) const { return fx_.laneSweep(lane, record); }
    uint8_t slotsResting(int lane) const { return (uint8_t)(fx_.lanes().resting(lane) & ~offOf(lane)); }   // (not the ones the player switched off)
    float listenOut(int lane, int point) const {
        if (lane >= 0 && lane < cap::kLanes && point >= 0 && point < cap::kListenPoints) return mod_[lane].listen[point];
        (void)lane; (void)point;
        return 0.0f;
    }
    // Lane `lane`'s level in the mix, 0..1 of full scale, falling 20 dB in 0.3 s. The meters run only while someone asks (MIX is open), and stop
    // kMeterRest after the last look: they cost a pass over every sounding lane's buffer.
    float laneLevel(int lane) { meterAsked_ = true; return lane >= 0 && lane < app::kSounds ? laneLevel_[lane] : 0.0f; }
    // The sound itself (fx/lane/LaneScope.h), and what the shared effects do to it now. It runs only while someone asks, as the meters do.
    const int16_t* laneScope(int lane, int& head) { fx::lane::LaneScope* s = scopeOf(lane); return s ? s->ring(lane, head) : nullptr; }
    float laneLoud(int lane) { fx::lane::LaneScope* s = scopeOf(lane); return s ? s->loud(lane) : 0.0f; }
    app::MixNow mixNow() const { return {1.0f - fx_.duckLevel(), fx_.compHeld(), fx_.asleep(fx::FxSection::REVERB) ? 0.0f : fx_.tailPeak(fx::FxSection::REVERB)}; }
    bool worldView(int slot, worlds::SlotView& out) const { if (!seq_ || slot < 0 || slot >= cap::kWorldSlots) return false; seq_->worldView(slot, out); return true; }   // the WORLD page's: under an AudioHold

    // ---- the main loop: locked patches a step ahead (P11 #235)
    // Call every main-loop pass. For each lane whose next step starts locked notes, resolves and compiles their patch now, outside the audio
    // interrupt, which then copies it at the note's start instead of building it there. A patch is used only if the note's locks and the
    // sound's generation (Resolver) are still what it was built from; anything else builds in the interrupt as before and counts as late.
    void prebuild();
    // main loop, once a pass, after what the pass turned: the sounds and effects it moved are named to the interrupt, which then compares nothing for
    // kWatchHolds blocks. Without it the interrupt looks for itself, a few sounds a block (findMoved).
    void watch();
    // (tests, after a block: what moved in it that the next block will not look at, a bit a sound; and Resolver::kFx for effects that this one should have
    // played already)
    uint32_t unnamed() const {
        const bool all = wasStep_ || found_ || syncAll_ || res_.laid() || nev_ > 0 || binding_ > 0 || tp_->temp.spread || tp_->temp.gliding;
        const uint32_t m = fxHoldReq_ ? res_.moved() & ~Resolver::kFx : res_.moved();
        return all ? m & Resolver::kFx : m & ~((told_ | tp_->knobs.touched) & ~Resolver::kFx);
    }
    void lookEverywhere(bool on) { everywhere_ = on; }   // (tests: every sound compared in every block, for what the short way must sound like)
    struct AheadCounts { uint32_t used = 0, late = 0; };   // locked starts that took a prebuilt patch / built their own in the interrupt
    const AheadCounts& aheadCounts() const { return ahead_; }

    // ---- status for the UI (any thread; a word each)
    int activeVoices(int part) const { return active_[part]; }
    // Where the audio block's cycles go, for the CPU meter and the debug mailbox. The board hands in the cycle counter; the host leaves it null and
    // every number stays 0. Running sums, written in the audio interrupt (a word-sized tear in a statistic is harmless).
    struct SectionCycles {
        uint64_t part[app::kSounds] = {}, sampler = 0, fx = 0, seq = 0, patchSum = 0, noteOnSum = 0;
        uint32_t blocks = 0, starts = 0, builds = 0, noteOnMax = 0, patchMax = 0;   // a note start: the engine's noteOn, then its patch (builds: the
                                                                                    // starts that made their own, from locks or a preview)
    };
    void setCycleCounter(uint32_t (*fn)()) {   // after init (the sequencer is made there)
        if (fn && !worst_) worst_ = new WorstBlock;
        cyclesFn_ = fn;
        fx_.setCycleCounter(fn);
        if (seq_) seq_->setCycleCounter(fn);
    }
    const app::Sequencer* sequencer() const { return seq_; }   // its K3 split (board sessions)
    void resetSequencerWorst() { if (seq_) seq_->resetWorstCycles(); }
    const SectionCycles& sectionCycles() const { return sec_; }
    // The block whose sections took the most cycles since resetWorstBlock(): what each section took in it (blocks = 1), and the effects' split.
    // For the board session (docs/BOARD_TESTING.md): is a peak the note starts, the locks, or the effects?
    struct WorstBlock { SectionCycles sec; fx::FxSection::Cycles fx; uint64_t total = 0; };
    const WorstBlock& worstBlock() const { static const WorstBlock kNone; return worst_ ? *worst_ : kNone; }   // on the heap, with the counter
    void resetWorstBlock() { if (worst_) worst_->total = 0; }
    // ---- the block clock (S12, #133): the audio interrupt stamps each block's start, the block count and the cycle counter's reading,
    // so an input stamped with the cycle counter (board::Input, its BlockClock) can say which block it fell in and where in it.
    // Main loop (any thread but the audio interrupt). The block whose span holds `cycles` (counted as blocks(): the first block is 1) and
    // the sample inside it in `frame`. Before two blocks have run, or with no cycle counter, it answers the current block and frame 0.
    uint32_t blockAt(uint32_t cycles, uint16_t* frame) const;
    // Where a block does not start when it is rendered (AudioEngine, DBOY_AUDIO_AHEAD): the cycle to count it from. Null: the render's own start.
    void setBlockStart(uint32_t (*fn)()) { blockStartFn_ = fn; }
    uint32_t blocks() const { return bc_.n; }   // blocks begun since init
    float cpuLoad() const { return governor_.smoothedLoad(); }
    int degradeLevel() const { return level_; }
    const app::Ladder& ladder() const { return ladder_; }   // what it can take, and what each step saves
    // K6 board sessions (DBOY_SEQ_CYCLES builds only): how often the governor changed level, and the blocks spent at each level
    // A voice unit as a share of a block: the budget's plain voices take the board from idle, 3.9%, to 85% (CostTable.h)
    static constexpr float kUnitLoad = (0.85f - 0.039f) / (float)cost::kVoiceBudget;
    static constexpr int kTraceLevels = 8;   // the ladder's rungs a trace keeps apart (the last also counts any deeper)
    struct LevelTrace { uint32_t changes = 0; int deepest = 0; uint32_t blocks[kTraceLevels] = {}; };
    const LevelTrace& levelTrace() const { return trace_; }
    void resetLevelTrace() { trace_ = LevelTrace{}; }
    float peak(int ch) const { return peak_[ch]; }   // the output's peak since the last clearPeaks (the level LEDs)
    void clearPeaks() { peak_[0] = peak_[1] = 0.0f; }

   private:
    // A note on an engine lane. Every allocation of a slot gets a new generation; an event or a handle that names an older
    // generation does nothing (the slot has been reused).
    struct Note {
        bool used = false, live = false;
        uint16_t gen = 0;
        int8_t midi = 0, voice = -1;
        uint64_t group = 0;
        uint32_t order = 0;
        uint32_t at = 0;           // when it started: a live note's sample, any other's tick (the notes of a strummed chord share it)
    };
    static constexpr int kNotes = 24;
    static constexpr int32_t kLaneTag = 1 << 30;   // an engine-lane note's handle (a sampler hit's handle has this bit clear)
    // an engine-lane note event waiting for its sample inside the block
    struct EvHead {
        uint8_t on = 0, part = 0, note = 0;   // note: index into notes_[part]
        uint8_t live = 0;             // 1: a key, MIDI or a preview (no musical tick: DRIFT draws from the lane's clock)
        uint16_t gen = 0;
        int16_t offset = 0;
        core::Tick tick = 0;          // a step's hit: its tick (DRIFT's dice)
        float vel = 0.0f;
        uint8_t nLocks = 0;
        uint8_t hand = 0;             // NoteStart::hand
    };
    struct Ev : EvHead {
        app::Lock locks[app::kLocksPerStep];   // the first nLocks: the rest is neither set nor copied (a step of chords queues dozens of these in one block)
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
    // a note being played from MIDI in, so its note-off finds it
    struct MidiHeld {
        bool used = false;
        uint8_t ch = 0, note = 0, part = 0;
        bool engine = false;
        int32_t handle = -1;      // a sampler hit's handle, or an engine-lane note's slot
        uint16_t gen = 0;
        bool sustained = false;   // its key is up, and the pedal holds it
        bool kept = false;        // REC wrote it: its length is still to come
        bool sent = false;        // it only went on to another machine: `handle` is sendOn()'s
        int8_t pitch = 0;         // ... and what it plays (Sequencer::midiKeyDown)
    };
    // a note sent out, so its note-off goes to the channel and note it went out on (the table may change meanwhile)
    // A slot stays taken until the sequencer ends its note, even after STOP has already sent the note-off (`flushed`): the
    // sequencer still holds the handle, and a slot given to a new note meanwhile would be ended by the old note's end.
    struct MidiSent {
        bool used = false, flushed = false;
        uint8_t ch = 0, note = 0;
        bool passed = false;   // a key's: its end proves no loop either (midi/Echo.h)
    };
    static constexpr int kMidiSent = midi::kMaxNotesOut;   // (the out ring keeps room for all their note-offs)
    static_assert(kMidiSent < 64, "a sent note's slot + 1 must fit the handle's 6 bits");
    static constexpr int kSentShift = 23;             // a handle's bits 23..28: the sent note's slot + 1
    static constexpr int32_t kNoInternal = 1 << 29;   // the handle has only a sent note (the part did not sound)
    // one note of a preset preview
    struct PreviewNote {
        uint64_t at = 0, off = 0;
        int8_t midi = -1;       // -1: none
        int8_t slot = -1;
        uint16_t gen = 0;
        uint8_t state = 2;      // 0 waiting, 1 sounding, 2 done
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
    int sendOn(const app::NoteStart& n, bool passed = false);   // a sent-note slot + 1, or 0. `passed`: a key's, not the sequencer's
    void sendOff(int slot);
    void sendAllOff();
    // What the ladder has taken `level` rungs up: each sound as it runs there, and the actions of every part (the shared effects are the last).
    struct Taken {
        cost::PartState sound[app::kSounds];
        ActionMask actions[app::kSounds + 1];
    };
    void takenAt(int level, Taken& out);
    uint32_t slotMoved_[cap::kLanes] = {};   // what of a lane's effects a mover holds off its knob (MoverSum::slots)
    uint8_t slotOpened_[cap::kLanes] = {};   // the records whose WET a mover opens (app::opensSlots)
    uint32_t slotsMoved_ = 0;   // lanes whose slots were set since syncParts last costed them (a bit each)
    void findMoved();   // beginBlock: which sounds the block has to work out again
    void syncParts();
    void laySlots();
    uint32_t panAfter_ = 0;   // lanes panned at their fader, after their own effects (EngineLanes::panAfter)
    uint32_t slotsOff_ = 0;   // Ground::laneFxOff of the Ground that plays, as laid
    uint8_t offOf(int lane) const { return (uint8_t)(slotsOff_ >> (lane * cap::kLaneFx) & ((1u << cap::kLaneFx) - 1)); }
    void setLaneFx(int lane, const fx::lane::Settings& s) { if (memcmp(&s, &fx_.lanes().settings(lane), sizeof s)) { fx_.setLane(lane, s); slotsMoved_ |= 1u << lane; } }
    uint32_t slotsDue_ = 0;   // the lanes whose slots or movers moved, for laySlots (a bit each)
    int allocNote(int part, int midi, bool live);   // a slot, or -1
    bool queue(const Ev& e);
    void startLaneNote(const Ev& e);
    void dropSurplusStarts();
    void endLaneNote(int part, int note, int gen = -1);
    void endPreview();
    void stopSamples();
    void endSampleEngines();
    void renderLanes(int from, int to);
    uint32_t enginesGoing() const;
    void ringsOn(int p);
    void setStrip(int p, const int16_t* colour);   // a lane's own tone, its corners and COMP, of its COLOUR as it plays
    void keepLast(int frames);
    void renderSamplers(int frames);
    void trimNotes(int part, int most);
    int slideMs(int part) { return res_.colour(part)[engines::colour::SLIDE]; }   // a step's lock on it holds
    bool maySlide(int part) const;
    // Two notes that touch lie up to a sample apart, each rounded by itself: on a lane that may slide a note ends this many samples late, so it is still
    // held when the next one starts.
    static constexpr int kTouch = 2;
    bool slideNote(int part, Note& n);      // a held note of the lane glides to `n` and becomes it: `n` is not struck
    void countStart(uint32_t onCycles, uint32_t patchCycles, bool built);   // a note start's cycles into sec_ (board sessions)
    bool push(const Req& r);

    app::Project* pj_ = nullptr;
    app::Transport* tp_ = nullptr;
    const app::SampleLib* lib_ = nullptr;
    app::Sequencer* seq_ = nullptr;
    int bpm() const { return seq_ ? seq_->bpm() : pj_->bpm; }   // the tempo heard (an outside clock's, the playing Ground's own, or the project's): slices, the delay, the clock out
    app::HitRing* ring_ = nullptr;   // the sequencer's per-lane hit ring, on the heap beside it (20 KB, SDRAM)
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
    bool clockRuns() const { return sinceTick_ < (uint32_t)(sr_ / 4); }   // a MIDI clock is there (the slowest has a tick each 63 ms)
    int mayLead() const;
    void leadBy(int source);
    void hearPulses();
    bool follows();
    bool (*syncIn_)() = nullptr;
    void (*syncOut_)(bool) = nullptr;
    uint16_t sustain_ = 0;            // the channels whose pedal is down, bit 0 is channel 1
    uint32_t tick_ = 0, outTicks_ = 0, sinceTick_ = 0x10000000u, sincePulse_ = 0, pulsePeriod_ = 0, beatFrames_ = 0, beatTicks_ = 0;
    uint32_t pulseAt_ = 0;                // over four a beat: which pulse of its step comes next
    int32_t nextIn_ = 0, restIn_ = 0;     // under four: the samples to the pulse's next step, and how many of them have not fallen
    int32_t pulseLeft_ = 0, halfOut_ = 0; // the pulse out: how long it is still up; 48 a beat: the samples to the tick's second one
    uint32_t pulseWide_ = 0, pulsesDue_ = 0;   // how long the next one is, and how many have not gone out
    bool pulseUp_ = false;
    uint32_t idle_ = 0;                   // PULSES OUT, ALWAYS: the ticks since STOP
    float idleAt_ = 0.0f;
    uint32_t runSeen_ = 0;                // Transport::playGen of the run whose leader is settled
    double outAt_ = -1.0;   // where the next tick out falls, on the sequencer's clock; under 0: not worked out yet
    uint32_t outRun_ = 0;   // Transport::playGen of the run the clock out is in
    uint32_t pulsesIn_ = 0, endsHeard_ = 0;   // SYNC pulses of that run; Transport::songEnds as last seen
    bool outOn_ = false;    // what follows MIDI OUT has had a START or CONTINUE, and no STOP since
    bool syncHigh_ = false, socketHigh_ = false, wasPlaying_ = false, tickSeen_ = false, clockIn_ = false, runOn_ = false;
    int source_ = 0;        // who leads: 0 Folly, 1 the MIDI clock, 2 the pulses
    uint32_t blockFrames_ = 32;
    void setFollowed(int bpm);
    void clockReset();
    void chainRun();
    double sr_ = 44100.0;
    float (*loadFn_)() = nullptr;
    float (*steadyFn_)() = nullptr;   // null: every block has only its own time
    float onceLoad_ = kUnitLoad;      // what a voice unit in one block adds to the load
    uint32_t (*msFn_)() = nullptr;

    const WaveBanks* banks_ = nullptr;
    uint32_t banksSeen_ = 0;        // WaveBanks::gen() as the last block saw it
    VoicePool voicePool_;                   // the synth voices the lanes share (cap::kVoices)
    EngineLanes* lanes_ = nullptr;          // the C3 host (made in init: DTCM on the board, 20 KB): each synth sound plays its engine row on its lane
    engines::ModIn mod_[app::kSounds] = {}; // each sound's bend, wheel and pressure, as its lane reads them
    uint32_t laneGen_[app::kSounds] = {};   // moves when a sound's values or the banks move: its lane recompiles
    uint32_t parted_ = 0;                   // the lanes with a note that goes its own way (EngineLanes::partNotes)
    uint32_t movable_ = 0;                  // the lanes with a mover set (a bit each)
    uint32_t moving_ = 0;                   // the lanes they moved in the last block (bit kMixLane: the mix)
    core::Tick moverTick_ = 0;              // where the song was: a stopped song's waves hang there
    float moverPart_ = 0.0f;
    float wheelBend_[app::kSounds] = {}, moverBend_[app::kSounds] = {};   // PITCH's two hands, in octaves: a lane gets their sum
    float duckMoved_[app::kSounds] = {};       // what each lane's movers add to its PUMP
    uint16_t lastBarPos_ = 0;               // world zero's bar position at the last block that read it (a fall is a bar line)
    bool barPosValid_ = false;              // the last block read it (else no bar line is claimed)
    void updateMovers(int frames);
    void readForMovers(MoverHost::Block& b, int frames);
    void updateMixMovers(MoverHost::Block& b);
    void layBend(int p);
    void moverHit(int p, const app::NoteStart& ns);
    void layDuck(int p);
    void moveMix(uint8_t rests);
    void ctlBend(int p, float v);
    void ctlWheel(int p, float v);
    void ctlPressure(int p, float v);
    SamplerPool samplerPool_;   // the sampler voices the parts and the audition share (cap::kSamplerVoices)
    Sampler sampler_[app::kSounds];
    Sampler audition_;
    sounds::Table locked_;           // a late p-locked note's resolved sound
    // prebuild's patch per lane is EngineLanes' spare; what it was built from is here. state: 0 none, 1 the main loop is writing it, 2 ready.
    // The interrupt reads it only when ready (the main loop cannot run inside the interrupt, so a ready one holds still while it is read).
    // engine: the row it was compiled for (a lane can be rebound to another engine without a new generation: never copy one row's patch into another's)
    struct Ahead { volatile uint8_t state = 0; uint8_t n = 0; uint32_t gen = 0; const engines::EngineDesc* engine = nullptr; app::Lock locks[app::kLocksPerStep]; };
    Ahead aheadOf_[app::kSounds];
    AheadCounts ahead_;
    // reserveAhead's locks: two steps in flight per lane (the one sounding, the one read ahead). The audio interrupt alone touches it.
    app::LockShelf<cap::kLanes * 2> reserved_;
    sounds::Table aheadTable_;       // prebuild's resolved sound (main loop)
    bool aheadFits(int p, const app::Lock* locks, int n) const;
    core::UnitId type_[app::kSounds];   // the engine each sound's voices were started on (kTypeUnset: not yet)
    static constexpr core::UnitId kTypeUnset = 0xFFFF;
    Note notes_[app::kSounds][kNotes];
    uint32_t noteOrder_ = 0;
    Ev ev_[kChordNotes];
    int lateEnds_ = 0;               // of them, the ends kTouch carried over
    int nev_ = 0;                    // (between blocks: the starts that wait for the next one)
    float startRoom_ = 1e9f;         // what this block's note starts may cost, in voice units; no limit without a load to read
    float startsCost_ = 0.0f;        // what the last block's starts took of it, and will not again
    float waitUnits_ = 0.0f;         // what the notes that wait will add to every block once they sound
    float fxAsleep_ = 0.0f, fxUnits_ = 0.0f, fxWas_ = 0.0f;   // units: the effects asleep at the last block's notes, and what the section took in the last two blocks
    float stepUnits_ = 0.0f;         // the dearest step line of late: spentUnits
    uint32_t blockFrom_ = 0;         // the cycle this block began at
    int samplersIn_ = 0;             // the sampler's voices at the last block's end
    float spentUnits(int queued, float changed, float* stays);
    float stays(int part, float voice) const;
    int rungsFor(float load) const;
    int nextLevel(int goal, float load);
    int waitBlocks_ = 0;             // blocks in a row that have ended with a note waiting
    int laneWait_ = 0;               // blocks the governor's next detail rung has waited for room
    bool wasStep_ = true;            // the last block had a step line in it (syncParts)
    bool lookedAhead_ = false;       // the last block looked at every sound for the line in this one
    bool everywhere_ = false;        // lookEverywhere
    bool found_ = false;             // it found a sound moved that nobody had told it of
    bool looked_ = true, landed_ = false;   // findMoved: this block has sounds to go through; another song or kit came in
    uint32_t moved_ = 0;             // ... the sounds that moved (a bit each)
    static constexpr uint8_t kWatchHolds = 32;   // blocks: 23 ms, a slow pass of the main loop
    volatile uint8_t watched_ = 0;   // blocks until the interrupt looks for itself again
    volatile uint32_t told_ = 0;     // watch(): the sounds to look at, and Resolver::kFx
    int seenGoal_ = -1;              // the level the effects were last thinned to
    static constexpr int kBinding = 2;   // blocks a note waits when its step line changed the sounds
    int binding_ = 0;
    uint8_t soundsFrom_ = 0;         // the songs and kits landed, as syncParts last saw them

    // The effects: with none in use the parts are summed straight into the output as before (bit for bit); otherwise each part has its
    // own buffer pair, which the section amps, sends and mixes. Sized to the board's block (I2S_BLOCK_SIZE 32): a longer render (a host
    // test, an export) goes in 32-frame pieces, so every target runs the blocks the board runs (was 128: 7.5 KB of AXI the board never used).
    static constexpr int kFxFrames = 32;
    fx::FxSection fx_;
    int duckSource_ = 0;            // DUCK's source sound: the project's SOURCE, as of the last syncParts()
    uint32_t duckSound_ = 0;        // the sound its last start had (duckStart)
    void duckStart(int offset);
    float partL_[app::kSounds][kFxFrames], partR_[app::kSounds][kFxFrames];
    uint32_t leaving_ = 0;               // the lanes whose engine goes at the next block's binding, and the last sample each put out
    float last_[app::kSounds][2] = {};
    float* outL_[app::kSounds] = {};
    float* outR_[app::kSounds] = {};
    volatile uint8_t fxHoldReq_ = 0, fxHoldAck_ = 0;
    volatile uint32_t throwWant_[cap::kSendSlots] = {};   // THROW: the panel's (one writer)
    volatile uint32_t slotOffWant_ = 0, insertOffWant_ = 0;   // MIDI's switches: the main loop's (one writer)
    uint32_t slotOffOn_ = 0, insertOffOn_ = 0;                // what the section has
    void laySwitches();
    midi::SpscQueue<64>* ctlOut_ = nullptr;
    bool chordNote(const midi::Event& e);
    volatile bool chordAll_ = false;      // the main loop's
    volatile uint32_t chordDown_[4] = {};   // the interrupt's
    uint32_t throwOn_[cap::kSendSlots] = {};               // what the section has (the audio's)
    bool mixDue_ = false;                   // the section has something of theirs to take, or to let go of
    bool useFx_ = false;            // this block's parts go through the effects section
    uint32_t struck_ = 0;           // a bit per part with a hit since the last block's glideLevels
    uint32_t soundAt_[app::kSounds] = {};   // when each lane's last chord started, for tellNote()
    static constexpr uint32_t kTogether = 1323;   // keys this close are one chord: 30 ms in samples
    uint32_t heardRun_ = 0;                 // the run (Transport::playGen) the notes told are of
    bool hearsNotes() const { return fx_.lanes().timed(); }
    app::Follow followOf(int lane, int role) const;
    void forgetNotes(uint32_t lanes) { for (int p = 0; p < app::kSounds; ++p) if (((lanes & ~starts_) >> p) & 1u) fx_.forget(p); }   // (one that struck in this block did so after the change)
    void tellNote(int p, int midi, uint32_t at, uint32_t within);
    void tellHit(int p, const SampleHit& hit, uint32_t at, uint32_t within);
    uint32_t starts_ = 0;           // the same for the lanes' effects, each told once (struck_ may stand for two blocks)
    uint32_t sounding_ = 0;         // a bit per part that rendered anything into its buffers this block
    uint32_t wrote_ = ~0u;          // a bit per part whose partL_ and partR_ may hold anything but zeros

    // the degrade ladder over the parts
    app::Ladder ladder_;
    uint32_t ladderSig_ = 0;
    cost::Governor governor_;
    int level_ = 0;
    ActionMask actions_[app::kSounds] = {};
    uint8_t shedColour_[app::kSounds] = {}, shedEngine_[app::kSounds] = {};   // the detail rungs taken (cost::PartDesc colourMask / engineMask)
    uint8_t cap_[app::kSounds];
    // what the last block saw: most blocks nothing has changed, and a part's description and patch are not worked out again for nothing
    Resolver res_;                   // what the parts play with: the project's parts (base) and, owned here, eff (audio/Resolver.h)
    uint8_t seenAmp_[app::kSounds];
    uint8_t seenHeld_ = 0;   // the amp slots' binding the descriptions were made with (Project::ampHeld)
    cost::PartDesc desc_[app::kSounds];
    uint32_t owed_ = 0;   // the sounds desc_ has no price of yet, a bit each (syncParts)
    uint8_t seenFx_ = 0xFF;
    uint32_t seenIdle_ = ~0u;   // (a bit a sound: ten do not fit a byte, and the ladder was gone over in every block of a song with an idle ninth or tenth)
    int seenLevel_ = -1;
    uint32_t colourLaid_[app::kSounds] = {};   // the COLOUR parameters a step's lock holds on each sound now (bit: colour::Param)
    void recolour();
    bool syncAll_ = true;           // the next syncParts runs every sound's pass, moved or not (the first block)
    bool autoDegrade_ = true;
    LevelTrace trace_;

    // the sound on trial. The main loop writes the half not playing and asks; the block after next takes it (the one between keeps its lanes' last
    // samples, so a note that ends with its engine fades from there, as at a kit's landing)
    struct Trial { alignas(4) app::Sound sound; app::FxSettings fx; };   // (on a word: Resolver::lay reads it by words, as it does the project)
    enum : uint8_t { kTrialRests, kTrialAsked, kTrialKept };
    Trial trial_[2];   // the one that plays and the one being written
    uint8_t trialAt_ = 0, trialStep_ = kTrialRests;
    int8_t trialOn_ = -1, trialNext_ = -1;   // the lane that plays it, and the one asked for (-1: none)
    int8_t trialShift_ = 0;                  // semitones its notes move, as loading it will move the lane's ROOT
    int trialNote(int p, int midi) const { return p == trialOn_ && pj_->sounds[p].preset != trial_[trialAt_].sound.preset ? app::clampi(midi + trialShift_, 0, 127) : midi; }   // (loaded: the ROOT has moved)
    const app::Sound& sound(int p) const { return p == trialOn_ ? trial_[trialAt_].sound : pj_->sounds[p]; }   // what lane p plays
    bool otherEngine(int p) const { return sound(p).engine != pj_->sounds[p].engine; }   // (its steps' locks name another engine's knobs)
    void placeFx(int frames);   // where the song is, for the lanes' effects that keep time with it
    void takeTrial();
    int previewPart_ = -1;      // three notes for a lane with nothing to play (-1: none)
    int16_t seenTrim_[app::kSounds] = {};
    float laneGain(int p, const int16_t* colour) const;   // LEVEL over the trim
    PreviewNote preview_[3];
    uint64_t clock_ = 0;

    // main loop -> audio interrupt
    Req q_[32];
    volatile uint32_t qHead_ = 0, qTail_ = 0;

    midi::SpscQueue<64>* midiIn_ = nullptr;
    bool (*midiOut_)(const uint8_t*, int) = nullptr;
    midi::Echo echo_;   // what was sent, for when it comes back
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
    int patchOf(int lane) const;   // the patch it tells its machine, 0 none
    bool ownPatch(const midi::Event& e) const;
    bool backIn_ = false;   // the message being read has come back: a loop is known, or it was passed on a moment ago
    uint8_t patches_[app::lim::kMidiCh.hi] = {};   // the patch each channel was told last (0: none)
    int patchLane_ = 0;
    int rateIn_ = 0;             // RATE IN as the run's pulses were counted by
    uint8_t hush_ = 0;           // Transport::hush as last seen
    bool thruWas_ = false;
    bool startsOut_ = false, lateStart_ = false;   // SENDS lets START out; the machine after this one waits for one, on a bar
    uint16_t thruPedals_ = 0, thruBends_ = 0;      // the channels whose pedal, or bend, THRU has passed on and that are not back at rest
    int thruOn_ = 0;    // the notes THRU has sent on and not ended
    uint32_t thruKeys_[16][4] = {};   // which: a bit a key, of MIDI's channels and notes
    bool sendOwn(const uint8_t* b, int n, bool passed = false);
    void passThru(const midi::Event& e);
    bool keysOnScreen(int ch) const;
    void sendNoteOff(int ch, int note, bool passed = false) { const uint8_t m[3] = {(uint8_t)(0x80 | (ch - 1)), (uint8_t)note, 0}; sendOwn(m, 3, passed); }
    int notesOut() const;   // the notes the lanes and THRU have out, each with an end to come: midi::kMaxNotesOut at most, or the out ring has no room for them
    bool soundingOut(int ch, int note, int except) const;   // another sent note with that channel and note is still on
    volatile int livePart_ = 0;
    MidiHeld held_[32];
    MidiSent sent_[kMidiSent];

    volatile int active_[app::kSounds] = {};
    uint32_t (*cyclesFn_)() = nullptr;
    uint32_t (*blockStartFn_)() = nullptr;
    SectionCycles sec_;
    WorstBlock* worst_ = nullptr;
    void noteWorst(const SectionCycles& s0, const fx::FxSection::Cycles& f0);
    const int16_t *readLo_ = nullptr, *readHi_ = nullptr;   // stopReading's: written before its request, read when that is taken
    volatile uint32_t stopsAsked_ = 0, stopsTaken_ = 0;
    // the block clock: written by the audio interrupt at each block's start under `seq` (odd while it writes), read by blockAt
    // DRIFT on a sampler lane (W18): each hit's own level, pitch, tone and start, by the lane's DRIFT knob (GRIT), from the dice an engine
    // lane's hit draws (EngineLanes::drift). At DRIFT 0 the hit is untouched and no draw is made.
    void driftHit(int part, SampleHit& h, core::Tick t);
    void loopHit(int lane, const sounds::Pages* smp, SampleHit& h);   // the points of a hit that loops
    struct LoopSeen { int16_t knob[7] = {}; bool any = false; uint64_t moved = 0; };   // what a loop's points come from
    LoopSeen loopSeen_[app::kLanes];   // by the lane's last hit that looped, and when they were last others
    uint32_t smpLive_ = 0;   // live sampler hits so far: a key or MIDI note has no tick, so this stands in for one
    struct BlockStamp { volatile uint32_t seq = 0, n = 0, cycle = 0, period = 0, frames = 0; };
    BlockStamp bc_;
    void stampBlock();
    volatile float peak_[2] = {};
    fx::lane::LaneScope* scopeOf(int lane);   // asked: null, no such lane
    volatile bool meterAsked_ = false;
    volatile float laneLevel_[app::kSounds] = {};
    int meterLeft_ = 0;   // samples the lane meters still run
    static constexpr float kMeterRest = 0.5f, kMeterFall = 0.13f;   // seconds; the time a level takes to fall to 1/e (20 dB in 0.3 s)
    void meterLanes(int frames);
    void meterStarts();
    void keepTrial();
    void previewNotes(int frames);
    float partGain_[app::kSounds] = {}, partGoal_[app::kSounds] = {};   // each lane's LEVEL as it plays, and where its knob is (glideLevels)
    static constexpr float kLevelMs = 10.0f;
    float main_ = 0.0f;   // MAIN's gain as it plays
    void glideLevels(int frames, float main);
    float samplerFader(int p) const { return partGain_[p] * (sounds::synthPages(*pj_, p)[app::PG_GLOB][0] / 127.0f); }   // LEVEL, and GLOB.MASTER of older projects
    float samplerGain_[app::kSounds][2] = {};   // left, right. The gains a plain sampler lane was last mixed at
    fx::FxLimit limit_;             // the last thing on the mix, after MAIN (last here too: render()'s offsets stay)
    void newSong();
    void hearSong(const float* left, const float* right, int frames);
    Loudness loud_;                 // how loud the song plays, for the next one to match
    float matchGain_ = 1.0f;        // Transport::song.match as a gain
    int8_t matched_ = 0;
    uint8_t loudSong_ = 0;
    // Last, because every member after them is reached by longer code
    MoverHost movers_;                      // each lane's four movers and the mix's (W100), once a block: into its ModIn, its COLOUR and its sampler
    float mixMoved_[app::kMixTargets] = {};   // what the mix's add up to, for FxSection::moveMix
};

}  // namespace audio

#endif
