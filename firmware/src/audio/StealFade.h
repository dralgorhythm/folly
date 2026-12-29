// A voice stolen from a shared pool must not stop dead: that clicks. At the steal the pool renders its next kFrames,
// ramped to silence, and the part that lost it plays them from its next render on. With all of a pool's
// cap::kStealFades playing, a further steal does stop dead.
#pragma once

#include "core/capacity/Voices.h"
#include "core/Capacity.h"

namespace audio {

template <class Owner>
class StealFades {
   public:
    static constexpr int kFrames = 64;   // 1.45 ms at 44.1 kHz

    void clear() {
        for (Fade& f : f_) f.owner = nullptr;
    }
    // A zeroed fade for `owner`: add the voice's next kFrames into l/r, then call ramp(). Null: all busy.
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
    void ramp(const float* l) {   // `l`: take()'s return
        for (Fade& f : f_)
            if (f.l == l)
                for (int i = 0; i < kFrames; ++i) {
                    const float g = 1.0f - (float)(i + 1) / (float)kFrames;
                    f.l[i] *= g;
                    f.r[i] *= g;
                }
    }
    void play(const Owner* owner, float* left, float* right, int frames) {   // `right` null: one channel
        for (Fade& f : f_) {
            if (f.owner != owner) continue;
            const int n = frames < kFrames - f.at ? frames : kFrames - f.at;
            for (int i = 0; i < n; ++i) left[i] += f.l[f.at + i];
            for (int i = 0; right && i < n; ++i) right[i] += f.r[f.at + i];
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
    struct Fade {
        const Owner* owner = nullptr;
        int at = 0;
        float l[kFrames], r[kFrames];
    };
    Fade f_[cap::kStealFades];
};

}   // namespace audio
