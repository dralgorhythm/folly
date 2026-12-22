// The audio interrupt's side of the landings (core/Landing.h): what the main loop has posted and has not landed yet, and what each kind
// does when it lands. The sequencer takes the queue at the start of every block and lands what is due at each step line, before it reads
// that step, so a change posted in a step's block can land on that step. Bounded: at most cap::kLandings waiting, each looked at once a step.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// A change of the player's that waits for its line, and that UNDO calls off before it lands. The others: FILL's key is held or not, TEMP goes home
// whatever comes after it, and a phrase latch follows from an edit UNDO already has.
constexpr bool canCallOff(core::LandKind k) {
    return k == core::LandKind::MuteFlip || k == core::LandKind::CardLand || k == core::LandKind::CardLift || k == core::LandKind::Chord || k == core::LandKind::KitSwap;
}
// Main loop: posts a change. False: the queue is full.
inline bool postLanding(Transport& tp, const core::Landing& l) {
    if (!tp.landings.push(l)) return false;
    if (canCallOff(l.kind) && tp.sinceNext < 255) ++tp.sinceNext;
    return true;
}
// Main loop, audio held: the newest change that waits is called off as if it had never been posted, and `l` is what it was. False: none, or the
// Ground queued to play next is newer than all of them (Transport::nextPat: the caller's).
DBOY_COLD inline bool callOff(Transport& tp, core::Landing& l) {
    if (tp.nextPat >= 0 && !tp.sinceNext) return false;
    tp.due.take(tp.landings);
    if (!tp.due.takeNewest([](const core::Landing& d) { return canCallOff(d.kind); }, l)) return false;
    if (tp.sinceNext) --tp.sinceNext;
    if (l.kind == core::LandKind::MuteFlip && l.a < cap::kLanes) tp.muteFlips[l.a] = (uint8_t)(tp.muteFlips[l.a] - 1);
    if (l.kind == core::LandKind::KitSwap) tp.kit.posted = tp.kit.landed;   // (one swap waits at a time)
    return true;
}

// What a change does when it lands (audio interrupt). False: a change this build cannot apply (its target is out of range), dropped.
inline bool applyLanding(Project& pj, Transport& tp, const core::Landing& l) {
    switch (l.kind) {
        case core::LandKind::MuteFlip:
            if (l.a >= cap::kLanes) return false;
            pj.sounds[l.a].mute = pj.sounds[l.a].mute ? 0 : 1;
            tp.songMutes = (uint16_t)(tp.songMutes & ~(1u << l.a));   // (the hand's now: the song's end leaves it)
            tp.muteLanded[l.a] = (uint8_t)l.v;
            return true;
        case core::LandKind::Fill:   // the hold Energy's ramp reads at this step line (app/Energy.h)
            if (l.a > FH_DRAIN) return false;
            tp.fillLanded = l.a;
            return true;
        case core::LandKind::TempRelease: return false;   // the sequencer's own (Sequencer::tempLand): it glides and hands worlds back
        case core::LandKind::CardLand: case core::LandKind::CardLift: return false;   // the sequencer's own (Sequencer::cardLand): roles need its hit counts
        case core::LandKind::Chord: return false;   // the sequencer's own (Sequencer::chordLand): it replaces the chord it dealt
        case core::LandKind::KitSwap: return false;   // the sequencer's own (Sequencer::kitLand): it reads which Grounds can play
        case core::LandKind::MuteSet:   // (the hand's flip counts are left alone: a flip of its own still waiting stays pending)
            if (l.a >= cap::kLanes) return false;
            if (!(tp.songMutes >> l.a & 1)) {
                const uint16_t b = (uint16_t)(1u << l.a);
                tp.songMuteWas = (uint16_t)(pj.sounds[l.a].mute ? tp.songMuteWas | b : tp.songMuteWas & ~b);
                tp.songMutes = (uint16_t)(tp.songMutes | b);
            }
            pj.sounds[l.a].mute = l.v ? 1 : 0;
            return true;
        case core::LandKind::PhraseNow: return false;   // the sequencer's own (Sequencer::latchPhrase): its latch
    }
    return false;
}

}  // namespace app
