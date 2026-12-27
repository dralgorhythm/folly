#ifndef __AUDIO_ENGINE_LANES_H
#define __AUDIO_ENGINE_LANES_H

// The instrument's side of C3 (engines/Engine.h): each lane bound to the engine its sound names, through the registry, with its voices drawn
// from the one shared pool (audio/VoicePool.h) and the shared COLOUR stage after the lane's voice sum. X04 #138, phase 2.
//
// Per lane: the engine row, a compiled base patch (rebuilt when the sound's generation moves), COLOUR's patch and state, the lane's ModIn, and
// the voices it holds (at most the sound's VOICES; the oldest goes first, a released one before a held one). A note with locks gets a patch of
// its own from a pool of cap::kVoices, owned by the voice that started with it and freed with that voice; each patch carries the generation it
// was built from (P11 #235 fills them a step ahead). render() calls the engine once per distinct patch, so voices sharing a patch render together.
//
// The caller splits the block at event offsets (C3: segments of 1..32 samples) and calls start/release/render in time order. Audio interrupt
// only; never allocates after init.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <new>

#include "core/capacity/Voices.h"
#include "audio/NoteMove.h"
#include "audio/VoicePool.h"
#include "core/Capacity.h"
#include "engines/Colour.h"
#include "engines/Engine.h"
#include "fx/lane/LaneRack.h"

namespace app { class SampleLib; }

namespace audio {

class WaveBanks;

class EngineLanes {
   public:
    static constexpr int kSeg = 32;               // the contract's longest segment: the board's whole block in one call
    static constexpr float kGone = 1000.0f;       // an engine's sample this far over full scale (60 dB), or no number: its voices are ended (endGone())
    static constexpr int kGlide = 16;             // a sliding lane is rendered this many samples at a time
    static constexpr int32_t kNoVoice = -1;

    // `pool`: the shared voices (the instrument's). Arenas for engines that ask for one are taken here, sized to the largest registered engine's
    // or `arenaBytes` if more (the host's own rows: audio/HostRows.h). A row asking for more than that binds silent.
    void init(float sampleRate, VoicePool* pool, const SharedTables* tables, const app::SampleLib* samples, uint32_t arenaBytes = 0);
    // The card's wavetable banks (audio/WaveBanks.h) every lane's HitCtx carries; null: none. The host recompiles a lane when their gen() moves.
    void setBanks(const WaveBanks* banks) { banks_ = banks; for (Lane& L : lanes_) L.ctx.banks = banks; }
    ~EngineLanes() { for (Lane& L : lanes_) delete[] static_cast<unsigned char*>(L.arena); }
    // On the board the first one made (the instrument's) sits in DTCM (memory/FirstFast.h), as its voices do: every sounding voice reads its
    // patch each block and a note copies one, which from SDRAM took about a tenth of the heaviest block. Any other is on the heap.
    static void* operator new(size_t bytes);
    static void operator delete(void* p);

    // The sound a lane plays: its engine id (an id this build lacks, or kNoUnit, plays silent), its values (the engine's own, by ParamDef index)
    // and COLOUR's, its VOICES, and the generation of those values. A changed engine lets go of the old one's voices at once (their state means
    // nothing to the new engine: leave() first keeps that from a click); a changed generation recompiles the base patch and COLOUR. Voices keep
    // the patch they started with.
    void bind(int lane, core::UnitId engine, const int16_t* values, const int16_t* colour, int voices, uint32_t gen);
    // The same with the row given (the id is the row's): for an engine not in the registry, as the tests' fake ones are.
    void bind(int lane, const engines::EngineDesc* d, const int16_t* values, const int16_t* colour, int voices, uint32_t gen);
    const engines::EngineDesc* engine(int lane) const { return lanes_[lane].d; }

