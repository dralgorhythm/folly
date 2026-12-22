// A voice a shared pool takes from one part for another must not stop dead: that clicks, and it happens when the pool is busiest. The pool
// renders the voice's next kFrames at the steal, ramped to silence, and the part it left plays them from its next render on. Both voice pools
// (lean::VoicePool, audio::SamplerPool) keep cap::kStealFades of these; with all of them playing, a further steal stops dead.
#pragma once

#include "core/capacity/Voices.h"
#include "core/Capacity.h"

namespace audio {

template <class Owner>
class StealFades {
   public:
    static constexpr int kFrames = 64;   // 1.45 ms at 44.1 kHz

    void clear() { for (Fade& f : f_) f.owner = nullptr; }
    // A free fade for `owner`, zeroed: render the voice into l/r (kFrames, added), then call ramp(). nullptr: all busy.
    float* take(const Owner* owner, float*& r) {
        for (Fade& f : f_) {
            if (f.owner) continue;
            for (int i = 0; i < kFrames; ++i) f.l[i] = f.r[i] = 0.0f;
            f.owner = owner;
            f.at = 0;
            r = f.r;
            return f.l;
        }
        return nullptr;
    }
    void ramp(const float* l) {   // the fade whose left buffer is `l` goes linearly to silence
        for (Fade& f : f_)
            if (f.l == l)
                for (int i = 0; i < kFrames; ++i) { const float g = 1.0f - (float)(i + 1) / (float)kFrames; f.l[i] *= g; f.r[i] *= g; }
    }
    void play(const Owner* owner, float* left, float* right, int frames) {
        for (Fade& f : f_) {
            if (f.owner != owner) continue;
            const int n = frames < kFrames - f.at ? frames : kFrames - f.at;
            for (int i = 0; i < n; ++i) { left[i] += f.l[f.at + i]; right[i] += f.r[f.at + i]; }
            f.at += n;
            if (f.at >= kFrames) f.owner = nullptr;
        }
    }
    int playing(const Owner* owner) const {
        int k = 0;
        for (const Fade& f : f_) k += f.owner == owner;
        return k;
    }

   private:
    struct Fade { const Owner* owner = nullptr; int at = 0; float l[kFrames], r[kFrames]; };
    Fade f_[cap::kStealFades];
};

}  // namespace audio
