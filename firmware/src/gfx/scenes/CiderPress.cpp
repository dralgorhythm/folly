#include <initializer_list>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// COMP's place. The posts, the jar and the crate are the backdrop; what moves is drawn here, from the back to the front.
namespace gfx::scenes {
void block(Canvas& cv, float x, float y, float w, float h, uint32_t c) { cv.fill(nearest(x * kPx), nearest(y * kPx), nearest(w * kPx), nearest(h * kPx), c); }
namespace {

constexpr int kLeft = 114, kRight = 216;                                             // the basket between the posts
constexpr int kFloor = 129, kYoke = 49;                                             // the row it stands on when MAKE-UP is 0; the yoke's lower side
constexpr int kJarLeft = 26, kJarRight = 80, kJarTop = 78, kJarFoot = 129;          // the jar's inside, but for its shoulders and its foot
constexpr Figure kHeap = {4, 4, 101, 96}, kPile = {118, 3, 52, 48}, kBig = {169, 3, 18, 15}, kTiny[] = {{202, 7, 27, 20}, {242, 7, 27, 20}};   // asleep, awake
constexpr uint32_t kWood = 0x7c5038, kLitWood = 0xb88454, kGap = 0x5c2c2c, kSteel = 0x7c7488, kLitSteel = 0xe0c0b0, kDarkSteel = 0x443c54, kJuice = 0xe88c28;

struct Glide {
    Comp a;
    float level, taken, jar, heap, rail, turned;   // `turned`: how far the wheel has gone
    float side[5];                     // count-ok: the big apples, 0 in the basket .. 1 beside it
    bool awake;                        // Tiny
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
// ... between two rows, if there is anything between them
void span(Canvas& cv, float x, float y, float w, float to, uint32_t c) { if (to > y) block(cv, x, y, w, to - y, c); }

}  // namespace

void ciderPress(Canvas& cv, const Backdrop* cast, const Comp& to, const Moves& moves, float dtMs, bool opened) {
    Glide& g = gGlide;
    const float frames = dtMs * 0.03f;
    const auto part = [&](float left) { return opened ? 1.0f : 1.0f - powf(left, frames); };
    const auto go = [](float& v, float where, float way) { v += (where - v) * way; };
    const float way = part(0.65f), was = g.a.threshDb;
    go(g.a.threshDb, to.threshDb, way);
    go(g.a.ratio, unit(log2f(fmaxf(to.ratio, 1.0f)) * (1.0f / 4.3f)), way);         // (from here on 0..1: 1 to 20)
    go(g.a.attackMs, unit(log2f(fmaxf(to.attackMs, 0.1f) * 10.0f) * (1.0f / 10.0f)), way);     // 0.1 to 100 ms
    go(g.a.releaseMs, unit(log2f(fmaxf(to.releaseMs, 10.0f) * 0.1f) * (1.0f / 6.65f)), way);   // 10 ms to 1 s
    go(g.a.makeupDb, to.makeupDb, way);
    go(g.a.mix, to.mix, way);
    if (opened) g.turned = g.level = g.jar = 0.0f, g.level = to.levelDb;
    g.turned += g.a.threshDb - (opened ? g.a.threshDb : was);
    go(g.level, to.levelDb, part(to.levelDb > g.level ? 0.25f : 0.84f));
    go(g.taken, to.takenDb, part(to.takenDb > g.taken ? 0.35f : 0.75f));
    const float full = 1.0f - unit(1.0f - to.takenDb * (1.0f / 20.0f)) * (0.72f + 0.28f * unit(1.0f - to.takenDb * (1.0f / 20.0f)));   // 6 dB a third, 20 the brim
    go(g.jar, full, part(full > g.jar ? 0.50f : 0.70f));

    const float base = (float)kFloor - fminf(fmaxf(g.a.makeupDb, 0.0f), 24.0f), aDb = (base - 65.0f) * (1.0f / 44.0f);   // (the higher it stands, the less room a dB has)
    const auto rowOf = [&](float db) { return base - 4.0f - (fmaxf(db, -44.0f) + 44.0f) * aDb; };
    // the plate: at THRESH, and pushed up for as long as it has not bitten
    const float over = fmaxf(g.level - g.a.threshDb, 0.0f), push = fmaxf(over - g.taken * 1.1f, 0.0f) * (over > 0.0f ? 1.0f : 0.0f);
    // MOST: a rail between the posts the plate stops at. With no limit it lies on the floor of the basket
    if (opened) g.rail = fminf(to.mostDb, 44.0f);
    go(g.rail, fminf(to.mostDb, 44.0f), way);
    const float rail = rowOf(-g.rail), thick = 4.0f + 14.0f * g.a.ratio, plate = fmaxf(fminf(fminf(rowOf(g.a.threshDb) - 1.3f * push, rail), base - 14.0f), (float)kYoke + 5.0f + thick), heap = fminf(fmaxf(plate, rowOf(g.level - g.taken)), base - 12.0f);   // (there is always a layer of apples under it)

    // MAKE-UP: the jack
    int16_t *const lo = gColumns.a, *const hi = gColumns.b;
    const float raised = 135.0f - base - 5.0f;
    for (int arm = 0; arm < 2 && raised > 1.0f; ++arm) {   // count-ok: the scissors of it, the far arms and the near ones
        for (int x = 0; x < kRight - kLeft; ++x) {
            const int saw = x % 34 < 17 ? x % 34 : 34 - x % 34, y = nearest(base + 5.0f + (raised - 1.0f) * (float)(arm ? saw : 17 - saw) * (1.0f / 17.0f));
            lo[x] = (int16_t)(y * kPx);
            hi[x] = (int16_t)((y + 3) * kPx);
            gColumns.pick[x] = 0;
        }
        cv.columns(kLeft * kPx, lo, hi, gColumns.pick, kRight - kLeft, arm ? kSteel : kDarkSteel, kSteel, kPx);
    }
    block(cv, (float)kLeft, 135.0f, (float)(kRight - kLeft), 3.0f, kDarkSteel);

    // the screw, its thread and its wheel: they turn with THRESH. Under the screw ATTACK's spring, long when it is slow
    const float head = plate - thick, spring = fminf(3.0f + 24.0f * g.a.attackMs, head - (float)kYoke), end = head - spring;
    span(cv, 161.0f, (float)kYoke - 13.0f, 8.0f, (float)kYoke - 7.0f, kSteel);
    span(cv, 161.0f, (float)kYoke, 8.0f, end, kSteel);
    span(cv, 161.0f, (float)kYoke, 1.0f, end, kLitSteel);
    const float thread = 0.8f * g.turned;
    for (float y = (float)kYoke + thread - 4.0f * floorf(thread * 0.25f); y < end - 1.0f; y += 4.0f) block(cv, 161.0f, y, 8.0f, 1.0f, kDarkSteel);
    for (int i = 0; i < 5; ++i) {   // count-ok: coils
        const float y = end + spring * (float)i * 0.2f, out = i & 1 ? 0.0f : 3.0f;
        block(cv, 132.0f + out, y, 66.0f - 2.0f * out, fminf(3.0f, spring * 0.2f), i & 1 ? kLitSteel : kSteel);
    }
    const float half = 9.0f + 20.0f * fabsf(cosf(g.turned * 0.32f));
    block(cv, 165.0f - half, (float)kYoke - 15.0f, 2.0f * half, 4.0f, kLitWood);
    for (int s = -1; s <= 1; s += 2) block(cv, 162.0f + (float)s * half, (float)kYoke - 17.0f, 6.0f, 9.0f, 0xd84840);

    // the apples: one heap, and it moves whole. A hit lifts it, the plate presses it down and it eases back
    const float loud = unit((g.level + 34.0f) * (1.0f / 26.0f)), t = (float)(moves.runMs % 1000000u) * 0.009f, most = 4.0f * frames;
    const auto pile = [&](const Figure& f, float x, int top, int foot) {
        const int rows = foot - top;
        if (cast && rows > 0) cv.figure(nearest(x * kPx), top * kPx, f.w, rows < f.h ? rows : f.h, *cast, f.x, f.y, 0, 0);
    };
    g.heap = opened ? heap : fmaxf(plate, g.heap + fminf(fmaxf((heap - g.heap) * part(0.5f), -most), most));
    pile(kHeap, (float)kLeft + 0.5f, nearest(g.heap), nearest(base));
    // LOW CUT: the big green apples are the lows. They come up through the apples as it nears them, leave the basket one by one and lie in the grass
    const float cutAt = log2f(fmaxf(to.lowCutHz, 20.0f) * 0.05f);   // octaves over 20 Hz
    go(g.a.lowCutHz, cutAt, way);
    for (const int i : {1, 3, 0, 2, 4}) {   // those that lie behind first
        const float leaves = 3.9f - 0.65f * (float)i, up = unit(g.a.lowCutHz / leaves);
        go(g.side[i], cutAt >= leaves ? 1.0f : 0.0f, part(0.72f));
        static constexpr struct { uint8_t x, up; } kLies[] = {{5, 0}, {30, 6}, {54, 2}, {78, 4}, {30, 14}};   // each between two staves
        const float q = soft(g.side[i]), x = between((float)(kLeft + kLies[i].x), 221.0f + (float)i * 9.0f, q);
        const float y = between(between(base - 14.0f - 0.5f * (float)kLies[i].up, fmaxf(base - 40.0f + (float)kLies[i].up, g.heap - 2.0f), up), 131.0f - (float)(i & 1) * 6.0f, q) - 12.0f * sinf(kPi * q);
        if (cast) cv.figure(nearest(x * kPx), nearest(y * kPx), kBig.w, kBig.h, *cast, kBig.x, kBig.y, 0, 0);
    }
    // the basket's staves, hoops and floor
    for (const int at : {0, 24, 48, 73, 97}) {
        const float x = (float)(kLeft + at);
        block(cv, x, base - 40.0f, 5.0f, 40.0f, kWood), block(cv, x, base - 40.0f, 1.0f, 40.0f, kLitWood), block(cv, x + 4.0f, base - 40.0f, 1.0f, 40.0f, kGap);
    }
    for (const float up : {36.0f, 7.0f}) block(cv, (float)kLeft, base - up, (float)(kRight - kLeft), 3.0f, kDarkSteel), block(cv, (float)kLeft, base - up, (float)(kRight - kLeft), 1.0f, kSteel);
    block(cv, (float)kLeft, base, (float)(kRight - kLeft), 5.0f, kWood);
    block(cv, (float)kLeft, base, (float)(kRight - kLeft), 1.0f, kLitWood);
    // the plate, and it shines where they push against it
    block(cv, (float)kLeft + 1.0f, head, (float)(kRight - kLeft) - 2.0f, thick, kWood);
    block(cv, (float)kLeft + 1.0f, head, (float)(kRight - kLeft) - 2.0f, 1.0f, kLitWood);
    block(cv, (float)kLeft + 1.0f, plate - 3.0f, (float)(kRight - kLeft) - 2.0f, 2.0f, kGap);
    block(cv, (float)kLeft + 1.0f, plate - 1.0f, (float)(kRight - kLeft) - 2.0f, 1.0f, mix(0xfff0b8, kGap, nearest(255.0f * unit(over * 0.3f))));

    if (g.rail < 43.0f) {
        const float at = fmaxf(rail, plate);   // (no higher than the plate can go)
        for (const float x : {(float)kLeft - 6.0f, (float)kRight - 3.0f}) block(cv, x, at - 2.0f, 9.0f, 6.0f, kDarkSteel), block(cv, x, at - 2.0f, 9.0f, 1.0f, kSteel);
        block(cv, (float)kLeft - 3.0f, at, (float)(kRight - kLeft) + 6.0f, 2.0f, kLitSteel);
        block(cv, (float)kLeft - 3.0f, at + 2.0f, (float)(kRight - kLeft) + 6.0f, 1.0f, kDarkSteel);
    }

    // the juice: down the gutter, into the jar, and out by the tap
    const float surface = (float)kJarFoot - 1.0f - (float)(kJarFoot - kJarTop - 4) * g.jar;
    for (int i = 0; i < 2; ++i) {   // count-ok: the pipe, and its lit side
        const float w = i ? 1.0f : 4.0f;
        span(cv, 93.0f, 104.0f, w, base + 4.0f, i ? kLitWood : kWood);
        block(cv, 93.0f, base + 1.0f, (float)kLeft - 93.0f, w - (i ? 0.0f : 1.0f), i ? kLitWood : kWood);
    }
    if (g.jar > 0.01f) {
        for (int x = kJarLeft; x < kJarRight; ++x) {
            const float wave = 1.3f * unit(g.taken * 0.4f) * sinf((float)x * 0.35f + t);
            const int y = nearest(surface + wave);
            const int in = x - kJarLeft < kJarRight - 1 - x ? x - kJarLeft : kJarRight - 1 - x, foot = kJarFoot - (in > 3 ? 0 : in > 1 ? 1 : 3 - in), top = in < 14 ? nearest(92.0f - sqrtf((float)(196 - (14 - in) * (14 - in)))) : kJarTop;
            lo[x - kJarLeft] = (int16_t)((y < top ? top : y < foot ? y : foot) * kPx);
            hi[x - kJarLeft] = (int16_t)(foot * kPx);
            gColumns.pick[x - kJarLeft] = x > kJarLeft + 2 && x < kJarLeft + 7;
        }
        cv.columns(kJarLeft * kPx, lo, hi, gColumns.pick, kJarRight - kJarLeft, kJuice, 0xffcc60, kPx);
        for (int x = 0; x < kJarRight - kJarLeft; ++x) hi[x] = (int16_t)(lo[x] + 2 * kPx < hi[x] ? lo[x] + 2 * kPx : hi[x]);
        cv.columns(kJarLeft * kPx, lo, hi, gColumns.pick, kJarRight - kJarLeft, 0xffe49c, 0xffe49c, kPx);
    }
    if (g.jar > 0.01f) {   // it is pushed up through the pipe as the jar begins to fill, and falls in at the neck
        const float up = unit(6.0f * g.jar), top = between(base + 3.0f, 62.0f, up);
        block(cv, 95.0f, base + 2.0f, (float)kLeft - 95.0f, 1.0f, kJuice);
        block(cv, 95.0f, top, 1.0f, base + 3.0f - top, kJuice);
        if (up >= 1.0f) block(cv, 54.0f, 62.0f, 41.0f, 1.0f, kJuice);
        if (up >= 1.0f) span(cv, 54.0f, 75.0f, 1.0f, surface, 0xf8b448);
    }
    // RELEASE: the spout at its foot, and the stream into the bucket: thick when it lets go at once, a thread when it takes its time, and none
    // from an empty jar
    const float wide = 1.0f + 47.0f * (1.0f - g.a.releaseMs), mouth = wide + 8.0f, stream = wide * unit(12.0f * g.jar);
    block(cv, 53.0f - 0.5f * stream, 136.0f, stream, 9.0f, kJuice);
    for (int i = 0; i < 2 && stream > 0.5f; ++i) block(cv, 54.0f + (float)i - 0.5f * stream, 145.0f + (float)i, fmaxf(stream - 2.0f - 2.0f * (float)i, 1.0f), 1.0f, kJuice);   // count-ok: its round foot
    block(cv, 53.0f - 0.5f * stream, 136.0f, fminf(2.0f, stream), 9.0f, 0xffe49c);
    block(cv, 55.0f - 0.5f * stream, 136.0f, 0.18f * stream, 9.0f, 0xf8b448);
    block(cv, 51.0f + 0.5f * stream, 136.0f, stream > 6.0f ? 2.0f : 0.0f, 9.0f, 0xb86824);
    for (int i = 0; i < 4 && stream > 0.5f; ++i) {   // count-ok: drops where it lands
        const float at = 0.16f * t + 0.27f * (float)i, u = at - floorf(at), side = i & 1 ? 1.0f : -1.0f;
        block(cv, 52.5f + side * (0.5f * stream + 1.0f + 4.0f * u), 145.0f - 14.0f * u * (1.0f - u), 1.0f, 1.0f, 0xf8b448);
    }
    block(cv, 53.0f - 0.5f * mouth, 131.0f, mouth, 5.0f, kSteel);
    block(cv, 53.0f - 0.5f * mouth, 131.0f, mouth, 1.0f, kLitSteel);

    // MIX: what is not pressed comes up out of the crate, one pile
    const float apart = 1.0f - g.a.mix;
    if (apart > 0.01f) pile(kPile, 227.0f, 120 - nearest((float)kPile.h * apart * (1.7f - 0.7f * apart) * (0.85f + 0.15f * loud)), 120);
    g.awake = g.jar > (g.awake ? 0.05f : 0.3f);
    pile(kTiny[g.awake], 277.0f, 126, 146);   // Tiny wakes when the jar fills, and sleeps when it has run out
}

}  // namespace gfx::scenes
