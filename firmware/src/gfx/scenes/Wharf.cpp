#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// BAD LINE's place. The town and the quay are the backdrop; its lights, the telephone box, the snow before a lost house and Fern are figures of its cast, and the lamps'
// light and the snow are drawn.
namespace gfx::scenes {
namespace {

// Where tools/art/wharf.py paints them, art pixels
constexpr int kAcross = kWidth / kPx, kQuay = 106, kFirst = 49, kEach = 31, kRows = 3;
constexpr uint8_t kTall[BadLine::kBands] = {31, 35, 30, 36, 32, 34, 29, 35};
constexpr Figure kLights = {60, 42, 28, 33}, kFlake = {160, 42, 16, 8}, kPhone = {0, 12, 34, 78}, kSquall = {0, 92, 40, 72}, kPool = {200, 148, 33, 19}, kHouse = {200, 92, 32, 53}, kFern[] = {{60, 1, 44, 36}, {106, 1, 44, 36}, {152, 1, 44, 36}, {198, 1, 44, 36}};
constexpr uint32_t kAmber = 0xd86810, kWhite = 0xffecb4, kFrozen = 0xa8d8ff, kCream = 0xfff4d0, kNight = 0x2a3660, kInk = 0x0e1428;

struct State {
    float loss, repeat, piece, together, swirl, tone, wet;   // as BadLine starts
    float light[BadLine::kBands], goal[BadLine::kBands], lost[BadLine::kBands], dim[BadLine::kBands], stuck[BadLine::kBands];   // goal: how much of it comes through, as dealt
    float luck, gust;   // where the gust of a new deal has got to: houses
    float gone;         // the pieces on the wire: how far, of one
    uint32_t ranMs, pictures;
    uint8_t dark[BadLine::kBands];   // the steps of dim it is drawn at
};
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
    for (int i = 0; i < 7; ++i) (&s.loss)[i] += ((&to.loss)[i] - (&s.loss)[i]) * way;   // count-ok: the knobs
    // LUCK deals the houses again, behind a gust that runs along the wharf
    if (heard.opened()) s.luck = to.luck, s.gust = 99.0f;
    if (s.gust > (float)BadLine::kBands + 1.0f && s.luck != to.luck) s.luck = to.luck, s.gust = -1.0f;
    if (s.gust < 99.0f) s.gust += 0.6f * frames;
    const float hit = ringing(moves, 30.0f, 160.0f);
    const auto figure = [&](const Figure& f, int x, int y, uint32_t c, uint32_t lit, int alpha, int flip = 0, int swing = 0, int phase = 0) {
        if (alpha > 0) cv.figure(x, y, f.w, f.h, *cast, f.x, f.y, c, lit, flip, alpha, swing, phase);
    };

    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    const auto columns = [&](int from, int to, uint32_t a, uint32_t b, int alpha) { cv.columns(from * kPx, lo + from, hi + from, pick + from, to - from, a, b, kPx, alpha); };
    // LOSS is the cloud that hangs over them, in two layers: the more is lost, the lower it comes
    for (int x = 0; x < kAcross; ++x) hi[x] = pick[x] = 0;
    for (int layer = 0; layer < 2; ++layer) {   // count-ok: the layers
        const float down = (0.62f + 0.38f * (float)layer) * (17.0f + 26.0f * s.loss);
        for (int x = 0; x < kAcross; ++x) {
            const float at = (float)x * 0.055f + (float)layer * 1.9f;
            lo[x] = hi[x];
            hi[x] = (int16_t)(nearest(down + 8.0f * fabsf(sinf(at)) + 4.0f * fabsf(sinf(2.4f * at))) * kPx);
            if (hi[x] < lo[x]) hi[x] = lo[x];
        }
        columns(0, kAcross, layer ? 0x303e64 : 0x40507a, 0, 255);
    }
    // the pieces of the sound on the wire, on their way over the water: PIECE is how long each is
    constexpr int kPole = 17, kSpan = 279;
    const float every = 14.0f + 66.0f * s.piece;
    if (const uint32_t ms = moves.runMs - s.ranMs; ms < 1000u) s.gone += (float)ms * 0.06f / every;
    s.ranMs = moves.runMs;
    s.gone -= floorf(s.gone);
    for (int x = kPole; x < kPole + kSpan; ++x) {
        const float t = (float)(x - kPole) * (1.0f / (float)kSpan), at = (float)(x - kPole) / every - s.gone + 1.0f;
        lo[x] = (int16_t)(((int)(38.0f + t * 5.0f + 28.0f * t * (1.0f - t))) * kPx);
        hi[x] = (int16_t)(lo[x] + 2 * kPx);
        pick[x] = at - floorf(at) >= 0.62f;
        if (pick[x]) hi[x] = (int16_t)(lo[x] + kPx);
    }
    columns(kPole, kPole + kSpan, mix(lane, kCream, 130), kInk, 255);
    for (int x = 0; x < kAcross; ++x) pick[x] = 0;
    cv.fill(8 * kPx, 31 * kPx, 3 * kPx, 40 * kPx, kInk);   // (the pole's top stands before the cloud)
    cv.fill(2 * kPx, 39 * kPx, 18 * kPx, 2 * kPx, kInk);
    cv.fill(2 * kPx, 38 * kPx, 18 * kPx, kPx, 0xd4deec);

