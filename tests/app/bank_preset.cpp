// A preset that plays card banks, on the host as the board plays it: the bank pack attached to audio::WaveBanks, the preset loaded by the panel's
// own road (Ui), a note over MIDI. The web build must make the same sound (web/test/banks.cjs renders the same steps in WASM and reads this golden).
//   bank_preset BANKS.NPK GOLDEN.i16     compare with the golden (DBOY_UPDATE_GOLDEN=1 writes it)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "HostServices.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/PresetFile.h"
#include "app/SampleLib.h"
#include "app/Ui.h"
#include "audio/CardBanks.h"
#include "audio/Instrument.h"
#include "audio/WaveBanks.h"
#include "midi/MidiTypes.h"

using namespace app;

namespace {

constexpr double kSr = 44100.0;
constexpr int kBlock = 32, kPreset = 570;                       // count-ok: the firmware's block. Gray Keys: BANK 100 with O2 BANK 16
constexpr int kSettle = 128 * 69, kFrames = 128 * 120;          // 0.2 s before the note, then the 0.35 s that are compared
constexpr int kNote = 52, kVel = 100;                           // count-ok: a MIDI note
constexpr double kFloorDb = 60.0;                               // the fw audio goldens' tier

struct FileSource : storage::NpkSource {
    std::vector<uint8_t> b;
    uint32_t size() override { return (uint32_t)b.size(); }
    bool readAt(uint32_t at, void* d, uint32_t n) override {
        if (at > b.size() || n > b.size() - at) return false;
        memcpy(d, b.data() + at, n);
        return true;
    }
};

bool readAll(const char* path, std::vector<uint8_t>& b) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    int c;
    while ((c = fgetc(f)) != EOF) b.push_back((uint8_t)c);
    fclose(f);
    return true;
}

// The note's left channel, with the pack or without it
std::vector<int16_t> render(FileSource* pack) {
    Project* pj = new Project;
    Transport* tp = new Transport;
    SampleLib* lib = new SampleLib;
    std::vector<int16_t> store(kFactoryFrames);
    HostServices sv;
    audio::Instrument* inst = new audio::Instrument;
    midi::SpscQueue<64>* q = new midi::SpscQueue<64>;   // count-ok: the queue's room
    makeDefaultProject(*pj);
    buildFactorySamples(*lib, store.data(), store.size());
    Ui ui(*pj, *tp, *lib, sv);
    inst->init(kSr, *pj, *tp, *lib);
    inst->setMidi(q, nullptr);
    inst->setLivePart(0);
    audio::WaveBanks* banks = new audio::WaveBanks;
    if (pack && banks->attach(pack) > 0) inst->setBanks(banks);
    if (!presetLoad(kPreset) || !ui.debugLoadPreset(0, kPreset)) { printf("FAIL preset %d did not load\n", kPreset); exit(1); }
    int16_t ids[audio::kCardBanksWanted];
    const int n = audio::cardBanksOf(*pj, ids);
    if (pack) while (!banks->want(ids, n)) {}
    std::vector<int16_t> out;
    float l[kBlock], r[kBlock];
    for (int at = 0; at < kSettle + kFrames; at += kBlock) {
        if (at % 128 == 0) { sv.now = (uint32_t)((uint64_t)at * 1000u / 44100u) + 1000u; ui.tick(); }   // count-ok: the page's render call is 128 frames
        if (at == kSettle) {
            midi::Event e;
            e.type = midi::Type::NoteOn; e.channel = 15; e.data1 = kNote; e.data2 = kVel;   // count-ok: the live channel, as web_api.cpp
            q->push(e);
        }
        inst->beginBlock();
        inst->render(l, r, kBlock);
        if (at >= kSettle) for (float x : l) out.push_back((int16_t)lrintf(fmaxf(-1.0f, fminf(1.0f, x)) * 32767.0f));
    }
    return out;
}

double snrDb(const std::vector<int16_t>& ref, const std::vector<int16_t>& x) {
    double s = 0, e = 0;
    for (size_t i = 0; i < ref.size(); ++i) { const double d = (double)ref[i] - x[i]; s += (double)ref[i] * ref[i]; e += d * d; }
    return 10.0 * log10((s + 1e-9) / (e + 1e-9));
}

}  // namespace

#include "PresetHost.h"

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: bank_preset BANKS.NPK GOLDEN.i16\n"); return 2; }
    shippedPresets();
    FileSource pack;
    if (!readAll(argv[1], pack.b)) { printf("FAIL no bank pack at %s\n", argv[1]); return 1; }
    const std::vector<int16_t> with = render(&pack), without = render(nullptr);
    if (getenv("DBOY_UPDATE_GOLDEN")) {
        FILE* f = fopen(argv[2], "wb");
        if (!f || fwrite(with.data(), 2, with.size(), f) != with.size() || fclose(f) != 0) { printf("FAIL cannot write %s\n", argv[2]); return 1; }
        printf("wrote %s\n", argv[2]);
    }
    std::vector<uint8_t> g;
    if (!readAll(argv[2], g) || g.size() != with.size() * 2) { printf("FAIL no golden of the right size at %s\n", argv[2]); return 1; }
    std::vector<int16_t> gold(with.size());
    memcpy(gold.data(), g.data(), g.size());
    const double same = snrDb(gold, with), bare = snrDb(gold, without);
    const bool okSame = same >= kFloorDb, okBare = bare < 20.0;   // (and the golden can tell a missing bank)
    printf("%s with the pack: %.1f dB against the golden\n%s without it: %.1f dB (a built-in wave plays)\n", okSame ? "ok" : "FAIL", same, okBare ? "ok" : "FAIL", bare);
    return okSame && okBare ? 0 : 1;
}
