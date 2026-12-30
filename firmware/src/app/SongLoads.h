#pragma once
#include <stdint.h>

#include "app/Fmt.h"
#include "app/NotesMark.h"
#include "app/SongSwap.h"
#include "app/Transport.h"
#include "app/Undo.h"
#include "app/roles/CardStore.h"
#include "app/roles/EngineControl.h"

// A song coming in: loaded while stopped, chosen while another plays (it lands on a bar line, app/SongSwap.h), or back
// by UNDO or REDO. Ui does the panel's part, behind SongHost. Main loop only.
namespace app {

class Panel;

class SongHost {
   public:
    virtual bool songEdited() = 0;
    virtual bool leftEdited(const Project& song) const = 0;   // the same, for the song that has just left
    virtual bool songMayWait() const = 0;   // nothing is recorded and no show is on: a load need not stop the music
    virtual void songStops() = 0;   // before a load that can't wait
    // the song is about to go, stopped: the host must put back what cards, TEMP and takes hold on it
    virtual void songLeaves() = 0;
    virtual void songLoaded(bool asLeft) = 0;   // stopped. asLeft: with changes no save holds
    virtual void songLanded(bool asLeft) = 0;   // the same, playing
    virtual void songTurnedBack() = 0;   // by UNDO or REDO, playing
    // check at once whether its slot has all of it, not when the hands rest
    virtual void looksUnsaved() = 0;
    virtual void saveStops(int slot) = 0;   // one that waits to go there is off
    virtual void saveGoes() = 0;   // a save that waits for the card is written at once
    virtual void undoNow(bool again) = 0;
    // with a number added if a slot has that name
    virtual void copyName(const char* of, Str<24>& out) const = 0;
    virtual void keepAgain() = 0;   // the work on its way to the card may not have got there

   protected:
    ~SongHost() {}
};

class SongLoads {
   public:
    SongLoads(Panel& panel, SongHost& host);

    // The slot the panel points at: now, or on a bar line if something plays. A slot can have two songs, saved and left
    // with changes: `wire` (a Program Change) always brings the changed one, a second press the other.
    void load(bool wire = false);
    void load(int slot, bool wire);   // or kFileRow
    void loadFile(const char* path);   // a song file outside the slots, by its path from the card's root
    void tick();   // call every pass
    bool keepsTwo() const;   // it came from a slot's saved song, and that slot also keeps another with changes
    // the save before of `slot` waits for its bar: a save there would write over it
    bool bringsBefore(int slot) const { return next_.on && next_.slot == slot && next_.face == Face::AsBefore; }
    // call before any key, knob or MIDI event: the board reads the panel ahead of tick(), so a song may be half in
    void whole() {
        if (tp_.song.settled != tp_.song.landed) tick();
    }
    // UNDO or REDO of the change of song `t` while playing, if the other song is still in memory. False: it is not.
    bool turnsBack(const Undo::Tag& t, bool again);
    bool posted() const { return next_.posted; }
    // posted, or waiting for its samples or for the playing song's end
    bool coming() const { return next_.on && tp_.playing; }
    // to the playing song's end; -1: it comes at the bar line
    int stepsToGo() const { return next_.end && !next_.posted ? stepsLeft() : -1; }
    void saysUnread(int slot);
    // The song in memory goes for another. A slot's song with unsaved changes is kept beside the saved one
    // (CardStore::keepLeft). A changed firmware song takes the first free slot and keeps it; so does a slot's saved
    // song when that slot already keeps other changes (Beside::apart). Only UNDO brings back any other.
    void goes();
    // only its knobs differ from the song it came from
    bool nudged(const Project& song) const { return ofAnother() && !wrote(song); }
    void begins() { began_ = true; }   // the device started with the song in memory
    void knowsTape();   // call before goes(), while the card's room is free
    void onTape();   // the song is back: if its slot is gone, it belongs to none
    // true: the song lies in the card's room while the show plays; false: it is back, and the card may have changed
    void aside(bool on);
    void leftEnds(bool now);   // asks whether the song on its way to the card got there. `now`: waits for the answer

