#ifndef __GFX_SPECTRUM_H
#define __GFX_SPECTRUM_H

#include <stdint.h>

// What a stretch of sound is made of, for a picture: how loud it is at each of kPitches pitches, 28 Hz to 11 kHz, evenly spaced as the ear has them.
// For the main loop only. It works in gColumns (gfx/WaveScratch.h) and keeps nothing.
namespace gfx {
namespace spectrum {

constexpr int kSamples = 2048;       // at kRate: 93 ms, enough to tell one bass note from the next
constexpr float kRate = 22050.0f;
constexpr int kPitches = 160;        // two art pixels each
constexpr float kFrom = 28.0f, kTo = 11000.0f;
constexpr float kFloorDb = -90.0f;   // a height of 0; two steps to a dB from there

float pitchAt(float i);              // Hz
float decibels(float power);         // of a power (an amplitude squared), to about 0.05 dB
// `ring`: kSamples of 16 bits, the oldest at `head`. A top as loud as the bass measures quieter than it sounds, so the pitches are leaned by 3.2 dB an octave.
void of(const int16_t* ring, int head, uint8_t out[kPitches]);

}  // namespace spectrum
}  // namespace gfx

#endif
