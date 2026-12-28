#pragma once
// A sound that is a whole chord by itself: an engine's chord knob on (engines/Engine.h ChordKnob), or a sample recorded
// as one. A chord step would stack a second chord on it, so it plays the step's root alone. So does a lane of one
// voice: its notes would only end one another.
#include "app/Model.h"
#include "app/SampleLib.h"
#include "core/Id.h"
#include "engines/Registry.h"

namespace app {

enum class RootOnly : uint8_t { No, ChordSound, OneVoice };

// `locks`: the step's (Lock, or StepLock in the pool).
template <class L>
inline RootOnly rootOnly(const Sound& s, const SampleLib& lib, const L* locks, int n) {
    const bool smp = core::playsSample(s.engine) || s.engine == core::unit::Sampler;
    const engines::EngineDesc* d = engines::find(s.engine);
    if (smp || (d && d->chord.param != engines::kNoParam)) {
        const uint8_t key = smp ? 0 : d->chord.param;   // a sample's number is value 0
        int v = s.params[key];
        for (int i = 0; i < n; ++i)
            if (locks[i].key == key) v = locks[i].value;
        if (smp ? v >= 0 && v < lib.count && lib.items[v].chord : d->chord.isWhole(v)) return RootOnly::ChordSound;
    }
    // a string, a drum: one object a lane, whatever VOICES says
    return s.voices <= 1 || (d && (d->flags & engines::kOneObject)) ? RootOnly::OneVoice : RootOnly::No;
}

// The knob a chord step locks to play its own chord on a chord sound (Sequencer::chordStep): one voice plays it, or,
// where the engine lacks that chord, the knob is off and each note has its voice. Null: no such sound, or the step
// locks the knob itself.
template <class L>
inline const engines::ChordKnob* takesChord(const Sound& s, const L* locks, int n) {
    const engines::EngineDesc* d = engines::find(s.engine);
    if (!d || !d->chord.forStep || !d->chord.isWhole(s.params[d->chord.param])) return nullptr;
    for (int i = 0; i < n; ++i)
        if (locks[i].key == d->chord.param) return nullptr;
    return &d->chord;
}

}   // namespace app
