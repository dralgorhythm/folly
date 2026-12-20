#ifndef __AUDIO_SOUNDS_H
#define __AUDIO_SOUNDS_H

// What the instrument side (audio/, app/CostBridge, fx/ wiring) reads of a project's sounds, in one place. Phase 1 of the cutover (X04 #138):
// every read of a part or a sampler lane's pages goes through here, so the type flip to app::v10::Project (lane = sound, kSounds = 10) is a
// change to these few lines and not to every call site. Header-only, no state: each one inlines to the field read it replaces.
#include <stdint.h>

#include "app/Model.h"

namespace audio {
namespace sounds {

using app::Project;
using app::SoundId;
using Pages = int16_t[app::kParamsPerPage];   // a page of eight values; a table is an array of them

// The table a sound's values live in, as the resolver compares and the patch maker reads it.
using Table = app::Part;
inline const Table* tables(const Project& pj) { return pj.parts; }

inline bool sampler(const Project& pj, SoundId s) { return pj.parts[s].type == app::PT_SAMPLER; }
inline uint8_t kind(const Project& pj, SoundId s) { return pj.parts[s].type; }   // what plays it (a change lets go of the old one's notes)
inline const Pages* synthPages(const Project& pj, SoundId s) { return pj.parts[s].pages; }
inline Pages* synthPages(Project& pj, SoundId s) { return pj.parts[s].pages; }
inline int voices(const Project& pj, SoundId s) { return pj.parts[s].voices; }
inline void setVoices(Project& pj, SoundId s, int n) { pj.parts[s].voices = (uint8_t)n; }
inline int priority(const Project& pj, SoundId s) { return pj.parts[s].priority; }
inline float level01(const Project& pj, SoundId s) { return pj.parts[s].level / 127.0f; }   // the sound's own level (MIXER), 0..1

// A lane: the sound it plays, and (a sampler sound) the pages its hits are made from. Until the flip a sampler's pages are the lane's in
// the pattern; after it, lane = sound and they are the sound's.
inline SoundId ofLane(const Project& pj, int pattern, int lane) { return pj.patterns[pattern].lanes[lane].part; }
inline const Pages* samplerPages(const Project& pj, int pattern, int lane) { return pj.patterns[pattern].lanes[lane].smp; }
inline int midiCh(const Project& pj, int lane) { return pj.midi[lane].ch; }

// Project-wide: GLOBAL's CLOCK (kept the same on every part, read from the first), and a bit per sound nothing plays (refreshIdleParts).
inline int16_t clockSource(const Project& pj) { return pj.parts[0].pages[app::PG_GLOB][4]; }
inline uint32_t idle(const Project& pj) { return pj.partsIdle; }
inline bool idleSound(const Project& pj, SoundId s) { return (idle(pj) >> s) & 1; }

// The effects a sound has of its own: its amp's model (0 off), and a bit per sound holding an amp slot (FxSection's binding, copied in by
// the instrument each block for the cost model; runtime state, not the project's choice).
inline int ampModel(const Project& pj, SoundId s) { return pj.fx.amp[s][0]; }
inline uint8_t ampHeld(const Project& pj) { return pj.ampHeld; }
inline void setAmpHeld(Project& pj, uint8_t bits) { pj.ampHeld = bits; }

// A sampler's value by page id (PG_SMP .. PG_LOOP) and slot.
inline int16_t smp(const Pages* pg, int page, int i) { return pg[app::lanePageIndex(page)][i]; }

}  // namespace sounds
}  // namespace audio

#endif
