#include "engines/Live.h"
#include "gfx/Bench.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Bakery.h"
#include "gfx/scenes/Scene.h"

// LIVE: a lamp on a rail over the bakery's bench. It hangs over the sound WHEN says, higher or lower by TUNE, leaning
// with REVERSE, and its light is the lane's own sound: it comes and goes by ATTACK to RELEASE. PLAYS: the lane's steps
// on the bench's edge.
namespace gfx::scenes {
namespace {
using namespace bakery;
namespace lv = engines::live;

constexpr int kRailY = 30, kRailX = 110, kLevel = 55, kLights = 4;   // the lamp's foot at TUNE 0
constexpr float kLean = 0.34f, kOpens = 0.17f;   // art px a row
constexpr uint32_t kRail = 0x6a5460, kDark = 0x10122a, kWarm = 0xfff0d0, kBulb = 0xfff4c8, kCold = 0x7c7890;

struct State {
    uint32_t hit = 0, was = 0;
    int number = -1;   // of the sound that plays
    float from = 0.0f;   // the runner's step at the hit
    float shownMs = 0.0f;   // since a knob that shapes the light began to turn
    float lean = 0.0f, high = 0.0f;
    float x = 0.0f, off = 0.0f;   // off: what is left of the way from where it hung before
    int when = -1;
    bool shows = false;
} gState;

float lightAt(const int16_t* v, float ms, float gateMs) {
    const float attack = (float)v[lv::ATTACK], decay = (float)v[lv::DECAY], sustain = (float)v[lv::SUSTAIN] * 0.001f;
    const auto held = [&](float at) {
        return at < attack ? at / attack : sustain + (1.0f - sustain) * expf(-kDb60 * (at - attack) / decay);
    };
    if (gateMs <= 0.0f || ms < gateMs) return held(ms);
    return held(gateMs) * expf(-kDb60 * (ms - gateMs) / (float)v[lv::RELEASE]);
}

struct Lamp {
    float x, foot, lean;   // where its light falls, its own height, 0..1
    int to;   // the row its light falls on
    int hangs() const { return nearest(fminf(x + lean * kLean * ((float)to - foot), 311.0f)); }   // on the page
};

// Two flat steps, the inner one paler.
void cone(Canvas& cv, const Lamp& l, uint32_t lane, float on) {
    const float tall = (float)l.to - l.foot, x0 = (float)l.hangs(), way = l.x - x0, opens = tall * kOpens;
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    for (int step = 0; step < 2; ++step) {
        const float f = step ? 0.55f : 1.0f, flat = step ? 2.0f : 3.4f, half = (4.0f + opens) * f;
        const int from = (int)floorf(fminf(l.x - half, x0 - 4.0f)), to = (int)ceilf(fmaxf(l.x + half, x0 + 4.0f)) + 1;
        const int cols = to - from < kWaveCols ? to - from : kWaveCols;
        for (int i = 0; i < cols; ++i) {
            const float c = (float)(from + i);
            float t0 = 0.0f, t1 = 1.0f;
            for (int side = -1; side <= 1; side += 2) {   // inside both edges
                const float off = (float)side * (c - x0) - 4.0f * f, runs = (float)side * way + f * opens;
                if (fabsf(runs) < 0.01f) {
                    if (off > 0.0f) t1 = -1.0f;
                } else if (runs > 0.0f) t0 = fmaxf(t0, off / runs);
                else t1 = fminf(t1, off / runs);
            }
            const float part = (c - l.x) / half, bow = part * part < 1.0f ? flat * sqrtf(1.0f - part * part) : 0.0f;
            const int top = nearest(l.foot + t0 * tall), foot = nearest(l.foot + t1 * tall + (t1 >= 1.0f ? bow : 0.0f));
            lo[i] = (int16_t)(top * kPx);
            hi[i] = (int16_t)((foot > top && t1 >= t0 ? foot : top) * kPx);
            gColumns.pick[i] = 0;
        }
        cv.columns(from * kPx, lo, hi, gColumns.pick, cols, step ? mix(lane, kWarm, 115) : lane, 0, kPx,
                   nearest((step ? 92.0f : 107.0f) * on));
    }
}

void shade(Canvas& cv, const Lamp& l, uint32_t lane, bool lit) {
    constexpr int kRows = 9;
    const int x = l.hangs(), foot = nearest(l.foot);
    art(cv, x, kRailY + 1, x + 1, foot - 8, kDark);
    for (int i = 0; i < kRows; ++i) {
        const float half = 1.6f + 0.78f * (float)i;
        const int over = nearest(l.lean * (float)(4 - i) * 0.62f), from = nearest((float)x - half) + over,
                  y = foot - kRows + i;
        art(cv, from, y, nearest((float)x + half) + 1 + over, y + 1, i > 6 ? mix(lane, kDark, 160) : lane);
        art(cv, from, y, from + 2, y + 1, mix(lane, 0xffffff, 190));
    }
    const int over = nearest(-l.lean * 2.6f);
    art(cv, x - 3 + over, foot, x + 4 + over, foot + 2, lit ? kBulb : kCold);
}
}   // namespace

void lampAndBread(Canvas& cv, const HitFaceIn& in, uint32_t lane) {
    if (!in.live) return;
    State& s = gState;
    const LiveIn& h = *in.live;
    const Bench& b = *h.bench;
    const int16_t* const v = in.v;
    const float dt = fminf((float)(h.nowMs - s.was), 1000.0f), now = b.step();
    s.was = h.nowMs;
    const int when = v[lv::WHEN];
    const bool open = v[lv::PLAYS] == lv::ALWAYS && !h.shut, back = v[lv::REVERSE] != 0;
    const float speed = exp2f((float)v[lv::TUNE] * (0.1f / 12.0f));

    // the thing it plays, or would
    int thing = -1;
    if (when >= lv::HIT1) thing = b.last(when >= lv::LOW ? when - lv::LOW : -1, when >= lv::LOW ? 0 : when - lv::HIT1);
    const bool struck = h.hitAtMs != s.hit;
    if (struck) s.hit = h.hitAtMs, s.number = thing < 0 ? -1 : b[thing].number, s.from = now;
    const float ms = (float)in.ageMs, gone = ms / h.stepMs;
    if (in.sounding && s.number >= 0 && when >= lv::HIT1)
        for (int i = 0; i < b.count(); ++i)
            if (b[i].number == s.number) thing = i;

    // where on the bar
    constexpr float kAgo[] = {0.0f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f};   // steps
    static constexpr uint8_t kEmpty[] = {15, 14, 13, 12, 11, 10, 9, 8, 6, 4, 2};   // of HIT1 on: with no such sound
    static_assert(sizeof kEmpty == lv::kWhens - lv::HIT1, "a place each");
    float at;
    if (when < lv::HIT1) {
        const float ago = kAgo[when], piece = fmaxf(ago, 1.0f);
        at = now - ago;
        if (back && (in.sounding || open)) {
            const float from = open ? floorf(now / piece) * piece : s.from, in_ = open ? now - from : gone;
            at = from - fmodf(in_, piece);
        } else if (back) at = now;
    } else if (thing < 0) at = (float)kEmpty[when - lv::HIT1];
    else {
        const float lasts = b[thing].lasts >= kLong ? b[thing].lasts : 0.0f, way = fminf(gone * speed, lasts),
                    into = in.sounding ? way : 0.0f;
        at = b[thing].at + (back ? lasts - into : into);
    }
    at -= floorf(at * (1.0f / 16.0f)) * 16.0f;
    if (when < lv::HIT1)
        for (int i = 0; i < b.count(); ++i)   // what lies there
            if (float in = at - b[i].at; (in < -0.5f ? in += 16.0f : in) < fmaxf(b[i].lasts, 0.6f)) thing = i;

    // its light. A knob that shapes it shows it, over and over, with nothing playing
    constexpr float kShowMs = 1800.0f, kHoldsMs = 500.0f;
    if (in.sounding || (float)in.turnMs > kShowMs) s.shows = false;
    else if (h.active >= lv::ATTACK && h.active <= lv::RELEASE && !s.shows) s.shows = true, s.shownMs = 0.0f;
    else s.shownMs += dt;
    float on = 0.0f;
    if (open && when < lv::HIT1) on = 1.0f;
    else if (in.sounding) on = lightAt(v, ms, h.gateMs);
    else if (s.shows) {
        const float gate = (float)v[lv::ATTACK] + kHoldsMs, all = gate + fminf((float)v[lv::RELEASE], 2000.0f) + 200.0f;
        on = lightAt(v, fmodf(s.shownMs, all), gate);
    }
    on = ceilf(unit(on) * (float)kLights - 0.05f) / (float)kLights;

    const float pace = 1.0f - expf(-dt * (1.0f / 60.0f));
    s.lean += ((back ? 1.0f : 0.0f) - s.lean) * pace;
    s.high += ((float)v[lv::TUNE] * (12.0f / 240.0f) - s.high) * pace;
    // it swings over to another sound, and is exact while it follows one
    const float to = fminf(placeX(at), placeX(15.2f));
    if (!open && s.when >= 0 && (struck || when != s.when || when >= lv::HIT1) &&
        fabsf(to + s.off - s.x) > (float)kApart)
        s.off = s.x - to;
    s.off *= expf(-dt * (1.0f / 22.0f));
    if (fabsf(s.off) > 4.0f) on = 0.0f;   // dark on its way
    s.when = when;
    s.x = to + s.off;
    const Lamp lamp{s.x, (float)kLevel - s.high, s.lean, kRow[thing < 0 ? 0 : b[thing].band] - 1};

    const Baking bakes = oven(cv, {peakDb(b.level()), h.stepMs * 16.0f}, dt);
    timer(cv, 0);
    burst(cv);
    gasTap(cv, 0.0f);
    art(cv, kRailX, kRailY, kWaveCols, kRailY + 1, kRail);
    art(cv, kRailX, kRailY + 1, kWaveCols, kRailY + 2, kDark);
    const uint32_t run = in.moves.runMs % 3300;
    const Pose pose = bakes.burns                                                       ? Starts
        : in.moves.running && run < 130                                                 ? Blinks
        : in.moves.slow.ms > 200 && in.moves.slow.ms < 1500 && in.moves.slow.n % 3 == 1 ? Looks
                                                                                        : Rests;
    if (in.cast) baker(cv, *in.cast, pose);
    if (on > 0.0f) cone(cv, lamp, lane, on);
    if (in.cast) {
        bread(cv, *in.cast, b, h.stepMs, on > 0.3f ? thing : -1, lamp.x);
        hands(cv, *in.cast, pose);
        fern(cv, *in.cast, bakes.rise);
    }
    shade(cv, lamp, lane, on > 0.0f);

    const uint32_t rim = mix(lane, 0xffffff, 190);
    if (open) {
        art(cv, kLeft, kFront, kRight, kFront + 4, lane);
        art(cv, kLeft, kFront, kRight, kFront + 1, rim);
    } else
        for (int i = 0; i < Bench::kPlaces; ++i) {
            if (!(h.steps >> i & 1)) continue;
            const int x = nearest(placeX((float)i));
            art(cv, x - 3, kFront, x + 3, kFront + 4, lane);
            art(cv, x - 3, kFront, x + 3, kFront + 1, rim);
        }
    if (b.goes()) runner(cv, now);
}

}   // namespace gfx::scenes
