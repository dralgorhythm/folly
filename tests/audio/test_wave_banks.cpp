// PRISM's card banks (audio/WaveBanks.h, storage/Npk.h; N-C5): the pack reader refuses damaged files, the store loads one bank a call into a
// slot the project does not name, a Ref dies the moment its slot is rewritten or let go, and a bank that fails its CRC is never resident.
//   wave_banks_test [BANKS.NPK WAVETABLE_DIR]   with a baked pack (tools/bake_banks.cpp): its banks read back as the source waves
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "audio/CardBanks.h"
#include "audio/WaveBanks.h"

using audio::WaveBanks;

namespace {

int failed = 0, checks = 0;
void ok(bool c, const char* what) { ++checks; if (!c) { printf("FAIL %s\n", what); ++failed; } }

struct MemSource : storage::NpkSource {
    std::vector<uint8_t> b;
    uint32_t size() override { return (uint32_t)b.size(); }
    bool readAt(uint32_t at, void* dst, uint32_t n) override {
        if (at > b.size() || n > b.size() - at) return false;
        memcpy(dst, b.data() + at, n);
        return true;
    }
};

// A pack of banks with the given ids; bank id's samples are (id * 7 + k) & 0x7FFF.
std::vector<uint8_t> pack(const std::vector<int>& ids) {
    const uint32_t n = (uint32_t)ids.size(), table = storage::kNpkHeader + n * storage::kNpkEntry;
    std::vector<uint8_t> o(table + n * WaveBanks::kSectionBytes, 0);
    memcpy(o.data(), "NPK1", 4);
    storage::npkWr16(o.data() + 4, 1);
    storage::npkWr16(o.data() + 6, n);
    storage::npkWr32(o.data() + 8, (uint32_t)o.size());
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t at = table + i * WaveBanks::kSectionBytes;
        uint8_t* e = o.data() + storage::kNpkHeader + i * storage::kNpkEntry;
        memcpy(e, "BANK", 4);
        storage::npkWr32(e + 4, at);
        storage::npkWr32(e + 8, WaveBanks::kSectionBytes);
        uint8_t* s = o.data() + at;
        storage::npkWr16(s, (uint32_t)ids[i]);
        s[2] = WaveBanks::kFrames;
        storage::npkWr16(s + 4, WaveBanks::kLen);
        const float u = 1e-5f;
        uint32_t ub;
        memcpy(&ub, &u, 4);
        storage::npkWr32(s + 8, ub);
        uint8_t* q = s + WaveBanks::kHeadBytes;
        for (uint32_t k = 0; k < WaveBanks::kSampleBytes / 2; ++k) storage::npkWr16(q + 2 * k, (uint32_t)((ids[i] * 7 + (int)k) & 0x7FFF));
        storage::npkWr32(s + 12, ~storage::npkCrcUpdate(0xFFFFFFFFu, q, WaveBanks::kSampleBytes));
    }
    storage::npkWr32(o.data() + 12, ~storage::npkCrcUpdate(0xFFFFFFFFu, o.data() + 16, o.size() - 16));
    return o;
}

bool holds(const WaveBanks::Ref& r, int id) {
    if (!r.frames) return false;
    for (int k = 0; k < WaveBanks::kFrames * WaveBanks::kStride; ++k) if (r.frames[k] != (int16_t)((id * 7 + k) & 0x7FFF)) return false;
    return true;
}

void drain(WaveBanks& w, const int16_t* ids, int n) { for (int i = 0; i < 64 && !w.want(ids, n); ++i) {} }

