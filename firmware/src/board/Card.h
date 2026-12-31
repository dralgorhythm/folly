#ifndef __BOARD_CARD_H
#define __BOARD_CARD_H

#include <stddef.h>
#include <stdint.h>

#include "core/capacity/Kits.h"
#include "core/capacity/Screen.h"
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/PhraseBank.h"
#include "app/Model.h"
#include "app/SampleCache.h"
#include "app/SampleLib.h"
#include "app/Params.h"
#include "app/Services.h"
#include "app/Toast.h"
#include "storage/Npk.h"
#include "gfx/Backdrop.h"

// The SD card (SDMMC2 + FatFs): project slots in /MY FOLLY, samples in /Sample/<category>/*.wav. Main loop only.
// Samples are indexed at boot, sorted, so a sample's number holds while the card is the same.
//   Everything that writes must go through beginWrite() (a start writes only by settleHome and finishPresetReplace):
// the first call checks the whole file system (storage/CardCheck.h), and a card that fails is only read from then on.
// After a write error the next write starts and checks the card again, a few times in a row at most. Nothing is ever
// repaired or formatted. A save completes, read back, or leaves the previous version: docs/STORAGE.md.
namespace board {

// What a card's run times of the panel's own work with the card (board/CardTimes.h): telling a song's details, a piece
// of a copy, one more song asked, a delete, a packed song written and read back, a song file looked at or a part of it
// read.
enum class CardCall : uint8_t { Tells, Copies, Asks, Drops, Writes, Opens, Count };

class Card {
   public:
    bool mount();   // at start-up, once. false: no card, or not readable
    // call every pass: takes back a card put in. true, once, when it was started again
    bool poll();
    bool mounted();   // also notices a card that was pulled, or that a write failed
    bool beginWrite();   // false: do not write; see writeProblem()
    // beginWrite() would do the rest of the check at once
    bool toCheck() { return mounted() && !readOnly_ && !locked_ && !checked_ && !looked_; }
    // beginWrite() passes now, without a check
    bool writesCleared() const { return mounted_ && checked_ && !readOnly_; }
    const char* writeProblem();   // for NEMDIAG; nullptr: no known problem
    app::Toast problem();   // the same for the player, with what to do
    // call every pass: a new problem(), once. None: nothing new
    app::Toast news();
    // false: the card needs a computer
    bool canRetry() const;
    uint32_t restarts() const { return restarts_; }   // since power-on
    const char* checkAgain();   // a test: reads the whole file system; what is wrong, or nullptr
    static uint8_t* piece();   // a test's: the 4 KB all files go through, free between two calls to the card
    void checkFromNew() { checked_ = looked_ = checking_ = false; }   // a test: as just after a start

    enum class Load : uint8_t { Ok, Bad, Full, NoCard, More };   // More: partly read, ask again

