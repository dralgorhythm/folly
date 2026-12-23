// PUNCH (fx/FxPunch.h): off at the centre and bit for bit untouched there; left closes a low pass over the mix, right opens a high pass; the
// knob glides, so a jump is no click; back at the centre the mix is untouched again. REPEAT: untouched at the centre while it records; right
// loops the slice that just played (its length from the tempo and the knob's stop), rolls and lets go without a click.
#include <math.h>
#include <stdlib.h>
#include <stdio.h>

#include <vector>

#include "fx/FxPunch.h"

static int fails = 0;
static void ok(bool c, const char* what, double v) {
    printf("%s %s: %.4f\n", c ? "ok" : "FAIL", what, v);
    if (!c) ++fails;
}

constexpr float kSr = 44100.0f;
constexpr int kBlock = 32;   // count-ok: the board's block

// RMS of a sine at `hz` through the punch at `amount`, after it has settled (0.5 s), over the next 0.2 s
static double through(int amount, float hz) {
    fx::FxPunch p;
    p.prepare(kSr);
    p.set(amount, 0);
    p.reset();   // (no glide from the centre: straight to the knob)
    double s = 0;
    long n = 0;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < (int)(0.7f * kSr) / kBlock; ++b) {
        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = sinf(6.2831853f * hz * (float)(b * kBlock + i) / kSr);
        p.process(l, r, kBlock);
        if (b * kBlock > (int)(0.5f * kSr)) for (int i = 0; i < kBlock; ++i) { s += (double)l[i] * l[i]; ++n; }
    }
    return sqrt(s / (double)n) / sqrt(0.5);
}

// a signal where every sample differs (a slow sweep plus a fast one), so a looped slice can be found exactly
static float sig(long t) { return 0.4f * sinf(0.0007f * (float)t) + 0.3f * sinf(0.031f * (float)t + 0.000002f * (float)t * (float)t); }

