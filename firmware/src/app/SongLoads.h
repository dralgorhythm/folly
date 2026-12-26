#pragma once
#include <stdint.h>

#include "app/Fmt.h"
#include "app/NotesMark.h"
#include "app/SongSwap.h"
#include "app/Transport.h"
#include "app/Undo.h"
#include "app/roles/CardStore.h"
#include "app/roles/EngineControl.h"

// A song coming in, split out of Ui: one loaded from a slot while stopped, one chosen while another plays (it waits beside that one and takes its
// place on a bar line, app/SongSwap.h), and the change of song UNDO or REDO turns back the same way. This holds the song that waits, posts it once
// its samples are in, finishes the one that has landed and says how it came. What the panel itself does about another song (its takes, cards, held
// keys and pages) stays with Ui, behind SongHost. The slots' own work (save, delete, copy) and keeping work are not here. Main loop only.
namespace app {

class Panel;

// What a change of song asks of the panel it happens on.
class SongHost {
   public:
    virtual bool songEdited() = 0;            // the song in memory has changes no save holds
    virtual bool leftEdited(const Project& song) const = 0;   // ... and so has this one, which it was until a moment ago
    virtual bool songMayWait() const = 0;     // nothing is being recorded and no show is on: a load need not stop the music
    virtual void songStops() = 0;             // the music, before a load that can't wait
    virtual void songLeaves() = 0;            // the song in memory goes for another, stopped: what is held on it is put back first
    virtual void songLoaded(bool asLeft) = 0; // another is in memory, stopped (asLeft: with changes no save holds)
    virtual void songLanded(bool asLeft) = 0; // ... playing
    virtual void songTurnedBack() = 0;        // ... and that one was UNDO's or REDO's
    virtual void looksUnsaved() = 0;          // ... and it is known which slot has it: whether that has all of it is looked at now, not when a hand rests
    virtual void undoNow(bool again) = 0;
    virtual void copyName(const char* of, Str<16>& out) const = 0;   // that name, or with a number if a slot has it
    virtual void keepAgain() = 0;             // the work on its way to the card may not have got there

   protected:
    ~SongHost() {}
};

class SongLoads {
   public:
    SongLoads(Panel& panel, SongHost& host);

    // The slot the panel points at (Panel::slot_): now, or on a bar line if something plays. `wire`: a Program Change asks, and of a slot's
    // two songs it always brings the one with changes, where a press again brings the other.
    void tellsClock(uint8_t was);
    void load(bool wire = false);
    void tick();   // every pass: posts the song that waits once its samples are in, finishes the one that has landed
    void whole() { if (tp_.song.settled != tp_.song.landed) tick(); }   // before a hand: the board reads the panel ahead of tick(), so a song may be half in
    // UNDO or REDO of the change of song `t`, while playing and with the other song still beside this one: it is on its way back. False: not so.
    bool turnsBack(const Undo::Tag& t, bool again);
    bool posted() const { return next_.posted; }   // one has its bar line
    bool coming() const { return next_.on && tp_.playing; }   // ... or waits for its samples, or for the end of the one playing
    int stepsToGo() const { return next_.end && !next_.posted ? stepsLeft() : -1; }   // that end, -1: it comes at the bar line
    void saysUnread(int slot);                     // why that slot could not be read
    // The song in memory goes for another. With changes no save holds, a song of a slot stays on the card beside that as it is (CardStore::keepLeft). A tape of
    // the firmware's own that the player wrote notes into takes the first free slot and is of that slot from then on; so does a slot's saved song, when the
    // tape has other changes already (Beside::apart). Any other is lost to all but UNDO. The screen says which, once the load has had its say.
    void goes();
    bool nudged(const Project& song) const { return ofAnother() && !wrote(song); }   // it is still the tape it came from, for all its knobs
    void begins() { began_ = true; }   // the device started with the song in memory
    void knowsTape();   // ... which has to be known by then, while the card's room is free
    void onTape();   // the song in memory is back: if its slot has gone since, or never got it, it is of none
    // The song in memory lies in the card's room while the show plays (true), and is back (false). What the card did meanwhile is looked at then.
    void aside(bool on);
    void leftEnds(bool now);   // the song on its way to the card has got there, or not. `now`: not later

