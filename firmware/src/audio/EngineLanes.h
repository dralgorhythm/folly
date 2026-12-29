#ifndef __AUDIO_ENGINE_LANES_H
#define __AUDIO_ENGINE_LANES_H

// The instrument's side of C3 (engines/Engine.h): each lane's engine, its voices from the shared pool
// (audio/VoicePool.h), then COLOUR. Audio interrupt only, but for compileSpare() (main loop) and setup (init, setBanks,
// faderOutside). Never allocates after init. The caller must split the block at event offsets (segments of 1..32
// samples) and call start, release and render in time order.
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

namespace app {
class SampleLib;
}

namespace audio {

class Strip;
class WaveBanks;

class EngineLanes {
   public:
    static constexpr int kSeg = 32;   // the contract's longest segment
    // over this (60 dB over full scale) a voice is ended (endGone())
    static constexpr float kGone = 1000.0f;
    static constexpr int kGlide = 16;   // samples a call while a lane slides
    static constexpr int32_t kNoVoice = -1;

    // Arenas are taken here, sized to the largest registered engine's; a row asking for more binds silent.
    void init(float sampleRate, VoicePool* pool, const app::SampleLib* samples);
    // Null: none. The host must recompile a lane when their gen() moves.
    void setBanks(const WaveBanks* banks) {
        banks_ = banks;
        for (Lane& L : lanes_) L.ctx.banks = banks;
    }
    // What Folly hears, for engines with kReadsStrip. It must live as long as this does.
    void setStrip(const Strip* strip) {
        for (Lane& L : lanes_) L.ctx.strip = strip;
    }
    // Once a block, before its notes. The place on the strip of the block's first sample, and the song's bar
    // (engines::ModIn).
    void hear(uint32_t at, float bar, float intoBar) { now_ = {at, bar, intoBar}; }
    // Once a block, for a lane whose engine reads the strip. `heard`: its open sound may sound (EngineDesc::opens).
    // tonic: engines::HitCtx.
    // True for a lane that stays open while it is heard.
    bool keepOpen(int lane, bool heard, int tonic);
    bool open(int lane) const { return lanes_[lane].open; }
    ~EngineLanes() {
        for (Lane& L : lanes_) delete[] static_cast<unsigned char*>(L.arena);
    }
    // The first one made sits in DTCM on the board (memory/FirstFast.h): from SDRAM, reading patches took a tenth of
    // the heaviest block.
    static void* operator new(size_t bytes);
    static void operator delete(void* p);

    // An unknown id or kNoUnit is silent. `values` and `colour` must stay in place: shed() recompiles from them. A
    // changed engine drops the old one's voices at once: call leave() first, or it clicks. A changed `gen` recompiles
    // the base patch and COLOUR; notes with a patch of their own keep it.
    void bind(int lane, core::UnitId engine, const int16_t* values, const int16_t* colour, int voices, uint32_t gen);
    void bind(int lane, const engines::EngineDesc* d, const int16_t* values, const int16_t* colour, int voices,
              uint32_t gen);
    const engines::EngineDesc* engine(int lane) const { return lanes_[lane].d; }

    // Under load: fades one voice of the first lane over its VOICES. One a call: a fade renders 64 frames at once.
    // False: no lane is over.
    bool trimOne();
    // Voice units a block for tails ringing past their lane's VOICES. The instrument sets it each block; no limit until
    // then.
    void setTailRoom(float units) { tailRoom_ = units; }
    // Voice units: in a note's first block, and in every block while it sounds.
    struct StartCost {
        float once, stays;
    };
    // `own`: it brings its own patch (locks); `late`: not made ahead
    StartCost startCost(int lane, bool own, bool late) const {
        StartCost c = startCost(lane);
        if (own ? late : lanes_[lane].stale) c.once += compileUnits(lanes_[lane]);
        return c;
    }
    // Call once a block, before its notes. Compiles at most one changed kDearCompile lane: all at once cost a third of
    // a block. A waiting lane plays its old patch for a few blocks, unless a note comes. Returns the cost in voice
    // units.
    float settleChanges();
    StartCost startCost(int lane) const {
        const Lane& L = lanes_[lane];
        if (!L.d) return {0.0f, 0.0f};
        if (L.d->flags & engines::kOneObject) return {kStrikeUnits, 0.0f};
        if (sounding(lane) >= L.cap) return {kStartUnits, 0.0f};
        const float v = L.voiceCost(nullptr);
        if (pool_->inUse() < pool_->size()) return {kStartUnits, v};
        return {kStartUnits + kStealBlocks * v, 0.0f};
    }
    // `locked`: the values with the note's locks laid over (null: the base patch). `spare`: copy the patch compileSpare
    // made; the caller must have checked it is this note's. Returns a handle for release(), or kNoVoice.
    int32_t start(int lane, const core::NoteEvent& ev, const int16_t* locked = nullptr, bool spare = false);
    // Main loop: compiles the lane's spare patch, for start() to copy in the interrupt. The caller must keep the
    // interrupt off the spare meanwhile, and check that the values still hold (Instrument::prebuild). Returns the
    // engine row it is good for; null: nothing built.
    const engines::EngineDesc* compileSpare(int lane, const int16_t* values);
    // The sounding notes keep their patch to their end.
    void keepPatch(int lane);
    // The held note glides `semis` further and stays there. False: it is gone, under kSlideLevel, or its engine does
    // not bend, and the caller must strike the new note instead.
    bool slide(int lane, int32_t handle, int semis, float seconds);
    void release(int lane, int32_t handle);   // a handle whose voice was taken does nothing
    // fades every voice out, which then reads nothing more: call before its samples move
    void endAll(int lane);
    void stopAll(int lane);   // at once, with no fade
    // Call before the lane's engine changes. Its voices stop now (a kit may change all ten lanes in one block, too many
    // to fade), and the lane slides to silence over kRest samples from l, r, its last sample past its fader (setGain's
    // `after`).
    void leave(int lane, float l, float r);