static void repeat() {
    using R = fx::FxRepeat;
    ok(R::stopOf(0) == R::OFF && R::stopOf(10) == R::OFF && R::stopOf(-10) == R::OFF && !R::tripletOf(-10), "REPEAT: the centre is off", 0.0);
    ok(R::stopOf(-700) == R::SIXTEENTH && R::tripletOf(-700) && !R::tripletOf(700), "REPEAT: left is the same stops, as triplets", 0.0);
    ok(R::stopOf(11) == R::QUARTER && R::stopOf(400) == R::EIGHTH && R::stopOf(700) == R::SIXTEENTH && R::stopOf(1000) == R::THIRTYSECOND,
       "REPEAT: the stops run quarter to thirty-second to the right", 0.0);
    constexpr int kBpm = 120;
    const int quarter = (int)(kSr * 60.0f / kBpm), sixteenth = quarter / 4;   // count-ok: a quarter holds four sixteenths
    fx::FxPunch p;
    p.prepare(kSr);
    p.setModel(fx::FxPunch::REPEAT);
    p.setBpm(kBpm);
    p.set(0, 0);
    // 1 s at the centre: untouched, bit for bit, while it records
    const long grabAt = (long)kSr / kBlock * kBlock;
    std::vector<float> in, out;   // (compare against what went in, not sig() again: a second inlining may round its phase differently)
    bool same = true;
    long t = 0;
    float l[kBlock], r[kBlock];
    auto run = [&](long until) {
        for (; t < until; t += kBlock) {
            for (int i = 0; i < kBlock; ++i) { l[i] = r[i] = sig(t + i); in.push_back(l[i]); }
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) out.push_back(l[i]);
        }
    };
    run(grabAt);
    for (long i = 0; i < grabAt; ++i) same = same && out[(size_t)i] == in[(size_t)i];
    ok(same && !p.running(), "REPEAT at the centre: the mix is untouched (it only records)", 0.0);
    // a sixteenth: the slice that just played, then the same slice again and again
    p.set(700, 0);
    run(grabAt + 4 * sixteenth);   // count-ok: four slices
    double err = 0, per = 0;
    for (int k = R::kFade; k < sixteenth - R::kFade; ++k) err = fmax(err, fabs(out[(size_t)(grabAt + k)] - in[(size_t)(grabAt - sixteenth + k)]));
    for (int k = 0; k < sixteenth; ++k)
        per = fmax(per, fabs(out[(size_t)(grabAt + 2 * sixteenth + k)] - out[(size_t)(grabAt + sixteenth + k)]));
    ok(err < 1.0 / fx::kStore16, "REPEAT: it loops the sixteenth that just played (largest error against it)", err);
    ok(per == 0.0 && p.running(), "REPEAT: each pass of the slice is the same, seams included", per);
    // left: the sixteenth triplet, two thirds as long, from the same grab point
    p.set(-700, 0);
    run(t + 4 * sixteenth);   // count-ok: a few passes
    ok(p.running() && std::abs(p.repeat().sliceLen() - sixteenth * 2 / 3) <= 1, "REPEAT left: a sixteenth triplet (slice length)", (double)p.repeat().sliceLen());   // count-ok: a triplet is two thirds
    {
        const long a = t - 2 * p.repeat().sliceLen();
        double tp = 0;
        for (int k = 0; k < p.repeat().sliceLen(); ++k) tp = fmax(tp, fabs(out[(size_t)(a + k)] - out[(size_t)(a - p.repeat().sliceLen() + k)]));
        ok(tp == 0.0, "REPEAT left: each pass of the triplet is the same", tp);
    }
    // let go: after one fade the mix is back, bit for bit
    p.set(0, 0);
    const long back = t;
    run(back + 2 * quarter);
    same = true;
    for (long i = back + R::kFade; i < t; ++i) same = same && out[(size_t)i] == in[(size_t)i];
    ok(same && !p.running(), "REPEAT let go: the mix is back untouched after one fade", 0.0);
    // clicks: a 220 Hz sine, grab an eighth, roll down to a thirty-second, back up to a quarter, let go
    fx::FxPunch q;
    q.prepare(kSr);
    q.setModel(fx::FxPunch::REPEAT);
    q.setBpm(kBpm);
    float prev = 0.0f, maxStep = 0.0f;
    for (int b = 0; b < (int)(4.0f * kSr) / kBlock; ++b) {
        const int at[] = {0, 1000, 1400, 1800, 2200, 2600, 3000};                        // count-ok: blocks where the knob moves
        const int to[] = {0, 400, 700, 1000, 11, -700, 0};                         // count-ok: centre, 1/8, 1/16, 1/32, 1/4, 1/16T, centre
        for (int k = 0; k < 7; ++k) if (b == at[k]) q.set(to[k], 0);              // count-ok: the moves above
        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.5f * sinf(6.2831853f * 220.0f * (float)(b * kBlock + i) / kSr);
        q.process(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) { maxStep = fmaxf(maxStep, fabsf(l[i] - prev)); prev = l[i]; }
    }
    ok(maxStep < 0.05f, "REPEAT: grab, rolls, a triplet and release make no click (largest step; the sine moves 0.016)", maxStep);
}

