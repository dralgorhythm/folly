// FINDS (INFO's third page): things in a scene that turn up as a player tries what the instrument can do. A row of kFindRows is one thing.
// This file notices: from the main loop, a pass at a time, what is heard while it plays. The audio interrupt does nothing for it.
//
//  - A thing is found by something HEARD that the player set going: a lane that already did it when the song came in does not count (`given_`).
//  - It is told after STOP, never over the music.
//  - It belongs to the instrument and not to a song: no load, UNDO or update takes it back. It is kept in MY FOLLY/FINDS.TXT.
#pragma once

#ifndef DBOY_FINDS
#define DBOY_FINDS 0   // staged (docs/BOARD_TESTING.md)
#endif

#if DBOY_FINDS
#include <stdint.h>

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "core/Capacity.h"

namespace app {

struct Transport;

enum class FindPlace : uint8_t { Beach, Village, Woods, Lake, Count };   // the order PLACE turns through

using LaneBits = uint16_t;
static_assert(cap::kLanes <= 16, "LaneBits has a bit per lane");

struct FindsIn {   // what a rule may look at
    const Project& pj;
    const SampleLib& lib;
    int ground = 0;
    LaneBits sparse = 0;                // lanes that played a little in the bar before, and not much
    LaneBits played = 0;                // lanes that played at all in this bar or the one before
    LaneBits rewritten = 0;             // the lane whose steps are a World's, printed, and have been changed since
    uint32_t thrown[cap::kSendSlots] = {};   // Ui::thrown
    // What the player has done, that a song doesn't say by itself
    LaneBits kept = 0;                  // lanes whose sound was saved as a preset since the song came in
    LaneBits tapped = 0;                // lanes with a beat tapped in on the step keys
    bool redone = false;                // UNDO, and back
    bool borrowed = false;              // the chord that sounds now is borrowed, and was not when the song came in
    bool ownSong = false;               // the song is one of the player's: loaded from the card, or its row was changed since it came in
    bool ownCard = false;               // a card made here lies on the table, and it wasn't the song that laid it
    bool swapped = false;               // a whole kit has landed while the song played
    bool bent = false;                  // TEMP is held, with at least two values away from home
};

struct FindRow {
    enum When : uint8_t { Kept, Hand };   // Kept: the song says so, and may have when it came in. Hand: what the hands hold now
    enum End : uint8_t { AsItLasts, AsItIsLetGo, AsTheSongEnds };
    uint8_t id;           // on the card: append-only, never used again for another thing
    FindPlace place;
    When when;
    End end;
    uint8_t steps;        // how long it has to last
    const char* name;     // capitals, as the panel says it
    const char* hint;     // at most kHintMax characters
    const char* page;     // where it is done
    LaneBits (*lanes)(const FindsIn&);   // the lanes that do it now
};
constexpr int kHintMax = 38;
constexpr int kFindsAPlace = 8;   // a lane key for each
constexpr int kFinds = kFindsAPlace * (int)FindPlace::Count;
extern const FindRow kFindRows[kFinds];   // a place's eight together, the places in their order. Id 64 is taken (Finds::kAcross)
constexpr int firstOf(FindPlace p) { return (int)p * kFindsAPlace; }

class Finds {
   public:
    static constexpr int kKept = 48;    // the most the file holds: every thing there is, and room for a later build's
    static constexpr int kLine = 20;    // "255 " + a song's name + its end
    static constexpr int kText = kKept * kLine;

    // Another song is in memory: what it does by itself is not the player's
    void songCame(const Project& pj, const SampleLib& lib);
    // Ground `ground` was written whole by the machine (a copy, a paste, NEXT PART, KEEP THAT, a Starter): nor is what that does by itself
    void groundCame(const Project& pj, const SampleLib& lib, int ground);
    // PRINT has just written what a World played on lane `lane` of Ground `ground` into its steps
    void printed(const Project& pj, int ground, int lane);
    void undone(const Project& pj, bool again);   // UNDO, or back (`again`). Past the print, what is in the lane is no change of it
    void soundKept(int lane) { saved_ |= (LaneBits)(1u << lane); }   // SAVE PRESET
    void tapped(int ground, int pos, bool on);   // a step key turned the step at `pos` of the Ground's pool on or off
    void kitPosted() { swapped_ = true; }   // KITS: it lands on the bar
    // A pass of the main loop. `heard`: false while nothing the player does can be told from what plays (an export, the show)
    void tick(const FindsIn& in, const Transport& tp, bool heard);

    bool found(int row) const { return at(kFindRows[row].id) >= 0 && !untold(row); }   // as the page shows it
    int foundIn(FindPlace p) const { int n = 0; for (int i = firstOf(p), k = 0; k < kFindsAPlace; ++i, ++k) n += found(i); return n; }
    bool untold(int row) const { return untold_ >> row & 1; }
    const char* song(int row) const { const int i = at(kFindRows[row].id); return i < 0 ? "" : kept_[i].song; }   // the song it was found in
    bool all() const { return untold_ == 0 && everyOne(); }   // every one of them, and told
    static constexpr uint8_t kAcross = 64;   // its line in the file, no find's: the shore has been seen from across the water (Ui::lastEvening)
    bool across() const { return at(kAcross) >= 0; }
    void crossed(const char* song) { if (keep(kAcross, song)) due_ = true; }
    int tell();   // the next row to say, or -1; from here on the page shows it

    void print(Str<kText>& o) const;
    void parse(const char* text);
    bool due() const { return due_; }   // the file is behind
    void wrote() { due_ = false; }

   private:
    struct Entry { uint8_t id; char song[sizeof(Project::name)]; };
    struct Going { int32_t since; LaneBits lanes, struck; };   // the lanes that have done it since step `since`, and those of them that played
    int at(uint8_t id) const;
    bool everyOne() const { for (const FindRow& r : kFindRows) if (at(r.id) < 0) return false; return true; }
    bool keep(uint8_t id, const char* song);
    void rests();
    void turnsUp(int row, const char* song);

    Entry kept_[kKept] = {};
    int n_ = 0;
    uint32_t untold_ = 0;
    bool due_ = false;
    LaneBits given_[cap::kGrounds][kFinds] = {};
    LaneBits says_[kFinds] = {};   // the lanes a Kept row held for as this step began
    Going going_[kFinds] = {};
    uint32_t hitAt_[cap::kLanes] = {};
    uint8_t hits_[2][cap::kLanes] = {};   // count-ok: this bar's and the last one's
    int32_t bar_ = -1, step_ = -1;
    uint32_t playGen_ = 0;
    int8_t printGround_ = -1, printLane_ = 0;   // the last World's pass printed (none: -1), and its steps as they were then
    uint32_t printSum_ = 0;
    LaneBits rewritten_ = 0;
    LaneBits saved_ = 0;   // (FindsIn::kept)
    bool redone_ = false;
    bool swapped_ = false;
    uint32_t songEnds_ = 0, rowGiven_ = 0;   // Transport::songEnds as last seen; the song's row as it came in, as one number
    int8_t tapGround_ = -1;
    uint64_t taps_[cap::kLanes] = {};   // the steps tapped in on that Ground: a bit each
    uint8_t borrowGiven_[cap::kGrounds] = {};   // a bit per slot of its progression that was borrowed when the song came in
    static_assert(cap::kChordSlots <= 8 && cap::kMaxSteps <= 64, "a bit per slot, a bit per step");
    static_assert(kFinds <= 32, "untold_ has a bit per row");
};

}  // namespace app
#endif
