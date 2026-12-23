#include <initializer_list>

#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// COMP's place. The posts, the jar and the crate are the backdrop; what moves is drawn here, from the back to the front.
namespace gfx::scenes {
namespace {

constexpr int kLeft = 114, kRight = 216, kColumns = 9, kWide = 11;                  // the basket between the posts, and its columns of apples
constexpr int kFloor = 129, kYoke = 49;                                             // the row it stands on when MAKE-UP is 0; the yoke's lower side
constexpr int kJarLeft = 26, kJarRight = 80, kJarTop = 78, kJarFoot = 129;          // the jar's inside
constexpr Figure kHeap = {4, 4, 99, 108}, kPumpkin = {120, 4, 20, 18};
constexpr uint32_t kWood = 0x8c5c3c, kLitWood = 0xc48c58, kGap = 0x54342c, kSteel = 0x8c8c9c, kLitSteel = 0xe0e0e8, kDarkSteel = 0x54546c, kJuice = 0xf8a028;

struct Glide {
    Comp a;
    float level, taken, jar, turned;   // `turned`: how far the wheel has gone
    float side[5];                     // count-ok: the pumpkins, 0 in the basket .. 1 beside it
};
Glide gGlide;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
void box(Canvas& cv, float x, float y, float w, float h, uint32_t c) { cv.fill(nearest(x * kPx), nearest(y * kPx), nearest(w * kPx), nearest(h * kPx), c); }
// ... between two rows, if there is anything between them
void span(Canvas& cv, float x, float y, float w, float to, uint32_t c) { if (to > y) box(cv, x, y, w, to - y, c); }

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
    go(g.jar, full, part(full > g.jar ? 0.35f : 0.70f));

    const float base = (float)kFloor - 2.0f * fminf(fmaxf(g.a.makeupDb, 0.0f), 12.0f), aDb = (base - 65.0f) * (1.0f / 44.0f);   // (the higher it stands, the less room a dB has)
    const auto rowOf = [&](float db) { return base - 4.0f - (fmaxf(db, -44.0f) + 44.0f) * aDb; };
    // the plate: at THRESH, and pushed up for as long as it has not bitten
    const float over = fmaxf(g.level - g.a.threshDb, 0.0f), push = fmaxf(over - g.taken * 1.1f, 0.0f) * (over > 0.0f ? 1.0f : 0.0f);
    const float thick = 4.0f + 14.0f * g.a.ratio, plate = fmaxf(fminf(rowOf(g.a.threshDb) - 1.3f * push, base - 14.0f), (float)kYoke + 5.0f + thick), heap = fmaxf(plate, rowOf(g.level - g.taken));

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
        cv.columns(kLeft * kPx, lo, hi, gColumns.pick, kRight - kLeft, arm ? kLitSteel : kSteel, kSteel, kPx);
    }
    box(cv, (float)kLeft, 135.0f, (float)(kRight - kLeft), 3.0f, kDarkSteel);

    // the screw, its thread and its wheel: they turn with THRESH. Under the screw ATTACK's spring, long when it is slow
    const float head = plate - thick, spring = fminf(3.0f + 24.0f * g.a.attackMs, head - (float)kYoke), end = head - spring;
    span(cv, 161.0f, (float)kYoke - 13.0f, 8.0f, (float)kYoke - 7.0f, kSteel);
    span(cv, 161.0f, (float)kYoke, 8.0f, end, kSteel);
    span(cv, 161.0f, (float)kYoke, 1.0f, end, kLitSteel);
    const float thread = 0.8f * g.turned;
    for (float y = (float)kYoke + thread - 4.0f * floorf(thread * 0.25f); y < end - 1.0f; y += 4.0f) box(cv, 161.0f, y, 8.0f, 1.0f, kDarkSteel);
    for (int i = 0; i < 5; ++i) {   // count-ok: coils
        const float y = end + spring * (float)i * 0.2f, out = i & 1 ? 0.0f : 3.0f;
        box(cv, 132.0f + out, y, 66.0f - 2.0f * out, fminf(3.0f, spring * 0.2f), i & 1 ? kLitSteel : kSteel);
    }
    const float half = 9.0f + 20.0f * fabsf(cosf(g.turned * 0.32f));
    box(cv, 165.0f - half, (float)kYoke - 15.0f, 2.0f * half, 4.0f, kLitWood);
    for (int s = -1; s <= 1; s += 2) box(cv, 162.0f + (float)s * half, (float)kYoke - 17.0f, 6.0f, 9.0f, 0xd84840);

