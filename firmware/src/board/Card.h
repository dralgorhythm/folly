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

// The SD card (SDMMC2 + FatFs): the project slots in /MY FOLLY, samples in /Sample/<category>/*.wav. Samples are
// indexed at boot, sorted, so a project's sample numbers stay the same while the card does; their audio goes to an
// SDRAM cache when a project or a lane needs it, an audition's to a buffer of its own. Main loop only. A start writes
// nothing, but for settleHome and finishPresetReplace (Card.cpp), and keepIndex after it. Everything that writes must
// go through beginWrite(): the first after a start reads the whole file system (storage/CardCheck.h), and a card that
// fails that is only read from then on. After a write error the card is started again at the next write, check
// included, a few times in a row at most. Nothing is ever repaired or formatted. A save either completes, read back, or
// leaves the previous version in place: docs/STORAGE.md.
namespace board {

class Card {
   public:
    bool mount();   // at start-up, once. false: no card, or not readable
    // call every pass: takes back a card put in. true, once, when the card was started again since the last call
    bool poll();
    bool mounted();   // also notices a card that was pulled, or that a write failed
    bool beginWrite();   // false: it must not be written; see writeProblem()
    // beginWrite() has passed, and will not start a check now
    bool writesCleared() const { return mounted_ && checked_ && !readOnly_; }
    const char* writeProblem();   // a few words for NEMDIAG; nullptr: nothing known to be wrong
    app::Toast problem();   // the same for the player, with what to do about it
    // call every pass: problem(), once, when the card went, one put in cannot be used, or the check found it must not
    // be written. None: nothing new
    app::Toast news();
    // with writeProblem(): asking for the write again may work. false: the card needs a computer
    bool canRetry() const;
    uint32_t restarts() const { return restarts_; }   // since power-on
    const char* checkAgain();   // a test: the whole file system read now: what is wrong with it, or nullptr

    enum class Load : uint8_t { Ok, Bad, Full, NoCard, More };   // More: some of it was read, ask again

    // ---- samples
    // Every WAV on the card into `lib`, after the built-in ones; returns how many. Call at every start, card or none:
    // it also tells the built-in samples from the card's.
    int indexSamples(app::SampleLib& lib);
    // A card put back: files not in the list yet go to its end, so no sample's number moves. Returns how many. As slow
    // as a start: call with nothing playing.
    int indexNew(app::SampleLib& lib);
    int samplesIgnored() const { return samplesIgnored_; }   // files the last indexSamples had no place for
    int foldersIgnored() const { return foldersIgnored_; }   // ... and folders it could not read
    // All of it now, seconds for a long one: for a load or a render, never while someone plays.
    Load ensureLoaded(app::SampleLib& lib, int i);
    // A few ms at a time: More until it is whole. Asking for another sample lets the first go, and so does whatever
    // moves the samples' memory.
    Load loadSome(app::SampleLib& lib, int i);
    // Into the audition buffer, a few ms at a time, unless it is in the cache.
    Load auditionSome(app::SampleLib& lib, int i);
    bool reading() const;   // ask again on the next pass
    // Every sample a project uses, in a fresh cache. Call with the sound stopped.
    void loadProjectSamples(app::SampleLib& lib, const app::Project& pj);
    // The cache was full for the sample ensureLoaded just refused (app/SampleCache.h). First makeHole. True: once no
    // voice reads from [lo, hi), ensureLoaded puts the sample there. False: no gap is long enough, so liftCache, then
    // with every sampler faded packCache, and ensureLoaded.
    bool makeHole(app::SampleLib& lib, const app::Project& pj, const int16_t*& lo, const int16_t*& hi);
    void liftCache(app::SampleLib& lib, const app::Project& pj);
    void packCache(app::SampleLib& lib);
    bool canEvict(const app::SampleLib& lib, const app::Project& pj);   // some of the cache is not the project's
    size_t cacheBytes() const { return cacheFrames_ * sizeof(int16_t); }
    size_t cacheUsedBytes() const { return cacheUsed_ * sizeof(int16_t); }

    // ---- the samples' memory
    // Sizes the pool from what SDRAM has left. Call once, before anything loads.
    void openPool();
    // The free memory above the samples, for a recording. Until endLend() nothing loads or moves.
    int16_t* lendPool(size_t& frames);
    void endLend() { lent_ = false; }
    // A recording that ends here, in the lent memory, becomes a sample: saved to /Sample/REC when there is a card, on
    // the list either way. Its number, or -1.
    int keepRecording(app::SampleLib& lib, uint32_t frames, uint32_t rate);
    // The takes that did not reach the card then, written now; returns how many still wait. `anew`: only if the card
    // was started again since the last try (a full card would be filled at every STOP).
    bool hasLateTakes(const app::SampleLib& lib, bool anew = false) const;
    int keepLateTakes(app::SampleLib& lib);
    int lastSaveError() const { return saveError_; }   // 0: the last take reached the card

