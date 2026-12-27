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
#include "audio/MemoryPool.h"
#include "storage/Npk.h"
#include "gfx/Backdrop.h"

// The SD card (SDMMC2 + FatFs, both as the stock firmware sets them up): the project slots in /MY FOLLY, and the stock card's
// samples in /Sample/<category>/*.wav. The samples are indexed at boot (name, folder: sorted, so a project's sample numbers stay the
// same while the card does) and their audio is loaded into an SDRAM cache when a project or a lane needs it; a sample browsed or
// auditioned goes to a separate buffer that the next audition overwrites, so browsing never fills the cache. Main loop only.
//
// Starting up reads the card and writes nothing (but see keepIndex). Everything that writes goes through beginWrite(): the first time after a start that reads the whole file system
// (storage/CardCheck.h), and a card that fails it is only read from then on. One that gave a write error is only read until the next write is asked for: then it is
// started again as at power-on, check included, a few times in a row at most. A card taken out and put back is started again too (poll). Nothing is ever repaired or
// formatted. A save either completes, read back from the card, or leaves the previous version in place: docs/STORAGE.md.
namespace board {

class Card {
   public:
    bool mount();                       // at start-up, once. false: no card, or not readable
    bool poll();                        // once a main-loop pass: takes back a card put in. true, once, when the card was started again since the last call
    bool mounted();                     // also notices a card that was pulled, or that a write failed
    bool beginWrite();                  // false: the card must not be written; see writeProblem()
    bool writesCleared() const { return mounted_ && checked_ && !readOnly_; }   // beginWrite() has passed (and will not start a check now)
    const char* writeProblem();         // why not, in a few words for NEMDIAG; nullptr if nothing is known to be wrong
    app::Toast problem();               // the same for the player, with what to do about it: no card, one it cannot read, or why the last write failed
    app::Toast news();                  // once a main-loop pass: problem(), once, when the card went, one put in cannot be used, or the check found it must not be written. None: nothing new
    bool canRetry() const;              // with writeProblem(): asking for the write again may work. false: the card needs a computer
    uint32_t restarts() const { return restarts_; }   // times the card was started again since power-on
    const char* checkAgain();           // the whole file system read again now (a test): what is wrong with it, or nullptr

    enum class Load : uint8_t { Ok, Bad, Full, NoCard, More };   // More: some of it was read, ask again

    // ---- samples
    // Index every WAV on the card into `lib` (after the built-in ones it already holds). Returns how many were found.
    // At every start, card or none: it is also what tells the built-in samples from the card's.
    int indexSamples(app::SampleLib& lib);
    // A card put back: the player's files that are not in the list yet go to its end, so no sample's number moves. Returns how many. Takes the main loop's
    // time as a start does: with nothing playing.
    int indexNew(app::SampleLib& lib);
    int samplesIgnored() const { return samplesIgnored_; }   // files the last indexSamples had no place for
    int foldersIgnored() const { return foldersIgnored_; }   // ... and folders it could not read
    // Sample `i`'s audio into the cache, all of it now (a long one is seconds): for a load, a render, never while someone plays.
    Load ensureLoaded(app::SampleLib& lib, int i);
    // The same a few ms at a time: More until it is whole. The panel is polled by the loop that reads, so this is how a sample is read while
    // someone plays. One read is on its way at a time: asking for another sample lets the first go, and so does whatever moves the samples' memory.
    Load loadSome(app::SampleLib& lib, int i);
    // Sample `i`'s audio somewhere it can be auditioned, a few ms at a time: the cache if it is there, else the audition buffer.
    Load auditionSome(app::SampleLib& lib, int i);
    bool reading() const;               // a read is on its way: ask again on the next pass
    // Every sample a project uses (lane samples, sample locks), in a fresh cache. Call with the sound stopped.
    void loadProjectSamples(app::SampleLib& lib, const app::Project& pj);
    // The cache was full for the sample ensureLoaded just refused (app/SampleCache.h). First makeHole: samples the project no longer uses make way
    // where they lie. True: once no voice reads from [lo, hi), ensureLoaded puts the sample there. False: no gap is long enough, so liftCache,
    // then with every sampler faded packCache, and ensureLoaded.
    bool makeHole(app::SampleLib& lib, const app::Project& pj, const int16_t*& lo, const int16_t*& hi);
    void liftCache(app::SampleLib& lib, const app::Project& pj);
    void packCache(app::SampleLib& lib);
    bool canEvict(const app::SampleLib& lib, const app::Project& pj);   // not all of the cache is the project's: samples it no longer uses, or gaps
    size_t cacheBytes() const { return cacheFrames_ * sizeof(int16_t); }   // the sample cache's size (SDRAM), and what is filled (C05 #333)
    size_t cacheUsedBytes() const { return cacheUsed_ * sizeof(int16_t); }

