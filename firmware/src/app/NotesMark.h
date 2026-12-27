#ifndef __APP_NOTESMARK_H
#define __APP_NOTESMARK_H

#include "app/ProjectMark.h"

// A fingerprint of what the player writes: steps, a changed phrase, the Ground's chords, the song's slots and what was
// recorded over them. Left out: knobs, mutes, tempo, and which sound, phrase or World a lane plays. A firmware tape
// whose mark has not moved is still that tape. Only this decides which side a thing is on.
namespace app {

inline uint32_t notesMark(const v10::Project& pj) {
    uint32_t h = 0x811c9dc5u;
    for (const v10::Ground& g : pj.grounds) {
        const bool empty = v10::groundEmpty(pj, g);
        h = markBytes(h, &empty, sizeof(empty));
        h = markBytes(h, g.steps, sizeof(g.steps));
        for (int i = 0; i < g.nLocks; ++i)   // a step's chord is in its locks; the others are knobs
            if (g.locks[i].key >= v10::kLockStep && g.locks[i].key < v10::kLockFx)
                h = markBytes(h, &g.locks[i], sizeof(v10::StepLock));
        h = markBytes(h, g.prog.slots, sizeof(g.prog.slots));
        h = markBytes(h, &g.prog.length, sizeof(g.prog.length));
    }
    for (const v10::Phrase& p : pj.phrases)
        if (isOwnPhrase(p.id) && phraseInUse(pj, p.id)) h = markBytes(h, p.steps, sizeof(p.steps));
    h = markBytes(h, pj.row, pj.rowLen * sizeof(pj.row[0]));
    h = markBytes(h, pj.rowEvents, pj.nRowEvents * sizeof(pj.rowEvents[0]));
    return markBytes(h, pj.moves.v, pj.moves.n * sizeof(pj.moves.v[0]));
}

}   // namespace app

#endif