// TAPE: nothing at the centre; left stops in the knob's note length and stays silent; right bends the pitch by no more than it says; both let go
// into the untouched mix, and nothing clicks. (A click is what a tone's own recursion cannot explain.)
struct TapeRun {
    fx::FxPunch p;
    std::vector<float> in, out;
    float hz;
    TapeRun(int bpm, float toneHz) : hz(toneHz) { p.prepare(kSr); p.setModel(fx::FxPunch::TAPE); p.setBpm(bpm); }
    void run(double sec, int amount) {
        float l[kBlock], r[kBlock];
        for (const size_t end = in.size() + (size_t)(sec * kSr); in.size() < end;) {
            p.set(amount, 0);
            for (int i = 0; i < kBlock; ++i) { l[i] = r[i] = (float)(0.5 * sin(6.283185307179586 * hz * (double)in.size() / kSr)); in.push_back(l[i]); }
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) out.push_back(l[i]);
        }
    }
    double worst(size_t from) const {   // the largest second difference: a 220 Hz tone at 0.5 makes 0.0005, a step of 1% makes 0.005
        double w = 0;
        for (size_t i = from < 2 ? 2 : from; i < out.size(); ++i) w = fmax(w, fabs((double)out[i] - 2.0 * out[i - 1] + out[i - 2]));
        return w;
    }
    bool dry(size_t from) const { for (size_t i = from; i < out.size(); ++i) if (out[i] != in[i]) return false; return true; }
};
static void tape() {
    {
        TapeRun t(120, 220.0f);
        t.run(0.5, 0);
        ok(t.dry(0) && !t.p.running(), "TAPE at the centre: the mix is untouched and nothing runs", 0.0);
        const size_t at = t.out.size();
        t.run(1.2, -200);   // a half note at 120: one second
        size_t last = at;
        for (size_t i = at; i < t.out.size(); ++i) if (t.out[i] != 0.0f) last = i;
        ok(fabs((double)(last - at) / kSr - 1.0) < 0.01, "TAPE left: a half note to stand still (s)", (double)(last - at) / kSr);
        int up = 0, down = 0;   // rising zero crossings in the first and the last third
        for (size_t i = at + 1; i < last; ++i)
            if (t.out[i - 1] < 0.0f && t.out[i] >= 0.0f) { if (i - at < (last - at) / 3) ++up; else if (i - at > (last - at) * 2 / 3) ++down; }   // count-ok: thirds
        ok(up > 4 * down && down > 0, "TAPE left: the pitch falls all the way (turns in the first third for each in the last)", (double)up / fmax(down, 1));   // count-ok: 5 to 1 on a straight fall
        const size_t back = t.out.size();
        t.run(0.3, 0);
        ok(t.dry(back + fx::FxTape::kFade) && !t.p.running(), "TAPE let go: the mix is back untouched after one fade", 0.0);
        ok(t.worst(at) < 0.003, "TAPE: the stop, the silence and letting go do not click (largest second difference)", t.worst(at));
    }
    {
        TapeRun t(120, 220.0f);
        t.run(0.1, -1000);
        const float early = t.p.tape().speed();
        t.run(0.05, -1000);
        ok(early > 0.0f && early < 0.3f && t.p.tape().speed() == 0.0f, "TAPE hard left: a sixteenth (speed after 100 ms; still by 150)", early);
    }
    {   // the longest stop there is, out of a full wobble: the head stays inside the ring
        TapeRun t(40, 220.0f);
        t.run(1.0, 1000);
        t.run(3.2, -200);
        ok(t.p.tape().speed() == 0.0f && t.p.tape().lag() < (int)(kSr * fx::FxRepeat::kMaxSec), "TAPE at 40 BPM: the longest stop fits the ring (samples behind)", t.p.tape().lag());
        ok(t.worst(0) < 0.003, "TAPE from a wobble into a stop does not click", t.worst(0));
    }
    double was = 0;
    for (const int amount : {150, 500, 1000}) {
        TapeRun t(120, 220.0f);
        t.run(1.0, amount);
        double most = 0, prev = 0;   // the pitch, from the head's distance every 10 ms
        for (int k = 0; k < 400; ++k) {   // count-ok: four seconds
            t.run(0.01, amount);
            const double lag = t.p.tape().lag();
            if (k) most = fmax(most, fabs(lag - prev) / (double)(size_t)(((size_t)(0.01 * kSr) + kBlock - 1) / kBlock * kBlock));
            prev = lag;
        }
        ok(most > was * 1.5 && most < 0.065, "TAPE right: the pitch bends, more as the knob turns, never past about a semitone", most);
        was = most;
        const size_t back = t.out.size();
        t.run(1.5, 0);
        ok(t.dry(back + (size_t)(1.4 * kSr)) && !t.p.running(), "TAPE let go from a wobble: home, and untouched", 0.0);
        ok(t.worst(0) < 0.003, "TAPE: a wobble, coming and going, does not click", t.worst(0));
    }
    ok(was > 0.035, "TAPE hard right bends it far enough to hear plainly", was);
}