    // /FOLLY/PACKS/PRISM/BANKS.NPK, held open for audio::WaveBanks. nullptr: no card, or no pack on it.
    storage::NpkSource* openBanks();

    // ---- world backdrops: /FOLLY/BD/bdNNNNN.nbd, NNNNN the world's unit id (gfx/Backdrop.h; tools/bake_backdrop.py
    // writes it). Call at boot, before openPool, never during play: the lowest cap::kBackdrops ids are read into SDRAM
    // and stay there. Damaged files, and those past the shelf, are counted in shelf.skipped. Returns how many are on
    // the shelf.
    int loadBackdrops(gfx::BackdropShelf& shelf);
    // The start-up picture's scenery, /FOLLY/BD/SPLASH.NBD (gfx/Splash.h; tools/art/splash.py writes it), into SDRAM
    // for good. false: none, or damaged: the plain mark.
    bool loadSplash(gfx::Backdrop& bd);

    // ---- kits: /FOLLY/KITS/*.KIT and the player's in /MY FOLLY/KITS (app/Kit.h): the first cap::kKitBank by name.
    // beginKits, at start-up, lists them; readKit reads the next one, about 10 ms, through `scratch`, a whole project.
    // True: there are more. While the card is out it reads nothing and says true.
    void beginKits(app::KitBank& bank);
    bool readKit(app::KitBank& bank, app::Project& scratch, const app::SampleLib& lib);
    int kitsSkipped() const;   // damaged ones so far, and those past the bank
    // /MY FOLLY/KITS/<its name>.KIT, over the one of that name. A write that fails, or a power cut, leaves the old kit
    // or the new one. false: not written (writeProblem()).
    bool saveKit(const app::Kit& kit, const app::SampleLib& lib);
    bool deleteKit(const char* name);   // false: it is still there
    // /FOLLY/KITS/ALTS.TXT, at start-up: each factory kit's role alternates (app/HotSet.h KitAlts). `skipped`: lines it
    // cannot read. Returns the rows read (0: no file).
    int loadKitAlts(app::KitAlts& alts, int* skipped = nullptr);

    // ---- phrases: /PHRASES and /FOLLY/PHRASES, and one folder down, sorted by path, into `bank` after what it holds.
    // A .MID gives its first track with notes (app/MidiPhrase.h), as the KIND its folder's name says, melodic ones as
    // degrees of `key` and `scale` (the project's). A .PHR is a project file: its phrases keep their ids unless the
    // bank has them. All others get ids from kCardPhraseId0. beginPhrases: `bank` holds what the card's come after.
    // phrasesFor: call at each load; it lists what that key needs read, all of it only if the card was started again.
    // readPhrases reads the next file: a .PHR takes about 25 ms, through `scratch`, a whole project. While the card is
    // out it reads nothing.
    void beginPhrases(app::PhraseBank& bank);
    void phrasesFor(app::PhraseBank& bank, int key, int scale);
    bool phrasesLeft();   // there are files to read, and a card to read them from
    void readPhrases(app::PhraseBank& bank, app::Project& scratch, const app::SampleLib& lib);
    int phrasesSkipped() const;   // files it could not read so far, and those past the bank

    // ---- the preset library: /FOLLY/PRESETS, /MY FOLLY/PRESETS and INDEX.PIX (app::presetsOpen reads them through
    // this)
    app::PresetStorage& presets();

