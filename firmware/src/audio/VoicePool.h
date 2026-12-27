#ifndef __AUDIO_VOICE_POOL_H
#define __AUDIO_VOICE_POOL_H

// The synth voices every lane shares: cap::kVoices of cap::kVoiceBytes opaque bytes. The pool knows who holds a voice and since when, never what is
// in it. A client must zero a voice new to it, from acquire or give (C3: all-zero bytes are an idle voice of every engine),
// hold it only while it sounds, and give it back when its release has faded.
// Audio interrupt only, but for init() at boot. Header-only, so no build list changes.
#include <new>
#include <stdint.h>
#include <string.h>

#include "core/capacity/Voices.h"
#include "audio/StealFade.h"
#include "core/Capacity.h"
#include "nemesis/dsp/ForkConfig.h"

namespace audio {

// What the pool needs from whoever holds a voice. Never called per sample.
class VoiceClient {
   public:
    // The kinds of state a voice can hold. A client that takes a voice last held by another kind (or never held) must set it up from nothing:
    // an engine lane zeroes it (C3: all-zero bytes are an idle voice of every engine).
    enum Kind : uint8_t { kNone = 0, kLean, kEngine };
    virtual Kind voiceKind() const = 0;
    virtual bool voiceHeld(const void* voice) const = 0;                          // its key is still down
    virtual void fadeVoice(void* voice, float* l, float* r, int frames) = 0;     // render its next `frames` into l/r (added), for the steal fade
    virtual void voiceTaken(int slot) = 0;                                        // the voice in `slot` is no longer the client's
    // level: linear, after the client's own gain (1: unknown). falls: a held voice dies away by itself (C3 kDecaysHeld). cost: voice units.
    // With the defaults, released voices go first, oldest first, then held ones.
    virtual float voiceLevel(const void* voice) const { (void)voice; return 1.0f; }
    virtual bool voiceFalls(const void* voice) const { (void)voice; return false; }
    virtual float voiceCost(const void* voice) const { (void)voice; return 1.0f; }
   protected:
    ~VoiceClient() {}
};

// The order voices are given up in. First released ones and held ones that fall on their own (`ranked`), the quietest by 6 dB step, then the oldest;
// the float's exponent is the step, so no near-tie flips between host, WASM and board. Then held voices that sustain, by the same rule.
// level() must give a pad in its attack its velocity, never the little it has reached.
struct StealRank {
    bool ranked;
    int step;       // the level's binary exponent (0 for silence)
    uint32_t at;    // when its note started
    static int stepOf(float level) {
        uint32_t b;
        memcpy(&b, &level, sizeof b);
        return (int)((b >> 23) & 0xFFu);
    }
    static StealRank of(bool held, bool falls, float level, uint32_t at) {
        const bool ranked = !held || falls;
        return {ranked, stepOf(level), at};
    }
    bool before(const StealRank& o) const {
        if (ranked != o.ranked) return ranked;
        if (step != o.step) return step < o.step;
        return at < o.at;
    }
};

class VoicePool {
   public:
    static constexpr int kBytes = cap::kVoiceBytes;

    ~VoicePool() { if (!fast_) for (int i = 0; i < n_; ++i) delete reinterpret_cast<Slot*>(v_[i]); }   // the host's: the board never ends one
    // Boot only: the storage is never given back. voices <= cap::kVoices.
    void init(int voices) {
        n_ = voices < 1 ? 1 : (voices > cap::kVoices ? cap::kVoices : voices);
        fast_ = n_ == cap::kVoices && takeFast();
        for (int i = 0; i < n_; ++i) {
            v_[i] = fast_ ? fastStorage() + (size_t)kBytes * i : reinterpret_cast<uint8_t*>(new Slot);
            own_[i] = Owner();
            kind_[i] = VoiceClient::kNone;
        }
        fades_.clear();
        stamp_ = steals_ = tailsEnded_ = 0;
        peak_ = 0;
    }
    int size() const { return n_; }
    int index(const void* v) const {   // -1: none
        for (int i = 0; i < n_; ++i) if (v_[i] == v) return i;
        return -1;
    }
    int inUse() const {
        int k = 0;
        for (int i = 0; i < n_; ++i) k += own_[i].client != nullptr;
        return k;
    }
    bool fast() const { return fast_; }    // in DTCM
    int peak() const { return peak_; }     // most in use at once since init
    uint32_t steals() const { return steals_; }   // since init

