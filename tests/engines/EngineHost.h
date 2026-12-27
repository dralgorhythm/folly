#ifndef __TESTS_ENGINES_ENGINE_HOST_H
#define __TESTS_ENGINES_ENGINE_HOST_H

// A minimal stand-in for the instrument's side of C3, for tests and benches: one lane, one compiled patch, one voice (kOneObject engines), the
// shared COLOUR stage after it, and the host's segment rule (render between events in pieces of 1..16 samples).
#include <cstring>
#include <vector>

#include "app/SampleLib.h"
#include "engines/Colour.h"
#include "engines/Engine.h"

namespace enginehost {

constexpr float kSr = 44100.0f;
constexpr int kSeg = 32;   // the contract's largest segment

struct Hit { int at; uint8_t vel; int8_t note; };

// The library a lane's HitCtx carries: the twelve built-in samples (app/SampleLib.cpp), which every device has with no card in it.
inline const app::SampleLib* samples() {
    static app::SampleLib lib;
    static std::vector<int16_t> audio;
    if (audio.empty()) { audio.resize(app::kFactoryFrames); app::buildFactorySamples(lib, audio.data(), audio.size()); }
    return &lib;
}

struct Lane {
    const engines::EngineDesc& d;
    alignas(16) unsigned char patch[cap::kPatchBytes];
    alignas(16) unsigned char voice[cap::kVoiceBytes];
    std::vector<unsigned char> arena;   // the lane's SDRAM (arenaBytes of it), as the host hands it over
    engines::HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    engines::ModIn mod{};
    uint8_t lane = 0;
    core::Tick tick = 0;   // the next strike's
    explicit Lane(const engines::EngineDesc& desc, const int16_t* values, uint8_t laneNo = 0, const app::SampleLib* lib = nullptr, const audio::WaveBanks* banks = nullptr)
        : d(desc), arena(desc.arenaBytes), lane(laneNo) {
        ctx.banks = banks;
        if (d.flags & engines::kNeedsSamples) ctx.samples = lib ? lib : samples();
        std::memset(patch, 0, sizeof patch);
        std::memset(voice, 0, sizeof voice);
        ctx.arena = arena.empty() ? nullptr : arena.data();
        d.init(ctx.arena, ctx);
        d.compile(values, ctx, patch);
    }
    void strike(uint8_t vel, int8_t note = 60) {
        engines::NoteEvent ev{};
        ev.lane = lane; ev.step = core::kNoStep; ev.note = note; ev.vel = vel; ev.ratchet = 1; ev.tick = tick;
        d.start(voice, patch, ev, ctx);
    }
    // n samples into out (added), in segments whose sizes cycle through `segs` (all kSeg by default). Returns the last render's alive bits.
    uint32_t render(float* out, int n, const std::vector<int>& segs = {}) {
        void* vs[1] = {voice};
        uint32_t alive = 0;
        size_t k = 0;
        for (int i = 0; i < n;) {
            int m = segs.empty() ? kSeg : segs[k++ % segs.size()];
            if (m > n - i) m = n - i;
            alive = d.render(vs, 1, patch, mod, out + i, nullptr, m);
            i += m;
        }
        return alive;
    }
};

// Renders hits (sorted by `at`) over n samples, splitting at each hit as the host does.
inline std::vector<float> play(Lane& L, const std::vector<Hit>& hits, int n, const std::vector<int>& segs = {}) {
    std::vector<float> out((size_t)n, 0.0f);
    int i = 0;
    for (const Hit& h : hits) {
        if (h.at > i) { L.render(out.data() + i, h.at - i, segs); i = h.at; }
        L.strike(h.vel, h.note);
    }
    if (n > i) L.render(out.data() + i, n - i, segs);
    return out;
}

inline std::vector<float> hitOnce(const engines::EngineDesc& d, const int16_t* v, int n, uint8_t vel = 127) {
    Lane L(d, v);
    return play(L, {{0, vel, 60}}, n);
}

}  // namespace enginehost

#endif