    // A note on `lane`. `locked`: the values with this note's locks laid over (nullptr: the base patch); `spare`: the note plays the patch
    // compileSpare made (the caller has checked it is this note's), copied, not compiled. Returns a handle for release(), or kNoVoice when the
    // lane is silent or no voice could be had.
    // Under load: ends one voice, through the pool's steal fade, of the first lane that sounds more than its VOICES (a tail its last cap left
    // ringing). One a call, because a fade renders 64 frames at once. False when no lane is over.
    bool trimOne();
    // What the tails that ring past their lane's VOICES may add to a block, in voice units (the instrument, each block: the room its governor
    // has under the recent peak). No limit until it is set.
    void setTailRoom(float units) { tailRoom_ = units; }
    // What one more note adds, in voice units: to the block it starts in alone, and to every block while it sounds (when it takes a new voice).
    struct StartCost { float once, stays; };
    // `own`: it brings its own patch (locks); `late`: not made a step ahead, so it is compiled as it starts.
    StartCost startCost(int lane, bool own, bool late) const {
        StartCost c = startCost(lane);
        if (own ? late : lanes_[lane].stale) c.once += compileUnits(lanes_[lane]);
        return c;
    }
    // Once a block, before its notes: an engine that is dear to compile (kDearCompile) works out one changed lane's patch a block, or a change
    // that moves every lane (a kit, a top knob) costs a third of a block at once. Till its turn a lane plays on with the patch it had, a few
    // blocks (0.7 ms each); a note that starts on it brings the turn forward. Returns what the sounds that changed cost this block, in voice units.
    float settleChanges();
    StartCost startCost(int lane) const {
        const Lane& L = lanes_[lane];
        if (!L.d) return {0.0f, 0.0f};
        if (L.d->flags & engines::kOneObject) return {kStrikeUnits, 0.0f};
        if (sounding(lane) >= L.cap) return {kStartUnits, 0.0f};   // taken in place
        const float v = L.voiceCost(nullptr);
        if (pool_->inUse() < pool_->size()) return {kStartUnits, v};
        return {kStartUnits + kStealBlocks * v, 0.0f};
    }
    int32_t start(int lane, const core::NoteEvent& ev, const int16_t* locked = nullptr, bool spare = false);
    // The main loop (P11 #235): the lane's spare patch, compiled from `values` a step ahead, so a locked note copies it in the interrupt
    // instead of compiling it there. Only the spare is written; the caller makes sure the interrupt is not using it meanwhile and that the
    // values it read still hold (audio/Instrument: prebuild).
    // Returns the engine row it compiled with (nullptr: the lane is silent, nothing built): a spare is only good for that row.
    const engines::EngineDesc* compileSpare(int lane, const int16_t* values);
    // The lane's sounding notes keep the engine patch they play now to their end, whatever the lane's values do next (they share one copy).
    void keepPatch(int lane);
    // SLIDE: the held note glides `semis` further over `seconds`, on top of what bends its lane, and stays there. False, and nothing changes, when it is
    // gone, has died away (under kSlideLevel) or its engine does not bend: the caller strikes the new note instead.
    bool slide(int lane, int32_t handle, int semis, float seconds);
    void release(int lane, int32_t handle);     // a handle whose voice was taken since does nothing
    void endAll(int lane);                      // every voice ends through a short fade and reads nothing more (its samples are about to move)
    void stopAll(int lane);                     // every voice back to the pool now
    // The lane's engine is about to change under what it plays: its voices go now (a kit may change all ten lanes in one block, too many to play on
    // and fade), and the lane slides to silence from l, r, the last sample it put out as heard past its fader (setGain's `after`), under
    // whatever the new engine plays: kRest samples, an addition each.
    void leave(int lane, float l, float r);

    // Adds n samples (1..kSeg) of the lane, after COLOUR, into l and r. A lane with no voice and a quiet COLOUR costs a test and returns.
    void render(int lane, float* l, float* r, int n);
    void advance(int lane, int n) { lanes_[lane].clock += (uint32_t)n; }   // a lane not rendered (nothing sounds) still moves its clock

