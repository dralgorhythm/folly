#include <string.h>

#include "gfx/SheetRoom.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

#if DBOY_CREASE
// CREASE's place. The sky, the sea, the house and the pines are the backdrop. The rock is a sheet worked out anew for each picture, a column at a time: what lies
// `q` art pixels under the turf is pushed up by how far that column is folded, less the deeper it lies, and how steeply it then slopes is how light it is.
namespace gfx::scenes {
namespace {

constexpr int kAcross = kWidth / kPx, kHalf = kAcross / 2, kFrom = 42, kRows = 108;   // the sheet's first row on the page, and how many
constexpr int kNose = 80, kSea = 141, kFold0 = 97, kFold1 = 257;        // where the rock begins, the water's row, and between which columns it folds
constexpr int kHouse0 = 272, kHouse1 = 294, kDeep = 104;                // the house's ground is level; no rock lies deeper
constexpr float kLeapMs = 267.0f, kLateMs = 70.0f;                      // the goat's way from crest to crest; a hit's way from the sea inland
enum Ink : uint8_t { CLEAR, LANE, LIT, SHADE, ROCK, TURF = ROCK + 6, INK, SHOAL, DEEP, kInks };   // the rock's six, dark to light
constexpr uint32_t kColours[kInks] = {0, 1, 2, 3, 0x292852, 0x4a3862, 0x83506a, 0xc5798b, 0xee9d7b, 0xffc68b, 0x29484a, 0x0c1030, 0x274579, 0x1b3060};
constexpr struct { uint8_t from; int8_t light; } kBeds[] = {{0, 0}, {4, 8}, {18, -19}, {26, 6}, {44, -19}, {53, 0}, {255, 0}};   // under the turf, and how light, in 32nds

// The goat, looking left, in letters: horns, wool, its shade, the eye and the hooves, and its scarf, which is the lane's colour
constexpr int kFly = 5, kGoatW = 32, kGoatH = 34, kGoatX = 9, kGoatY = 24, kLong = 14;   // its sheet, where on it the goat's ground is, how long it is
constexpr uint64_t row(const char* s) {
    uint64_t v = 0;
    for (int i = 0; s[i]; ++i) v |= (uint64_t)(s[i] == ' ' ? 0 : s[i] == 'c' ? 1 : s[i] == 'h' ? 4 : s[i] == 'w' ? 5 : s[i] == 's' ? 6 : 7) << (4 * i);
    return v;
}
constexpr uint32_t kGoat[] = {0, 1, 2, 3, 0xc5798b, 0xffe6b8, 0x8b5d94, 0x0c1030};
constexpr int kHeadRows = 9, kBodyRows = 6;
constexpr uint64_t kHeads[3][kHeadRows] = {   // up, as it stands, and down at the grass
    {row("   hh  "), row("  h hh "), row("  h  h "), row(" wwwss "), row("wkwwws "), row("wwwww  "), row("kccccc "), row("kccccc "), row(" kkkk  ")},
    {row("   hhh "), row("  h  h "), row(" wwwss "), row("wkwwws "), row("wwwww  "), row("kccccc "), row("kccccc "), row(" kkkk  "), 0},
    {row("     hh"), row("    h h"), row("  wwwss"), row(" wkwwcck"), row(" wwwwcck"), row(" wwskcc "), row("   s kk "), 0, 0}};
constexpr struct { int8_t x, y; } kHeadAt[] = {{-4, -13}, {-4, -11}, {-5, -5}};
constexpr uint64_t kBody[kBodyRows] = {row("wwwwwwwwwwwws "), row("wwwwwwwwwwwwss"), row("wwwwwwwwwwwws "), row("swwwwwwwwwwws "), row(" wwwwwwwwwwws "), row(" wwsssssswwws ")};
constexpr uint64_t kLegs[] = {row(" ww s    ww s "), row(" w  s    w  s "), row(" w  s    w  s "), row(" w  s    w  s ")};
constexpr uint64_t kTip[] = {row(" wws    wwss  "), row("  wws   wws   "), row("   ws  wws    "), row("   ws  ws     "), row("    wsws      "), row("    wsws      "), row("    kkkk      ")};
constexpr uint64_t kTuck[] = {row("wwss     wwss "), row("w ss       ww "), row("kk          kk")};
constexpr struct { uint8_t x, c; } kFeet[] = {{1, 5}, {4, 6}, {9, 5}, {12, 6}};

struct State {
    float folds, lean, edge, keep, tone, wet, half;   // as Crease starts
    float up, level[4], ms[4];                        // how folded it is, and has been: the newest first, and how long each lasted
    int crest;                                        // the goat's
    float leap, fromX, fromY;                         // 0..1 of its way to `to`; and where it set off
    int to;
    int head;
    bool right, tip;
};
State gState;
SheetRoom gSheet((size_t)kHalf * (kRows + 1)), gGoatSheet((size_t)(kGoatW / 2) * (kGoatH + 1));
Backdrop gRock, gGoat;

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }

// The cliff at rest, art pixels: its top at a column, its nose at a row (as tools/art/fold_cliff.py has them)
float topAt(int x) {
    if (x >= kHouse0 && x < kHouse1) x = kHouse0;
    const float in = (108.0f - (float)x) * (1.0f / 24.0f), d = ((float)x - 108.0f) * (1.0f / 212.0f);
    return 82.0f + (in > 0.0f ? 22.0f * in * in : -7.0f * d) + 1.3f * sinf((float)x * 0.043f + 0.6f) + 0.5f * sinf((float)x * 0.117f + 2.0f);
}
int noseAt(int y) { const float d = (float)(y - 50) * (1.0f / 91.0f); return nearest(100.0f - 19.0f * d * d + 1.0f * sinf((float)y * 0.7f)); }

int crestOf(float folds) { return (int)fmaxf((folds - 0.5f) * 0.5f, 0.0f); }   // which one the goat stands on
float crestX(int crest, const State& s) { return fminf(fmaxf((float)kFold0 + (float)(kFold1 - kFold0) * (0.5f + 0.32f * s.lean + (float)crest) / fmaxf(s.folds, 0.7f), 108.0f), 228.0f); }
}  // namespace