    // the apples. Each column stands a little otherwise, and jumps with the sound
    const float loud = unit((g.level + 34.0f) * (1.0f / 26.0f)), t = (float)(moves.runMs % 1000000u) * 0.009f;
    const auto apples = [&](float x, int columns, float top, float foot, float free, int first) {
        for (int c = 0; c < columns && cast; ++c) {
            const float y = top + fminf(2.0f + 1.5f * sinf((float)(c + first) * 2.3f) + 1.6f * loud * sinf((float)c * 1.9f + t), free);
            const int rows = nearest(foot - y);
            if (rows > 0) cv.figure(nearest((x + (float)(c * kWide)) * kPx), nearest(foot) * kPx - rows * kPx, kWide, rows < kHeap.h ? rows : kHeap.h, *cast, kHeap.x + (c + first) % kColumns * kWide, kHeap.y, 0, 0);
        }
    };
    apples((float)kLeft + 1.5f, kColumns, heap, base, 5.0f, 0);
    // LOW CUT: the pumpkins are the lows. They come up through the apples as it nears them, leave the basket one by one and lie in the grass
    const float cutAt = log2f(fmaxf(to.lowCutHz, 20.0f) * 0.05f);   // octaves over 20 Hz
    go(g.a.lowCutHz, cutAt, way);
    for (int i = 0; i < 5 && cast; ++i) {   // count-ok: Glide::side
        const float leaves = 3.5f - 0.6f * (float)i, up = unit(g.a.lowCutHz / leaves);
        go(g.side[i], cutAt >= leaves ? 1.0f : 0.0f, part(0.72f));
        const float q = soft(g.side[i]), x = between((float)kLeft + 4.0f + (float)i * 18.0f, 219.0f + (float)i * 16.0f, q);
        const float y = between(base - 18.0f - 24.0f * up, 129.0f - (float)(i & 1) * 4.0f, q) - 40.0f * sinf(kPi * q);
        cv.figure(nearest(x * kPx), nearest(y * kPx), kPumpkin.w, kPumpkin.h, *cast, kPumpkin.x, kPumpkin.y, 0, 0);
    }
    // the basket's staves, hoops and floor
    for (int x = kLeft; x < kRight; x += 14) box(cv, (float)x, base - 40.0f, 4.0f, 40.0f, kWood), box(cv, (float)x, base - 40.0f, 1.0f, 40.0f, kLitWood);
    for (const float up : {35.0f, 10.0f}) box(cv, (float)kLeft, base - up, (float)(kRight - kLeft), 3.0f, 0x64647c), box(cv, (float)kLeft, base - up, (float)(kRight - kLeft), 1.0f, 0xa8a8bc);
    box(cv, (float)kLeft, base, (float)(kRight - kLeft), 5.0f, kWood);
    box(cv, (float)kLeft, base, (float)(kRight - kLeft), 1.0f, kLitWood);
    // the plate, and it shines where they push against it
    box(cv, (float)kLeft + 1.0f, head, (float)(kRight - kLeft) - 2.0f, thick, kWood);
    box(cv, (float)kLeft + 1.0f, head, (float)(kRight - kLeft) - 2.0f, 1.0f, 0xf4cc90);
    box(cv, (float)kLeft + 1.0f, plate - 1.0f, (float)(kRight - kLeft) - 2.0f, 1.0f, mix(0xfff0b8, kGap, nearest(255.0f * unit(over * 0.3f))));

    // the juice: down the gutter, into the jar, and out by the tap
    const float surface = (float)kJarFoot - 1.0f - (float)(kJarFoot - kJarTop - 4) * g.jar, runs = fminf(8.0f, 0.55f * g.taken);
    box(cv, 72.0f, base + 1.0f, (float)kLeft - 78.0f + 6.0f, 3.0f, kGap);
    if (g.jar > 0.01f) {
        for (int x = kJarLeft; x < kJarRight; ++x) {
            const float wave = 1.3f * unit(g.taken * 0.4f) * sinf((float)x * 0.35f + t);
            const int y = nearest(surface + wave);
            lo[x - kJarLeft] = (int16_t)((y < kJarFoot ? y : kJarFoot) * kPx);
            hi[x - kJarLeft] = (int16_t)(kJarFoot * kPx);
            gColumns.pick[x - kJarLeft] = x > kJarLeft + 2 && x < kJarLeft + 7;
        }
        cv.columns(kJarLeft * kPx, lo, hi, gColumns.pick, kJarRight - kJarLeft, kJuice, 0xffcc60, kPx);
        for (int x = 0; x < kJarRight - kJarLeft; ++x) hi[x] = (int16_t)(lo[x] + 2 * kPx < kJarFoot * kPx ? lo[x] + 2 * kPx : kJarFoot * kPx);
        cv.columns(kJarLeft * kPx, lo, hi, gColumns.pick, kJarRight - kJarLeft, 0xffe49c, 0xffe49c, kPx);
    }
    if (runs > 0.4f) box(cv, 78.0f, base + 1.0f, (float)kLeft - 78.0f, 1.0f, 0xffb838), span(cv, 72.0f - 0.5f * runs, fminf(base + 2.0f, surface), runs, surface, 0xffc048);
    // RELEASE: the spout at its foot, and the stream into the bucket: thick when it lets go at once, a thread when it takes its time
    const float stream = 1.0f + 47.0f * (1.0f - g.a.releaseMs), mouth = stream + 8.0f;
    box(cv, 53.0f - 0.5f * stream, 136.0f, stream, 11.0f, kJuice);
    box(cv, 53.0f - 0.5f * stream, 136.0f, 0.3f * stream, 11.0f, 0xffcc60);
    box(cv, 53.0f - 0.5f * mouth, 131.0f, mouth, 5.0f, kSteel);
    box(cv, 53.0f - 0.5f * mouth, 131.0f, mouth, 1.0f, kLitSteel);

    // MIX: what is not pressed
    const float apart = 1.0f - g.a.mix;
    if (apart > 0.01f) apples(238.0f, 4, 119.0f - 46.0f * apart * (0.6f + 0.4f * loud), 121.0f, 6.0f * unit(4.0f * apart), 3);
}

}  // namespace gfx::scenes
