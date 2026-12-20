#ifndef __AUDIO_SOUNDS_H
#define __AUDIO_SOUNDS_H

// What the instrument side (audio/, app/CostBridge, fx/ wiring) reads of a project's sounds, in one place. Phase 1 of the cutover (X04 #138):
// every read of a part or a sampler lane's pages goes through here, so the type flip to app::v10::Project (lane = sound, kSounds = 10) is a
// change to these few lines and not to every call site. Header-only, no state: each one inlines to the field read it replaces.
#include <stdint.h>

#include <math.h>

#include "app/Model.h"
#include "engines/ColourParams.h"

namespace audio {
namespace sounds {

using app::Project;
using app::SoundId;
using Pages = int16_t[app::kParamsPerPage];   // a page of eight values: a sound's values read as pages (today's patch maker and sampler)

// The table a sound's values live in, as the resolver compares and the patch maker reads it: the sound itself (lane = sound).
using Table = app::Sound;
inline const Table* tables(const Project& pj) { return pj.sounds; }
inline const Pages* pagesOf(const Table& t) { return reinterpret_cast<const Pages*>(t.params); }
inline Pages* pagesOf(Table& t) { return reinterpret_cast<Pages*>(t.params); }
static_assert(sizeof(app::Sound::params) >= app::kSynthPages * sizeof(Pages) && sizeof(app::Sound::params) >= app::kLanePages * sizeof(Pages),
              "a sound's values hold CATHODE's nine pages and a sampler's seven");

inline bool sampler(const Project& pj, SoundId s) { return pj.sounds[s].engine == core::unit::Sampler; }
inline core::UnitId kind(const Project& pj, SoundId s) { return pj.sounds[s].engine; }   // what plays it (a change lets go of the old one's notes)
inline const Pages* synthPages(const Project& pj, SoundId s) { return pagesOf(pj.sounds[s]); }
inline Pages* synthPages(Project& pj, SoundId s) { return pagesOf(pj.sounds[s]); }
inline int voices(const Project& pj, SoundId s) { return pj.sounds[s].voices; }
inline void setVoices(Project& pj, SoundId s, int n) { pj.sounds[s].voices = (uint8_t)n; }
inline int priority(const Project& pj, SoundId s) { return pj.sounds[s].priority; }
// The sound's own level, 0..1: COLOUR LEVEL (0.1 dB; 0 dB is exactly 1). The cutover's converter folds today's part and lane levels into it.
inline float level01(const Project& pj, SoundId s) {
    const int db10 = pj.sounds[s].colour[engines::colour::LEVEL];
    return db10 == 0 ? 1.0f : db10 <= -600 ? 0.0f : powf(10.0f, (float)db10 / 200.0f);   // the floor is off, as in COLOUR
}

// A lane: the sound it plays (lane = sound), and (a sampler sound) the pages its hits are made from: the sound's.
inline SoundId ofLane(const Project&, int, int lane) { return (SoundId)lane; }
inline const Pages* samplerPages(const Project& pj, int, int lane) { return pagesOf(pj.sounds[lane]); }
inline int midiCh(const Project& pj, int lane) { return pj.sounds[lane].midiCh; }

// Project-wide: GLOBAL's CLOCK (page 8 of sound 0, where CATHODE and a sampler both keep their GLOBAL page until SETTINGS takes it, L11),
// and a bit per sound nothing plays (app::refreshIdle).
inline int16_t clockSource(const Project& pj) { return synthPages(pj, 0)[app::PG_GLOB][4]; }
inline uint32_t idle(const Project& pj) { return pj.idle; }
inline bool idleSound(const Project& pj, SoundId s) { return (idle(pj) >> s) & 1; }

// The effects a sound has of its own: its amp's model (0 off), and a bit per sound holding an amp slot (FxSection's binding, copied in by
// the instrument each block for the cost model; runtime state, not the project's choice).
inline int ampModel(const Project& pj, SoundId s) { return pj.fx.amp[s][0]; }
inline uint16_t ampHeld(const Project& pj) { return pj.ampHeld; }
inline void setAmpHeld(Project& pj, uint16_t bits) { pj.ampHeld = bits; }

// A sampler's value by page id (PG_SMP .. PG_LOOP) and slot, and its lock key (lane = sound: the key is the value's index).
inline int smpIndex(int page, int i) { return app::lanePageIndex(page) * app::kParamsPerPage + i; }
inline int16_t smp(const Pages* pg, int page, int i) { return pg[app::lanePageIndex(page)][i]; }

}  // namespace sounds
}  // namespace audio

#endif