    // A step's COLOUR locks came or went (audio/Resolver.h colour()): the lane's COLOUR follows `colourValues` from now, and only what the
    // values in `moved` (bit i: colour::Param i) make is worked out again (colour::lay). The engine's patch and its voices are not touched.
    void recolour(int lane, const int16_t* colourValues, uint32_t moved);
    // The lane's output gain. A lane bound with no COLOUR values plays through this plain gain. With COLOUR and faderOutside(true) (the
    // instrument: the sound's LEVEL is its fader after the amp, so the amp is driven as hard whatever the level), COLOUR runs at 0 dB and
    // this gain scales its pan; without, COLOUR's own LEVEL and pan apply and this gain is not used.
    // `after`: what the caller multiplies the lane by later (the effects section applies LEVEL there), so how loud a voice is heard counts it.
    void setGain(int lane, float g, float after = 1.0f) {
        Lane& L = lanes_[lane];
        L.after = after;
        L.gain = g;
        if (!L.colourValues) L.cp.gainL = L.cp.gainR = g;
        else if (faderOutside_) { L.cp.gainL = L.panL * g; L.cp.gainR = L.panR * g; }
    }
    void faderOutside(bool on) { faderOutside_ = on; }
    // setGain, then: true with COLOUR's gains when it is neutral but for gain and pan (the caller mixes the input itself, no call per block)
    bool plainGains(int lane, float g, float& gl, float& gr) {
        setGain(lane, g);
        Lane& L = lanes_[lane];
        gl = L.cp.gainL; gr = L.cp.gainR;
        if (L.swayed) { gl *= L.swayL; gr *= L.swayR; return false; }
        if (L.fade >= 0 || !engines::colour::bare(L.cp)) return false;
        L.heard = true;
        return true;
    }
    // What the lane's movers add this block, -1..1 (audio/Movers.h, W100): FILTER of colour::kSweepOct either way, LEVEL from silence to twice as loud,
    // PAN on top of the knob. They act past the patch, so a swinging lane never starts COLOUR's cross-fade. For a host with faderOutside. At rest: a test.
    void move(int lane, float filter, float level, float pan, float reso = 0.0f) {
        Lane& L = lanes_[lane];
        if (filter != 0.0f || level != 0.0f || pan != 0.0f || L.swept || L.swayed || L.outside) moveTo(L, filter, level, pan);
        if (reso != 0.0f || L.cs.ring != 1.0f) ring(L, reso);
    }
    // PAN, and what movers add to PAN and LEVEL, at the lane's fader: the lane puts out its sound unpanned, for its own effects to hear, and the caller
    // lays fader() on it after them. Once a block, before render(). It takes hold with the next move(), where the sound is the same either way.
    void panAfter(int lane, bool on) { lanes_[lane].outside = on; }
    // The gains to lay over the coming n samples, from the first pair to the second; false: they are 1. `silent`: nothing
    // goes through them, and they are there when it sounds again.
    bool fader(int lane, int n, bool silent, fx::lane::Pan& p);
    // A lane whose voices are not the host's (a sampler sound, on its own pool: the recorded deviation until its row): its sum (nullptr: silent,
    // only COLOUR's tail rings) through the lane's COLOUR into l, r; and its hits, which restart COLOUR's filter envelope. Bind it silent
    // with its COLOUR values.
    void renderInput(int lane, const float* inL, const float* inR, float* l, float* r, int n) {
        Lane& L = lanes_[lane];
        colour(L, inL, inR, l, r, n);
    }
    void hit(int lane, float vel01) { Lane& L = lanes_[lane]; endFade(L); if (L.cp.parts & engines::colour::kFilterEnv) engines::colour::hit(L.cs, L.cp, vel01); }
    // DRIFT's dice (design L22): a hit's offsets are rnd(seed, lane, tick, purpose::Drift*), so a run replays them. A live hit (Origin::Live)
    // has no musical tick: the lane's sample clock stands in for it.
    void setSeed(uint32_t seed) { seed_ = seed; }
    // The same dice for a hit the host starts itself (a sampler lane's, W18): its level, pitch and tone offsets for `amount` (0..1) and one
    // more draw, for where in its region it begins. `t`: the hit's tick, or a count of its own for a live one.
    void drift(int lane, core::Tick t, float amount, engines::colour::Drift& d, uint32_t& rStart) const;
    float driftAmount(int lane) const { return lanes_[lane].cp.drift; }   // COLOUR's DRIFT, 0..1 (a sampler lane has no knob for it: a card or TEMP can still move it)
    void setMod(int lane, const engines::ModIn& m) { const uint32_t t = lanes_[lane].mod.t; lanes_[lane].mod = m; lanes_[lane].mod.t = t; }
    // The note in the lane's slot j, or nullptr: what it keeps of the lane's movers (audio/NoteMove.h). It starts at rest, on the lane's.
    NoteMove* noteMove(int lane, int j) { const Slot& s = lanes_[lane].slots[j]; return s.v ? &moves_[s.at] : nullptr; }
    // Some note's `apart` is not zero: the lane is rendered in one engine call for each set of notes that move alike, until this is false again.
    void partNotes(int lane, bool on) { lanes_[lane].parted = on; }
    static constexpr int slotOf(int32_t handle) { return (int)((uint32_t)handle >> 24); }
    int sounding(int lane) const { return lanes_[lane].voices; }   // voices the lane holds
    uint32_t goneEnded() const { return goneEnded_; }   // times a lane ended its voices because their sound was no number (kGone): the instrument passes it on (voicesGone), and it is 0
    bool busy(int lane) const;                  // a voice, a steal fade or COLOUR's tail still sounds
    float cost(int lane) const;                 // voice units now: the engine's cost per sounding voice, plus COLOUR (governor and meter)
    float sendReverb(int lane) const { return lanes_[lane].cp.sendReverb; }   // COLOUR's sends (design L7): what the lane gives the shared effects
    float sendDelay(int lane) const { return lanes_[lane].cp.sendDelay; }
    void shed(int lane, uint16_t engineMask, uint16_t colourMask);   // the governor's rungs; held until the next shed() (recompiles re-apply them)