void testPack() {
    WaveBanks& w = *new WaveBanks;
    MemSource m;
    m.b = pack({3, 9, 200});
    uint8_t buf[4096];
    ok(storage::npkCrcOk(m, buf, sizeof buf), "a baked pack passes its file CRC");
    ok(w.attach(&m) == 3 && w.has(3) && w.has(200) && !w.has(4), "the directory lists the pack's banks");
    ok(!w.find(3).frames, "nothing is resident before want()");
    const int16_t ids[] = {3, 9, 4, -1, 300};   // 4 is not in the pack, -1 and 300 are no ids: ignored
    ok(!w.want(ids, 5), "a call loads one bank and says more are to come");
    const uint32_t g = w.gen();
    drain(w, ids, 5);
    ok(w.gen() != g, "the store's gen moves as a bank lands");
    ok(holds(w.find(3), 3) && holds(w.find(9), 9) && !w.find(200).frames && w.refused() == -1, "the listed banks are resident, as the pack holds them");
    const WaveBanks::Ref r3 = w.find(3), r9 = w.find(9);
    ok(w.live(r3) && w.live(r9) && !(r3.gen & 1u), "a Ref is live, with an even gen");
    ok(!w.live(WaveBanks::Ref{}), "an empty Ref is never live");
    w.attach(nullptr);
    ok(!w.live(r3) && !w.live(r9) && !w.find(3).frames, "attach(nullptr) lets every bank go and kills its Refs");
    ok(w.want(ids, 5), "with no pack there is nothing to wait for");
    m.b[0] = 'X';
    ok(w.attach(&m) == 0, "a file without the magic is not a pack");
    m.b = pack({3});
    m.b[8] ^= 1;
    ok(w.attach(&m) == 0, "a size field that is not the file's is refused");
    m.b = pack({3});
    storage::npkWr16(m.b.data() + 6, 900);
    ok(w.attach(&m) == 0, "a table past the file is refused");
    m.b = pack({3, 9});
    storage::npkWr32(m.b.data() + storage::kNpkHeader + 4, (uint32_t)m.b.size() - 10);
    ok(w.attach(&m) == 1 && !w.has(3) && w.has(9), "a section outside the file is skipped, the others stand");
    m.b = pack({3, 3});
    ok(w.attach(&m) == 1, "a second section for an id is skipped");
    m.b = pack({5});
    m.b[storage::kNpkHeader + storage::kNpkEntry + WaveBanks::kHeadBytes + 100] ^= 0x40;   // one sample bit
    ok(w.attach(&m) == 1, "a damaged sample still lists");
    const int16_t five[] = {5};
    drain(w, five, 1);
    ok(!w.find(5).frames && w.refused() == 5, "a bank that fails its CRC is never resident, and is named");
    const uint32_t g2 = w.gen();
    ok(w.want(five, 1) && w.gen() == g2, "and it is not read again");
    delete &w;
}

void testSlots() {
    WaveBanks& w = *new WaveBanks;
    MemSource m;
    std::vector<int> all;
    for (int i = 0; i < WaveBanks::kSlots + 4; ++i) all.push_back(10 + i);
    m.b = pack(all);
    w.attach(&m);
    int16_t ids[WaveBanks::kSlots + 1];
    for (int i = 0; i <= WaveBanks::kSlots; ++i) ids[i] = (int16_t)(10 + i);
    drain(w, ids, WaveBanks::kSlots + 1);
    int res = 0;
    for (int i = 0; i <= WaveBanks::kSlots; ++i) res += w.resident(ids[i]);
    ok(res == WaveBanks::kSlots && w.refused() == 10 + WaveBanks::kSlots, "a bank past the slots is refused; the others are resident");
    const WaveBanks::Ref first = w.find(10), second = w.find(11);
    ids[0] = (int16_t)(10 + WaveBanks::kSlots + 1);   // the project drops bank 10 and takes another
    drain(w, ids, WaveBanks::kSlots);
    ok(w.resident(ids[0]) && !w.resident(10), "a bank the project no longer names gives its slot to one it does");
    ok(!w.live(first) && w.live(second), "the evicted bank's Ref is dead; a named one's stays live");
    for (int i = 1; i < WaveBanks::kSlots; ++i) ok(w.resident(ids[i]), "no named bank was evicted");
    delete &w;
}

// The audio interrupt can come at any instruction of a load: here it "comes" inside every read the load makes. It must never be handed the
// slot being written (find), and a Ref to what the slot held must be dead from the first byte written (live).
struct ProbeSource : MemSource {
    const WaveBanks* w = nullptr;
    WaveBanks::Ref old;
    int loading = -1, probes = 0, seen = 0, oldLive = 0;
    bool readAt(uint32_t at, void* dst, uint32_t n) override {
        if (w && loading >= 0) {
            ++probes;
            if (w->find(loading).frames) ++seen;
            if (w->live(old)) ++oldLive;
        }
        return MemSource::readAt(at, dst, n);
    }
};
void testPreempt() {
    WaveBanks& w = *new WaveBanks;
    ProbeSource m;
    std::vector<int> all;
    for (int i = 0; i <= WaveBanks::kSlots; ++i) all.push_back(i);
    m.b = pack(all);
    w.attach(&m);
    int16_t ids[WaveBanks::kSlots];
    for (int i = 0; i < WaveBanks::kSlots; ++i) ids[i] = (int16_t)i;
    drain(w, ids, WaveBanks::kSlots);   // every slot full
    m.w = &w;
    m.old = w.find(0);
    ids[0] = (int16_t)WaveBanks::kSlots;   // bank 0 goes, the new one takes its slot
    m.loading = WaveBanks::kSlots;
    drain(w, ids, WaveBanks::kSlots);
    ok(m.probes >= 2, "the load was interrupted (each of its reads)");
    ok(m.seen == 0, "the interrupt is never handed a slot that is still being written");
    ok(m.oldLive == 0, "a Ref to the slot's old bank is dead before its first byte is overwritten");
    ok(holds(w.find(WaveBanks::kSlots), WaveBanks::kSlots) && !w.live(m.old), "after the load the new bank is there, the old Ref stays dead");
    delete &w;
}

