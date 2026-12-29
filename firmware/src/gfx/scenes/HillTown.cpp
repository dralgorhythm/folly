#include <string.h>

#include <initializer_list>

#include "app/Theory.h"
#include "gfx/WaveScratch.h"
#include "gfx/fonts/Fonts.h"
#include "gfx/scenes/EffectScenes.h"

// VOICE TUNE's place. Columns are art pixels; what moves sits on whole screen pixels.
namespace gfx::scenes {
namespace {

constexpr int kCols = 240, kLeft = 46;   // the bar, and where it begins
constexpr int kSpan = 14, kRow = 5, kLowRow = 120;   // semitones on the hill, rows a semitone, the lowest one's
constexpr int kTall = 18, kEaves = 7, kFloor = 9;   // a house, ridge to foot; its roof; a floor more
constexpr int kClear = 40;   // columns before the voice from which the last bar's houses are gone
constexpr int kJoins = 5;   // a rest shorter than this is no end of a house
constexpr float kSemi = 256.0f;   // Column's notes
constexpr float kRestMs = 1400.0f, kSinkMs = 130.0f;

// as painted (tools/art/hill_town.py): Milo in three sizes, seven ways and sat; then the parts of a house
constexpr Figure kMilo[3] = {{0, 66, 26, 21}, {0, 34, 32, 25}, {0, 1, 42, 33}};
constexpr Figure kSits[3] = {{182, 70, 15, 17}, {224, 34, 19, 22}, {294, 1, 26, 29}};
constexpr int kWaits = -1;   // State::on: he sits on a ledge
constexpr int kAir = 4, kMothX = 213, kMothY = 78, kMothW = 11, kMothH = 8;
constexpr int kRoofY = 88, kRoofLong = 64, kGableX = 70, kGableW = 3, kEndX = 74, kEndW = 2, kWallY = 97, kWallW = 60,
              kFlatX = 62, kWindowX = 80, kWindowEach = 9, kWindow = 8, kDark = 0, kBright = 4;
constexpr Figure kDoor = {123, 98, 7, 10}, kChimney = {132, 97, 6, 7}, kDormer = {140, 97, 7, 6};

constexpr uint32_t kInk = 0x201e34, kBoard = 0x58446c, kPost = 0xc47888, kEarth = 0x141a40, kPeach = 0xec9c7c,
                   kGlow = 0xfcc88c, kDusk = 0x605490, kNight = 0x2a2c60;

struct Column {
    int16_t heard, lead;   // in kSemi, 0: none
    uint8_t to, other[2], loud;
};
struct Run {
    int16_t from, end;   // columns
    int16_t up;   // semitones it is moved by, whole octaves, to stand on the hill
    uint8_t to;
    bool old;   // the last bar's
};
struct State {
    Column col[kCols];
    Run run[48];
    int runs;
    float head;   // columns
    int low;   // the lowest ledge's note
    int bars;   // how many have begun
    float rest,
        sink;   // 0..1: asleep; the last bar's houses go down, and come up on another part of the hill, 1: they stand
    int nextLow;
    // Milo: his place, where he leapt from, and since when
    float x, y, fromX, fromY, leapMs, leapsFor;
    int on, onBar;   // the house under him, by its first column
    bool placed, sung, hummed;   // sung: the hill has a voice's notes, or a hummed line's
    float mothY, mothGlow;
};
State gState;

void art(Canvas& cv, int x0, int y0, int x1, int y1, uint32_t c, int alpha = 255) {
    if (x1 > x0 && y1 > y0) cv.fill(x0 * kPx, y0 * kPx, (x1 - x0) * kPx, (y1 - y0) * kPx, c, alpha);
}
float rowOf(float note) { return (float)kLowRow - (note - (float)gState.low) * (float)kRow; }
bool has(uint32_t notes, int note) { return notes >> app::mod(note, 12) & 1; }
// whole octaves, so that it stands on the hill
int octaves(int note) {
    int up = 0;
    while (note + up < gState.low) up += 12;
    while (note + up > gState.low + kSpan) up -= 12;
    return up;
}
float heardAt(int c) { return (float)gState.col[c].heard * (1.0f / kSemi); }

// What was sung, a column each, up to `head` from where it was
void write(const Tune& t, float head) {
    State& s = gState;
    const int from = (int)s.head, to = (int)head;
    int n = to - from;
    if (n < 0) n += kCols, ++s.bars;
    if (n > kCols / 2) n = 1;   // PLAY began elsewhere, or a picture came very late
    const int before = ((to - n) % kCols + kCols) % kCols;
    const float was = heardAt(before), now = t.heard;
    const bool slides = was > 0.0f && now > 0.0f && fabsf(now - was) < 3.0f;
    for (int i = 1; i <= n; ++i) {
        Column& c = s.col[(before + i) % kCols];
        c.heard = (int16_t)(kSemi * (slides ? between(was, now, (float)i / (float)n) : now));
        c.lead = (int16_t)(kSemi * t.lead);
        c.to = (uint8_t)t.to;
        for (int k = 0; k < 2; ++k) c.other[k] = (uint8_t)nearest(t.other[k]);
        c.loud = (uint8_t)(255.0f * unit(t.loud));
    }
    s.head = head;
}

// A line for a hill nobody has sung to, when a knob is turned: columns, sixteenths of a semitone over a scale's first
// note, and how loud
void hum() {
    static constexpr struct {
        uint8_t from, end;
        int16_t note;
        uint8_t loud;
    } kLine[] = {{6, 40, 5, 190}, {48, 74, 57, 220}, {80, 146, 117, 255}, {158, 186, 85, 200}, {190, 236, 24, 170}};
    State& s = gState;
    for (const auto& l : kLine)
        for (int c = l.from; c < l.end; ++c) {
            const float in = (float)(c - l.from), deep = unit(in * 0.04f);
            s.col[c].heard = (int16_t)(kSemi *
                                       ((float)(s.low + 1) + (float)l.note * (1.0f / 16.0f) - 2.2f * expf(-in * 0.22f) +
                                        0.35f * deep * sinf(in * 0.42f)));
            s.col[c].loud = l.loud;
        }
}

// The bar as the knobs would have it now; the sound itself says so while there is one (fx/lane/VoiceTune.cpp)
void tuneAgain(const Tune& t) {
    State& s = gState;
    const float each = t.barMs / (float)kCols, glides = t.slowMs > 0.3f ? 1.0f - exp2f(-each / t.slowMs) : 1.0f;
    float bend = 0.0f;
    int to = 0;
    for (int c = 0, quiet = kJoins; c < kCols; ++c) {
        Column& k = s.col[c];
        const float in = heardAt(c);
        if (in <= 0.0f) {
            k.to = 0;
            k.lead = 0;
            if (++quiet > kJoins) to = 0;
            continue;
        }
        quiet = 0;
        const bool fresh = !to;
        const int own = t.lane ? t.next[c * Tune::kSteps / kCols] : 0;
        if (own) to = own + 12 * nearest((in - (float)own) * (1.0f / 12.0f));
        else {
            int best = 0;
            float far = 99.0f;
            for (int n = (int)in - 6; n <= (int)in + 7; ++n)
                if (const float d = fabsf((float)n - in); has(t.may, n) && d < far) far = d, best = n;
            if (!to || !has(t.may, to) || fabsf((float)to - in) > far + 0.5f) to = best;
        }
        const float need = t.pull * ((float)to - in);
        bend = fresh && glides < 1.0f ? 0.0f : bend + glides * (need - bend);
        k.to = (uint8_t)to;
        k.lead = (int16_t)(kSemi * (in + bend));
        for (int i = 0; i < 2; ++i) k.other[i] = (uint8_t)(t.far[to % 12][i] ? to + t.far[to % 12][i] : 0);
    }
}

void findRuns(bool whole) {
    State& s = gState;
    s.runs = 0;
    const int head = whole ? kCols - 1 : (int)s.head;
    Run r = {};
    int last = 0;
    const auto close = [&] {
        if (r.to && s.runs < (int)(sizeof(s.run) / sizeof(s.run[0]))) {
            r.end = (int16_t)(last + 1);
            r.up = (int16_t)octaves(r.to);
            s.run[s.runs++] = r;
        }
        r.to = 0;
    };
    for (int c = 0; c < kCols; ++c) {
        const Column& k = s.col[c];
        if (r.to && (c == head + 1 || c - last > kJoins || (k.to && k.to != r.to))) close();
        if (!k.to) continue;
        if (!r.to) r = {(int16_t)c, 0, 0, k.to, c > head};
        last = c;
    }
    close();
}

// The part of the hill the last bar was sung on. Where it fits it stays, for all that stands there would move.
int bestLow() {
    const State& s = gState;
    int lo = 127, hi = 0;
    for (const Column& c : s.col)
        if (c.to) lo = c.to < lo ? c.to : lo, hi = c.to > hi ? c.to : hi;
    if (!hi || (lo >= s.low && hi <= s.low + kSpan)) return s.low;
    if (hi - lo <= kSpan) return lo - (kSpan - (hi - lo)) / 2;
    const int mid = (lo + hi) / 2;
    return mid > s.low + 3 && mid < s.low + kSpan - 3 ? s.low : mid - kSpan / 2;
}

struct Look {
    uint32_t roof, ridge;
    int alpha;
    float lit;   // its windows, 0..1
    int seed;
};
// A house whose first column stands at `x`, its ridge in the rows `top` of `w` columns; `up`, 0..1: how far it is out
// of the ground
void house(Canvas& cv, const Backdrop& cast, int x, const int16_t* top, const uint8_t* loud, int w, const Look& k,
           float up) {
    int lo = top[0], hi = top[0];
    for (int i = 1; i < w; ++i) lo = top[i] < lo ? top[i] : lo, hi = top[i] > hi ? top[i] : hi;
    const int foot = hi + kTall;
    const auto part = [&](int at, int y, int sx, int sy, int sw, int sh) {
        cv.figure((x + at) * kPx, y * kPx, sw, sh, cast, sx, sy, k.roof, k.ridge, 0, k.alpha);
    };
    art(cv, x + 2, foot - 1, x + w + (int)(4.0f * up), foot + 1, kEarth, k.alpha * 7 / 10);
    const bool moves = up < 1.0f;
    if (moves) cv.pushClip(0, 0, kWidth, foot * kPx);
    const int down = nearest((1.0f - up) * (float)(kTall + 3));
    const bool flat = k.seed % 3 == 1, door = k.seed % 2 == 0;
    const int y = hi + kEaves + 1 + down;   // the first row of its boards
    for (int at = 1; at < w - 1; at += kWallW)
        part(at, y, flat ? kFlatX : 0, kWallY + 1, w - 1 - at < kWallW ? w - 1 - at : kWallW, kTall - kEaves - 1);
    art(cv, x + 1, y, x + 2, foot + down, kPost, k.alpha);
    art(cv, x + w - 3, y, x + w - 1, foot + down, kBoard, k.alpha);
    if (door && w >= 11) part(3, y, kDoor.x, kDoor.y, kDoor.w, kDoor.h);
    for (int at = door ? 11 : w >= 9 ? 4 : 2; at < w - 5; at += 9) {
        const float l = (float)loud[at] * (1.0f / 255.0f) * k.lit;
        const int bright = l < 0.12f ? kDark : l < 0.3f ? 1 : l < 0.55f ? 2 : l < 0.8f ? 3 : kBright;
        part(at - 2, y - 1, kWindowX + bright * kWindowEach, kRoofY, kWindow, kWindow);
        if (bright > 1 && !moves) {   // what it lays on the ground
            art(cv, x + at - 1, foot - 1, x + at + 5, foot, kPeach, 20 * bright);
            art(cv, x + at, foot, x + at + 6, foot + 1, kPeach, 12 * bright);
        }
    }
    for (int i = 0; i < w;) {   // the roof, in pieces of one height
        int e = i + 1;
        while (e < w && top[e] == top[i]) ++e;
        const int t = top[i] + down, a = i > kGableW ? i : kGableW, b = e < w - kEndW ? e : w - kEndW;
        if (i < kGableW) part(i, t, kGableX + i, kRoofY, (e < kGableW ? e : kGableW) - i, kEaves + 1);
        for (int at = a; at < b; at += kRoofLong)
            part(at, t, at & 3, kRoofY, b - at < kRoofLong ? b - at : kRoofLong, kEaves + 1);
        if (const int z = i > w - kEndW ? i : w - kEndW; e > z && z >= kGableW)
            part(z, t, kEndX + z - (w - kEndW), kRoofY, e - z, kEaves + 1);
        art(cv, x + (i ? i : 1), t + kEaves + 1, x + (e < w ? e : w - 1), y, kBoard, k.alpha);
        i = e;
    }
    if (w >= 17 && k.seed % 3) {
        const int at = k.seed % 2 ? 7 : 12;
        part(at - 1, top[at] + down - 5, kChimney.x, kChimney.y, kChimney.w, kChimney.h);
    }
    if (w >= 42) part(24, top[27] + down + 1, kDormer.x, kDormer.y, kDormer.w, kDormer.h);
    if (!moves) return;
    cv.popClip();
    for (int q = 0; q < w; q += 3)   // earth at its foot
        art(cv, x + q, foot - 1 - q * 7 % 3, x + q + 2, foot + 1 - q * 7 % 3, 0x74607c, k.alpha);
}

// THIS LANE's next note: posts and rafters, no roof yet
void frame(Canvas& cv, int x, int y, int w, uint32_t lane) {
    const uint32_t c = mix(mix(lane, kPeach, 178), kNight, 216), dim = mix(lane, kNight, 115);
    art(cv, x + 1, y, x + w - 1, y + 1, c);
    art(cv, x, y + kEaves, x + w, y + kEaves + 1, c);
    art(cv, x + 1, y + kTall - 1, x + w - 1, y + kTall, dim);
    for (int q = 1; q < w - 1; q += 5) {
        art(cv, x + q, y + kEaves + 1, x + q + 1, y + kTall - 1, dim);
        for (int k = 0; k < 3; ++k) {
            const int at = q + 4 - k * 2;
            if (at < w && at >= 0) art(cv, x + at, y + 1 + k * 2, x + at + 1, y + 3 + k * 2, dim);
        }
    }
    art(cv, x + w - 2, y + kEaves + 1, x + w - 1, y + kTall - 1, dim);
}

// A low dry wall at every note there is
void ledges(Canvas& cv, const Tune& t) {
    const bool some = (t.may & t.own) != t.own;   // CHORD leaves some of them out
    for (int n = gState.low; n <= gState.low + kSpan; ++n) {
        if (!has(t.own | t.may, n)) continue;
        const bool on = has(t.may, n), bright = some && on;
        const int y = (int)rowOf((float)n), end = kLeft + kCols;
        for (int x = y > 64 ? 50 : 58; x < end;) {
            // stones are missing here and there
            const int in = (x * 3 + n * 17) % 61, go = bright ? end - x : (61 - in + 2) / 3;
            const int to = x + go - (bright ? 0 : 2) < end ? x + go - (bright ? 0 : 2) : end;
            art(cv, x, y, to, y + 1, bright ? 0x967096 : on ? 0x68528e : 0x423e7a, 205);
            art(cv, x, y + 1, to, y + 2, 0x161a46, on ? 170 : 100);
            x += go;
        }
    }
}

void names(Canvas& cv, const Tune& t, int now, uint32_t used) {
    int last = -9;
    for (int n = gState.low; n <= gState.low + kSpan; ++n) {
        if (!has(t.own | t.may, n)) continue;
        const bool near = n - last == 1;
        last = near ? -9 : n;
        const int x = near ? 104 : 130, y = (int)rowOf((float)n) * kPx - 8;
        const uint32_t c = now && (n - now) % 12 == 0 ? 0xfff6de
            : !has(t.may, n)                          ? 0x685886
            : has(used, n)                            ? 0xe8c4b0
                                                      : 0xaa86a0;
        const char* const name = app::spelt(n, t);
        for (const int off : {-2, 2}) {
            cv.text(fonts::kDisplay600_16, x + off, y, name, 0x1c1c46, Align::Right);
            cv.text(fonts::kDisplay600_16, x, y + off, name, 0x1c1c46, Align::Right);
        }
        cv.text(fonts::kDisplay600_16, x, y, name, c, Align::Right);
    }
}

// What was sung, as it was sung: bright by the moth, amber further back
void thread(Canvas& cv, bool whole, float asleep) {
    const State& s = gState;
    const int head = whole ? kCols - 1 : (int)s.head;
    int16_t* const ys = gColumns.a;
    const auto rowAt = [&](int c, int up) {
        const float n = heardAt(c) + (float)up;
        return rowOf(n < (float)s.low - 1.5f                 ? (float)s.low - 1.5f
                         : n > (float)(s.low + kSpan) + 1.5f ? (float)(s.low + kSpan) + 1.5f
                                                             : n);
    };
    int r = 0;
    for (int c = 0; c < kCols;) {
        if (s.col[c].heard <= 0 || (c > head && (c <= head + kClear || s.sink < 1.0f))) {   // not over a moving hill
            ++c;
            continue;
        }
        // one octave a piece: its house's
        while (r < s.runs && s.run[r].end <= c) ++r;
        const int up = r < s.runs && s.run[r].from <= c + 6 ? s.run[r].up : octaves(nearest(heardAt(c)));
        const int back = head - c, band = back < 0 ? (c < head * 5 ? 3 : 2) : back < 56 ? 0 : back < 105 ? 1 : 2;
        int e = c + 1;
        for (; e < kCols && s.col[e].heard > 0; ++e) {
            const int far = head - e, its = far < 0 ? (e < head * 5 ? 3 : 2) : far < 56 ? 0 : far < 105 ? 1 : 2;
            if (its != band || fabsf(heardAt(e) - heardAt(e - 1)) > 1.6f || (r < s.runs && e >= s.run[r].end)) break;
        }
        // to the next piece, where the voice goes on
        const int to =
            e < kCols && e <= head && s.col[e].heard > 0 && fabsf(heardAt(e) - heardAt(e - 1)) <= 1.6f ? e + 1 : e;
        int n = 0;
        for (int i = c; i < to; ++i) {
            const float a = rowAt(i, up), b = rowAt(i + 1 < to ? i + 1 : i, up);
            for (int k = 0; k < kPx; ++k)
                ys[n++] = (int16_t)(((a + (b - a) * (float)k / (float)kPx) * (float)kPx + 1.0f) * (float)Canvas::kFine);
        }
        static constexpr uint32_t kThread[] = {0xffecc4, 0xecb88a, 0xce927a, 0x785c84};
        const uint32_t col = mix(0x966e82, kThread[band], (int)(180.0f * asleep));
        const int x = (kLeft + c) * kPx;
        if (band == 0 && asleep < 0.5f) cv.line(x, ys, n, 6, 0x9c6470);
        cv.line(x, ys, n, band ? 2 : 3, col);
        c = e;
    }
}

// Where Milo is this picture, and how he looks there
void milo(Canvas& cv, const Backdrop& cast, const Tune& t, float dtMs, bool whole, const Moves& moves) {
    State& s = gState;
    const int head = whole ? kCols - 1 : (int)s.head, z = t.mouth < -0.4f ? 2 : t.mouth > 0.4f ? 0 : 1;
    const Run* on = nullptr;
    for (int i = 0; i < s.runs; ++i)
        if (!s.run[i].old && (s.run[i].from + 4 <= head || whole)) on = &s.run[i];
    float x = s.x, y = s.y;
    bool sits = true;
    if (on) {
        const int from = on->from, end = on->end;
        x = end - from > 11 ? fminf(fmaxf((float)(head - 13), (float)(from + 3)), (float)(end - 6))
                            : 0.5f * (float)(from + end);
        y = rowOf((float)s.col[(int)x].lead * (1.0f / kSemi) + (float)on->up);
        if (s.col[(int)x].lead <= 0) y = rowOf((float)(on->to + on->up));
        sits = !t.runs || head - 13 > end - 4;
        const bool newBar = s.onBar != s.bars;
        if (s.placed && (s.on != from || newBar)) {
            s.fromX = newBar && !whole ? -13.0f : s.x;   // he comes up over the cliff
            s.fromY = newBar && !whole ? y + 9.0f : s.y;
            const float far = fabsf(s.fromX - x) + fabsf(s.fromY - y);
            s.leapMs = far > 5.0f ? 0.0f : 1e6f;
            s.leapsFor = 110.0f + fminf(100.0f, far * 1.9f);
        }
        s.on = from;
        s.onBar = s.bars;
    } else {
        bool stands = false;   // he stays where he is while the last bar's house is under him
        for (int i = 0; i < s.runs; ++i)
            stands = stands || (s.sink >= 1.0f && s.run[i].from <= (int)s.x + 1 && s.run[i].end >= (int)s.x);
        if (!stands || !s.placed) {   // or he waits on a ledge, by the cliff
            int n = s.low + kSpan / 2;
            while (!has(t.may, n) && n > s.low) --n;
            x = 26.0f;
            y = rowOf((float)n);
            if (s.placed && s.on != kWaits) {
                s.fromX = -13.0f;
                s.fromY = y + 9.0f;
                s.leapMs = 0.0f;
                s.leapsFor = 210.0f;
            }
            s.on = kWaits;
        }
    }
    if (!s.placed) s.leapMs = 1e6f;
    s.placed = true;
    s.leapMs += dtMs;
    const int feet = kPx;   // they stand in the ridge's row
    if (s.leapMs < s.leapsFor) {
        const float j = s.leapMs / s.leapsFor, q = soft(j),
                    lift = 6.0f + fmaxf(0.0f, s.fromY - y) * 0.16f + fabsf(x - s.fromX) * 0.03f;
        s.x = between(s.fromX, x, q);
        s.y = between(s.fromY, y, q) - lift * 4.0f * j * (1.0f - j);
        const int k = y > s.fromY + 4.0f ? (j < 0.45f ? 1 : 2) : j < 0.4f ? 0 : j < 0.72f ? 1 : 2;
        const Figure& f = kMilo[z];
        cv.figure(nearest(((float)kLeft + s.x) * kPx) - f.w * kPx / 2, nearest(s.y * kPx) - f.h * kPx, f.w, f.h, cast,
                  (kAir + k) * f.w, f.y, 0, 0);
        return;
    }
    const float most = 0.17f * dtMs;   // he runs no faster than this on a roof
    s.x += fminf(fmaxf(x - s.x, -most), most);
    if (!on || whole || fabsf(x - s.x) > 40.0f) s.x = x;
    s.y = y;
    const int px = nearest(((float)kLeft + s.x) * kPx), py = nearest(s.y * kPx) + feet;
    const Figure& f = sits ? kSits[z] : kMilo[z];
    art(cv, px / kPx - f.w / 2 + 3, py / kPx - 1, px / kPx + f.w / 2 - 2, py / kPx, kInk, 110);
    const int way = sits ? (int)(moves.runMs / 700u) % 2 : (int)(s.x * (1.0f / 4.4f)) & 3;
    const bool under = sits && z == 2;   // the big ones sit one over the other on the sheet
    cv.figure(px - f.w * kPx / 2, py - f.h * kPx, f.w, f.h, cast,
              sits && !under ? f.x + way * f.w : way * f.w * !sits + f.x * sits, f.y + (under ? way * 30 : 0), 0, 0);
}

void moth(Canvas& cv, const Backdrop& cast, const Tune& t, float dtMs, float asleep, uint32_t ms) {
    State& s = gState;
    float x = s.head + 1.0f, y;
    if (t.heard > 0.0f && t.runs) {
        const int up = t.to ? octaves(t.to) : octaves(nearest(t.heard));
        const float to = rowOf(fminf(fmaxf(t.heard + (float)up, (float)s.low - 1.0f), (float)(s.low + kSpan) + 1.0f));
        s.mothY = s.mothGlow > 0.5f ? to : s.mothY + 0.6f * (to - s.mothY);
        s.mothGlow = fminf(1.0f, s.mothGlow + 0.011f * dtMs);
        y = s.mothY;
    } else {   // it hovers on between words, its light low; at rest it comes to Milo
        s.mothGlow = fmaxf(0.3f, s.mothGlow - 0.004f * dtMs);
        y = s.mothY + 2.0f * swaying(ms, 1900);
        x = between(x, s.x + 17.0f, soft(asleep));
        y = between(y, s.y - 13.0f, soft(asleep));
    }
    const int px = nearest(((float)kLeft + x) * kPx), py = nearest(y * kPx);
    const float q = s.mothGlow * (1.0f - 0.3f * asleep);
    art::disc(cv, px, py, 13 * kPx, 0x96588e, (int)(87.0f * q), true);
    art::disc(cv, px, py, 8 * kPx, 0xf49c7a, (int)(102.0f * q), true);
    static constexpr uint8_t kBeats[] = {0, 1, 2, 1};
    const int wing = asleep >= 1.0f ? 2 : kBeats[ms / (q > 0.5f ? 38u : 76u) & 3u];
    cv.figure(px - 5 * kPx, py - 4 * kPx, kMothW, kMothH, cast, kMothX + wing * kMothW, kMothY, 0, 0);
}

}   // namespace

void hillTown(Canvas& cv, const Backdrop* cast, uint32_t lane, bool opened, float dtMs, const Tune& t,
              const Moves& moves) {
    State& s = gState;
    if (opened) {
        memset(&s, 0, sizeof s);
        s.low = s.nextLow = 45;
        s.head = fmaxf(t.at, 0.0f) * (float)kCols;
        s.mothY = rowOf((float)(s.low + 6));
        s.sink = 1.0f;
        s.leapMs = 1e6f;
    }
    if (s.hummed && t.heard > 0.0f) {   // now somebody sings
        memset(s.col, 0, sizeof s.col);
        s.hummed = s.sung = false;
    }
    if (!s.sung && t.to) {   // the hill goes to the first note there is
        s.low = s.nextLow = t.to - kSpan / 2;
        s.sung = true;
    }
    const int bars = s.bars;
    if (t.runs)
        write(t,
              t.at >= 0.0f ? fminf(t.at, 0.9999f) * (float)kCols
                           : fmodf(s.head + dtMs * (float)kCols / t.barMs, (float)kCols));
    const bool whole = t.turned && (!t.runs || !s.sung || s.hummed);
    if (whole) {
        bool any = false;
        for (const Column& c : s.col) any = any || c.heard > 0;
        if (!any) hum(), s.hummed = true;
        s.sung = true;
        tuneAgain(t);
        s.nextLow = bestLow();
        s.low = s.nextLow;
        s.head = (float)(kCols - 1);
        s.rest = 0.0f;
    } else if (bars != s.bars) s.nextLow = bestLow();
    s.rest = whole ? 0.0f : unit(s.rest + (t.runs ? -4.0f : 1.0f) * dtMs / kRestMs);
    if (s.nextLow == s.low) s.sink = fminf(1.0f, s.sink + dtMs / kSinkMs);
    else if ((s.sink -= dtMs / kSinkMs) <= 0.0f) {
        s.low = s.nextLow;
        s.sink = 0.0f;
    }
    findRuns(whole);

    ledges(cv, t);
    if (!cast) return;
    const float rises = kSinkMs * (float)kCols / t.barMs;   // columns
    const int head = whole ? kCols - 1 : (int)s.head;
    if (t.lane && t.runs)
        for (int i = 0; i < Tune::kSteps;) {
            int e = i + 1;
            while (e < Tune::kSteps && t.next[e] == t.next[i]) ++e;
            const int from = i * kCols / Tune::kSteps, w = (e - i) * kCols / Tune::kSteps - 1;
            if (t.next[i] && from + 3 >= head) {
                const int n = t.next[i];
                frame(cv, kLeft + from, (int)rowOf((float)(n + octaves(n))), w, lane);
            }
            i = e;
        }

    const auto outOf = [&](const Run& r) {
        if (!r.old) return whole ? 1.0f : unit((float)(head - r.from) / rises);
        return fminf(s.sink, unit(((float)(r.from - head - kClear)) / rises + 1.0f));
    };
    const uint32_t sung = mix(lane, kPeach, 219), others = mix(mix(lane, kDusk, 128), kPeach, 219);
    uint32_t used = 0;
    int16_t* const top = gColumns.b;
    uint8_t* const loud = gColumns.pick;
    for (const bool front : {false, true})
        for (int i = 0; i < s.runs; ++i) {
            const Run& r = s.run[i];
            const float up = outOf(r);
            if (up < 0.2f) continue;
            const bool past = r.old && r.from < head * 5;   // they go dark one after another, not all in one picture
            const float lit = past ? 0.0f : 1.0f - s.rest;
            const int alpha = past ? 112 : 255 - nearest(76.0f * s.rest);
            const int seed = r.from + r.to;
            const auto stands = [&](int from, int w, uint32_t c, int bright, float light) {
                for (int k = 0; k < w; ++k) loud[k] = s.col[from + k].loud;
                house(cv, *cast, kLeft + from, top, loud, w,
                      {c, mix(c, kGlow, 97), alpha * bright >> 8, light, seed + from}, up);
            };
            if (front) {
                if (!r.old) used |= 1u << r.to % 12;
                const int w = r.end - r.from - (r.end - r.from > 8 && r.end <= head ? 2 : 1);
                if (w < 4) continue;
                for (int k = 0; k < w; ++k) {   // over seven columns, and over a short rest
                    float sum = 0.0f, n = 0.0f;
                    for (int d = -3; d <= 3; ++d)
                        if (const int c = r.from + k + d; c >= r.from && c < r.end && s.col[c].lead > 0)
                            sum += (float)s.col[c].lead, n += kSemi;
                    top[k] = (int16_t)nearest(rowOf((n > 0.0f ? sum / n : (float)r.to) + (float)r.up));
                }
                stands(r.from, w, sung, 256, lit);
                continue;
            }
            for (int v = 0; v < 2; ++v) {
                const int note = s.col[r.from + 1 < r.end ? r.from + 1 : r.from].other[v];
                const int from = r.from + 1 + nearest(6.0f * (v ? 1.0f + t.width : 1.0f - t.width));
                int w = r.end - 2 - from;
                if (!note || w < 7) continue;
                w = w < 24 ? w : 24;
                const int at = note + octaves(note), off = at - r.to - r.up;
                // an octave has the same place on the hill: it is the house's upper floor, or its lower one
                const int row = off < 3 && off > -3
                    ? (int)rowOf((float)(r.to + r.up)) + (note > r.to ? -kFloor : kFloor)
                    : (int)rowOf((float)at);
                for (int k = 0; k < w; ++k) top[k] = (int16_t)row;
                stands(from, w, others, 97 + nearest(159.0f * t.level),
                       t.level > 0.2f ? lit * (0.35f + 0.5f * t.level) : 0.0f);
            }
        }
    names(cv, t, t.runs && t.to ? t.to : 0, used);
    thread(cv, whole, s.rest);
    milo(cv, *cast, t, dtMs, whole, moves);
    moth(cv, *cast, t, dtMs, s.rest, moves.runMs);
}

}   // namespace gfx::scenes
