// The project loader under any bytes: readProject stays inside its buffers (ASan, UBSan) and never hangs; a refused
// file leaves the project untouched; an accepted one is valid, and saves and loads to the same bytes. main() is a
// deterministic run for CI (half the files re-stamped so the CRC passes and the body reaches sanitize);
// LLVMFuzzerTestOneInput is for long local runs (clang: -DDBOY_LIBFUZZER -fsanitize=fuzzer,address,undefined).
//   DBOY_FUZZ_ITERS=N    iterations of main() (default 5000, ~12 s under the sanitizers); every bit of a small song and
//                        a kit comes first, ~10 s
//   DBOY_FUZZ_SEEDS=dir  also write the seed files there (a libFuzzer corpus)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    MemSource src(data, n), row(data, n);
    static const app::SampleLib none{};
    const app::SongTold told = app::songTells(row, none);
    if (told.known && (told.lanes >> cap::kLanes || told.worlds > cap::kWorldSlots))
        fail("a file tells of lanes or Worlds there are not");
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
static uint32_t next() {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// For splices that keep the frame.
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

static void mutate(std::vector<uint8_t>& f, const std::vector<std::vector<uint8_t> >& seeds) {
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
            case 6: {   // a section from another seed
                const std::vector<uint8_t>& o = seeds[next() % seeds.size()];
                const std::vector<size_t> from = sections(o), to = sections(f);
                if (from.empty() || to.empty()) break;
                const size_t k = next() % from.size(), end = k + 1 < from.size() ? from[k + 1] : o.size();
                f.insert(f.begin() + (long)to[next() % to.size()], o.begin() + (long)from[k], o.begin() + (long)end);
                f[6] = (uint8_t)(f[6] + 1);
                break;
            }
            default: {   // a 16-bit count or length
                if (at + 2 > f.size()) break;
                const uint16_t v = (uint16_t)(next() % 3 == 0 ? 0xFFFF : next() % 3 == 0 ? 0 : next() % 700);
                memcpy(&f[at], &v, 2);
                break;
            }
        }
    }
    if (next() & 1) restamp(f);
}

