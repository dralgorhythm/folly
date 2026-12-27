#include "app/modes/MoversMode.h"
#include "audio/MoverWave.h"
#include "gfx/ArtPixel.h"
#include "gfx/Cast.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/Page.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {

// MOD (W100): the lane's four movers as balloons over a frozen lake, each under its DEPTH knob and over its RATE.
//   on the ice, or up     DEPTH off, or something is moved
//   how it moves          what it does to the sound: the light climbs in the cloth (a tone), it rises and dips (PITCH), it swings (PAN), it swells (LEVEL), its sides go out and in (WIDTH), it is pushed down (PUMP),
//                         each hit sends a ring out (a send; the mix's has one that goes out and in with the value). Only that: still means not moved
//   the picked streamer   what it gave out, newest at the top: the wave's own shape, falling at one pace, so close waves are fast ones
//   by it on the ice      who drives it when no wave does: glints a World, a post of lamps VEL or a lane's hits
//   the flag, the cats    the mover turned last, which the second face opens: there the bar is a line from pole to pole, a mark where a hit moves it, and a light where the song is
// The painting is the backdrop, the balloons and the cats are on its cast sheet (tools/art/frozen_lake.py). Nothing here is kept: what the page
// remembers is app/MoverTrail.h's.
namespace {

constexpr int kGround = 417;                              // the ice under the balloons
constexpr int kLit = 0xfffae2, kGlow = 0xffc46e;          // a lamp at its brightest, and the light it gives
enum class Moves4 : uint8_t { Tone, Pitch, Pan, Level, Wide, Pump, Space };
Moves4 familyOf(uint8_t target) {
    switch (target) {
        case MTGT_PITCH: return Moves4::Pitch;
        case MTGT_PAN: return Moves4::Pan;
        case MTGT_LEVEL: return Moves4::Level;
        case MTGT_WIDTH: case MIX_WIDTH: return Moves4::Wide;
        case MTGT_PUMP: case MIX_PUMP: return Moves4::Pump;
        case MTGT_SEND_A: case MTGT_SEND_B: case MIX_INTO: return Moves4::Space;
        default: return isSlotTarget(target) && slotPoint(target) == 0 ? Moves4::Space : Moves4::Tone;   // (an effect's WET is how far the sound goes into it)
    }
}

// ---- the cast sheet's windows, as frozen_lake.py prints them
constexpr Figure kBig[] = {{172, 4, 67, 72}, {244, 4, 67, 72}, {172, 80, 67, 72}, {244, 80, 67, 72}};
constexpr Figure kSmall[] = {{6, 125, 47, 54}, {56, 125, 47, 54}, {106, 125, 47, 54}, {120, 58, 47, 54}};
constexpr Figure kHeap[] = {{6, 98, 50, 9}, {60, 98, 50, 9}, {6, 110, 50, 9}, {60, 110, 50, 9}};
constexpr Figure kBasket{6, 86, 11, 7}, kBigBasket{22, 86, 16, 11}, kBlanket{44, 86, 44, 5};

// The six stand-ins the cloth is painted in, and what they are by night, with the light in them, by the fire, at the light's edge, and as wicker and wool.
constexpr int kStandIns = 6;
enum Wear : uint8_t { Night, Glow, Hot, Edge, Wicker, kWears };
constexpr uint32_t kStand[kStandIns] = {0xce403a, 0x962a34, 0x349892, 0x226870, 0xf0dcb0, 0x9e9da3};
constexpr uint32_t kWear[kWears][kStandIns] = {{0x7a3038, 0x94404a, 0x54243a, 0x74708a, 0x8e8a9e, 0x504e70},
                                               {0xe0622c, 0xf48a3c, 0xb84428, 0xf8d48c, 0xffe8b4, 0xdca060},
                                               {0xffb04c, 0xffc868, 0xf48a3c, 0xfff2cc, 0xfffae4, 0xffe0a0},
                                               {0xfffae2, 0xfffae2, 0xfffae2, 0xfffae2, 0xfffae2, 0xfffae2},
                                               {0x8a5a34, 0xb88448, 0x6a4028, 0x5a2c44, 0x8a4a58, 0x5a2c44}};
// The mix's four: the cloth in clear gold, by night and lit; the basket and what burns are the same
constexpr uint32_t kGold[3][kStandIns] = {{0x7c6420, 0x967a2c, 0x5a4716, 0x8a7c54, 0xa29468, 0x6a5c34},
                                          {0xf0be24, 0xffdc46, 0xc4920e, 0xffeca0, 0xfff8d0, 0xe8c85c},
                                          {0xffe25c, 0xfff080, 0xf6c830, 0xfffad0, 0xfffef0, 0xfff0a8}};
struct Cast {
    const Backdrop* sheet;
    Backdrop as[kWears];
    bool gold;
};
const Cast& cast(bool gold) {
    static Cast c;
    const Backdrop* const sheet = views::backdropOf(core::unit::Movers + kCast);
    if (sheet && (c.sheet != sheet || c.as[0].px != sheet->px || c.gold != gold))
        for (int w = 0; w < kWears; ++w) {
            c.as[w] = *sheet;
            for (uint16_t& p : c.as[w].pal)
                for (int k = 0; k < kStandIns; ++k) if (p == rgb565(kStand[k])) { p = rgb565(gold && w <= Hot ? kGold[w][k] : kWear[w][k]); break; }
        }
    c.sheet = sheet;
    c.gold = gold;
    return c;
}
void put(Canvas& cv, const Backdrop& b, const Figure& f, int x, int y, int size = 256) { cv.figure(x, y, f.w, f.h, b, f.x, f.y, 0, 0, 0, 255, 0, 0, size); }
// The same at its own size, `more` columns wider (under 0: narrower) and no taller: columns all along it are drawn twice, or left out.
void putWide(Canvas& cv, const Backdrop& b, const Figure& f, int x, int y, int more) {
    const int cuts = more < 0 ? -more : more, step = more < 0 ? -1 : 1;
    for (int k = 0; k <= cuts; ++k) {
        const int from = k * f.w / (cuts + 1), to = (k + 1) * f.w / (cuts + 1) + (k < cuts ? step : 0);
        put(cv, b, {(int16_t)(f.x + from), f.y, (int16_t)(to - from), f.h}, x + (from + k * step) * art::kPx, y);
    }
}

float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
float smooth(float v) { v = clamp01(v); return v * v * (3.0f - 2.0f * v); }

// An envelope with its mouth at (cx, mouth), lit from the mouth up to `level` of its height (1 and more: all of it), the fire's own light `fire` high in
// it. The light's top edge bows, as on something round: it is cut in five columns. `tone`: that edge is lit, and stitches show where the knob was left,
// at half its height; without it the cloth only fills. `more`: columns wider than it is.
struct Envelope { int x, y, w, h; };
Envelope envelope(Canvas& cv, const Cast& c, const Figure& f, int cx, int mouth, float level, float fire, int size, bool tone, int more = 0) {
    constexpr int kCuts = 5;
    constexpr float kAt[kCuts + 1] = {0.0f, 0.12f, 0.32f, 0.68f, 0.88f, 1.0f}, kBow[kCuts] = {-0.010f, 0.004f, 0.017f, 0.004f, -0.010f};
    const int w = ((f.w * size >> 8) + more) * art::kPx, h = (f.h * size >> 8) * art::kPx, x = cx - w / 2, y = mouth - h;
    const auto cloth = [&](Wear wear) { if (more) putWide(cv, c.as[wear], f, x, y, more); else put(cv, c.as[wear], f, x, y, size); };
    const auto upTo = [&](Wear wear, float top, int thick) {   // the cloth in another light, from the mouth up to `top` of its height (`thick`: only that much of it)
        for (int k = 0; k < kCuts; ++k) {
            const int x0 = x + jr(kAt[k] * w), x1 = x + jr(kAt[k + 1] * w), edge = mouth - jr((top - kBow[k]) * h);
            cv.pushClip(x0, edge, x1 - x0, thick ? thick : mouth - edge);
            cloth(wear);
            cv.popClip();
        }
    };
    const bool whole = level >= 1.0f;
    cloth(whole ? Glow : Night);
    if (!whole && level > 0.0f) upTo(Glow, level, 0);
    const float hot = (level * 0.42f < 0.16f ? level * 0.42f : 0.16f) + 0.30f * fire;
    if (level > 0.0f) upTo(Hot, hot < level ? hot : level, 0);
    if (tone && !whole && level > 0.03f) upTo(Edge, level, art::kPx);
    if (tone) for (int s = x + 6; s < x + w - 9; s += 18) cv.fill(s, y + h / 2 - 1, 9, 3, 0x281a2c);   // count-ok: px
    return {x, y, w, h};
}

void flame(Canvas& cv, int x, int y, float fire, bool flick, int big) {
    const int h = (3 + jr(6.0f * fire) + (flick ? 1 : 0)) * big * 3 / 2, b = (fire > 0.3f ? 3 : 2) * 3 * big / 2;
    cv.fill(x - b, y - h / 2, 2 * b, h / 2 + 3, 0xffc45a);
    cv.fill(x - b * 2 / 3, y - h, b * 4 / 3, h / 2, 0xffc45a);
    cv.fill(x - b / 2, y - h / 2, b, h / 2 + 3, 0xfffadc);
}

void flag(Canvas& cv, int x, int top, uint32_t wave, uint32_t c, float far = 0.35f, float grown = 0.0f) {   // `wave`: MoverTrail::wave; `grown`: 0..1, half as big again
    const int n = 8 + jr(4.0f * grown), up = jr(9.0f * grown);   // count-ok: the pennant's columns
    cv.fill(x - 1, top - 23 - up, 3, 23 + up, 0x1e1a28);
    for (int k = 0; k < n; ++k) {
        const int half = n - k, y = top - 16 - up + jr(scenes::swaying(wave, MoverTrail::kWaveMs, -0.5f * k) * far * k);
        cv.fill(x + 3 + k * 3, y - half, 3, 2 * half, c);
    }
}

// The fire's light lying on the ice: a wide faint sheet, a brighter heart.
void pool(Canvas& cv, int cx, int rx, float light) {
    const auto sheet = [&](int half, int rows, int y, uint32_t c, int alpha) {
        for (int k = 0; k < rows; ++k) {
            const float u = ((float)k + 0.5f) / (float)rows * 2.0f - 1.0f;
            const int w = jr((float)half * sqrtf(1.0f - u * u)) / 3 * 3;
            cv.fill(cx - w, y + k * 6, 2 * w, 6, c, alpha);
        }
    };
    const int a = jr(light * 255.0f);
    if (a < 4) return;
    sheet(rx, 6, kGround - 13, 0xffa054, a);
    sheet(rx * 5 / 8, 3, kGround - 4, 0xffce82, a);
}

// Mover `i`'s streamer from `top` down to the ice, `home` px across, a row of 3 px for each picture past. As wide as the value was; on PAN one width, and
// hung where the balloon was then, `swing` px at most.
void streamer(Canvas& cv, const MoverTrail& trail, int i, int top, float part, int home, int swing) {
    constexpr uint32_t kLow = 0x7a3e46, kHigh = 0xffd884;
    constexpr int kShades = 8;
    const int rows = (kGround + 3 - top) / art::kPx, y0 = top + jr(part * 3.0f);
    int fromY = top, wasX = 0, wasW = 0, wasS = 0;
    const auto flush = [&](int y) {
        if (wasW <= 0 || y <= fromY) return;
        const uint32_t c = mix(kHigh, kLow, wasS * 255 / kShades);
        cv.fill(wasX, fromY, wasW, y - fromY, c);
        if (wasW > 9) cv.fill(wasX + wasW - 3, fromY, 3, y - fromY, mix(c, 0x4a2a3a, 160));
    };
    for (int r = 0; r <= rows; ++r) {
        const float k = (float)r / (float)rows, was = trail.at(i, r), v = swing ? 0.4f : clamp01(0.5f + 0.8f * was), taper = clamp01((float)(rows - r) / 6.0f);
        const int w = jr((5.0f + 60.0f * v) * taper), x = jr((float)home + was * (float)swing * (1.0f - k * k)) - w / 2, s = jr(v * (float)kShades), y = r ? y0 + r * art::kPx - 3 : top;
        if (w == wasW && x == wasX && s == wasS) continue;
        flush(y);
        fromY = y; wasX = x; wasW = w; wasS = s;
    }
}

void ring(Canvas& cv, int cx, int cy, int r, uint32_t c, int alpha, bool dashed = false) { cv.stroke(cx - r, cy - r, 2 * r, 2 * r, 3, c, dashed, alpha, r < 255 ? r : 255); }
void dashes(Canvas& cv, int x0, int x1, int y, uint32_t c, int alpha) { for (int x = x0; x < x1; x += 15) cv.fill(x, y, x1 - x < 9 ? x1 - x : 9, 3, c, alpha); }

void cats(Canvas& cv, const Cast& c, int look, uint32_t ms) {
    constexpr int kBlanketX = 405, kBlanketY = 429, kFeet = 438;
    put(cv, c.as[Wicker], kBlanket, kBlanketX, kBlanketY);
    struct Cat { int16_t x; uint8_t top, neck; float phase; };
    constexpr Cat kCats[] = {{138, 4, 15, 0.0f}, {154, 44, 14, 2.1f}};   // Milo, Tiny
    for (const Cat& k : kCats) {
        const int x = k.x * 3, at = look < x - 20 ? 0 : look > x + 80 ? 2 : 1, y = kFeet - 36 * 3;
        const float s = scenes::swaying(ms, 5460, k.phase);
        const int wind = jr(2.0f * s * fabsf(s));
        put(cv, *c.sheet, {(int16_t)(6 + 36 * at), k.top, 32, 36}, x, y);
        put(cv, *c.sheet, {(int16_t)(120 + 10 * (2 + wind)), k.top, 7, 10}, x + (15 + at - 1 + 3 - 2) * 3, y + (k.neck + 5) * 3);
    }
}

// How far DEPTH reaches: shown while it turns, gone a second later.
int reachAlpha(const UiFrameState& f, bool turned) { return !turned || f.turnMs > 1100 ? 0 : f.turnMs < 700 ? 255 : (int)(1100 - f.turnMs) * 255 / 400; }

// What the lane's last hit lights in a balloon, 0..1.
float fireOf(const UiFrameState& f) { return clamp01(scenes::ringing(f.moves, 40.0f, 320.0f)); }

void drawAll(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Cast& c = cast(ui.movers().mix());
    const MoversMode& mm = ui.movers();
    const MoverTrail& trail = ui.moverTrail();
    const float fire = f.plays ? fireOf(f) : 0.0f, part = f.tp.playing ? trail.part(f.nowMs) : 0.0f;
    constexpr int kMouth = 257, kLow = kGround - 48, kSwing = 96, kBob = 46, kPush = 60, kSides = 6, kRing = 86, kRings = 29;   // (a ring ends inside its own quarter)
    struct One { app::Mover m; Moves4 kind; float v, up, lift; int home, x, y; } one[cap::kMovers];
    for (int i = 0; i < cap::kMovers; ++i) {
        One& o = one[i];
        o.m = mm.mover(i);
        o.kind = familyOf(o.m.target);
        o.v = f.mover[i];
        o.up = trail.up(i);
        o.lift = smooth((o.up - 0.4f) / 0.6f);
        o.home = o.x = kKnobCx[i];
        o.y = kLow + jr((float)(kMouth - kLow) * o.lift);
        if (o.kind == Moves4::Pitch) o.y -= jr(o.v * kBob * o.lift);
        if (o.kind == Moves4::Pump) o.y += jr(o.v * kPush * o.lift);
        if (o.kind == Moves4::Pan) o.x += jr(o.v * kSwing * o.lift);
        if (o.lift > 0.02f) pool(cv, o.home + (o.x - o.home) * 3 / 5, 74, (o.kind == Moves4::Tone ? 0.16f + 0.30f * clamp01(0.5f + o.v * 0.78f) : 0.30f) * o.lift);
    }
    for (int i = 0; i < cap::kMovers; ++i) {   // a send: every hit leaves a ring, and it travels as far as that hit was sent
        const One& o = one[i];
        if (o.kind != Moves4::Space || o.lift < 0.5f || !f.plays) continue;
        if (c.gold) {   // the whole mix's has no hit of its own: one ring, as far out as the value is
            const float far = clamp01(fabsf(o.v));
            if (far > 0.02f) ring(cv, o.x, o.y - 92, kRing + jr(kRings * far / art::kPx) * art::kPx, 0xffc478, jr(5.0f * clamp01(far * 2.0f)) * 40);   // (in steps, so a slow one is not drawn anew in every picture)
            continue;
        }
        for (const uint32_t age : f.moves.past) {
            if (age > 800) break;   // count-ok: ms: the longest a ring goes
            const float far = clamp01(fabsf(trail.at(i, (int)(age / MoverTrail::kRowMs) - 2 > 0 ? (int)(age / MoverTrail::kRowMs) - 2 : 0))), p = (float)age * 0.001f / (0.25f + 0.55f * far), q = 1.0f - p;
            if (p >= 1.0f || far < 0.02f) continue;
            ring(cv, o.x, o.y - 92, kRing + jr(kRings * far * (1.0f - q * sqrtf(q))), 0xffc478, jr(217.0f * q * clamp01(far * 2.0f) * clamp01(p * 8.0f)));
        }
    }
    const int pick = mm.picked();
    static float grown = 0.0f;   // the flag of a mover at rest, while its RATE is turned and a second more
    static uint32_t seen = 0;
    grown += ((f.turnMs < 1300 && mm.reaching() != pick ? 1.0f : 0.0f) - grown) * clamp01((float)(f.nowMs - seen) * 0.012f);
    seen = f.nowMs;
    if (c.sheet) cats(cv, c, one[pick].x, f.nowMs);
    for (int i = 0; i < cap::kMovers; ++i) {
        const One& o = one[i];
        const bool on = o.up > 0.02f;
        if (on && moverSlot(o.m.source) >= 0)   // a World: its glints, round the balloon's place on the ice
            for (int k = 0; k < 5; ++k) {   // count-ok: glints
                const float a = scenes::swaying(f.nowMs, 4190, k * 1.26f), b = scenes::swaying(f.nowMs, 5400, k * 2.2f);
                cv.fill(o.home + jr(a * (30 + 5 * k)), kGround + 3 + jr(b * 10.0f), 6, 3, scenes::swaying(f.nowMs, 2420, k * 1.9f) > -0.1f ? kLit : 0x96b0ce);
            }
        if (const int from = hitLane(o.m.source); on && (from >= 0 || (o.m.source >= MSRC_VEL && o.m.source <= MSRC_TOUCH))) {   // a post, lit as high as the hit was hard or the wheel is up; in its colour, another lane's hits
            constexpr int kLamps = 6;
            const float of = o.m.depth ? fabsf(o.v) * kMoverDepth / fabsf((float)o.m.depth) : 0.0f;
            for (int k = 0; k < kLamps; ++k) cv.fill(o.home + 54, kGround + 12 - k * 10, 9, 7, of * kLamps > (float)k + 0.3f ? (from >= 0 ? kPartHex[from] : 0xffd682) : 0x1e2c48);
        }
        if (!c.sheet) continue;
        const int side = o.home < 414 && o.home > 300 ? -1 : 1;   // (its basket stands off the cats' blanket)
        const float gone = smooth(o.up / 0.4f);   // from beside its basket to over it
        if (o.up < 0.2f) {
            if (pick == i) flag(cv, o.home - side * 14, kGround + 3 - kHeap[i].h * 3, trail.wave(), acc, 0.9f, grown);   // (on the ice it is all that shows RATE)
            put(cv, c.as[Night], kHeap[i], o.home - side * 14 - 75, kGround + 3 - kHeap[i].h * 3);
            put(cv, c.as[Wicker], kBasket, o.home + side * 84 - kBasket.w * 3 / 2, kGround + 6 - kBasket.h * 3);
            continue;
        }
        const float puff = smooth((o.up - 0.2f) / 0.45f);
        const int size = jr(256.0f * (0.35f + 0.65f * puff)), mouth = o.lift > 0.0f ? o.y : kGround + 3 - jr((float)(kGround + 3 - kLow) * puff);
        const int bx = o.home + jr((float)(side * 84) * (1.0f - gone)) - (gone >= 1.0f ? o.home - o.x : 0) - kBasket.w * 3 / 2;
        if (o.lift > 0.05f) {
            if (i == pick) streamer(cv, trail, i, o.y + 45, part, o.home, o.kind == Moves4::Pan ? kSwing : 0);
            for (int s = -1; s <= 1; s += 2) { cv.fill(o.x + s * 10 - 1, mouth - 4, 3, 12, 0x281e28); cv.fill(o.x + s * 13 - 1, mouth + 8, 3, 12, 0x281e28); }
        }
        const float level = (o.kind == Moves4::Tone ? 0.5f + o.v * 0.78f : 1.03f) * puff;
        const int swell = o.kind == Moves4::Level ? jr(size * (0.80f + 0.20f * o.v)) : size;
        const int wider = o.kind == Moves4::Wide && size == 256 ? 2 * jr(kSides * o.v * o.lift) : 0;   // (a column more on either side at a time)
        const Envelope e = envelope(cv, c, kSmall[i], gone < 1.0f ? o.home - jr((float)(side * 14) * (1.0f - gone)) : o.x, mouth, level > 0.06f || !on ? level : 0.06f, fire * puff, swell < 256 ? swell : 256, o.kind == Moves4::Tone && o.lift > 0.5f, wider);
        if (o.lift > 0.0f) flame(cv, o.x, mouth + 14, fire, f.moves.runMs / 90 % 2, 2);
        put(cv, c.as[Wicker], kBasket, bx, o.lift > 0.0f ? mouth + 22 : kGround + 6 - kBasket.h * 3);
        if (pick == i) flag(cv, e.x + e.w / 2, e.y, trail.wave(), acc);
        const int a = jr((float)reachAlpha(f, mm.reaching() == i) * o.lift);
        const float d = fabsf((float)o.m.depth) * 0.001f;
        if (!a) continue;
        for (int s = -1; s <= 1; s += 2) switch (o.kind) {
            case Moves4::Tone: dashes(cv, o.x - 86, o.x + 86, mouth - jr(clamp01(0.5f + s * d * 0.78f) * e.h), acc, a); break;
            case Moves4::Pitch: dashes(cv, o.x - 70, o.x + 70, kMouth - e.h - jr(s * d * kBob), acc, a); break;
            case Moves4::Pump: if (s < 0) dashes(cv, o.x - 70, o.x + 70, kMouth - e.h + jr(d * kPush), acc, a); break;
            case Moves4::Level: dashes(cv, o.x - 70, o.x + 70, kMouth - jr(kSmall[i].h * 3 * (0.80f + 0.20f * s * d)), acc, a); break;
            case Moves4::Wide: for (int y = kMouth - 130; y < kMouth - 36; y += 15) cv.fill(o.x + s * (kSmall[i].w * art::kPx / 2 + jr(d * kSides * art::kPx)) - 1, y, 3, 9, acc, a); break;
            case Moves4::Pan: for (int y = kMouth - 130; y < kMouth - 36; y += 15) cv.fill(o.home + s * jr(d * kSwing + 72.0f) - 1, y, 3, 9, acc, a); break;
            case Moves4::Space: if (s > 0) ring(cv, o.x, o.y - 92, kRing + jr(kRings * d), acc, a, true); break;
        }
    }
}

// ---- face two: the bar on a string
constexpr int kX0 = 392, kX1 = 926, kMid = 205, kAmp = 128, kPole = kMid - kAmp, kSteps = cap::kStepsPerBar, kFine = 4;   // points of the string a step

// The steps of the bar on show that a lane is hit on: its own steps, or, when a World plays it, those the lane on show was last hit on (nobody notes another's).
bool ownSteps(const LaneHead& l) { return heardFrom(l) == SRC_STEPS || heardFrom(l) == SRC_EUCLID; }
uint32_t hitSteps(const Ui& ui, const UiFrameState& f, int lane, int bar) {
    const LaneHead& l = ui.pattern().lanes[lane];
    if (!ownSteps(l)) return lane == ui.sel() ? ui.moverTrail().struck() : 0;
    const int len = l.len ? l.len : kSteps;
    uint32_t bits = 0;
    for (int s = 0; s < kSteps; ++s) if (stepView(ui.pattern(), lane, (bar * kSteps + s) % len, f.tp.fill != 0, false).on) bits |= 1u << s;
    return bits;
}

// What the mover gives out along the bar, at the string's points, before its DEPTH, -1000..1000. A wave is worked out from its place; what the dice or the
// playing decide is what each step got when it last came by.
void along(const Ui& ui, const UiFrameState& f, const app::Mover& m, int pick, int bar, uint32_t hits, int16_t* v) {
    using audio::WaveStart;
    const bool dice = m.source == moverWave(audio::Wave::Random) || m.source == moverWave(audio::Wave::Wander);
    const float d = (float)m.depth * 0.001f;
    if (const int from = hitLane(m.source); from >= 0 && ownSteps(ui.pattern().lanes[from])) {   // each hit of that lane, and how it falls: the bar twice, so its end runs into its beginning
        const float tick = (float)cap::kTicksPerStep / kFine, fall = exp2f(-app::kFallOct * tick / (float)(m.rate > 0 ? m.rate : core::kTicksPerBar));
        const float ms = tick * 60000.0f / ((float)(f.tp.bpm ? f.tp.bpm : 120) * (float)core::kTicksPerBeat), glide = m.fade ? 1.0f - expf(-3.0f * ms / (float)m.fade) : 1.0f;   // count-ok: ms a minute; its three time constants
        float level = 0.0f, held = 0.0f;
        for (int k = -kSteps * kFine; k <= kSteps * kFine; ++k) {
            const int at = (k + kSteps * kFine) % (kSteps * kFine);
            level *= fall;
            if (at % kFine == 0 && hits >> (at / kFine) & 1) level = 1.0f;
            held += (level - held) * glide;
            if (k >= 0) v[k] = (int16_t)(held * d * 1000.0f);
        }
        return;
    }
    if (!isWave(m.source) || (dice && f.tp.playing)) {
        for (int k = 0; k <= kSteps * kFine; ++k) v[k] = (int16_t)(ui.moverTrail().step(pick, k / kFine < kSteps ? k / kFine : kSteps - 1) * 1000.0f);
        return;
    }
    const audio::WaveSet s = audio::waveOf(m);
    const float stepSec = 60.0f / (float)(f.tp.bpm ? f.tp.bpm : 120) / (float)cap::kStepsPerBeat, ticksPerSec = (float)cap::kTicksPerStep / stepSec;
    const bool run = s.start == WaveStart::EachNote || s.start == WaveStart::Once;
    audio::WaveRun r;
    r.begin(s, 0);
    int last = -1;
    for (int b = kSteps - 1; b >= 0 && last < 0; --b) if (hits >> b & 1) last = b;
    float held = 0.0f;
    const auto song = [&](int k) {
        const core::Tick t = (core::Tick)((bar * kSteps * kFine + k) * cap::kTicksPerStep / kFine);
        return audio::waveAt(s, audio::songPlace(s, t, 0.0f, (uint32_t)((float)t / ticksPerSec * 1000.0f), 0.001f), 1u);   // count-ok: ms
    };
    if (run && last >= 0) r.advance(s, (float)(kSteps - last) * stepSec, ticksPerSec);   // it still runs from the last bar's last hit
    if (s.start == WaveStart::Hold && last >= 0) held = song(last * kFine);
    for (int k = 0; k <= kSteps * kFine; ++k) {
        if (k % kFine == 0 && k / kFine < kSteps && hits >> (k / kFine) & 1) { r.begin(s, (uint32_t)k); held = song(k); }
        const float w = run ? audio::waveAt(s, r.place(), 1u) * r.up : s.start == WaveStart::Hold ? held : song(k);
        v[k] = (int16_t)(w * d * 1000.0f);
        if (run) r.advance(s, stepSec / kFine, ticksPerSec);
    }
}

// A wave that comes round in less than four steps.
bool tooFast(const app::Mover& m, int bpm) {
    constexpr int kFew = 4 * cap::kTicksPerStep;
    if (!isWave(m.source) || m.start == (uint8_t)audio::WaveStart::Hold || m.start == (uint8_t)audio::WaveStart::Once) return false;
    if (m.rate > 0) return m.rate < kFew;
    return (float)-m.rate * 0.01f * (float)kFew * 60.0f > (float)((bpm ? bpm : 120) * cap::kStepsPerBeat * cap::kTicksPerStep);   // count-ok: seconds a minute
}

void drawOne(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Cast& c = cast(ui.movers().mix());
    const MoversMode& mm = ui.movers();
    const MoverTrail& trail = ui.moverTrail();
    const int pick = mm.picked();
    const app::Mover m = mm.mover(pick);
    const Moves4 kind = familyOf(m.target);
    const float v = f.mover[pick], fire = f.plays ? fireOf(f) : 0.0f, part = f.tp.playing ? trail.part(f.nowMs) : 0.0f;
    constexpr int kHome = 186, kMouth = 300, kSwing = 88;
    const int x = kHome + (kind == Moves4::Pan ? jr(v * kSwing) : 0), y = kMouth - (kind == Moves4::Pitch ? jr(v * 46.0f) : kind == Moves4::Pump ? -jr(v * 60.0f) : 0);
    const float level = kind == Moves4::Tone ? 0.5f + v * (float)kAmp / 216.0f : 1.03f;   // (as high in the cloth as the lamp hangs)
    pool(cv, kHome + (x - kHome) * 3 / 5, 104, 0.16f + 0.30f * clamp01(level));
    streamer(cv, trail, pick, y + 62, part, kHome, kind == Moves4::Pan ? kSwing : 0);
    if (c.sheet) {
        for (int s = -1; s <= 1; s += 2) { cv.fill(x + s * 14 - 1, y - 6, 3, 17, 0x281e28); cv.fill(x + s * 17 - 1, y + 11, 3, 17, 0x281e28); }
        const Envelope e = envelope(cv, c, kBig[pick], x, y, level > 0.04f ? level : 0.04f, fire, kind == Moves4::Level ? jr(256.0f * (0.80f + 0.20f * v)) : 256, kind == Moves4::Tone);
        flame(cv, x, y + 19, fire, f.moves.runMs / 90 % 2, 3);
        put(cv, c.as[Wicker], kBigBasket, x - 24, y + 28);
        flag(cv, x, e.y, trail.wave(), acc);
    }
    // two poles, and the straight wire: where the knob was left
    for (const int px : {kX0 - 14, kX1 + 12}) {
        cv.fill(px - 3, kPole, 3, kGround + 6 - kPole, 0x424864);
        cv.fill(px, kPole, 3, kGround + 6 - kPole, 0x181e2c);
        cv.fill(px - 7, kPole - 7, 14, 9, 0xffe296, 255, 3);
    }
    dashes(cv, kX0 - 10, kX1 + 8, kMid, 0xb2a8c6, 230);
    const int a = reachAlpha(f, mm.reaching() == pick), far = jr(fabsf((float)m.depth) * 0.001f * kAmp);
    if (a) for (int s = -1; s <= 1; s += 2) dashes(cv, kX0 - 10, kX1 + 8, kMid - s * far, acc, a);

    const int bar = f.tp.playing && f.tp.gstep >= 0 ? f.tp.gstep / kSteps : 0;
    const int from = hitLane(m.source);
    const uint32_t hits = hitSteps(ui, f, from >= 0 ? from : ui.sel(), bar), lamp = from >= 0 ? kPartHex[from] : 0xffbf5c;
    int16_t at[kSteps * kFine + 1];
    along(ui, f, m, pick, bar, hits, at);
    ui.easedLamps(at, kSteps * kFine + 1);
    const auto lampX = [](int s) { return kX0 + 8 + s * (kX1 - kX0 - 16) * 10 / 156; };
    const bool fast = tooFast(m, f.tp.bpm);
    if (fast) {   // a string that swings many times between two lamps is a scribble: how far it swings, as a soft band
        const int swing = m.depth * kAmp / kMoverDepth, up = audio::waveOf(m).oneWay ? 0 : -swing;
        const int hi = swing > up ? swing : up, lo = swing > up ? up : swing;
        cv.fill(lampX(0) - 6, kMid - hi, lampX(kSteps) - lampX(0) + 12, hi - lo + 1, 0x968096, 70, 9);
    } else {   // the string itself
        const int x0 = lampX(0), n = lampX(kSteps) - x0 + 1, points = kSteps * kFine;
        int16_t* const ys = gColumns.a;
        const bool jumps = from >= 0 && !m.fade;   // a hit is there at once: the line goes straight up to it
        for (int k = 0; k < n; ++k) {
            const int p = k * points * 256 / (n - 1), i = p >> 8 < points ? p >> 8 : points - 1, u = p - (i << 8);
            const int next = jumps && abs(at[i + 1]) > abs(at[i]) ? at[i] : at[i + 1];
            ys[k] = (int16_t)(kMid * Canvas::kFine - (at[i] * (256 - u) + next * u) / 256 * (kAmp * Canvas::kFine) / 1000);
        }
        cv.line(x0, ys, n, 3, 0xd8c4d0);
    }
    const bool heeds = from >= 0 || (isWave(m.source) ? m.start != (uint8_t)audio::WaveStart::WithSong : m.source == MSRC_VEL || m.source == MSRC_VALUE || m.follow == MFOL_PER_HIT);   // hits have a say in it: a mark at each
    for (int s = 0; s < kSteps; ++s) {
        if (heeds && hits >> s & 1) art::disc(cv, lampX(s), kMid - (fast ? 0 : at[s * kFine] * kAmp / 1000), 9, lamp, 255, true);
        const bool beat = s % cap::kStepsPerBeat == 0;
        cv.fill(lampX(s) - 4, kGround, 9, beat ? 10 : 6, beat ? 0xc4d8ec : 0x7c96bc);
    }
    if (f.tp.playing && f.tp.shownStep >= 0) {   // where the song is
        const int p = (f.tp.shownStep % kSteps * 256 + f.tp.stepPart) * kFine, i = p >> 8 < kSteps * kFine ? p >> 8 : kSteps * kFine - 1, u = p & 255, x = lampX(0) + (lampX(1) - lampX(0)) * p / (256 * kFine);
        const int y = fast ? kMid : kMid - (at[i] * (256 - u) + at[i + 1] * u) / 256 * kAmp / 1000;
        art::disc(cv, x, y, 18, kGlow, 90, true);
        art::disc(cv, x, y, 8, kLit, 255, true);
    }
    openEdge(cv, acc);
    Text say;
    mm.targetName(m.target, say);
    if (!m.depth) say.clear(), say.add("TURN DEPTH TO MOVE "), mm.targetName(m.target, say);
    else if (!isWave(m.source) || m.rate <= (int)core::kTicksPerBar) say.clear(), mm.targetRest(m.target, say);
    else say.add("  BAR ").num(bar % (m.rate / (int)core::kTicksPerBar) + 1).add(" OF ").num(m.rate / (int)core::kTicksPerBar);
    constexpr int kKey = 27;   // two dashes of the straight wire before the name: that line is where this knob was left
    const int w = Canvas::measure(F::kDisplay600_16, say.c_str(), kLs04) + 24 + kKey, wx = kX1 - w;
    cv.fill(wx, kGround - 52, w, 28, 0x0e1428, 220, 7);
    dashes(cv, wx + 10, wx + 10 + kKey - 3, kGround - 38, 0xb2a8c6, 255);
    cv.text(F::kDisplay600_16, wx + 12 + kKey, kGround - 47, say.c_str(), kInk, Align::Left, kLs04);
}

}  // namespace

void drawMovers(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.movers().mix()) acc = MixPages::kEverything;
    if (ui.movers().face() == MoversMode::ALL) { drawAll(cv, ui, f, acc); openEdge(cv, acc); }
    else drawOne(cv, ui, f, acc);
}

}  // namespace gfx::page
