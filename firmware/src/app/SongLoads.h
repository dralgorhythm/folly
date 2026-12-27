#pragma once
#include <stdint.h>

#include "app/Fmt.h"
#include "app/NotesMark.h"
#include "app/SongSwap.h"
#include "app/Transport.h"
#include "app/Undo.h"
#include "app/roles/CardStore.h"
#include "app/roles/EngineControl.h"

// A song coming in: loaded while stopped, chosen while another plays (it lands on a bar line, app/SongSwap.h), or turned back by UNDO or REDO. The panel's own part stays with Ui, behind SongHost. Main loop only.
namespace app {

class Panel;

class SongHost {
   public:
    virtual bool songEdited() = 0;            // changes no save holds
    virtual bool leftEdited(const Project& song) const = 0;   // the same, of the song that has just left
    virtual bool songMayWait() const = 0;     // nothing is recorded and no show is on: a load need not stop the music
    virtual void songStops() = 0;             // before a load that can't wait
    virtual void songLeaves() = 0;            // the song is about to go, stopped: the host must put back what is held on it
    virtual void songLoaded(bool asLeft) = 0; // another is in memory, stopped. asLeft: with changes no save holds
    virtual void songLanded(bool asLeft) = 0; // the same, playing
    virtual void songTurnedBack() = 0;        // the one that landed was UNDO's or REDO's
    virtual void looksUnsaved() = 0;          // whether its slot has all of it must be checked now, not when a hand rests
    virtual void undoNow(bool again) = 0;
    virtual void copyName(const char* of, Str<16>& out) const = 0;   // `of`, with a number added if a slot has that name
    virtual void keepAgain() = 0;             // the work on its way to the card may not have got there

   protected:
    ~SongHost() {}
};

class SongLoads {
   public:
    SongLoads(Panel& panel, SongHost& host);

    // The slot the panel points at: now, or on a bar line if something plays. `wire`: a Program Change always brings the slot's song with changes; a press again brings the other.
    void load(bool wire = false);
    void tick();   // call every pass
    void whole() { if (tp_.song.settled != tp_.song.landed) tick(); }   // before a hand or a wire, down or up: the board reads the panel ahead of tick(), so a song may be half in
    // UNDO or REDO of the change of song `t`, playing, with the other song still beside this one. False: not so.
    bool turnsBack(const Undo::Tag& t, bool again);
    bool posted() const { return next_.posted; }
    bool coming() const { return next_.on && tp_.playing; }   // posted, or waiting for its samples or for the playing song's end
    int stepsToGo() const { return next_.end && !next_.posted ? stepsLeft() : -1; }   // steps to the playing song's end; -1: it comes at the bar line
    void saysUnread(int slot);
    // The song in memory goes for another. A slot's song with unsaved changes is kept beside the saved one (CardStore::keepLeft). A changed firmware tape takes the first free slot and is of that slot from then on; so does a slot's saved song when the tape already has other changes (Beside::apart). Any other is lost to all but UNDO.
    void goes();
    bool nudged(const Project& song) const { return ofAnother() && !wrote(song); }   // still the tape it came from, for all its knobs
    void begins() { began_ = true; }   // the device started with the song in memory
    void knowsTape();   // call before goes(), while the card's room is free
    void onTape();   // the song is back: if its slot is gone, it is of none
    // true: the song lies in the card's room while the show plays; false: it is back, and what the card did meanwhile is looked at.
    void aside(bool on);
    void leftEnds(bool now);   // the song on its way to the card has got there, or not. `now`: don't wait

   private:
    enum : uint8_t { Load, ByUndo, ByRedo };
    enum class Face : uint8_t { Only, AsLeft, AsSaved };   // which of a slot's two songs came: the changed one first
    struct Next {
        bool on = false, posted = false;
        bool end = false;        // it waits for the playing song's end, not the next bar line
        bool wire = false;
        int16_t slot = 0;
        uint8_t tape = 0;        // as it was read: another card may be in when it lands
        int16_t missing = 0;
        int32_t bar = 0;         // the bar it was chosen in: past the next bar line it waits for no sample
        bool fellBack = false;
        Face face = Face::Only;
        uint8_t back = Load;     // not Load: UNDO or REDO brings it back
    };

    bool takeOpen();
    bool besides() const;
    void loadBeside(int slot, bool wire);
    int stepsLeft() const;
    void names(int slot, const char* name);                              // the load's gesture, for UNDO
    void says(Face face, bool fellBack, int missing);   // once it is in
    Face faceOf(int slot, bool wire);
    void stays();
    const Project* reads(int slot, Face& face, int& missing);
    void cameFrom(int slot, Face face);
    int goesTo() const;   // the slot the song may be left beside, kNoSlot: none
    void leaves(const Project& song, int slot);
    bool ofFirmware() const { return undo_.beside.slot < 0 && undo_.beside.slot != kNoSlot; }
    bool keepsTwo() const;   // it came of a slot's saved song, and that tape has another it was left as
    bool ofAnother() const { return ofFirmware() || keepsTwo(); }
    bool wrote(const Project& song) const { return ofAnother() && notesMark(song) != undo_.beside.notes; }
    bool takesSlot(Project& song);
    void promised(const Project& song);
    void foundAgain();
    bool aside_ = false;
    void otherLeft();   // it has landed: the song before it stays in the second project
    void otherGoes();   // until that has another use
    SongNeed needs(const Project& next, int ground, bool row) const;
    void stages();
    void callsOff();
    void landed();     // with the music going on
    bool canTurnBack(const Undo::Tag& t, bool again) const;
    void cameBack(const Next& n);   // it has landed: the journal steps to where the project already is
    const char* kitMissing();

    Panel& p;
    SongHost& host_;
    Project& pj_;
    Transport& tp_;
    CardStore& card_;
    EngineControl& engine_;
    Undo& undo_;
    Next next_;
    Str<16> left_;             // the song a load left with changes, until the screen has told
    int8_t leftTo_ = kNoSlot;  // the slot it is on its way to
    int8_t leftAt_ = kNoSlot;  // the slot it was on its way to
    Toast tell_ = kNoToast;
    bool full_ = false;        // it had no slot to go to
    // A song given a slot: the row it came from (kNoSlot: none) and its mark. If it did not get there, UNDO brings it back to that row.
    struct Given { uint32_t mark = 0; int8_t row = kNoSlot; uint8_t tape = 0; } fresh_, lost_;
    bool began_ = false;       // the song is from before the power went
    bool other_ = false;       // the second project's song has yet to go to otherFrom_; not in the pass it landed in
    int8_t otherFrom_ = kNoSlot;
    // The change of song the second project remembers (Undo::Tag::opened), and whether it holds the song before it (UNDO lands it) or after it (REDO).
    uint32_t gesture_ = 0;
    bool otherIsOld_ = false;
};

}  // namespace app