// One turned bit or a cut, anywhere: the reader has used all of a file before its CRC refuses it.
static void everyBit(const std::vector<uint8_t>& good, bool kit) {
    static app::SampleLib lib;
    static char paths[512];
    static int used;
    static app::Kit into, was;
    lib.pathRoom = [](int bytes) -> char* {
        if (used + bytes > (int)sizeof paths) return nullptr;
        char* const p = paths + used;
        used += bytes;
        return p;
    };
    const auto reads = [&](const std::vector<uint8_t>& f) {
        used = lib.count = 0;
        MemSource src(f);
        return kit ? readKit(src, scratch, into, registryParams, &lib)
                   : readProject(src, scratch, got, registryParams, &lib);
    };
    if (!reads(good) || lib.count != 2) fail("the samples a file misses are not listed");
    memcpy(&canary, &got, sizeof(got));
    memcpy(&was, &into, sizeof(into));
    const auto refused = [&](const std::vector<uint8_t>& f) {
        if (reads(f)) fail("a damaged file was taken");
        if (lib.count || used) fail("a refused file left names in the list");
        if (memcmp(&got, &canary, sizeof(got)) || memcmp(&into, &was, sizeof(into)))
            fail("a refused file changed what was there");
    };
    std::vector<uint8_t> f = good;
    for (size_t bit = (size_t)kFileHeaderBytes * 8; bit < f.size() * 8; ++bit) {   // no CRC over the header
        f[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        refused(f);
        f[bit / 8] = good[bit / 8];
    }
    for (size_t n = 0; n < good.size(); ++n) refused({good.begin(), good.begin() + (long)n});
}

// The most a small file can ask of a row on PROJECTS: Grounds that claim 65,535 steps of no bytes.
static void emptySteps(const std::vector<uint8_t>& good) {
    const std::vector<size_t> at = sections(good);
    size_t ground = 0;
    while (ground < at.size() && memcmp(&good[at[ground]], "GRND", 4)) ++ground;
    if (ground == at.size()) fail("a song has no Ground");
    std::vector<uint8_t> f(good.begin(), good.begin() + (long)at[ground]);
    std::vector<uint8_t> body = {0, 0, 0, (uint8_t)cap::kLanes};
    body.resize(body.size() + 2 * cap::kLanes + 1);   // a head of no bytes a lane, and no World
    body.insert(body.end(), {0xFF, 0xFF, 0});
    constexpr int kGrounds = 200;
    for (int i = 0; i < kGrounds; ++i) {
        f.insert(f.end(), good.begin() + (long)at[ground], good.begin() + (long)at[ground] + 8);
        const uint32_t len = (uint32_t)body.size();
        f.insert(f.end(), (const uint8_t*)&len, (const uint8_t*)&len + 4);
        f.insert(f.end(), body.begin(), body.end());
    }
    f[6] = (uint8_t)(ground + kGrounds);
    f[7] = (uint8_t)((ground + kGrounds) >> 8);
    restamp(f);
    MemSource src(f);
    const clock_t from = clock();
    app::songTells(src, app::SampleLib());
    if (clock() - from > CLOCKS_PER_SEC / 10) fail("empty steps are counted one by one");
}

int main() {
    const char* env = getenv("DBOY_FUZZ_ITERS");
    const long iters = env ? atol(env) : 5000;
    std::vector<std::vector<uint8_t> > seeds;
    static Project p;
    makeProject(p, registryParams);
    seeds.push_back(save(p));
    makeTypical(p);
    seeds.push_back(save(p));
    p.sounds[4].engine = 999;   // an engine this build lacks
    for (Ground& g : p.grounds) {
        g.bars = cap::kGroundBars;
        for (int i = 0; i < cap::kGroundSteps; i += 3) setStepOn(g.steps[i], true);
        for (int i = 0; i < cap::kGroundLocks; ++i)
            setLock(g, (i * 7) % cap::kGroundSteps, (uint8_t)(i % 90), (int16_t)(i * 13));
    }
    for (int i = 0; i < cap::kMintedCards; ++i) {   // section DECK
        MintedCard& m = p.minted[i];
        m.id = (uint16_t)(0x4000 + 1 + i);
        m.slot = (uint8_t)(i % 3);
        m.nFx = cap::kMintFx;
        memcpy(m.name, "FUZZ 01", 8);
        for (int k = 0; k < cap::kMintFx; ++k)
            m.fx[k] = MintFx{(uint8_t)((i + k) % 14), (uint8_t)((i * 3 + k) % 12), (uint8_t)(k % 8), (uint8_t)k,
                             (int16_t)(k * 90 - 200), (uint16_t)(k % cap::kLanes)};
        p.hand[i] = m.id;
    }
    sanitize(p, registryParams);
    seeds.push_back(save(p));
    if (const char* dir = getenv("DBOY_FUZZ_SEEDS"))
        for (size_t i = 0; i < seeds.size(); ++i) {
            char path[512];
            snprintf(path, sizeof(path), "%s/seed%zu.nmpj", dir, i);
            if (FILE* fp = fopen(path, "wb")) {
                fwrite(seeds[i].data(), 1, seeds[i].size(), fp);
                fclose(fp);
            }
        }
    {
        static app::SampleLib two;
        two.count = 2;
        two.items[0].path = "abc.wav";
        two.items[1].path = "Drums/a kick with a longer name.wav";
        makeTypical(p);
        for (int g = 1; g < cap::kGrounds; ++g) makeGround(p.grounds[g]);   // each bit costs a whole read
        for (int l = 0; l < 2; ++l) {
            setEngine(p, l, core::unit::Sampler, registryParams);
            p.sounds[l].params[0] = (int16_t)l;
        }
        for (int i = 1; i < kSliceMaps; ++i) p.slices[i].sample = -1;
        p.loops[0].sample = 1;
        p.loops[1].sample = -1;
        p.phrases[0].id = 9000;
        p.phrases[0].len = 4;
        memcpy(p.phrases[0].name, "MINE", 5);
        p.rowLen = 2;
        sanitize(p, registryParams);
        everyBit(save(p, &two), false);
        static app::Kit kit;
        kitOf(p, "FUZZ", kit);
        std::vector<uint8_t> f(64 * 1024);
        f.resize(encodeKit(kit, f.data(), (uint32_t)f.size(), registryParams, &two));
        everyBit(f, true);
    }
    emptySteps(seeds[1]);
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
