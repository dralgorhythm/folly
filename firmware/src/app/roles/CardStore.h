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
    uint8_t usedPatterns;   // Grounds with a step on
    uint8_t songs;          // 0: songs went with the SONG key (L11); kept so the PROJECT list's layout holds until X05 redraws it
    uint16_t bpm;
    uint32_t save = 0;      // which save it is: another one, of this song or any other, has another number
    bool left = false;      // the card has the song as it was left, too (keepLeft)
    bool other = false;     // an empty slot all the same not free: files of another firmware's are in it
    bool unread = false;    // the card did not answer (it is out, or has a fault): what the slot holds is not known
};

constexpr int kCardSlots = 30;

// Where the work in memory stands, kept beside it over a power-off (keepWork): which row of PROJECTS it came from, and whether it was edited since.
struct WorkPlace {
    int16_t slot = 0;       // Ui::loadedSlot
    bool edited = false;    // work no slot has
    bool apart = false;     // Beside::apart
    bool nudged = false;    // work of a tape that is not its own (SongLoads::ofAnother), with no note of the player's in it (app/NotesMark.h): not worth a slot
    // in a file, a bit each (append-only; a Folly from before the second one reads any as edited)
    uint8_t bits() const { return (uint8_t)(edited | apart << 1 | nudged << 2); }
    static WorkPlace of(int16_t slot, uint32_t bits) { return {slot, (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0}; }
};

// How keeping a song on its tape as it was left went (keepLeft). Same: the card had just that already.
enum class Left : uint8_t { OnItsWay, Kept, Same, Failed };

// How keeping a kit went. Taken: a kit that came with the release or from a computer has the name. Full: the bank holds no more.
enum class KitKept : uint8_t { Kept, Taken, Full, Failed };

// The SD card: the project slots.
enum class CardText : uint8_t { Controllers, Finds, Knock, Cables, Count };
inline constexpr const char* kCardTextFile[] = {"MIDI.TXT", "FINDS.TXT", "KNOCK.TXT", "CABLES.TXT"};   // in the player's folder
static_assert(sizeof(kCardTextFile) / sizeof(kCardTextFile[0]) == (size_t)CardText::Count, "a file name for each text");

class CardStore {
   public:
    virtual ~CardStore() {}
    virtual bool slotInfo(int slot, SlotInfo& out) = 0;  // false: the slot is empty, or `out.unread`
    virtual bool saveSlot(int slot, const Project& pj) = 0;
    // The work in memory, kept for the next start in a file of its own (design L17): never a slot. Called while stopped only. False: it was not kept.
    virtual bool keepWork(const Project& pj, const WorkPlace& at) { return false; }
    // The same while playing, where the card can do it without holding up the panel: true, and the song as it is now is on its way to the card.
    // Nobody hears how it ended: the next STOP keeps the work whatever became of it.
    virtual bool keepsPlaying() { return false; }
    virtual bool keepPlaying(const Project& pj, const WorkPlace& at) { return false; }
    // A song of `slot` that another takes the place of, with changes no save holds: beside the slot's own files, never over them, until the slot is saved to.
    // Stopped or playing, and nobody waits for it: leftEnds says how it went (`now`: what is left of it is done first). `pj` is copied before this returns, but for the
    // song that has just left on its bar line (Transport::song.other): that one is read a part a pass, until leftCopied(), which reads the rest, or another load.
    // `fresh`: to the slot itself, which is empty: the song has no tape yet.
    virtual void keepLeft(int slot, const Project& pj, bool fresh) {}
    virtual void leftCopied() {}
    virtual Left leftEnds(bool now) { return Left::Failed; }
    virtual bool hasLeft(int slot, uint32_t save) { return false; }     // there is one, of that save (SlotInfo::save)
    virtual const Project* peekLeft(int slot, int& missing) { return nullptr; }   // as peekSlot
    virtual bool slotHas(int slot, const Project& pj) { return false; }   // what that slot holds is just this song
    virtual Toast cardProblem() { return kNoToast; }   // why the card is not being written to, for the screen (None: it is)
    virtual bool loadFellBack() { return false; }        // the last load's newest save was damaged: this is the one before it
    virtual void loadFactory(int i, Project& pj) { makeFactoryProject(i, pj, kits()); }
    virtual const Project* peekSlot(int slot, int& missing) = 0;   // reads a slot, touching nothing that plays. nullptr: it cannot be read. missing: samples the project uses that this card does not have. Stays until the next read
    virtual Project& draft() = 0;                        // a whole song's room to work in (a read's own: good until the next read)
    virtual void takePeek(Project& pj) = 0;              // that project becomes `pj`: what plays stops, its samples are loaded
    // A song changed while another plays (app/SongSwap.h). songWaits: `pj` will land on a bar line (nullptr: it has, or will not), and the samples
    // of its first Ground are read beside those of what plays. songReady: they are in memory, or will not be while the other song plays.
    // songLanded: the project is the other song now; what plays goes on, and the samples it lacks come as any sample chosen while playing does.
    virtual void songWaits(const Project* pj) {}
    virtual bool songReady() { return true; }
    virtual bool songLost() { return false; }   // the card went before they were read: the change is called off
    virtual void songLanded() {}
    virtual bool deleteSlot(int slot) = 0;               // false: the project is still there
    virtual const KitBank* kits() const { return nullptr; }
    // A kit of the player's own (W12): to the card under its name and into the bank, over their own kit of that name. Stopped or playing: the
    // main loop's, and no landing reads the card (a kit lands from RAM). `at`: where in the bank it is now.
    virtual KitKept keepKit(const Kit& k, int& at) { return KitKept::Failed; }
    virtual bool dropKit(int at) { return false; }       // the bank's kit `at`, off the card and out of the bank. false: it is still there
    virtual const HotSet* hotSet() const { return nullptr; }   // the project's kit's alternates, built (app/HotSet.h); none: BROWSE's ALTERNATES list is empty
    virtual const PhraseBank* phrases() const { return nullptr; }   // the phrases to scroll (app/PhraseBank.h): factory, then the card's, read at each load; none: the factory's only   // the card's kits, read when the device started (app/Kit.h); none: the factory's only
    // The small texts of the player's own folder: the controllers that learned a knob (app/Learned.h), what the player has found (app/Finds.h),
    // the knock somebody left (app/Knock.h), how the sockets are used (app/Wires.h). Written while stopped only. False: there is none, or it was not written. `shipped`: the one a new
    // card comes with, where there is one (the knock). A new text is a name in CardText and in kCardTextFile.
    virtual bool readText(CardText which, char* text, size_t cap, bool shipped) { return false; }
    virtual bool writeText(CardText which, const char* text, size_t n) { return false; }
    virtual void busy(Toast msg) {}                // before a slow card operation: the screen says so (nothing is drawn while it runs)
};

}  // namespace app

#endif