   private:
    void bindSilent(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues, uint32_t gen);
    struct alignas(16) PatchBuf { unsigned char b[cap::kPatchBytes]; };
    // A patch that is not the lane's: a step's with locks (one for the whole chord), or the one the lane's notes kept (keepPatch). Free with its
    // last voice.
    struct Locked { PatchBuf p; int8_t lane = -1; uint32_t gen = 0; };
    struct Slot { void* v = nullptr; int8_t patch = -1; bool held = false; int8_t at = 0; uint32_t order = 0; };   // patch: -1 the base, else a Locked index; at: the voice, in moves_

    struct Slide { float from = 0.0f, to = 0.0f, now = 0.0f; uint32_t start = 0, len = 0; };   // octaves; samples of the lane's clock
    static constexpr float kSlideLevel = 0.06f;   // -24 dB: a pluck that has nearly rung out would swallow the note

    struct Lane final : VoiceClient {
        EngineLanes* host = nullptr;
        int index = 0;
        const engines::EngineDesc* d = nullptr;
        core::UnitId id = core::kNoUnit;
        uint32_t gen = 0;
        uint32_t clock = 0;                       // the lane's sample clock (ModIn::t)
        float gain = 1.0f;                        // setGain
        float after = 1.0f;                       // setGain: applied past the lane, only counted here (voiceLevel)
        float panL = 1.0f, panR = 1.0f;           // COLOUR's gains at 0 dB (faderOutside: setGain scales them)
        bool compiled = false;
        bool stale = false;                       // the values moved and the base patch has not followed yet (settleChanges)
        int cap = 1;
        PatchBuf base;
        engines::colour::Patch cp{};
        engines::colour::State cs{};
        int8_t fade = -1;                         // the lane's fade_ while its COLOUR moves under a note
        bool heard = false;                       // COLOUR had something to play in its last segment
        bool swept = false;                       // a mover has the filter (colour::open)
        bool swayed = false;                      // a mover has LEVEL or PAN: COLOUR runs at centre, and these gains follow it
        float swayL = 1.0f, swayR = 1.0f;
        float swayToL = 1.0f, swayToR = 1.0f;
        int swayLeft = 0;                         // samples of their glide still to come
        bool outside = false;                     // panAfter: swayed, and the gains are the caller's to lay on
        float restL = 0.0f, restR = 0.0f;         // leave()'s
        bool parted = false;                      // partNotes
        bool slides = false;                      // a sounding note is away from the pitch it was struck at (slide)
        uint8_t calls = 1;                        // engine calls the last segment took
        int rest = 0;                             // samples of the slide still to come
        engines::ModIn mod{};
        engines::HitCtx ctx{};
        void* arena = nullptr;
        const int16_t* values = nullptr;          // the sound's, in the project (stable: a shed recompiles from them)
        const int16_t* colourValues = nullptr;
        uint16_t shedEngine = 0, shedColour = 0;
        int8_t shared = -1;                       // the Locked copy of the lane's spare as it is now, for the chord's other notes; -1: none
        uint16_t sharedShed = 0;                  // ... shed this far
        Slot slots[cap::kLaneVoices];
        uint32_t taken = 0;                       // a bit per slot that holds a voice (start and drop keep it), and how many: every lane is asked in every segment
        uint8_t voices = 0;
        static_assert(cap::kLaneVoices <= 32, "a bit a slot");
        Kind voiceKind() const override { return kEngine; }
        bool voiceHeld(const void* voice) const override;
        void fadeVoice(void* voice, float* l, float* r, int frames) override;
        void voiceTaken(int slot) override { host->drop(index, slot, false); }
        float voiceLevel(const void* voice) const override;   // C3 level() times the lane's output gain (W13 B: -40 dB is after it)
        bool voiceFalls(const void*) const override { return d && (d->flags & engines::kDecaysHeld); }
        float voiceCost(const void*) const override { return d ? d->cost(base.b) : 0.0f; }
        engines::colour::Pan pan() const {        // cp's gains without the host's
            if (!colourValues) return {};
            return host->faderOutside_ ? engines::colour::Pan{panL, panR} : engines::colour::Pan{cp.gainL, cp.gainR};
        }
        float outGain() const { return (cp.gainL > cp.gainR ? cp.gainL : cp.gainR) * after; }
    };

