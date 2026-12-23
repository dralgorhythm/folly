#pragma once
// The LFOs that PRISM and the sampler had of their own, in sounds and songs from before the movers (W100): each becomes one of the lane's four, set to do
// what it did, so there is one kind of movement on the instrument and one page for it. The engines still play theirs, for the lanes that must keep it: those
// with a step that locks one of its knobs or a song that moves one, and those whose four movers are all taken. The sampler's PRESSURE goes the same way.
#include <math.h>

#include "app/Model.h"
#include "engines/Engine.h"
#include "engines/Points.h"
#include "engines/Prism.h"

namespace app {

namespace sampler_lfo {   // where a sampler lane keeps them (app/ParamIds.h, MOD.*)
enum : uint8_t { RATE = 24, DEPTH, DEST, SHAPE, PRESSURE = 31 };
}

// Value `param` of a sound on `engine` belongs to such an LFO: no page has a knob for it.
constexpr bool isOldLfo(core::UnitId engine, int param) {
    namespace pr = engines::prism;
    namespace sl = sampler_lfo;
    if (engine == core::unit::Prism) return param == pr::LFO_RATE || param == pr::LFO_DEPTH || param == pr::LFO_DEST || param == pr::LFO_SHAPE || param == pr::LFO_FREE;
    return engine == core::unit::Sampler && ((param >= sl::RATE && param <= sl::SHAPE) || param == sl::PRESSURE);
}

inline int freeMover(const Mover movers[cap::kMovers]) {   // (kMovers: none)
    int at = 0;
    while (at < cap::kMovers && movers[at].source != MSRC_OFF) ++at;
    return at;
}

// The LFO that PRISM values `v` ask for as a mover, and off among them. False, and nothing changes: none runs, or no mover is free.
inline bool prismLfoMoves(int16_t v[cap::kSoundParams], Mover movers[cap::kMovers]) {
    namespace pr = engines::prism;
    const int at = freeMover(movers);
    const int depth = v[pr::LFO_DEPTH], dest = v[pr::LFO_DEST], shape = v[pr::LFO_SHAPE];
    if (depth <= 0 || at == cap::kMovers || dest < 0 || dest >= pr::kLfoDests || shape < 0 || shape >= pr::kLfoShapes) return false;
    // PRISM at full: 2 semitones, half of TIMBRE or MORPH, 3 of CUTOFF's 5 octaves, half the level. PITCH takes its depth squared, an octave at the end
    struct To { uint8_t target; float reach; };
    static constexpr To kTo[pr::kLfoDests] = {{MTGT_PITCH, 0.0f}, {0, 0.5f}, {2, 0.6f}, {1, 0.5f}, {MTGT_LEVEL, 0.5f}};
    static constexpr audio::Wave kWave[pr::kLfoShapes] = {audio::Wave::Sine, audio::Wave::Triangle, audio::Wave::Saw, audio::Wave::Random, audio::Wave::Square};
    const float d = (float)depth, much = dest == pr::kToPitch ? sqrtf(d * (1000.0f / 6.0f)) : d * kTo[dest].reach;   // count-ok: thousandths
    Mover m = {};
    m.source = moverWave(kWave[shape]);
    m.target = kTo[dest].target;
    m.start = (uint8_t)(v[pr::LFO_FREE] > 0 ? audio::WaveStart::WithSong : audio::WaveStart::EachNote);
    m.depth = (int16_t)(much + 0.5f);
    if (m.depth < 1) m.depth = 1;
    if (shape == pr::kSaw) m.depth = (int16_t)-m.depth;   // (its saw rose, a mover's falls)
    m.rate = (int16_t)-v[pr::LFO_RATE];
    m.phase = shape == pr::kTri ? 250 : 0;                // (its triangle began in the middle, rising)
    movers[at] = m;
    v[pr::LFO_DEPTH] = 0;
    return true;
}

// The same for a sampler lane's values, and its PRESSURE, which opened CUTOFF by two octaves at most.
inline bool samplerLfoMoves(int16_t v[cap::kSoundParams], Mover movers[cap::kMovers]) {
    namespace sl = sampler_lfo;
    bool done = true;
    const int dest = v[sl::DEST] & 3;   // count-ok: CUTOFF, PITCH, AMP, and one that did nothing
    if (v[sl::DEPTH] > 0 && dest == 3) v[sl::DEPTH] = 0;
    if (v[sl::DEPTH] > 0) {
        // at full: an octave of CUTOFF's four, a semitone, half the level
        static constexpr uint8_t kTo[] = {0, MTGT_PITCH, MTGT_LEVEL};
        static constexpr audio::Wave kWave[] = {audio::Wave::Sine, audio::Wave::Triangle, audio::Wave::Saw, audio::Wave::Square};
        const int at = freeMover(movers), shape = v[sl::SHAPE] & 3;   // count-ok: as many shapes
        if (at < cap::kMovers) {
            const float d = (float)v[sl::DEPTH] / 127.0f;
            Mover m = moverOn(moverWave(kWave[shape]), kTo[dest], (int16_t)lroundf(1000.0f * (dest == 0 ? 0.25f * d : dest == 1 ? sqrtf(d / 12.0f) : 0.5f * d)));
            m.start = (uint8_t)audio::WaveStart::EachNote;
            m.rate = (int16_t)-lroundf(20.0f + (float)v[sl::RATE] * (1200.0f / 127.0f));
            if (kWave[shape] == audio::Wave::Saw) m.depth = (int16_t)-m.depth;   // (as PRISM's)
            movers[at] = m;
            v[sl::DEPTH] = 0;
        } else done = false;
    }
    if (v[sl::PRESSURE] > 0) {
        const int at = freeMover(movers);
        if (at < cap::kMovers) {
            movers[at] = moverOn(MSRC_TOUCH, 0, (int16_t)lroundf((float)v[sl::PRESSURE] * (500.0f / 127.0f)));
            v[sl::PRESSURE] = 0;
        } else done = false;
    }
    return done;
}

// What a song's lane does with its old LFO: there is none, it is a mover now, or the lane keeps it, for a step or the song sets one of its knobs, or all four
// movers are taken.
enum class OldLfo : uint8_t { None, Moved, Set, Full };
inline bool hasOldLfo(core::UnitId engine, const int16_t* v) {
    if (engine == core::unit::Prism) return v[engines::prism::LFO_DEPTH] > 0;
    return engine == core::unit::Sampler && (v[sampler_lfo::DEPTH] > 0 || v[sampler_lfo::PRESSURE] > 0);
}
// A sound outside a song: true when it has no old LFO left.
inline bool oldLfoMoves(core::UnitId engine, int16_t v[cap::kSoundParams], Mover movers[cap::kMovers]) {
    if (!hasOldLfo(engine, v)) return true;
    return engine == core::unit::Prism ? prismLfoMoves(v, movers) : samplerLfoMoves(v, movers);
}
inline OldLfo oldLfoMoves(Project& pj, int l) {
    Sound& s = pj.sounds[l];
    if (!hasOldLfo(s.engine, s.params)) return OldLfo::None;
    for (const Ground& g : pj.grounds)
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / cap::kMaxSteps == l && isOldLfo(s.engine, g.locks[i].key)) return OldLfo::Set;
    for (int i = 0; i < pj.moves.n; ++i) {
        const SongMove& m = pj.moves.v[i];
        if (m.kind == MoveKind::Sound && m.at == l && isOldLfo(s.engine, m.index)) return OldLfo::Set;
    }
    return oldLfoMoves(s.engine, s.params, s.movers) ? OldLfo::Moved : OldLfo::Full;
}

// Every lane of a song, as it loads. A lane that kept its LFO tries again whenever MOD opens on it (Ui::oldLfo).
inline void oldLfosMove(Project& pj) {
    for (int l = 0; l < cap::kLanes; ++l) oldLfoMoves(pj, l);
}

}  // namespace app