    // Adds n samples (1..kSeg) after COLOUR.
    void render(int lane, float* l, float* r, int n);
    // must be called for a lane not rendered: its clock still moves
    void advance(int lane, int n) { lanes_[lane].clock += (uint32_t)n; }

    // A step's COLOUR locks came or went: the lane follows `colourValues`, which must stay in place. `moved`: bit i,
    // colour::Param i. The engine's patch and voices stay.
    void recolour(int lane, const int16_t* colourValues, uint32_t moved);
    // Without COLOUR values a plain gain. With them and faderOutside(true), COLOUR runs at 0 dB, so the amp is driven
    // as hard whatever the level, and this gain scales its pan. Otherwise COLOUR's own LEVEL and pan apply, not this
    // gain. `after`: what the caller multiplies the lane by later; it counts in how loud a voice is heard.
    void setGain(int lane, float g, float after = 1.0f) {
        Lane& L = lanes_[lane];
        L.after = after;
        L.gain = g;
        if (!L.colourValues) L.cp.gainL = L.cp.gainR = g;
        else if (faderOutside_) {
            L.cp.gainL = L.panL * g;
            L.cp.gainR = L.panR * g;
        }
    }
    void faderOutside(bool on) { faderOutside_ = on; }
    // setGain, then true with COLOUR's gains when it is only gain and pan: the caller must then mix the input itself.
    bool plainGains(int lane, float g, float& gl, float& gr) {
        setGain(lane, g);
        Lane& L = lanes_[lane];
        gl = L.cp.gainL;
        gr = L.cp.gainR;
        if (L.swayed) {
            gl *= L.swayL;
            gr *= L.swayR;
            return false;
        }
        if (L.fade >= 0 || !engines::colour::bare(L.cp)) return false;
        L.heard = true;
        return true;
    }
    // The movers' part of this block, -1..1: FILTER of colour::kSweepOct, LEVEL from silence to twice as loud, PAN on
    // top of the knob. Not in the patch, so a swinging lane never starts COLOUR's cross-fade. Needs faderOutside.
    void move(int lane, float filter, float level, float pan, float reso = 0.0f) {
        Lane& L = lanes_[lane];
        if (filter != 0.0f || level != 0.0f || pan != 0.0f || L.swept || L.swayed || L.outside)
            moveTo(L, filter, level, pan);
        if (reso != 0.0f || L.cs.ring != 1.0f) ring(L, reso);
    }
    // On: the lane's sound comes out unpanned, for its own effects, and the caller must lay fader() on it after them.
    // Call once a block, before render(); it takes hold with the next move().
    void panAfter(int lane, bool on) { lanes_[lane].outside = on; }
    // The gains for the coming n samples, first pair to second; false: they are 1. `silent`: they jump to their goal.
    bool fader(int lane, int n, bool silent, fx::lane::Pan& p);
    // For a sampler lane: its sum (null: silent, COLOUR's tail rings) through COLOUR; hit() restarts COLOUR's filter
    // envelope. Bind the lane silent, with its COLOUR values.
    void renderInput(int lane, const float* inL, const float* inR, float* l, float* r, int n) {
        Lane& L = lanes_[lane];
        colour(L, inL, inR, l, r, n);
    }
    void hit(int lane, float vel01) {
        Lane& L = lanes_[lane];
        endFade(L);
        if (L.cp.parts & engines::colour::kFilterEnv) engines::colour::hit(L.cs, L.cp, vel01);
    }
    // A hit's DRIFT is rnd(seed, lane, tick, purpose::Drift*), so a run replays it. A live hit uses the lane's sample
    // clock.
    void setSeed(uint32_t seed) { seed_ = seed; }
    // For a hit the host starts itself. `amount` 0..1; rStart: where in its region it begins. `t`: the hit's tick, or a
    // live one's own count.
    void drift(int lane, core::Tick t, float amount, engines::colour::Drift& d, uint32_t& rStart) const;
    float driftAmount(int lane) const { return lanes_[lane].cp.drift; }
    void setMod(int lane, const engines::ModIn& m) { lanes_[lane].mod = m; }
    // What slot j's note keeps of the lane's movers (audio/NoteMove.h), or null. The open sound keeps none.
    NoteMove* noteMove(int lane, int j) {
        if (j >= cap::kLaneVoices) return nullptr;
        const Slot& s = lanes_[lane].slots[j];
        return s.v ? &moves_[s.at] : nullptr;
    }
    // Set while some note's `apart` is not zero: an engine call per set of notes that move alike.
    void partNotes(int lane, bool on) { lanes_[lane].parted = on; }
    static constexpr int kOpenSlot = cap::kLaneVoices;   // in a handle: the note turned the open sound
    static constexpr int slotOf(int32_t handle) { return (int)((uint32_t)handle >> 24); }
    int sounding(int lane) const { return lanes_[lane].voices; }
    // times a lane's voices were ended by endGone(); should be 0
    uint32_t goneEnded() const { return goneEnded_; }
    bool busy(int lane) const;   // voices, a steal fade or COLOUR's tail
    float cost(int lane) const;   // voice units now
    float sendReverb(int lane) const { return lanes_[lane].cp.sendReverb; }
    float sendDelay(int lane) const { return lanes_[lane].cp.sendDelay; }
    // the governor's rungs; held through recompiles until the next shed()
    void shed(int lane, uint16_t engineMask, uint16_t colourMask);

