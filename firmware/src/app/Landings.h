// The audio interrupt's side of the landings (core/Landing.h). The sequencer takes the queue at the start of every
// block and lands what is due at each step line, before it reads that step. At most cap::kLandings wait, each looked at
// once a step.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// A change UNDO can call off before it lands. The others: FILL's key is held or not, TEMP goes home whatever comes
// after it, and a phrase latch follows from an edit UNDO already has.
constexpr bool canCallOff(core::LandKind k) {
    return k == core::LandKind::MuteFlip || k == core::LandKind::CardLand || k == core::LandKind::CardLift ||
        k == core::LandKind::Chord || k == core::LandKind::KitSwap;
}
// Main loop: posts a change. False: the queue is full.
inline bool postLanding(Transport& tp, const core::Landing& l) {
    if (!tp.landings.push(l)) return false;
    if (canCallOff(l.kind) && tp.sinceNext < 255) ++tp.sinceNext;
    return true;
}
// Main loop, audio held: the newest change that waits is called off, and `l` is what it was. False: none, or the Ground
// queued to play next is newer (Transport::nextPat: the caller's to call off).
DBOY_COLD inline bool callOff(Transport& tp, core::Landing& l) {
    if (tp.nextPat >= 0 && !tp.sinceNext) return false;
    tp.due.take(tp.landings);
    if (!tp.due.takeNewest([](const core::Landing& d) { return canCallOff(d.kind); }, l)) return false;
    if (tp.sinceNext) --tp.sinceNext;
    if (l.kind == core::LandKind::MuteFlip && l.a < cap::kLanes) tp.muteFlips[l.a] = (uint8_t)(tp.muteFlips[l.a] - 1);
    if (l.kind == core::LandKind::KitSwap) tp.kit.posted = tp.kit.landed;   // one swap waits at a time
    return true;
}

// What these changes do when they land (audio interrupt); Sequencer::landOne handles every kind. False: its target is
// out of range, dropped.
inline bool muteFlipLands(Project& pj, Transport& tp, const core::Landing& l) {
    if (l.a >= cap::kLanes) return false;
    handFlipsMute(pj, tp, l.a);   // the hand's now: the song's end leaves it
    tp.muteLanded[l.a] = (uint8_t)l.v;
    return true;
}
// the hand's flip counts are left alone: a flip of its own still waiting stays pending
inline bool muteSetLands(Transport& tp, const core::Landing& l) {
    if (l.a >= cap::kLanes) return false;
    tp.songMuted = (uint16_t)(l.v ? tp.songMuted | 1u << l.a : tp.songMuted & ~(1u << l.a));
    tp.songMutes = (uint16_t)(tp.songMutes | 1u << l.a);
    tp.cards.lastWord(l.a);
    return true;
}
inline bool fillLands(Transport& tp, const core::Landing& l) {   // the hold Energy's ramp reads at this step line
    if (l.a > FH_DRAIN) return false;
    tp.fillLanded = l.a;
    return true;
}

}   // namespace app