    const void* patchOf(const Lane& L, const Slot& s) const { return s.patch < 0 ? L.base.b : locked_[s.patch].p.b; }
    engines::ModIn modOf(const Lane& L, const Slot& s) const;   // the lane's, with what the note adds
    bool alike(const Lane& L, const Slot& a, const Slot& b) const { return a.patch == b.patch && (!L.parted || !memcmp(moves_[a.at].apart, moves_[b.at].apart, sizeof(NoteMove::apart))) && (!L.slides || slides_[a.at].now == slides_[b.at].now); }
    void slideOn(Lane& L);
    void compile(Lane& L);
    void layColour(Lane& L, uint32_t moved);  // its patch from its values (bit i: colour::Param i moved), at 0 dB with faderOutside
    void moveTo(Lane& L, float filter, float level, float pan);
    static void ring(Lane& L, float reso);
    void sway(Lane& L, const float* inL, const float* inR, float* l, float* r, int n);
    void freshen(Lane& L);                    // the base patch from the lane's values, if they moved since it was made
    engines::colour::Fade* keepColour(Lane& L);
    void fadeColour(Lane& L, engines::colour::Fade* f);
    void endFade(Lane& L) { if (L.fade >= 0) { fade_[L.fade].left = 0; L.fade = -1; } }
    void colour(Lane& L, const float* inL, const float* inR, float* l, float* r, int n) {
        L.heard = inL != nullptr;
        if (L.swayed) return sway(L, inL, inR, l, r, n);
        plain(L, inL, inR, l, r, n);
    }
    void plain(Lane& L, const float* inL, const float* inR, float* l, float* r, int n) {
        if (L.fade < 0) engines::colour::process(L.cs, L.cp, sr_, inL, inR, l, r, n);
        else fading(L, inL, inR, l, r, n);
    }
    void fading(Lane& L, const float* inL, const float* inR, float* l, float* r, int n);
    void playRest(Lane& L, float* l, float* r, int n);
    void endGone(Lane& L, float* l, float* r);
    void drop(int lane, int slot, bool giveBack);
    int freeLocked() const;
    void unlock(Lane& L, Slot& s);
    int firstToLose(const Lane& L, int& n) const;
    static constexpr int kRest = 128;             // 2.9 ms
    static constexpr int kSway = 128;             // a mover's gains get there in four blocks: SQUARE's edge is no click
    static constexpr float kSweepStep = 0.5f;     // octaves a block: SQUARE's whole swing takes 15 ms
    static constexpr float kTailWorth = 0.003f;   // -50 dB, after the lane's gain
    static constexpr int kSpareVoices = 4;
    static constexpr float kStealBlocks = 4.0f;   // a steal renders the old voice's fade at once: two blocks of it, at up to twice cost()'s average
    static constexpr float kPartUnits = 0.25f;    // an engine call of its own for notes a mover parts from the lane's (partNotes)
    static constexpr float kChangeUnits = 2.0f;   // a changed sound: its values resolved, COLOUR, the governor's ladder; its engine's compile() on top
    static float compileUnits(const Lane& L) { return !L.d ? 0.0f : L.d->flags & engines::kDearCompile ? 1.8f : 0.3f; }   // MODAL's; the dearest of the rest
    float changes_ = 0.0f;
    bool paused_ = false;                         // settleChanges left this block alone
    int turn_ = 0;                                // the lane settleChanges looked at last
    static constexpr float kStartUnits = 1.0f, kStrikeUnits = 0.4f;   // a PRISM note, and a struck engine's: its start and its first control block
    bool lendTail(const Lane& L, int pick, int sounding);
    void renderVoices(Lane& L, float* l, float* r, int n);

    float sr_ = 44100.0f;
    const WaveBanks* banks_ = nullptr;
    uint32_t arenaBytes_ = 0;
    bool faderOutside_ = false;
    float tailRoom_ = 1e9f;
    VoicePool* pool_ = nullptr;
    uint32_t order_ = 0;
    uint32_t goneEnded_ = 0;
    uint32_t seed_ = 0;
    Lane lanes_[cap::kLanes];
    Locked locked_[cap::kVoices];
    engines::colour::Fade fade_[cap::kColourFades];
    NoteMove moves_[cap::kVoices];
    Slide slides_[cap::kVoices];
    PatchBuf spare_[cap::kLanes];   // compileSpare's, one a lane
};

}  // namespace audio

#endif