   private:
    void bindSilent(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues, uint32_t gen);
    struct alignas(16) PatchBuf {
        unsigned char b[cap::kPatchBytes];
    };
    // A step's patch with locks (one for the whole chord), or keepPatch's. Freed with its last voice.
    struct Locked {
        PatchBuf p;
        int8_t lane = -1;
        uint32_t gen = 0;
    };
    // patch: -1 the base, else a Locked index; at: in moves_
    struct Slot {
        void* v = nullptr;
        int8_t patch = -1;
        bool held = false;
        int8_t at = 0;
        uint32_t order = 0;
    };

    // octaves; samples of the lane's clock
    struct Slide {
        float from = 0.0f, to = 0.0f, now = 0.0f;
        uint32_t start = 0, len = 0;
    };
    static constexpr float kSlideLevel = 0.06f;   // -24 dB: a pluck nearly rung out would swallow the note

    struct Lane final : VoiceClient {
        EngineLanes* host = nullptr;
        int index = 0;
        const engines::EngineDesc* d = nullptr;
        core::UnitId id = core::kNoUnit;
        uint32_t gen = 0;
        uint32_t clock = 0;   // samples: a slide goes by it, and a live hit's dice
        float gain = 1.0f;
        float after = 1.0f;   // applied past the lane, only counted here
        float panL = 1.0f, panR = 1.0f;   // COLOUR's gains at 0 dB
        bool compiled = false;
        bool stale = false;   // the values moved, the base patch not yet
        int cap = 1;
        PatchBuf base;
        engines::colour::Patch cp{};
        engines::colour::State cs{};
        int8_t fade = -1;   // index in fade_; -1: none
        bool heard = false;   // COLOUR had input in its last segment
        bool swept = false;   // a mover has the filter (colour::open)
        // a mover has LEVEL or PAN: COLOUR runs at centre, and these gains follow it
        bool swayed = false;
        float swayL = 1.0f, swayR = 1.0f;
        float swayToL = 1.0f, swayToR = 1.0f;
        int swayLeft = 0;
        bool outside = false;   // panAfter
        float restL = 0.0f, restR = 0.0f;   // leave()'s
        bool parted = false;
        bool slides = false;   // a sounding note is off the pitch it was struck at
        uint8_t calls = 1;   // in the last segment
        int rest = 0;
        engines::ModIn mod{};
        engines::HitCtx ctx{};
        void* arena = nullptr;
        const int16_t* values = nullptr;   // in the project: must stay in place, a shed recompiles from them
        const int16_t* colourValues = nullptr;
        uint16_t shedEngine = 0, shedColour = 0;
        // the Locked copy of the lane's current spare, for the chord's other notes; -1: none
        int8_t shared = -1;
        uint16_t sharedShed = 0;
        Slot slots[cap::kLaneVoices];
        // The open sound, in the arena: no pool's voice, so nothing takes it. patch, order: the hit that turned it
        Slot own;
        bool open = false;   // until its release
        uint32_t began = 0;   // the clock at hear()'s sample
        uint32_t taken = 0;   // a bit per slot that holds a voice; their count
        uint8_t voices = 0;
        static_assert(cap::kLaneVoices <= 32, "a bit a slot");
        bool voiceHeld(const void* voice) const override;
        void fadeVoice(void* voice, float* l, float* r, int frames) override;
        void voiceTaken(int slot) override { host->drop(index, slot, false); }
        float voiceLevel(const void* voice) const override;
        bool voiceFalls(const void*) const override { return d && (d->flags & engines::kDecaysHeld); }
        float voiceCost(const void*) const override { return d ? d->cost(base.b) : 0.0f; }
        engines::colour::Pan pan() const {   // cp's gains without the host's
            if (!colourValues) return {};
            return host->faderOutside_ ? engines::colour::Pan{panL, panR} : engines::colour::Pan{cp.gainL, cp.gainR};
        }
        float outGain() const { return (cp.gainL > cp.gainR ? cp.gainL : cp.gainR) * after; }
    };