    // ---- the samples' memory
    // Sizes the pool from what SDRAM has left. Call once, before anything loads.
    void openPool();
    audio::MemoryPool& pool() { return pool_; }
    // The free memory above the samples, for a recording. While it is lent out nothing loads or moves.
    int16_t* lendPool(size_t& frames);
    void endLend() { lent_ = false; }
    // A recording that ends here, in the lent memory, becomes a sample: saved to /Sample/REC when there is a card, on the list either way. The sample's number, or -1.
    int keepRecording(app::SampleLib& lib, uint32_t frames, uint32_t rate);
    // The takes that did not reach the card then (none in, or full), written now: each has its file and its name from here on. How many still wait.
    // hasLateTakes: there is one. `anew`: and the card was started again since the last try (a full card would be filled at every STOP).
    bool hasLateTakes(const app::SampleLib& lib, bool anew = false) const;
    int keepLateTakes(app::SampleLib& lib);
    int lastSaveError() const { return saveError_; }   // why the last take did not reach the card (0: it did)

    // PRISM's card banks, /FOLLY/PACKS/PRISM/BANKS.NPK, held open in a file object of its own for audio::WaveBanks (main loop only).
    // nullptr: no card, or no pack on it.
    storage::NpkSource* openBanks();

    // ---- world backdrops: /FOLLY/BD/bdNNNNN.nbd, NNNNN the world's unit id (core/Id.h; gfx/Backdrop.h has the format, tools/bake_backdrop.py
    // writes it). At boot, before openPool: the lowest cap::kBackdrops ids are read whole into SDRAM, in ascending order, and stay there; a damaged
    // file, or one past the shelf, is counted in shelf.skipped. Returns how many are on the shelf. Never during play.
    int loadBackdrops(gfx::BackdropShelf& shelf);
    // The start-up picture's scenery, /FOLLY/BD/SPLASH.NBD (gfx/Splash.h; tools/art/splash.py writes it): read whole into SDRAM, kept for good.
    // false: no card, no file, or a damaged one, and the start-up shows the plain mark.
    bool loadSplash(gfx::Backdrop& bd);

    // ---- kits: /FOLLY/KITS/*.KIT and the player's in /MY FOLLY/KITS (app/Kit.h, C07 #335): the first cap::kKitBank files by name go into the bank, in that
    // order (a project file renamed .KIT reads as a kit too). beginKits, at start-up, lists them; readKit reads the next one, about 10 ms of the main loop.
    // True: there are more. While the card is out it reads nothing and says true. `scratch`: a whole project, which every read goes through.
    void beginKits(app::KitBank& bank);
    bool readKit(app::KitBank& bank, app::Project& scratch, const app::SampleLib& lib);
    int kitsSkipped() const;   // damaged ones so far, and those past the bank
    // A kit the player keeps from the panel (W12): /MY FOLLY/KITS/<its name>.KIT, over the one of that name. A write that fails, or a power cut, leaves the
    // old kit or the new one. false: not written (writeProblem()).
    bool saveKit(const app::Kit& kit, const app::SampleLib& lib);
    bool deleteKit(const char* name);   // that file. false: it is still there
    // /FOLLY/KITS/ALTS.TXT: each factory kit's role alternates (app/HotSet.h KitAlts), at start-up. Lines it cannot read are counted in
    // `skipped`. Returns the rows read (0: no file).
    int loadKitAlts(app::KitAlts& alts, int* skipped = nullptr);

