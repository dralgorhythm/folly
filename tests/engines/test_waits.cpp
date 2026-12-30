// An envelope's knob is dim exactly when it changes nothing (EngineDesc::needs): each of DECAY, SUSTAIN and RELEASE is
// rendered at both its ends, under a note that ends, and the two sounds compared.
#include <cstdio>
#include <cstring>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "audio/Strip.h"
#include "engines/EngineDsp.h"
#include "engines/Registry.h"

using namespace engines;
using namespace enginehost;

namespace {

int knobOf(const EngineDesc& d, const char* name) {
    if (!std::strcmp(name, "DECAY") && knobOf(d, "AMP DECAY") >= 0) return knobOf(d, "AMP DECAY");
    for (int i = 0; i < d.nParams; ++i)
        if (!std::strcmp(d.params[i].name, name)) return i;
    return -1;
}

// A second of it, the note's end after 29 ms, while the shortest still sounds. An open sound is opened and let go like
// a note.
std::vector<float> play(const EngineDesc& d, const std::vector<int16_t>& v, const audio::Strip& strip) {
    constexpr int kAll = (int)kSr, kEnd = 40 * kSeg;
    Lane L(d, v.data());
    L.ctx.strip = &strip;
    d.compile(v.data(), L.ctx, L.patch);
    L.mod.bar = 2.0f * kSr;
    if (d.opens && d.opens(L.patch) == Open::Moves) d.open(L.voice, L.patch);
    else {
        NoteEvent ev{};
        ev.step = core::kNoStep;
        ev.note = 60;
        ev.vel = 110;
        ev.ratchet = 1;
        ev.gate = 96;
        d.start(L.voice, L.patch, ev, L.ctx);
    }
    std::vector<float> out((size_t)kAll, 0.0f), right((size_t)kSeg, 0.0f);
    void* one[] = {L.voice};
    for (int i = 0; i + kSeg <= kAll; i += kSeg) {
        if (i == kEnd) d.release(L.voice);
        L.mod.at = strip.end() - (uint32_t)(kAll - i);
        d.render(one, 1, L.patch, L.mod, out.data() + i, d.flags & kMono ? nullptr : right.data(), kSeg);
    }
    return out;
}

}   // namespace

int main() {
    static audio::Strip strip;
    std::vector<int16_t> own(audio::Strip::kOwn), ring(1 << 17);
    strip.init(own.data(), (int)kSr);
    strip.lend(ring.data(), (uint32_t)ring.size());
    uint32_t seed = 1;
    for (int b = 0; b < (1 << 16) / kSeg; ++b) {
        float x[kSeg];
        for (float& f : x) f = 0.3f * dsp::white(seed);
        strip.block(x, kSeg, BarNow{}, 0);
    }
    int engines = 0;
    for (int e = 0; e < count(); ++e) {
        const EngineDesc& d = *at(e);
        const int sus = knobOf(d, "SUSTAIN");
        if (sus < 0) continue;
        ++engines;
        const char* const other = d.flags & kReadsStrip ? "PLAYS" : "GATE";
        const int second = knobOf(d, other);
        for (int way = 0; way < (second < 0 ? 1 : 2); ++way)
            for (const int level : {0, 500, 1000})
                for (const char* const name : {"DECAY", "SUSTAIN", "RELEASE"}) {
                    const int p = knobOf(d, name);
                    std::vector<int16_t> v;
                    for (int i = 0; i < d.nParams; ++i) v.push_back(d.params[i].def);
                    v[(size_t)knobOf(d, "DECAY")] = 1500;   // still falling when the note ends
                    v[(size_t)knobOf(d, "ATTACK")] = 0;
                    if (second >= 0) v[(size_t)second] = (int16_t)way;
                    v[(size_t)sus] = (int16_t)level;
                    const char* const waits = d.needs ? d.needs(v.data(), p) : nullptr;
                    std::vector<int16_t> low = v, high = v;
                    low[(size_t)p] = d.params[p].lo;
                    high[(size_t)p] = d.params[p].hi;
                    const bool same = play(d, low, strip) == play(d, high, strip);
                    if (same != (waits != nullptr))
                        std::printf("FAIL %s: %s at SUSTAIN %d, %s %d: %s, and the page says %s\n", d.name, name, level,
                                    other, way, same ? "changes nothing" : "is heard", waits ? waits : "nothing");
                    CHECK(same == (waits != nullptr));
                }
    }
    CHECK(engines > 0);
    return done();
}