    // Lists every WAV in `lib`, after the built-in ones; returns how many. Call at every start, card or none: it also
    // sets where the card's samples begin.
    int indexSamples(app::SampleLib& lib);
    // A card put back: new files go to the end, so no sample's number moves. As slow as a start: call with nothing
    // playing.
    int indexNew(app::SampleLib& lib);
    int samplesIgnored() const { return samplesIgnored_; }   // past the list's room at the last indexSamples
    int foldersIgnored() const { return foldersIgnored_; }   // not readable
    // All of it now, up to seconds: never while someone plays.
    Load ensureLoaded(app::SampleLib& lib, int i);
    // A few ms at a time: More until it is whole. Asking for another sample, or moving the samples' memory, drops it.
    Load loadSome(app::SampleLib& lib, int i);
    // As loadSome, into the audition buffer unless it is in the cache; the next one overwrites it.
    Load auditionSome(app::SampleLib& lib, int i);
    // After More: the part of the buffer the next call writes to, told once. No hit may read it by then.
    bool auditionTook(const int16_t*& lo, const int16_t*& hi);
    // the sample a lane of `pj` plays from the part that is written next: it must be loaded first. -1: none
    int auditionHolds(const app::SampleLib& lib, const app::Project& pj) const;
    // app::CardFiles
    uint32_t now();
    bool openFolder(const char* path);
    app::FilesRead readFolder(app::FileRows& rows);
    bool fileLook(const char* path, app::FileLook& out);
    bool readLefts();
    bool songUse(int at, const char* key, const char* orKey, app::SongUse& out);
    app::FilesRead dropFile(const char* path, bool now);
    app::FilesRead copySome(const char* from, const char* to, int& done);   // CardFiles::copySome
    bool newFolder(app::Str<48>& path);   // CardFiles, as the three below
    void dropFolder(const char* path);
    bool writeSong(const char* path, const app::Project& pj, const app::SampleLib& lib);
    app::SongFile openSong(const char* path);
    int64_t bytesLeft();
    bool reading() const;   // ask again on the next pass
    void letGoRead() {   // what loadSome or auditionSome began: nobody will ask for it again
        if (reading()) dropRead();
    }
    // Every sample a project uses, in a cache with nothing else but takes no card has. Call with the sound stopped.
    void loadProjectSamples(app::SampleLib& lib, const app::Project& pj);
    // When ensureLoaded just refused a sample as Full (app/SampleCache.h). makeHole first. True: once no voice reads
    // from [lo, hi), ensureLoaded puts it there. False: liftCache, then with every sampler faded packCache, then
    // ensureLoaded.
    bool makeHole(app::SampleLib& lib, const app::Project& pj, const int16_t*& lo, const int16_t*& hi);
    void liftCache(app::SampleLib& lib, const app::Project& pj);
    void packCache(app::SampleLib& lib);
    bool canEvict(const app::SampleLib& lib, const app::Project& pj);   // some of the cache is not the project's
    size_t cacheBytes() const { return cacheFrames_ * sizeof(int16_t); }
    size_t cacheUsedBytes() const { return cacheUsed_ * sizeof(int16_t); }

    // ---- the samples' memory: what SDRAM has left
    // Call once, before anything loads.
    void openPool();
    // The free part, for a recording. Until endLend() nothing loads or moves.
    int16_t* lendPool(size_t& frames);
    void endLend() { lent_ = false; }
    // The top of the samples' memory for somebody else, until giveTop(). Nothing loads there meanwhile.
    // topFree: frames above the last sample that stays; `packed`: as many as there were if packCache had run. takeTop:
    // at most so many; samples no lane uses lose their place, and the voices that read from [lo, hi) must have ended
    // before anything is written there (lo == hi: none).
    size_t topFree(const app::SampleLib& lib, const app::Project& pj, bool packed = false) const;
    int16_t* takeTop(app::SampleLib& lib, size_t frames, const int16_t*& lo, const int16_t*& hi);
    void giveTop() { top_ = 0; }
    size_t top() const { return top_; }
    // the sample just refused as Full, once nothing is left to evict, would fit without the top
    bool fitsWithoutTop() const { return top_ && refused_ <= cacheFrames_ - cacheUsed_; }
    uint32_t movedAt() const { return movedAt_; }   // HAL_GetTick when a sample last came, went or moved
    // A recording in the lent memory becomes a sample, its number returned, or -1. takeSome writes its file,
    // called after `song` (SampleLib::takeName).
    int keepRecording(app::SampleLib& lib, uint32_t frames, uint32_t rate, const char* song = "");
    // Writes the takes that did not reach the card; returns how many still wait. `anew`: only if the card was started
    // again since the last try (or a full card would be filled at every STOP).
    bool hasLateTakes(const app::SampleLib& lib, bool anew = false) const;
    int keepLateTakes(app::SampleLib& lib);
    int lastSaveError() const { return saveError_; }   // 0: the last take reached the card, or is on its way

    // held open for audio::WaveBanks; nullptr: none
    storage::NpkSource* openBanks();

