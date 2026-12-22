// The phrase reader's fuzzer (F05 #311, app/MidiPhrase.h). For any bytes: midiPhrases never reads or writes outside its buffers (ASan, UBSan),
// never hangs, gives at most kMidiPhrasesMax phrases, and each is valid (sanitize changes nothing) with an id from the one it was given.
// main(): a deterministic mutation run sized for CI from a few real files (DBOY_FUZZ_ITERS, default 20000); LLVMFuzzerTestOneInput for libFuzzer.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/MidiPhrase.h"
#include "../storage/Smf.h"

using namespace app;

static void fail(const char* what) {
    fprintf(stderr, "FAIL %s\n", what);
    abort();
}

static int fuzzOne(const uint8_t* data, size_t n) {
    static Phrase out[kMidiPhrasesMax + 1];
    memset(&out[kMidiPhrasesMax], 0x5A, sizeof(Phrase));   // a canary past the room it is given
    static const Role kinds[] = {Role::None, Role::Bass, Role::Lead, Role::Kick, Role::Pad, Role::Chord};
    for (Role k : kinds) {
        MidiPhraseOpts o;
        PhraseChords chords{};
        o.kind = k;
        o.key = (int)(n % 12);
        o.scale = (int)(n % kScaleCount);
        o.id = 1000;
        o.name = "fuzz";
        const int got = midiPhrases(data, n, o, out, &chords);
        if (chords.length > cap::kChordSlots || (chords.length && (!chords.rate || chords.rate > cap::kGroundBars))) fail("a progression out of range");
        for (int i = 0; i < chords.length; ++i) if (chords.slots[i].degree > lim::kChordDegree.hi) fail("a chord out of range");
        if (got < 0 || got > kMidiPhrasesMax) fail("phrase count");
        for (int i = 0; i < got; ++i) {
            Phrase again = out[i];
            sanitize(again);
            if (memcmp(&again, &out[i], sizeof again)) fail("a phrase it gives is not valid");
            if (out[i].id != 1000 + i || !out[i].len) fail("ids count up from the one given; a phrase has a length");
        }
        const uint8_t* c = reinterpret_cast<const uint8_t*>(&out[kMidiPhrasesMax]);
        for (size_t b = 0; b < sizeof(Phrase); ++b)
            if (c[b] != 0x5A) fail("wrote past the room it was given");
    }
    return 0;
}

#ifdef DBOY_LIBFUZZER
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t n) { return fuzzOne(data, n); }
#else
int main() {
    const char* it = getenv("DBOY_FUZZ_ITERS");
    const long iters = it ? atol(it) : 20000;
    std::vector<smf::Note> lead, drums;
    for (uint32_t s = 0; s < 70; s += 3) lead.push_back({s * 24 + (s % 5), 30 + s, (uint8_t)(48 + s % 24), (uint8_t)(40 + s), 0});
    for (uint32_t s = 0; s < 80; s += 2) drums.push_back({s * 24, 12, (uint8_t)(35 + s % 12), 100, 9});
    std::vector<smf::Note> pads;
    for (uint32_t b = 0; b < 9; ++b) for (uint32_t k = 0; k < 4; ++k) pads.push_back({b * 384, 370, (uint8_t)(48 + b % 5 + k * 3 + k % 2), 90, 0});
    const std::vector<std::vector<uint8_t>> seeds = {smf::file(96, {lead}), smf::file(96, {pads}), smf::file(480, {drums, lead}), smf::file(24, {{}, drums})};
    uint32_t r = 12345;
    auto rnd = [&]() { r = r * 1664525u + 1013904223u; return r >> 8; };
    for (const auto& s : seeds) fuzzOne(s.data(), s.size());
    for (long i = 0; i < iters; ++i) {
        std::vector<uint8_t> f = seeds[rnd() % seeds.size()];
        const int muts = 1 + (int)(rnd() % 8);
        for (int m = 0; m < muts && !f.empty(); ++m) {
            const size_t at = rnd() % f.size();
            switch (rnd() % 5) {
                case 0: f[at] ^= (uint8_t)(1u << (rnd() % 8)); break;
                case 1: f[at] = (uint8_t)rnd(); break;
                case 2: f.insert(f.begin() + (long)at, (uint8_t)rnd()); break;
                case 3: f.erase(f.begin() + (long)at); break;
                default: f.resize(at); break;
            }
        }
        fuzzOne(f.data(), f.size());
    }
    printf("fuzz_midi: %ld mutated files, no fault\n", iters);
    return 0;
}
#endif
