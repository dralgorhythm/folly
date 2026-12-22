#include "gfx/scenes/Envelope.h"
#include "gfx/WaveScratch.h"

#include "gfx/WaveScratch.h"

namespace gfx {
namespace scenes {

float Envelope::at(float ageMs) const {
    if (ageMs < (float)attack) return ageMs / (float)attack;
    const float s = (float)sustain * 0.001f;
    return s + (1.0f - s) * expf(-kDb60 * (ageMs - (float)attack) / (float)decay);
}

EnvelopeLine::EnvelopeLine(const Envelope& e, int x0, int top, int foot, float scale, int hold) : ms{(float)e.attack, (float)e.decay, (float)e.release} {
    x[0] = x0;
    x[1] = x[0] + 9 + nearest(scale * root4(ms[0]));
    x[2] = x[1] + 12 + nearest(scale * root4(ms[1]));
    x[3] = x[2] + hold + nearest((float)(e.sustain * hold) * 0.001f);
    x[4] = x[3] + 12 + nearest(scale * root4(ms[2]));
    y[0] = y[4] = foot;
    y[1] = top;
    y[2] = y[3] = foot - nearest((float)(e.sustain * (foot - top - 6)) * 0.001f);
}

void EnvelopeLine::draw(Canvas& cv, int thick, uint32_t c, int fill) const {
    int16_t* const ys = gColumns.a;
    int n = 0;
    for (int s = 0; s < 4; ++s)   // count-ok: the lines between the five
        for (; n < kWidth && x[0] + n < x[s + 1]; ++n) ys[n] = (int16_t)(y[s] + (y[s + 1] - y[s]) * (x[0] + n - x[s]) / (x[s + 1] - x[s]));
    if (fill < 0) cv.curve(x[0], ys, n, thick, c);
    else cv.curve(x[0], ys, n, thick, c, y[0], (uint32_t)fill, 255);
}

bool EnvelopeLine::head(float ageMs, int& hx, int& hy) const {
    const int s = ageMs < ms[0] ? 0 : 1;
    const float u = s == 0 ? ageMs / ms[0] : (ageMs - ms[0]) / ms[1];
    if (u >= 1.0f) return false;
    hx = x[s] + nearest(u * (float)(x[s + 1] - x[s]));
    hy = y[s] + nearest(u * (float)(y[s + 1] - y[s]));
    return true;
}

}  // namespace scenes
}  // namespace gfx