    // World backdrops: /FOLLY/BD/bdNNNNN.nbd, NNNNN the world's unit id (gfx/Backdrop.h). Call at boot, before
    // openPool, never during play: the lowest cap::kBackdrops ids go into SDRAM for good; damaged files and the rest
    // count in shelf.skipped.
    int loadBackdrops(gfx::BackdropShelf& shelf);
    // The start-up picture's scenery (gfx/Splash.h), into SDRAM for good. false: none, or damaged.
    bool loadSplash(gfx::Backdrop& bd);

    // Kits: /FOLLY/KITS/*.KIT and /MY FOLLY/KITS (app/Kit.h): the first cap::kKitBank by name. readKit reads the next,
    // about 10 ms, `scratch` used. True: there are more, or the card is out.
    void beginKits(app::KitBank& bank);
    bool readKit(app::KitBank& bank, app::Project& scratch, app::SampleLib& lib);
    int kitsSkipped() const;   // damaged, or past the bank
    // A failed write or a power cut leaves the old kit or the new one. false: see writeProblem().
    bool saveKit(const app::Kit& kit, const app::SampleLib& lib);
    bool deleteKit(const char* name);   // false: it is still there
    // Factory kits' role alternates (app/HotSet.h KitAlts), at start-up. `skipped`: unreadable lines. Returns the rows
    // read (0: no file).
    int loadKitAlts(app::KitAlts& alts, int* skipped = nullptr);

    // Phrases: /PHRASES and /FOLLY/PHRASES, and one folder down, sorted by path, into `bank` after what it holds. .MID:
    // its first track with notes (app/MidiPhrase.h), of the KIND its folder names, melodic ones as degrees of the
    // project's `key` and `scale`. .PHR: a project file; its phrases keep their ids unless the bank has them. All
    // others get ids from kCardPhraseId0.
    //   phrasesFor: call at each load; lists what that key needs read. readPhrases reads one file: a .PHR takes about
    // 25 ms, `scratch` used. With the card out it reads nothing.
    void beginPhrases(app::PhraseBank& bank);
    void phrasesFor(app::PhraseBank& bank, int key, int scale);
    bool phrasesLeft();   // with the card in
    void readPhrases(app::PhraseBank& bank, app::Project& scratch);
    int phrasesSkipped() const;   // unreadable, or past the bank

    app::PresetStorage& presets();

