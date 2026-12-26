// The NMPJ loader fuzzer (cutover X02 #136). The property, for any bytes:
//   - readProject never reads or writes outside its buffers (run under ASan and UBSan) and never hangs;
//   - a file it refuses leaves the project untouched;
//   - a project it accepts is valid (sanitize changes nothing), and saving it, loading that and saving again gives the same bytes.
// Two drivers share fuzzOne(): main() below, a deterministic mutation run sized for CI (seeds: a new, a typical and a full project; mutations:
// bit flips, byte writes, inserts, deletes, truncation, section splices; half re-stamped so the CRC passes and the body reaches sanitize),
// and LLVMFuzzerTestOneInput for long local runs under libFuzzer (clang: -DDBOY_LIBFUZZER -fsanitize=fuzzer,address,undefined).
//   DBOY_FUZZ_ITERS=N  iterations of main() (default 5000, ~12 s under the sanitizers)
//   DBOY_FUZZ_SEEDS=dir  also write the seed files there (a libFuzzer corpus)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../storage/V10File.h"

using namespace v10file;

static Project scratch, got, again, canary, check;

static void fail(const char* what) {
    fprintf(stderr, "FAIL %s\n", what);
    abort();
}

static int fuzzOne(const uint8_t* data, size_t n) {
    makeProject(got, nullptr);
    memset(got.name, 0x5A, sizeof(got.name) - 1);   // a canary no file can produce
    memcpy(&canary, &got, sizeof(got));
    MemSource src(data, n);
    if (!readProject(src, scratch, got, registryParams)) {
        if (memcmp(&got, &canary, sizeof(got))) fail("a refused file changed the project");
        return 0;
    }
    memcpy(&check, &got, sizeof(got));
    sanitize(check, registryParams);
    if (memcmp(&check, &got, sizeof(got))) fail("an accepted project is not valid (sanitize moved it)");
    const std::vector<uint8_t> s1 = save(got);
    MemSource s1src(s1);
    if (!readProject(s1src, scratch, again, registryParams)) fail("a saved project does not load");
    if (memcmp(&again, &got, sizeof(got))) {
        const uint8_t *x = (const uint8_t*)&again, *y = (const uint8_t*)&got;
        size_t i = 0;
        while (x[i] == y[i]) ++i;
        fprintf(stderr, "first difference at byte %zu of the project (%d vs %d)\n", i, x[i], y[i]);
        fail("save then load changed the project");
    }
    if (save(again) != s1) fail("save-load-save is not byte-identical");
    return 1;
}

#ifdef DBOY_LIBFUZZER
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t n) {
    fuzzOne(data, n);
    return 0;
}
#else
static uint32_t rng = 0x2545F491u;
static uint32_t next() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

// Section starts in a file (for splices that keep the frame).
static std::vector<size_t> sections(const std::vector<uint8_t>& f) {
    std::vector<size_t> at;
    size_t i = kFileHeaderBytes;
    while (i + 12 <= f.size()) {
        at.push_back(i);
        uint32_t len;
        memcpy(&len, &f[i + 8], 4);
        if (len > f.size() - i - 12) break;
        i += 12 + len;
    }
    return at;
}

static void mutate(std::vector<uint8_t>& f, const std::vector<std::vector<uint8_t>>& seeds) {
    const int edits = 1 + (int)(next() % 8);
    for (int e = 0; e < edits && !f.empty(); ++e) {
        const size_t at = next() % f.size();
        switch (next() % 8) {
            case 0: f[at] ^= (uint8_t)(1u << (next() % 8)); break;
            case 1: f[at] = (uint8_t)next(); break;
            case 2: f[at] = (uint8_t)(next() & 1 ? 0xFF : 0); break;
            case 3: f.insert(f.begin() + (long)at, (size_t)(1 + next() % 16), (uint8_t)next()); break;
            case 4: {
                const size_t end = at + 1 + next() % 16;
                f.erase(f.begin() + (long)at, f.begin() + (long)(end < f.size() ? end : f.size()));
                break;
            }
            case 5: f.resize(at); break;
            case 6: {   // a section from another seed, put in at a section boundary
                const std::vector<uint8_t>& o = seeds[next() % seeds.size()];
                const std::vector<size_t> from = sections(o), to = sections(f);
                if (from.empty() || to.empty()) break;
                const size_t k = next() % from.size(), end = k + 1 < from.size() ? from[k + 1] : o.size();
                f.insert(f.begin() + (long)to[next() % to.size()], o.begin() + (long)from[k], o.begin() + (long)end);
                f[6] = (uint8_t)(f[6] + 1);
                break;
            }
            default: {   // a 16-bit count or length somewhere: large, small or zero
                if (at + 2 > f.size()) break;
                const uint16_t v = (uint16_t)(next() % 3 == 0 ? 0xFFFF : next() % 3 == 0 ? 0 : next() % 700);
                memcpy(&f[at], &v, 2);
                break;
            }
        }
    }
    if (next() & 1) restamp(f);
}

int main() {
    const char* env = getenv("DBOY_FUZZ_ITERS");
    const long iters = env ? atol(env) : 5000;
    std::vector<std::vector<uint8_t>> seeds;
    static Project p;
    makeProject(p, registryParams);
    seeds.push_back(save(p));
    makeTypical(p);
    seeds.push_back(save(p));
    p.sounds[4].engine = 999;   // an engine this build lacks
    for (Ground& g : p.grounds) {
        g.bars = cap::kGroundBars;
        for (int i = 0; i < cap::kGroundSteps; i += 3) setStepOn(g.steps[i], true);
        for (int i = 0; i < cap::kGroundLocks; ++i) setLock(g, (i * 7) % cap::kGroundSteps, (uint8_t)(i % 90), (int16_t)(i * 13));
    }
    for (int i = 0; i < cap::kMintedCards; ++i) {   // a full deck of its own cards (section DECK), every kind of move, in the hand
        MintedCard& m = p.minted[i];
        m.id = (uint16_t)(0x4000 + 1 + i);
        m.slot = (uint8_t)(i % 3);
        m.nFx = cap::kMintFx;
        memcpy(m.name, "FUZZ 01", 8);
        for (int k = 0; k < cap::kMintFx; ++k) m.fx[k] = MintFx{(uint8_t)((i + k) % 14), (uint8_t)((i * 3 + k) % 12), (uint8_t)(k % 8), (uint8_t)k, (int16_t)(k * 90 - 200), (uint16_t)(k % cap::kLanes)};
        p.hand[i] = m.id;
    }
    sanitize(p, registryParams);
    seeds.push_back(save(p));
    if (const char* dir = getenv("DBOY_FUZZ_SEEDS"))
        for (size_t i = 0; i < seeds.size(); ++i) {
            char path[512];
            snprintf(path, sizeof(path), "%s/seed%zu.nmpj", dir, i);
            if (FILE* fp = fopen(path, "wb")) { fwrite(seeds[i].data(), 1, seeds[i].size(), fp); fclose(fp); }
        }
    long accepted = 0;
    for (const std::vector<uint8_t>& s : seeds) accepted += fuzzOne(s.data(), s.size());
    if (accepted != (long)seeds.size()) fail("a seed does not load");
    for (long i = 0; i < iters; ++i) {
        std::vector<uint8_t> f = seeds[next() % seeds.size()];
        mutate(f, seeds);
        accepted += fuzzOne(f.data(), f.size());
    }
    printf("fuzz_project: %ld inputs, %ld accepted, clean\n", iters + (long)seeds.size(), accepted);
    return 0;
}
#endif
