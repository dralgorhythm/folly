#pragma once
// A sound that is a whole chord by itself: an engine's chord knob on (engines/Engine.h ChordKnob: FM's CHORD), or a sample recorded as one. A chord step stacks a second chord on it, a quarter to a
// third of it out of key (audits: check-1222), so such a lane plays a chord step's root alone; such a voice then takes the step's chord as its own. A lane of one voice plays the root too: its notes
// would only end one another, and the last of them, the top, is not the chord.
#include "app/Model.h"
#include "app/SampleLib.h"
#include "core/Id.h"
#include "engines/Registry.h"

namespace app {

enum class RootOnly : uint8_t { No, ChordSound, OneVoice };

// Whether a chord step on sound `s`, with the step's `n` locks (Lock, or StepLock in the pool), plays its root only, and why.
template <class L>
inline RootOnly rootOnly(const Sound& s, const SampleLib& lib, const L* locks, int n) {
    const bool smp = core::playsSample(s.engine) || s.engine == core::unit::Sampler;
    const engines::EngineDesc* d = engines::find(s.engine);
    if (smp || (d && d->chord.param != engines::kNoParam)) {
        const uint8_t key = smp ? 0 : d->chord.param;   // (a sample's number is value 0)
        int v = s.params[key];
        for (int i = 0; i < n; ++i) if (locks[i].key == key) v = locks[i].value;
        if (smp ? v >= 0 && v < lib.count && lib.items[v].chord : d->chord.isWhole(v)) return RootOnly::ChordSound;
    }
    return s.voices <= 1 || (d && (d->flags & engines::kOneObject)) ? RootOnly::OneVoice : RootOnly::No;   // (a string, a drum: one object a lane, whatever VOICES says)
}

// The chord knob of a sound that is a chord and takes a chord step's own for that step (as a lock on the knob, Sequencer::chordStep), so it stays in the
// song's key: one voice plays it, or, where the engine has no such chord (a fifth, an octave), the knob is off and each note has its voice. Null: it
// is no such sound, or the step locks the knob itself and has chosen.
template <class L>
inline const engines::ChordKnob* takesChord(const Sound& s, const L* locks, int n) {
    const engines::EngineDesc* d = engines::find(s.engine);
    if (!d || !d->chord.forStep || !d->chord.isWhole(s.params[d->chord.param])) return nullptr;
    for (int i = 0; i < n; ++i) if (locks[i].key == d->chord.param) return nullptr;
    return &d->chord;
}

}  // namespace app
