// The audio interrupt's side of the landings (core/Landing.h): what the main loop has posted and has not landed yet, and what each kind
// does when it lands. The sequencer takes the queue at the start of every block and lands what is due at each step line, before it reads
// that step, so a change posted in a step's block can land on that step. Bounded: at most cap::kLandings waiting, each looked at once a step.
#pragma once
#include <stdint.h>

#include "app/Model.h"
#include "app/Transport.h"
#include "core/Landing.h"
#include "core/Cold.h"

namespace app {

class Landings {
   public:
    // Start of a block. What does not fit waits in the ring for a later block.
    void take(core::LandingRing& ring) {
        core::Landing l;
        while (n_ < cap::kLandings && ring.pop(l)) due_[n_++] = l;
    }
    // A step line `place` steps into the Ground: `fn(landing)` for each change due on it, in the order they were posted. `all`: every change
    // now (the sequencer has stopped: nothing waits for a bar that will not come).
    template <class Fn>
    DBOY_COLD void land(uint32_t place, bool all, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (all || core::onGrid(place, due_[i].grid)) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    // The same for the changes `want(landing)` picks; the others wait as they were.
    template <class Want, class Fn>
    DBOY_COLD void landIf(uint32_t place, bool all, Want&& want, Fn&& fn) {
        int k = 0;
        for (int i = 0; i < n_; ++i) {
            if (want(due_[i]) && (all || core::onGrid(place, due_[i].grid))) fn(due_[i]);
            else due_[k++] = due_[i];
        }
        n_ = k;
    }
    bool has(core::LandKind kind) const {
        for (int i = 0; i < n_; ++i) if (due_[i].kind == kind) return true;
        return false;
    }
    int waiting() const { return n_; }

   private:
    core::Landing due_[cap::kLandings];
    int n_ = 0;
};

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
