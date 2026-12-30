// NEXT PART (app/NextPart.h): every Starter, every part, several takes. Whether one would keep it is for the ear.
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/NextPart.h"
#include "app/Roles.h"
#include "app/Starters.h"
#include "engines/Registry.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

namespace {

constexpr int kFrom = 0, kTo = 5, kTakes = 8;
const char* const kNames[kNextParts] = {"chorus", "breakdown", "drop", "bridge"};

bool same(const Ground& a, const Ground& b) { return !memcmp((const void*)&a, (const void*)&b, sizeof a); }

// At the Ground's own ENERGY, a phrase's too. A world's are not counted.
double hits(const Project& pj, const Ground& g, int l) {
    const LaneHead& h = g.lanes[l];
    if (heardFrom(h) == SRC_FOLLOW || !ownSounds(h) || pj.sounds[l].engine == core::kNoUnit) return 0;
    const Phrase* ph = heardFrom(h) == SRC_PHRASE ? phraseAt(pj, h.phrase) : nullptr;
    if (heardFrom(h) == SRC_PHRASE && !ph) return 0;
    int n = 0;
    const int steps = 4 * cap::kStepsPerBar;
    for (int p = 0; ph && h.len && p < steps; ++p) n += stepOn(ph->steps[p % h.len % ph->len]);
    const uint8_t rate = ownRate(h);   // a lane's SPEED
    const int own = rate == PR_HALF ? steps / 2 : rate == PR_DOUBLE ? 2 * steps : steps;
    for (int p = 0; !ph && h.len && p < own; ++p) {
        const int i = p % h.len;
        n += stepPlays(g, l, i, false) && energyLo(stepAt(g, l, i)) <= g.rest && energyHi(stepAt(g, l, i)) >= g.rest;
    }
    return n / 4.0;
}
double hits(const Project& pj, const Ground& g) {
    double n = 0;
    for (int l = 0; l < cap::kLanes; ++l) n += hits(pj, g, l);
    return n;
}
uint32_t degrees(const Ground& g) {
    uint32_t m = 0;
    for (int i = 0; i < g.prog.length; ++i) m |= 1u << g.prog.slots[i].degree;
    return m;
}

int held = 0;   // breakdowns with a bass on such a sound
void starter(const StarterDef& s) {
    static Project pj;
    static Ground was, first;
    const std::string who = std::string(s.name) + ": ";
    makeFactoryProject(1, pj);
    ok(dealStarter(pj, s.card, 0, true), who + "deals");
    was = pj.grounds[kFrom];
    const double home = hits(pj, was);
    int fresh = 0;
    for (int k = 0; k < kNextParts; ++k) {
        const NextPart part = (NextPart)k;
        const std::string what = who + kNames[k] + " ";
        int others = 0;
        for (int take = 0; take < kTakes; ++take) {
            Ground& g = pj.grounds[kTo];
            memset((void*)&g, 0x55, sizeof g);
            ok(makePart(pj, kFrom, kTo, part, (uint32_t)take), what + "is made");
            ok(same(pj.grounds[kFrom], was), what + "leaves its Ground alone");
            static Ground once, clean;
            once = g;
            makePart(pj, kFrom, kTo, part, (uint32_t)take);
            ok(same(once, g), what + "is the same again");
            clean = g;
            sanitize(clean);
            ok(same(clean, g), what + "is a Ground a file may hold");
            if (!take) first = g;
            else others += !same(first, g);

            ok(!memcmp(g.worlds, was.worlds, sizeof g.worlds), what + "keeps the worlds");
            ok(g.bpm == was.bpm && g.swing == was.swing && g.bars % was.bars == 0,
               what + "keeps tempo, swing and the bar count's sense");
            ok(!same(g, was), what + "is not the Ground it came from");
            ok(!groundEmpty(pj, g), what + "sounds");
            const double now = hits(pj, g);
            const uint32_t shared = degrees(g) & degrees(was);
            if (part == NextPart::Chorus) {
                ok(g.rest > was.rest || was.rest == EN_PEAK, what + "rests higher");
                ok(__builtin_popcount(shared) * 2 >= __builtin_popcount(degrees(was)),
                   what + "has half the song's chords");
                ok(now >= home * 0.9,
                   what + "is as busy, but for the tune's rests: " + std::to_string(now) + " of " +
                       std::to_string(home));
            }
            if (part == NextPart::Breakdown) {
                ok(g.rest == EN_BREAK, what + "rests at BREAK");
                ok(now <= std::max(home * 0.6, 4.0),
                   what + "lets most of the hits go: " + std::to_string(now) + " of " + std::to_string(home));
                bool tune = false;
                for (int l = 0; l < cap::kLanes; ++l)
                    tune = tune || (roleDesc(pj.sounds[l].role).group >= RoleGroup::Harmony && lanePlaysOn(pj, g, l));
                for (int l = 0; tune && l < cap::kLanes; ++l)
                    if ((Role)pj.sounds[l].role == Role::Kick) ok(!hits(pj, g, l), what + "has no kick");
            }
            // A bass that goes on sounding is let down, so that the drop is louder than what it follows.
            if (part == NextPart::Breakdown)
                for (int l = 0; l < cap::kLanes; ++l) {
                    if ((Role)pj.sounds[l].role != Role::Bass || heardFrom(g.lanes[l]) != SRC_STEPS) continue;
                    int defs = 0, loudest = 0, shortest = 127 * kGatePerStep;
                    bool sustains = false;
                    const core::ParamDef* d = engines::paramsOf(pj.sounds[l].engine, &defs);
                    const bool struck = defs && d[defs - 1].show == core::Display::MsRings;
                    for (int i = 0; i < defs && !struck; ++i)
                        sustains = sustains || (!strcmp(d[i].name, "SUSTAIN") && pj.sounds[l].params[i] > 0);
                    for (int i = 0; i < g.lanes[l].len; ++i)
                        if (const StepCore& st = stepAt(g, l, i); stepOn(st)) {
                            loudest = std::max(loudest, (int)st.vel);
                            shortest = std::min(shortest, (int)gateLen(st.gate));
                        }
                    // as heard
                    const bool shorter = heardFrom(was.lanes[l]) == SRC_STEPS &&
                        gateLen(was.lanes[l].gate) * (ownRate(was.lanes[l]) == PR_HALF ? 2 : 1) < 4 * kGatePerStep;
                    if (sustains && shorter && loudest && shortest >= 8 * kGatePerStep) {
                        ++held;
                        ok(loudest <= 64, what + "holds its bass softly: " + std::to_string(loudest));
                    }
                }
            if (part == NextPart::Drop) {
                ok(g.rest >= EN_LIFT, what + "rests high");
                for (int l = 0; l < cap::kLanes; ++l)
                    if ((Role)pj.sounds[l].role == Role::Kick && hits(pj, was, l) > 0)
                        ok(hits(pj, g, l) >= hits(pj, was, l), what + "keeps every kick");
            }
            // Only four of HARM MIN's chords are neither diminished nor augmented: a song on all of them has no other
            // to turn to. I, IV, V, VI
            const bool allFour = !strcmp(kScales[pj.scale].name, "HARM MIN") && (degrees(was) & 0x39) == 0x39;
            if (part == NextPart::Bridge && degrees(was) != degrees(g) && !allFour)
                ok(degrees(g) & ~degrees(was), what + "brings a chord the song has not had");
        }
        fresh += others > 0;
    }
    // sliced recordings alone (Loud Mouth), or a held chord over a bass (Fault Line), leave no tune to write anew
    bool tune = false;
    for (int l = 0; l < s.nLanes; ++l)
        tune = tune ||
            ((Role)pj.sounds[l].role == Role::Lead && lanePlaysOn(pj, was, l) &&
             Harmony::followOf(was.lanes[l], pj.sounds[l].role) != Follow::Free);
    ok(fresh >= 2 || s.nLanes < 4 || !tune, who + "another take is another part");
}

// `at` in half steps.
struct Heard {
    int at, note, vel;
    bool operator==(const Heard& o) const { return at == o.at && note == o.note && vel == o.vel; }
};
// positions, as the lane counts them: app/Spelling.h
std::vector<Heard> heard(const Project& pj, const Ground& g, int l) {
    std::vector<Heard> out;
    const LaneHead& h = g.lanes[l];
    const uint32_t steps = (uint32_t)g.bars * cap::kStepsPerBar;
    for (uint32_t at = 0; at < 8u * cap::kStepsPerBar; ++at) {
        OwnPlace o;
        if (!ownPlace(ownRate(h), at / 2 % steps, at / 2 / steps, steps, (int)(at & 1), o)) continue;
        const int i = (int)(o.place % h.len);
        if (stepPlays(g, l, i, false))
            out.push_back({(int)at, stepNotch(pj, g, l, stepAt(g, l, i)), stepAt(g, l, i).vel});
    }
    return out;
}
// So that it sounds the same at SPEED `rate`. False: that can't be written.
bool rewrite(const Project& pj, Ground& g, int l, uint8_t rate) {
    static Ground was;
    was = g;
    LaneHead& h = g.lanes[l];
    const bool twice = rate == PR_DOUBLE;
    if (heardFrom(h) != SRC_STEPS || ownRate(h) != PR_NORMAL || h.len % 2 || (twice && h.len * 2 > cap::kMaxSteps))
        return false;
    for (int i = 1; !twice && i < h.len; i += 2)
        if (stepOn(stepAt(g, l, i))) return false;
    clearLaneLocks(g, l);
    for (int i = 0; i < cap::kMaxSteps; ++i) freshStep(stepAt(g, l, i), h.gate);
    for (int i = 0; i < h.len; ++i) {
        const StepCore& from = stepAt(was, l, i);
        if (!stepOn(from)) continue;
        const int to = twice ? 2 * i : i / 2;
        StepCore& s = stepAt(g, l, to);
        s = from;
        s.gate = gateOf(twice ? gateLen(from.gate) * 2 : gateLen(from.gate) / 2);
        s.micro = 0;
        int first = 0;
        const int n = findLocks(was, stepPos(l, i), &first);
        for (int k = 0; k < n; ++k) setLock(g, stepPos(l, to), was.locks[first + k].key, was.locks[first + k].value);
    }
    h.len = (uint8_t)(twice ? h.len * 2 : h.len / 2);
    setStepRate(h, rate);
    return heard(pj, was, l) == heard(pj, g, l);
}

int respelt[2] = {};   // the lanes tried at HALF and at DOUBLE
// Whatever SPEED it is written at.
void speeds(const StarterDef& s) {
    static Project pj, other;
    makeFactoryProject(1, pj);
    dealStarter(pj, s.card, 0, true);
    for (int l = 0; l < cap::kLanes; ++l)
        if (heardFrom(pj.grounds[kFrom].lanes[l]) == SRC_EUCLID) laneToSteps(pj.grounds[kFrom], l);
    for (int l = 0; l < cap::kLanes; ++l)
        for (const uint8_t rate : {PR_HALF, PR_DOUBLE}) {
            if (!lanePlaysOn(pj, pj.grounds[kFrom], l)) continue;
            other = pj;
            if (!rewrite(other, other.grounds[kFrom], l, rate)) continue;
            ++respelt[rate == PR_DOUBLE];
            for (int k = 0; k < kNextParts; ++k)
                for (uint32_t take = 0; take < 2; ++take) {
                    makePart(pj, kFrom, kTo, (NextPart)k, take);
                    makePart(other, kFrom, kTo, (NextPart)k, take);
                    for (int m = 0; m < cap::kLanes; ++m) {
                        const std::vector<Heard> a = heard(pj, pj.grounds[kTo], m),
                                                 b = heard(other, other.grounds[kTo], m);
                        ok(a == b,
                           std::string(s.name) + ": " + kNames[k] + " with lane " + std::to_string(l) +
                               (rate == PR_HALF ? " at HALF" : " at DOUBLE") + ", lane " + std::to_string(m) +
                               " plays " + std::to_string(b.size()) + " hits in four bars, not the same " +
                               std::to_string(a.size()));
                    }
                }
        }
}

}   // namespace