    // ---- project slots (app::Services)
    bool slotInfo(int slot, app::SlotInfo& out);
    bool saveSlot(int slot, const app::Project& pj, const app::SampleLib& lib);
    // of the file a save would write, and its size
    uint32_t songCrc(const app::Project& pj, const app::SampleLib& lib, uint32_t* bytes);
    // `left`: as it was left (beginLeft)
    bool loadSlot(int slot, app::Project& pj, app::Project& scratch, const app::SampleLib& lib, int& missing,
                  bool left = false);
    bool deleteSlot(int slot);
    // The work in memory, kept over a power-off: WORK.DBP and WORK.BAK, taken in turn, so a power cut during one leaves
    // the one before it. loadWork: Damaged when there is a file and neither holds up. It uses `pj` and `scratch` both.
    enum class Work : uint8_t { None, Loaded, Damaged };
    bool keepWork(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib);
    // The same in pieces: the song is copied into memory at once; then call keepSome every pass until it says something
    // else than More. False: nothing slow is started for it (a card that needs a check or a restart, another song's
    // work that wants a slot): use keepWork.
    enum class Keep : uint8_t { Idle, More, Done, Failed };
    // `stays`: `pj` is a copy nobody writes to, packed a piece a call as well. Whoever wants its room must call
    // packRest() first.
    bool beginKeep(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib, bool stays = false);
    void packRest();
    bool packing() const;
    // what keepSome does next: 0 nothing, 1 packs, 2 and 3 look at the files, 4 reads the last one, 5 opens, 6 writes 4
    // KB or closes, 7 reads back
    uint8_t keepStep() const;
    Keep keepSome();
    // A slot's song that a load left with unsaved changes, by keepSome too: LEFTn.DBP and .BAK, taken in turn, with the
    // save it was made from. Once the slot holds another save it no longer counts (app::CardStore::keepLeft). On a card
    // not yet checked it waits for the check. `stays`: as in beginKeep.
    void beginLeft(int slot, const app::Project& song, const app::SampleLib& lib, bool fresh = false,
                   bool stays = false);
    bool slotHas(int slot, const app::Project& pj, const app::SampleLib& lib);   // its newest save is just this song
    app::Left leftEnds(bool now);
    bool leftGoes() const { return leftGoes_; }   // keepSome is at such a song
    bool hasLeft(int slot, uint32_t save = 0);   // of that save (0: of the one the slot has now)
    Work loadWork(app::Project& pj, app::Project& scratch, const app::SampleLib& lib, app::WorkPlace& at, int& missing);
    // The whole-card check the first write needs, about `reads` reads at a time, writing nothing. Call it every pass
    // after a start of the card, or the first write does the rest at once: seconds on a big card. True: not done yet.
    bool checkSome(uint32_t reads = 2);
    static constexpr uint32_t kAllOfIt = 0xFFFFFFFFu;
    // The preset index to the card, after a start that had to read every preset file, so that the next one is quick.
    // Call it every pass while nobody plays or touches anything: it waits for the check, and tries once a start. True:
    // this pass did it.
    bool keepIndex();
    // A file too long for memory, written as it is made (audio/SongExport.h): always a new one. A WAV's header is put
    // right at the end, by exportRewrite. Closing reads all of it back. False: the file is taken away, or part of it
    // stays when the card takes no more writes.
    bool exportOpen(const char* folder, const char* name);
    const char* exportedTo(bool folder);   // the last export's file, or the folder of its files (from then on too)
    bool exportWrite(const void* data, size_t n);
    bool exportRewrite(uint32_t at, const void* data, size_t n);
    bool exportClose(bool keep);
    // Only if the file already exists: an opt-in made on a computer (docs/BOARD_TESTING.md).
    bool rewriteIfPresent(const char* path, const char* text, size_t n);
    bool writeText(const char* path, const char* text, size_t n);   // the whole file, made if missing
    bool readIfPresent(const char* path, char* text, size_t cap);   // its start, NUL-terminated; false: no such file
    // The kept work's newest file, copied to CRASH.DBP. Never a rename (docs/STORAGE.md).
    bool copyWorkAside();
    bool moveFile(const char* from, const char* to);   // a board session's: `to` is replaced
    bool append(const char* path, const char* text, size_t n);   // at the end, made if missing
    // A one-shot request file (docs/BOARD_TESTING.md): up to cap-1 bytes of it, zero-terminated; removed, so that the
    // request runs once.
    bool takeIfPresent(const char* path, char* text, size_t cap);
    app::Toast exportProblem() const;   // when it was not the card as a whole (None: unknown)
    // what a render needs, without dropping anything: how many could not be loaded
    int ensureProjectSamples(app::SampleLib& lib, const app::Project& pj);
    // the last load's newest save did not hold up, and the one before it was loaded
    bool loadFellBack() const { return fellBack_; }
    // Board-session builds (DBOY_SEQ_CYCLES): whole-card checks and WAV reads, in ms.
    struct IoStats {
        uint32_t checks = 0, checkMsLast = 0, checkMsMax = 0, wavs = 0, wavFrames = 0, wavMs = 0;
    };
    static const IoStats& io();

