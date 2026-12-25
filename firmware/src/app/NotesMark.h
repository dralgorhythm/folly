#ifndef __APP_NOTESMARK_H
#define __APP_NOTESMARK_H

#include "app/ProjectMark.h"

// A fingerprint of what the player writes, as projectMark is one of everything: the steps with their notes and chords, a phrase they changed, the Ground's chords,
// the song's slots and what was recorded over them, and which Grounds hold anything. Not the knobs, the mutes, the tempo, nor which sound, phrase or World a lane plays. A tape of
// the firmware's own whose mark has not moved is that tape still, however long it was played with (issue 1864). Which side of the line a thing is on is decided here and nowhere else.
namespace app {

inline uint32_t notesMark(const v10::Project& pj) {
    uint32_t h = 0x811c9dc5u;
    for (const v10::Ground& g : pj.grounds) {
        const bool empty = v10::groundEmpty(pj, g);
        h = markBytes(h, &empty, sizeof(empty));
        h = markBytes(h, g.steps, sizeof(g.steps));
        for (int i = 0; i < g.nLocks; ++i)   // (a step's chord is in its locks; a knob's locks are knobs, and a swapped sound drops them)
            if (g.locks[i].key >= v10::kLockStep && g.locks[i].key < v10::kLockFx) h = markBytes(h, &g.locks[i], sizeof(v10::StepLock));
        h = markBytes(h, g.prog.slots, sizeof(g.prog.slots));
        h = markBytes(h, &g.prog.length, sizeof(g.prog.length));
    }
    for (const v10::Phrase& p : pj.phrases)
        if (isOwnPhrase(p.id) && phraseInUse(pj, p.id)) h = markBytes(h, p.steps, sizeof(p.steps));
    h = markBytes(h, pj.row, pj.rowLen * sizeof(pj.row[0]));
    h = markBytes(h, pj.rowEvents, pj.nRowEvents * sizeof(pj.rowEvents[0]));
    return markBytes(h, pj.moves.v, pj.moves.n * sizeof(pj.moves.v[0]));
}

}  // namespace app

#endif
