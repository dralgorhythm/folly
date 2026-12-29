// A lane that stays open (engines/Live.h on ALWAYS) in the whole instrument: what it plays with and without steps, the
// hits on top of it, mute and stop. The engine alone: tests/engines/test_live.cpp.
#include "LivePlayer.h"

namespace {
void always() {
    Player p;
    p.run(0.2);
    ok(p.loud(p.out.size() - 4000, 4000) < -100, "ON STEPS is silent without a step");
    p.knob(live::PLAYS) = live::ALWAYS;
    p.inst->lookEverywhere(true);
    p.run(0.5);
    size_t at = p.out.size() - 8000;
    ok(p.like(at, (long)at, 1, 4000) > 0.99,
       "ALWAYS plays what comes in, stopped, with no delay: " + std::to_string(p.like(at, (long)at, 1, 4000)));
    p.knob(live::WHEN) = live::BEAT;
    p.run(1.0);
    at = p.out.size() - 8000;
    ok(p.like(at, (long)at - kBeat, 1, 4000) > 0.99,
       "BACK, a beat: " + std::to_string(p.like(at, (long)at - kBeat, 1, 4000)));
    p.pj->sounds[kLane].mute = 1;
    p.run(0.3);
    ok(p.loud(p.out.size() - 4000, 4000) < -100, "muted");
    p.pj->sounds[kLane].mute = 0;
    p.run(0.3);
    at = p.out.size() - 8000;
    ok(p.like(at, (long)at - kBeat, 1, 4000) > 0.99, "and back");
    p.inst->stopAllSound();
    p.run(0.3);
    at = p.out.size() - 8000;
    ok(p.like(at, (long)at - kBeat, 1, 4000) > 0.99, "open again after all sound was stopped");
}

// STOP while nothing plays shuts it; M works between the steps, with LANDS on the bar
void byHand() {
    Player p;
    p.run(0.3);
    ok(!p.tp->staysOpen, "ON STEPS nothing stays open");
    p.knob(live::PLAYS) = live::ALWAYS;
    p.inst->lookEverywhere(true);
    p.run(0.5);
    ok(p.tp->staysOpen == 1 << kLane, "Folly says which lane stays open");
    p.tp->shut = p.tp->staysOpen;
    p.run(0.3);
    ok(p.loud(p.out.size() - 4000, 4000) < -100 && p.tp->staysOpen, "shut by STOP, and still one that stays open");
    p.play();
    p.run(0.3);
    ok(p.loud(p.out.size() - 4000, 4000) > -40, "PLAY opens it");
    p.run(0.2);
    const auto flip = [&] {
        p.tp->landings.push(core::Landing{core::LandKind::MuteFlip, core::LandGrid::Bar, kLane, 0, 1});
        p.tp->muteFlips[kLane] = 1;
        p.run(0.02);
    };
    flip();
    ok(p.pj->sounds[kLane].mute == 1, "M shuts it at once, in the middle of a bar");
    p.run(0.3);
    ok(p.loud(p.out.size() - 4000, 4000) < -100, "and its sound ends");
    flip();
    ok(p.pj->sounds[kLane].mute == 0, "M opens it at once");
}

void onSteps() {
    Player p;
    p.step(0, {});
    p.step(4, {{live::WHEN, live::BEAT}});
    p.step(8, {{live::REVERSE, 1}, {live::WHEN, live::STEP}});
    p.step(12, {{live::WHEN, live::BAR}});
    p.run(3.0);
    p.play();
    p.run(4.2);
    // the first sound after PLAY
    size_t zero = 3 * kRate - 200;
    while (fabsf(p.out[zero]) < 1e-3f) ++zero;
    const long t = (long)zero + 4 * kBeat;   // the second bar
    const int n = 3000;
    const auto best = [&](long at, long from, int dir) {
        double b = 0;
        for (long d = -40; d <= 40; ++d) b = std::max(b, p.like((size_t)at + 400, from + d + dir * 400, dir, n));
        return b;
    };
    ok(best(t, t, 1) > 0.98, "a step plays now: " + std::to_string(best(t, t, 1)));
    ok(best(t + kBeat, t, 1) > 0.98, "a step plays the beat before: " + std::to_string(best(t + kBeat, t, 1)));
    ok(best(t + 2 * kBeat, t + 2 * kBeat, -1) > 0.98,
       "a step plays backwards: " + std::to_string(best(t + 2 * kBeat, t + 2 * kBeat, -1)));
    ok(best(t + 3 * kBeat, t - kBeat, 1) > 0.98,
       "a step plays the bar before: " + std::to_string(best(t + 3 * kBeat, t - kBeat, 1)));
    ok(p.loud((size_t)t + kBeat / 2, 4000) < -60,
       "silent between the steps: " + std::to_string(p.loud((size_t)t + kBeat / 2, 4000)));
}

void throws() {   // a step on an open lane turns that moment, then it goes on
    Player p;
    p.knob(live::PLAYS) = live::ALWAYS;
    p.step(4, {{live::WHEN, live::BEAT}});
    p.run(1.0);
    p.play();
    const size_t from = p.out.size();
    p.run(4.0);
    int now = 0, before = 0, neither = 0;
    for (size_t at = from + 2 * kBeat; at + 512 < p.out.size(); at += 512) {
        const bool a = p.like(at, (long)at, 1, 512) > 0.9, b = p.like(at, (long)at - kBeat, 1, 512) > 0.9;
        now += a, before += b, neither += !a && !b;
    }
    ok(before >= 7 && now > 200 && neither < 12,
       "throws: now " + std::to_string(now) + ", the beat before " + std::to_string(before) + ", neither " +
           std::to_string(neither));
}

void shut() {
    Player p;
    p.knob(live::PLAYS) = live::ALWAYS;
    p.inst->lookEverywhere(true);
    p.run(0.5);
    float usual = 0, most = 0;
    p.plugged = [](uint32_t t) { return 0.3f * sinf((float)(t % 44100) * 0.0313399f); };
    p.run(1.0);
    for (size_t i = p.out.size() - 9000; i < p.out.size(); ++i) usual = std::max(usual, fabsf(p.out[i] - p.out[i - 1]));
    const size_t at = p.out.size();
    p.pj->sounds[kLane].mute = 1;
    p.run(0.3);
    for (size_t i = at; i < p.out.size(); ++i) most = std::max(most, fabsf(p.out[i] - p.out[i - 1]));
    ok(most < 1.5f * usual, "a mute doesn't click: " + std::to_string(most) + " against " + std::to_string(usual));
    p.pj->sounds[kLane].mute = 0;
    p.run(0.3);
    p.knob(live::PLAYS) = live::ON_STEPS;
    p.run(0.5);
    ok(p.loud(p.out.size() - 4000, 4000) < -100, "ALWAYS, then ON STEPS: shut");
}

float kit(uint32_t t) {   // a tock on the third beat, then a quiet noise
    const int in = (int)t - 3 * kBeat;
    if (in < 0 || in > kRate / 5) return t > 4 * kBeat ? 0.1f * white(t) : 0.0f;
    const float x = (float)in / kRate;
    return 0.6f * expf(-15 * x) * sinf(6.2832f * 700 * x);
}

void onTop() {
    Player p;
    p.plugged = [](uint32_t t) { return t < (uint32_t)(4 * kBeat) ? kit(t) : 0.0f; };
    p.knob(live::PLAYS) = live::ALWAYS;
    p.inst->lookEverywhere(true);
    p.run(2.5);
    ok(p.strip.marks() == 1, "one sound: " + std::to_string(p.strip.marks()));
    // what is under it goes on being the input: too soft for a mark
    p.plugged = [](uint32_t t) { return 0.004f * white(t); };
    p.run(0.5);
    double g = 0;
    const size_t quiet = p.out.size() - 8000;
    {
        double xy = 0, xx = 0;
        for (size_t i = quiet; i < p.out.size(); ++i) xy += p.in[i] * p.out[i], xx += p.in[i] * p.in[i];
        g = xy / xx;
    }
    ok(p.like(quiet, (long)quiet, 1, 8000) > 0.999, "the input alone before it");
    p.step(4, {{live::WHEN, live::HIT1}});
    p.step(6, {{live::WHEN, live::HIT1}});
    p.play();
    const size_t t0 = p.out.size();
    p.run(1.5);
    // less the input, what is left is the sound, struck twice, and nothing else
    std::vector<float> rest(p.out.begin() + (long)t0, p.out.end());
    for (size_t i = 0; i < rest.size(); ++i) rest[i] -= (float)g * p.in[t0 + i];
    const auto hears = [&](int step) {
        double best = 0;
        for (long d = -300; d <= 300; ++d) {
            double xy = 0, xx = 1e-12, yy = 1e-12;
            for (int i = 400; i < 3000; ++i) {
                const double x = p.in[(size_t)(3 * kBeat + i + d)], y = rest[(size_t)(step * kBeat / 4 + i)];
                xy += x * y, xx += x * x, yy += y * y;
            }
            best = std::max(best, xy / sqrt(xx * yy));
        }
        return best;
    };
    ok(hears(4) > 0.99, "the last sound on top: " + std::to_string(hears(4)));
    ok(hears(6) > 0.99, "and again: " + std::to_string(hears(6)));
    double left = 0;
    for (int i = 0; i < 3 * kBeat / 4; ++i) left = std::max(left, (double)fabsf(rest[(size_t)i]));
    ok(left < 1e-4, "before it the open sound wasn't touched: " + std::to_string(left));
}

void unfed() {   // nobody listens: silence, never the last block over and over
    Player p;
    p.knob(live::PLAYS) = live::ALWAYS;
    p.inst->lookEverywhere(true);
    p.run(0.5);
    p.fed = false;
    p.run(0.3);
    ok(p.loud(p.out.size() - 4000, 4000) < -100,
       "nobody feeds the strip: " + std::to_string(p.loud(p.out.size() - 4000, 4000)));
    p.fed = true;
    p.run(0.3);
    const size_t at = p.out.size() - 8000;
    ok(p.like(at, (long)at, 1, 8000) > 0.99, "and on again");
}

void anything() {
    Player p;
    uint32_t r = 7;
    const auto dice = [&](int n) { return (int)(((r = r * 1664525u + 1013904223u) >> 8) % (uint32_t)n); };
    for (int s = 0; s < 16; s += 1 + dice(3))
        p.step(s, {{live::WHEN, dice(live::kWhens)}, {live::TUNE, dice(481) - 240}, {live::REVERSE, dice(2)}},
               dice(12));
    p.play();
    for (int i = 0; i < 600; ++i) {
        const int k = dice(live::kParams);
        const core::ParamDef& d = live::kDesc.params[k];
        p.knob(k) = (int16_t)(d.lo + dice(d.hi - d.lo + 1));
        p.inst->lookEverywhere(true);
        if (dice(12) == 0) p.pj->sounds[kLane].mute ^= 1;
        if (dice(20) == 0) p.tp->playing = !p.tp->playing;
        if (dice(30) == 0) p.inst->stopAllSound();
        if (dice(30) == 0) setEngine(*p.pj, kLane, dice(2) ? core::unit::Live : core::unit::Drum, engines::paramsOf);
        if (dice(30) == 0) p.fed = !p.fed;
        p.run(0.02 * (1 + dice(6)));
        float most = 0;
        for (float x : p.out) most = std::max(most, fabsf(x));
        if (!(most <= 1.0f)) return ok(false, "anything goes: " + std::to_string(most));
        p.out.clear();
        p.in.clear();
    }
    ok(p.inst->voicesGone() == 0, "anything goes");
}

// An effect that plays the lane's steps, on a lane that was a drum before it was LIVE
void itsNotes() {
    for (const Role role : {Role::Kick, Role::Perc, Role::Lead}) {
        Player p;
        p.knob(live::PLAYS) = live::ALWAYS;
        p.pj->sounds[kLane].role = (uint8_t)role;
        p.pj->sounds[kLane].slots.rec[0].effect = core::unit::LaneSinger;
        p.step(0, {}, 0);
        p.inst->lookEverywhere(true);
        p.play();
        p.run(0.3);
        const int low = p.inst->effects().lanes().notes(kLane)[0];
        p.step(4, {}, 3);
        p.inst->lookEverywhere(true);
        p.run(0.5);
        const int high = p.inst->effects().lanes().notes(kLane)[0];
        ok(low > 0 && high > low,
           std::string(roleDesc((uint8_t)role).name) +
               ": its effects get the notes of its steps: " + std::to_string(low) + ", then " + std::to_string(high));
    }
}
}   // namespace

int main() {
    always();
    byHand();
    onSteps();
    throws();
    shut();
    onTop();
    unfed();
    itsNotes();
    anything();
    printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
