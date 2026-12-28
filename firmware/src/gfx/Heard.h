#ifndef __GFX_HEARD_H
#define __GFX_HEARD_H

#include <math.h>

#include "gfx/Spectrum.h"

namespace gfx {

// How far a glide goes in `ms`, if it goes `part` of the way in 1/30 s.
inline float share(float part, float ms) { return 1.0f - powf(1.0f - part, ms * 0.03f); }

// Whether a page has just opened, and the time since its last picture, ms: all a scene needs that draws its effect's
// own levels and not the spectrum. It takes the pages' scratch, as Heard does: another page, or another lane, starts
// again.
struct Since {
    bool opened;
    float dtMs;
};
Since since(uint32_t key, uint32_t nowMs, bool arrives);

// A lane's spectrum now (up at once, down softly), the quiet shape that stays between its hits, and about a second of
// its past. It lives in the pages' scratch (gWaves, gPictureVoice): another page, or another lane, starts it again.
class Heard {
   public:
    static constexpr int kSpan = 80, kEveryMs = 66, kKept = 16;   // the past: columns a row, a row's time, rows
    static constexpr uint32_t kReachMs = (kKept - 2) * kEveryMs;
    // `now`: the spectrum just taken, or null: unreadable, so it stands. `key`: whose it is. `was`: the shape it opens
    // with, kSpan of them in dB; null: a low range. `playing`: what has been quiet for some time sinks away; stopped,
    // it stands. `arrives`: its place was just uncovered, so it glides to the sound of now.
    Heard(uint32_t key, uint32_t nowMs, const uint8_t* now, const float* was = nullptr, bool playing = false,
          bool arrives = false);
    bool opened() const { return opened_; }
    bool loud() const { return loud_; }
    float dtMs() const { return dt_; }   // since the last picture
    float now(int i) const;   // dB, i < kPitches
    float rest(int i) const;   // the quiet shape
    void past(uint32_t agoMs, float out[kSpan]) const;   // dB, two pitches a column; as far back as kReachMs

   private:
    bool opened_ = false, loud_ = false;
    float dt_ = 0.0f;
};

}   // namespace gfx

#endif