    // ---- phrases: /PHRASES (F05 #311, design section 15). Each .MID file (app/MidiPhrase.h: its first
    // track with notes, as KIND its folder's name says, roleOfFolder; none: a drum split or a lead) and each .PHR file (a project file: the
    // phrases it holds, each keeping its id unless the bank has it; the factory's are in /FOLLY/PHRASES), in the folder and one folder
    // down, sorted by path, into `bank` after what it holds; a .MID's phrases, and a .PHR's whose id is taken, get ids from kCardPhraseId0. Melodic files read as degrees of `key` and `scale` (the project's).
    // beginPhrases: `bank` holds what the card's come after. phrasesFor: what a song in that key needs read is listed; for the next song that is the .MID files
    // and what comes after them, if its key is another, and all of them only if the card was started again meanwhile. readPhrases reads the next file: a .PHR
    // takes about 25 ms of the main loop, through `scratch`, a whole project. While the card is out it reads nothing.
    void beginPhrases(app::PhraseBank& bank);
    void phrasesFor(app::PhraseBank& bank, int key, int scale);
    bool phrasesLeft();   // there are files to read, and a card to read them from
    void readPhrases(app::PhraseBank& bank, app::Project& scratch, const app::SampleLib& lib);
    int phrasesSkipped() const;   // files it could not read so far, and those past the bank

    // ---- the preset library: /FOLLY/PRESETS/*.PRS, the player's in /MY FOLLY/PRESETS, and INDEX.PIX (app::presetsOpen reads them through this)
    app::PresetStorage& presets();