void testNames() {
    WaveBanks& w = *new WaveBanks;
    MemSource m;
    m.b = pack({7, 8});
    const uint32_t table = storage::kNpkHeader + 2 * storage::kNpkEntry;
    memcpy(m.b.data() + table + 16, "factory.basic.tricircle", 23);
    memcpy(m.b.data() + table + WaveBanks::kSectionBytes + 16, "averyveryverylongname", 21);
    storage::npkWr32(m.b.data() + 12, ~storage::npkCrcUpdate(0xFFFFFFFFu, m.b.data() + 16, m.b.size() - 16));
    w.attach(&m);
    ok(!strcmp(w.name(7), "tricircle"), "a bank's name is the last part of its pack id");
    ok(strlen(w.name(8)) == (size_t)WaveBanks::kNameMax, "a long name is cut to kNameMax");
    ok(!strcmp(w.name(9), "") && !strcmp(w.name(-1), ""), "no name for a bank the pack lacks");
    delete &w;
}

void testWanted() {   // the main loop's list: each PRISM sound's BANK and O2 BANK once, never a built-in (-1) or another engine's value
    static app::Project pj;
    memset(&pj, 0, sizeof pj);
    for (int p = 0; p < app::kSounds; ++p) { pj.sounds[p].engine = core::unit::Prism; pj.sounds[p].params[engines::prism::BANK] = pj.sounds[p].params[engines::prism::O2_BANK] = -1; }
    pj.sounds[0].params[engines::prism::BANK] = 12;
    pj.sounds[1].params[engines::prism::BANK] = 40;
    pj.sounds[2].params[engines::prism::BANK] = 12;
    pj.sounds[2].params[engines::prism::O2_BANK] = 7;
    pj.sounds[4].params[engines::prism::O2_BANK] = 40;
    pj.sounds[3].engine = core::unit::Cathode;
    pj.sounds[3].params[engines::prism::BANK] = 77;
    int16_t ids[audio::kCardBanksWanted];
    const int n = audio::cardBanksOf(pj, ids);
    ok(n == 3 && ids[0] == 12 && ids[1] == 40 && ids[2] == 7, "each PRISM sound's card bank once; built-ins and other engines' values are not banks");
}

void testFuzz() {   // damaged packs: never a crash, never a resident bank that is not what the pack meant
    WaveBanks& w = *new WaveBanks;
    const std::vector<uint8_t> good = pack({1, 2});
    uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    int bad = 0;
    for (int it = 0; it < 400; ++it) {
        MemSource m;
        m.b = good;
        const int flips = 1 + (int)(rnd() % 4);
        for (int f = 0; f < flips; ++f) {
            const uint32_t at = rnd() % (rnd() % 2 ? 64u : (uint32_t)m.b.size());   // the header and table half the time
            m.b[at] ^= (uint8_t)(1u << (rnd() % 8));
        }
        if (rnd() % 8 == 0) m.b.resize(rnd() % m.b.size());
        w.attach(&m);
        const int16_t ids[] = {1, 2};
        drain(w, ids, 2);
        for (int id : {1, 2}) {
            const WaveBanks::Ref r = w.find(id);
            if (r.frames && !holds(r, id)) ++bad;
        }
    }
    w.attach(nullptr);
    ok(bad == 0, "no damaged pack leaves a resident bank that differs from what was baked");
    delete &w;
}

