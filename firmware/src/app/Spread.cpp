#include "app/Spread.h"

#include <string.h>

namespace app {

// a stored lock of a sampler counts its lane pages, not Page
static const uint8_t kSliceLock = (uint8_t)(lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE);
static constexpr int kPiece = 32;   // frames: as Marks hears a block

void Spread::listen(const int16_t* x, uint32_t frames, uint32_t rate, SpreadRoom& room) {
    n = 0;
    audio::Strip& strip = room.strip = audio::Strip();
    audio::Marks& marks = room.marks = audio::Marks();
    strip.init(room.own, rate);
    marks.init((float)rate);
    BarNow now;
    now.playing = true;   // stopped, it would go back over silence
    float piece[kPiece];
    // a second of silence first, or a sound at the very start would be none; and after it, for the last one's band
    const int64_t end = (int64_t)frames + 2048;
    for (int64_t at = -(int64_t)rate; at < end; at += kPiece) {
        for (int i = 0; i < kPiece; ++i) {
            const int64_t k = at + i;
            piece[i] = k >= 0 && k < (int64_t)frames ? (float)x[k] * (1.0f / 32768.0f) : 0.0f;
        }
        strip.block(piece, kPiece, now, 0);
        if (!marks.block(strip, piece, kPiece)) continue;
        const audio::Strip::Mark& m = strip.mark(0);
        const int64_t began = at + kPiece - (int64_t)(strip.end() - m.at);
        Sound s{began > 0 ? (uint32_t)began : 0, m.loud, m.bright, 0};
        // one slice is for what comes before the first
        if (n == kSlices - 1) {
            int soft = 0;
            for (int i = 1; i < n; ++i)
                if (sound[i].loud < sound[soft].loud) soft = i;
            if (sound[soft].loud >= s.loud) continue;
            memmove(sound + soft, sound + soft + 1, (size_t)(--n - soft) * sizeof *sound);
        }
        if (began < (int64_t)frames) sound[n++] = s;
    }
    float bright[kSlices];
    for (int i = 0; i < n; ++i) bright[i] = sound[i].bright;
    const audio::Marks::Cuts cuts = audio::Marks::cuts(bright, n);
    uint32_t kinds = 0;
    for (int i = 0; i < n; ++i) kinds |= 1u << (sound[i].kind = (uint8_t)cuts.band(bright[i]));
    lanes = __builtin_popcount(kinds);
    // numbered without the kinds that aren't there
    for (int i = 0; i < n; ++i) sound[i].kind = (uint8_t)__builtin_popcount(kinds & ((1u << sound[i].kind) - 1));
}

bool Spread::choose(const Project& pj, int inHand, uint32_t keep) {
    uint32_t plays = 0;
    for (int l = 0; l < cap::kLanes; ++l) plays |= (uint32_t)lanePlays(pj, l) << l;
    int found = 0;
    const auto take = [&](uint32_t not_, int from) {
        for (int i = 0; i < cap::kLanes && found < lanes; ++i)
            if (const int l = (from + i) % cap::kLanes; !((not_ | keep) >> l & 1)) lane[found++] = (int8_t)l;
    };
    take(plays, 0);
    taken = found < lanes;
    if (taken) {
        found = 0;
        take(0, inHand);
    }
    return lanes && found == lanes;
}

bool Spread::fits(const Project& pj, int bars) const {
    if (bars > kBarsMost) return false;
    uint32_t mine = 0;
    for (int k = 0; k < lanes; ++k) mine |= 1u << lane[k];
    for (const Ground& g : pj.grounds) {
        int others = 0;
        for (int i = 0; i < g.nLocks; ++i) others += !(mine >> (g.locks[i].pos / kMaxSteps) & 1);
        if (others + n > cap::kGroundLocks) return false;
    }
    return true;
}

bool Spread::write(Project& pj, SliceMap& m, uint32_t frames, int bars, int swing) const {
    if (!fits(pj, bars)) return false;
    const int steps = bars * cap::kStepsPerBar;
    const float len = (float)frames / (float)steps, late = (float)swing * 0.01f;
    struct Hit {
        uint32_t start;
        uint8_t kind, step;
        int8_t micro;
    } hit[kSlices];
    int hits = 0;
    float loud[kSlices];
    for (int i = 0; i < n; ++i) {
        // the tick it falls on or after: a slice that starts there plays the take on, to the sample
        const int pair = (int)((float)sound[i].at / (2.0f * len));
        const float in = (float)sound[i].at - 2.0f * len * (float)pair, first = len * (1.0f + late);
        const bool odd = in >= first;
        const float width = odd ? len * (1.0f - late) : first;
        const int tick = (int)((odd ? in - first : in) / width * (float)cap::kTicksPerStep);
        const float start =
            2.0f * len * (float)pair + (odd ? first : 0.0f) + (float)tick * width / (float)cap::kTicksPerStep;
        const int at = (2 * pair + odd) * cap::kTicksPerStep + tick,
                  step = (at + cap::kTicksPerStep / 2) / cap::kTicksPerStep;
        const Hit h{(uint32_t)(start + 0.5f), sound[i].kind, (uint8_t)(step % steps),
                    (int8_t)(at - step * cap::kTicksPerStep)};
        // two on a lane's step: the louder one, and the other is heard inside the sound before it
        int same = -1;
        for (int k = 0; k < hits && same < 0; ++k)
            if (hit[k].kind == h.kind && hit[k].step == h.step) same = k;
        if (same >= 0) {
            if (loud[same] >= sound[i].loud) continue;
            memmove(hit + same, hit + same + 1, (size_t)(--hits - same) * sizeof *hit);
            memmove(loud + same, loud + same + 1, (size_t)(hits - same) * sizeof *loud);
        }
        loud[hits] = sound[i].loud;
        hit[hits++] = h;
    }
    const int before = hits && hit[0].start > 0;
    m.count = (uint8_t)(hits + before);
    m.frames = frames;
    memset(m.s, 0, sizeof m.s);
    for (int i = 0; i < m.count; ++i) m.s[i].level = 127;
    for (int i = 0; i < hits; ++i) m.s[i + before].start = hit[i].start;
    for (Ground& g : pj.grounds) {
        for (int k = 0; k < lanes; ++k) {
            const int l = lane[k];
            lanePlays(g.lanes[l], SRC_STEPS);
            clearLaneLocks(g, l);
            g.lanes[l].len = (uint8_t)steps;
            for (int s = 0; s < kMaxSteps; ++s) {
                StepCore& c = stepAt(g, l, s);
                memset(&c, 0, sizeof c);
                c.vel = 100;   // as SYNC plays a take, which TRIM is set for
                c.gate = gateOf(kGatePerStep);
                c.prob = 100;
                c.energy = packEnergy(0, cap::kRanks - 1, 1);
            }
        }
        for (int i = 0; i < hits; ++i) {
            StepCore& c = stepAt(g, lane[hit[i].kind], hit[i].step);
            setStepOn(c, true);
            c.micro = hit[i].micro;
            setLock(g, stepPos(lane[hit[i].kind], hit[i].step), kSliceLock, (int16_t)(i + before + 1));
        }
    }
    for (int g = 0; g < kGrounds; ++g) fitBars(pj, g, barsToFit(pj, g));
    for (int k = 0; k < lanes; ++k)
        pj.sounds[lane[k]].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_STEP;
    return true;
}

}   // namespace app