    // ---- project slots (app::Services)
    bool slotInfo(int slot, app::SlotInfo& out);
    bool saveSlot(int slot, const app::Project& pj, const app::SampleLib& lib);
    uint32_t songCrc(const app::Project& pj, const app::SampleLib& lib, uint32_t* bytes);   // of the file a save would write, and its size
    bool loadSlot(int slot, app::Project& pj, app::Project& scratch, const app::SampleLib& lib, int& missing, bool left = false);   // `left`: as it was left (beginLeft)
    bool deleteSlot(int slot);
    // The work in memory, kept over a power-off (design L17): /MY FOLLY/WORK.DBP and WORK.BAK, taken in turn as a slot's two files are, so a
    // power cut during one leaves the one before it. loadWork: Damaged when there is a file and neither holds up. It uses `pj` and `scratch` both.
    enum class Work : uint8_t { None, Loaded, Damaged };
    bool keepWork(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib);
    // The same in pieces, so that no pass of the main loop waits for all of it: the song is copied into memory at once, and written by keepSome until it
    // says something else than More. True: it is on its way. Nothing slow is started for it: a card that needs a look or a restart first, and another
    // song's work that wants a slot, are left for keepWork.
    enum class Keep : uint8_t { Idle, More, Done, Failed };
    // `stays`: `pj` is a copy nobody writes to, packed a piece a call as well. Whoever wants its room calls packRest() first.
    bool beginKeep(const app::Project& pj, const app::WorkPlace& at, const app::SampleLib& lib, bool stays = false);
    void packRest();
    bool packing() const;
    uint8_t keepStep() const;   // what keepSome does next: 0 nothing, 1 packs, 2 and 3 look at the files there are, 4 reads the last one, 5 opens, 6 writes 4 KB or closes, 7 reads back
    Keep keepSome();
    // A slot's song that a load left with changes no save holds, by keepSome too: to LEFTn.DBP and .BAK, taken in turn, with the save it was made from. Once
    // the slot holds another save it is not looked at any more, and is written over (app::CardStore::keepLeft). At a card not yet checked it waits for the check, which goes on a piece a pass. `stays`: as in beginKeep.
    void beginLeft(int slot, const app::Project& song, const app::SampleLib& lib, bool fresh = false, bool stays = false);
    bool slotHas(int slot, const app::Project& pj, const app::SampleLib& lib);   // its newest save is just this song
    app::Left leftEnds(bool now);
    bool leftGoes() const { return leftGoes_; }   // what keepSome is at is such a song
    bool hasLeft(int slot, uint32_t save = 0);   // of that save (0: of the one the slot has now)
    Work loadWork(app::Project& pj, app::Project& scratch, const app::SampleLib& lib, app::WorkPlace& at, int& missing);
    // The whole-card check the first write needs, about `reads` reads of the card at a time and writing nothing: a call a main-loop pass after every start of
    // the card, so that no write stalls for it (seconds on a big card). A write that comes sooner does the rest at once. True: it is not done yet.
    bool checkSome(uint32_t reads = 2);
    static constexpr uint32_t kAllOfIt = 0xFFFFFFFFu;
    // After a start that had to read every preset file (new sounds on the card): the index goes to the card, once that check is done, so that the next start is
    // quick again. A call a main-loop pass while nobody plays or touches anything. One try after each start of the card, and it says nothing when that fails.
    // True: this pass did it.
    bool keepIndex();
    // A file too long for memory, written as it is made (audio/SongExport.h): a new file, never one that is there. A WAV's header is put right at the end, by exportRewrite.
    // Closing reads all of it back. False: the file is taken away if the card still takes writes. Otherwise part of it stays, for a computer to delete.
    bool exportOpen(const char* folder, const char* name);
    const char* exportedTo(bool folder);   // the last export's file, or the folder of its files (from then on too)
    bool exportWrite(const void* data, size_t n);
    bool exportRewrite(uint32_t at, const void* data, size_t n);
    bool exportClose(bool keep);
    // Replace the text of `path` only if that file already exists (an opt-in the user makes on a computer: docs/BOARD_TESTING.md).
    // Main loop only; the first write after boot runs the card check (seconds on a big card).
    bool rewriteIfPresent(const char* path, const char* text, size_t n);
    bool writeText(const char* path, const char* text, size_t n);   // the whole file, made if it is not there
    bool readIfPresent(const char* path, char* text, size_t cap);   // the file's start, NUL-terminated; false: no such file
    // The kept work's newest file, copied to CRASH.DBP, where no keep reaches it. Never a rename (docs/STORAGE.md).
    bool copyWorkAside();
    bool moveFile(const char* from, const char* to);                 // a board session's: `to` is replaced. false: there is no `from`, or it could not
    bool append(const char* path, const char* text, size_t n);       // at the end, made if missing (a board session's results)
    // A one-shot request file (docs/BOARD_TESTING.md): if `path` exists, reads up to cap-1 bytes of it into `text` (zero-terminated), removes it and
    // returns true. Removed so that the request runs once, not at every boot.
    bool takeIfPresent(const char* path, char* text, size_t cap);
    app::Toast exportProblem() const;   // why the last of these failed, when it was not the card as a whole (None: unknown)
    int ensureProjectSamples(app::SampleLib& lib, const app::Project& pj);   // what a render needs, loaded without dropping anything: how many could not be
    bool loadFellBack() const { return fellBack_; }
    // Storage timing (board-session builds, DBOY_SEQ_CYCLES; audit fix 4): whole-card checks and WAV reads, in ms (HAL_GetTick)
    struct IoStats { uint32_t checks = 0, checkMsLast = 0, checkMsMax = 0, wavs = 0, wavFrames = 0, wavMs = 0; };
    static const IoStats& io();   // the last load's newest save did not hold up, and the one before it was loaded

