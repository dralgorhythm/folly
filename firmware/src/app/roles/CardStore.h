#ifndef __APP_ROLES_CARDSTORE_H
#define __APP_ROLES_CARDSTORE_H

#include <stdint.h>

#include "app/Toast.h"

#include "app/Kit.h"
#include "app/Model.h"

namespace app {

class PhraseBank;
class HotSet;

struct SlotInfo {
    char name[16];
    uint8_t usedPatterns;
    uint8_t songs;          // always 0; keeps the PROJECT list's layout
    uint16_t bpm;
    uint32_t save = 0;      // differs for every save, of any song
    bool left = false;      // (keepLeft)
    bool other = false;     // empty but not free: another firmware's files
    bool unread = false;    // the card did not answer: what the slot holds is not known
};

constexpr int kCardSlots = 30;

// Where the work in memory stands, kept over a power-off (keepWork).
struct WorkPlace {
    int16_t slot = 0;       // Ui::loadedSlot
    bool edited = false;
    bool apart = false;     // Beside::apart
    bool nudged = false;    // work of another's tape (SongLoads::ofAnother) with no note of the player's in it (app/NotesMark.h): not worth a slot
    // in a file: append-only
    uint8_t bits() const { return (uint8_t)(edited | apart << 1 | nudged << 2); }
    static WorkPlace of(int16_t slot, uint32_t bits) { return {slot, (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0}; }
};

// Same: the card had just that already.
enum class Left : uint8_t { OnItsWay, Kept, Same, Failed };

// Taken: a kit from the release or a computer has the name.
enum class KitKept : uint8_t { Kept, Taken, Full, Failed };

enum class CardText : uint8_t { Controllers, Finds, Knock, Cables, Count };
inline constexpr const char* kCardTextFile[] = {"MIDI.TXT", "FINDS.TXT", "KNOCK.TXT", "CABLES.TXT"};
static_assert(sizeof(kCardTextFile) / sizeof(kCardTextFile[0]) == (size_t)CardText::Count, "a file name for each text");

class CardStore {
   public:
    virtual ~CardStore() {}
    virtual bool slotInfo(int slot, SlotInfo& out) = 0;  // false: empty, or `out.unread`
    virtual bool saveSlot(int slot, const Project& pj) = 0;
    // Kept for the next start in a file of its own, never a slot. While stopped only. False: it was not kept.
    virtual bool keepWork(const Project& pj, const WorkPlace& at) { return false; }
    // The same while playing, where the card can without holding up the panel. True: it is on its way. Nobody hears how it ended, so the next STOP must keep the work
    // all the same.
    virtual bool keepsPlaying() { return false; }
    virtual bool keepPlaying(const Project& pj, const WorkPlace& at) { return false; }
    // A replaced song of `slot` with unsaved changes, kept beside the slot's files, never over them, until the slot is saved to. Stopped or playing; leftEnds says
    // how it went (`now`: finishes it first). `pj` is copied before this returns, except the song that has just left on its bar line (Transport::song.other): that
    // is read a part a pass until leftCopied(), which reads the rest, or another load. `fresh`: to the slot itself, which is empty.
    virtual void keepLeft(int slot, const Project& pj, bool fresh) {}
    virtual void leftCopied() {}
    virtual Left leftEnds(bool now) { return Left::Failed; }
    virtual bool hasLeft(int slot, uint32_t save) { return false; }     // of SlotInfo::save
    virtual const Project* peekLeft(int slot, int& missing) { return nullptr; }
    virtual bool slotHas(int slot, const Project& pj) { return false; }
    virtual Toast cardProblem() { return kNoToast; }   // why the card is not being written to (kNoToast: it is)
    virtual bool loadFellBack() { return false; }        // the last load's newest save was damaged: this is the one before it
    virtual void loadFactory(int i, Project& pj) { makeFactoryProject(i, pj, kits()); }
    virtual const Project* peekSlot(int slot, int& missing) = 0;   // nothing that plays is touched; good until the next read. nullptr: cannot be read. missing: samples this card lacks
    virtual Project& draft() = 0;                        // a whole song's room to work in: a read's own, good until the next read
    virtual void takePeek(Project& pj) = 0;              // it becomes `pj`: what plays stops, its samples are loaded
    // A song changed while another plays (app/SongSwap.h). songWaits: `pj` will land on a bar line (nullptr: it has, or will not), and its first Ground's samples are
    // read. songReady: they are in memory, or will not be meanwhile. songLanded: the project is the other song now; the samples it lacks come as any chosen while
    // playing.
    virtual void songWaits(const Project* pj) {}
    virtual bool songReady() { return true; }
    virtual bool songLost() { return false; }   // the card went before they were read: the change is called off
    virtual void songLanded() {}
    virtual bool deleteSlot(int slot) = 0;               // false: still there
    virtual const KitBank* kits() const { return nullptr; }
    // To the card and into the bank, over the player's own kit of that name. Main loop, stopped or playing. `at`: where in the bank it is.
    virtual KitKept keepKit(const Kit& k, int& at) { return KitKept::Failed; }
    virtual bool dropKit(int at) { return false; }       // off the card and out of the bank. false: still there
    virtual const HotSet* hotSet() const { return nullptr; }   // the kit's alternates, built (app/HotSet.h)
    virtual const PhraseBank* phrases() const { return nullptr; }   // factory, then the card's, read at each load; none: the factory's only
    // The player's own small texts (app/Learned.h, Finds.h, Knock.h, Wires.h). Write while stopped only. False: there is none, or it was not written. `shipped`: the
    // one a new card comes with. A new text needs a name in CardText and in kCardTextFile.
    virtual bool readText(CardText which, char* text, size_t cap, bool shipped) { return false; }
    virtual bool writeText(CardText which, const char* text, size_t n) { return false; }
    virtual void busy(Toast msg) {}                // call before a slow card operation: nothing is drawn while it runs
};

}  // namespace app

#endif