   private:
    enum : uint8_t { Load, ByUndo, ByRedo };
    // Which of a slot's songs came: the changed one first. AsBefore: picked, the save before.
    enum class Face : uint8_t { Only, AsLeft, AsSaved, AsBefore };
    static bool changed(Face f) { return f == Face::AsLeft || f == Face::AsBefore; }   // the newest save is another
    static Which which(Face f) {
        return f == Face::AsLeft ? Which::Left : f == Face::AsBefore ? Which::Before : Which::Saved;
    }
    struct Next {
        bool on = false, posted = false;
        bool reading = false;   // the second project is not a song yet
        bool end = false;
        bool wire = false;
        int16_t slot = 0;
        uint8_t tape = 0;   // as it was read: another card may be in when it lands
        int16_t missing = 0;
        int32_t bar = 0;   // chosen in this bar: past the next bar line it waits for no sample
        bool fellBack = false;
        Face face = Face::Only;
        uint8_t back = Load;   // not Load: UNDO or REDO brings it back
    };

    bool takeOpen();
    bool besides() const;
    void loadBeside(int slot, bool wire);
    SongRead readsOn(bool first);
    int stepsLeft() const;
    void names(int slot, const char* name);   // the load's gesture, for UNDO
    void says(Face face, bool fellBack, int missing);
    Face faceOf(int slot, bool wire);
    void stays();
    const Project* reads(int slot, Face& face, int& missing);
    void cameFrom(int slot, Face face);
    int goesTo() const;   // the slot the song may be left beside, kNoSlot: none
    void leaves(const Project& song, int slot, bool opened);
    static bool ofFirmware(int slot) { return slot < 0 && slot >= kDemoRow; }
    // or of a file: with notes of its own it gets a slot
    bool ofOthers() const { return undo_.beside.slot < 0 && undo_.beside.slot != kNoSlot; }
    bool ofAnother() const { return ofOthers() || keepsTwo(); }
    bool wrote(const Project& song) const { return ofAnother() && notesMark(song) != undo_.beside.notes; }
    bool takesSlot(Project& song);
    void promised(const Project& song);
    void foundAgain();
    bool aside_ = false;
    void otherLeft();   // landed: the song before it stays in the second project
    void otherGoes();   // until that has another use
    SongNeed needs(const Project& next, int ground, bool row) const;
    void stages();
    void callsOff();
    void landed();   // while playing
    bool canTurnBack(const Undo::Tag& t, bool again) const;
    void cameBack(const Next& n);   // landed: the journal steps to where the project already is
    const char* kitMissing();

    Panel& p;
    SongHost& host_;
    Project& pj_;
    Transport& tp_;
    CardStore& card_;
    EngineControl& engine_;
    Undo& undo_;
    Next next_;
    Str<16> left_;   // left with changes by a load, until the screen has said so
    int8_t leftTo_ = kNoSlot;   // the slot it is on its way to
    int8_t leftAt_ = kNoSlot;   // the last such slot, for the message
    Toast tell_ = kNoToast;
    bool full_ = false;
    // A song given a slot: the row it came from (kNoSlot: none) and its mark. If it did not get there, UNDO brings it
    // back to that row.
    struct Given {
        uint32_t mark = 0;
        int8_t row = kNoSlot;
        uint8_t tape = 0;
    } fresh_, lost_;
    bool began_ = false;   // the song is from before the power went
    bool other_ = false;   // the second project's song has yet to go to otherFrom_; not in the pass it landed in
    int8_t otherFrom_ = kNoSlot;
    bool otherOpened_ = false;   // Beside::apart as it left
    // The change of song the second project remembers (Undo::Tag::opened), and whether it holds the song before it (for
    // UNDO) or after it (REDO)
    uint32_t gesture_ = 0;
    bool otherIsOld_ = false;
};

}   // namespace app