void foldCliff(Canvas& cv, uint32_t lane, bool opened, float dtMs, const Crease& to, const Moves& moves) {
    State& s = gState;
    const float way = opened ? 1.0f : 1.0f - powf(0.62f, dtMs * 0.03f);
    for (int i = 0; i < 7; ++i) (&s.folds)[i] += ((&to.folds)[i] - (&s.folds)[i]) * way;   // count-ok: the knobs
    // how folded it is comes as fast as the sound has it; rock takes an eighth of a second to come up
    const float most = (to.now > 0.0f ? 0.0078f : 0.001f) * dtMs, by = to.now - s.up;   // (and lies down slowly once the lane is silent)
    s.up = opened ? to.now : s.up + (by > most ? most : by < -most ? -most : by);
    constexpr int kKept = 4;
    if (opened) {
        for (int i = 0; i < kKept; ++i) s.level[i] = s.up, s.ms[i] = kLateMs;
        s.crest = s.to = crestOf(s.folds);
        s.leap = 1.0f;
        s.head = 1, s.right = s.tip = false;
    }
    for (int i = kKept - 1; i > 0; --i) s.level[i] = s.level[i - 1], s.ms[i] = s.ms[i - 1];
    s.level[0] = s.up;
    s.ms[0] = dtMs;
    const auto levelAt = [&](float ago) {
        for (int i = 0; i < kKept - 1; ++i) {
            if (ago <= s.ms[i]) return between(s.level[i], s.level[i + 1], ago / fmaxf(s.ms[i], 1.0f));
            ago -= s.ms[i];
        }
        return s.level[kKept - 1];
    };

    // the goat's crest goes by its number: it stays on it while the rock moves, and leaps to another
    if (s.leap >= 1.0f && crestOf(s.folds) != s.crest && crestOf(fmaxf(s.folds - 0.12f, 0.0f)) == crestOf(s.folds + 0.12f)) {
        s.to = s.crest + (crestOf(s.folds) > s.crest ? 1 : -1);
        s.leap = 0.0f;
        s.tip = false;
        s.right = s.to > s.crest;   // it looks where it goes, and stays that way round
    }
    const bool leaping = s.leap < 1.0f;
    if (leaping) s.leap = fminf(s.leap + dtMs * (1.0f / kLeapMs), 1.0f);
    const float gone = soft(s.leap), goatAt = between(crestX(s.crest, s), crestX(s.to, s), gone), number = between((float)s.crest, (float)s.to, gone);
    const bool landed = leaping && s.leap >= 1.0f, aloft = leaping && !landed;
    if (landed) s.crest = s.to;

    // each column: where its turf lies, and how far it is pushed up. Both in 64ths of an art pixel
    int16_t *const top = gColumns.a, *const rise = gColumns.b;
    const float height = (s.folds < 4.0f ? 33.0f : 33.0f - 2.7f * (s.folds - 4.0f)) * s.wet, centre = 0.5f + 0.32f * s.lean;
    const int last = (int)ceilf(s.folds) - 1;
    const auto profile = [&](float un) {   // one fold after another, their crests at `centre`: EDGE takes them from round to sharp
        const float p = un - floorf(un), t = p < centre ? p / centre : (1.0f - p) / (1.0f - centre);
        return between(soft(t), t, s.edge);
    };
    const float end = profile(s.folds * 0.99375f);
    for (int x = kNose - 4; x < kAcross; ++x) {   // count-ok: a slope is taken over a few
        top[x] = (int16_t)(topAt(x) * 64.0f);
        rise[x] = 0;
        if (x < kFold0 || x >= kFold1) continue;
        const float u = (float)(x - kFold0) * (1.0f / (float)(kFold1 - kFold0)), un = u * s.folds, off = ((float)x - goatAt) * (1.0f / 24.0f), near_ = 1.0f / (1.0f + off * off * (1.0f + off * off));
        const float big = 0.80f + 0.06f * sinf(u * 9.0f + 1.0f) + 0.20f * near_ - 0.16f * soft((goatAt - (float)x - 16.0f) * (1.0f / 30.0f));   // the goat's is the tallest
        const float which = fminf(floorf(un), (float)(last > 0 ? last : 0)) - number, two = (which + 1.0f) * 0.5f, odd = fabsf(2.0f * (two - floorf(two)) - 1.0f);   // HALF: every second one stays low
        const float k = (profile(un) - end * soft((float)(x - kFold1 + 26) * (1.0f / 26.0f))) * big * (1.0f - 0.6f * s.half * odd);
        rise[x] = (int16_t)(64.0f * height * k * levelAt(kLateMs * u));
    }
    const auto ridge = [&](int x) { return -((rise[x] - top[x]) >> 6); };   // the first row of its rock

    // how much of the push gets to each depth: ever less, and with KEEP LOW none to the beds by the water. This, and light below, in 256ths
    int16_t push[kDeep + 1], shade[kSea], glow[28];
    int16_t beds[kDeep + 1];   // how light each depth lies
    uint8_t nose[kSea];
    const float low = 59.0f * (1.0f - 0.52f * s.keep) + 8.0f * (1.0f - s.keep), lies = unit(4.0f * s.keep);
    for (int q = 0, bed = 0; q <= kDeep; ++q) {
        push[q] = (int16_t)(256.0f * fmaxf(1.0f - (float)q * (1.0f / 105.0f), 0.2f) * (1.0f - lies * soft(((float)q - low + 22.0f) * (1.0f / 22.0f))));
        while (q >= kBeds[bed + 1].from) ++bed;
        beds[q] = (int16_t)(8 * kBeds[bed].light + (bed && q < kBeds[bed].from + 2 ? 200 : 0));   // its lip is lit
    }
    const float climb = 40.0f + (float)(kSea - 16) * s.tone;   // TONE: turned down, shade climbs out of the water, and the crests keep the light
    for (int y = kFrom; y < kSea; ++y) {
        nose[y] = (uint8_t)noseAt(y);
        shade[y] = (int16_t)(256.0f * (2.55f - 1.8f * soft(((float)y - climb + 9.0f) * (1.0f / 18.0f)) - 0.5f * (1.0f - s.tone) - 0.6f * unit((float)(y - 124) * (1.0f / 17.0f))));
    }
    for (int i = 0; i < 28; ++i) glow[i] = (int16_t)(486.0f * expf(-(float)(i * i) * (1.0f / 81.0f)));   // count-ok: how far in the last light gets round the nose

    uint8_t* const px = gSheet.px();
    memset(px, 0, (size_t)kHalf * (kRows + 1));
    const auto byte = [&](int x, int y) { return px + (size_t)(y - kFrom + 1) * kHalf + (size_t)(x >> 1); };
    const auto put = [&](int x, int y, int c) { uint8_t& b = *byte(x, y); b = (uint8_t)(x & 1 ? (b & 15) | c << 4 : (b & 240) | c); };
    const auto at = [&](int x, int y) { return (int)*byte(x, y) >> ((x & 1) * 4) & 15; };   // count-ok: a nibble
    for (int x = kNose; x < kAcross; ++x) {
        const int a = x - 3, b = x + 3 < kAcross ? x + 3 : kAcross - 1, over = 64 * (b - a), t0 = top[x], r = rise[x];
        const float dt = (float)(top[b] - top[a]) / (float)over, dr = (float)(rise[b] - rise[a]) / (float)(over * 256), squeeze = 1.0f / (1.0f + (float)r * (1.0f / (64.0f * 105.0f)));
        const int first = ridge(x) > kFrom ? ridge(x) : kFrom, fringe = 4 + (x * 5 % 7 + x * 3 % 4) / 3;   // count-ok: the turf's roots
        const auto rowOf = [&](int q) { return t0 + 64 * q - (r * push[q] >> 8); };
        int q = 0, next = rowOf(1), slope = 0;
        const int dip = x < kFold1 ? 0 : nearest(soft((float)(x - kFold1) * (1.0f / 24.0f)) * (0.11f * (float)(x - kFold1) + 1.6f * sinf((float)x * 0.13f)));   // the still land's beds tilt a little
        uint8_t* to_ = byte(x, first);
        for (int y = first; y < kSea; ++y, to_ += kHalf) {
            while (next <= 64 * y && q < kDeep - 1) ++q, next = rowOf(q + 1);
            if (((y - first) & 3) == 0) {   // count-ok: how steep it is changes slowly
                float v = (dr * (float)push[q] - dt) * squeeze;
                v = v > 0.07f ? v - 0.07f : v < -0.07f ? v + 0.07f : 0.0f;
                slope = (int)(486.0f * fminf(fmaxf(v, -1.3f), 1.26f));
            }
            const int in = x - nose[y];
            if (in < 0) continue;
            int c;
            if (y == first) c = slope > 48 && (float)y < climb + 4.0f ? ROCK + 5 : slope > -97 && s.tone > 0.3f ? ROCK + 2 : TURF;   // the light along the turf
            else if (q < fringe) c = q < 4 && y > first + 1 && slope < -170 ? ROCK : TURF;   // count-ok: the turf is four deep
            else {
                static constexpr uint8_t kDots[2][2] = {{99, 157}, {138, 118}};   // where two bands meet
                int t = shade[y] + slope + beds[q + dip < kDeep ? q + dip : kDeep] + (in < 28 ? glow[in] : 0);   // count-ok: glow's
                t = t < 0 ? 0 : t > 1277 ? 1277 : t;
                c = ROCK + (t >> 8) + ((t & 255) > kDots[x & 1][y & 1]);
            }
            *to_ = (uint8_t)(x & 1 ? *to_ | c << 4 : c);   // (from left to right: each byte's low half first)
        }
    }
    for (int i = 0; i < 26; ++i) {   // count-ok: thin level cracks, which go with the rock
        const int x0 = 96 + i * 83 % 216, q = 9 + (i * i * 11 + i * 17) % 61, w = 3 + i * i * 5 % 11, m = x0 + w / 2;   // count-ok: somewhere
        const int y0 = nearest((float)top[m] * (1.0f / 64.0f) + (float)q - (float)rise[m] * (1.0f / 16384.0f) * (float)push[q]);
        for (int j = 0; j < w; ++j) {
            const int x = x0 + j;
            if (x < kAcross && y0 < kSea && at(x, y0) > ROCK && at(x, y0) < TURF) put(x, y0, at(x, y0) - 1);
        }
    }
    // the lit rock again on the water, broken
    for (int y = kSea + 3; y < kFrom + kRows; y += 3) {   // count-ok: every third row
        const int from = kSea - (y - kSea) * 19 / 10, sway = nearest(1.6f * sinf((float)y * 0.8f + (float)(moves.runMs % 3600000u) * 0.0024f));   // count-ok: how it is squeezed
        for (int x = kNose + 6; x < kAcross - 3; ++x) {   // count-ok: not over its edges
            const int c = at(x - sway, from);
            if (c >= ROCK + 4 && c < TURF && (x * 3 + y * 17) % 29 > 7 + (y - kSea) / 2) put(x, y, ROCK + 2);
        }
    }
    const auto show = [](Backdrop& b, uint8_t* sheet, int w, int h, const uint32_t* colours, int n) {
        sheet[0] = CLEAR | LANE << 4;   // the sheet's keys (gfx/Cast.h)
        sheet[1] = LIT | SHADE << 4;
        for (int i = 0; i < n; ++i) b.pal[i] = rgb565(colours[i]);
        b.px = sheet;
        b.w = w;
        b.h = h + 1;
        b.art = kPx;
        b.live = true;
        ++b.hash;   // another picture
    };
    show(gRock, px, kAcross, kRows, kColours, kInks);
    cv.figure(kNose / 2 * 2 * kPx, kFrom * kPx, kAcross - kNose, kRows, gRock, kNose, 1, lane, 0);

    // The goat: its head comes up with the fold and its knees give. Where the ground falls away under a hoof it draws its feet together
    const int g = nearest(crestX(s.to, s));
    const float stands = unit(levelAt(kLateMs * ((float)g - (float)kFold0) * (1.0f / (float)(kFold1 - kFold0))) * s.wet), ground = (float)ridge(g);
    float gx = (float)g, gy = ground, lifted = stands;
    if (aloft) {
        gx = between(s.fromX, gx, s.leap);
        gy = between(s.fromY, gy, s.leap) - 36.0f * s.leap * (1.0f - s.leap);
        lifted = 0.0f;
    } else {
        int hangs = -100;
        for (const auto& foot : kFeet) {   // how far the worst of them would hang
            const int by_ = ridge(g - 7 + foot.x) - ridge(g);
            hangs = by_ > hangs ? by_ : hangs;
        }
        s.tip = hangs > 4 || (s.tip && hangs > 1);
        s.head = stands > (s.head ? 0.30f : 0.24f) ? 0 : stands > (s.head == 2 ? 0.14f : 0.08f) ? 1 : 2;   // count-ok: up, level, down
        s.fromX = gx, s.fromY = gy;
    }
    const bool right = s.right, bent = lifted > 0.3f && lifted < 0.75f;
    uint8_t* const to_ = gGoatSheet.px();
    memset(to_, 0, (size_t)(kGoatW / 2) * (kGoatH + 1));
    const auto dot = [&](int x, int y, int c) {   // from its left end and its ground
        x += kGoatX, y += kGoatY + 1;
        if (x < 0 || x >= kGoatW || y < 1 || y > kGoatH || !c) return;
        uint8_t& b = to_[y * (kGoatW / 2) + (x >> 1)];
        b = (uint8_t)(x & 1 ? (b & 15) | c << 4 : (b & 240) | c);
    };
    const float tilts = -2.0f * s.lean * lifted * (1.0f / 7.0f);   // with the way the crest leans
    const auto tilt = [&](int x) { return nearest(tilts * (float)(x - 7)); };
    const auto part = [&](const uint64_t* rows, int n, int x, int y, int all) {   // `all`: the column it tilts by, or each by its own
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < 16; ++i) {   // count-ok: letters to a row
                const int col = right ? kLong - 1 - (x + i) : x + i;
                dot(col, y + j + (all == kLong ? tilt(col) : all < 0 ? 0 : tilt(all)), (int)(rows[j] >> (4 * i) & 15));
            }
    };
    const uint64_t* const legs = aloft ? kTuck : s.tip ? kTip : kLegs;
    const int tall = (aloft ? 3 : s.tip ? 7 : 4) - (!aloft && bent), y = (s.tip && !aloft) - tall;   // count-ok: their rows
    part(legs + (!aloft && bent), tall, 0, y, -1);
    if (!s.tip && !aloft)
        for (const auto& foot : kFeet) {   // to the ground each stands on
            const int x = right ? kLong - 1 - foot.x : foot.x, under = ridge(g - 7 + x) - (int)gy, to0 = under < 4 ? under : 4;
            for (int j = 0; j < to0; ++j) dot(x, j, foot.c);
            dot(x, to0 > 0 ? to0 - 1 : -1, 7);   // count-ok: its hoof
        }
    part(kBody, kBodyRows, 0, y - 6, kLong);
    const int head = aloft ? 0 : s.head;
    part(kHeads[head], kHeadRows, kHeadAt[head].x, y + kHeadAt[head].y, right ? kLong - 1 : 0);
    for (int i = 0; i < (head < 2 ? kFly : 0); ++i) {   // count-ok: up or level; the scarf's end hangs, and flies in a leap
        const int out = aloft ? 5 + i : 5 + i / 3, down = aloft ? -(i * 5 % 7 == 3) : i, x = right ? kLong - 1 - out + kHeadAt[head].x * -1 : kHeadAt[head].x + out;
        for (int j = 0; j < 2; ++j) dot(x, y + kHeadAt[head].y + 6 + down + j, 1);   // count-ok: two high
    }
    show(gGoat, to_, kGoatW, kGoatH, kGoat, (int)(sizeof kGoat / sizeof *kGoat));
    cv.figure(nearest((gx - 7.0f - (float)kGoatX) * kPx), nearest((gy - (float)kGoatY) * kPx), kGoatW, kGoatH, gGoat, 0, 1, lane, 0);

    // the sun's way over the water
    for (int i = 0; i < 14; ++i) {   // count-ok: glints
        const int y1 = 108 + 3 * i, wide = 5 + i * 5 % 7 + i / 3;   // count-ok: every third row
        const float x = 18.0f + 3.0f * sinf((float)y1 * 1.7f + (float)(moves.runMs % 3600000u) * 0.0021f) - 0.5f * (float)(i * 3 % 5);
        cv.fill(nearest((x - 0.5f * (float)wide) * kPx), y1 * kPx, wide * kPx, kPx, y1 < 122 ? 0xffc68b : y1 < 146 ? 0xee9d7b : 0xc5798b);
    }
}

}  // namespace gfx::scenes
#endif