int main() {
    for (const StarterDef& s : kStarters) starter(s);
    for (const StarterDef& s : kStarters) speeds(s);
    ok(respelt[0] > 0 && respelt[1] > 0, "some lanes are written at HALF, some at DOUBLE");
    printf("lanes written at another SPEED: %d at HALF, %d at DOUBLE\n", respelt[0], respelt[1]);
    ok(held > 0, "some breakdown holds a bass");

    static Project pj;
    static Ground was;
    makeFactoryProject(1, pj);
    dealStarter(pj, kStarters[0].card, 0, true);
    was = pj.grounds[kFrom];
    ok(!makePart(pj, kFrom, kFrom, NextPart::Drop, 0) && same(was, pj.grounds[kFrom]), "never over itself");
    makeGround(pj.grounds[3]);
    was = pj.grounds[kTo];
    ok(!makePart(pj, 3, kTo, NextPart::Drop, 0) && same(was, pj.grounds[kTo]),
       "nothing from an empty Ground, and nothing changes");

    std::mt19937 dice(7);
    for (int n = 0; n < 3000; ++n) {
        Ground& g = pj.grounds[kFrom];
        uint8_t* b = (uint8_t*)&g;
        for (size_t i = 0; i < sizeof g; ++i) b[i] = (uint8_t)dice();
        sanitize(g);
        pj.scale = (uint8_t)(dice() % kScaleCount);
        pj.key = (uint8_t)(dice() % 12);
        for (Sound& s : pj.sounds) {
            s.role = (uint8_t)(dice() % kRoleCount);
            s.mute = dice() % 4 == 0;
        }
        was = g;
        for (int k = 0; k < kNextParts; ++k) {
            if (!makePart(pj, kFrom, kTo, (NextPart)k, dice())) continue;
            static Ground clean;
            clean = pj.grounds[kTo];
            sanitize(clean);
            if (!same(clean, pj.grounds[kTo]) || !same(was, g)) {
                size_t at = 0;
                while (at < sizeof clean && ((const uint8_t*)&clean)[at] == ((const uint8_t*)&pj.grounds[kTo])[at])
                    ++at;
                ok(false,
                   "random Ground " + std::to_string(n) + ", " + kNames[k] + ": byte " + std::to_string(at) +
                       " is not what a file may hold");
                break;
            }
        }
        ++checks;
    }
    printf("next_part: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
