#pragma once
#include <stdint.h>

#include "app/Ui.h"
#include "board/RandomHands.h"
#include "fx/lane/LaneFx.h"

// What a board session plays to load the audio: one part after another, each with its own line in NEMDIAG.TXT
// (tests/board/test_session_views.cpp).
namespace board {

class PartTour {
   public:
    // Songs: the demo and the costliest Starters, then with FILL held. Moves: the costliest things a player does
    // mid-song. AtOnce: every knob a song can hold gliding on ten busy lanes, then the MORPH pedal. Vending, Mirror:
    // the two heaviest Starters.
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
        Live,
        Newest,
        Files,
        Random
    };
    // Slots: a lane's own effects (slotLoad()). Twelve: as many effects as a song may run. NewFx: each lane effect on
    // the FX page. NewWorld: SWITCHYARD's depot. NewEngine: every synth lane on one engine, then one lane through all
    // by TYPE. Keys: a lane played from its lane keys. Fills: FILL held, every lane rolling on the bar's last step with
    // its locks: the sequencer's costliest block. Worlds: every World, then four at once. Lists: SOUNDS over a song.
    //   Cables: MIDI OUT cabled into MIDI IN and SYNC OUT into SYNC IN (CableCount.h). Unplugged: nothing in SYNC IN,
    // PULSES IN on FOLLOW, PLAY: Folly must wait. NewKnobs: the eighth knobs. Saves: songs saved and loaded while one
    // plays; a keep comes first, so the card has been written to when PROJECTS opens. Opens: PROJECTS first, before
    // anything is written, then a save. Live: the heaviest songs with all of live input (LoadScenes.h). Newest:
    // what 1.1 adds. Files: what the card costs (CardTimes.h), stopped or under a whole song. Random: hands at random
    // (RandomHands.h), a minute a part. Part n has the seed `first` + n and goes on in the last part's song.
    explicit PartTour(Kind k, int first = 0) : kind_(k), first_(first) {}
    void begin(Kind k, int first = 0) {   // in place
        kind_ = k;
        first_ = first;
        at_ = -1;
        ended_ = true;
        started_ = false;
    }
    static int count(Kind k);

    // True when a part has just ended: name() is its name until the next pass.
    bool step(app::Ui& ui, app::Project& pj, app::Transport& tp, uint32_t now);
    bool started() const { return started_; }   // this pass opened a part: measuring starts here
    const char* name() const;
    int at() const { return at_; }
    uint32_t mostHoldUs() const;   // of this part, the longest the panel may hold the sound; 0: no limit
    uint32_t presses() const { return hands_.done(); }   // Random: the part's keys and turns
    bool done() const { return at_ >= count(kind_); }
    void cut() { cut_ = true; }   // the part ends at the next step, before its time

   private:
    // one that hangs leaves the others
    static constexpr int kRandomParts = 10, kRandomSecs = 60;
    bool random(app::Ui& ui, app::Transport& tp, uint32_t now);
    Kind kind_;
    int first_ = 0;
    RandomHands hands_;
    char name_[12] = {};
    int at_ = -1;
    bool ended_ = true, started_ = false, cut_ = false;
    uint32_t from_ = 0;
    int steps_ = 0;
};

// WET at a half, so the effect and its lane are both heard.
fx::lane::Settings slotLoad(int part, int lane);

// one closes every filter, two replay every lane
inline constexpr uint16_t kDearCard[] = {19, 53, 54};
inline constexpr int kDearCards = sizeof(kDearCard) / sizeof(kDearCard[0]);

// One slot that loops, cap::kSongKnobs knobs gliding over it.
void makeAtOnceScene(app::Project& pj);

// The Live view tour's song: LEMON SODA loaded from PROJECTS, as a player does, its FM lane on PRISM. Made as a scene
// at the start it had no kit from the card yet, and played at half its load (K22).
void playLiveSong(app::Ui& ui, app::Project& pj, app::Transport& tp);

}   // namespace board
