#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

// SINGER's place. The chapel, its floor and the sky in the glass are the backdrop. The singers are figures of the cast, each in colours of its own that go by
// how loud they sing; their mouths, which are the vowel, and their breath are drawn. Fern on her bench is the lane's own
// voice: she sits up and howls as VOICES goes over to it, and what she sings goes to the window in the vowel's colour.
namespace gfx::scenes {
namespace {

constexpr int kSingers = 4, kGlassX = 86, kGlassEnd = 136, kPane = 37, kCorner = 199;   // the glass, art pixels, as tools/art/chapel.py has it: its left edge, the row under it; the arch's end piece
constexpr Figure kBody[] = {{0, 1, 38, 118}, {40, 1, 38, 118}}, kBook = {80, 1, 32, 18}, kArch = {180, 1, 44, 60}, kFern = {80, 64, 40, 32}, kFernHead = {80, 98, 14, 12};
constexpr int kHeadX = 19, kHeadY = 18, kBookEach = 20, kBooks = 9;      // the middle of a halo in its figure; a book a row further on, three to a row
enum Ink : uint8_t { CLEAR, ROBE, ROBE1, HAIR, GOLD, RIM, kTongue = 7, kInks = kBackdropColours };   // as the cast's first row has them, after its keys
constexpr uint32_t kOwn[kSingers][3] = {{0xc05060, 0x842c50, 0x6c3420}, {0x4470b4, 0x2c4888, 0xe0b060}, {0xe0a04c, 0xa8643c, 0x382838}, {0x3c9088, 0x28586c, 0xb85428}};   // count-ok: ROBE to HAIR
constexpr struct { float wide, tall; uint32_t halo; } kMouths[] = {{3.4f, 3.7f, 0xf4cc60}, {4.3f, 2.4f, 0xf09858}, {4.7f, 1.2f, 0xf8f0dc}, {2.6f, 3.9f, 0xec8098}, {1.5f, 1.9f, 0xa48cec}};   // A E I O U, and the colour each is
constexpr int kVowels = 5;
constexpr int kFernX = 19, kFernY = 92, kRises = 5, kHeads = 6;   // on the seat; how many steps she sits up in, and her heads: level, half up, up, three howls

struct State { float high[kSingers], open, breath, wet, voices, vowel, sings, howls, nods, top, up, front; bool sits; };   // as Singer starts
State gState;
Backdrop gPane[kSingers + 1];   // the last is Fern's

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
int alphaOf(float v) { return 8 * nearest(31.0f * unit(v)); }
}  // namespace

void chapel(Canvas& cv, const Backdrop* cast, bool opened, float dtMs, const Singer& to, const Moves& moves) {
    if (!cast) return;
    State& s = gState;
    const float way = opened ? 1.0f : 1.0f - powf(0.62f, dtMs * 0.03f);
    for (int i = 0; i < kSingers + 4; ++i) (&s.high[0])[i] += ((&to.high[0])[i] - (&s.high[0])[i]) * way;   // count-ok: OPEN, BREATH, WET, VOICES
    float turn = to.vowel - s.vowel;   // the shorter way round, from U to A as well
    turn -= floorf(turn + 0.5f);
    s.vowel += turn * way;
    s.vowel -= floorf(s.vowel);
    s.nods += (2.4f * to.say * ringing(moves, 20.0f, 160.0f) - s.nods) * way;
    const float at = s.vowel * (float)kVowels;
    const int a = (int)at % kVowels, b = (a + 1) % kVowels;
    float part = at - floorf(at);
    const uint32_t halo = mix(kMouths[b].halo, kMouths[a].halo, (int)(255.0f * part));
    part = part * part * (3.0f - 2.0f * part);

    const auto inkAt = [&](int i) { return cast->px[2 + (i >> 1)] >> ((i & 1) * 4) & 15; };   // count-ok: a nibble
    // a singer is as bright as its voice is beside the loudest of the last seconds, so a quiet lane's hits are seen as well as a loud one's
    s.top *= opened ? 0.0f : expf(-dtMs * (1.0f / 4000.0f));
    s.top = fmaxf(s.top, fmaxf(to.loud, 0.01f));
    const float sung = powf(unit(to.loud / s.top), 1.6f);
    const auto glide = [&](float& v, float now) { v += (now - v) * (opened ? 1.0f : now > v ? unit(dtMs * 0.009f) : unit(dtMs * 0.02f)); };   // a voice is there at once and goes as the sound does
    const float choir = unit(1.7f * s.voices), alone = unit(1.7f * (1.0f - s.voices));   // both sing in the middle
    glide(s.sings, choir * sung);
    glide(s.howls, alone * sung);
    const float v = s.sings, there = 0.32f * s.wet * (0.5f + 0.5f * s.voices);   // what light the glass has while nobody sings: more, the more of the sound is the choir's
    for (int k = 0; k < kSingers; ++k) {
        // its colours: glass with the evening behind it, and brighter as it sings
        const float lit = v * s.wet, ring = fmaxf(lit, 0.8f * s.howls * s.wet);   // the halos answer Fern
        const auto shone = [&](uint32_t c, float by) {
            const float light = 0.40f + there + 0.36f * by, cool = light * (0.88f + 0.12f * by), blue = light * (1.06f - 0.06f * by);
            const auto part_ = [](uint32_t of, float by) { const float to_ = (float)(of & 255) * by; return (uint32_t)(to_ < 255.0f ? to_ : 255.0f); };
            return part_(c >> 16, cool) << 16 | part_(c >> 8, cool) << 8 | part_(c, blue);
        };
        const auto glass = [&](uint32_t c) { return shone(c, lit); };
        Backdrop& pane = gPane[k];
        pane = *cast;
        pane.live = true;   // (its colours are its own)
        for (int i = ROBE; i < kInks; ++i) {
            const int slot = inkAt(i);
            const uint32_t p = cast->pal[slot];
            pane.pal[slot] = i == GOLD || i == RIM ? rgb565(shone(i == GOLD ? halo : mix(0x803030, halo, 107), ring)) : rgb565(glass(i <= HAIR ? kOwn[k][i - ROBE] : (p >> 8 & 248) << 16 | (p >> 3 & 252) << 8 | (p << 3 & 248)));
        }
        const auto figure = [&](const Figure& f, int x, int y, int h) {
            cv.figure(x, y, f.w, h, pane, f.x, f.y, 0, 0);
        };
        const int x = nearest(((float)kGlassX + ((float)k + 0.5f) * (float)kPane) * kPx), y = nearest((90.0f - 46.0f * s.high[k] + s.nods) * kPx) + 21, left = x - kHeadX * kPx, top = y - kHeadY * kPx;
        const int rows = (kGlassEnd * kPx - top + kPx - 1) / kPx;
        figure(kBody[k & 1], left, top, rows < kBody[0].h ? rows : kBody[0].h);
        const int book = nearest((float)(kBooks - 1) * s.open);
        figure({(int16_t)(kBook.x + book % 3 * kBook.w), (int16_t)(kBook.y + book / 3 * kBookEach), kBook.w, kBook.h}, x - 16 * kPx, y + nearest((17.5f - 8.2f * s.open) * kPx), kBook.h);   // count-ok: three to a row

        // the mouth: the vowel, as wide open as OPEN and as loud as it sings
        const float open = unit(1.2f * v), wide = 1.28f * between(kMouths[a].wide, kMouths[b].wide, part) * (0.6f + 0.4f * open) * (0.75f + 0.45f * s.open);
        const float tall = 1.28f * (between(kMouths[a].tall, kMouths[b].tall, part) * open * (0.45f + 0.95f * s.open) + 0.45f);
        const int my = y + 14;
        for (int j = -7; j <= 7; ++j) {   // count-ok: the rows of the widest
            const float in = (float)j / tall;
            if (in * in >= 1.0f) continue;
            const int half = nearest(wide * sqrtf(1.0f - in * in) * kPx);
            if (half > 0) cv.fill(x - half, my + j * kPx, 2 * half, kPx, glass(j > 1 && tall > 2.0f ? 0xd05860 : 0x501828));
        }
        // the breath: level wisps that leave it and rise into the empty glass
        if (s.breath > 0.0f)
            for (int j = 0; j < 7; ++j) {   // count-ok: wisps
                float up = (float)(moves.runMs % 3600000u) * 0.0003f + 0.143f * (float)j + 0.29f * (float)k;
                up -= floorf(up);
                const float half = (4.0f + 25.0f * s.breath) * sinf(kPi * unit(0.9f * up + 0.12f)) * 0.5f, side = 3.5f * sinf((float)(2 * j + k));   // count-ok: each a little to a side
                const int wy = y - nearest((20.0f + 30.0f * up) * kPx), lit_ = alphaOf(0.75f * (1.0f - 0.55f * up) * unit(0.12f + 2.2f * s.breath) * unit(0.15f + 1.4f * v));   // (a little between the notes too)
                if (wy > 36 * kPx - 10 * kPx * (k == 1 || k == 2) && lit_ > 0) cv.fill(x + nearest((side - half) * kPx), wy, nearest(2.0f * half * kPx), kPx, 0xecd6de, lit_), cv.fill(x + nearest((side - 0.45f * half) * kPx), wy + kPx, nearest(1.6f * half * kPx), kPx, 0xecd6de, lit_ * 3 / 4);   // count-ok: under the arch
            }
    }
    // the lead across all of the glass, and the arch before what of a halo stands out of it
    const auto lead = [&](int y, int in) { cv.fill((kGlassX + in) * kPx, y * kPx, (kSingers * kPane - 2 * in) * kPx, kPx, 0x100e18, 107); };
    lead(62, 5);
    lead(100, 0);
    for (int right = 0; right < 2; ++right)   // count-ok: a side each
        cv.figure((right ? kCorner : 2 * kGlassX + kSingers * kPane - kCorner - kArch.w) * kPx, 15 * kPx, kArch.w, kArch.h, *cast, kArch.x, kArch.y, 0, 0, right ? 0 : Canvas::kMirror);

    // Fern: she lies and listens to the choir, or sits up and howls herself
    Backdrop& her = gPane[kSingers];
    her = *cast;
    her.live = true;
    her.pal[inkAt(kTongue)] = rgb565(0xc05868);
    s.sits = s.voices < (s.sits ? 0.70f : 0.62f);
    s.up = opened ? (float)s.sits : unit(s.up + (s.sits ? dtMs : -dtMs) * (1.0f / 600.0f));   // up in 0.6 s, or down
    const int rise = nearest(s.up * s.up * (3.0f - 2.0f * s.up) * (float)kRises), howl = s.howls > 0.04f ? 1 + nearest(3.0f * s.howls * (0.5f + 0.7f * s.open)) : 0;   // her mouth is open for as long as she sounds
    const int head = rise < 3 ? 0 : rise < kRises ? 1 : 2 + (howl < kHeads - 3 ? howl : kHeads - 3);        // count-ok: the first three
    const int hx = kFernX + 23 - 2 * rise, hy = nearest(((float)kFernY + 9.3f - 8.3f * (float)rise / (float)kRises) * kPx) - (head >= 2 ? nearest(kPx * (0.4f + s.howls)) : 0);
    cv.figure(kFernX * kPx, kFernY * kPx, kFern.w, kFern.h, her, kFern.x + rise * kFern.w, kFern.y, 0, 0);
    cv.figure(hx * kPx, hy, kFernHead.w, kFernHead.h, her, kFernHead.x + head * kFernHead.w, kFernHead.y, 0, 0);
    if (rise < kRises || s.howls < 0.04f) {
        s.front = 0.0f;
        return;
    }
    // Her voice: a ribbon that comes out of her mouth, waves on its way to the window's stone, and in the end leaves her and is gone there
    constexpr int kWay = 36, kPiece = 2;
    s.front = opened ? 1.0f : unit(s.front + dtMs * (1.0f / 130.0f));
    const float time = (float)(moves.runMs % 3600000u) * 0.009f, back = unit(1.0f - 3.6f * s.howls / fmaxf(alone, 0.1f));
    for (int i = kPiece * nearest(back * (float)(kWay / kPiece)); i < nearest(s.front * (float)kWay); i += kPiece) {
        const float far = (float)i / (float)kWay, wave = sinf(0.42f * (float)i - time) * (0.5f + 3.0f * far);
        const int thick = far < 0.3f ? 3 : far < 0.75f ? 2 : 1;   // art pixels
        cv.fill((hx + 12 + i) * kPx, hy + nearest((3.5f - 17.0f * far * (1.6f - 0.6f * far) + wave - 0.5f * (float)thick) * kPx), kPiece * kPx, thick * kPx, halo);
    }
}

}  // namespace gfx::scenes
