// The Switchyard's face: a tram depot at dusk, eight doors, one over each of the lane keys 1 to 8, a tram in each. The tram whose beat plays comes out,
// further the louder its lanes are; two that swap go back into the dark and come out of each other's doors.
//   SHUNT    how many pairs do so each round   TURNED   a tram that stands tail first: its red lamps show
//   CUT      the tram that is out steps back and comes again with each piece (at 1/32 its light flickers: that is as fast as the screen is)
//   HOME     the tower's clock: a red mark for each round until everyone is due home, its hand on top when they are, and its face lit while they are
// A lit lamp over a door: this tram is home. The depot is the backdrop, the trams, their letters and the lights its cast sheet (tools/art/switchyard.py).
#include "worlds/Switchyard.h"

#if DBOY_RIDE
#include <math.h>

#include "gfx/Canvas.h"
#include "gfx/Cast.h"
#include "gfx/Pets.h"

namespace worlds {
namespace switchyard {
namespace {

constexpr int kPx = gfx::Canvas::kPageArt;
constexpr int kFoot = 113, kLampY = 73, kFirstX = 16, kApart = 32;   // art pixels, as tools/art/switchyard.py has them: the threshold, the lamps, the doors' middles
constexpr int kDoorWide = 24, kClockX = 287, kClockY = 56;
constexpr int kBeat = (int)kTicksPerBeat, kStep = cap::kTicksPerStep;

// (windows of the sheet, as tools/art/switchyard.py prints them)
constexpr gfx::Figure kTram[] = {{1, 1, 22, 32}, {24, 1, 22, 32}, {47, 1, 22, 32}, {70, 1, 22, 32}};   // resting, out; the same tail first
constexpr gfx::Figure kLetter = {1, 35, 3, 5}, kDial = {100, 1, 19, 19}, kCat[] = {{121, 1, 22, 29}, {144, 1, 22, 29}};
constexpr int kLetterStep = 4, kLetterX = 9, kLetterY = 6;
constexpr gfx::Figure kLampLight[] = {{1, 42, 26, 17}, {28, 42, 18, 11}, {47, 42, 10, 7}}, kFloorLight[] = {{58, 42, 38, 15}, {97, 42, 26, 9}, {124, 42, 16, 5}},
                      kClockLight[] = {{141, 42, 38, 39}, {180, 42, 26, 27}, {207, 42, 16, 15}};

// Gold to sea green: at home they run like the evening sky, so a tram out of its place shows
constexpr uint32_t kLivery[kDoors][2] = {{0xf2c24a, 0xffe08a}, {0xe8883a, 0xffb466}, {0xd8523c, 0xf58462}, {0xc6466e, 0xe87c94},
                                         {0x9a58b4, 0xc48ad8}, {0x5f68cc, 0x90a0f0}, {0x3c92cc, 0x78c4ee}, {0x3cb09a, 0x82dcc0}};
constexpr uint32_t kGold = 0xe8b45c, kGoldLit = 0xffd98a, kLamp = 0xffd793, kLampBright = 0xfff3cf, kLampOff = 0x6d5560, kInk = 0x15121f, kHand = 0x1d1930;
constexpr uint32_t kHeadlight = 0xffe3a8, kTailLight = 0xff7a5a, kSide = 0x6d6789, kSideLit = 0x918aa9, kSideDark = 0x4d4868;
constexpr uint32_t kDialLit = 0xffe9b8, kDialDark = 0xc9ae98, kMark = 0xc2432f, kCatEye = 0x9cc8c0, kCatNose = 0xe89898;

constexpr float kTau = 6.2831853f, kOut = 17.0f, kDark = -30.0f;            // art pixels: how far a tram comes out, and how deep in the dark nobody sees it
constexpr int kComes = 22, kGoes = 36, kSinks = 16, kGlows = 12, kBlinks = 48;   // ticks: out of a door, back into it, into the dark, its lights after its beat, a lamp that says "swapped"

float left(int t, int of) { return t >= of ? 0.0f : (float)(of - t) / (float)of; }
float settling(int t, int of) { const float u = left(t, of); return u * u * u; }   // 1 to 0, quick at first
int px(float art) { return (int)floorf(art * kPx + 0.5f); }

// (each a call shorter than the canvas's own)
void figure(gfx::Canvas& c, const FaceIn& in, const gfx::Figure& f, int x, int y, uint32_t col, uint32_t lit, int alpha = 255, int size = 256) {
    c.figure(x, y, f.w, f.h, *in.cast, f.x, f.y, col, lit, 0, alpha, 0, 0, size);
}
void block(gfx::Canvas& c, int x, int y, int w, int h, uint32_t col) { c.fill(x, y, w, h, col); }

void light(gfx::Canvas& c, const FaceIn& in, const gfx::Figure (&f)[3], int cx, int cy, uint32_t col, float strength, int size = 256) {   // count-ok: three steps, brighter to the middle
    const int a = (int)(strength * 87.0f);
    if (a < 4) return;
    for (const gfx::Figure& s : f) figure(c, in, s, cx - s.w * kPx * size / 512, cy - s.h * kPx * size / 512, col, col, a, size);
}

void dot(gfx::Canvas& c, float turn, float r, uint32_t col) {   // on the clock's face, `turn` of the way round and `r` out
    const float a = turn * kTau;
    block(c, (kClockX + (int)floorf(sinf(a) * r + 0.5f)) * kPx, (kClockY + (int)floorf(-cosf(a) * r + 0.5f)) * kPx, kPx, kPx, col);
}

struct Tram { int door, id; bool back, lit; float y, shade; };   // `y`: how far out of its door, below 0 into the dark

void draw(gfx::Canvas& c, const FaceIn& in, const Tram& t) {
    const int cx = (kFirstX + kApart * t.door) * kPx, x = cx - 11 * kPx, y = px(t.y > 0.0f ? t.y : t.y * 0.3f), top = (kFoot - 32) * kPx + y;
    if (y > 0) {   // its side, and its shadow on the setts
        block(c, x + 3 * kPx, kFoot * kPx - kPx + y, 17 * kPx, 2 * kPx, kInk);
        block(c, x + 3 * kPx, (kFoot - 32) * kPx, 15 * kPx, y + 3 * kPx, kSide);
        block(c, x + 3 * kPx, (kFoot - 32) * kPx, 3 * kPx, y + 3 * kPx, kSideLit);
        block(c, x + 15 * kPx, (kFoot - 32) * kPx, 3 * kPx, y + 3 * kPx, kSideDark);
        if (y > 7 * kPx) block(c, x + 6 * kPx, top - 6 * kPx, 9 * kPx, kPx, kSideDark);
    }
    gfx::Figure letter = kLetter;
    letter.x = (int16_t)(letter.x + kLetterStep * t.id);
    const uint32_t gold = t.lit ? kGoldLit : kGold;
    const int alpha = (int)(255.0f * t.shade);
    if (y < 0) c.pushClip(cx - kDoorWide / 2 * kPx, kLampY * kPx, kDoorWide * kPx, (kFoot - kLampY) * kPx);
    figure(c, in, kTram[(t.back ? 2 : 0) + t.lit], x, top, kLivery[t.id][0], kLivery[t.id][1], alpha);
    figure(c, in, letter, x + kLetterX * kPx, top + kLetterY * kPx, gold, gold, alpha);
    if (y < 0) c.popClip();
}

// How far out the tram is whose beat plays: out, and with every piece a step back and out again
float comesOut(const Heard& p, bool back, float loud) {
    const float out = kOut * (0.72f + 0.28f * loud);
    const int piece = p.piece, in = p.into % piece, again = piece / 3 < 9 ? piece / 3 : 9;   // count-ok: ticks
    const float low = piece == kBeat ? 0.0f : piece > kBeat / 4 ? 4.0f : 8.0f;
    if (piece <= kStep / 2 && p.run >= piece) return out;   // too quick to step back
    float y = p.run <= in ? out * (1.0f - settling(p.run, kComes)) : low + (out - low) * (1.0f - settling(in, kComes < piece ? kComes : piece));
    if (back) { const int end = piece * 3 / 5 < 26 ? piece * 3 / 5 : 26; if (piece - in < end) y *= (float)(piece - in) / (float)end; }   // count-ok: ticks
    else if ((piece < kBeat || p.held) && piece - in < again) y = low + (y - low) * (float)(piece - in) / (float)again;
    return y;
}

constexpr const char* kShuntName[] = {"OFF", "1 PAIR", "2 PAIRS", "3 PAIRS"};
constexpr const char* kTurnedName[] = {"NONE", "1 OF 8", "2 OF 8", "3 OF 8"};
constexpr const char* kCutName[] = {"1 BEAT", "1/8", "1/16", "1/32"};
constexpr const char* kHomeName[] = {"ALWAYS", "4 BARS", "8 BARS", "16 BARS", "NEVER"};
constexpr const char* const* kNames[kKnobs] = {kShuntName, kTurnedName, kCutName, kHomeName};

}   // namespace

KnobStop stop(const uint8_t* k, int knob) {
    const int at = stopAt(knob, k[knob]);
    return {(uint8_t)at, (int16_t)at, kNames[knob][at]};
}
const char* why(const uint8_t*, uint8_t channel, uint8_t) { return channel == kNoChannel ? nullptr : "MAKES NO HITS"; }   // (a lane that plays it, where one that rides it plays its own)

// The small face: eight doors, each as bright as its tram is home, the one that plays lit
void draw(const void* st, gfx::Canvas& c, WorldRect a, uint32_t accent) {
    const State& s = *static_cast<const State*>(st);
    const int step = a.w / kDoors, wide = step * 3 / 5, tall = a.h / 3, y = a.y + (a.h - tall) / 2;
    if (wide < 4) return;
    const int playing = s.from == kNone ? -1 : s.now / kBeat % kDoors;
    for (int d = 0; d < kDoors; ++d) {
        const int id = tramAt(s.order, d), x = a.x + d * step + (step - wide) / 2, out = d == playing ? tall / 3 : 0;
        c.fill(x, y + out, wide, tall, d == playing ? accent : kLivery[id][0], d == playing ? 255 : 150, wide / 4);
    }
}

void face(const FaceIn& in, gfx::Canvas& c, WorldRect) {
    const State& s = *static_cast<const State*>(in.st);
    if (!in.cast) return;
    const bool begun = s.from != kNone, plays = in.plays && begun;
    const uint32_t order = plays ? s.order : kHomeOrder;
    const uint8_t tails = plays ? s.tails : turnedBy(stopAt(kTurned, in.knobs[kTurned]));
    // STOP is a swap like the others: the one that is out goes back in, and who stands in another's door sinks into the dark and comes out of its own
    const uint32_t was = plays ? s.was : s.order;
    const uint8_t wasTails = plays ? s.wasTails : s.tails;
    const int movedAgo = plays ? s.movedAgo : begun ? in.rest : kNone;
    Heard p = begun ? heard(s, in.hand, in.now) : Heard{-1, 0, false, kBeat, 0, 0};
    const int door = plays ? p.door : -1, before = !plays ? p.door : s.round || s.now > p.run ? heard(s, in.hand, in.now - (Tick)p.run - 1).door : -1;   // the one that was heard before it
    if (!plays) p.run = in.rest, p.held = false;
    const Hand* const hand = p.held ? in.hand : nullptr;
    const float loud = (float)in.loud / 255.0f;

    Tram t[kDoors];
    for (int d = 0; d < kDoors; ++d) {
        Tram& m = t[d];
        m = {d, plays ? tramIn(s, hand, d) : d, (tails >> d & 1) != 0, d == door || (d == before && p.run < kGlows), 0.0f, 1.0f};
        const bool moved = movedAgo < kNone && (plays ? s.moved >> d & 1 : tramAt(was, d) != d || (wasTails ^ tails) >> d & 1);
        if (d == door) m.y = comesOut(p, m.back, loud);
        else {
            const float from = d == before && p.run < kGoes ? (m.back ? 3.0f : 0.8f * kOut) : 0.0f;   // back from its beat
            m.y = from * settling(p.run, kGoes);
            if (moved && movedAgo < kSinks) {   // the one that was here goes into the dark ...
                m.id = tramAt(was, d);
                m.back = wasTails >> d & 1;
                m.y = from + (kDark - from) * (1.0f - settling(movedAgo, kSinks));
            } else if (moved) m.y = kDark * settling(movedAgo - kSinks, kGoes);   // ... and the other comes out of it
        }
        m.shade = m.lit || m.y > 5.0f ? 1.0f : 0.82f;
        if (m.y < 0.0f) m.shade *= 1.0f - 0.93f * m.y / kDark;
    }
    for (const Tram& m : t) if (m.y <= 0.0f) draw(c, in, m);

    bool home = true;
    const int tune = p.held ? doorAt(s, in.now) : -1;   // while a hand plays, the lamp over the door where the tune is burns bright
    for (int d = 0; d < kDoors; ++d) {
        const bool is = tramAt(order, d) == d, moved = plays && s.movedAgo < kBlinks && (s.moved >> d & 1);
        home &= is;
        const float blink = moved ? 0.3f + 0.7f * left(s.movedAgo, kBlinks) : 0.0f, on = d == tune ? 1.0f : is && blink < 0.42f ? 0.42f : blink;
        const int cx = (kFirstX + kApart * d) * kPx;
        light(c, in, kLampLight, cx, kLampY * kPx, kLamp, 0.5f * on);
        block(c, cx - 3 * kPx, (kLampY - 4) * kPx, 6 * kPx, kPx, kInk);
        block(c, cx - 3 * kPx, (kLampY - 3) * kPx, 6 * kPx, 3 * kPx, on > 0.7f ? kLampBright : on > 0.25f ? kLamp : kLampOff);
    }
    if (door >= 0) {
        const Tram& m = t[door];
        const float flick = p.piece <= kStep / 2 ? 1.0f - 0.7f * (float)(p.into % p.piece) / (float)p.piece : 1.0f;
        light(c, in, kFloorLight, (kFirstX + kApart * door) * kPx, (kFoot + 3) * kPx + px(m.y), m.back ? kTailLight : gfx::mix(kHeadlight, kLivery[m.id][1], 220), (0.3f + 0.4f * loud) * flick, 202 + (int)(54.0f * loud));
    }
    if (before >= 0 && t[before].y > 0.0f) draw(c, in, t[before]);
    if (door >= 0) draw(c, in, t[door]);

    // the tower's clock
    const int every = homeEvery(stopAt(kHome, in.knobs[kHome]));
    const int gone = (int16_t)(s.round - s.since);   // (below 0: HOME was pressed, and those rounds are at home. And a day and a half after PLAY)
    float turn = every == 0 ? 0.5f : every == 1 || !begun || gone < 0 ? 0.0f : ((float)(gone % every + 1) + (float)s.now / (float)(kDoors * kBeat)) / (float)every;
    if (!plays && every > 1) {   // stopped: on to its next twelve, as a clock goes
        turn -= (float)(int)turn;
        if (turn > 0.0f) turn += (1.0f - turn) * (1.0f - settling(in.rest, kRestTicks));
    }
    if (home) light(c, in, kClockLight, kClockX * kPx + kPx / 2, kClockY * kPx + kPx / 2, kLamp, 0.4f);
    figure(c, in, kDial, (kClockX - 9) * kPx, (kClockY - 9) * kPx, home ? kDialLit : kDialDark, kDialLit);
    for (int r = 1; r < every; ++r) for (float out = 6.6f; out < 8.0f; out += 1.0f) dot(c, (float)r / (float)every, out, kMark);   // a red mark for each round on the way, so HOME is seen before PLAY
    for (int q = 0; q < 14; ++q) dot(c, turn, (float)q * 0.5f, kHand);   // count-ok: half pixels along the hand
    figure(c, in, kCat[in.pets && in.pets->wags()], 297 * kPx, 116 * kPx, kCatEye, kCatNose);
}

}   // namespace switchyard
}   // namespace worlds
#endif
