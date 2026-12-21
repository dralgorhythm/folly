// The demo set's harmony (D03; feel test 7's three harmony checks, demo-plan.md section 1a, design 14.7): each Ground's progression as Jordan
// approved it (T33 as amended: Ground 1 Am D Am G, 1b Am G F G, the break F G Am G, Ground 3 Am F C G), heard on the sequencer alone.
// (a) every STAB note is a tone of its bar's chord, (b) BASS's first hit of each bar is that chord's root, (c) the STAB's top voice moves by at
// most a minor third from one chord to the next (voice-led, SPREAD unchanged: a step, never a leap; Am to G shares no tone, and the voicing
// window from the lane's tonic rules out the whole-tone way down, so three semitones is the closest there). STRAY is 0 on both lanes, so nothing is exempt.
//   ctest --test-dir tests/build -R demo_harmony
#include <stdio.h>

#include <vector>

#include "app/Model.h"
#include "app/Sequencer.h"
#include "app/Transport.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kBass = 6, kStab = 7, kBars = 4, kGrounds = 4;   // the set's lanes 7 and 8; four 4-bar Grounds

struct Note { uint32_t tick; int lane, pitch; };
struct Sink : app::NoteSink {
    std::vector<Note> notes;
    int32_t n = 0;
    int32_t noteOn(const app::NoteStart& s, int) override { notes.push_back({s.tick, s.lane, s.pitch}); return n++; }
    void noteOff(int, int32_t, int) override {}
};

// Pitch classes of each bar's chord (A = 9): Am, D, F, G, C.
struct Chord { int root, pcs[3]; };
constexpr Chord kAm{9, {9, 0, 4}}, kD{2, {2, 6, 9}}, kF{5, {5, 9, 0}}, kG{7, {7, 11, 2}}, kC{0, {0, 4, 7}};
const Chord kSet[kGrounds][kBars] = {{kAm, kD, kAm, kG}, {kAm, kG, kF, kG}, {kF, kG, kAm, kG}, {kAm, kF, kC, kG}};
const char* const kNames[kGrounds] = {"loose", "build", "break", "tight"};

bool inChord(const Chord& c, int pitch) {
    const int pc = ((pitch % 12) + 12) % 12;
    return pc == c.pcs[0] || pc == c.pcs[1] || pc == c.pcs[2];
}

void checkGround(int which) {
    app::Project* pj = new app::Project;
    app::makeDemo(*pj);
    pj->grounds[0] = pj->grounds[which];   // PLAY starts on Ground 1: give it this one
    app::Transport tp;
    Sink sink;
    app::Sequencer seq(*pj, tp, sink);
    seq.setSampleRate(kRate);
    tp.playing = 1;
    tp.playGen = tp.playGen + 1;
    const uint64_t frames = (uint64_t)(kBars + 1) * 16 * kRate * 60 / 90 / 4;   // more than four bars at any of the set's tempos
    for (uint64_t f = 0; f < frames; f += 32) seq.process(32, (uint32_t)(f * 1000 / kRate));

    int firstBass[kBars], top[kBars], stabs = 0;
    for (int b = 0; b < kBars; ++b) firstBass[b] = top[b] = -1;
    for (const Note& n : sink.notes) {
        const int bar = (int)(n.tick / core::kTicksPerBar);
        if (bar >= kBars) continue;
        const Chord& c = kSet[which][bar];
        if (n.lane == kBass && firstBass[bar] < 0) firstBass[bar] = n.pitch;
        if (n.lane == kStab) {
            ++stabs;
            CHECK(inChord(c, n.pitch), "%s bar %d: STAB pitch %d is not in the chord on %d", kNames[which], bar + 1, n.pitch, c.root);
            if (n.pitch > top[bar]) top[bar] = n.pitch;
        }
    }
    for (int b = 0; b < kBars; ++b) {
        CHECK(firstBass[b] >= 0 && ((firstBass[b] % 12) + 12) % 12 == kSet[which][b].root, "%s bar %d: BASS's first hit %d, the root is %d",
              kNames[which], b + 1, firstBass[b], kSet[which][b].root);
        if (b > 0 && top[b] >= 0 && top[b - 1] >= 0)
            CHECK(top[b] - top[b - 1] <= 3 && top[b - 1] - top[b] <= 3, "%s bars %d to %d: the STAB's top voice leaps %d -> %d", kNames[which], b,
                  b + 1, top[b - 1], top[b]);
    }
    CHECK(which == 0 || stabs >= kBars * 3, "%s: the STAB sounds whole chords (%d notes)", kNames[which], stabs);   // Ground 1 has no stab
    printf("  %s: bass roots %d %d %d %d, stab notes %d\n", kNames[which], firstBass[0], firstBass[1], firstBass[2], firstBass[3], stabs);
    delete pj;
}

}  // namespace

int main() {
    for (int g = 0; g < kGrounds; ++g) checkGround(g);
    printf(fails ? "demo_harmony: %d FAILED\n" : "demo_harmony: all passed\n", fails);
    return fails ? 1 : 0;
}