// A baked pack (tools/bake_banks.cpp) against its sources: frame 0 and the last frame of each bank, differenced back to a wave, match the
// source's harmonics 1..127 sampled at each step (the baker integrates by summing those samples): correlation >= 0.999 (int16 rounding only).
// Printed too: the frames whose energy is mostly above harmonic 127 (noise-like banks), which 256 samples cannot hold. A frame whose energy is mostly above harmonic 127 (noise-like banks) cannot be held in 256 samples: counted and printed.
void testBaked(const char* path, const char* srcDir) {
    struct FileSource : storage::NpkSource {
        FILE* f = nullptr;
        uint32_t n = 0;
        uint32_t size() override { return n; }
        bool readAt(uint32_t at, void* dst, uint32_t k) override { return fseek(f, (long)at, SEEK_SET) == 0 && fread(dst, 1, k, f) == k; }
    } fs;
    fs.f = fopen(path, "rb");
    if (!fs.f) { ok(false, "the baked pack opens"); return; }
    fseek(fs.f, 0, SEEK_END);
    fs.n = (uint32_t)ftell(fs.f);
    WaveBanks& w = *new WaveBanks;
    const int found = w.attach(&fs);
    ok(found > 0, "the baked pack lists banks");
    int worst = -1, banks = 0, lossy = 0;
    double worstCorr = 1;
    for (int id = 0; id < WaveBanks::kIds; ++id) {
        if (!w.has(id)) continue;
        const int16_t one[] = {(int16_t)id};
        drain(w, one, 1);
        const WaveBanks::Ref r = w.find(id);
        ok(r.frames != nullptr, "every baked bank loads (its CRC holds)");
        if (!r.frames) continue;
        char p[64];
        snprintf(p, sizeof p, "/wt%03d.wt", id);
        FILE* f = fopen((std::string(srcDir) + p).c_str(), "rb");
        if (!f) continue;
        std::vector<uint8_t> b(64);
        if (fread(b.data(), 1, 64, f) != 64) { fclose(f); continue; }
        const int frames = b[8] | (b[9] << 8), L = b[10] | (b[11] << 8);
        std::vector<int16_t> src((size_t)frames * L);
        const bool got = fread(src.data(), 2, src.size(), f) == src.size();
        fclose(f);
        if (!got) continue;
        ++banks;
        for (int which = 0; which < 2; ++which) {
            const int16_t* q = r.frames + (which ? WaveBanks::kFrames - 1 : 0) * WaveBanks::kStride;
            const int16_t* s = src.data() + (size_t)(which ? frames - 1 : 0) * L;
            // the source's harmonics 1..kLen/2-1, and the wave they make over each step (the difference of the integral)
            constexpr int H = WaveBanks::kLen / 2 - 1, N = WaveBanks::kLen;
            double re[H + 1], im[H + 1], all = 0, kept = 0, mean = 0;
            for (int k = 0; k < L; ++k) mean += s[k];
            mean /= L;
            for (int k = 0; k < L; ++k) all += ((s[k] - mean) / 32767.0) * ((s[k] - mean) / 32767.0) / L;
            for (int h = 1; h <= H; ++h) {
                double a = 0, c = 0;
                for (int k = 0; k < L; ++k) { const double t = 2.0 * M_PI * h * k / L; a += s[k] * cos(t); c += s[k] * sin(t); }
                re[h] = 2.0 * a / L / 32767.0; im[h] = 2.0 * c / L / 32767.0;
                kept += 0.5 * (re[h] * re[h] + im[h] * im[h]);
            }
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < N; ++i) {
                const double y = (double)(q[i + 1] - q[i]) * r.unscale * N;   // the wave, back from its integral
                double x = 0;   // the band-limited source at the step (the baker sums the samples, as gen_prism_tables.py does)
                for (int h = 1; h <= H; ++h) { const double t = 2.0 * M_PI * h * i / N; x += re[h] * cos(t) + im[h] * sin(t); }
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            const double db = 10.0 * log10((kept + 1e-30) / (all + 1e-30));
            if (db < -1.0) { ++lossy; printf("bank %d frame %s: %+.1f dB kept (content above harmonic %d)\n", id, which ? "last" : "0", db, H); }
            if (sxx < 1e-6) continue;   // a silent frame
            if (db < -20.0) continue;   // next to nothing under harmonic 128: int16 at the bank's scale is all that is left
            const double corr = sxy / sqrt(sxx * syy + 1e-30);
            if (getenv("WB_DUMP")) printf("bank %d frame %d corr %.5f kept %.1f\n", id, which, corr, db);
            if (corr < worstCorr) { worstCorr = corr; worst = id; }
        }
        const int16_t none[] = {-1};
        w.want(none, 0);
    }
    printf("baked pack: %d banks, %d compared; worst correlation %.5f (bank %d); %d frames lose more than 1 dB above harmonic 127\n", found, banks, worstCorr, worst, lossy);
    ok(banks > 0, "the sources are there to compare against");
    ok(worstCorr >= 0.999, "each baked frame is its source band-limited, back from its integral");
    w.attach(nullptr);
    fclose(fs.f);
    delete &w;
}

}  // namespace

int main(int argc, char** argv) {
    testPack();
    testSlots();
    testFuzz();
    testPreempt();
    testNames();
    testWanted();
    if (argc > 2) testBaked(argv[1], argv[2]);
    printf("wave_banks: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