    // The lowest free voice for `client`'s `slot`, or nullptr when every voice sounds. *foreign: it last held another kind's state.
    void* acquire(VoiceClient* client, int slot, bool* foreign) {
        for (int i = 0; i < n_; ++i)
            if (!own_[i].client) {
                bind(i, client, slot, foreign);
                const int u = inUse();
                if (u > peak_) peak_ = u;
                return v_[i];
            }
        return nullptr;
    }
    // A voice taken from another client (victim()) now plays here.
    void give(void* v, VoiceClient* client, int slot, bool* foreign) {
        const int i = index(v);
        if (i >= 0) bind(i, client, slot, foreign);
    }
    void release(void* v) {
        const int i = index(v);
        if (i >= 0) own_[i] = Owner();
    }
    void touch(const void* v) {   // a note started on it: the stamp StealRank goes by
        const int i = index(v);
        if (i >= 0) own_[i].at = ++stamp_;
    }
    // Call when every voice sounds: the first in StealRank's order, across all clients. `ownSlot` >= 0: it is the asking client's own, to be taken in
    // place; -1: another client's, ended here through a short fade.
    void* victim(const VoiceClient* asking, int& ownSlot) {
        int pick = -1;
        StealRank best{};
        for (int i = 0; i < n_; ++i) {
            if (!own_[i].client) continue;
            const StealRank k = rank(i);
            if (pick < 0 || k.before(best)) { pick = i; best = k; }
        }
        if (pick < 0) return nullptr;
        ++steals_;
        ownSlot = own_[pick].client == asking ? own_[pick].slot : -1;
        if (ownSlot < 0 && !fadeOut(pick)) own_[pick].client->voiceTaken(own_[pick].slot);   // every fade busy: this one stops dead
        return v_[pick];
    }
    // The governor's first rung: ends falling voices quieter than `below` (linear, after their client's gain), quietest first, until `units` voice
    // units are given back; returns how many were. Each fade renders 64 frames now, so a call ends at most cap::kStealFades voices and the rest wait,
    // never a dead stop.
    float endQuiet(float below, float units) {
        int cand[cap::kVoices];
        StealRank rk[cap::kVoices];
        int nc = 0;
        for (int i = 0; i < n_; ++i) {
            const VoiceClient* c = own_[i].client;
            if (!c) continue;
            const bool held = c->voiceHeld(v_[i]);
            if (held && !c->voiceFalls(v_[i])) continue;   // sustaining: never a tail
            const float lvl = c->voiceLevel(v_[i]);
            if (!(lvl < below)) continue;
            rk[nc] = StealRank::of(held, held, lvl, own_[i].at);
            cand[nc++] = i;
        }
        float freed = 0.0f;
        for (int ended = 0; ended < cap::kStealFades && freed < units && nc > 0; ++ended) {
            int b = 0;
            for (int k = 1; k < nc; ++k) if (rk[k].before(rk[b])) b = k;
            const int pick = cand[b];
            cand[b] = cand[--nc];
            rk[b] = rk[nc];
            const float cost = own_[pick].client->voiceCost(v_[pick]);
            if (!fadeOut(pick)) break;
            freed += cost;
            ++tailsEnded_;
        }
        return freed;
    }
    // Fades a sounding voice out and frees it. False, and nothing done, when every fade is busy: ask again on a later block.
    bool end(const void* v) {
        const int i = index(v);
        return i >= 0 && own_[i].client && fadeOut(i);
    }
    uint32_t tailsEnded() const { return tailsEnded_; }   // by endQuiet, since init
    // The fades of voices taken from `client`, which must play them (added) at the start of its render.
    void playFades(const VoiceClient* client, float* l, float* r, int frames) { fades_.play(client, l, r, frames); }
    int fadesPlaying(const VoiceClient* client) const { return fades_.playing(client); }

   private:
    struct alignas(16) Slot { uint8_t b[kBytes]; };
    struct Owner { VoiceClient* client = nullptr; int8_t slot = -1; uint32_t at = 0; };
    bool fadeOut(int i) {
        VoiceClient* from = own_[i].client;
        float* r = nullptr;
        float* l = fades_.take(from, r);
        if (!l) return false;
        from->fadeVoice(v_[i], l, r, StealFades<VoiceClient>::kFrames);
        fades_.ramp(l);
        from->voiceTaken(own_[i].slot);
        own_[i] = Owner();
        return true;
    }
    void bind(int i, VoiceClient* client, int slot, bool* foreign) {
        const uint8_t k = client->voiceKind();
        if (foreign) *foreign = kind_[i] != k;
        kind_[i] = k;
        own_[i].client = client; own_[i].slot = (int8_t)slot; own_[i].at = ++stamp_;
    }
    StealRank rank(int i) const {
        const VoiceClient* c = own_[i].client;
        return StealRank::of(c->voiceHeld(v_[i]), c->voiceFalls(v_[i]), c->voiceLevel(v_[i]), own_[i].at);
    }
#ifdef NEMESIS_FORK_FAST_DATA
    // In DTCM: a voice is touched on every sample, and from SDRAM would fight wavetables and effects' lines for the D-cache. The first full pool only;
    // any other is on the heap.
    static uint8_t* fastStorage() {
        alignas(16) NEMESIS_FORK_FAST_DATA static uint8_t pool[cap::kVoices * cap::kVoiceBytes];
        return pool;
    }
    static bool takeFast() {
        static bool taken = false;
        if (taken) return false;
        taken = true;
        return true;
    }
#else
    static uint8_t* fastStorage() { return nullptr; }
    static bool takeFast() { return false; }
#endif

    StealFades<VoiceClient> fades_;
    uint8_t* v_[cap::kVoices] = {};
    Owner own_[cap::kVoices];
    uint8_t kind_[cap::kVoices] = {};
    int n_ = 0;
    uint32_t stamp_ = 0, steals_ = 0, tailsEnded_ = 0;
    int peak_ = 0;
    bool fast_ = false;
};

}  // namespace audio

#endif
