#pragma once
// PRISM's own LFO, in sounds and songs from before the movers (W100): it becomes one of the lane's four, set to do what it did, so there is one kind of
// movement on the instrument and one page for it. The engine still plays its LFO, for the lanes that must keep it: those with a step that locks one of its
// knobs or a song that moves one, and those whose four movers are all taken.
#include <math.h>

#include "app/Model.h"
#include "engines/Engine.h"
#include "engines/Prism.h"

namespace app {

constexpr bool isPrismLfo(int param) {
    namespace pr = engines::prism;
    return param == pr::LFO_RATE || param == pr::LFO_DEPTH || param == pr::LFO_DEST || param == pr::LFO_SHAPE || param == pr::LFO_FREE;
}

// The LFO that PRISM values `v` ask for as a mover, and off among them. False, and nothing changes: none runs, or no mover is free.
inline bool prismLfoMoves(int16_t v[cap::kSoundParams], Mover movers[cap::kMovers]) {
    namespace pr = engines::prism;
    int at = 0;
    while (at < cap::kMovers && movers[at].source != MSRC_OFF) ++at;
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

// What a song's lane does with its old LFO: there is none, it is a mover now, or the lane keeps it, for a step or the song sets one of its knobs, or all four
// movers are taken.
enum class OldLfo : uint8_t { None, Moved, Set, Full };
inline bool hasPrismLfo(const Sound& s) { return s.engine == core::unit::Prism && s.params[engines::prism::LFO_DEPTH] > 0; }
inline OldLfo prismLfoMoves(Project& pj, int l) {
    Sound& s = pj.sounds[l];
    if (!hasPrismLfo(s)) return OldLfo::None;
    for (const Ground& g : pj.grounds)
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / cap::kMaxSteps == l && isPrismLfo(g.locks[i].key)) return OldLfo::Set;
    for (int i = 0; i < pj.moves.n; ++i) {
        const SongMove& m = pj.moves.v[i];
        if (m.kind == MoveKind::Sound && m.at == l && isPrismLfo(m.index)) return OldLfo::Set;
    }
    return prismLfoMoves(s.params, s.movers) ? OldLfo::Moved : OldLfo::Full;
}

// Every lane of a song, as it loads. A lane that kept its LFO tries again whenever MOD opens on it (Ui::oldLfo).
inline void prismLfosMove(Project& pj) {
    for (int l = 0; l < cap::kLanes; ++l) prismLfoMoves(pj, l);
}

}  // namespace app