    // ---- project slots (app::Services)
    bool slotInfo(int slot, app::SlotInfo& out, app::Which which = app::Which::Saved);   // not Left
    app::SongTold songTells(int slot, bool left, const app::SampleLib& lib);   // app::songTells, of its newest save
    bool saveSlot(int slot, const app::Project& pj, const app::SampleLib& lib);
    // of the file a save would write
    uint32_t songCrc(const app::Project& pj, const app::SampleLib& lib, uint32_t* bytes);
    bool loadSlot(int slot, app::Project& pj, app::Project& scratch, app::SampleLib& lib, int& missing,
                  app::Which which = app::Which::Saved);
    app::SongRead readSong(int slot, app::Which which, app::Project& into, app::SampleLib& lib, int& missing,
                           bool first);
    bool deleteSlot(int slot);
    // The unsaved work, kept over a power-off: WORK.DBP and WORK.BAK, taken in turn. loadWork: Damaged when no file
    // holds up; it uses both `pj` and `scratch`.
    enum class Work : uint8_t { None, Loaded, Damaged };
    bool keepWork(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib);
    // The same in pieces: call keepSome every pass while it returns More. False: something slow is due first: use
    // keepWork.
    enum class Keep : uint8_t { Idle, More, Done, Failed };
    // `stays`: nobody writes to `pj`, so it isn't copied at once. Call packRest() before reusing its memory.
    bool beginKeep(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib, bool stays = false);
    void packRest();
    // The last take's file, 4 KB a call: as keepSome. Idle too while it waits for the card's check. Failed: it is one
    // of the late takes.
    Keep takeSome(bool now = false);
    bool takeGoes() const;
    bool packing() const;
    // what keepSome does next: 0 nothing, 1 packs, 2 and 3 look at the files, 4 reads the last one, 5 opens, 6 writes 4
    // KB or closes, 7 reads back
    uint8_t keepStep() const;
    Keep keepSome();
    // A slot's song left with unsaved changes, by keepSome too: LEFTn.DBP and .BAK, taken in turn; void once the slot
    // holds another save (app::CardStore::keepLeft). It waits for the card check.
    void beginLeft(int slot, const app::Project& song, const app::SampleLib& lib, bool fresh = false,
                   bool stays = false, bool opened = false);
    bool slotHas(int slot, const app::Project& pj, const app::SampleLib& lib);
    app::Left leftEnds(bool now);
    bool leftGoes() const { return leftGoes_; }   // keepSome is at it
    bool forgetLeft(int slot);
    bool hasLeft(int slot, uint32_t save = 0);   // of that save (0: the slot's current one)
    Work loadWork(app::Project& pj, app::Project& scratch, app::SampleLib& lib, app::WorkPlace& at, int& missing);
    // The check the first write needs, about `reads` reads at a time, writing nothing. Call every pass after a start of
    // the card, or the first write does the rest at once: seconds on a big card. True: not done yet.
    bool checkSome(uint32_t reads = 2);
    static constexpr uint32_t kAllOfIt = 0xFFFFFFFFu;
    // Writes the preset index if this start had to read every preset file. Call every pass while nobody plays or
    // touches anything: it waits for the check, and tries once a start. True: this pass wrote it.
    bool keepIndex();
    // A new file too long for memory, written as it is made (audio/SongExport.h); a WAV's header is put right
    // last, by exportRewrite. Closing reads it all back. False: the file is removed, or part of it stays when the card
    // takes no more writes.
    bool exportOpen(const char* folder, const char* name);
    const char* exportedTo(bool folder);   // the last export's file, or the folder of its files
    bool exportWrite(const void* data, size_t n);
    bool exportRewrite(uint32_t at, const void* data, size_t n);
    bool exportClose(bool keep);
    // Only if the file already exists: an opt-in made on a computer (docs/BOARD_TESTING.md).
    bool rewriteIfPresent(const char* path, const char* text, size_t n);
    bool writeText(const char* path, const char* text, size_t n);   // made if missing
    bool readIfPresent(const char* path, char* text, size_t cap);   // its start, NUL-terminated; false: no such file
    // The kept work's newest file, to CRASH.DBP. Never a rename (docs/STORAGE.md).
    bool copyWorkAside();
    bool moveFile(const char* from, const char* to);   // replaces `to`
    bool append(const char* path, const char* text, size_t n);   // made if missing
    // A one-shot request file (docs/BOARD_TESTING.md): up to cap-1 bytes, NUL-terminated; then removed, so it runs
    // once.
    bool takeIfPresent(const char* path, char* text, size_t cap);
    app::Toast exportProblem() const;   // None: the card as a whole, or unknown
    // for a render, dropping nothing: how many could not be loaded
    int ensureProjectSamples(app::SampleLib& lib, const app::Project& pj);
    // the newest save was damaged, and the last load took the one before
    bool loadFellBack() const { return fellBack_; }
    // Board-session builds (DBOY_SEQ_CYCLES), in ms.
    struct IoStats {
        uint32_t checks = 0, checkMsLast = 0, checkMsMax = 0, wavs = 0, wavFrames = 0, wavMs = 0;
        uint32_t checkReads = 0, checkSectors = 0, checkFolders = 0, checkFiles = 0;   // the last check's
        struct Call {
            uint32_t n = 0, mostUs = 0;
        } calls[(int)CardCall::Count];   // since callsAnew()
    };
    static const IoStats& io();
    static void callsAnew();
    static void called(CardCall c, uint32_t us);

