// C3 level() (W13 B, architecture 2026-12-21): what each engine's voice says its loudness is, against what it renders. One test for every
// engine, over every engine's own presets, at three notes and two velocities, struck as a one-shot and held 400 ms:
//   - once its first bucket has filled, level() lies between the voice's peak over the last dsp::Level::kBucket samples and its peak over
//     the last 2 x kBucket (the window it reads: 23 to 46 ms, longer than the lowest note's period). Exact, no tolerance: the engine hands
//     on the peak of what it writes. Checked wherever the voice is above the tail's end (-60 dB of the hit's peak);
//   - before that it is never under the peak so far (a new note reads at least its velocity: never taken for a quiet one). An FM or PRISM
//     voice held on a sustaining patch is never ranked, so it is not judged until a bucket after its release;
//   - a voice with an attack stage reads its velocity until the attack is over (a slow pad is on its way up, not quiet);
//   - once render() has let the voice go, level() is 0, and an all-zero voice reads 0.
// Reported: the largest gap between level() and the peak of the 2 x kBucket samples after it on a falling voice (what the lag costs).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/EngineDsp.h"
#include "engines/Registry.h"

using namespace engines;
using namespace enginehost;

namespace {

struct Worst { double db = 0.0; const char* what = ""; int at = 0; };

// One hit, held for holdS then released, rendered in kSeg pieces; level() read at the end of each piece.
constexpr int holdN = 17632;   // 400 ms, on the segment grid

void one(const EngineDesc& d, int p, int note, uint8_t vel, bool gated, Worst& worst, int& over, int& readings) {
    Lane L(d, d.presets.values(p));
    NoteEvent ev{};
    ev.step = core::kNoStep; ev.note = (int8_t)note; ev.vel = vel; ev.ratchet = 1;
    ev.gate = gated ? 96 : 0;   // gated: held until the release at holdN (a sustaining patch sustains); 0: the engine's one-shot
    d.start(L.voice, L.patch, ev, L.ctx);
    const int maxN = ms(8000);
    std::vector<float> out;
    std::vector<float> lv;
    uint32_t alive = 1;
    for (int i = 0; i < maxN && alive; i += kSeg) {
        if (i == holdN) d.release(L.voice);
        out.resize((size_t)i + kSeg, 0.0f);
        alive = L.render(out.data() + i, kSeg);
        lv.push_back(alive ? d.level(L.voice) : -1.0f);
    }
    // gone: 0 from then on
    CHECK(!alive);
    CHECK(d.level(L.voice) == 0.0f);
    const double hitPk = peakOf(out);
    if (hitPk <= 0.0) return;
    const int B = dsp::Level::kBucket;
    static_assert(dsp::Level::kBucket % kSeg == 0, "a window is whole pieces");
    std::vector<double> pieces;   // each piece's peak: a window is looked at after every one of them
    for (size_t i = 0; i < out.size(); i += kSeg) {
        double pk = 0.0;
        for (size_t k = i; k < i + kSeg; ++k) pk = std::fmax(pk, std::fabs(out[k]));
        pieces.push_back(pk);
    }
    auto peak = [&](int lo, int hi) {   // of samples lo to hi, both on the grid
        double pk = 0.0;
        for (int i = lo < 0 ? 0 : lo / kSeg; i < hi / kSeg && i < (int)pieces.size(); ++i) pk = std::fmax(pk, pieces[(size_t)i]);
        return pk;
    };
    bool rising = true;   // the attack: the level has read the velocity since the note began, and the voice is not falling yet
    double top = 0.0;
    for (size_t b = 0; b < lv.size(); ++b) {
        if (lv[b] < 0.0f) break;
        const int at = (int)(b + 1) * kSeg;
        const double l = lv[b], near = peak(at - B, at), far = peak(at - 2 * B, at);
        top = std::fmax(top, near);
        rising = rising && lv[b] == dsp::velGain(vel) && near >= 0.5 * top;
        if (far < dsp::kTailEnd * hitPk) continue;   // past the tail's end
        ++readings;
        // the first bucket after the start, and after a sustaining voice's release: at least the peak
        const bool sustained = gated && !(d.flags & kDecaysHeld);
        if (sustained && at < holdN) continue;   // held and sustaining: never ranked, so never measured (it reads its velocity)
        const bool first = at < B || (sustained && at < holdN + B);
        if (rising && at >= B) continue;   // reads its velocity, never the little it has reached
        const bool bad = first ? l < peak(at - B, at) * 0.9999 : (l < near * 0.9999 || l > far * 1.0001);
        if (bad) {
            ++over;
            if (getenv("LV_DEBUG") && over < 6) std::printf("  %s note %d vel %d at %d: level %.6f, last bucket %.6f, two %.6f\n", d.presets.name(p), note, vel, at, l, near, far);
        }
        const double ahead = peak(at, at + 2 * B);
        if (ahead > dsp::kTailEnd * hitPk && ahead < far && at >= B) {   // falling: how far over what comes next it reads
            const double db = 20.0 * std::log10(std::fmax(l, 1e-12) / ahead);
            if (std::fabs(db) > std::fabs(worst.db)) { worst.db = db; worst.what = d.presets.name(p); worst.at = at; }
        }
    }
}

// One call for the board's whole block is, to the bit, the same as two for its halves (audio/EngineLanes.h, kSeg).
void halves(const EngineDesc& d) {
    for (int p = 0; p < d.presets.count; ++p) {
        std::vector<float> out[2];
        for (int cut = 0; cut < 2; ++cut) {
            Lane L(d, d.presets.values(p));
            L.strike(100, 48);
            out[cut].resize(8 * (size_t)dsp::Level::kBucket, 0.0f);
            L.render(out[cut].data(), (int)out[cut].size(), {cut ? kSeg / 2 : kSeg});
        }
        CHECK(out[0] == out[1]);
    }
}

}  // namespace

int main() {
    alignas(16) unsigned char zero[cap::kVoiceBytes] = {};
    for (int e = 0; e < count(); ++e) {
        const EngineDesc& d = *at(e);
        CHECK(d.level != nullptr);   // (tests/app/test_units.cpp names the engine)
        halves(d);
        if (!d.level) continue;
        CHECK(d.level(zero) == 0.0f);
        Worst w;
        int over = 0, readings = 0;
        for (int p = 0; p < d.presets.count; ++p)
            for (int note : {36, 60, 84})
                for (uint8_t vel : {(uint8_t)127, (uint8_t)50})
                    for (bool gated : {false, true}) one(d, p, note, vel, gated, w, over, readings);
        std::printf("%-6s level(): %d of %d readings outside its window; falling, the most it reads off what follows %+.1f dB (%s, %.0f ms)\n", d.name, over, readings,
                    w.db, w.what, w.at * 1000.0 / kSr);
        CHECK(over == 0);
    }
    std::printf("level: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