    // the windows, from the ground up: as many as the band is loud, and the same in the water
    const uint32_t own = mix(lane, mix(kWhite, kAmber, nearest(255.0f * s.tone)), nearest(64.0f * (1.0f - s.tone)));
    float most = 0.0f;
    ++s.pictures;
    for (int i = 0; i < BadLine::kBands; ++i) {
        constexpr int kIn = 2 * Heard::kSpan / BadLine::kBands;
        float db = -90.0f;
        for (int k = 0; k < kIn; ++k) db = fmaxf(db, fmaxf(heard.now(kIn * i + k), heard.rest(kIn * i + k)));
        const bool turn = heard.opened() || (s.pictures + (uint32_t)i) % 2u == 0u;   // (every other house in one picture, the rest in the next: all eight are a long one)
        if (turn && s.gust >= (float)i) s.goal[i] = to.through[i];
        const float want = unit((db + 66.0f) * (1.0f / 48.0f)) * s.goal[i], veil = fmaxf(1.0f - s.goal[i], unit(1.4f - fabsf(s.gust - (float)i)));
        if (to.stuck[i] < 0.5f || s.goal[i] < 0.5f) s.light[i] += (want - s.light[i]) * (want > s.light[i] || s.goal[i] < 0.5f ? quick : part(0.8f));   // (one that hangs stays as it was)
        // the snow comes at once and thins out slowly, a step each time its own picture changes: short pieces don't make it blink
        if (veil > s.lost[i] || heard.opened() || !moves.running || (moves.runMs + 33u * (uint32_t)(i / 2)) % 132u < (uint32_t)heard.dtMs()) s.lost[i] += (veil - s.lost[i]) * part(0.3f);
        s.stuck[i] += (to.stuck[i] - s.stuck[i]) * quick;
        most = fmaxf(most, s.stuck[i]);
        // A lost house is dark in two pictures, its walls are still seen; they come back over a quarter of a second, or short pieces would have it blink
        s.dim[i] = heard.opened() ? 1.0f - s.goal[i] : fmaxf(fminf(1.0f - s.goal[i], s.dim[i] + heard.dtMs() * (1.0f / 66.0f)), s.dim[i] - heard.dtMs() * (1.0f / 250.0f));
        if (turn) s.dark[i] = (uint8_t)nearest(4.0f * s.dim[i]);   // (in four steps: each sends the house again)
        figure({kHouse.x, kHouse.y, kHouse.w, (int16_t)(kTall[i] + 17)}, (kFirst + kEach * i - 1) * kPx, (kQuay - 20 - kTall[i]) * kPx, kNight, 0, 50 * s.dark[i]);
    }

    // the lamps along the wharf: a pool of light each, which touch as the bands go together. SWIRL has the top four's sway, each in its own time
    const int pool = 124 + nearest(132.0f * s.together);   // of 256, its size
    for (int i = 0; i < BadLine::kBands; ++i) {
        const float sway = i < BadLine::kBands / 2 ? 0.0f : 5.0f * s.swirl * swaying(moves.runMs, 1500 + 170 * i, (float)i * 1.1f);
        cv.figure(nearest(((float)(kFirst + kEach * i) + 15.5f + sway) * kPx) - (kPool.w * pool >> 8) * kPx / 2, (kQuay - 2) * kPx - (kPool.h * pool >> 8) * kPx / 2, kPool.w, kPool.h, *cast, kPool.x, kPool.y, 0xc88448, 0xe8bc78, 0, 176, 0, 0, pool);
    }

    for (int i = 0; i < BadLine::kBands; ++i) {
        // (their light comes up from the ground floor to the gable)
        const int floors = (kTall[i] - 8) / kRows, all = 2 * floors + 15, up = nearest((float)all * s.light[i]), x = (kFirst + kEach * i + 2) * kPx;   // count-ok: as the painter has them
        const uint32_t c = mix(kFrozen, own, nearest(255.0f * s.stuck[i])), lit = mix(0xffffff, kCream, nearest(255.0f * s.stuck[i]));
        if (up <= 0) continue;
        const Figure f = {(int16_t)(kLights.x + 32 * (floors - 7)), (int16_t)(kLights.y + all - up), kLights.w, (int16_t)up};   // count-ok: the lowest floors are 7
        figure(f, x, (kQuay - 7 - kTall[i] + all - up) * kPx, c, lit, 255);
        // (SWIRL shows there too: the top four's light swims in the water)
        const int seen = up < 24 ? up : 24;   // count-ok: rows of open water
        figure({f.x, (int16_t)(kLights.y + all - seen), f.w, (int16_t)seen}, x, (kQuay + 4) * kPx, c, c, 96, Canvas::kUpset, i < BadLine::kBands / 2 ? kPx : nearest((1.0f + 3.0f * s.swirl) * kPx), (int)((moves.runMs + 33u * (uint32_t)i) / 264u % 64u));
    }

