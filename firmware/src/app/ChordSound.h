#pragma once
// A sound that is a whole chord by itself: FM with CHORD on, or a sample recorded as one. A chord step stacks a second chord on it, a quarter to a
// third of it out of key (audits: check-1222), so such a lane plays a chord step's root alone; an FM voice then takes the step's chord as its own. A lane of one voice plays the root too: its notes
// would only end one another, and the last of them, the top, is not the chord.
#include "app/Model.h"
#include "app/SampleLib.h"
#include "core/Id.h"
#include "engines/Fm.h"
#include "engines/Registry.h"

namespace app {

enum class RootOnly : uint8_t { No, ChordSound, OneVoice };

// Whether a chord step on sound `s`, with the step's `n` locks (Lock, or StepLock in the pool), plays its root only, and why. Sound::stacks: a song from before the rule keeps its chords.
template <class L>
inline RootOnly rootOnly(const Sound& s, const SampleLib& lib, const L* locks, int n) {
    if (s.stacks) return RootOnly::No;
    const bool smp = core::playsSample(s.engine) || s.engine == core::unit::Sampler;
    if (smp || s.engine == core::unit::Fm) {
        const uint8_t key = smp ? 0 : (uint8_t)engines::fm::CHORD;   // (a sample's number is value 0)
        int v = s.params[key];
        for (int i = 0; i < n; ++i) if (locks[i].key == key) v = locks[i].value;
        if (smp ? v >= 0 && v < lib.count && lib.items[v].chord : engines::fm::wholeChord(v)) return RootOnly::ChordSound;
    }
    const engines::EngineDesc* d = engines::find(s.engine);   // (a string, a drum: one object a lane, whatever VOICES says)
    return s.voices <= 1 || (d && (d->flags & engines::kOneObject)) ? RootOnly::OneVoice : RootOnly::No;
}

// Whether an FM sound that is a chord takes a chord step's own chord for that step (as a CHORD lock on it, Sequencer::chordStep), so it stays in the
// song's key: one voice plays it, or, where FM has no such chord (a fifth, an octave), CHORD is off and each note has its voice. A step that locks
// CHORD itself has chosen.
template <class L>
inline bool takesChord(const Sound& s, const L* locks, int n) {
    if (s.stacks || s.engine != core::unit::Fm || !engines::fm::wholeChord(s.params[engines::fm::CHORD])) return false;
    for (int i = 0; i < n; ++i) if (locks[i].key == engines::fm::CHORD) return false;
    return true;
}

}  // namespace app