// Chosen with its knob already turned (#1203): it has heard nothing yet, so the mix plays on until it has, and is never silent after. The same from TAPE,
// which wrote in the ring, from a stop, and on rolling to a longer slice at once.
static void repeatFromNothing() {
    using P = fx::FxPunch;
    for (const int before : {(int)P::FILTER, (int)P::TAPE})
        for (const int amount : {-1000, -150, 150, 700})
            for (const float rest : {0.0f, 2.0f}) {   // seconds of a stopped song first
                P p;
                p.prepare(kSr);
                p.setBpm(97);   // count-ok: any tempo
                p.setModel(before);
                p.set(-150, 0);
                float l[kBlock], r[kBlock], quietest = 1.0f, most = 0.0f;
                long t = 0;
                const auto run = [&](float seconds, float gain) {
                    const long until = t + (long)(seconds * kSr);
                    for (; t < until; t += kBlock) {
                        for (int i = 0; i < kBlock; ++i) l[i] = r[i] = gain * sig(t + i);
                        p.process(l, r, kBlock);
                        for (int i = 0; i < kBlock; ++i) most = fmaxf(most, fabsf(l[i]));
                        if (gain > 0.0f && t % (kBlock * 64) == 0) { quietest = fminf(quietest, most); most = 0.0f; }   // count-ok: the loudest of each 46 ms
                    }
                };
                run(1.0f, 1.0f);
                p.setModel(P::REPEAT);
                p.set(amount, 0);
                if (rest > 0.0f) run(rest, 0.0f);
                quietest = 1.0f; most = 1.0f;
                run(1.5f, 1.0f);
                const bool loops = p.running();
                p.set(100, 0);   // a quarter
                run(1.5f, 1.0f);
                ok(loops && quietest > 0.05f, "REPEAT chosen with the knob turned: never silent, and it loops in the end (the quietest 46 ms)", quietest);
            }
}

// REPEAT on drums: short hits on a grid with silence between them, grabbed anywhere in a step, at every stop on both sides. The loop is never the
// gap between two hits, never far over the mix, starts in time, and an unlucky moment sounds like a lucky one.
static void repeatOnHits() {
    using R = fx::FxRepeat;
    constexpr int kBpm = 120, kStep = (int)(kSr * 60.0f / kBpm) / 4;   // count-ok: four steps a beat
    double least = 1e9, most = 0.0, late = 0.0;
    for (const int knob : {11, 400, 700, 1000, -11, -400, -700, -1000})
        for (int part = 0; part < 8; ++part) {   // count-ok: eighths of a step
            fx::FxPunch p;
            p.prepare(kSr);
            p.setModel(fx::FxPunch::REPEAT);
            p.setBpm(kBpm);
            p.set(0, 0);
            const long grab = 24L * kStep + part * kStep / 8;   // count-ok: a bar and a half in
            std::vector<float> out;
            double mix = 0.0;
            for (long t = 0; t < grab + 16L * kStep; t += kBlock) {   // count-ok: a bar of the loop
                float l[kBlock], r[kBlock];
                if (t >= grab && t < grab + kBlock) p.set(knob, 0);
                for (int i = 0; i < kBlock; ++i) {
                    const long at = t + i, step = at / kStep, in = at % kStep;
                    if (!in) p.hit(i);
                    const float a = step % 4 == 0 ? 0.8f : 0.2f;   // count-ok: a kick on the beat, hats between
                    l[i] = r[i] = in < 1500 ? a * sinf(6.2831853f * (step % 4 ? 3000.0f : 80.0f) * (float)in / kSr) * expf(-(float)in / 400.0f) : 0.0f;   // count-ok: 34 ms
                    if (at >= 8L * kStep && at < 24L * kStep) mix += (double)l[i] * l[i];   // count-ok: the bar before
                }
                p.process(l, r, kBlock);
                out.insert(out.end(), l, l + kBlock);
            }
            mix /= 16.0 * kStep;
            const long from = grab + 8L * kStep;
            const int len = p.repeat().sliceLen();
            double loop = 0.0;
            for (int i = 0; i < len; ++i) loop += (double)out[(size_t)(from + i)] * out[(size_t)(from + i)] / len;
            const double db = 10.0 * log10(loop / mix + 1e-12);
            least = fmin(least, db);
            most = fmax(most, db);
            if (knob > 0) {   // straight: each hit starts on the grid the song was on (32nds at the shortest)
                int quiet = 0, onset = -1;
                for (int i = 0; i < 2 * len && onset < 0; ++i) {
                    if (fabsf(out[(size_t)(from + i)]) < 0.002f) ++quiet;
                    else if (quiet > 400) onset = i;   // count-ok: a gap no wave of these leaves
                    else quiet = 0;
                }
                const int grid = kStep / 2, off = (int)((from + onset) % grid);
                if (onset >= 0) late = fmax(late, off > grid / 2 ? grid - off : off);
            }
        }
    ok(least > -9.0, "REPEAT on hits: the quietest loop against the mix, dB", least);
    ok(most < 3.0, "REPEAT on hits: the loudest", most);
    ok(late < 0.004 * kSr, "REPEAT on hits: the loop plays in time (samples off the grid)", late);
}

