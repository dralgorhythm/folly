#pragma once
#include <stdint.h>

#include "app/Ui.h"
#include "board/RandomHands.h"
#include "fx/lane/LaneFx.h"

// What a board session plays to load the audio (board/Session.h SessionParts): one part after another, each with a line of its own in
// NEMDIAG.TXT. Like the view tour (board/SessionViews.h) it works the panel, so a host test walks it (tests/board/test_session_views.cpp).
namespace board {

class PartTour {
   public:
    // Songs: the demo and the dearest Starters with every lane on, FILL held for the second half.
    // Moves: what a player does in the middle of a song that costs the most, first on the full mix, then on the demo.
    // AtOnce: every knob a song can hold gliding on ten busy lanes, then the MORPH pedal sweeping as many again as TEMP can hold: the dearest a player can ask for.
    // Vending, Mirror: the two heaviest Starters, every lane on; one song a run, so the run's split by lane and effect is that song's.
    enum Kind : uint8_t { Songs, Moves, AtOnce, Vending, Mirror, Slots, Twelve, Retune, Hands, NewFx, NewPages, NewWorld, NewEngine, Keys, Fills, Worlds, Lists, Cables, Unplugged, NewKnobs, Saves, Opens, Random };
    // Slots: a lane's own effects (fx/lane/LaneFx.h) over the scene as it plays, one kind at a time and then on more lanes: slotLoad().
    // Twelve: the three densest Starters, every lane on, AMP, ROOM and ROOM on the first four lanes: as many effects as a song may run (#1427).
    // Retune: the synth lanes on MODAL, still, then every knob of all of them moved in one block, over and over (#1603).
    // Hands: two knobs turned fast on each of the four densest Starters, then TEMP held, its knobs thrown, and let go.
    // NewFx: each lane effect's place on the FX page, its knobs turned, over the heaviest Starter. NewPages: the knock's page and FINDS over the heaviest.
    // NewWorld: SWITCHYARD's depot in two Starters and in its own, their lanes riding it, then its knobs turned, then doors held. NewEngine: every synth lane on STRING's PIPE, then on BOW's three hands, then CELLO from silence, the card's bowed basses, and a lane through every engine by TYPE.
    // Keys: a lane played from its lane keys over the dearest Starter: a hand's worth of notes held and changed, eight lit, both with two knobs turned, then a take (#1929).
    // Fills: FILL held over the full mix, every lane rolling on the bar's last step with its locks, without a SCALE and with one: the sequencer's dearest block (tests/qemu/kernels.cpp, seq.step.fill).
    // Worlds: WORLD's page, its first knob through every World there is, ten lanes playing (#1908); with DBOY_FOUR_WORLDS also four at once, and with TEMP held.
    // Lists: SOUNDS on a lane that plays a sample, over a song, with the card's whole library: a category scrolled, category after category, then one role's sounds (#1873).
    // Cables: MIDI OUT cabled into MIDI IN and SYNC OUT into SYNC IN: ten lanes on ten channels with START and a clock, pulses at 2 a beat, then at 24, then CABLES open
    // while they come. What came back is counted (board/CableCount.h). Without the cables each part ends the same.
    // Unplugged: nothing in SYNC IN, PULSES IN on FOLLOW, PLAY: Folly waits, unless the open socket hears noise as a clock (#2126).
    // NewKnobs: the knobs that filled every page to eight (#2093 to #2114), on every lane of the dearest Starter: the strip's, the mix's own, four movers on the mix, all of these together,
    // LOOP IN, and the struck engines' (#2099's, an effect's own, are in Slots).
    // Saves: songs saved and loaded on PROJECTS while one plays, a press by itself every few seconds, so that a part's longest pass is that press; then songs left with changes and with new notes (#1864). Before them a keep, so that
    // the card has been written to when PROJECTS opens. Opens: PROJECTS first, before anything is written, then a save. Both in the hands' own folder.
    // Random: hands at random (board/RandomHands.h), a minute a part. Part n has the seed `first` + n in its name, and plays on in the song the one before left.
    explicit PartTour(Kind k, int first = 0) : kind_(k), first_(first) {}
    void begin(Kind k, int first = 0) {   // from the start, in place
        kind_ = k;
        first_ = first;
        at_ = -1;
        ended_ = true;
        started_ = false;
    }
    static int count(Kind k);

    // Once a pass of the main loop. True when a part has just ended: name() says which one, until the next pass.
    bool step(app::Ui& ui, app::Project& pj, app::Transport& tp, uint32_t now);
    bool started() const { return started_; }   // this pass opened a part: what is measured starts here
    const char* name() const;
    int at() const { return at_; }
    uint32_t presses() const { return hands_.done(); }   // Random: the part's keys and turns
    bool done() const { return at_ >= count(kind_); }

   private:
    static constexpr int kRandomParts = 10, kRandomSecs = 60;   // count-ok: a run of ten minutes: one that hangs leaves the other runs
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

// What part `part` of Slots puts on lane `lane`; WET at a half, so an effect and its lane are both heard. The runner lays it on the instrument: no
// key does yet.
fx::lane::Settings slotLoad(int part, int lane);

// The cards of Moves' CARDS, by id: the one that closes every filter, and the two that replay every lane
inline constexpr uint16_t kDearCard[] = {19, 53, 54};
inline constexpr int kDearCards = sizeof(kDearCard) / sizeof(kDearCard[0]);

// The stress scene as a song of one slot that loops, cap::kSongKnobs of its knobs gliding end to end over the slot: every lane's FILTER, then its sound.
void makeAtOnceScene(app::Project& pj);

}  // namespace board
