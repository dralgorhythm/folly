#pragma once
#include <stdint.h>

#include "app/Ui.h"
#include "board/RandomHands.h"
#include "fx/lane/LaneFx.h"

// What a board session plays to load the audio: one part after another, each with a line of its own in NEMDIAG.TXT. It
// works the panel, so a host test walks it (tests/board/test_session_views.cpp).
namespace board {

class PartTour {
   public:
    // Songs: the demo and the dearest Starters, every lane on, FILL held for the second half.
    // Moves: what a player does in the middle of a song that costs the most, on the full mix, then on the demo.
    // AtOnce: every knob a song can hold gliding on ten busy lanes, then the MORPH pedal sweeping as many again: the
    // dearest a player can ask for. Vending, Mirror: the two heaviest Starters, one a run, so the run's split is that
    // song's.
    enum Kind : uint8_t {
        Songs,
        Moves,
        AtOnce,
        Vending,
        Mirror,
        Slots,
        Twelve,
        NewFx,
        NewWorld,
        NewEngine,
        Keys,
        Fills,
        Worlds,
        Lists,
        Cables,
        Unplugged,
        NewKnobs,
        Saves,
        Opens,
        Random
    };
    // Slots: a lane's own effects (slotLoad()), one kind at a time, then on more lanes.
    // Twelve: as many effects as a song may run, on the three densest Starters.
    // NewFx: each lane effect's place on the FX page, its knobs turned, over the heaviest Starter.
    // NewWorld: SWITCHYARD's depot in three songs, their lanes riding it; its knobs turned; doors held.
    // NewEngine: every synth lane on STRING's PIPE, on BOW, on CELLO from silence, on the card's bowed basses; a lane
    // through every engine by TYPE. Keys: a lane played from its lane keys over the dearest Starter: notes held and
    // changed, eight lit, a take. Fills: FILL held over the full mix, every lane rolling on the bar's last step with
    // its locks: the sequencer's dearest block. Worlds: WORLD's page on every World, ten lanes playing; four at once;
    // with TEMP held. Lists: SOUNDS on a lane that plays a sample, over a song, with the card's whole library. Cables:
    // MIDI OUT cabled into MIDI IN and SYNC OUT into SYNC IN: ten lanes on ten channels, pulses at 2 and at 24 a beat,
    // CABLES open while they come. CableCount.h counts what came back. Without the cables each part ends the same.
    // Unplugged: nothing in SYNC IN, PULSES IN on FOLLOW, PLAY: Folly must wait, unless the open socket hears noise as
    // a clock. NewKnobs: the eighth knobs on the dearest Starter: lanes' strips, the mix's own, movers on the mix, all
    // together, LOOP IN, the struck engines'. Saves: songs saved and loaded on PROJECTS while one plays, a press every
    // few seconds, so that a part's longest pass is that press; then songs left with changes. A keep comes first, so
    // the card has been written to when PROJECTS opens. Opens: PROJECTS first, before anything is written, then a save.
    // Random: hands at random (RandomHands.h), a minute a part. Part n has the seed `first` + n, and plays on in the
    // song the one before left.
    explicit PartTour(Kind k, int first = 0) : kind_(k), first_(first) {}
    void begin(Kind k, int first = 0) {   // from the start, in place
        kind_ = k;
        first_ = first;
        at_ = -1;
        ended_ = true;
        started_ = false;
    }
    static int count(Kind k);

    // Once a pass of the main loop. True when a part has just ended: name() says which, until the next pass.
    bool step(app::Ui& ui, app::Project& pj, app::Transport& tp, uint32_t now);
    bool started() const { return started_; }   // this pass opened a part: measuring starts here
    const char* name() const;
    int at() const { return at_; }
    uint32_t presses() const { return hands_.done(); }   // Random: the part's keys and turns
    bool done() const { return at_ >= count(kind_); }

   private:
    // a run of ten minutes: one that hangs leaves the other runs
    static constexpr int kRandomParts = 10, kRandomSecs = 60;
    bool random(app::Ui& ui, app::Transport& tp, uint32_t now);
    Kind kind_;
    int first_ = 0;
    RandomHands hands_;
    char name_[12] = {};
    int at_ = -1;
    bool ended_ = true, started_ = false;
    uint32_t from_ = 0;
    int steps_ = 0;
};

// What Slots puts on lane `lane`; WET at a half, so an effect and its lane are both heard. The runner lays it on the
// instrument.
fx::lane::Settings slotLoad(int part, int lane);

// Moves' CARDS, by id: the one that closes every filter, and the two that replay every lane.
inline constexpr uint16_t kDearCard[] = {19, 53, 54};
inline constexpr int kDearCards = sizeof(kDearCard) / sizeof(kDearCard[0]);

// One slot that loops, cap::kSongKnobs of its knobs gliding end to end over it: every lane's FILTER, then its sound.
void makeAtOnceScene(app::Project& pj);

}   // namespace board
