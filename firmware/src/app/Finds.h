// FINDS: things in a scene that turn up as a player tries what the instrument can do. A row of kFindRows is one thing.
// This file notices: from the main loop, a pass at a time, what is heard while it plays. The audio interrupt does nothing for it.
//
//  - A thing is found by something HEARD that the player set going: a lane that already did it when the song came in does not count (`given_`).
//  - It is told after STOP, never over the music.
//  - It belongs to the instrument and not to a song: no load, UNDO or update takes it back. It is kept in MY FOLLY/FINDS.TXT.
#pragma once


#include <stdint.h>

#include "app/Fmt.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "core/Capacity.h"

namespace app {

struct Transport;

enum class FindPlace : uint8_t { Beach, Village, Woods, Lake, Count };   // PLACE's order

using LaneBits = uint16_t;
static_assert(cap::kLanes <= 16, "LaneBits has a bit per lane");

struct FindsIn {
    const Project& pj;
    const SampleLib& lib;
    int ground = 0;
    LaneBits sparse = 0;                // played a little in the bar before
    LaneBits played = 0;                // played in this bar or the one before
    LaneBits rewritten = 0;             // a World's printed steps, changed since
    uint32_t thrown[cap::kSendSlots] = {};   // Ui::thrown
    LaneBits kept = 0;                  // sounds saved as a preset since the song came in
    LaneBits tapped = 0;                // a beat tapped in on the step keys
    bool redone = false;                // UNDO, and back
    bool borrowed = false;              // now, and not when the song came in
    bool ownSong = false;               // loaded from the card, or its row was changed
    bool ownCard = false;               // a card made here lies on the table, and the song did not lay it
    bool swapped = false;               // a whole kit landed while playing
    bool bent = false;                  // TEMP holds at least two values away from home
};

struct FindRow {
    enum When : uint8_t { Kept, Hand };   // Kept: the song says so. Hand: what the hands hold now
    enum End : uint8_t { AsItLasts, AsItIsLetGo, AsTheSongEnds };
    uint8_t id;           // on the card: append-only, never reused
    FindPlace place;
    When when;
    End end;
    uint8_t steps;        // how long it has to last
    const char* name;     // capitals
    const char* hint;     // at most kHintMax characters
    const char* page;
    LaneBits (*lanes)(const FindsIn&);   // doing it now
};
constexpr int kHintMax = 38;
constexpr int kFindsAPlace = 8;   // a lane key for each
constexpr int kFinds = kFindsAPlace * (int)FindPlace::Count;
extern const FindRow kFindRows[kFinds];   // in FindPlace order. Id 64 is taken (kAcross)
constexpr int firstOf(FindPlace p) { return (int)p * kFindsAPlace; }

class Finds {
   public:
    static constexpr int kKept = 48;    // room for a later build's
    static constexpr int kLine = 20;    // "255 " + a song's name + its end
    static constexpr int kText = kKept * kLine;

    // Another song is in memory.
    void songCame(const Project& pj, const SampleLib& lib);
    // Written whole by the machine (a copy, a paste, NEXT PART, KEEP THAT, a Starter): not the player's.
    void groundCame(const Project& pj, const SampleLib& lib, int ground);
    // PRINT has just written a World's steps into the lane.
    void printed(const Project& pj, int ground, int lane);
    void undone(const Project& pj, bool again);   // past the print, what is in the lane is no change of it
    void soundKept(int lane) { saved_ |= (LaneBits)(1u << lane); }
    void tapped(int ground, int pos, bool on);   // a step key turned `pos` of the Ground's pool on or off
    void kitPosted() { swapped_ = true; }
    // Call each pass of the main loop. `heard`: false while the player's doing can't be told from what plays (an export, the show).
    void tick(const FindsIn& in, const Transport& tp, bool heard);

    bool found(int row) const { return at(kFindRows[row].id) >= 0 && !untold(row); }
    int foundIn(FindPlace p) const { int n = 0; for (int i = firstOf(p), k = 0; k < kFindsAPlace; ++i, ++k) n += found(i); return n; }
    bool untold(int row) const { return untold_ >> row & 1; }
    const char* song(int row) const { const int i = at(kFindRows[row].id); return i < 0 ? "" : kept_[i].song; }
    bool all() const { return untold_ == 0 && everyOne(); }
    static constexpr uint8_t kAcross = 64;   // no find's id: the shore has been seen from across the water (Ui::lastEvening)
    bool across() const { return at(kAcross) >= 0; }
    void crossed(const char* song) { if (keep(kAcross, song)) due_ = true; }
    int tell();   // the next row to say, or -1

    void print(Str<kText>& o) const;
    void parse(const char* text);
    bool due() const { return due_; }   // the file is behind
    void wrote() { due_ = false; }

   private:
    struct Entry { uint8_t id; char song[sizeof(Project::name)]; };
    struct Going { int32_t since; LaneBits lanes, struck; };   // doing it since step `since`, and those that played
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
    uint8_t hits_[2][cap::kLanes] = {};   // this bar's and the last one's
    int32_t bar_ = -1, step_ = -1;
    uint32_t playGen_ = 0;
    int8_t printGround_ = -1, printLane_ = 0;   // the last World's pass printed (none: -1); printSum_: its steps then
    uint32_t printSum_ = 0;
    LaneBits rewritten_ = 0;
    LaneBits saved_ = 0;
    bool redone_ = false;
    bool swapped_ = false;
    uint32_t songEnds_ = 0, rowGiven_ = 0;   // Transport::songEnds as last seen; the song's row as it came in
    int8_t tapGround_ = -1;
    uint64_t taps_[cap::kLanes] = {};   // tapped in on that Ground: a bit each
    uint16_t borrowGiven_[cap::kGrounds] = {};   // a bit per progression slot borrowed when the song came in
    static_assert(cap::kChordSlots <= 16 && cap::kMaxSteps <= 64, "a bit per slot, a bit per step");
    static_assert(kFinds <= 32, "untold_ has a bit per row");
};

}  // namespace app
