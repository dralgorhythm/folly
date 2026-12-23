#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// EQ's place. The garden and its pool are the backdrop; the two rows of jets are drawn here. A column of the picture belongs to one jet, the one it is
// nearest to, so a row is four commands: what falls, what rises, the light that goes up in it, and the foam where it turns over.
namespace gfx::scenes {
namespace {

using theatre::kTones;
constexpr int kLeft = 15, kRight = 305, kColumns = kRight - kLeft;   // between the curtain's sides
constexpr uint32_t kBrass = 0xffd860;

struct Glide { float all[kTones], lane[kTones]; };
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// A row of jets: low pitches wide, high ones narrow, and as many of them as there is room for
struct Row {
    int base;               // the pipe's upper edge
    float wide, narrower;   // a jet's width at the left, and how much less it is at the right
    float gap;
    int turned;             // the part whose knob is being turned, -1: none
    bool falls;             // the near one: drops run down beside it, and light runs up in it
    uint32_t dark, body, lit, foam;
};
template <class Height>
void row(Canvas& cv, const Row& r, uint32_t runMs, const Height& heightAt) {
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    for (int layer = 0; layer < 4; ++layer) {   // count-ok: falls, body, light, foam
        float x = (float)kLeft - 2.0f;
        for (int k = 0; x < (float)kRight; ++k) {
            const float q = x / (float)(kWidth / kPx), w = r.wide - r.narrower * q, step = w + r.gap - 0.25f * r.gap * q, cx = x + 0.5f * w;
            const float h = heightAt(cx), top = (float)r.base - h, round_ = 0.56f * w + 0.4f, from = x - 0.5f * (step - w);
            const float run = (float)(runMs % 100000u) * 0.03f + (float)k * 3.0f, drop = run - 7.0f * floorf(run * (1.0f / 7.0f));
            for (int c = nearest(from); c < nearest(from + step); ++c) {
                if (c < kLeft || c >= kRight) continue;
                const float d = (float)c + 0.5f - cx, off = fabsf(d);
                float a = 0.0f, b = 0.0f;
                const float bent = (2.0f * off / w - 0.36f) * 1.9f, u = bent > 0.0f ? sqrtf(bent) : 0.0f, out = off / round_;
                const float arc = fminf(15.0f, 2.0f + 0.26f * h);
                const int grain = (c * 7 + k * 5) & 7;   // no two strands alike
                if (layer == 0) {   // it turns over and comes down on both sides, in strands
                    if (out > 0.55f && h > 4.0f) a = top + arc * (out - 0.45f) * (out - 0.45f), b = fminf(a + 2.0f + 0.10f * arc * (float)grain + (r.falls ? drop * 0.6f : 2.0f), (float)r.base);
                } else if (layer == 1) {   // thin where it leaves the pipe, wide where it turns over
                    if (u < 1.0f) a = top, b = (float)r.base - u * h;
                } else if (layer == 2) {   // the light runs up it
                    const float part = (run * 0.11f + 0.21f * (float)grain), at = h * (part - floorf(part));
                    if (r.falls && off < 0.36f * w && h > 8.0f) a = fmaxf((float)r.base - at - 0.16f * h, top), b = fminf((float)r.base - at, (float)r.base - u * h);
                } else {                   // a crown of three
                    const float mid = 1.0f - out * out * 1.7f, side = 1.0f - (out - 0.8f) * (out - 0.8f) * 6.0f;
                    const float up = fmaxf(mid > 0.0f ? 0.50f * sqrtf(mid) : -9.0f, side > 0.0f ? 0.34f * sqrtf(side) - 0.22f : -9.0f);
                    if (up > -1.0f) a = top - up * round_, b = fminf(top + (0.18f + 0.40f * out * out) * round_ + 1.0f, (float)r.base);
                }
                lo[c - kLeft] = (int16_t)nearest(a * kPx);
                hi[c - kLeft] = (int16_t)nearest(fmaxf(a, b) * kPx);
                pick[c - kLeft] = layer == 1 ? d < -0.15f * w : (grain & 1) != 0;
            }
            x += step;
        }
        const uint32_t c = layer == 0 ? r.dark : layer == 1 ? r.body : layer == 2 ? r.lit : r.foam;
        cv.columns(kLeft * kPx, lo, hi, pick, kColumns, c, layer == 3 ? r.foam : r.lit, kPx);
    }
    // the part a knob moves: its valves are open
    if (r.turned < 0) return;
    const int low = theatre::columnOf(theatre::kLowHz), high = theatre::columnOf(theatre::kHighHz), x0 = r.turned == 0 ? kLeft : r.turned == 1 ? low : high, x1 = r.turned == 0 ? low : r.turned == 1 ? high : kRight;
    cv.fill(x0 * kPx, r.base * kPx, (x1 - x0) * kPx, 2 * kPx, kBrass);
}

}  // namespace

void fountains(Canvas& cv, const Heard& heard, const Ensemble* ten, const Eq& to, const Moves& moves) {
    Glide& g = gGlide;
    const float way = heard.opened() ? 1.0f : 1.0f - powf(0.6f, heard.dtMs() * 0.03f);
    for (int i = 0; i < kTones; ++i) g.all[i] += (to.all[i] - g.all[i]) * way, g.lane[i] += (to.lane[i] - g.lane[i]) * way;
    // a dB of a knob is seen more than one of the sound: the sound has it too, but it may be silent there
    const auto tall = [](float db, float size, float tone, float each, float least, float most) { return fminf(fmaxf(least + size * unit((db + 62.0f) * (1.0f / 46.0f)) + each * tone, 2.0f), most); };
    const auto pitchAt = [](float x) { return fminf(fmaxf(x * ((float)Heard::kSpan / (float)(kWidth / kPx)), 0.0f), (float)(Heard::kSpan - 1)); };
    const auto heardAt = [&](int i) { return fmaxf(fmaxf(heard.now(2 * i), heard.now(2 * i + 1)), fmaxf(heard.rest(2 * i), heard.rest(2 * i + 1))); };
    // everything's row is the white one, behind the lane's; with no lane shown it stands in front, as big as theirs
    const int open = to.turned >= kTones ? to.turned - kTones : -1;
    const bool alone = !ten;
    const Row far = {118, 8.4f, 5.2f, 3.6f, open, false, 0x94c8e4, 0xb4dcf0, 0xe4f4fc, 0xfafeff}, near = {140, 12.5f, 7.0f, 5.2f, open, true, 0x94c8e4, 0xb4dcf0, 0xe4f4fc, 0xfafeff};
    row(cv, alone ? near : far, moves.runMs, [&](float x) {
        const int i = (int)pitchAt(x);
        float db = alone ? heardAt(i) : -90.0f;
        for (int l = 0; l < cap::kLanes && !alone; ++l) db = fmaxf(db, ten->at(l, i) + to.lanes[l].gain);
        return tall(db, alone ? 45.0f : 30.0f, theatre::lift(g.all, spectrum::pitchAt(2.0f * (float)i)), 1.8f, alone ? 16.0f : 8.0f, alone ? 84.0f : 66.0f);
    });
    if (alone) return;
    const uint32_t c = to.lanes[to.shown].c;
    row(cv, {140, 12.5f, 7.0f, 5.2f, to.turned < kTones ? to.turned : -1, true, mix(c, 0x2c6898, 170), c, mix(c, 0xffffff, 150), mix(c, 0xffffff, 80)}, moves.runMs, [&](float x) {
        const int i = (int)pitchAt(x);
        return tall(heardAt(i), 41.0f, theatre::lift(g.lane, spectrum::pitchAt(2.0f * (float)i)), 1.7f, 16.0f, 84.0f);
    });
}

}  // namespace gfx::scenes
