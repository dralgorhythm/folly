#ifndef __GFX_HEARD_H
#define __GFX_HEARD_H

#include "gfx/Spectrum.h"

// What a page has heard of a lane: its spectrum now, as the eye can follow it (up at once, down softly), the quiet shape that stays standing between
// its hits, and about a second of its past, for the echoes. It lives in the pages' scratch (gWaves, gPictureVoice): one page is on the screen at a
// time, and another page, or another lane, starts it again.
namespace gfx {

class Heard {
   public:
    static constexpr int kSpan = 80, kEveryMs = 66, kKept = 16;   // the past: columns a row, a row's time, rows
    static constexpr uint32_t kReachMs = (kKept - 2) * kEveryMs;
    // `now`: the spectrum just taken (gfx/Spectrum.h), or null: the sound can't be read, it stands as it was. `key`: whose it is.
    // `was`: the shape it opens with, kSpan of them in dB; null: a low range, as nothing has been heard yet. `playing`: what has been quiet for some
    // time sinks away; stopped, it stands as it was.
    // `arrives`: its place has just been uncovered, where it stood still (gfx/Screen.cpp): it glides from there to the sound of now.
    Heard(uint32_t key, uint32_t nowMs, const uint8_t* now, const float* was = nullptr, bool playing = false, bool arrives = false);
    bool opened() const { return opened_; }
    bool loud() const { return loud_; }                  // something sounds
    float dtMs() const { return dt_; }                   // since the last picture
    float now(int i) const;                              // dB, i: 0..kPitches - 1
    float rest(int i) const;                             // the shape that stays
    void past(uint32_t agoMs, float out[kSpan]) const;   // dB, two pitches a column; as far back as kReachMs

   private:
    bool opened_ = false, loud_ = false;
    float dt_ = 0.0f;
};

}  // namespace gfx

#endif
