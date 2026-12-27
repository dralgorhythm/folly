#include "gfx/scenes/TheatrePlay.h"

#include <string.h>

namespace gfx {
namespace theatre {
namespace {

using cap::kLanes;
using scenes::nearest;
using spectrum::kPitches;
constexpr int kSpan = Heard::kSpan;
constexpr float kMore = 0.3f;                          // a tone is seen this much more than it is heard
constexpr int kMists = 3;   // the banks of REVERB
constexpr uint32_t kDusk = 0x342854, kHaze = 0xc8847c, kFarther = 0x6a4a78, kCream = 0xfffae2;

float within(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float unit(float v) { return within(v, 0.0f, 1.0f); }
float soft(float v) { v = unit(v); return v * v * (3.0f - 2.0f * v); }
int whole(float v, int lo, int hi) { const int n = nearest(v); return n < lo ? lo : n > hi ? hi : n; }
int part(float v) { return nearest(255.0f * unit(v)); }
float tall(float db, float most = 60.0f) { return most * within((db + 66.0f) / 44.0f, 0.0f, 3.0f); }   // art pixels
float share(float part, float ms) { return 1.0f - powf(1.0f - part, ms * 0.03f); }   // of the way, going `part` of it in a thirtieth of a second

// lift(), as the page draws it: LOW and HIGH move their side, and what lies in the middle hardly
float shows(const float db[kTones], float hz, const Corners& at) {
    const float a = hz / at.low, b = hz / at.high, low = 1.0f / (1.0f + a * a), high = b * b / (1.0f + b * b), mid = a * a * low / (1.0f + b * b);
    return (db[0] * low + db[1] * mid + db[2] * high) / (low + mid + high);   // count-ok: the three parts
}
bool tones(const float db[kTones]) { return fabsf(db[0]) + fabsf(db[1]) + fabsf(db[2]) > 0.01f; }   // count-ok: the three parts

// The columns whose edge is lit while part `turned` is
void lights(Stage::Paper& p, int turned, float wide, const Corners& at) {
    const int low = columnOf(at.low, wide), high = columnOf(at.high, wide), side = nearest((float)kAcross * 0.5f * fmaxf(1.0f - wide, 0.0f));
    if (turned >= 0) p.lit0 = turned == 0 ? side : turned == 1 ? low : high, p.lit1 = turned == 0 ? low : turned == 1 ? high : kAcross - side;
}

// What is kept from picture to picture, beside what was heard
struct {
    float tone[kTones] = {};   // the tone the sound that stands there was taken with
    Corners meet;              // ... and its corners
    float room = 0.0f;         // how much still rings
    float comp = 0.0f;         // the bar on its way
} gKept;

// The mix's knobs glide to where they are turned
struct Glide {
    float filter = 0.0f, tone[kTones] = {}, repeat = 0.0f, tape = 0.0f, width = 1.0f, comp = 0.0f, lengthMs = 0.0f, sun = 0.0f, into = 0.0f, main = 1.0f, up = 0.0f, sinks = 0.0f;   // `up`: the sun
    struct { int16_t gain = 0; int8_t pan = 0, fore = 0; } lane[kLanes];   // in 1/64 dB; hundredths: how far left or right, how far in front
};
Glide gGlide;
void go(float& v, float to, float way) { v += (to - v) * way; }
template <typename T>
void goBy(T& v, float to, float way) {   // (in whole numbers: at least one, so that it arrives)
    if (way <= 0.0f) return;
    const float by = (to - (float)v) * way;
    v = (T)((float)v + (fabsf(by) >= 1.0f ? truncf(by) : fabsf(to - (float)v) < 1.0f ? to - (float)v : by < 0.0f ? -1.0f : 1.0f));
}

// REPEAT and TAPE take the row itself, whatever it is made of. What they do to a column is the same in every row, so `bends` works it out once a
// picture, in the part of gColumns that no sheet of this stage reaches, and `bend` looks it up.
struct Bends {
    int from = 0, to = 0, on = 0;   // REPEAT: how many times the row stands there, how many it is on its way to, and how far on that way, 0..255; 0: once
    bool slides = false;            // TAPE
} gBends;
static_assert(kWidth >= 3 * kAcross, "gColumns: a sheet, what REPEAT reads, what TAPE reads");
constexpr int kReads = 64;   // parts of a column

void bends(uint32_t runMs) {
    Bends& to = gBends;
    to = Bends();
    if (const float much = 4.0f * fabsf(gGlide.repeat); much > 0.02f) {   // the row again and again, each as short as the slice: twice as many at each stop
        // (by threes for triplets: two thirds as long). More than eight across are needles: faster ones fall off, the later the lower
        const bool threes = gGlide.repeat < 0.0f;
        const int first = threes ? 3 : 2, most_ = threes ? 6 : 8, stop = much < 4.0f ? (int)much : 3;
        const auto across = [&](int k) { const int n = first << k; return n < most_ ? n : most_; };
        to.from = stop ? across(stop - 1) : 1;
        to.to = across(stop);
        to.on = part(soft(much - (float)stop));
        const float fall = 0.88f * unit((much - (threes ? 2.0f : 3.0f)) * (threes ? 0.5f : 1.0f));
        int16_t *const was = gColumns.a + kAcross, *const now = gColumns.b + kAcross;
        for (int x = 0; x < kAcross; ++x) {
            was[x] = (int16_t)(x * to.from % kAcross / to.from);
            now[x] = (int16_t)(uint16_t)((x * to.to % kAcross / to.to) | (255 - part(fall * (float)(x * most_ / kAcross) / (float)(most_ - 1))) << 8);
        }
    }
    if (const float tape = gGlide.tape; fabsf(tape) > 0.005f) {
        const float stops = fmaxf(-tape, 0.0f), wobbles = fmaxf(tape, 0.0f), t = (float)(runMs % 1000000u) * 0.005f, slid = 150.0f * stops * sqrtf(stops);   // FxTape::kWowHz
        int16_t *const at = gColumns.a + 2 * kAcross, *const tall_ = gColumns.b + 2 * kAcross;
        to.slides = true;
        for (int x = 0; x < kAcross; ++x) {
            const float u = (float)x * (1.0f / (float)kAcross), from = (float)x + slid + (wobbles > 0.0f ? 13.0f * wobbles * (sinf(0.045f * (float)x + t) + 0.5f * sinf(0.17f * (float)x - 1.7f * t)) : 0.0f);
            at[x] = (int16_t)((float)kReads * fminf(fmaxf(from, 0.0f), (float)kAcross - 1.02f));
            tall_[x] = (int16_t)(1024.0f * (1.0f - stops * (0.35f + 0.9f * u * (1.0f - u) + 0.35f * stops)));   // count-ok: in 1/1024
        }
    }
}

void bend(High* h) {
    int16_t* const was = gColumns.a;   // (what a sheet is drawn from: free until then)
    if (const Bends& r = gBends; r.to) {
        memcpy(was, h, kAcross * sizeof *h);
        const auto once = [&](int times, int16_t* to) {   // one of them: its peaks stay
            for (int x = 0; x * times < kAcross; ++x) {
                const int i = x * times, end = i + times < kAcross ? i + times : kAcross;
                int most = was[i];
                for (int k = i + 2; k < end; k += 2) most = was[k] > most ? was[k] : most;
                to[x] = (int16_t)most;
            }
        };
        int16_t *const a = r.from > 1 ? gColumns.b : was, *const b = gColumns.b + kAcross / 2;   // one of what it was, one of what it becomes: it stands there twice at least
        if (r.from > 1) once(r.from, a);
        once(r.to, b);
        const int16_t *const from = gColumns.a + kAcross, *const to = gColumns.b + kAcross;
        for (int x = 0; x < kAcross; ++x) {
            const uint16_t v = (uint16_t)to[x];
            h[x] = (High)(((a[from[x]] * (255 - r.on) + b[v & 255] * r.on) * (v >> 8) + 32512) / 65025);
        }
    }
    if (gBends.slides) {
        memcpy(was, h, kAcross * sizeof *h);
        const int16_t *const at = gColumns.a + 2 * kAcross, *const tall_ = gColumns.b + 2 * kAcross;
        for (int x = 0; x < kAcross; ++x) {
            const int i = at[x] / kReads, on = at[x] % kReads, v = was[i] * (kReads - on) + was[i + 1] * on;
            h[x] = (High)((v * tall_[x] + 512 * kReads) / (1024 * kReads));   // count-ok: rounded
        }
    }
}

void blur(float* a, int reach) {   // twice: near enough a bell
    float b[kSpan];
    for (int pass = 0; pass < 2; ++pass) {   // count-ok: twice
        for (int i = 0; i < kSpan; ++i) {
            float sum = 0.0f;
            for (int k = -reach; k <= reach; ++k) sum += a[i + k < 0 ? 0 : i + k < kSpan ? i + k : kSpan - 1];
            b[i] = sum / (float)(2 * reach + 1);
        }
        memcpy(a, b, sizeof b);
    }
}

// One lane on the stage: the ridge in front, and what its effects put behind it
struct Lane {
    const Heard& heard;
    const Play& p;
    Stand stand;
    const float* add = nullptr;   // dB a column, what else is done to it; may be null
    float size = 60.0f;           // art pixels for a sound of -22 dB
    float up = 0.0f;              // ... and how far it is lifted
    float press = 1.0f;           // all of it by so much: the mix's COMP
    float floor = 0.0f;           // and no lower than this: a lane that is up is there, however quiet
    float more[kTones] = {};      // the tone as it is to be seen
    bool leans = false;
    float bow = 1.0f, hot = 0.0f, echo = 0.0f, swims = 0.0f, room = 0.0f;
    const Back* rings = nullptr;
    int rail = 0;                 // the bar's row, 0: none
    bool mixed = false;           // it goes through the mix's own
    float sinks = 0.0f;           // dB: how much further down it goes between its hits than what is kept of it, so that a hit stands out
    float peak = 0.0f;
    float a[2 * kSpan] = {};
    High h[kAcross] = {}, front[kAcross] = {};

    Lane(const Heard& hd, const Play& pl) : heard(hd), p(pl) {
        if (heard.opened()) gKept.room = 0.0f, gKept.comp = p.comp;
        gKept.comp += (p.comp - gKept.comp) * share(0.5f, heard.dtMs());
        const float follows = heard.opened() ? 1.0f : heard.loud() ? unit(heard.dtMs() / 90.0f) : 0.0f;   // the sound shown is about a tenth of a second long
        bow = 1.0f - 0.6f * unit(p.dip);
        hot = unit(p.heat);
        for (int i = 0; i < kTones; ++i) {
            gKept.tone[i] += (p.tone[i] - gKept.tone[i]) * follows;
            more[i] = (1.0f + kMore) * p.tone[i];
        }
        gKept.meet.low += (p.meet.low - gKept.meet.low) * follows;
        gKept.meet.high += (p.meet.high - gKept.meet.high) * follows;
        leans = tones(more) || tones(gKept.tone);
        for (const Back& b : p.back) {
            if (b.kind == Back::Echo) echo = fmaxf(echo, b.amount);
            if (b.kind == Back::Swim) swims = fmaxf(swims, b.amount);
            if (b.kind == Back::Room && b.amount > room) room = b.amount, rings = &b;
        }
    }
    float lean(int i) const { return (leans ? shows(more, spectrum::pitchAt(2.0f * (float)i), p.meet) - lift(gKept.tone, spectrum::pitchAt(2.0f * (float)i), gKept.meet) : 0.0f) + (add ? add[i] : 0.0f); }

    void ridge(Stage& stage) {
        float extra = lean(0), next = extra;
        for (int i = 0; i < kPitches; ++i) {
            if (i & 1) next = i / 2 + 1 < kSpan ? lean(i / 2 + 1) : extra;
            else extra = next;
            const float now = heard.now(i), rest = heard.rest(i) - sinks, high = (now > rest ? now : rest) + 0.5f * (extra + (i & 1 ? next : extra));
            a[i] = tall(high, size) * (1.0f - 0.24f * sqrtf(unit(echo))) * bow;
            peak = a[i] > peak ? a[i] : peak;
        }
        float by = 1.0f, top = 200.0f;   // (over any)
        if (const float comp = gKept.comp; comp > 0.005f) {   // loud hits flatten against the bar, quiet ones come up to it
            top = 78.0f - 34.0f * comp;
            by = peak > 12.0f ? powf(top / peak, 0.92f * comp) : 1.0f;
            rail = barAt(comp, top);
            top = (float)(kBase - rail);
        }
        for (float& v : a) v = v * by * press + up * soft(v / 9.0f);
        under(a, kPitches);
        for (float& v : a) v = fminf(fmaxf(v, floor), top);
        cut(a, kPitches, stand, front);
        const int step = p.step > 1 ? p.step * kPx : 1, block = p.block > 1 ? p.block : 1;
        if (step > 1 || block > 1) for (int x = 0; x < kAcross; ++x) front[x] = (High)whole((float)((front[x - x % block] + step / 2) / step * step), 0, kTallest * kPx);
        for (int x = 1, was = front[0]; x + 1 < kAcross; ++x) {   // no notch or needle an art pixel wide
            const int at = front[x], lo = was < front[x + 1] ? was : front[x + 1], hi = was < front[x + 1] ? front[x + 1] : was;
            was = at;
            front[x] = (High)(at < lo ? lo : at > hi ? hi : at);
        }
        if (mixed) bend(front);
        const uint32_t cool = mix(kDusk, p.c, 26), body = mix(0x5c1822, cool, part(hot * sqrtf(hot)));
        Stage::Paper paper{body, mix(0xffe88c, mix(kCream, cool, 217), part(hot))};
        paper.rim = mixed ? 2 : 1;   // the sound itself: an unbroken line, but none on the flat land under it
        paper.flat = mixed ? nearest(floor) + 2 : paper.flat;
        lights(paper, p.turned, stand.wide, p.meet);
        stage.front(front, paper, hot);
    }
    // ---- behind it, from the front to the back
    void behind(Stage& stage) {
        const uint32_t far = mixed ? mix(kDusk, p.c, 26) : mix(0xd6ffaa, p.c, 97);
        if (rings) gKept.room = fmaxf(unit((peak - 14.0f) / 40.0f) * room, gKept.room * expf(-3.4f * heard.dtMs() / fmaxf(rings->ms, 200.0f)));   // (half its fall: what the eye takes for as loud)
        for (const Back& b : p.back) if (b.kind == Back::Swim && b.amount > 0.0f) swim(stage, b, far);
        for (int n = 1; n <= p.echoes; ++n) {
            if (n <= kMists) stage.keep(n);
            for (const Back& b : p.back) if (b.kind == Back::Echo && b.amount > 0.0f) echoOf(stage, b, n, far);
        }
    }
    void echoOf(Stage& stage, const Back& b, int n, uint32_t far) {   // the n-th, from 1
        const float ms = b.ms * (float)n;
        if (ms > (float)Heard::kReachMs) return;
        float left = 1.0f, loudest = 0.0f;
        for (int i = 1; i < n; ++i) left *= b.again;
        const float much = powf(unit(b.amount), 0.6f) * unit(2.5f * left) * powf(0.8f, (float)n);
        heard.past((uint32_t)ms, a);
        for (int i = 0; i < kSpan; ++i) {
            const float v = 60.0f * within((a[i] + lean(i) + 60.0f) / 40.0f, 0.0f, 3.0f) * much;
            a[i] = (v + (7.0f + 13.0f * (float)n) * soft(v / 16.0f)) * bow * press;   // the later, the higher on the stage; it comes up from under it
            loudest = v > loudest ? v : loudest;
        }
        if (loudest < 1.0f) return;
        blur(a, n);
        under(a, kSpan);
        Stand s = stand;
        s.aside = 17 * n;   // count-ok: a step to the side, in art pixels
        cut(a, kSpan, s, h);
        const uint32_t e = mix(0xff7846, mixed ? mix(kFarther, far, 40 + 45 * n) : mix(0xfcbe88, far, n == 1 ? 0 : n == 2 ? 115 : 217), nearest(64.0f * hot));
        stage.ridge(h, {e, mix(0xfffce2, e, 90 + nearest(150.0f * unit(loudest / 36.0f))), 1});
    }
    void swim(Stage& stage, const Back& b, uint32_t far) {   // a chorus: two copies beside the sound, to and fro
        for (int n = 1; n <= 2; ++n) {   // count-ok: the two copies
            heard.past(40u * (uint32_t)n, a);
            for (int i = 0; i < kSpan; ++i) a[i] = (tall(a[i] + lean(i), size) * 0.9f + 9.0f * (float)n) * soft(2.0f * b.amount) * bow * press;
            blur(a, n);
            under(a, kSpan);
            const float way = scenes::swaying(p.moves.runMs, (uint32_t)within(b.ms, 700.0f, 9000.0f), (float)n);
            Stand s = stand;
            s.aside = nearest((n == 1 ? 10.0f : -10.0f) * way);
            cut(a, kSpan, s, h);
            const uint32_t e = mix(0xfcbe88, far, 115 * (n - 1));
            stage.ridge(h, {e, mix(kPaper, e, 130)});
        }
    }
    void body(Stage& stage, float much) {   // the sound itself, slow and soft, two sheets back. They sink when something else needs the place
        for (int n = 0; n < 2 && much > 0.02f; ++n) {   // count-ok: the two
            for (int i = 0; i < kSpan; ++i) a[i] = heard.rest(2 * i) + 4.0f + lean(i);
            blur(a, n ? 5 : 3);
            for (int i = 0; i < kSpan; ++i) { const float v = tall(a[i], size); a[i] = (v * (n ? 0.62f : 0.8f) * bow + (n ? 17.0f : 9.0f) * soft(v / 9.0f)) * much; }
            under(a, kSpan);
            cut(a, kSpan, stand, h);
            const uint32_t c = n ? mix(0xeeb096, p.c, 158) : mix(0x245470, p.c, 128);
            stage.ridge(h, {c, mix(0xffecd6, c, 107)});
        }
    }
    // ---- over it. `amount`: how much mist
    void mist(Stage& stage, float amount) {
        if (amount <= 0.0f) return;
        for (int n = 1; n <= kMists; ++n) {
            const float shown = soft(3.6f * (amount - 0.26f * (float)(n - 1)) + (n == 1 ? 0.45f : n == 2 ? 0.25f : 0.0f)) * unit(4.0f * sqrtf(amount));   // thin and few, then thick and high
            if (shown < 0.05f) continue;
            for (int i = 0; i < kSpan; ++i) a[i] = heard.rest(2 * i) + (add ? add[i] : 0.0f);
            blur(a, 7);
            float loudest = -200.0f;
            for (int i = 0; i < kSpan; ++i) loudest = fmaxf(loudest, a[i]);
            for (int i = 0; i < kSpan; ++i) a[i] = (0.6f + 0.4f * shown) * (6.3f + 1.5f * gKept.room) * unit((loudest + 86.0f) / 14.0f) * (0.7f + 0.3f * unit((a[i] + 64.0f) / 26.0f));   // (a quiet lane has its mist too)
            cut(a, kSpan, {}, h);
            // More of it reaches further left and higher up the stage; it stays banks with land between them, billowed, each with a round end.
            // The strips lie apart: each ends somewhere else, and is torn, not cut.
            static constexpr float kStarts[kMists] = {0.33f, 0.26f, 0.50f}, kEnds[kMists] = {0.90f, 0.98f, 0.70f};   // count-ok: shares of the stage
            const float from = (float)kAcross * (kStarts[n - 1] - 0.3f * sqrtf(amount) - 0.14f * amount), to = (float)kAcross * (kEnds[n - 1] - 0.12f * (1.0f - amount));
            const float half = 0.5f * (to - from) * shown, middle = 0.5f * (from + to);   // it grows from its middle
            if (half < 12.0f) continue;
            const int drift = nearest(5.0f * scenes::swaying(p.moves.runMs, 9300, (float)n));
            uint8_t up[kAcross];
            for (int x = 0; x < kAcross; ++x) {
                const float at = (float)(x - drift), of = at + 77.0f * (float)n, end = half - fabsf(at - middle), in = unit(end * (1.0f / 40.0f)), tears = 4.5f * (unit(1.0f - fabsf(end - 10.0f) * 0.25f) + unit(1.0f - fabsf(end - 24.0f) * 0.2f));   // count-ok: near its ends it tears, twice
                const float torn = 1.3f * sinf(0.071f * of) + 0.9f * sinf(0.173f * of) + 0.4f * sinf(0.41f * of);
                up[x] = in > 0.0f ? (uint8_t)whole(((float)((h[x] + 1) / kPx) + torn) * in * (2.0f - in) - tears + 0.3f, 0, 10) : (uint8_t)0;   // count-ok: art pixels
            }
            stage.bank(up, kBase - 11 - nearest((9.0f + 12.0f * amount) * (float)n), n, theatre::mist(n));   // count-ok: a step up the stage, in art pixels
        }
    }
};

// What the mix's FILTER takes from a pitch, dB, with the hump its corner has
float filtered(float hz, float to) {
    if (fabsf(to) < 0.02f) return 0.0f;
    const float much = fabsf(to), corner = to < 0.0f ? 9000.0f * powf(150.0f / 9000.0f, much) : 40.0f * powf(4000.0f / 40.0f, much), r = to < 0.0f ? hz / corner : corner / hz;
    const float off = 2.0f * log2f(hz / corner);
    return -13.0f * log2f(1.0f + r * r) + 5.0f * expf(-off * off) * unit(3.0f * much);
}

}  // namespace

float lift(const float db[kTones], float hz, const Corners& at) {
    const float a = hz / at.low, b = hz / at.high, low = 1.0f / sqrtf(1.0f + a * a), high = b / sqrtf(1.0f + b * b), mid = a * low / sqrtf(1.0f + b * b);
    return (db[0] * low + db[1] * mid + db[2] * high) / (low + mid + high);   // count-ok: the three parts
}

void play(Canvas& cv, const Heard& heard, const Play& p) {
    Lane s(heard, p);
    sun(cv, unit(p.dip), 1.6f * p.pump, p.pumps);
    Stage stage(cv);
    s.ridge(stage);
    s.behind(stage);
    s.body(stage, 1.0f - unit(5.0f * (s.echo + s.swims)));
    s.mist(stage, s.room);
    sparks(cv, s.front, s.hot, p.moves.runMs);
    if (s.rail) bar(cv, s.rail, p.c, s.front);
    cats(cv, p.moves, 0.5f, heard.dtMs());
}

void openWith(const Ensemble& ten, int lane, float was[kSpan]) { for (int i = 0; i < kSpan; ++i) was[i] = ten.at(lane, i); }

void playAll(Canvas& cv, const Heard& heard, const Ensemble& ten, const Whole& w) {
    constexpr float kSinks = 4.0f;   // dB: enough to tell a hit from what is left of it, and the lane still stands beside the others
    constexpr float kSize = 44.0f, kNear = 18.0f, kRow = 5.0f, kFar = 14.0f;   // a lane's height for a sound of -22 dB, how much more the one in front has, a step up the stage
    Glide& g = gGlide;
    const float way = share(0.6f, ten.dtMs());
    go(g.filter, w.filter, way); go(g.repeat, w.repeat, way); go(g.tape, w.tape, way); go(g.width, w.width, way); go(g.comp, w.comp, way); go(g.into, w.into, way); go(g.main, w.main, way);
    for (int i = 0; i < kTones; ++i) go(g.tone[i], w.tone[i], way);
    for (int l = 0; l < kLanes; ++l) {
        goBy(g.lane[l].gain, 64.0f * fmaxf(w.lanes[l].gain, kOff), way);
        goBy(g.lane[l].pan, 100.0f * w.lanes[l].pan, way);
        goBy(g.lane[l].fore, l == w.picked ? 100.0f : 0.0f, share(0.35f, ten.dtMs()));
    }
    bends(w.play.moves.runMs);
    // LENGTH turned: one kick to see it by
    const bool turns = g.lengthMs > 0.0f && fabsf(w.lengthMs - g.lengthMs) > 0.5f;
    g.sun = turns ? g.sun + (1.0f - g.sun) * way : g.sun * expf(-ten.dtMs() / (w.lengthMs + 40.0f));
    g.lengthMs = w.lengthMs;
    const float duck = fmaxf(w.duck, 0.8f * g.sun);
    Lane s(heard, w.play);
    s.mixed = true;
    go(g.sinks, w.playing ? kSinks : 0.0f, way);
    s.sinks = g.sinks;
    float tone[kTones];
    for (int i = 0; i < kTones; ++i) tone[i] = (1.0f + kMore) * g.tone[i];
    float all[kSpan], add[kSpan];
    for (int i = 0; i < kSpan; ++i) { const float hz = spectrum::pitchAt(2.0f * (float)i); all[i] = shows(tone, hz, w.meet) + filtered(hz, g.filter); }
    s.stand.wide = g.width <= 1.0f ? 0.45f + 0.43f * g.width : 0.88f + 0.18f * (g.width - 1.0f);
    const auto stand = [&](int l) { return Stand{s.stand.wide, 0.008f * (float)g.lane[l].pan * fminf(g.width, 1.0f)}; };
    const auto adds = [&](int l) { for (int i = 0; i < kSpan; ++i) add[i] = all[i] + (float)g.lane[l].gain * (1.0f / 64.0f); };
    const auto bow = [&](int l) { return 1.0f - 0.6f * unit(w.lanes[l].pump) * duck; };

    // how tall each stands: what is nearer lifts what is behind it, and a silent lane lifts nothing
    float high[kLanes], most = 0.0f, pumped = 0.0f;
    for (int l = 0; l < kLanes; ++l) {
        high[l] = 0.0f;
        pumped = fmaxf(pumped, w.lanes[l].pump);
        const float gain = (float)g.lane[l].gain * (1.0f / 64.0f);
        float loudest = -200.0f;
        for (int i = 0; i < kSpan; i += 2) loudest = fmaxf(loudest, ten.at(l, i) + all[i]);   // (no hill is narrower)
        high[l] = tall(loudest + gain, kSize);
        most = fmaxf(most, high[l]);
    }
    const float top = 84.0f - 34.0f * g.comp;
    const int rail = g.comp > 0.005f ? barAt(g.comp, top) : 0;
    s.press = g.comp > 0.01f && most > 12.0f ? powf(top / (most + 20.0f), 0.8f * g.comp) : 1.0f;

    const float land = unit(powf(unit(g.main), 0.76f));   // (at 40 half as high)
    s.press *= land;
    const float high_ = duck * unit(w.all ? pumped : w.play.pump);
    g.up = fminf(high_, g.up + 0.5f * ten.dtMs() * 0.03f);   // a kick has it up in the second picture
    sun(cv, g.up, 1.6f * (w.all ? pumped : w.play.pump), w.play.pumps);
    Stage stage(cv);
    float rows = 0.0f;
    if (!w.all) {
        const int l = w.picked;
        adds(l);
        s.add = add;
        s.stand = stand(l);
        s.size = kSize + kNear * 0.01f * (float)g.lane[l].fore;
        for (int k = 0; k < l; ++k) s.up += kRow * soft(high[k] / 9.0f);
        s.up *= (1.0f - 0.01f * (float)g.lane[l].fore) * land;   // it comes from its place
        s.bow = bow(l);
        const float level = (float)g.lane[l].gain * (1.0f / 64.0f) - kOff;   // dB over its fader's end
        s.floor = land * (3.0f * unit(level / 3.0f) + 9.0f * unit(level / 66.0f));
        s.ridge(stage);
        s.behind(stage);
    }
    // how high lane `l` stands in each column; adds() has its fader and its tone
    const auto heights = [&](int l) {
        adds(l);
        const float bows = bow(l);
        for (int i = 0; i < kSpan; ++i) s.a[i] = tall(ten.at(l, i) + add[i], kSize) * bows;
    };
    const auto place = [&](const Stand& at) {
        under(s.a, kSpan);
        if (rail) for (int i = 0; i < kSpan; ++i) s.a[i] = fminf(s.a[i], (float)(kBase - rail));
        cut(s.a, kSpan, at, s.h);
        bend(s.h);
    };
    if (!w.all) {   // the others are one far ridge, as high as the highest of them: where it stands over the lane in front, they cover it. One by one they are in the gold layer
        float far[kSpan] = {};
        for (int l = 0; l < kLanes; ++l) {
            if (l == w.picked) continue;
            const float left = 1.0f - 0.01f * (float)g.lane[l].fore;   // the one that comes to the front is on its way out of it, and the last one on its way in
            heights(l);
            for (int i = 0; i < kSpan; ++i) far[i] = fmaxf(far[i], s.a[i] * left);
        }
        for (int k = 1; k < kMists; ++k) stage.keep(k);
        for (int i = 0; i < kSpan; ++i) s.a[i] = (far[i] + kFar * soft(far[i] / 9.0f)) * s.press;
        place(Stand{s.stand.wide, 0.0f});
        Stage::Paper paper{kFarther, 0};
        paper.rim = w.turned >= 0;
        paper.calm = true;
        lights(paper, w.turned, s.stand.wide, w.meet);
        stage.ridge(s.h, paper);
    }
    const float plain = unit(4.0f * fabsf(g.repeat));   // REPEAT's many small hills go without their light edge: it takes too long to draw
    int kept = w.all ? 0 : kMists - 1;   // a bank of mist lies between two rows: with a lane in front, before the far ridge, the last one behind it
    for (int l = 0; w.all && l < kLanes; ++l) {
        while (kept < kMists && rows > 0.9f + 1.5f * (float)kept) stage.keep(++kept);
        heights(l);
        for (int i = 0; i < kSpan; ++i) s.a[i] = (s.a[i] + kRow * rows * soft(s.a[i] / 9.0f)) * s.press;
        place(stand(l));
        const uint32_t c = mix(kHaze, mix(kDusk, w.lanes[l].c, 61), nearest(9.0f * fminf(rows, 7.0f)));   // the further back, the more evening is in it
        Stage::Paper paper{c, mix(c, mix(0xffd8a0, c, 170), part(plain))};
        paper.rim = (plain < 1.0f && rows < 5.5f) || w.turned >= 0;   // (the furthest lie in the haze: no light on them)
        lights(paper, w.turned, s.stand.wide, w.meet);
        stage.ridge(s.h, paper);
        rows += soft(high[l] / 9.0f);
    }
    while (kept < kMists) stage.keep(++kept);
    s.mist(stage, (w.all ? g.into : s.room) * sqrtf(land));
    if (!w.all) sparks(cv, s.front, s.hot, w.play.moves.runMs);
    if (s.rail && !w.all) bar(cv, s.rail, w.play.c, s.front);
    if (w.all && rail) bar(cv, rail, kGold, nullptr);
    cats(cv, w.play.moves, (float)w.picked / (float)(kLanes - 1), ten.dtMs());
}

}  // namespace theatre
}  // namespace gfx
