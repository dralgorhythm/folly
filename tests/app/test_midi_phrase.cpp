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
PhraseChords chords;

int read(const std::vector<uint8_t>& f, Role kind, int key = 0, int scale = 2, const char* name = "groove") {
    MidiPhraseOpts o;
    o.kind = kind;
    o.key = key;
    o.scale = scale;
    o.id = 1000;
    o.name = name;
    return midiPhrases(f.data(), f.size(), o, out, &chords);
}
// `sixteenths` long chords one after another, from the start
std::vector<smf::Note> stack(const std::vector<std::vector<int>>& cs, int sixteenths) {
    std::vector<smf::Note> n;
    for (size_t i = 0; i < cs.size(); ++i)
        for (int p : cs[i]) n.push_back({(uint32_t)(i * sixteenths * kStep), (uint32_t)(sixteenths * kStep), (uint8_t)p, 90, 0});
    return n;
}
bool prog(int rate, std::initializer_list<int> degrees, int borrowed = -1) {
    if (chords.rate != rate || chords.length != (int)degrees.size()) return false;
    int i = 0;
    for (int d : degrees) { if (chords.slots[i].degree != d || (chords.slots[i].flags != 0) != (i == borrowed)) return false; ++i; }
    return true;
}

void testChords() {
    const std::vector<int> Am = {57, 60, 64}, D = {54, 57, 62}, F = {53, 57, 60}, G = {55, 59, 62}, G7 = {55, 59, 62, 65};
    // the demo's own, D inverted: I IV(borrowed) VI VII, a bar each; the phrase is its rhythm, every hit the chord
    CHECK(read(smf::file(kDiv, {stack({Am, D, F, G}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0, 3, 5, 6}, 1));
    CHECK(out[0].kind == (uint8_t)Role::Chord && out[0].len == 64 && stepOn(out[0].steps[16]) && !phraseNotch(out[0].steps[16]) && !stepOn(out[0].steps[17]));
    CHECK(read(smf::file(kDiv, {stack({Am, F, G7, Am}, 32)}), Role::None, 9, 2) == 1 && prog(2, {0, 5, 6, 0}));   // eight bars, two a chord
    CHECK(read(smf::file(kDiv, {stack({Am, F, Am, F, Am, F, Am, F}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0, 5}));   // the loop, once
    CHECK(read(smf::file(kDiv, {stack({Am, Am, Am, F}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0, 0, 0, 5}));
    CHECK(read(smf::file(kDiv, {stack({Am, Am, Am, Am}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0}));
    CHECK(read(smf::file(kDiv, {stack({Am, F, G, G}, 8)}), Role::None, 9, 2) == 1 && prog(1, {0, 6}));   // two in a bar: the first
    CHECK(read(smf::file(kDiv, {stack({{}, Am, {}, F}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0, 0, 0, 5}));   // a rest keeps the chord before it, the first bar the one after
    CHECK(read(smf::file(kDiv, {stack({Am, F, Am, G, Am, F, G, G7, F, F}, 16)}), Role::None, 9, 2) == 1 && prog(1, {0, 5, 0, 6, 0, 5, 6, 6}));   // ten bars: the first eight
    // an arpeggio is a chord part when its folder says so; in no folder it is a lead, and has no chords
    std::vector<smf::Note> arp;
    for (int i = 0; i < 32; ++i) arp.push_back({(uint32_t)(i * 2 * kStep), (uint32_t)kStep * 2, (uint8_t)(i < 8 || (i >= 16 && i < 24) ? Am[i % 3] : F[i % 3]), 90, 0});
    CHECK(read(smf::file(kDiv, {arp}), Role::Chord, 9, 2) == 1 && prog(1, {0, 5}) && out[0].kind == (uint8_t)Role::Chord);
    CHECK(read(smf::file(kDiv, {arp}), Role::None, 9, 2) == 1 && !chords.length && out[0].kind == (uint8_t)Role::Lead);
    CHECK(read(smf::file(kDiv, {stack({Am, F}, 16)}), Role::Bass, 9, 2) == 1 && !chords.length);   // a BASS folder: the lowest notes, as before
    CHECK(read(smf::file(kDiv, {stack({{60, 61, 62}}, 16)}), Role::None, 9, 2) == 1 && !chords.length && out[0].kind == (uint8_t)Role::Lead);   // a cluster is no chord
    CHECK(read(smf::file(kDiv, {{{0, kStep, 36, 100, 9}, {0, kStep, 42, 100, 9}, {0, kStep, 38, 100, 9}}}), Role::None, 9, 2) == 3 && !chords.length);   // drums
}
}  // namespace

int main() {
    testChords();
    // a lead in A minor: A4 C5 E5 G5 on the quarters, the third a tick late, the last held a whole beat; a lower note under the first
    const int A = 69;
    std::vector<smf::Note> lead = {{0, kStep, A, 100, 0}, {0, kStep, A - 12, 60, 0}, {(uint32_t)kStep * 4, kStep * 2, A + 3, 90, 0},
                                   {(uint32_t)kStep * 8 + 5, kStep, A + 7, 80, 0}, {(uint32_t)kStep * 12, kStep * 4, A + 10, 70, 0}};
    CHECK(read(smf::file(kDiv, {lead}), Role::None, 9, 2) == 1);
    const Phrase& p = out[0];
    CHECK(p.id == 1000 && p.kind == (uint8_t)Role::Lead && p.len == 16 && !strcmp(p.name, "GROOVE"));
    CHECK(stepOn(p.steps[0]) && phraseNotch(p.steps[0]) == 0 && p.steps[0].vel == 100);   // the highest note of the step, degree 0 from A
    CHECK(phraseNotch(p.steps[4]) == 2 && phraseNotch(p.steps[8]) == 4 && phraseNotch(p.steps[12]) == 6);   // C E G: degrees 2 4 6 of A minor
    CHECK(p.steps[8].micro == 5 && p.steps[4].gate == 64 && gateLen(p.steps[12].gate) == 4 * kGatePerStep && p.steps[0].gate == 32);   // micro in ticks; gates in 32nds
    CHECK(!stepOn(p.steps[1]) && !stepOn(p.steps[15]));
    // as a bass: the lowest note (A3), as chord tones of the I triad from it (A C E: 0 1 2, an octave up 3 4 5; G is nearest the next A: 6)
    CHECK(read(smf::file(kDiv, {lead}), Role::Bass, 9, 2) == 1);
    CHECK(out[0].kind == (uint8_t)Role::Bass && phraseNotch(out[0].steps[0]) == 0 && phraseNotch(out[0].steps[4]) == 4 && phraseNotch(out[0].steps[8]) == 5 && phraseNotch(out[0].steps[12]) == 6);
    // A melody in the song's key keeps a note outside the scale: its nearest scale note (a tie: the lower) and the semitone it is beside it. An A
    // minor line of eight with one A sharp: A sharp is A and one over. Loaded again, it is the same.
    const auto line = [&](std::initializer_list<int> over) {   // quarter notes, semitones over A4
        std::vector<smf::Note> n;
        int k = 0;
        for (int d : over) n.push_back({(uint32_t)(kStep * 4 * k++), kStep, (uint8_t)(A + d), 100, 0});
        return smf::file(kDiv, {n});
    };
    CHECK(read(line({0, 2, 3, 1, 5, 7, 8, 10}), Role::Lead, 9, 2) == 1);
    CHECK(phraseNotch(out[0].steps[12]) == 0 && phraseAbove(out[0].steps[12]) == 1 && phraseNotch(out[0].steps[8]) == 2 && phraseAbove(out[0].steps[8]) == 0);   // (a note of the scale has none)
    {
        Phrase again = out[0];
        sanitize(again);
        CHECK(!memcmp(&again, &out[0], sizeof again));
    }
    // in A minor pentatonic B is one under C (A is two away)
    CHECK(read(line({0, 3, 5, 7, 2}), Role::Lead, 9, 11) == 1 && phraseNotch(out[0].steps[16]) == 1 && phraseAbove(out[0].steps[16]) == -1);
    // A tune from another key is fitted to the song's scale whole, as every file was: a D major scale in A minor has two of its seven outside (F
    // sharp, C sharp), so fewer than three in four are the scale's, and each goes to its scale note with nothing beside it.
    CHECK(read(line({5, 7, 9, 10, 12, 14, 16}), Role::Lead, 9, 2) == 1);
    for (int k = 0; k < 7; ++k) CHECK(stepOn(out[0].steps[4 * k]) && phraseAbove(out[0].steps[4 * k]) == 0);
    CHECK(phraseNotch(out[0].steps[8]) == phraseNotch(out[0].steps[0]) + 2);   // (D, E, then F sharp on F: the next degree)
    // with SCALE off every note is a position, and a part that counts chord tones holds chord tones alone, as before
    CHECK(read(smf::file(kDiv, {{{0, kStep, (uint8_t)(A + 1), 100, 0}}}), Role::Lead, 9, 0) == 1 && phraseNotch(out[0].steps[0]) == 1 && phraseAbove(out[0].steps[0]) == 0);   // (A sharp: one semitone over A)
    CHECK(read(line({0, 2, 3, 1, 5, 7, 8, 10}), Role::Bass, 9, 2) == 1 && phraseAbove(out[0].steps[12]) == 0);
    // RIDE asks for a HAT phrase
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
    CHECK(phraseNotch(out[2].steps[2]) == 0 && stepOn(out[2].steps[18]));

    // the first track with notes: an empty one before it is passed over
    CHECK(read(smf::file(kDiv, {{}, lead}), Role::None, 9, 2) == 1 && phraseNotch(out[0].steps[4]) == 2);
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