   private:
    enum : uint8_t { Load, ByUndo, ByRedo };
    enum class Face : uint8_t { Only, AsLeft, AsSaved };   // which of a slot's two songs came: the changed one first, that one again brings the saved one
    struct Next {
        bool on = false, posted = false;
        bool end = false;        // chosen in the last slot of the song that plays: it waits for that song's end, not for the next bar line
        bool wire = false;
        int16_t slot = 0;
        uint8_t tape = 0;        // CardSlots::tape of it as it was read: another card may be in by the time it lands
        int16_t missing = 0;
        int32_t bar = 0;         // the bar it was chosen in: past the next bar line it waits for no sample
        bool fellBack = false;
        Face face = Face::Only;
        uint8_t back = Load;     // not Load: the song UNDO or REDO brings back from where it waits
    };

    bool takeOpen();
    bool besides() const;   // a load goes in beside the song that plays
    void loadBeside(int slot, bool wire);
    int stepsLeft() const;
    void names(int slot, const char* name);                              // a song load, as UNDO calls it
    void says(Face face, bool fellBack, int missing);   // what a load says once it is in
    Face faceOf(int slot, bool wire);
    void stays();
    const Project* reads(int slot, Face& face, int& missing);
    void cameFrom(int slot, Face face);
    int goesTo() const;   // the slot the song in memory may be left beside, kNoSlot: none
    void leaves(const Project& song, int slot);
    bool ofFirmware() const { return undo_.beside.slot < 0 && undo_.beside.slot != kNoSlot; }
    bool keepsTwo() const;   // it came of a slot's saved song, and that tape has another it was left as
    bool ofAnother() const { return ofFirmware() || keepsTwo(); }   // no tape is its own
    bool wrote(const Project& song) const { return ofAnother() && notesMark(song) != undo_.beside.notes; }
    bool takesSlot(Project& song);
    void promised(const Project& song);
    void foundAgain();
    bool aside_ = false;
    void otherLeft();   // it has landed: the one before it is in the second project, and stays there until
    void otherGoes();   // ... the next pass, or that has another use
    SongNeed needs(const Project& next, int ground, bool row) const;
    void stages();
    void callsOff();   // the one that waits gives up its bar line
    void landed();     // what follows from the project being another song, with the music going on
    bool canTurnBack(const Undo::Tag& t, bool again) const;
    void cameBack(const Next& n);   // it has landed: the journal steps back or forth to where the project already is
    const char* kitMissing();

    Panel& p;
    SongHost& host_;
    Project& pj_;
    Transport& tp_;
    CardStore& card_;
    EngineControl& engine_;
    Undo& undo_;
    Next next_;
    Str<16> left_;             // the song a load left with changes, until the screen has said what became of it
    int8_t leftTo_ = kNoSlot;  // the slot it is on its way to
    int8_t leftAt_ = kNoSlot;  // ... or was
    Toast tell_ = kNoToast;    // what became of it
    bool full_ = false;        // it had no slot to go to
    // A song that was given a slot of its own: the row it came from (kNoSlot: none was), and its mark. One that did not get there goes back to that row if UNDO brings it.
    struct Given { uint32_t mark = 0; int8_t row = kNoSlot; uint8_t tape = 0; } fresh_, lost_;
    bool began_ = false;       // the song in memory is the one from before the power went
    bool other_ = false;       // the song in the second project has yet to go to otherFrom_ (not in the pass it landed in, whose work is the new song's)
    int8_t otherFrom_ = kNoSlot;
    // The change of song the second project remembers: the gesture it was (Undo::Tag::opened), and whether the song it holds is the one from
    // before it (UNDO lands it back on the bar) or the one after (REDO does).
    uint32_t gesture_ = 0;
    bool otherIsOld_ = false;
};

}  // namespace app