int main() {
    repeatFromNothing();
    repeatOnHits();
    {   // centre: untouched, bit for bit, and nothing runs
        fx::FxPunch p;
        p.prepare(kSr);
        p.set(0, 500);
        float l[kBlock], r[kBlock];
        bool same = true;
        for (int b = 0; b < 100; ++b) {   // count-ok: blocks
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.3f * sinf(0.01f * (float)(b * kBlock + i));
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) same = same && l[i] == 0.3f * sinf(0.01f * (float)(b * kBlock + i)) && r[i] == l[i];
        }
        ok(same && !p.running(), "at the centre the mix is untouched and nothing runs", 0.0);
    }
    const double lpHi = through(-700, 5000.0f), lpLo = through(-700, 80.0f), hpLo = through(700, 80.0f), hpHi = through(700, 5000.0f);
    ok(lpHi < 0.05 && lpLo > 0.9, "left: a low pass (5 kHz gone, 80 Hz kept)", lpHi);
    ok(hpLo < 0.05 && hpHi > 0.9, "right: a high pass (80 Hz gone, 5 kHz kept)", hpLo);
    {   // a jump of the knob glides: no sample step on a DC-free signal beyond what the signal itself makes; back at the centre, untouched
        fx::FxPunch p;
        p.prepare(kSr);
        p.set(0, 0);
        float l[kBlock], r[kBlock], prev = 0.0f, maxStep = 0.0f;
        bool back = true;
        for (int b = 0; b < (int)(2.0f * kSr) / kBlock; ++b) {
            if (b == 100) p.set(-1000, 0);   // count-ok: hard left after ~70 ms
            if (b == 1500) p.set(0, 0);      // count-ok: back to the centre after ~1.1 s
            for (int i = 0; i < kBlock; ++i) l[i] = r[i] = 0.5f * sinf(6.2831853f * 220.0f * (float)(b * kBlock + i) / kSr);
            const float in0 = l[0];
            p.process(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) { maxStep = fmaxf(maxStep, fabsf(l[i] - prev)); prev = l[i]; }
            if (b > 1900) back = back && l[0] == in0 && !p.running();   // count-ok: after the glide and the tail
        }
        ok(maxStep < 0.04f, "a jump of the knob glides: the largest sample step (a 220 Hz sine moves 0.016)", maxStep);
        ok(back, "back at the centre: untouched again, and nothing runs", 0.0);
    }
    repeat();
    tape();
    printf("%s fx_punch\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