   private:
    void allocate();
    bool writeWav(const char* path, const int16_t* data, uint32_t frames, uint32_t rate);
    // to the next free /Sample/REC name, which becomes its own. false: lastSaveError()
    bool writeTake(app::SampleItem& it);
    // `cut`: a longer one reads its first `capacity` frames (a preview) instead of failing Full.
    Load beginRead(const app::SampleLib& lib, int i, int16_t* out, size_t capacity, bool cut);
    Load readMore();   // for kReadMs
    void dropRead();
    void resetCache(app::SampleLib& lib);
    void finishPresetReplace();
    void settleHome();
    bool start();
    bool startAfterFault();
    void dropKeep();   // whoever needs the kept work's files: what was half written goes
    void letGoKeep();   // ... at once
    void dropLeft();
    bool begin(const app::Project& pj, const app::SampleLib& lib, int slot, const void* mark);
    bool packs(const app::Project& pj, const app::SampleLib& lib, int slot);
    void starts(int slot, uint32_t bytes, const void* mark);
    void goesTo(int slot);
    bool ready(bool checked);   // for another song to be kept
    Keep leftIs(app::Left how);
    app::Left left_ = app::Left::Failed;   // how the last one went
    bool leftGoes_ = false, leftsRead_ = false;
    uint32_t lefts_ = 0;   // the slots with a LEFTn file, a bit each
    static_assert(app::kCardSlots <= 32, "a bit a slot");
    static void allocateOnce();   // what the card check and the phrases need later
    bool mounted_ = false, readOnly_ = false, checked_ = false;
    bool starting_ = false;   // start() is finishing a preset replace: a fault in it must not start the card again
    bool away_ = false;   // out, or did not start: poll() looks for it
    bool restarted_ = false;   // for poll() to report
    bool noVolume_ = false;   // the card answers, but has no file system we read
    bool locked_ = false;   // the card says it must not be written
    app::Toast told_ = app::kNoToast;   // what news() said last
    int returnTries_ = 0;
    uint32_t triedAt_ = 0, restarts_ = 0;
    bool fellBack_ = false;
    static constexpr int kWorkSlot = app::kCardSlots;   // the kept work, after the slots
    struct {
        uint32_t generation = 0, crc = 0;   // 0: none
        bool is(uint32_t g, uint32_t c) const { return g == generation && c == crc; }
    } workSeen_;   // what this device loaded or wrote last
    bool keepEarlierWork(int which);
    app::Toast put_ = app::kNoToast;   // for news(): where it put a song, or that it could not
    bool writeSlot(int slot, const app::Project& pj, const app::SampleLib& lib, const app::WorkPlace* at);
    bool readSlot(int slot, app::Project& pj, app::Project& scratch, const app::SampleLib& lib, int& missing,
                  app::WorkPlace* at);
    bool indexTried_ = false;   // once a start
    bool looked_ = false, checking_ = false;   // the check has run; it has begun
    // One SDRAM block filled from the start, emptied as a whole.
    int16_t* cache_ = nullptr;
    size_t cacheFrames_ = 0, cacheUsed_ = 0;
    app::SampleCache* room_ = nullptr;
    size_t refused_ = 0;   // frames of the last sample that did not fit
    size_t holeAt_ = 0, holeFrames_ = 0;   // makeHole's, for the next sample
    int16_t* place(size_t& room);   // where the next sample goes, and how long it may be
    void placed(const int16_t* at, size_t frames);
    bool lent_ = false;
    int saveError_ = 0;
    uint32_t lateTriedAt_ = 0;   // restarts_ when a take last failed
    // Overwritten by the next one browsed.
    int16_t* audition_ = nullptr;
    size_t auditionFrames_ = 0;
    int auditionItem_ = -1;
    // The indexed samples' paths ("Kick/Altair_1.wav"), one pool.
    char* paths_ = nullptr;
    // paths_ up to shippedPaths_: samples in /FOLLY/SAMPLES, the rest in /Sample
    size_t pathsCap_ = 0, pathsUsed_ = 0, shippedPaths_ = 0;
    bool isShipped(const char* path) const { return path >= paths_ && path < paths_ + shippedPaths_; }
    void readFolders(app::SampleLib& lib, const char* from, bool again);
    int firstCardSample_ = 0;
    int samplesIgnored_ = 0, foldersIgnored_ = 0;
};

extern Card card;

// A name in the player's folder, /MY FOLLY (or /CATHODE, on a card that would not take the new name). Good until the
// next call.
const char* ownPath(const char* rest);
// that folder is the player's from here on, so a card that plays at random leaves the real one alone (sessionHome).
// nullptr: MY FOLLY again
void playIn(const char* folder);

}   // namespace board

#endif
