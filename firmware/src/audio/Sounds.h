#ifndef __AUDIO_SOUNDS_H
#define __AUDIO_SOUNDS_H

// What the instrument side (audio/, app/CostBridge, fx/ wiring) reads of a project's sounds.
#include <stdint.h>

#include <math.h>

#include "app/Model.h"
#include "engines/ColourParams.h"

namespace audio {
namespace sounds {

using app::Project;
using app::SoundId;
using Pages = int16_t[app::kParamsPerPage];   // eight values

// A sound's values, as the resolver compares and the patch maker reads them.
using Table = app::Sound;
inline const Table* tables(const Project& pj) { return pj.sounds; }
inline const Pages* pagesOf(const Table& t) { return reinterpret_cast<const Pages*>(t.params); }
inline Pages* pagesOf(Table& t) { return reinterpret_cast<Pages*>(t.params); }
static_assert(sizeof(app::Sound::params) >= app::kSynthPages * sizeof(Pages) &&
                  sizeof(app::Sound::params) >= app::kLanePages * sizeof(Pages),
              "a sound's values hold CATHODE's nine pages and a sampler's seven");

inline bool sampler(const Project& pj, SoundId s) { return pj.sounds[s].engine == core::unit::Sampler; }
inline core::UnitId kind(const Project& pj, SoundId s) { return pj.sounds[s].engine; }
inline const Pages* synthPages(const Project& pj, SoundId s) { return pagesOf(pj.sounds[s]); }
inline Pages* synthPages(Project& pj, SoundId s) { return pagesOf(pj.sounds[s]); }
inline int voices(const Project& pj, SoundId s) { return pj.sounds[s].voices; }
inline void setVoices(Project& pj, SoundId s, int n) { pj.sounds[s].voices = (uint8_t)n; }
inline int priority(const Project& pj, SoundId s) { return pj.sounds[s].priority; }
// LEVEL in 0.1 dB to a gain: 0 dB is exactly 1, so a sound at rest is unchanged.
// the floor is off, as in COLOUR
inline float levelOf(int db10) { return db10 == 0 ? 1.0f : db10 <= -600 ? 0.0f : powf(10.0f, (float)db10 / 200.0f); }
// with the sound's trim (Sound::trim), which never turns it off
inline float levelOf(int db10, int trim) {
    return db10 <= -600 ? 0.0f : levelOf(db10 + trim > -599 ? db10 + trim : -599);
}

// A lane plays the sound of its own number.
inline SoundId ofLane(const Project&, int, int lane) { return (SoundId)lane; }
inline const Pages* samplerPages(const Project& pj, int, int lane) { return pagesOf(pj.sounds[lane]); }
inline int midiCh(const Project& pj, int lane) { return pj.sounds[lane].midiCh; }

// A bit per sound that nothing plays (app::refreshIdle).
inline uint32_t idle(const Project& pj) { return pj.idle; }
inline bool idleSound(const Project& pj, SoundId s) { return (idle(pj) >> s) & 1; }

// A sound's amp model (0: off), and a bit per sound that holds an amp slot: runtime state the instrument copies in each
// block for the cost model.
inline int ampModel(const Project& pj, SoundId s) { return pj.fx.amp[s][0]; }
inline uint16_t ampHeld(const Project& pj) { return pj.ampHeld; }
inline void setAmpHeld(Project& pj, uint16_t bits) { pj.ampHeld = bits; }

// `page`: PG_SMP .. PG_LOOP.
inline int16_t smp(const Pages* pg, int page, int i) { return pg[app::lanePageIndex(page)][i]; }

}   // namespace sounds
}   // namespace audio

#endif
