#ifndef __GFX_PAGES_SURFACE_H
#define __GFX_PAGES_SURFACE_H

#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/scenes/Shapes.h"

// The sound as a surface: its tone, low to high, that swells while a note sounds and that every hit rolls through. COLOUR and the sampler's GRIT are
// it (ColourPicture.cpp), and so are the effects that act on one sound or on the mix (FxPicture.cpp).
namespace gfx::page {

constexpr int kFlat = kMainTop + 116, kHigh = kMainTop + 34, kLow = kMainTop + kMainH + 6;   // no lift, and the furthest up and down
constexpr float kPerDb = 4.0f;
constexpr int kFine = Canvas::kFine;
constexpr int rowOf(int fine) { return (fine + kFine / 2) / kFine; }
constexpr uint32_t kEmber = 0xff6a30;

// What a sound is put through on its way, each 0..1, as the surface shows it.
struct Wear {
    float drive = 0.0f, bits = 0.0f, rate = 0.0f;
    float compand = 0.0f, seam = 0.0f, wow = 0.0f, clip = 0.0f, mix = 1.0f;   // the sampler's GRIT
};

struct Surface {
    const Moves& m;
    float lift, swell;   // over the flat line, and how high its waves go, in pixels
    Wear w;
    int left = 0;                     // where it begins; it goes on to the right edge
    float flat = 0.0f;                // 0..1: how hard its waves and hits are clipped, the tone under them left as it is
    float slice = 0.0f, stop = 0.0f;  // PUNCH, in pixels, 0: none. REPEAT: the slice that comes round again; TAPE: where it has come to a stand

    // The tone it stands on, in 1/256 dB, a value a column in gColumns.b: a filter's `oct` octaves from its cutoff, or `at` a frequency.
    void tone(const FilterShape& s, float oct = 0.0f) const;
    template <class Db> void tone(Db at) const {
        for (int i = 0, n = cols(); i <= n; ++i) {
            const float db = at(hzAt((float)i / (float)n));
            gColumns.b[i] = (int16_t)((db < -120.0f ? -120.0f : db > 120.0f ? 120.0f : db) * 256.0f);
        }
    }
    // Its heights over that tone in gColumns.a, a value a screen column in 1/kFine px. `off`: how far this strand stands from the surface, `own` its phase.
    void shape(float off = 0.0f, float own = 0.0f) const;
    void line(Canvas& cv, int thick, uint32_t ink, uint32_t fill = 0, int alpha = 0) const;   // draws them
    void strand(Canvas& cv, const FilterShape& s, float oct, float stray, uint32_t ink) const;
    void frayed(Canvas& cv, const FilterShape& s, float drift, uint32_t ink) const;   // the strands the hits stray to with DRIFT
    void flames(Canvas& cv, float drive, uint32_t c, int every = 14) const;           // DRIVE, on the heights just made

   private:
    int cols() const { return (kWidth - left) / scenes::kPx; }
    float raw(float x, float off, float own) const;
    float worn(float h) const;
};

// A pool of light on the floor, `wide` across, in rows an art pixel high.
void pool(Canvas& cv, float x, float wide, float tall, uint32_t c, int alpha);
void shines(Canvas& cv, float x, float wide, float tall, uint32_t c);   // a light on the ground, brightest in its middle
// The dark edge of a place that is being uncovered (Panel::uncovers): over it, under the page's capsules and names
void openEdge(Canvas& cv, uint32_t c);
// Why a knob that was just turned is not heard yet, and what to turn.
void says(Canvas& cv, const char* what, int mid = kWidth / 2, int y = 142);

}  // namespace gfx::page

#endif