   private:
    void allocate();
    bool beginTake(app::SampleLib& lib, int i);
    void letGoTake(int why);
    bool finishTake();
    // `cut`: a longer one gives its first `capacity` frames instead of Full.
    Load beginRead(const app::SampleLib& lib, int i, int16_t* out, size_t capacity, bool cut);
    Load readMore();   // for kReadMs
    void dropRead();
    void resetCache(app::SampleLib& lib);
    void finishPresetReplace();
    void settleHome();
    bool start();
    bool startAfterFault();
    void dropKeep();   // call before using the kept work's files
    void letGoKeep();   // ... at once
    void dropLeft();
    bool begin(const app::Project& pj, const app::SampleLib& lib, int slot, const void* mark);
    bool packs(const app::Project& pj, const app::SampleLib& lib, int slot);
    void starts(int slot, uint32_t bytes, const void* mark);
    void goesTo(int slot);
    bool ready(bool checked);
    Keep leftIs(app::Left how);
    app::Left left_ = app::Left::Failed;   // the last one
    bool leftGoes_ = false, leftsRead_ = false;
    uint32_t lefts_ = 0;   // slots with a LEFTn file, a bit each
    static_assert(app::kCardSlots <= 32, "a bit a slot");
    static void allocateOnce();
    bool mounted_ = false, readOnly_ = false, checked_ = false;
    bool starting_ = false;   // start() is finishing a preset replace: a fault in it must not start the card again
    bool away_ = false;
    bool restarted_ = false;   // for poll() to report
    bool noVolume_ = false;   // it answers, but we can't read its file system
    bool locked_ = false;   // write-protected
    app::Toast told_ = app::kNoToast;   // what news() said last
    int returnTries_ = 0;
    uint32_t triedAt_ = 0, restarts_ = 0;
    bool fellBack_ = false;
    bool inParts_ = false;   // readSong has the reader, not readWhole
    static constexpr int kWorkSlot = app::kCardSlots;   // after the slots
    struct {
        uint32_t generation = 0, crc = 0;   // 0: none
        bool is(uint32_t g, uint32_t c) const { return g == generation && c == crc; }
    } workSeen_;   // what this device loaded or wrote last
    bool keepEarlierWork(int which);
    app::Toast put_ = app::kNoToast;
    bool writeSlot(int slot, const app::Project& pj, const app::SampleLib& lib, const app::WorkPlace* at);
    app::SongRead readSome(int slot, app::Project& into, app::SampleLib& lib, bool first, uint32_t ms,
                           bool before = false);
    bool readWhole(int slot, app::Project& pj, app::Project& scratch, app::SampleLib& lib, int& missing,
                   bool before = false);
    bool indexTried_ = false;   // once a start
    bool looked_ = false, checking_ = false;   // the check has run; it has begun
    // One SDRAM block, filled from the start, emptied as a whole.
    int16_t* cache_ = nullptr;
    size_t cacheFrames_ = 0, cacheUsed_ = 0, top_ = 0;   // samples lie below cacheFrames_ - top_
    uint32_t movedAt_ = 0;
    app::SampleCache* room_ = nullptr;
    size_t refused_ = 0;   // frames
    size_t holeAt_ = 0, holeFrames_ = 0;   // makeHole's
    int16_t* place(size_t& room);   // for the next sample
    void placed(const int16_t* at, size_t frames);
    bool lent_ = false;
    int saveError_ = 0;
    uint32_t lateTriedAt_ = 0;   // restarts_ when a take last failed
    int16_t* audition_ = nullptr;
    size_t auditionFrames_ = 0;
    int auditionItem_ = -1;
    uint8_t auditionHalf_ = 0;   // the next one's: never the one heard last, which a lane may play
    bool auditionTook_ = false;
    char* paths_ = nullptr;
    // below shippedPaths_: in /FOLLY/SAMPLES; the rest in /Sample
    size_t pathsCap_ = 0, pathsUsed_ = 0, shippedPaths_ = 0;
    char* pathRoom(int bytes);   // SampleLib::pathRoom
    bool isShipped(const char* path) const { return path >= paths_ && path < paths_ + shippedPaths_; }
    void readFolders(app::SampleLib& lib, const char* from, bool again);
    int firstCardSample_ = 0;
    int samplesIgnored_ = 0, foldersIgnored_ = 0;
};

extern Card card;

// A path in the player's folder. Good until the next call.
const char* ownPath(const char* rest);
// another folder is the player's from here on (sessionHome); nullptr: MY FOLLY again
void playIn(const char* folder);

}   // namespace board

#endif
