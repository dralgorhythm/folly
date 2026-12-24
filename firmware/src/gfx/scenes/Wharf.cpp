#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// BAD LINE's place. The town and the quay are the backdrop; its lights, the telephone box, the squalls and Fern are figures of its cast, and the lamps'
// light and the snow are drawn.
namespace gfx::scenes {
namespace {

// Where tools/art/wharf.py paints them, art pixels
constexpr int kAcross = kWidth / kPx, kQuay = 106, kFirst = 49, kEach = 31, kRows = 3;
constexpr uint8_t kTall[BadLine::kBands] = {31, 35, 30, 36, 32, 34, 29, 35};
constexpr Figure kLights = {60, 42, 28, 33}, kFlake = {160, 42, 16, 8}, kPhone = {0, 12, 34, 78}, kSquall = {0, 92, 64, 88}, kFern[] = {{60, 1, 44, 36}, {106, 1, 44, 36}, {152, 1, 44, 36}, {198, 1, 44, 36}};
constexpr uint32_t kAmber = 0xf0a038, kWhite = 0xf0f8ff, kFrozen = 0xa8d8ff, kCream = 0xfff4d0, kVeil = 0x7888b0, kInk = 0x0e1428;

struct State { float loss, repeat, piece, together, swirl, tone, wet, light[BadLine::kBands], lost[BadLine::kBands], stuck[BadLine::kBands]; };
State gState;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
int alphaOf(float v) { return 32 * nearest(8.0f * unit(v)) * 255 / 256; }   // in eight steps, so what hardly changes is not sent again

}  // namespace

void wharf(Canvas& cv, const Backdrop* cast, uint32_t lane, const Heard& heard, const BadLine& to, const Moves& moves) {
    if (!cast) return;
    State& s = gState;
    const float frames = heard.dtMs() * 0.03f;
    const auto part = [&](float left) { return heard.opened() ? 1.0f : 1.0f - powf(left, frames); };
    const float way = part(0.62f), quick = part(0.4f);
    float* const now = &s.loss;
    const float knobs[] = {to.loss, to.repeat, to.piece, to.together, to.swirl, to.tone, to.wet};
    for (int i = 0; i < (int)(sizeof knobs / sizeof knobs[0]); ++i) now[i] += (knobs[i] - now[i]) * way;
    const float hit = ringing(moves, 30.0f, 160.0f);
    const auto figure = [&](const Figure& f, int x, int y, uint32_t c, uint32_t lit, int alpha, int flip = 0, int swing = 0, int phase = 0) {
        if (alpha > 0) cv.figure(x, y, f.w, f.h, *cast, f.x, f.y, c, lit, flip, alpha, swing, phase);
    };

    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const auto columns = [&](int from, int to, uint32_t a, uint32_t b, int alpha) { cv.columns(from * kPx, lo + from, hi + from, pick + from, to - from, a, b, kPx, alpha); };
    // LOSS is the cloud that hangs over them, in three layers: the more is lost, the lower it comes. (It drifts twice a second, not in every picture)
    const float drift = (float)(moves.runMs / 528u % 11900u) * 0.0528f;
    for (int x = 0; x < kAcross; ++x) hi[x] = pick[x] = 0;
    static constexpr uint32_t kCloud[] = {0x44547c, 0x384870, 0x2c3a5e};
    for (int layer = 0; layer < 3; ++layer) {   // count-ok: the layers
        const float down = (0.44f + 0.28f * (float)layer) * (17.0f + 26.0f * s.loss);
        for (int x = 0; x < kAcross; ++x) {
            const float puff = fabsf(sinf((float)x * 0.055f + (float)layer * 1.9f + drift)) + 0.5f * fabsf(sinf((float)x * 0.131f + (float)layer - 2.0f * drift));
            const int to_ = nearest(down + 8.0f * puff) * kPx;
            lo[x] = hi[x];
            if (to_ > hi[x]) hi[x] = (int16_t)to_;
        }
        columns(0, kAcross, kCloud[layer], 0, 255);
    }
    // the pieces of the sound on the wire, on their way over the water: PIECE is how long each is
    constexpr int kPole = 17, kSpan = 279;
    const float every = 14.0f + 66.0f * s.piece, gone = fmodf((float)(moves.runMs % 960000u) * 0.06f, every);
    for (int x = kPole; x < kPole + kSpan; ++x) {
        const float t = (float)(x - kPole) * (1.0f / (float)kSpan), at = fmodf((float)x - gone + 4.0f * every, every);
        lo[x] = (int16_t)(((int)(38.0f + t * 5.0f + 28.0f * t * (1.0f - t))) * kPx);
        hi[x] = (int16_t)(lo[x] + kPx);
        pick[x] = at >= 0.62f * every;
    }
    columns(kPole, kPole + kSpan, mix(lane, kCream, 130), kInk, 255);
    for (int x = 0; x < kAcross; ++x) pick[x] = 0;
    cv.fill(8 * kPx, 31 * kPx, 3 * kPx, 40 * kPx, kInk);   // (the pole's top stands before the cloud)
    cv.fill(2 * kPx, 39 * kPx, 18 * kPx, 2 * kPx, kInk);
    cv.fill(2 * kPx, 38 * kPx, 18 * kPx, kPx, 0xd4deec);

    // the lamps along the wharf: a pool of light each, which run into one as the bands go together
    constexpr int kFrom = 44, kTo = 300;
    for (int ring = 2; ring > 0; --ring) {   // count-ok: two steps of it, one in the other
        const float reach = (4.0f + 14.0f * s.together) * (float)ring * 0.6f, deep = (3.0f + 2.2f * s.together) * (float)ring;
        for (int x = kFrom; x < kTo; ++x) {
            const float off = fabsf((float)((x - kFirst + kEach) % kEach - 15)) / reach, h = off < 1.0f ? deep * sqrtf(1.0f - off * off) : 0.0f;
            lo[x] = (int16_t)(nearest((float)kQuay - 2.0f - h) * kPx);
            hi[x] = (int16_t)(h > 0.0f ? nearest((float)kQuay - 2.0f + h) * kPx : lo[x]);
        }
        columns(kFrom, kTo, 0xf4b868, 0, 110);
    }

    // the windows, from the ground up: as many as the band is loud, and the same in the water
    const uint32_t own = mix(lane, mix(kWhite, kAmber, nearest(255.0f * s.tone)), nearest(110.0f * (1.0f - s.tone)));
    float most = 0.0f;
    for (int i = 0; i < BadLine::kBands; ++i) {
        constexpr int kIn = 2 * Heard::kSpan / BadLine::kBands;
        float db = -90.0f;
        for (int k = 0; k < kIn; ++k) db = fmaxf(db, fmaxf(heard.now(kIn * i + k), heard.rest(kIn * i + k)));
        const float want = unit((db + 66.0f) * (1.0f / 48.0f)) * to.through[i];
        s.light[i] += (want - s.light[i]) * (want > s.light[i] ? quick : part(0.8f));
        s.lost[i] += (1.0f - to.through[i] - s.lost[i]) * quick;
        s.stuck[i] += (to.stuck[i] - s.stuck[i]) * quick;
        most = fmaxf(most, s.stuck[i]);
        // (their light comes up from the ground floor to the gable)
        const int floors = (kTall[i] - 8) / kRows, all = 2 * floors + 15, up = nearest((float)all * s.light[i]), x = (kFirst + kEach * i + 2) * kPx;   // count-ok: as the painter has them
        const uint32_t c = mix(kFrozen, own, nearest(255.0f * s.stuck[i])), lit = mix(0xffffff, kCream, nearest(255.0f * s.stuck[i]));
        if (up <= 0) continue;
        const Figure f = {(int16_t)(kLights.x + 32 * (floors - 7)), (int16_t)(kLights.y + all - up), kLights.w, (int16_t)up};   // count-ok: the lowest floors are 7
        figure(f, x, (kQuay - 7 - kTall[i] + all - up) * kPx, c, lit, 255);
        const int seen = up < 24 ? up : 24;   // count-ok: rows of open water
        figure({f.x, (int16_t)(kLights.y + all - seen), f.w, (int16_t)seen}, x, (kQuay + 4) * kPx, c, c, 96, Canvas::kUpset, kPx, (int)(moves.runMs / 198u % 64u));
    }

    // a lost piece is behind a squall. What the top four have left swims, and their squalls with it
    const int picture = (int)(moves.runMs / 99u % 4u);
    for (int i = 0; i < BadLine::kBands; ++i) {
        const Figure f = {(int16_t)(kSquall.x + kSquall.w * ((picture + i) % 4)), kSquall.y, kSquall.w, kSquall.h};
        const float curl = s.swirl * (i < BadLine::kBands / 2 ? 4.0f : 11.0f), at = (float)i * 2.1f;
        const int x = nearest(((float)(kFirst + kEach * i + 15 - kSquall.w / 2) + curl * swaying(moves.runMs, 2400, at)) * kPx), y = nearest((40.0f + 0.6f * curl * swaying(moves.runMs, 2400, at + 0.5f * kPi)) * kPx);
        figure(f, x, y, kVeil, 0xd4e0f0, alphaOf(s.lost[i] * (0.2f + 0.8f * s.wet)));
    }

    // our side. How deep the snow lies is WET. The telephone rings while the line hangs: it is as bright as REPEAT, and shakes
    for (int x = 0; x < kAcross; ++x) {
        hi[x] = 142 * kPx;
        lo[x] = (int16_t)fminf((float)hi[x], (float)nearest((143.5f - 11.0f * s.wet - 1.4f * sinf((float)x * 0.037f + 1.0f) - 0.7f * sinf((float)x * 0.11f)) * kPx));
    }
    columns(0, kAcross, 0xd4deec, 0, 255);
    const int shakes = most > 0.4f && moves.runMs / 60u % 5u < 3u ? (moves.runMs / 60u % 2u ? kPx : -kPx) : 0;
    const float glass = unit(0.05f + 0.6f * s.repeat + 0.35f * most);
    figure(kPhone, 17 * kPx + shakes, 69 * kPx, mix(kAmber, 0x6c5048, nearest(255.0f * glass)), mix(0xffffff, 0xb89868, nearest(255.0f * glass)), 255);
    for (int k = 0; k < 3; ++k) {   // count-ok: three rings of the bell on each side
        const float on = s.repeat * 4.0f - (float)k;   // (REPEAT says how many, and they light when it rings)
        const int alpha = alphaOf(unit(on) * (0.25f + 0.75f * most)), tall = 10 + 8 * k;
        if (alpha > 0) for (int side = -1; side < 2; side += 2) {
            const int x = 34 + side * (20 + 5 * k);
            cv.fill(x * kPx, (90 - tall / 2) * kPx, kPx, tall * kPx, kCream, alpha);
            for (int end = -1; end < 2; end += 2) cv.fill((x - side) * kPx, (90 + end * (tall / 2 + 1) - 1) * kPx, kPx, 2 * kPx, kCream, alpha);
        }
    }
    figure(kFern[(hit > 0.5f ? 2 : 0) + (int)(moves.runMs / 420u % 2u)], 52 * kPx, 109 * kPx, 0, 0, 255);

    // the snow: how much is WET and LOSS, how long a streak the pieces' length, and it curls with SWIRL
    constexpr int kFlakes = 50;
    const int flakes = nearest((float)kFlakes * s.wet * (0.4f + 0.6f * s.loss)), streak = nearest(3.0f + 13.0f * s.piece);
    const float t = (float)(moves.runMs % 960000u) * 0.03f;
    for (int i = 0; i < flakes; ++i) {
        const uint32_t h = (uint32_t)(i + 1) * 2654435761u;
        const int near = i % 3;
        const float pace = 2.2f + 2.4f * (float)near, curl = (float)(h >> 7 & 255u) * 0.0246f + t * 0.13f;
        const int span = kAcross + 40, x = (int)((h >> 20) % (uint32_t)span) - (int)fmodf(pace * t, (float)span), y = (int)((h >> 9) % 180u) + (int)fmodf(pace * 0.5f * t, 180.0f);
        const float sx = (float)((x + span) % span - 20) + 13.0f * s.swirl * sinf(curl), sy = (float)(y % 180) + 11.0f * s.swirl * cosf(curl);
        const int wide = near ? streak : (streak + 1) / 2;
        figure({kFlake.x, (int16_t)(kFlake.y + 10 * near), (int16_t)wide, kFlake.h}, nearest(sx * kPx), nearest(sy * kPx), 0xb8c6dc, 0xf4f8fc, 255);
    }
}

}  // namespace gfx::scenes
