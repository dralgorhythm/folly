// Phrases from Standard MIDI Files (F05 #311, app/MidiPhrase.h): the grid, micro, gates, one note a step, degrees and chord tones, the drum
// split, the four-bar cut, and files it refuses.
#include <stdio.h>
#include <string.h>

#include "app/MidiPhrase.h"
#include "app/Theory.h"
#include "../core/Check.h"
#include "../storage/Smf.h"

#define CHECK(c) ok((c), #c " (line " DBOY_STR(__LINE__) ")")
#define DBOY_STR2(x) #x
#define DBOY_STR(x) DBOY_STR2(x)

using namespace app;

namespace {
constexpr int kDiv = 96;            // ticks a quarter: 24 a sixteenth, as the instrument's step
constexpr int kStep = kDiv / 4;
Phrase out[kMidiPhrasesMax];

int read(const std::vector<uint8_t>& f, Role kind, int key = 0, int scale = 2, const char* name = "groove") {
    MidiPhraseOpts o;
    o.kind = kind;
    o.key = key;
    o.scale = scale;
    o.id = 1000;
    o.name = name;
    return midiPhrases(f.data(), f.size(), o, out);
}
}  // namespace

int main() {
    // a lead in A minor: A4 C5 E5 G5 on the quarters, the third a tick late, the last held a whole beat; a lower note under the first
    const int A = 69;
    std::vector<smf::Note> lead = {{0, kStep, A, 100, 0}, {0, kStep, A - 12, 60, 0}, {(uint32_t)kStep * 4, kStep * 2, A + 3, 90, 0},
                                   {(uint32_t)kStep * 8 + 5, kStep, A + 7, 80, 0}, {(uint32_t)kStep * 12, kStep * 4, A + 10, 70, 0}};
    CHECK(read(smf::file(kDiv, {lead}), Role::None, 9, 2) == 1);
    const Phrase& p = out[0];
    CHECK(p.id == 1000 && p.kind == (uint8_t)Role::Lead && p.len == 16 && !strcmp(p.name, "GROOVE"));
    CHECK(stepOn(p.steps[0]) && p.steps[0].note == 0 && p.steps[0].vel == 100);   // the highest note of the step, degree 0 from A
    CHECK(p.steps[4].note == 2 && p.steps[8].note == 4 && p.steps[12].note == 6);   // C E G: degrees 2 4 6 of A minor
    CHECK(p.steps[8].micro == 5 && p.steps[4].gate == 64 && p.steps[12].gate == 127 && p.steps[0].gate == 32);   // micro in ticks; gates in 32nds
    CHECK(!stepOn(p.steps[1]) && !stepOn(p.steps[15]));
    // as a bass: the lowest note (A3), as chord tones of the I triad from it (A C E: 0 1 2, an octave up 3 4 5; G is nearest the next A: 6)
    CHECK(read(smf::file(kDiv, {lead}), Role::Bass, 9, 2) == 1);
    CHECK(out[0].kind == (uint8_t)Role::Bass && out[0].steps[0].note == 0 && out[0].steps[4].note == 4 && out[0].steps[8].note == 5 && out[0].steps[12].note == 6);
    // an off-key note snaps to the nearest scale note; RIDE asks for a HAT phrase
    CHECK(read(smf::file(kDiv, {{{0, kStep, (uint8_t)(A + 1), 100, 0}}}), Role::Lead, 9, 2) == 1 && out[0].steps[0].note == 0);
    CHECK(read(smf::file(kDiv, {{{0, kStep, 42, 100, 0}}}), Role::Ride) == 1 && out[0].kind == (uint8_t)Role::Hat);

    // a drum file on channel 10: kick, snare, hat split; a long file cut at four bars; the length in whole bars
    std::vector<smf::Note> drums;
    for (int s = 0; s < 6 * cap::kStepsPerBar; s += 4) drums.push_back({(uint32_t)(s * kStep), kStep / 2, 36, 110, 9});
    drums.push_back({(uint32_t)(4 * kStep), kStep, 38, 100, 9});
    for (int s = 0; s < 20; s += 2) drums.push_back({(uint32_t)(s * kStep), kStep / 2, 42, 70, 9});
    CHECK(read(smf::file(kDiv, {drums}), Role::None) == 3);
    CHECK(out[0].kind == (uint8_t)Role::Kick && out[1].kind == (uint8_t)Role::Snare && out[2].kind == (uint8_t)Role::Hat);
    CHECK(out[0].id == 1000 && out[1].id == 1001 && out[2].id == 1002 && !strcmp(out[0].name, "GROOVE K") && !strcmp(out[2].name, "GROOVE H"));
    CHECK(out[0].len == cap::kPhraseSteps && out[1].len == cap::kPhraseSteps && stepOn(out[0].steps[60]) && stepOn(out[1].steps[4]));
    CHECK(out[2].steps[2].note == 0 && stepOn(out[2].steps[18]));

    // the first track with notes: an empty one before it is passed over
    CHECK(read(smf::file(kDiv, {{}, lead}), Role::None, 9, 2) == 1 && out[0].steps[4].note == 2);
    // refused: not an SMF, SMPTE time, a cut-off file, no notes in four bars
    std::vector<uint8_t> f = smf::file(kDiv, {lead});
    std::vector<uint8_t> bad = f;
    bad[0] = 'X';
    CHECK(read(bad, Role::None) == 0);
    bad = f;
    bad[12] = 0xE7;
    CHECK(read(bad, Role::None) == 0);
    CHECK(read(std::vector<uint8_t>(f.begin(), f.begin() + 20), Role::None) == 0);
    CHECK(read(smf::file(kDiv, {{{(uint32_t)kStep * cap::kPhraseSteps, kStep, 60, 100, 0}}}), Role::None) == 0);
    // every phrase out is valid: sanitize leaves it as it is
    CHECK(read(smf::file(kDiv, {drums}), Role::None) == 3);
    for (int i = 0; i < 3; ++i) {
        Phrase again = out[i];
        sanitize(again);
        CHECK(!memcmp(&again, &out[i], sizeof again));
    }
    printf("midi phrases: lead degrees, bass chord tones, drum split, four-bar cut, refusals\n");
    return done();
}
