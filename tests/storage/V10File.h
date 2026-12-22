// Shared by the NMPJ tests (tests/storage/test_project_file_v10.cpp) and the loader fuzzer (tests/fuzz/fuzz_project.cpp): byte buffers as
// ByteSink/ByteSource, the real registries as a ParamsOf, and a typical project.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "app/Model.h"
#include "app/ProjectFile.h"
#include "engines/Colour.h"
#include "engines/Drum.h"
#include "engines/Metal.h"
#include "engines/Registry.h"

namespace v10file {

using namespace app::v10;

struct MemSink : app::ByteSink {
    std::vector<uint8_t> b;
    bool write(const void* p, size_t n) override {
        b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n);
        return true;
    }
};
struct MemSource : app::ByteSource {
    const uint8_t* p;
    size_t n, at = 0;
    MemSource(const uint8_t* p_, size_t n_) : p(p_), n(n_) {}
    explicit MemSource(const std::vector<uint8_t>& v) : p(v.data()), n(v.size()) {}
    bool read(void* out, size_t len) override {
        if (len > n - at) return false;
        memcpy(out, p + at, len);
        at += len;
        return true;
    }
};

// The registries, as the firmware hands them to the model and the file: every engine row and COLOUR.
inline const core::ParamDef* registryParams(UnitId u, int* n) {
    if (u == core::unit::Colour) { *n = engines::colour::kParams; return engines::colour::kParamDefs; }
    const engines::EngineDesc* d = engines::find(u);
    if (!d) return nullptr;
    *n = d->nParams;
    return d->params;
}

inline std::vector<uint8_t> save(const Project& pj, const app::SampleLib* lib = nullptr) {
    MemSink s;
    writeProject(pj, s, registryParams, lib);
    // the writer that encodes once into memory gives the same file, whatever project a test or the fuzzer saves; and writes nothing past its room
    static std::vector<uint8_t> once;
    constexpr uint8_t kPast = 0xA5;
    once.assign(s.b.size() + 1, kPast);
    const uint32_t n = encodeProject(pj, once.data(), (uint32_t)s.b.size(), registryParams, lib);
    if (n != s.b.size() || memcmp(once.data(), s.b.data(), n) || once[n] != kPast) { fprintf(stderr, "encodeProject and writeProject differ: %u and %zu bytes\n", (unsigned)n, s.b.size()); abort(); }
    return s.b;
}

// Re-stamp a header's size and CRC after the body was changed (so a fuzzed body gets past the check and into sanitize).
inline void restamp(std::vector<uint8_t>& f) {
    if (f.size() < (size_t)kFileHeaderBytes) return;
    const uint32_t size = (uint32_t)f.size(), crc = app::crc32(f.data() + kFileHeaderBytes, f.size() - kFileHeaderBytes);
    for (int i = 0; i < 4; ++i) { f[8 + i] = (uint8_t)(size >> (8 * i)); f[12 + i] = (uint8_t)(crc >> (8 * i)); }
}

// A typical project: ten sounds on the engines this build has, eight busy Grounds of one or two bars (16-step lanes, most lanes playing, a
// world on one slot, a few dozen locks), four sliced samples and two loop fits.
inline void makeTypical(Project& pj) {
    makeProject(pj, registryParams);
    memcpy(pj.name, "TYPICAL", 8);
    pj.bpm = 128;
    pj.swing = 12;
    const UnitId kit[] = {core::unit::Drum, core::unit::Drum, core::unit::Metal, core::unit::Drum, core::unit::Metal};
    for (int i = 0; i < cap::kLanes; ++i) {
        setEngine(pj, i, kit[i % 5], registryParams);
        Sound& s = pj.sounds[i];
        s.params[0] = (int16_t)(i * 3);
        s.colour[engines::colour::FILTER] = (int16_t)(i * 50 - 200);
        s.colour[engines::colour::REVERB] = 300;
        s.listens[0] = {LSRC_WORLD, 0, 1, LM_PER_HIT, 400};
    }
    for (int gi = 0; gi < 8; ++gi) {
        Ground& g = pj.grounds[gi];
        g.bars = (uint8_t)(1 + gi % 2);
        g.worlds[0].type = core::unit::Fireflies;
        g.worlds[0].seed = 1234u + gi;
        g.lanes[9].source = SRC_WORLD;
        for (int lane = 0; lane < cap::kLanes - 1; ++lane)
            for (int st = 0; st < 16; ++st) {
                StepCore& s = stepAt(g, lane, st);
                if ((st + lane + gi) % 3 == 0) {
                    s.flags = kStepOn;
                    s.vel = (uint8_t)(80 + st);
                    s.note = (int8_t)(st % 7);
                }
            }
        for (int k = 0; k < 40; ++k) {
            const int lane = k % cap::kLanes, st = (k * 5) % 16;
            setLock(g, stepPos(lane, st), (uint8_t)(k % 4), (int16_t)(k * 7));                        // an engine parameter
            setLock(g, stepPos(lane, st), (uint8_t)(kLockColour + engines::colour::FILTER), (int16_t)(k * 9 - 100));
        }
        setLock(g, stepPos(1, 0), lockKeyOfStep(LS_CHORD), 3);
    }
    for (int m = 0; m < 4; ++m) {
        app::SliceMap& sm = pj.slices[m];
        sm.sample = (int16_t)(m * 2);
        sm.frames = 441000;
        sm.count = 16;
        for (int k = 0; k < sm.count; ++k) sm.s[k] = {(uint32_t)(k * 20000), 0, 127, 0, 0};
    }
    for (int m = 0; m < 2; ++m) pj.loops[m] = {(int16_t)(m * 2 + 1), 0, 100, 1, 2, 0, 90, 0, 300000, 1000, 200000};
    sanitize(pj, registryParams);
}

}  // namespace v10file