    // ... and snow drives thick before it. What the top four have left swims, and the snow before them with it
    for (int i = 0; i < BadLine::kBands; ++i) {
        const uint32_t step = (moves.runMs + 33u * (uint32_t)(i / 2)) / 132u, ms = step * 132u;   // (not all in one picture: it would be a long one)
        const float curl = s.swirl * (i < BadLine::kBands / 2 ? 3.0f : 9.0f), at = (float)i * 1.1f;
        figure({(int16_t)(kSquall.x + kSquall.w * (int)(step % 4u)), kSquall.y, kSquall.w, 52}, nearest(((float)(kFirst + kEach * i - 4) + curl * swaying(ms, 1900, at)) * kPx), nearest((54.0f + 0.6f * curl * swaying(ms, 1900, at + 1.5f)) * kPx),
               0x8c9cc0, 0xccd8ec, alphaOf(s.lost[i] * (0.2f + 0.8f * s.wet)));
    }

    // our side. How deep the snow lies is WET. The telephone rings while the line hangs: it is as bright as REPEAT, and shakes
    for (int x = 0; x < kAcross; ++x) {
        hi[x] = 142 * kPx;
        lo[x] = (int16_t)fminf((float)hi[x], (float)nearest((139.5f - 7.5f * s.wet - 1.4f * sinf((float)x * 0.037f + 1.0f) - 0.7f * sinf((float)x * 0.11f)) * kPx));
    }
    columns(0, kAcross, 0xd4deec, 0, 255);
    const int shakes = most > 0.4f && moves.runMs / 60u % 5u < 3u ? (moves.runMs / 60u % 2u ? kPx : -kPx) : 0;
    const float glass = unit(0.05f + 0.6f * s.repeat + 0.35f * most);
    figure(kPhone, 17 * kPx + shakes, 69 * kPx, mix(0xffb040, 0x50383c, nearest(255.0f * glass)), mix(0xffffff, 0xb89868, nearest(255.0f * glass)), 255);
    for (int k = 0; k < 3; ++k) {   // count-ok: three rings of the bell
        const float on = s.repeat * 4.0f - (float)k;   // (REPEAT says how many, and they light when it rings)
        const int alpha = alphaOf(unit(on) * (0.25f + 0.75f * most)), tall = 10 + 8 * k;
        if (alpha <= 0) continue;
        const int x = 14 - 5 * k;
        cv.fill(x * kPx, (90 - tall / 2) * kPx, kPx, tall * kPx, kCream, alpha);
        for (int end = -1; end < 2; end += 2) cv.fill((x + 1) * kPx, (90 + end * (tall / 2 + 1) - 1) * kPx, kPx, 2 * kPx, kCream, alpha);   // count-ok: its two ends
    }
    figure(kFern[(hit > 0.5f ? 2 : 0) + (int)(moves.runMs / 420u % 2u)], 52 * kPx, 109 * kPx, 0, 0, 255);

    // the snow: how much is WET and LOSS, how long a streak the pieces' length, and it curls with SWIRL
    constexpr int kFlakes = 18, kSeen = 152;   // kSeen: rows, a page shows no more of a scene
    const int flakes = nearest((float)kFlakes * s.wet * (0.4f + 0.6f * s.loss)), streak = nearest(3.0f + 13.0f * s.piece);
    const float t = (float)(moves.runMs % 960000u) * 0.03f;
    for (int i = 0; i < flakes; ++i) {
        const uint32_t h = (uint32_t)(i + 1) * 2654435761u;
        const int near = i % 3;
        const float pace = 2.2f + 2.4f * (float)near, curl = (float)(h >> 7 & 255u) * 0.0246f + t * 0.13f;
        const int span = kAcross + 40, x = (int)((h >> 20) % (uint32_t)span) - (int)fmodf(pace * t, (float)span), y = (int)((h >> 9) % (uint32_t)kSeen) + (int)fmodf(pace * 0.5f * t, (float)kSeen);
        const float sx = (float)((x + span) % span - 20) + 13.0f * s.swirl * sinf(curl), sy = (float)(y % kSeen) + 11.0f * s.swirl * cosf(curl);
        const int wide = near ? streak : (streak + 1) / 2;
        figure({kFlake.x, (int16_t)(kFlake.y + 10 * near), (int16_t)wide, kFlake.h}, nearest(sx * kPx), nearest(sy * kPx), 0xb8c6dc, 0xf4f8fc, 255);
    }
}

}  // namespace gfx::scenes