   private:
    void allocate();
    bool writeWav(const char* path, const int16_t* data, uint32_t frames, uint32_t rate);
    bool writeTake(app::SampleItem& it);   // its audio to the next free /Sample/REC name, which becomes its own. false: lastSaveError()
    // Begins reading sample `i` to `out`. `cut`: one longer than `capacity` reads its first `capacity` frames (a preview) instead of failing Full
    Load beginRead(const app::SampleLib& lib, int i, int16_t* out, size_t capacity, bool cut);
    Load readMore();                    // the read on its way, for kReadMs
    void dropRead();
    void resetCache(app::SampleLib& lib);
    void finishPresetReplace();
    void settleHome();
    bool start();             // the card, the volume, and nothing known about either
    bool startAfterFault();
    void dropKeep();          // whoever needs the kept work's files takes them: what was half written goes
    void letGoKeep();         // ... at once
    void dropLeft();
    bool begin(const app::Project& pj, const app::SampleLib& lib, int slot, const void* mark);
    bool packs(const app::Project& pj, const app::SampleLib& lib, int slot);
    void starts(int slot, uint32_t bytes, const void* mark);
    void goesTo(int slot);
    bool ready(bool checked);   // for another song to be kept
    Keep leftIs(app::Left how);
    app::Left left_ = app::Left::Failed;            // how the last one went
    bool leftGoes_ = false, leftsRead_ = false;
    uint32_t lefts_ = 0;      // the slots with a LEFTn file, a bit each
    static_assert(app::kCardSlots <= 32, "a bit a slot");
    static void allocateOnce();   // what the card check and the phrases need later
    bool mounted_ = false, readOnly_ = false, checked_ = false;
    bool starting_ = false;   // start() is finishing a preset replace: a fault in it is not a reason to start again
    bool away_ = false;       // the card is out, or did not start: poll() looks for it
    bool restarted_ = false;  // for poll() to report
    bool noVolume_ = false;   // the card answers, and holds no file system this firmware reads
    bool locked_ = false;     // the card says it must not be written
    app::Toast told_ = app::kNoToast;   // news() has said it
    int returnTries_ = 0;
    uint32_t triedAt_ = 0, restarts_ = 0;
    bool fellBack_ = false;
    static constexpr int kWorkSlot = app::kCardSlots;   // the kept work, after the slots
    struct {
        uint32_t generation = 0, crc = 0;   // 0: none (the first keep's is 1)
        bool is(uint32_t g, uint32_t c) const { return g == generation && c == crc; }
    } workSeen_;   // the kept work this device loaded or wrote last
    bool keepEarlierWork(int which);
    app::Toast put_ = app::kNoToast;   // ... where it put a song, or that it could not: for news()
    bool writeSlot(int slot, const app::Project& pj, const app::SampleLib& lib, const app::WorkPlace* at);
    bool readSlot(int slot, app::Project& pj, app::Project& scratch, const app::SampleLib& lib, int& missing, app::WorkPlace* at);
    bool indexTried_ = false;                  // keepIndex has had its try since the card started
    bool looked_ = false, checking_ = false;   // the check has run, and nothing was written since; it has begun
    // the sample cache: one SDRAM block filled from the start, emptied as a whole (sized from what SDRAM has left)
    int16_t* cache_ = nullptr;
    size_t cacheFrames_ = 0, cacheUsed_ = 0;
    app::SampleCache* room_ = nullptr;   // (SDRAM, with the cache)
    size_t refused_ = 0;                 // the frames the last sample that did not fit has
    size_t holeAt_ = 0, holeFrames_ = 0; // makeHole's, for the next sample
    int16_t* place(size_t& room);  // where the next sample goes, and how long it may be
    void placed(const int16_t* at, size_t frames);
    audio::MemoryPool pool_;
    bool lent_ = false;
    int saveError_ = 0;
    uint32_t lateTriedAt_ = 0;   // restarts_ when a take last failed to reach the card
    // the audition buffer: the last sample browsed, overwritten by the next
    int16_t* audition_ = nullptr;
    size_t auditionFrames_ = 0;
    int auditionItem_ = -1;
    // the file paths of the indexed samples ("Kick/Altair_1.wav"), one pool
    char* paths_ = nullptr;
    size_t pathsCap_ = 0, pathsUsed_ = 0, shippedPaths_ = 0;   // paths_ up to shippedPaths_: samples in /FOLLY/SAMPLES, the rest in /Sample
    bool isShipped(const char* path) const { return path >= paths_ && path < paths_ + shippedPaths_; }
    void readFolders(app::SampleLib& lib, const char* from, bool again);
    int firstCardSample_ = 0;
    int samplesIgnored_ = 0, foldersIgnored_ = 0;
};

extern Card card;

// A name in the player's folder, /MY FOLLY (or /CATHODE, on a card that would not take the new name): songs, sounds, kits, settings. Good until the next call
const char* ownPath(const char* rest);
void playIn(const char* folder);   // from here on that folder is the player's: a card that plays at random leaves the real one alone (board/Session.h sessionHome). nullptr: MY FOLLY again

}  // namespace board

#endif
