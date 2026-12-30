#ifndef __APP_ROLES_CARDSTORE_H
#define __APP_ROLES_CARDSTORE_H

#include <stdint.h>

#include "app/Kit.h"
#include "app/Model.h"
#include "app/Toasts.h"

namespace app {

class PhraseBank;
class HotSet;

// What a song's file says of it beyond its header, read without loading it.
struct SongTold {
    uint8_t missing = 0;   // samples a load would lack
    uint8_t key = 0, scale = 0;
    uint8_t worlds = 0;   // how many different ones its lanes play from; `world` is the first
    uint16_t lanes = 0;   // a bit a lane that plays in some Ground
    core::UnitId world = core::kNoUnit;
    bool known = false;
};

struct SlotInfo {
    char name[16];
    uint8_t usedPatterns;
    bool before;   // the save before this one is there too
    uint16_t bpm;
    uint32_t save = 0;   // differs for every save
    bool left = false;
    bool other = false;   // empty but not free: another firmware's files
    SongTold told = {};   // of its next load; known once CardSlots::listen looked
    bool unread = false;   // the card did not answer: what the slot holds is not known
};

constexpr int kCardSlots = 30;

// Where the work in memory belongs, kept over a power-off (keepWork).
struct WorkPlace {
    int16_t slot = 0;
    bool edited = false;
    bool apart = false;
    // another player's song without a note added (app/NotesMark.h): not worth a slot
    bool nudged = false;
    // in a file: append-only
    uint8_t bits() const { return (uint8_t)(edited | apart << 1 | nudged << 2); }
    static WorkPlace of(int16_t slot, uint32_t bits) {
        return {slot, (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
    }
};

// Same: the card had just that already.
enum class Left : uint8_t { OnItsWay, Kept, Same, Failed };

// Which of a slot's songs: the newest save, that one with changes no save holds (keepLeft), or the save before it.
enum class Which : uint8_t { Saved, Left, Before };

// Whole: `into` is the song. Failed: it can't be read, and since the read last began (it does again after
// another song's) `into` was not written. Spoilt: the same, and `into` is nothing.
enum class SongRead : uint8_t { More, Whole, Failed, Spoilt };

// Taken: a kit from the release or a computer has the name.
enum class KitKept : uint8_t { Kept, Taken, Full, Failed };

enum class CardText : uint8_t { Controllers, Finds, Knock, Cables, Count };
inline constexpr const char* kCardTextFile[] = {"MIDI.TXT", "FINDS.TXT", "KNOCK.TXT", "CABLES.TXT"};
static_assert(sizeof(kCardTextFile) / sizeof(kCardTextFile[0]) == (size_t)CardText::Count, "a file name for each text");

class CardStore {
   public:
    virtual ~CardStore() {}
    virtual bool slotInfo(int slot, SlotInfo& out) = 0;   // false: empty, or `out.unread`
    virtual bool saveSlot(int slot, const Project& pj) = 0;
    // Keeps the work for the next start in a file of its own, never a slot. While stopped only. False: it was not kept.
    virtual bool keepWork(const Project& pj, const WorkPlace& at) { return false; }
    // The same while playing, if the card can without holding up the panel. Its end is not reported, so the next STOP
    // must keep the work all the same.
    virtual bool keepsPlaying() { return false; }
    virtual bool keepGoes() {
        return false;
    }   // a song is on its way to the card: what its file will name isn't there yet
    virtual bool takeGoes() { return false; }   // a take's file is being written: the song that names it waits
    virtual bool keepPlaying(const Project& pj, const WorkPlace& at) { return false; }
    // Keeps a replaced song's unsaved changes beside the slot's files, never over them, until the slot is saved to.
    // Stopped or playing; leftEnds says how it went (`now`: finishes it first). `pj` is copied before this returns,
    // except the song that has just left on its bar line (Transport::song.other): that is read a part a pass until
    // leftCopied(), which reads the rest, or another load. `fresh`: to the slot itself, which is empty.
    // `opened`: it came as one of the slot's saves; if it still is the save before, there is nothing to keep (Same).
    virtual void keepLeft(int slot, const Project& pj, bool fresh, bool opened) {}
    virtual void leftCopied() {}
    virtual Left leftEnds(bool now) { return Left::Failed; }
    virtual bool hasLeft(int slot, uint32_t save) { return false; }
    virtual const Project* peekLeft(int slot, int& missing) { return nullptr; }
    // No sample is read, nor the song checked.
    virtual SongTold songTells(int slot, bool left) { return {}; }
    // The save before the newest. The two take turns, so the next save writes over it.
    virtual bool slotBefore(int slot, SlotInfo& out) { return false; }
    virtual const Project* peekBefore(int slot, int& missing) { return nullptr; }
    virtual bool forgetLeft(int slot) { return true; }   // the song keepLeft put beside it goes
    virtual bool slotHas(int slot, const Project& pj) { return false; }
    // The card is looked through before its first write, a piece a pass. True: not done yet, and a write now would hold
    // the panel until it is.
    virtual bool checking() { return false; }
    // why the card is not being written to (kNoToast: it is)
    virtual Toast cardProblem() { return kNoToast; }
    // the last load's newest save was damaged: this is the one before it
    virtual bool loadFellBack() { return false; }
    virtual void loadFactory(int i, Project& pj) { makeFactoryProject(i, pj, kits()); }
    // does not touch what plays; good until the next read. nullptr: cannot be read. missing: samples this card lacks
    virtual const Project* peekSlot(int slot, int& missing) = 0;
    // The same into the caller's own room, a part a call while More, so that the panel goes on. `first`: gives up one
    // under way. Nobody else may read or write `into` meanwhile.
    virtual SongRead readSong(int slot, Which which, Project& into, int& missing, bool first) {
        busy(Toast::Loading);
        const Project* song = which == Which::Left ? peekLeft(slot, missing)
            : which == Which::Before               ? peekBefore(slot, missing)
                                                   : peekSlot(slot, missing);
        if (!song) return SongRead::Failed;
        into = *song;
        return SongRead::Whole;
    }
    // room for a whole song: a read's own, good until the next read
    virtual Project& draft() = 0;
    virtual void takePeek(Project& pj) = 0;   // what plays stops
    // For app/SongSwap.h. songWaits: `pj` will land on a bar line, so its first Ground's samples are read (nullptr: it
    // has, or will not). songReady: they are in memory, or can't be meanwhile. songLanded: the project is the other
    // song now; samples it lacks load as any chosen while playing.
    virtual void songWaits(const Project* pj) {}
    virtual bool songReady() { return true; }
    virtual bool songLost() { return false; }   // the card went before they were read: the change is called off
    virtual void songLanded() {}
    virtual bool deleteSlot(int slot) = 0;   // false: still there
    virtual const KitBank* kits() const { return nullptr; }
    // To the card and into the bank, over the player's own kit of that name. Main loop, stopped or playing. `at`: its
    // place there.
    virtual KitKept keepKit(const Kit& k, int& at) { return KitKept::Failed; }
    virtual bool dropKit(int at) { return false; }   // false: still there
    virtual const HotSet* hotSet() const { return nullptr; }   // the kit's alternates (app/HotSet.h)
    // none: the factory's only
    virtual const PhraseBank* phrases() const { return nullptr; }
    // The player's own small texts (app/Learned.h, Finds.h, Knock.h, Wires.h). Write while stopped only. `shipped`: the
    // one a new card comes with. A new text needs a name in CardText and in kCardTextFile.
    virtual bool readText(CardText which, char* text, size_t cap, bool shipped) { return false; }
    virtual bool writeText(CardText which, const char* text, size_t n) { return false; }
    virtual void busy(Toast msg) {}   // call before a slow card operation: nothing is drawn while it runs
};

}   // namespace app

#endif