    const void* patchOf(const Lane& L, const Slot& s) const { return s.patch < 0 ? L.base.b : locked_[s.patch].p.b; }
    engines::ModIn modOf(const Lane& L, const Slot& s) const;   // with what the note adds
    bool alike(const Lane& L, const Slot& a, const Slot& b) const {
        return a.patch == b.patch &&
            (!L.parted || !memcmp(moves_[a.at].apart, moves_[b.at].apart, sizeof(NoteMove::apart))) &&
            (!L.slides || slides_[a.at].now == slides_[b.at].now);
    }
    void slideOn(Lane& L);
    void compile(Lane& L);
    void layColour(Lane& L, uint32_t moved);
    void moveTo(Lane& L, float filter, float level, float pan);
    static void ring(Lane& L, float reso);
    void sway(Lane& L, const float* inL, const float* inR, float* l, float* r, int n);
    void freshen(Lane& L);
    engines::colour::Fade* keepColour(Lane& L);
    void fadeColour(Lane& L, engines::colour::Fade* f);
    void endFade(Lane& L) {
        if (L.fade >= 0) {
            fade_[L.fade].left = 0;
            L.fade = -1;
        }
    }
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
    void playFades(const Lane& L, float* l, float* r, int n);
    void endGone(Lane& L, float* l, float* r);
    void drop(int lane, int slot, bool giveBack);
    int8_t patchFor(Lane& L, const int16_t* locked, bool spare);
    void turnOpen(Lane& L, int8_t patch);
    bool turnsOpen(Lane& L, const core::NoteEvent& ev, const int16_t* locked, bool spare);
    void playOpen(Lane& L, float* l, float* r, int n);
    int freeLocked() const;
    void unlock(Lane& L, Slot& s);
    int firstToLose(const Lane& L, int& n) const;
    static constexpr int kRest = 128;   // 2.9 ms
    static constexpr int kSway = 128;   // samples: four blocks, so SQUARE's edge doesn't click
    static constexpr float kSweepStep = 0.5f;   // octaves a block: SQUARE's whole swing takes 15 ms
    static constexpr float kTailWorth = 0.003f;   // -50 dB, after the lane's gain
    static constexpr int kSpareVoices = 4;
    static constexpr float kStealBlocks = 4.0f;   // a steal renders two blocks at once
    static constexpr float kPartUnits = 0.25f;   // one more engine call
    // without the engine's compile()
    static constexpr float kChangeUnits = 2.0f;
    // MODAL's; the dearest of the rest
    static float compileUnits(const Lane& L) { return !L.d ? 0.0f : L.d->flags & engines::kDearCompile ? 1.8f : 0.3f; }
    float changes_ = 0.0f;
    bool paused_ = false;   // settleChanges skipped this block
    int turn_ = 0;
    // start and first control block: PRISM's, a struck engine's
    static constexpr float kStartUnits = 1.0f, kStrikeUnits = 0.4f;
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
    struct {
        uint32_t at;
        float bar, intoBar;
    } now_ = {};
    Lane lanes_[cap::kLanes];
    Locked locked_[cap::kVoices];
    engines::colour::Fade fade_[cap::kColourFades];
    NoteMove moves_[cap::kVoices];
    Slide slides_[cap::kVoices];
    PatchBuf spare_[cap::kLanes];   // one a lane: the main loop writes it (compileSpare), the interrupt copies it
};

}   // namespace audio

#endif
