#ifndef __AUDIO_VOICE_POOL_H
#define __AUDIO_VOICE_POOL_H

// The synth voices every lane shares (design: one pool of cap::kVoices; C3: "one pool serves them all"). A voice is cap::kVoiceBytes of opaque
// memory: the pool knows who holds it and since when, never what is in it. Its clients are lean::Part (CATHODE today) and, from the cutover, the
// C3 engine lanes. A client holds a voice only while it sounds: it takes one at note-on and gives it back when its release has faded.
// The instrument's pool is the first full one made on the board, and it sits in DTCM (a voice's state is touched on every sample). Audio
// interrupt only. Header-only, so no build list changes (the board, the host tests and the web build all compile it where it is included).
#include <new>
#include <stdint.h>
#include <string.h>

#include "audio/StealFade.h"
#include "core/Capacity.h"
#include "nemesis/dsp/ForkConfig.h"   // NEMESIS_FORK_FAST_DATA (the board: DTCM)

namespace audio {

// What the pool needs from whoever holds a voice. Called only when a voice is stolen, never per sample.
class VoiceClient {
   public:
    // The kinds of state a voice can hold. A client that takes a voice last held by another kind (or never held) must set it up from nothing:
    // lean::Part constructs its Voice; a C3 lane zeroes it (C3: all-zero bytes are an idle voice of every engine).
    enum Kind : uint8_t { kNone = 0, kLean, kEngine };
    virtual Kind voiceKind() const = 0;
    virtual bool voiceHeld(const void* voice) const = 0;                          // its key is still down (a released voice is the cheaper loss)
    virtual void fadeVoice(void* voice, float* l, float* r, int frames) = 0;     // render its next `frames` into l/r (added), for the steal fade
    virtual void voiceTaken(int slot) = 0;                                        // the pool gave the voice in `slot` to another client
   protected:
    ~VoiceClient() {}
};

class VoicePool {
   public:
    static constexpr int kBytes = cap::kVoiceBytes;

    // voices <= cap::kVoices; boot only (the storage is never given back).
    void init(int voices) {
        n_ = voices < 1 ? 1 : (voices > cap::kVoices ? cap::kVoices : voices);
        fast_ = n_ == cap::kVoices && takeFast();
        for (int i = 0; i < n_; ++i) {
            v_[i] = fast_ ? fastStorage() + (size_t)kBytes * i : reinterpret_cast<uint8_t*>(new Slot);
            own_[i] = Owner();
            kind_[i] = VoiceClient::kNone;
        }
        fades_.clear();
        stamp_ = steals_ = 0;
        peak_ = 0;
    }
    int size() const { return n_; }
    int inUse() const {
        int k = 0;
        for (int i = 0; i < n_; ++i) k += own_[i].client != nullptr;
        return k;
    }
    bool fast() const { return fast_; }    // the voices sit in DTCM (the board's first full pool)
    int peak() const { return peak_; }     // the most voices in use at once since init
    uint32_t steals() const { return steals_; }   // notes that took a sounding voice because none was free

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
    void touch(const void* v) {   // a note started on it: the stamp victim() goes by
        const int i = index(v);
        if (i >= 0) own_[i].at = ++stamp_;
    }
    // Every voice sounds: the one to take is the oldest voice already in its release (the quietest loss), else the oldest held one, across all
    // the clients. A voice of the asking client is taken in place (ownSlot), as a part steals inside its own voices; another client's note ends
    // there (its slot is free again) through a short fade.
    void* victim(const VoiceClient* asking, int& ownSlot) {
        int pick = -1;
        bool pickRel = false;
        for (int i = 0; i < n_; ++i) {
            if (!own_[i].client) continue;
            const bool rel = !own_[i].client->voiceHeld(v_[i]);
            if (pick < 0 || (rel && !pickRel) || (rel == pickRel && own_[i].at < own_[pick].at)) { pick = i; pickRel = rel; }
        }
        if (pick < 0) return nullptr;
        ++steals_;
        ownSlot = own_[pick].client == asking ? own_[pick].slot : -1;
        if (ownSlot < 0) {
            VoiceClient* from = own_[pick].client;
            float* r = nullptr;
            float* l = fades_.take(from, r);
            if (l) {   // (every fade busy, several steals at once: this one stops dead)
                from->fadeVoice(v_[pick], l, r, StealFades<VoiceClient>::kFrames);
                fades_.ramp(l);
            }
            from->voiceTaken(own_[pick].slot);
        }
        return v_[pick];
    }
    // The fades of voices taken from `client`: it plays them (added) at the start of its render.
    void playFades(const VoiceClient* client, float* l, float* r, int frames) { fades_.play(client, l, r, frames); }
    int fadesPlaying(const VoiceClient* client) const { return fades_.playing(client); }

   private:
    struct alignas(16) Slot { uint8_t b[kBytes]; };
    struct Owner { VoiceClient* client = nullptr; int8_t slot = -1; uint32_t at = 0; };
    void bind(int i, VoiceClient* client, int slot, bool* foreign) {
        const uint8_t k = client->voiceKind();
        if (foreign) *foreign = kind_[i] != k;
        kind_[i] = k;
        own_[i].client = client; own_[i].slot = (int8_t)slot; own_[i].at = ++stamp_;
    }
    int index(const void* v) const {
        for (int i = 0; i < n_; ++i) if (v_[i] == v) return i;
        return -1;
    }
#ifdef NEMESIS_FORK_FAST_DATA
    // On the board the instrument's pool sits in DTCM: a voice's 1.5 KB is touched on every sample, and the SDRAM heap would make it fight the
    // wavetables and the effects' lines for the D-cache. The whole pool fits there, so no voice is slower than another. One pool only (a part's
    // own pool, or a second instrument's, is on the heap).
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
    uint32_t stamp_ = 0, steals_ = 0;
    int peak_ = 0;
    bool fast_ = false;
};

}  // namespace audio

#endif
