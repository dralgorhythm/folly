#include "core/capacity/Kits.h"
#include "core/capacity/Phrases.h"
#include "core/capacity/Screen.h"
#include "board/Card.h"
#include "gfx/Cast.h"

#include "app/FactoryPhrases.h"
#include "app/MidiPhrase.h"

#include <initializer_list>
#include <stdlib.h>
#include <string.h>

#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/Toasts.h"
#include "fatfs.h"
#include "gfx/Canvas.h"
#include "main.h"
#include "memory/SdramHeap.h"
#include "sdmmc.h"
#include "storage/CardCheck.h"

#ifndef DBOY_SD_CLKDIV   // CMake (firmware/CMakeLists.txt, #70); the host tests build without it
#define DBOY_SD_CLKDIV 5
#endif

namespace board {

Card card;

using namespace app;

constexpr size_t kReserveBytes = 32u * 1024u;      // SDRAM left free, for an allocation after start-up that should not be there (memory/SdramHeap.h; `late_allocs` in the log). Past it the board stops. It was 256 KB: 171 runs of cards K13 to K17 took none of it
// each of the two audition buffers: 3 s at 48 kHz. A longer sample previews its first 3 s (perf audit W15: 2 x 512k frames held 2 MB of SDRAM
// the cache could not use; at 3 s the cache gains ~1.5 MB). Loading it for keeps reads the whole file again.
constexpr size_t kAuditionFrames = 3u * 48000u;
constexpr size_t kPathPool = 160u * 1024u;
constexpr size_t kSamplePath = 256;                    // a sample's path inside its place on the card, with the 0: a song file's name for it holds 255 (ProjectFile, SMPL)
constexpr size_t kFolderPath = 16 + kSamplePath;       // ... with the place
constexpr int kMaxFolders = 1024;                      // read at a start: a damaged card's folder that holds itself ends
constexpr size_t kSectorBytes = 512;
constexpr uint32_t kReadMs = 4;                    // how long one pass of the main loop reads a sample for: a key waits this long at most (and for one buffer more)
constexpr size_t kClusterMapBytes = 256u * 1024u;  // the card check's map of the clusters, 2 M at a time: 64 GB at the 32 KB a computer formats that size with. A bigger card is walked again for the next 2 M

static FIL gFile;                         // one, static, in AXI RAM (the SD DMA reaches it)
static FIL gSample;                       // the sample being read in pieces, over many passes of the main loop
static FIL gExport;                       // an export stays open while the main loop goes on, and the card's other work with it
static FIL gPack;                         // PRISM's card banks (BANKS.NPK): open from boot, read a bank at a time
static FIL gKeepFile;                     // the kept work, written in pieces while someone plays
alignas(32) static uint8_t gBuf[4096];    // read buffer for sample conversion

namespace {
struct WavFormat {
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0, dataBytes = 0;
};

// The one sample read on its way (Card::loadSome, auditionSome)
struct SampleRead {
    int item = -1;              // -1: none on its way
    bool cut = false;           // to the audition buffer: only a preview's length is read
    uint32_t volume = 0;        // the mount it was opened on
    WavFormat w;
    int16_t* out = nullptr;
    uint32_t frames = 0, done = 0;
};
SampleRead gRead;
}  // namespace

static bool pinSaysCard() { return !(SDMMC2_DETECT_GPIO_Port->IDR & SDMMC2_DETECT_Pin); }   // the detect line is low with a card in

// The detect switch, believed once it has said the same for kPinSettleMs: a knock opens it for a moment, and a card going in bounces.
constexpr uint32_t kPinSettleMs = 50;
constexpr uint32_t kReturnRetryMs = 1000;   // a card back in the slot that does not start (half way in, dirty contacts) is tried again this often,
constexpr int kReturnTries = 5;             // this many times
constexpr int kFaultTries = 3;              // how often in a row a card that gives faults is started again before only taking it out helps
static struct { bool in = false, raw = false; uint32_t since = 0; } gPin;

static bool cardPresent() {
    const bool raw = pinSaysCard();
    if (raw == gPin.in) { gPin.raw = raw; return raw; }
    const uint32_t now = HAL_GetTick();
    if (raw != gPin.raw) { gPin.raw = raw; gPin.since = now; }
    if (now - gPin.since >= kPinSettleMs) gPin.in = raw;
    return gPin.in;
}

// ---------------------------------------------------------------------------------------------------------------------------------

namespace {
struct CardSectors : storage::SectorReader {
    bool read(uint32_t lba, uint8_t* buf, uint32_t count) override { return disk_read(0, buf, lba, count) == RES_OK; }
};
storage::CardFault gFault = storage::CardFault::None;
uint32_t gVolume = 0;   // counts the mounts: a file left open over one (PRISM's banks) has to be opened again
int gFaultStarts = 0;   // times the card was started again after a fault, since something last reached it whole

bool gShipped = false;   // the card in the slot has a /FOLLY

// The player's own folder: songs, sounds, kits and settings. It was CATHODE until 2026-12-23, after an engine that is gone. Card::settleHome gives such a
// folder the new name, once; on a card that does not take it, everything goes on under the old one.
constexpr char kHome[] = "MY FOLLY", kOldHome[] = "CATHODE";
bool gOldHome = false;
const char* gHome = kHome;   // ... but for a card that plays at random (playIn)
uint32_t folderAt(const char* name) {   // the cluster a folder starts at, 0: there is none
    static DIR d;
    if (f_opendir(&d, name) != FR_OK) return 0;
    const uint32_t at = (uint32_t)d.obj.sclust;
    f_closedir(&d);
    return at;
}
FRESULT gMounted = FR_OK;   // what the last mount said
bool mountVolume() {
    gMounted = f_mount(&SDFatFS, SDPath, 1);
    if (gMounted != FR_OK) return false;
    ++gVolume;
    FILINFO fi;
    gShipped = f_stat("FOLLY", &fi) == FR_OK && (fi.fattrib & AM_DIR);
    gOldHome = gHome == kHome && !folderAt(kHome) && folderAt(kOldHome);
    return true;
}

}  // namespace

const char* ownPath(const char* rest) {
    static char path[96];
    strcpy(path, gOldHome ? kOldHome : gHome);
    strcat(path, "/");
    strncat(path, rest, sizeof(path) - strlen(path) - 1);
    return path;
}

void playIn(const char* folder) { gHome = folder ? folder : kHome; }

namespace {
// What a release puts on the card is all in one folder, /FOLLY, and nothing of the player's is ever written there: an update replaces the folder
// whole (docs/INSTALL.txt). A card laid out before that has the same folders beside the player's songs.
template <size_t N>
const char* shipped(char (&path)[N], const char* rest) {
    strcpy(path, gShipped ? "FOLLY/" : ownPath(""));
    strncat(path, rest, N - strlen(path) - 1);
    return path;
}

app::Toast gWhy = app::Toast::None;   // why the last write failed, when the card itself is well

// Every write goes through these two, so that a card with no room, or with something else under a name that is needed, is never "a card error"
FRESULT openWrite(FIL& f, const char* path, BYTE how) {
    const FRESULT r = f_open(&f, path, how);
    if (r == FR_DENIED && SDFatFS.free_clst == 0) gWhy = app::Toast::CardFull;   // (a folder that would have had to grow)
    if (r == FR_NO_PATH) gWhy = app::Toast::FolderNameTaken;                     // (a file has the name of the folder)
    return r;
}
FRESULT writeAll(FIL& f, const void* from, UINT n, UINT& put) {
    const FRESULT r = f_write(&f, from, n, &put);
    if (r == FR_OK && put < n) gWhy = app::Toast::CardFull;
    return r;
}
bool writeAll(FIL& f, const void* from, UINT n) {
    UINT put = 0;
    return writeAll(f, from, n, put) == FR_OK && put == n;
}

// What the check counted, for FatFs, which trusts no FSInfo and would look for the first free cluster from the start of the FAT, a sector at a time: a minute on
// a big full card. The flag keeps it from writing FSInfo, as before.
void tellFreeSpace(const storage::CardReport& report) {
    SDFatFS.free_clst = report.freeClusters;
    SDFatFS.last_clst = report.firstFree > 2 ? report.firstFree - 1 : 0xFFFFFFFFu;
    SDFatFS.fsi_flag = 0x80;   // count-ok: ff.c's own value for "no FSInfo"
}

// FSInfo goes stale from the first write now that FatFs leaves it alone: unknown is the honest value, and a computer works it out again
void forgetFsInfo(uint32_t sector) {
    if (sector == 0 || disk_read(0, gBuf, sector, 1) != RES_OK) return;
    if (presetRd32(gBuf) != 0x41615252u || presetRd32(gBuf + 484) != 0x61417272u) return;
    if (presetRd32(gBuf + 488) == 0xFFFFFFFFu && presetRd32(gBuf + 492) == 0xFFFFFFFFu) return;
    presetWr32(gBuf + 488, 0xFFFFFFFFu);
    presetWr32(gBuf + 492, 0xFFFFFFFFu);
    disk_write(0, gBuf, sector, 1);
}
}  // namespace

bool Card::mount() {
    allocateOnce();
    gPin.in = gPin.raw = pinSaysCard();   // (the card has been where it is since before the power came)
    away_ = !gPin.in;
    gFaultStarts = 0;
    const bool ok = start();
    told_ = problem();   // (the start-up says it)
    return ok;
}

constexpr uint32_t kCsdWriteProtect = 3u << 12;   // PERM_WRITE_PROTECT, TMP_WRITE_PROTECT: the card's own word. (The slider on its side is for the slot to read, and this one has no switch for it)

bool Card::start() {
    mounted_ = readOnly_ = checked_ = looked_ = checking_ = indexTried_ = leftsRead_ = noVolume_ = locked_ = false;
    gWhy = app::Toast::None;
    gFault = storage::CardFault::None;
    if (!cardPresent()) return false;
    // the stock settings (MX_SDMMC2_SD_Init without its Error_Handler: no card or a bad card must not stop the instrument)
    hsd2.Instance = SDMMC2;
    hsd2.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
    hsd2.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
    hsd2.Init.BusWide = SDMMC_BUS_WIDE_4B;
    // DBOY_SD_CLKDIV (CMake, #70): SDMMC_CK = 240 MHz / (2 x ClockDiv). Stock 32 = 3.75 MHz
    // (~1.9 MB/s, the 6-8 s card check); 5 = 24 MHz Default Speed. Flow control stops the bus clock instead of over/underrunning
    // the FIFO when the IDMA is held off on the AXI bus.
    hsd2.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_ENABLE;
    hsd2.Init.ClockDiv = DBOY_SD_CLKDIV;
    if (FATFS_GetAttachedDriversNbr()) { f_mount(nullptr, SDPath, 0); FATFS_UnLinkDriver(SDPath); }   // linked anew, the driver starts the card itself again
    MX_FATFS_Init();
    if (!mountVolume()) { noVolume_ = gMounted == FR_NO_FILESYSTEM; return false; }
    locked_ = (hsd2.CSD[3] & kCsdWriteProtect) != 0;
    mounted_ = true;
    starting_ = true;
    settleHome();
    finishPresetReplace();
    gWhy = app::Toast::None;   // (nobody asked for a write yet)
    starting_ = false;
    return mounted_;
}

// After a fault nobody knows what the card holds, so it is started as at power-on: the card itself, the volume, and before the first write the whole-card check.
bool Card::startAfterFault() {
    if (starting_ || !canRetry()) return false;
    ++gFaultStarts;
    ++restarts_;
    if (!start()) { away_ = true; returnTries_ = 0; return false; }   // (not even that: poll() goes on trying)
    restarted_ = true;
    return true;
}

bool Card::poll() {
    if (!mounted() && away_ && cardPresent()) {
        const uint32_t now = HAL_GetTick();
        if (returnTries_ < kReturnTries && (returnTries_ == 0 || now - triedAt_ >= kReturnRetryMs)) {
            ++returnTries_;
            triedAt_ = now;
            if (start()) { away_ = false; restarted_ = true; ++restarts_; }
        }
    }
    const bool again = restarted_;
    restarted_ = false;
    return again;
}

bool Card::mounted() {
    const bool in = cardPresent();
    if (!in) returnTries_ = 0;
    if (!in && !away_) {   // pulled: every later call fails at once instead of waiting on the bus, until poll() finds a card again
        mounted_ = readOnly_ = false;
        away_ = true;
        gFaultStarts = 0;
        gFault = storage::CardFault::None;
        f_mount(nullptr, SDPath, 0);
    }
    if (mounted_ && !readOnly_ && SD_WritesBlocked()) {
        // a fault: FatFs may hold a dirty sector it can no longer write, and it would not read past that. Mounted again it has only what the card has.
        readOnly_ = true;
        f_mount(nullptr, SDPath, 0);
        mounted_ = mountVolume();
    }
    return mounted_;
}

namespace {
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
constexpr bool kIoTiming = true;   // board sessions only: the host tests' SD model counts HAL_GetTick calls
#else
constexpr bool kIoTiming = false;
#endif
Card::IoStats gIo;
uint32_t ioNow() { return kIoTiming ? HAL_GetTick() : 0; }
void ioWav(uint32_t t0, uint32_t frames, bool whole) {   // one pass of a read
    if (!kIoTiming) return;
    gIo.wavs += whole;
    gIo.wavFrames += frames;
    gIo.wavMs += HAL_GetTick() - t0;
}
storage::CardCheck gCheck;      // the whole-card check
CardSectors gCheckDisk;
uint8_t* gCheckMap = nullptr;   // the check's memory, taken at start-up: a card may come later, and there would be no room for it then
uint32_t* gCheckFolders = nullptr;
uint32_t gCheckMs = 0;          // spent in it so far
void checkBegins() {
    DWORD sectors = 0;
    if (!gCheckMap || !gCheckFolders || disk_ioctl(0, GET_SECTOR_COUNT, &sectors) != RES_OK) sectors = 0;   // (0: no volume fits it, a fault)
    gCheckMs = 0;
    gCheck.begin(gCheckDisk, sectors, (uint32_t)SDFatFS.volbase, gBuf, gCheckMap, kClusterMapBytes, gCheckFolders);
}
bool checkGoesOn(uint32_t reads) {
    const uint32_t t0 = ioNow();
    const bool more = gCheck.step(reads);
    gCheckMs += ioNow() - t0;
    if (kIoTiming && !more) {
        ++gIo.checks;
        gIo.checkMsLast = gCheckMs;
        if (gCheckMs > gIo.checkMsMax) gIo.checkMsMax = gCheckMs;
    }
    return more;
}
}  // namespace

const Card::IoStats& Card::io() { return gIo; }

const char* Card::checkAgain() {
    checkBegins();
    checkGoesOn(kAllOfIt);
    checking_ = looked_ = false;   // (one that was on its way starts over, and the report was this one's)
    if (gCheck.fault() != storage::CardFault::None) return storage::cardFaultName(gCheck.fault());
    return gCheck.report().tailCount ? "OLD DATA AFTER A FOLDER" : nullptr;
}

bool Card::checkSome(uint32_t reads) {
    if (looked_ || checked_ || !mounted()) return false;
    if (!checking_) checkBegins();
    checking_ = checkGoesOn(reads);
    if (checking_) return true;
    gFault = gCheck.fault();
    looked_ = true;
    return false;
}

bool Card::beginWrite() {
    for (const uint32_t from = HAL_GetTick(); !pinSaysCard() && HAL_GetTick() - from <= kPinSettleMs;) {}   // a knock is waited out, a pull is noticed
    gWhy = app::Toast::None;
    if (!mounted() || (readOnly_ && !startAfterFault()) || locked_) return false;
    if (checked_) return true;
    checkSome(kAllOfIt);
    const storage::CardReport& report = gCheck.report();
    if (gFault != storage::CardFault::None) {
        SD_BlockWrites();
        mounted();
        return false;
    }
    forgetFsInfo(report.fsInfoSector);
    // old data behind the end of a folder would come to life with the next new file. By the rules of FAT it is not there, so clearing it changes nothing a reader sees.
    for (int i = 0; i < report.tailCount; ++i) {
        const storage::FolderTail& t = report.tails[i];
        for (uint32_t s = 0; s < t.sectors; ++s) {
            memset(gBuf, 0, kSectorBytes);
            if (s == 0 && t.offset != 0 && disk_read(0, gBuf, t.lba, 1) != RES_OK) return false;
            if (s == 0) memset(gBuf + t.offset, 0, kSectorBytes - t.offset);
            if (disk_write(0, gBuf, t.lba + s, 1) != RES_OK) { mounted(); return false; }
        }
    }
    if (report.tailCount) {   // FatFs may have a sector of a folder in its window
        f_mount(nullptr, SDPath, 0);
        if (!mountVolume()) { mounted_ = false; return false; }
    }
    tellFreeSpace(report);
    // (created here, not at the start: a card only ever read stays as it came)
    for (const char* d : {"", "PRESETS"}) {
        const FRESULT r = f_mkdir(*d ? ownPath(d) : gOldHome ? kOldHome : gHome);
        if (r == FR_DENIED && report.freeClusters == 0) gWhy = app::Toast::CardFull;
        if (r == FR_NO_PATH) gWhy = app::Toast::FolderNameTaken;
        if (r != FR_OK && r != FR_EXIST) return false;
    }
    checked_ = true;
    return true;
}

const char* Card::writeProblem() {
    mounted();
    if (gFault != storage::CardFault::None) return storage::cardFaultName(gFault);
    return !readOnly_ ? nullptr : canRetry() ? "WRITE ERROR, TRY AGAIN" : "WRITE ERROR, AGAIN AND AGAIN";
}

app::Toast Card::problem() {
    if (!mounted()) return !gPin.in ? app::Toast::NoCard : noVolume_ ? app::Toast::CardFormat : app::Toast::CardNoAnswer;
    if (gFault == storage::CardFault::NoVolume) return app::Toast::CardFormat;   // (FAT12 and FAT16: it plays, and is not written to)
    if (locked_) return app::Toast::CardLocked;
    if (writeProblem()) return canRetry() ? app::Toast::CardRetry : app::Toast::CardError;
    return gWhy;
}

app::Toast Card::news() {
    if (put_ != app::Toast::None) { const app::Toast put = put_; put_ = app::Toast::None; return put; }
    const bool trying = away_ && gPin.in && returnTries_ < kReturnTries;   // (poll() may still get it going)
    const bool well = mounted() && !locked_ && (!(looked_ || checked_) || gFault == storage::CardFault::None || canRetry());   // (the check ends while someone plays)
    const app::Toast now = well || trying ? app::Toast::None : problem();
    if (now == told_) return app::Toast::None;
    told_ = now;
    return now;
}

// A damaged file system needs a computer, and so does a card that has failed every time; a fault may be a moment's bad contact.
bool Card::canRetry() const {
    return (gFault == storage::CardFault::None || gFault == storage::CardFault::ReadFailed) && gFaultStarts < kFaultTries;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// samples

// What a computer leaves on a card for itself. A Mac puts a "._NAME.WAV" beside every NAME.WAV it copies: the same ending, no sound in it, and first in every sorted list.
static bool computers(const FILINFO& fi) { return fi.fname[0] == '.' || (fi.fattrib & (AM_HID | AM_SYS)); }
static bool isWav(const FILINFO& fi) {
    const char* n = fi.fname;
    const size_t l = strlen(n);
    if (computers(fi) || (fi.fattrib & AM_DIR)) return false;
    return l > 4 && !strcasecmp(n + l - 4, ".wav");
}

static int byPath(const void* a, const void* b) {
    return strcmp(static_cast<const SampleItem*>(a)->path, static_cast<const SampleItem*>(b)->path);   // folder, then name
}

static constexpr const char* kTagsFile = "TAGS.TXT";
// A folder's TAGS.TXT (SampleLib::applyTags), read a piece at a time: a card's folder of a few hundred files has a few kilobytes of it.
static constexpr size_t kTagsBuf = 1024;   // the end of the paths: SDRAM gives nothing back, and a card put back is read when the samples have the rest
static void readTags(SampleLib& lib, int first, const char* dirPath, char* buf) {
    if (first >= lib.count) return;
    char path[kFolderPath + sizeof("/TAGS.TXT")];
    strcpy(path, dirPath);
    strncat(path, "/", sizeof(path) - strlen(path) - 1);
    strncat(path, kTagsFile, sizeof(path) - strlen(path) - 1);
    if (f_open(&gFile, path, FA_READ) != FR_OK) return;   // (nothing else is open while the card is indexed)
    size_t have = 0;
    for (;;) {
        UINT got = 0;
        if (f_read(&gFile, buf + have, (UINT)(kTagsBuf - have), &got) != FR_OK) break;
        have += got;
        const bool last = got == 0 || have < kTagsBuf;
        size_t used = 0;
        lib.applyTags(first, lib.count, buf, have, last ? nullptr : &used);
        if (last) break;
        if (used == 0) used = have;   // a line longer than the buffer: passed over
        memmove(buf, buf + used, have - used);
        have -= used;
    }
    f_close(&gFile);
}

static constexpr const char* kShippedSamples = "FOLLY/SAMPLES/";

int Card::indexSamples(SampleLib& lib) {
    if (!paths_) { paths_ = new char[kPathPool]; pathsCap_ = kPathPool - kTagsBuf; }   // (with no card too: one put in later takes the takes)
    pathsUsed_ = 0;
    samplesIgnored_ = foldersIgnored_ = 0;
    firstCardSample_ = lib.sortedEnd = lib.count;   // (with no card too: a load empties the memory of the samples from here on, and the built-in drums have no file to come back from)
    if (!mounted()) return 0;
    const int cats = lib.catCount;
    readFolders(lib, kShippedSamples, false);
    readFolders(lib, "Sample/", false);
    lib.sortCategories(cats);
    // sorted by folder and name, so the numbers a project stores mean the same samples while the card is the same
    qsort(&lib.items[firstCardSample_], (size_t)(lib.count - firstCardSample_), sizeof(SampleItem), byPath);
    lib.sortedEnd = lib.count;
    return lib.count - firstCardSample_;
}

int Card::indexNew(SampleLib& lib) {
    if (!mounted() || !paths_) return 0;
    if (lib.count == firstCardSample_) return indexSamples(lib);   // the first card since power-on
    const int had = lib.count;
    samplesIgnored_ = foldersIgnored_ = 0;
    readFolders(lib, "Sample/", true);
    return lib.count - had;
}

// Every WAV in the folder `from` and those inside it goes to the end of the list. `again`: but for those that are in it.
void Card::readFolders(SampleLib& lib, const char* from, bool again) {
    static DIR dir;
    static FILINFO fi;
    static char at[kFolderPath];
    int folders = 0;
    if (!again) shippedPaths_ = pathsUsed_;   // (at the second folder: all that the first one took)
    const int shippedEnd = again ? firstCardSample_ : lib.count;
    // The folders still to read wait in the free end of the paths, first come first read: a folder in a folder needs no second open one
    // (FF_FS_LOCK), and may lie as deep as a path goes. `next` is the end of the next one's name, `last` the start of the last one's.
    char *next = paths_ + pathsCap_, *last = next;
    *--last = 0;   // `from` itself
    while (next > last) {
        char* folder = next - 1;
        while (folder > last && folder[-1]) --folder;
        next = folder;
        strcpy(at, from);
        strcat(at, folder);
        const char* const name = strrchr(at, '/') + 1;   // the folder's own
        const size_t folderLen = strlen(folder), inFolder = folderLen ? folderLen + 1 : 0;
        if (++folders > kMaxFolders || lib.count >= kMaxSamples || f_opendir(&dir, at) != FR_OK) { foldersIgnored_ += folderLen != 0; continue; }
        // a file of ours that is here too is an older release's copy: ours stays, and the copy takes no place from the player's
        const auto ofFolder = [&](int i) { return !strncmp(lib.items[i].path, folder, folderLen) && lib.items[i].path[folderLen] == '/'; };
        int ours = firstCardSample_, oursEnd;
        while (ours < shippedEnd && !ofFolder(ours)) ++ours;
        for (oursEnd = ours; oursEnd < shippedEnd && ofFolder(oursEnd); ) ++oursEnd;
        const bool rec = !strcasecmp(folder, "REC");   // (a take is REC/ in the list whatever the card calls the folder)
        int cat = -1;   // (a folder with no WAV of its own takes no place in the list)
        const int first = lib.count;
        bool tags = false;   // (most of the player's folders have none, and to look for one is to read the whole folder again)
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
            const size_t need = inFolder + strlen(fi.fname) + 1;
            const bool fits = need <= kSamplePath && paths_ + pathsUsed_ + need <= last;
            const auto put = [&](char* to) {
                memcpy(to, folder, folderLen);
                if (inFolder) to[folderLen] = '/';
                strcpy(to + inFolder, fi.fname);
            };
            if (fi.fattrib & AM_DIR) {
                if (computers(fi)) continue;
                if (!fits) { ++foldersIgnored_; continue; }
                put(last -= need);
                continue;
            }
            tags = tags || !strcasecmp(fi.fname, kTagsFile);
            if (!isWav(fi)) continue;
            if (!fits) { ++samplesIgnored_; continue; }
            char* path = paths_ + pathsUsed_;
            put(path);
            int k = ours;
            while (k < oursEnd && strcmp(lib.items[k].path, path)) ++k;
            if (k < oursEnd || (again && (rec ? lib.find(path) : lib.whole(path)) >= 0)) continue;
            if (lib.count >= kMaxSamples) { ++samplesIgnored_; continue; }
            pathsUsed_ += need;
            if (cat < 0) cat = lib.addCategory(!folderLen ? "NO FOLDER" : !rec && !strcasecmp(name, "REC") ? "REC IN PACK" : name);
            SampleItem& it = lib.items[lib.count];
            memset(&it, 0, sizeof(it));
            SampleLib::nameOf(fi.fname, it.name);
            it.cat = (uint8_t)cat;
            it.path = path;
            ++lib.count;
        }
        f_closedir(&dir);
        const uint8_t role = SampleLib::roleOfFolder(name);   // (a folder's TAGS.TXT says better, file by file)
        for (int i = first; i < lib.count; ++i) lib.items[i].role = role;
        if (tags) readTags(lib, first, at, paths_ + pathsCap_);
    }
}

void Card::allocate() {
    if (cache_) return;
    // after the instrument: what SDRAM has left, less a reserve, less the two audition buffers
    audition_ = new int16_t[2 * kAuditionFrames];
    room_ = new app::SampleCache;
    auditionFrames_ = audition_ ? kAuditionFrames : 0;
    const size_t free = memory::sdramHeapBytesFree();
    const size_t bytes = free > kReserveBytes + 64u * 1024u ? free - kReserveBytes : 64u * 1024u;
    cache_ = new int16_t[bytes / 2];
    cacheFrames_ = cache_ ? bytes / 2 : 0;
}

int16_t* Card::place(size_t& room) {
    int16_t* const out = cache_ + (holeFrames_ ? holeAt_ : cacheUsed_);
    room = holeFrames_ ? holeFrames_ : cacheFrames_ - cacheUsed_;
    holeFrames_ = 0;   // (one try each: a file that will not read leaves a gap for the next hole)
    return out;
}

void Card::placed(const int16_t* at, size_t frames) {
    const size_t end = (size_t)(at - cache_) + frames;
    if (end > cacheUsed_) cacheUsed_ = end;
}

void Card::openPool() { allocate(); }

int16_t* Card::lendPool(size_t& frames) {
    allocate();
    if (!gRead.cut) dropRead();
    frames = cacheFrames_ - cacheUsed_;
    lent_ = true;
    return cache_ + cacheUsed_;
}

namespace { bool fileIs(const char* path, uint32_t size, uint32_t crc); }

static constexpr char kLate[] = "UNSAV00";   // a take that is in memory only
static bool isLateTake(const SampleItem& it) { return !it.path && it.data && !strncmp(it.name, kLate, 5); }
bool Card::writeWav(const char* path, const int16_t* data, uint32_t frames, uint32_t rate) {
    FRESULT r = openWrite(gFile, path, FA_CREATE_NEW | FA_WRITE);
    if (r != FR_OK) { saveError_ = (int)r; return false; }
    const uint32_t bytes = frames * 2;
    uint8_t h[44];
    auto put32 = [&](int o, uint32_t v) { h[o] = (uint8_t)v; h[o + 1] = (uint8_t)(v >> 8); h[o + 2] = (uint8_t)(v >> 16); h[o + 3] = (uint8_t)(v >> 24); };
    auto put16 = [&](int o, uint32_t v) { h[o] = (uint8_t)v; h[o + 1] = (uint8_t)(v >> 8); };
    memcpy(h, "RIFF", 4); put32(4, 36 + bytes); memcpy(h + 8, "WAVEfmt ", 8); put32(16, 16); put16(20, 1); put16(22, 1);
    put32(24, rate); put32(28, rate * 2); put16(32, 2); put16(34, 16); memcpy(h + 36, "data", 4); put32(40, bytes);
    UINT did = 0;
    r = writeAll(gFile, h, sizeof(h), did);
    bool ok = r == FR_OK && did == sizeof(h);
    uint32_t crc = crc32(h, sizeof(h));
    for (uint32_t at = 0; ok && at < bytes;) {   // through the internal buffer (the SD DMA and the D-cache)
        const uint32_t n = bytes - at < sizeof(gBuf) ? bytes - at : (uint32_t)sizeof(gBuf);
        memcpy(gBuf, reinterpret_cast<const uint8_t*>(data) + at, n);
        crc = crc32(gBuf, n, crc);
        r = writeAll(gFile, gBuf, n, did);
        ok = r == FR_OK && did == n;
        at += n;
    }
    const FRESULT closed = f_close(&gFile);
    if (ok && closed != FR_OK) { ok = false; r = closed; }
    if (!ok) { saveError_ = r != FR_OK ? (int)r : 100; f_unlink(path); return false; }   // (100: the card is full)
    if (fileIs(path, sizeof(h) + bytes, crc)) return true;
    saveError_ = 101;   // what came back is not what went in
    f_unlink(path);
    return false;
}

bool Card::writeTake(SampleItem& it) {
    char file[24] = "";
    char path[48] = "";
    saveError_ = -1;   // no card, or one that must not be written: writeProblem() says which
    if (!beginWrite()) return false;
    saveError_ = 0;
    FILINFO fi;
    for (const char* d : {"Sample", "Sample/REC"}) {
        const FRESULT made = f_mkdir(d);
        if (made != FR_OK && made != FR_EXIST) saveError_ = (int)made;
    }
    bool saved = false;
    for (int n = 1; n < 10000 && !saved && !saveError_; ++n) {
        strcpy(file, "REC0000.wav");
        file[3] = (char)('0' + n / 1000);
        file[4] = (char)('0' + n / 100 % 10);
        file[5] = (char)('0' + n / 10 % 10);
        file[6] = (char)('0' + n % 10);
        strcpy(path, "Sample/REC/");
        strcat(path, file);
        const FRESULT st = f_stat(path, &fi);
        if (st == FR_OK) continue;   // taken
        if (st != FR_NO_FILE) { saveError_ = (int)st; break; }
        saved = writeWav(path, it.data, it.length, it.rate);
        break;
    }
    if (!saved) return false;
    const size_t need = strlen("REC/") + strlen(file) + 1;
    if (paths_ && pathsUsed_ + need <= pathsCap_) {
        char* p = paths_ + pathsUsed_;
        strcpy(p, "REC/");
        strcat(p, file);
        pathsUsed_ += need;
        it.path = p;
    }
    memset(it.name, 0, sizeof it.name);
    memcpy(it.name, file, 7);
    return true;
}

int Card::keepRecording(SampleLib& lib, uint32_t frames, uint32_t rate) {
    if (lib.count >= kMaxSamples || !frames) return -1;
    SampleItem& it = lib.items[lib.count];
    memset(&it, 0, sizeof(it));
    it.length = frames;
    it.rate = rate;
    it.data = cache_ + cacheUsed_;
    if (!writeTake(it)) {
        lateTriedAt_ = restarts_;
        // not on the card: in memory, until keepLateTakes or the power goes. Numbered, because a project finds a sample by its name
        static int unsaved = 0;
        unsaved = unsaved % 99 + 1;
        memcpy(it.name, kLate, 7);
        it.name[5] = (char)('0' + unsaved / 10);
        it.name[6] = (char)('0' + unsaved % 10);
    }
    it.cat = (uint8_t)lib.addCategory("REC");
    cacheUsed_ += frames;
    return lib.count++;
}

bool Card::hasLateTakes(const SampleLib& lib, bool anew) const {
    if (anew && lateTriedAt_ == restarts_) return false;
    for (int i = firstCardSample_; i < lib.count; ++i) if (isLateTake(lib.items[i])) return true;
    return false;
}
int Card::keepLateTakes(SampleLib& lib) {
    int left = 0;
    for (int i = firstCardSample_; i < lib.count; ++i)
        if (isLateTake(lib.items[i]) && (left || !writeTake(lib.items[i]))) ++left;   // (after one that fails the rest are not tried)
    if (left) lateTriedAt_ = restarts_;
    return left;
}

void Card::resetCache(SampleLib& lib) {
    dropRead();
    for (int i = firstCardSample_; i < lib.count; ++i) {
        if (lib.items[i].data && i != auditionItem_) lib.items[i].data = nullptr;
        lib.items[i].standIn = 0;
    }
    cacheUsed_ = 0;
    holeFrames_ = 0;
}

namespace {
uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// RIFF/WAVE: finds fmt and data, checks them; leaves the file at the first byte of the audio
bool readWavHeader(FIL& f, WavFormat& w) {
    uint8_t h[40];
    UINT got;
    if (f_read(&f, h, 12, &got) != FR_OK || got != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    bool haveFmt = false;
    for (int guard = 0; guard < 32; ++guard) {
        if (f_read(&f, h, 8, &got) != FR_OK || got != 8) return false;
        const uint32_t size = rd32(h + 4);
        const FSIZE_t next = f_tell(&f) + size + (size & 1);
        if (next > f_size(&f) + 1 && memcmp(h, "data", 4)) return false;
        if (!memcmp(h, "fmt ", 4)) {
            const UINT n = size < sizeof(h) ? size : sizeof(h);
            if (n < 16 || f_read(&f, h, n, &got) != FR_OK || got != n) return false;
            w.format = rd16(h);
            w.channels = rd16(h + 2);
            w.rate = rd32(h + 4);
            w.bits = rd16(h + 14);
            if (w.format == 0xFFFE && n >= 26) w.format = rd16(h + 24);   // WAVE_FORMAT_EXTENSIBLE: the sub-format
            haveFmt = true;
            if (f_lseek(&f, next) != FR_OK) return false;
        } else if (!memcmp(h, "data", 4)) {
            w.dataBytes = size;
            // what the loader can read: PCM 8/16/24/32 or float 32, 1..8 channels, a sane rate
            return haveFmt && w.channels >= 1 && w.channels <= 8 && w.rate >= 4000 && w.rate <= 192000 &&
                   (((w.format == 1) && (w.bits == 8 || w.bits == 16 || w.bits == 24 || w.bits == 32)) || (w.format == 3 && w.bits == 32));
        } else {
            if (f_lseek(&f, next) != FR_OK) return false;
        }
    }
    return false;
}
}  // namespace

bool Card::reading() const { return gRead.item >= 0; }

void Card::dropRead() {
    if (gRead.item < 0) return;
    gRead.item = -1;
    f_close(&gSample);
}

Card::Load Card::beginRead(const SampleLib& lib, int i, int16_t* out, size_t capacity, bool cut) {
    dropRead();
    if (!mounted()) return Load::NoCard;
    char path[300];
    strcpy(path, isShipped(lib.items[i].path) ? kShippedSamples : "Sample/");
    strncat(path, lib.items[i].path, sizeof(path) - strlen(path) - 1);
    if (f_open(&gSample, path, FA_READ) != FR_OK) return mounted() ? Load::Bad : Load::NoCard;
    gRead = SampleRead{};
    WavFormat& w = gRead.w;
    Load result = readWavHeader(gSample, w) ? Load::Ok : Load::Bad;
    uint32_t frames = result == Load::Ok ? w.dataBytes / (w.bits / 8u * w.channels) : 0;
    if (frames > 120u * w.rate) frames = 120u * w.rate;   // at most 120 s of a sample: a long take fits, and more than the pool is no use
    if (result == Load::Ok && frames < 2) result = Load::Bad;
    if (result == Load::Ok && frames > capacity) { if (cut) frames = (uint32_t)capacity; else { refused_ = frames; result = Load::Full; } }
    if (result != Load::Ok) { f_close(&gSample); return result; }
    gRead.item = i;
    gRead.cut = cut;
    gRead.volume = gVolume;
    gRead.out = out;
    gRead.frames = frames;
    return Load::More;
}

Card::Load Card::readMore() {
    const uint32_t from = HAL_GetTick(), t0 = ioNow();
    if (!mounted() || gRead.volume != gVolume) { dropRead(); return Load::NoCard; }   // (the card was started again under it: the next ask reads it from the top)
    const WavFormat& w = gRead.w;
    const uint32_t bytesPerSample = w.bits / 8, frameBytes = bytesPerSample * w.channels;
    const uint32_t perRead = (uint32_t)(sizeof(gBuf) / frameBytes);
    do {
        const uint32_t left = gRead.frames - gRead.done, n = left < perRead ? left : perRead;
        UINT got;
        if (f_read(&gSample, gBuf, n * frameBytes, &got) != FR_OK || got != n * frameBytes) { dropRead(); return mounted() ? Load::Bad : Load::NoCard; }
        for (uint32_t f = 0; f < n; ++f) {
            int32_t sum = 0;
            for (uint32_t c = 0; c < w.channels; ++c) {
                const uint8_t* p = gBuf + f * frameBytes + c * bytesPerSample;
                int32_t v;
                if (w.format == 3) { float x; memcpy(&x, p, 4); x = x > 1 ? 1 : x < -1 ? -1 : x; v = (int32_t)(x * 32767.0f); }
                else if (bytesPerSample == 1) v = ((int32_t)p[0] - 128) << 8;
                else if (bytesPerSample == 2) v = (int16_t)rd16(p);
                else if (bytesPerSample == 3) v = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 16;
                else v = (int32_t)rd32(p) >> 16;
                sum += v;
            }
            gRead.out[gRead.done + f] = (int16_t)(sum / (int32_t)w.channels);
        }
        gRead.done += n;
    } while (gRead.done < gRead.frames && HAL_GetTick() - from < kReadMs);
    const bool whole = gRead.done == gRead.frames;
    ioWav(t0, whole ? gRead.frames : 0, whole);
    if (!whole) return Load::More;
    dropRead();
    return Load::Ok;
}

// the item's audio, published for the audio interrupt: the length and rate first, the pointer last
static void publish(SampleItem& it, const int16_t* data, uint32_t frames, uint32_t rate, bool partial = false) {
    it.data = nullptr;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    it.partial = partial;
    it.length = frames;
    it.rate = rate;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    it.data = data;
    it.standIn = 0;
}

Card::Load Card::ensureLoaded(SampleLib& lib, int i) {
    Load r;
    do r = loadSome(lib, i); while (r == Load::More);
    return r;
}

Card::Load Card::loadSome(SampleLib& lib, int i) {
    if (i < 0 || i >= lib.count) return Load::Bad;
    SampleItem& it = lib.items[i];
    const bool inAudition = audition_ && it.data >= audition_ && it.data < audition_ + 2 * auditionFrames_;
    if (it.data && !inAudition) return Load::Ok;   // built in, or in the cache
    if (!it.path) return Load::Bad;
    if (it.bad) return Load::Bad;
    allocate();
    refused_ = 0;
    if (lent_) return Load::Full;   // (a recording is in the free memory)
    const bool onItsWay = gRead.item == i && !gRead.cut;
    size_t room = 0;
    int16_t* out = nullptr;
    if (!onItsWay) {
        dropRead();      // (what it had read of another sample is a gap again)
        out = place(room);
    }
    if (inAudition && !it.partial) {   // auditioned before: copy it into the cache, the audition buffer is not for keeps
        if (it.length > room) { refused_ = it.length; return Load::Full; }
        memcpy(out, it.data, it.length * sizeof(int16_t));
        placed(out, it.length);
        publish(it, out, it.length, it.rate);
        if (auditionItem_ == i) auditionItem_ = -1;
        return Load::Ok;
    }
    Load r = onItsWay ? Load::More : beginRead(lib, i, out, room, false);
    if (r == Load::More) r = readMore();
    if (r == Load::Bad) it.bad = 1;
    if (r != Load::Ok) return r;
    publish(it, gRead.out, gRead.frames, gRead.w.rate);
    if (auditionItem_ == i) auditionItem_ = -1;   // (it lives in the cache now, and goes when that is emptied)
    placed(gRead.out, gRead.frames);
    return Load::Ok;
}

Card::Load Card::auditionSome(SampleLib& lib, int i) {
    if (i < 0 || i >= lib.count) return Load::Bad;
    SampleItem& it = lib.items[i];
    if (it.data) return Load::Ok;
    if (!it.path || it.bad) return Load::Bad;
    allocate();
    if (!audition_) return Load::Full;
    Load r = Load::More;
    if (gRead.item != i || !gRead.cut) {
        // two buffers, alternating: the one being refilled is never the one a fading audition still reads
        static int half = 0;
        half ^= 1;
        int16_t* buf = audition_ + half * auditionFrames_;
        for (int k = firstCardSample_; k < lib.count; ++k)   // whatever lived in this half is gone now
            if (lib.items[k].data >= buf && lib.items[k].data < buf + auditionFrames_) { lib.items[k].data = nullptr; __atomic_signal_fence(__ATOMIC_SEQ_CST); }
        r = beginRead(lib, i, buf, auditionFrames_, true);
    }
    if (r == Load::More) r = readMore();
    if (r == Load::Bad) it.bad = 1;
    if (r != Load::Ok) return r;
    publish(it, gRead.out, gRead.frames, gRead.w.rate, gRead.frames == auditionFrames_);   // (a sample exactly 3 s long counts as cut: it is read again, harmlessly)
    auditionItem_ = i;
    return Load::Ok;
}

// Which samples a song plays, marked afresh by each of the three that ask. One table for them all: each is done with it before another runs (main loop only).
static SampleSet gPlayed;

// What stays in the cache: the project's samples, and the ones its lanes play until the sample just picked is whole.
static const SampleSet& inUse(const SampleLib& lib, const Project& pj) {
    SampleSet& used = gPlayed;
    samplesUsed(pj, used, lib.count);
    for (int i = 0; i < lib.count; ++i) {
        const int other = lib.items[i].standIn;
        if (used[i] && !lib.items[i].data && other > 0 && other <= lib.count) used[other - 1] = true;
        if (isLateTake(lib.items[i])) used[i] = true;   // (its memory is all there is of it)
    }
    return used;
}

bool Card::canEvict(const SampleLib& lib, const Project& pj) {
    if (lent_) return false;
    const SampleSet& used = inUse(lib, pj);
    size_t kept = 0;
    for (int i = 0; i < lib.count; ++i)
        if (used[i] && lib.items[i].data >= cache_ && lib.items[i].data < cache_ + cacheUsed_) kept += lib.items[i].length;
    return kept < cacheUsed_;
}

bool Card::makeHole(SampleLib& lib, const Project& pj, const int16_t*& lo, const int16_t*& hi) {
    if (lent_ || !room_) return false;
    if (!gRead.cut) dropRead();   // (nothing is on its way into what moves)
    const size_t at = room_->makeHole(lib, cache_, cacheUsed_, cacheFrames_, inUse(lib, pj), refused_);
    if (at == SampleCache::kNone) return false;
    holeAt_ = at;
    holeFrames_ = refused_;
    lo = cache_ + at;
    hi = lo + refused_;
    return true;
}

void Card::liftCache(SampleLib& lib, const Project& pj) {
    if (!gRead.cut) dropRead();
    if (room_) room_->lift(lib, cache_, cacheUsed_, inUse(lib, pj));
}

void Card::packCache(SampleLib& lib) {
    if (!room_) return;
    cacheUsed_ = room_->pack(lib, cache_);
}

void Card::loadProjectSamples(SampleLib& lib, const Project& pj) {
    SampleSet& used = gPlayed;
    samplesUsed(pj, used, lib.count);
    allocate();
    resetCache(lib);
    for (int i = firstCardSample_; i < lib.count; ++i) {
        if (!used[i]) continue;
        const Load r = ensureLoaded(lib, i);
        if (r == Load::Full || r == Load::NoCard) break;   // a bad file is skipped; a full cache or a missing card ends it
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the card's other files: wavetable banks, the preset library, project slots


namespace {
constexpr uint32_t kKeepBytes = 256u * 1024u;   // a full project is about 135 KB; a bigger one waits for the stop
uint8_t* gKeepBytes = nullptr;
// The song as it will be in its file (SAVE, the keep at STOP): the card check's memory, which nothing uses between two checks. Every step and lock of
// every Ground used is 176 KB (tests/storage/test_project_file_v10.cpp), which leaves some 80 KB for the names of its samples. A song past that is not saved.
constexpr uint32_t kSongRoom = kClusterMapBytes;
bool putBytes(FIL& f, const uint8_t* from, uint32_t bytes) {   // through the internal buffer (the SD DMA does not reach SDRAM)
    for (uint32_t at = 0; at < bytes;) {
        const UINT n = bytes - at < sizeof(gBuf) ? (UINT)(bytes - at) : (UINT)sizeof(gBuf);
        memcpy(gBuf, from + at, n);
        if (!writeAll(f, gBuf, n)) return false;
        at += n;
    }
    return true;
}
struct FileSource : ByteSource {
    FIL& f;
    explicit FileSource(FIL& x) : f(x) {}
    bool read(void* d, size_t n) override {
        UINT got;
        return f_read(&f, d, (UINT)n, &got) == FR_OK && got == n;
    }
};
// The same for a file that is read from its start to its end, a few bytes at a time: 4 KB of the card at once through gBuf, which nobody else has
// meanwhile: a song of 97 KB in 38 of the card's transfers, where a sector at a time took 203 (tests/storage/test_card.cpp, testSongRead).
struct SongSource : ByteSource {
    FIL& f;
    UINT at = 0, has = 0;
    explicit SongSource(FIL& x) : f(x) {}
    bool read(void* d, size_t n) override {
        for (uint8_t* to = static_cast<uint8_t*>(d); n;) {
            if (at == has) {
                at = 0;
                if (f_read(&f, gBuf, sizeof(gBuf), &has) != FR_OK) has = 0;
                if (!has) return false;
            }
            const size_t part = n < has - at ? n : has - at;
            memcpy(to, gBuf + at, part);
            to += part;
            at += (UINT)part;
            n -= part;
        }
        return true;
    }
};
constexpr int kLeftSlots = kCardSlots + 1;   // after the slots and the kept work, the songs as they were left (Card::beginLeft)
void slotPath(char* out, int slot, const char* ext) {
    if (slot == kCardSlots) {   // the kept work (Card::keepWork)
        strcpy(out, ownPath("WORK"));
        strcat(out, ext);
        return;
    }
    strcpy(out, ownPath(slot > kCardSlots ? "LEFT" : "PROJ"));   // (LEFTn: that slot's song as it was left, kLeftSlots)
    if (slot > kCardSlots) slot -= kLeftSlots;
    const size_t l = strlen(out);
    size_t at = l;
    if (slot + 1 >= 10) out[at++] = (char)('0' + (slot + 1) / 10);
    out[at++] = (char)('0' + (slot + 1) % 10);
    out[at] = 0;
    strcat(out, ext);
}

// The first `covered` bytes of a file of `size`, against a CRC
bool fileHolds(const char* path, uint32_t size, uint32_t crc, uint32_t covered) {
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    bool ok = f_size(&gFile) == size;
    uint32_t c = 0, done = 0;
    while (ok && done < covered) {
        const UINT want = covered - done < sizeof(gBuf) ? (UINT)(covered - done) : (UINT)sizeof(gBuf);
        UINT got;
        ok = f_read(&gFile, gBuf, want, &got) == FR_OK && got == want;
        if (ok) c = crc32(gBuf, got, c);
        done += want;
    }
    f_close(&gFile);
    return ok && c == crc;
}

// What a write is judged by: the file as it now reads back from the card. A card that takes a write and hands back something else is not written to again.
bool fileIs(const char* path, uint32_t size, uint32_t crc) {
    if (fileHolds(path, size, crc, size)) { gFaultStarts = 0; return true; }
    SD_BlockWrites();
    return false;
}
}  // namespace


namespace {
// The bank pack, read by offset through the bounce buffer (the SD DMA does not reach SDRAM, where the banks go).
struct CardPack : storage::NpkSource {
    bool open = false;
    uint32_t volume = 0, bytes = 0;   // the mount it was opened on, and its size then
    bool openFile() {
        volume = gVolume;
        char path[40];
        open = f_open(&gPack, shipped(path, "PACKS/PRISM/BANKS.NPK"), FA_READ) == FR_OK;
        return open;
    }
    // The card was mounted again since: so is the file opened again. One of another size is another pack, whose banks lie elsewhere.
    bool follow() {
        if (volume == gVolume || !bytes) return open;
        if (openFile() && (uint32_t)f_size(&gPack) != bytes) { f_close(&gPack); open = false; }
        return open;
    }
    uint32_t size() override { return open ? bytes : 0u; }
    bool readAt(uint32_t at, void* dst, uint32_t n) override {
        if (!card.mounted() || !follow() || f_lseek(&gPack, at) != FR_OK) return false;
        uint8_t* d = static_cast<uint8_t*>(dst);
        while (n) {
            const UINT want = (UINT)(n > sizeof(gBuf) ? sizeof(gBuf) : n);
            UINT got;
            if (f_read(&gPack, gBuf, want, &got) != FR_OK || got != want) return false;
            memcpy(d, gBuf, got);
            d += got;
            n -= got;
        }
        return true;
    }
} gPackSource;
}  // namespace

storage::NpkSource* Card::openBanks() {
    if (gPackSource.open) { f_close(&gPack); gPackSource.open = false; }
    if (!mounted()) return nullptr;
    if (!gPackSource.openFile()) return nullptr;
    gPackSource.bytes = (uint32_t)f_size(&gPack);
    return &gPackSource;
}

// ---- exports: Export/<project>/...
namespace {
constexpr uint32_t kWavHeader = 44;
char gExportPath[160];
uint32_t gExportBytes = 0, gExportCrc = 0, gExportSkip = 0;
uint8_t gExportHead[kWavHeader];
bool gExportOpen = false;
}  // namespace

bool Card::exportOpen(const char* folder, const char* name) {
    if (!beginWrite() || gExportOpen) return false;
    saveError_ = 0;
    for (const char* d : {"Export", folder}) {
        const FRESULT made = f_mkdir(d);
        if (made != FR_OK && made != FR_EXIST) { saveError_ = (int)made; return false; }
    }
    const char* dot = strrchr(name, '.');
    const size_t stem = dot ? (size_t)(dot - name) : strlen(name);
    gExportSkip = dot && strcmp(dot, ".wav") == 0 ? kWavHeader : 0;
    for (int n = 1; n < 100; ++n) {
        Str<160> p;
        p.add(folder).ch('/');
        for (size_t i = 0; i < stem; ++i) p.ch(name[i]);
        if (n > 1) p.add(" (").num(n).ch(')');
        if (dot) p.add(dot);
        const FRESULT r = openWrite(gExport, p.c_str(), FA_CREATE_NEW | FA_WRITE);
        if (r == FR_EXIST) continue;
        if (r != FR_OK) { saveError_ = (int)r; return false; }
        strcpy(gExportPath, p.c_str());
        gExportBytes = 0;
        gExportCrc = 0;
        gExportOpen = true;
        return true;
    }
    saveError_ = 102;   // a hundred of them
    return false;
}

const char* Card::exportedTo(bool folder) {
    if (char* slash = folder && gExportPath[0] ? strchr(gExportPath + sizeof("Export/") - 1, '/') : nullptr) *slash = 0;
    return gExportPath;
}

app::Toast Card::exportProblem() const {
    if (saveError_ == 100 || saveError_ == FR_DENIED) return app::Toast::CardFull;   // (a new folder on a full card is refused with DENIED)
    if (saveError_ == 102) return app::Toast::TooManyFiles;                           // (of that name)
    if (saveError_ == FR_NO_PATH || saveError_ == FR_EXIST) return app::Toast::FolderNameTaken;   // (a file on the card has the folder's name)
    return app::Toast::None;
}

int Card::ensureProjectSamples(SampleLib& lib, const Project& pj) {
    SampleSet& used = gPlayed;
    samplesUsed(pj, used, lib.count);
    allocate();
    int missing = 0;
    for (int i = firstCardSample_; i < lib.count; ++i) {
        if (!used[i] || lib.items[i].data) continue;
        if (ensureLoaded(lib, i) != Load::Ok) ++missing;
    }
    return missing;
}

bool Card::exportWrite(const void* data, size_t n) {
    if (!gExportOpen) return false;
    const uint8_t* d = static_cast<const uint8_t*>(data);
    while (n > 0) {   // through the internal buffer (the SD DMA and the D-cache)
        const size_t c = n < sizeof(gBuf) ? n : sizeof(gBuf);
        memcpy(gBuf, d, c);
        const uint32_t past = gExportBytes >= gExportSkip ? 0 : gExportSkip - gExportBytes;
        if (c > past) gExportCrc = crc32(gBuf + past, c - past, gExportCrc);
        UINT did = 0;
        const FRESULT r = writeAll(gExport, gBuf, (UINT)c, did);
        if (r != FR_OK || did != c) { saveError_ = r != FR_OK ? (int)r : 100; return false; }   // (100: the card is full)
        gExportBytes += (uint32_t)c;
        d += c;
        n -= c;
    }
    return true;
}

bool Card::exportRewrite(uint32_t at, const void* data, size_t n) {
    if (!gExportOpen || n > sizeof(gBuf) || (uint64_t)at + n > gExportBytes) return false;
    if (n == kWavHeader) memcpy(gExportHead, data, n);
    memcpy(gBuf, data, n);
    const bool ok = f_lseek(&gExport, at) == FR_OK && writeAll(gExport, gBuf, (UINT)n) && f_lseek(&gExport, gExportBytes) == FR_OK;
    if (!ok) saveError_ = 100;
    return ok;
}

bool Card::exportClose(bool keep) {
    if (!gExportOpen) return false;
    gExportOpen = false;
    const FRESULT closed = f_close(&gExport);
    if (closed != FR_OK && keep) { saveError_ = (int)closed; keep = false; }
    if (!keep) { f_unlink(gExportPath); return false; }
    // it counts once what came back is what went in
    bool ok = f_open(&gFile, gExportPath, FA_READ) == FR_OK;
    uint32_t crc = 0, at = 0;
    ok = ok && f_size(&gFile) == gExportBytes;
    while (ok && at < gExportBytes) {
        UINT got = 0;
        const uint32_t want = gExportBytes - at < sizeof(gBuf) ? gExportBytes - at : (uint32_t)sizeof(gBuf);
        ok = f_read(&gFile, gBuf, want, &got) == FR_OK && got == want;
        if (!ok) break;
        const uint32_t past = at >= gExportSkip ? 0 : gExportSkip - at;
        if (past && memcmp(gBuf, gExportHead + at, past < want ? past : want) != 0) ok = false;
        if (want > past) crc = crc32(gBuf + past, want - past, crc);
        at += want;
    }
    f_close(&gFile);
    if (ok && crc == gExportCrc) { gFaultStarts = 0; return true; }
    saveError_ = 101;   // what came back is not what went in
    f_unlink(gExportPath);
    SD_BlockWrites();
    return false;
}

// ---- the preset library: /FOLLY/PRESETS/*.PRS, the player's own in PRESETS of their folder, and INDEX.PIX (app/PresetFile.h)
namespace {
const char kShippedPresets[] = "FOLLY/PRESETS";
const char kPresets[] = "PRESETS", kIndex[] = "PRESETS/INDEX.PIX";   // (in the player's folder: ownPath)
// A preset is replaced where it lies, and its old bytes wait here until the new ones are read back. Beside the folder, so the folder's fingerprint never sees it.
const char kJournal[] = "PRESET.JNL";
struct PresetJournal {
    char name[kPresetFileMax + 1];
    uint32_t size;                    // the old file's: either version's (a version 1 preset replaced is written as version 2)
    uint8_t body[kPresetMaxBytes];
    uint32_t crc;      // of everything before it
};
// What FatFs dates every file it writes (ffconf.h: there is no clock): the board made this one, not a computer.
bool byTheBoard(const FILINFO& fi) {
    return fi.fdate == ((FF_NORTC_YEAR - 1980) << 9 | FF_NORTC_MON << 5 | FF_NORTC_MDAY) && fi.ftime == 0;   // count-ok: FAT's own date fields
}
struct CardPresets : PresetStorage {
    bool indexOpen_ = false;
    // Which of the library's sounds come from /FOLLY/PRESETS, by the number their file names start with: what list() found last
    uint8_t ours_[(kPresetFactorySlots + 7) / 8] = {};
    static int slotOf(const char* name) {   // presetFactorySlot of that number; 0: none, or not the factory's
        int id = 0;
        for (; *name >= '0' && *name <= '9' && id < 1 << 16; ++name) id = id * 10 + (*name - '0');   // count-ok: an id has 16 bits (a longer number is nobody's)
        return presetFactorySlot(id);
    }
    bool isOurs(int slot) const { return ours_[slot >> 3] >> (slot & 7) & 1; }
    // On a card with /FOLLY, what an older release left in the player's folder is passed over: a file with the number of one in /FOLLY. Unless the board
    // wrote it: older builds let a player save over a library sound, and then that is the one they had.
    enum class Pass : uint8_t { Number, Theirs, Ours };
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        static DIR dir;
        if (!card.mounted()) return false;
        memset(ours_, 0, sizeof ours_);
        for (const Pass pass : {Pass::Number, Pass::Theirs, Pass::Ours}) {
            const bool theirs = pass == Pass::Theirs;
            if (!theirs && !gShipped) continue;
            FRESULT r = f_opendir(&dir, theirs ? ownPath(kPresets) : kShippedPresets);
            if (r == FR_NO_PATH) continue;   // a card that has not been saved to: an empty library, which the first save makes
            if (r != FR_OK) return false;
            FILINFO fi;
            while ((r = f_readdir(&dir, &fi)) == FR_OK && fi.fname[0]) {
                if ((fi.fattrib & AM_DIR) || computers(fi)) continue;
                const int slot = slotOf(fi.fname);
                const uint8_t bit = (uint8_t)(1 << (slot & 7));
                if (pass == Pass::Number) {
                    if (slot) ours_[slot >> 3] |= bit;
                    continue;
                }
                if (theirs && isOurs(slot) && byTheBoard(fi)) ours_[slot >> 3] &= (uint8_t)~bit;
                if (isOurs(slot) != theirs) fn(ctx, fi.fname, (uint32_t)fi.fsize, ((uint32_t)fi.fdate << 16) | fi.ftime);
            }
            f_closedir(&dir);
            if (r != FR_OK) return false;   // a read error is not the end of the folder
        }
        return true;
    }
    bool readFile(const char* name, uint8_t* buf, size_t cap, size_t& n) override {
        char path[64];
        pathOf(path, name);
        n = 0;
        if (!card.mounted() || f_open(&gFile, path, FA_READ) != FR_OK) return false;
        UINT got = 0;
        const bool ok = f_read(&gFile, buf, (UINT)cap, &got) == FR_OK && f_size(&gFile) <= cap;
        f_close(&gFile);
        n = got;
        return ok;
    }
    bool indexSize(size_t& n) override {
        FILINFO fi;
        if (!card.mounted() || f_stat(ownPath(kIndex), &fi) != FR_OK) return false;
        n = (size_t)fi.fsize;
        return true;
    }
    bool readIndex(size_t offset, uint8_t* buf, size_t len) override {
        if (!card.mounted()) return false;
        if (offset == 0) {   // one open for all of it, as for a write
            if (f_open(&gFile, ownPath(kIndex), FA_READ) != FR_OK) return false;
            indexOpen_ = true;
        }
        UINT got = 0;
        return indexOpen_ && f_tell(&gFile) == offset && f_read(&gFile, buf, (UINT)len, &got) == FR_OK && got == len;
    }
    void pathOf(char* path, const char* name) const {
        strcpy(path, isOurs(slotOf(name)) ? kShippedPresets : ownPath(kPresets));
        strcat(path, "/");
        strncat(path, name, kPresetFileMax);
    }
    bool fileExists(const char* name) override {
        char path[64];
        pathOf(path, name);
        FILINFO fi;
        return card.mounted() && f_stat(path, &fi) == FR_OK && fi.fsize != 0;   // (an empty one is what a cut new file leaves: see writeFile)
    }
    // A new file is made under its name, and removed if it cannot be read back. A replace goes through the journal: the old bytes first, read back, then the new
    // ones over them. A power cut leaves one of the two whole: finishPresetReplace() sorts it out at the next start.
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override {
        char path[64];
        pathOf(path, name);
        if (!card.beginWrite()) return false;
        FILINFO fi;
        FRESULT st = f_stat(path, &fi);
        if (st != FR_OK && st != FR_NO_FILE && st != FR_NO_PATH) return false;
        if (st == FR_OK && fi.fsize == 0) {   // a new file a power cut stopped before its first byte: it holds nothing, and the save is being tried again
            if (f_unlink(path) != FR_OK) return false;
            st = FR_NO_FILE;
        }
        const uint32_t crc = crc32(buf, n);
        if (st != FR_OK) {
            if (openWrite(gFile, path, FA_CREATE_NEW | FA_WRITE) != FR_OK) return false;
            bool ok = writeAll(gFile, buf, (UINT)n);
            ok = (f_close(&gFile) == FR_OK) && ok && fileIs(path, (uint32_t)n, crc);
            if (!ok) f_unlink(path);
            return ok;
        }
        if (n > (size_t)kPresetMaxBytes || fi.fsize > (FSIZE_t)kPresetMaxBytes) return false;
        static PresetJournal j;
        memset(&j, 0, sizeof(j));
        strncpy(j.name, name, kPresetFileMax);
        j.size = (uint32_t)fi.fsize;
        UINT got = 0;
        if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
        const bool have = f_read(&gFile, j.body, (UINT)j.size, &got) == FR_OK && got == j.size;
        f_close(&gFile);
        if (!have) return false;
        j.crc = crc32(&j, offsetof(PresetJournal, crc));
        if (openWrite(gFile, ownPath(kJournal), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
        bool ok = writeAll(gFile, &j, sizeof(j));
        ok = (f_close(&gFile) == FR_OK) && ok && fileIs(ownPath(kJournal), sizeof(j), crc32(&j, sizeof(j)));
        if (!ok) {
            f_unlink(ownPath(kJournal));   // nothing has been replaced, and the next start has nothing to finish
            return false;
        }
        if (openWrite(gFile, path, FA_OPEN_EXISTING | FA_WRITE) != FR_OK) return false;
        ok = writeAll(gFile, buf, (UINT)n) && f_truncate(&gFile) == FR_OK;   // (a shorter file than the old one ends here)
        ok = (f_close(&gFile) == FR_OK) && ok && fileIs(path, (uint32_t)n, crc);
        if (ok) return f_unlink(ownPath(kJournal)) == FR_OK;
        return false;   // the journal stays: the next start puts the old preset back
    }
    bool removeFile(const char* name) override {
        char path[64];
        pathOf(path, name);
        return card.beginWrite() && f_unlink(path) == FR_OK;
    }
    bool writeIndex(size_t offset, const uint8_t* buf, size_t len) override {
        if (!card.writesCleared()) return false;   // a start leaves the card as it is, and the index is rebuilt in memory: it goes along with a save, or by Card::keepIndex
        if (offset == 0) {                         // one open for all of it: each one searches the folder, and a full folder is 200 sectors
            if (openWrite(gFile, ownPath(kIndex), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
            indexOpen_ = true;
        }
        return indexOpen_ && writeAll(gFile, buf, (UINT)len);
    }
    bool endIndex() override {
        if (!indexOpen_) return false;
        indexOpen_ = false;
        return f_close(&gFile) == FR_OK;
    }
} gPresets;
}  // namespace

app::PresetStorage& Card::presets() { return gPresets; }

bool Card::keepIndex() {
    if (indexTried_ || !(looked_ || checked_) || !app::presetsIndexWanted()) return false;
    indexTried_ = true;
    if (!mounted() || readOnly_ || gFault != storage::CardFault::None) return false;   // (a card with a fault is not started again for this)
    // the last room on a card is for songs: both files of the kept work, and the index itself
    constexpr uint64_t kRoom = 2 * kKeepBytes + kPresetIndexHeader + kPresetCap * kPresetIndexEntry;
    if (beginWrite() && (uint64_t)SDFatFS.free_clst * SDFatFS.csize * kSectorBytes >= kRoom) app::presetsWriteIndex();
    gWhy = app::Toast::None;   // (nobody asked for it)
    return true;
}

// A preset replace that did not get to the end. The journal says what the file was; whichever of the two is whole stays. With settleHome, all that a start writes.
void Card::finishPresetReplace() {
    FILINFO fi;
    if (f_stat(ownPath(kJournal), &fi) != FR_OK) return;
    static PresetJournal j;
    UINT got = 0;
    bool whole = fi.fsize == sizeof(j) && f_open(&gFile, ownPath(kJournal), FA_READ) == FR_OK;
    if (whole) {
        whole = f_read(&gFile, &j, sizeof(j), &got) == FR_OK && got == sizeof(j) && j.crc == crc32(&j, offsetof(PresetJournal, crc)) &&
                app::presetSizeOk(j.size);
        f_close(&gFile);
    }
    if (!beginWrite()) return;
    if (whole) {
        j.name[kPresetFileMax] = 0;
        char path[64];
        strcpy(path, ownPath(kPresets));   // (nothing is ever saved into /FOLLY)
        strcat(path, "/");
        strcat(path, j.name);
        static uint8_t now[kPresetMaxBytes + 1];
        static PresetRecord r;
        bool newOk = f_open(&gFile, path, FA_READ) == FR_OK;
        if (newOk) {
            newOk = f_read(&gFile, now, sizeof(now), &got) == FR_OK && got <= (UINT)kPresetMaxBytes;
            f_close(&gFile);
        }
        if (!newOk || parsePresetFile(now, got, r) != PresetParse::Ok) {
            if (openWrite(gFile, path, FA_OPEN_ALWAYS | FA_WRITE) != FR_OK) return;
            const bool wrote = writeAll(gFile, j.body, (UINT)j.size) && f_truncate(&gFile) == FR_OK;
            if (f_close(&gFile) != FR_OK || !wrote || !fileIs(path, j.size, crc32(j.body, j.size))) return;
        }
    }
    f_unlink(ownPath(kJournal));
}

// A backdrop's file name: bdNNNNN.nbd, NNNNN its world's unit id. 0 if the name is not one.
constexpr int kIdDigits = 5;   // a 16-bit unit id, in decimal
static core::UnitId backdropId(const char* f) {
    if (strlen(f) != 11 || (f[0] | 32) != 'b' || (f[1] | 32) != 'd' || f[7] != '.' || (f[8] | 32) != 'n' || (f[9] | 32) != 'b' || (f[10] | 32) != 'd') return core::kNoUnit;
    uint32_t id = 0;
    for (int i = 2; i < 2 + kIdDigits; ++i) {
        if (f[i] < '0' || f[i] > '9') return core::kNoUnit;
        id = id * 10 + (uint32_t)(f[i] - '0');
    }
    return id > 0xFFFF ? core::kNoUnit : (core::UnitId)id;
}

namespace {
constexpr char kShippedKits[] = "FOLLY/KITS/";
constexpr int kKitNameMax = 40;   // longest file name a kit may have (FAT's are longer; such a file is skipped)
bool kitFile(const FILINFO& fi) {
    const size_t n = strlen(fi.fname);
    if ((fi.fattrib & AM_DIR) || computers(fi) || n < 5 || n >= (size_t)kKitNameMax) return false;
    const char* e = fi.fname + n - 4;
    return e[0] == '.' && (e[1] | 0x20) == 'k' && (e[2] | 0x20) == 'i' && (e[3] | 0x20) == 't';
}
// A kept kit's file is its name and .KIT (saveKit), and that is how the bank's entry finds its file again
constexpr char kKit[] = ".KIT", kFreshKit[] = ".NEW";
void kitPath(char* path, const char* name, const char* ext = kKit) {
    strcpy(path, ownPath("KITS/"));
    strncat(path, name, sizeof(app::Kit::name) - 1);
    strcat(path, ext);
}
bool kitWhole(const char* path) {   // as its header has it
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    FileSource src(gFile);
    app::ProjectHeader h;
    bool ok = readHeader(src, h) && f_size(&gFile) == h.size;
    uint32_t crc = 0;
    for (UINT got = 1; ok && got; crc = crc32(gBuf, got, crc)) ok = f_read(&gFile, gBuf, sizeof(gBuf), &got) == FR_OK;
    f_close(&gFile);
    return ok && crc == h.crc;
}
bool kitNamed(const char* file, const char* name) {   // FAT keeps the case it was given and finds any
    const size_t n = strnlen(name, sizeof(app::Kit::name));
    if (strlen(file) != n + 4) return false;
    for (size_t i = 0; i < n; ++i)
        if ((file[i] ^ name[i]) & ~((file[i] | 0x20) >= 'a' && (file[i] | 0x20) <= 'z' ? 0x20 : 0)) return false;
    return true;
}
}  // namespace

namespace {
// The kits to read, by name: beginKits lists them, readKit takes the next one
struct KitFile { char name[kKitNameMax]; bool ours, board; };   // ours: from /FOLLY
struct { KitFile* files = nullptr; int n = 0, at = 0, skipped = 0; } gKitRead;   // files: SDRAM, taken at the first beginKits, which is at start-up (3 KB; the internal RAM has better uses)
}  // namespace

void Card::beginKits(app::KitBank& bank) {
    bank.clear();
    gKitRead.n = gKitRead.at = gKitRead.skipped = 0;
    if (!mounted()) return;
    // the names first, sorted, keeping the first cap::kKitBank: which ones load never depends on the directory's order
    static DIR dir;
    if (!gKitRead.files) gKitRead.files = new KitFile[cap::kKitBank];
    KitFile* const names = gKitRead.files;
    int& n = gKitRead.n;
    FILINFO fi;
    for (const bool ours : {true, false}) {
        if (f_opendir(&dir, ours ? kShippedKits : ownPath("KITS/")) != FR_OK) continue;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
            if (!kitFile(fi)) continue;
            int at = 0;
            while (at < n && strcmp(names[at].name, fi.fname) < 0) ++at;
            if (at < n && !strcmp(names[at].name, fi.fname)) continue;   // (an older release's copy of the same kit)
            if (at == cap::kKitBank) { ++gKitRead.skipped; continue; }
            if (n == cap::kKitBank) { --n; ++gKitRead.skipped; }
            memmove(&names[at + 1], &names[at], (size_t)(n - at) * sizeof names[0]);
            strcpy(names[at].name, fi.fname);
            names[at].ours = ours;
            names[at].board = !ours && byTheBoard(fi);
            ++n;
        }
        f_closedir(&dir);
    }
}

bool Card::readKit(app::KitBank& bank, app::Project& scratch, const app::SampleLib& lib) {
    if (gKitRead.at >= gKitRead.n) return false;
    if (!mounted()) return true;   // (it may be back: what is left waits for it)
    const KitFile& file = gKitRead.files[gKitRead.at++];
    char path[sizeof("MY FOLLY/KITS/") + kKitNameMax];
    strcpy(path, file.ours ? kShippedKits : ownPath("KITS/"));
    strcat(path, file.name);
    app::Kit* kit = bank.next();
    const auto read = [&] {
        if (!kit || f_open(&gFile, path, FA_READ) != FR_OK) return false;
        SongSource src(gFile);
        const bool whole = app::readKit(src, scratch, *kit, &lib);
        f_close(&gFile);
        return whole;
    };
    bool ok = read();
    if (!ok && file.board) {   // (the power went as it was kept: saveKit)
        strcpy(path + strlen(path) - strlen(kKit), kFreshKit);
        ok = read();
    }
    // the player's own to replace or delete: the board wrote it, under the kit's name (saveKit), so the name finds the file again
    if (ok) bank.add(file.board && kitNamed(file.name, kit->name));
    else ++gKitRead.skipped;
    return gKitRead.at < gKitRead.n;
}

int Card::kitsSkipped() const { return gKitRead.skipped; }

// The new kit whole in <name>.NEW first, then over the old one where it lies: never a rename (docs/STORAGE.md). So one of the two is whole at any moment, and
// readKit takes the .NEW when the kit itself does not read. One a power cut left whole may be all there is of the kit: it stays until the kit is.
bool Card::saveKit(const app::Kit& kit, const app::SampleLib& lib) {
    if (!kit.name[0] || !gCheckMap || !beginWrite()) return false;
    const uint32_t bytes = app::encodeKit(kit, gCheckMap, kSongRoom, &lib);
    if (!bytes) return false;
    f_mkdir(ownPath("KITS"));
    char path[sizeof("MY FOLLY/KITS/") + kKitNameMax], fresh[sizeof(path)];
    kitPath(path, kit.name);
    kitPath(fresh, kit.name, kFreshKit);
    const uint32_t crc = crc32(gCheckMap, bytes);
    const auto put = [&](const char* to) {
        if (openWrite(gFile, to, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
        const bool ok = putBytes(gFile, gCheckMap, bytes);
        return f_close(&gFile) == FR_OK && ok && fileIs(to, bytes, crc);
    };
    if (!kitWhole(fresh) && !put(fresh)) { f_unlink(fresh); return false; }
    if (!put(path)) return false;
    f_unlink(fresh);
    return true;
}

bool Card::deleteKit(const char* name) {
    if (!name[0] || !beginWrite()) return false;
    char path[sizeof("MY FOLLY/KITS/") + kKitNameMax];
    for (const char* ext : {kFreshKit, kKit}) {
        kitPath(path, name, ext);
        const FRESULT r = f_unlink(path);
        if (r != FR_OK && r != FR_NO_FILE) return false;
    }
    return true;
}

int Card::loadKitAlts(app::KitAlts& alts, int* skipped) {
    if (skipped) *skipped = 0;
    alts.parse("", 0);
    char path[24];
    if (!mounted() || f_open(&gFile, shipped(path, "KITS/ALTS.TXT"), FA_READ) != FR_OK) return 0;
    constexpr UINT kMax = 8192;   // (the factory's is about 2 KB)
    const UINT size = f_size(&gFile) < kMax ? (UINT)f_size(&gFile) : kMax;
    char* text = new char[size + 1];   // (SDRAM gives nothing back: read once, before the samples take the rest)
    UINT got = 0;
    const bool ok = f_read(&gFile, text, size, &got) == FR_OK;
    f_close(&gFile);
    const int n = ok ? alts.parse(text, got, skipped) : 0;
    delete[] text;
    return n;
}

namespace {
constexpr int kPhrasePathMax = 96;   // "FOLLY/PHRASES/<file>", "PHRASES/<folder>/<file>": a longer path is skipped
enum PhraseFileKind { PF_NONE, PF_MIDI, PF_NATIVE };
PhraseFileKind phraseFile(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot) return PF_NONE;
    char e[6] = {};
    for (int i = 0; i < 5 && dot[1 + i]; ++i) e[i] = (char)(dot[1 + i] & ~0x20);   // count-ok: an extension's few letters
    return !strcmp(e, "MID") || !strcmp(e, "MIDI") ? PF_MIDI : !strcmp(e, "PHR") ? PF_NATIVE : PF_NONE;
}
int byText(const void* a, const void* b) { return strcmp(static_cast<const char*>(a), static_cast<const char*>(b)); }

// What reading /PHRASES needs (~31 KB), taken at start-up and kept: it runs at every project load and SDRAM is a bump heap, so taking
// it each time ran the board out of memory at the 12th load
struct PhraseRead {
    char paths[cap::kPhraseBank][kPhrasePathMax];
    uint8_t file[cap::kPhraseFileBytes];
    app::Phrase got[app::kMidiPhrasesMax];
};
PhraseRead* gPhraseRead = nullptr;

// Where the reading of those files is, and what of the bank another key changes: what came from the first .MID file on
struct PhraseJob {
    struct Place { int file = 0, bank = 0, skipped = 0; uint16_t id = app::kCardPhraseId0; } at, midi;   // the next file, and what was there before it
    bool hasMidi = false;    // `midi` has been passed
    bool listed = false;
    int files = 0, listSkipped = 0, first = 0;   // first: what the bank held before the card's
    int key = 0, scale = 0;
    uint32_t volume = 0;
} gPhraseJob;

// The paths, sorted: a card's phrases get the same ids at every start
void listPhrases() {
    PhraseJob& job = gPhraseJob;
    char (*paths)[kPhrasePathMax] = gPhraseRead->paths;
    int n = 0, skip = 0;
    static DIR dir, sub;
    FILINFO fi;
    for (const char* from : {"FOLLY/PHRASES/", "PHRASES/"}) {
        if (f_opendir(&dir, from) != FR_OK) continue;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
            char at[kPhrasePathMax];
            if (computers(fi)) continue;
            if (strlen(fi.fname) + strlen(from) + 1 >= sizeof at) { ++skip; continue; }
            strcpy(at, from);
            strcat(at, fi.fname);
            if (!(fi.fattrib & AM_DIR)) {
                if (!phraseFile(fi.fname)) continue;
                if (n < cap::kPhraseBank) strcpy(paths[n++], at); else ++skip;
                continue;
            }
            if (gShipped && !strcasecmp(at, "PHRASES/FACTORY")) continue;   // an older release's
            if (f_opendir(&sub, at) != FR_OK) continue;
            FILINFO fj;
            while (f_readdir(&sub, &fj) == FR_OK && fj.fname[0]) {
                if ((fj.fattrib & AM_DIR) || computers(fj) || !phraseFile(fj.fname)) continue;
                if (n == cap::kPhraseBank || strlen(at) + 1 + strlen(fj.fname) >= (size_t)kPhrasePathMax) { ++skip; continue; }
                strcpy(paths[n], at);
                strcat(paths[n], "/");
                strcat(paths[n++], fj.fname);
            }
            f_closedir(&sub);
        }
        f_closedir(&dir);
    }
    qsort(paths, (size_t)n, sizeof paths[0], byText);
    job.files = n;
    job.listSkipped = skip;
}
}  // namespace

void Card::allocateOnce() {
    if (gCheckMap) return;
    gCheckMap = new uint8_t[kClusterMapBytes];
    gCheckFolders = new uint32_t[storage::kCardCheckFolders];
    gPhraseRead = new PhraseRead;
    gKeepBytes = new uint8_t[kKeepBytes];
}

void Card::beginPhrases(app::PhraseBank& bank) {
    gPhraseJob = PhraseJob{};
    gPhraseJob.first = gPhraseJob.at.bank = bank.count();
}
void Card::phrasesFor(app::PhraseBank& bank, int key, int scale) {
    PhraseJob& job = gPhraseJob;
    const bool other = key != job.key || scale != job.scale;
    job.key = key;
    job.scale = scale;
    if (mounted() && (!job.listed || job.volume != gVolume)) {   // (a card that comes back is another volume)
        job.at = {0, job.first};
        job.hasMidi = false;
        job.listed = true;
        job.volume = gVolume;
        listPhrases();
    } else if (other && job.hasMidi) {
        job.at = job.midi;
    }
    bank.cut(job.at.bank);
}
bool Card::phrasesLeft() { return gPhraseJob.at.file < gPhraseJob.files && gPhraseJob.volume == gVolume && mounted(); }
int Card::phrasesSkipped() const { return gPhraseJob.listSkipped + gPhraseJob.at.skipped; }

void Card::readPhrases(app::PhraseBank& bank, app::Project& scratch, const app::SampleLib& lib) {
    if (!phrasesLeft()) return;
    PhraseJob& job = gPhraseJob;
    const char* path = gPhraseRead->paths[job.at.file];
    const char* name = strrchr(path, '/') + 1;
    const bool midi = phraseFile(name) == PF_MIDI;
    if (midi && !job.hasMidi) {
        job.hasMidi = true;
        job.midi = job.at;
    }
    ++job.at.file;
    int made = 0;
    const auto add = [&](const app::Phrase& ph, const app::PhraseChords* chords) { if (!bank.add(ph, chords)) ++job.at.skipped; };
    const auto read = [&] {
        if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
        if (!midi) {
            SongSource src(gFile);
            const bool ok = app::readProject(src, scratch, scratch, &lib);
            f_close(&gFile);
            if (!ok) return false;
            for (app::Phrase& ph : scratch.phrases) {   // each keeps its id (the factory's card files) unless the bank holds it
                if (!ph.id) continue;
                if (bank.find(ph.id) >= 0) ph.id = (uint16_t)(job.at.id + made++);
                add(ph, nullptr);
            }
            return true;
        }
        uint8_t* buf = gPhraseRead->file;
        app::Phrase* got = gPhraseRead->got;
        UINT len = 0;
        const bool whole = f_size(&gFile) <= (FSIZE_t)cap::kPhraseFileBytes && f_read(&gFile, buf, cap::kPhraseFileBytes, &len) == FR_OK;
        f_close(&gFile);
        char folder[kPhrasePathMax] = {};
        const char* const in = strstr(path, "PHRASES/") + strlen("PHRASES/");
        if (const char* slash = strchr(in, '/')) memcpy(folder, in, (size_t)(slash - in));
        char stem[app::kPhraseName] = {};
        for (int c = 0; c < app::kPhraseName - 1 && name[c] && name[c] != '.'; ++c) stem[c] = name[c];
        app::MidiPhraseOpts o;
        o.kind = (app::Role)SampleLib::roleOfFolder(folder);
        o.key = job.key;
        o.scale = job.scale;
        o.id = job.at.id;
        o.name = stem;
        app::PhraseChords chords{};
        made = whole ? app::midiPhrases(buf, len, o, got, &chords) : 0;
        for (int k = 0; k < made; ++k) add(got[k], &chords);
        return made > 0;
    };
    if (!read()) ++job.at.skipped;
    job.at.id = (uint16_t)(job.at.id + made);
    job.at.bank = bank.count();
}

namespace {
// One NBD1 file read whole into SDRAM and parsed into `bd`. SDRAM is a bump heap (nothing is given back), so memory is taken only for a file whose
// first chunk says a backdrop of exactly its size, and the block of one that still fails is kept in `spare`, with
// the room it was made with, for the next that fits: at most one is lost, or one each time a file is larger than it
bool readNbd(const char* path, bool figures, gfx::Backdrop& bd, uint8_t*& spare, size_t& spareBytes) {
    const bool opened = f_open(&gFile, path, FA_READ) == FR_OK;
    bool ok = opened;
    const size_t bytes = ok ? (size_t)f_size(&gFile) : 0;
    UINT first = (UINT)(bytes > sizeof(gBuf) ? sizeof(gBuf) : bytes), got = 0;
    ok = ok && bytes >= gfx::kBackdropHeader && bytes <= gfx::kBackdropFileMax && f_read(&gFile, gBuf, first, &got) == FR_OK && got == first;
    if (ok) {
        const int art = gBuf[4], left = gBuf[6] | gBuf[7] << 8, w = gBuf[8] | gBuf[9] << 8, h = gBuf[10] | gBuf[11] << 8;
        ok = memcmp(gBuf, "NBD1", 4) == 0 && art && w * art == gfx::kWidth && h * art == gfx::kHeight && left < (figures ? h : 1) && bytes == gfx::kBackdropHeader + (size_t)w * (size_t)(h - left) / 2;
    }
    uint8_t* block = nullptr;
    size_t room = bytes;
    if (ok) {
        if (spare && spareBytes >= bytes) { block = spare; room = spareBytes; spare = nullptr; }
        else block = new uint8_t[bytes];   // kept until the board restarts
        memcpy(block, gBuf, first);
    }
    for (size_t at = first; ok && at < bytes;) {   // through the internal buffer (the SD DMA and the D-cache)
        const UINT want = (UINT)(bytes - at > sizeof(gBuf) ? sizeof(gBuf) : bytes - at);
        ok = f_read(&gFile, gBuf, want, &got) == FR_OK && got == want;
        if (ok) memcpy(block + at, gBuf, got);
        at += want;
    }
    if (opened) f_close(&gFile);
    if (ok && gfx::Backdrop::parse(block, bytes, bd)) return true;
    if (block && (!spare || room > spareBytes)) {   // the larger block is the one worth keeping
        delete[] spare;   // (a no-op on the board's SDRAM)
        spare = block;
        spareBytes = room;
    } else {
        delete[] block;
    }
    return false;
}
}  // namespace

int Card::loadBackdrops(gfx::BackdropShelf& shelf) {
    shelf = gfx::BackdropShelf{};
    if (!mounted()) return 0;
    // the ids first, then the files in ascending id order: which ones load never depends on the directory's order
    static DIR dir;
    char path[24];
    if (f_opendir(&dir, shipped(path, "BD")) != FR_OK) return 0;
    core::UnitId ids[cap::kBackdrops];
    int n = 0;
    FILINFO fi;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        const core::UnitId id = (fi.fattrib & AM_DIR) ? core::kNoUnit : backdropId(fi.fname);
        if (id == core::kNoUnit) continue;
        int at = 0;   // keep the lowest kBackdrops ids, sorted; the rest are counted as skipped
        while (at < n && ids[at] < id) ++at;
        if (at < n && ids[at] == id) continue;   // (one name, twice: cannot happen on FAT)
        if (at == cap::kBackdrops) { ++shelf.skipped; continue; }
        if (n == cap::kBackdrops) { --n; ++shelf.skipped; }
        memmove(ids + at + 1, ids + at, (size_t)(n - at) * sizeof ids[0]);
        ids[at] = id;
        ++n;
    }
    f_closedir(&dir);
    uint8_t* spare = nullptr;
    size_t spareBytes = 0;
    for (int k = 0; k < n; ++k) {
        char* const end = path + strlen(shipped(path, "BD/bd00000.nbd")) - strlen(".nbd");
        for (int i = 1, v = ids[k]; i <= kIdDigits; ++i, v /= 10) end[-i] = (char)('0' + v % 10);
        if (readNbd(path, ids[k] >= gfx::kCast, shelf.bd[shelf.count], spare, spareBytes)) shelf.world[shelf.count++] = ids[k];
        else ++shelf.skipped;
    }
    delete[] spare;
    return shelf.count;
}

bool Card::loadSplash(gfx::Backdrop& bd) {
    uint8_t* spare = nullptr;
    size_t spareBytes = 0;
    char path[24];
    const bool ok = mounted() && readNbd(shipped(path, "BD/SPLASH.NBD"), false, bd, spare, spareBytes);
    delete[] spare;
    return ok;
}

// ---- project slots: two files taken in turn, PROJn.DBP and PROJn.BAK. A save writes over the older one, reads it back, and only then counts: the
// newest whole file is the project, and the one before it is what a damaged save falls back to. Nothing is renamed: FatFs's rename is two directory writes, and a power
// cut between them leaves two names on one chain. A mark at the end of the file (after what readProject reads) counts the saves; a file without one is from
// before this, and is older than anything with one.
namespace {
struct SlotMark {
    char magic[4];
    uint32_t generation;
    uint32_t projectBytes;
    uint32_t crc;       // of the project bytes
    uint32_t markCrc;   // of the mark so far: the count decides which file is the project, so one bad bit in it must not
};
// The kept work's place, between its project and its mark: one file, so the two never disagree.
struct WorkMark {
    char magic[4];
    int16_t slot, spare;   // (spare: a Starter's place in marks before every Starter had a row)
    uint32_t bits;   // WorkPlace::bits
};
// In the same place of a song as it was left: the save of its slot that it was made from. One made from another is nobody's any more.
struct LeftMark {
    char magic[4];
    uint32_t generation, save;   // SlotFile's
};
static_assert(sizeof(LeftMark) == sizeof(WorkMark), "either one, before the mark");
WorkMark workMark(const WorkPlace& at) {
    return {{'W', 'O', 'R', 'K'}, at.slot, 0, at.bits()};
}
constexpr const char* kSlotExt[2] = {".DBP", ".BAK"};

struct SlotFile {
    bool whole = false;     // it reads as a project, as far as a look at both ends can say
    bool marked = false;
    bool other = false;     // something is in it, and it is not a song of ours
    bool unread = false;    // the card failed on the way: what is said above may be less than there is
    uint32_t generation = 0, projectBytes = 0, crc = 0;
    uint32_t save = 0;      // which save it is: its mark's own CRC, or from before there were marks its size
    LeftMark of = {};       // of a song as it was left
};

// false: the card could not say, which is not the same as no file
bool lookAt(int slot, int which, SlotFile& s) {
    s = SlotFile{};
    char path[32];
    slotPath(path, slot, kSlotExt[which]);
    const FRESULT r = f_open(&gFile, path, FA_READ);
    if (r == FR_NO_FILE || r == FR_NO_PATH) return true;
    if (r != FR_OK) return false;
    FileSource src(gFile);
    ProjectHeader h;
    s.whole = readHeader(src, h);
    s.other = !s.whole && f_size(&gFile) != 0;   // (an empty one is ours: a save cut as it began)
    SlotMark m;
    UINT got = 0;
    const FSIZE_t size = f_size(&gFile);
    s.save = (uint32_t)size;
    if (s.whole && size >= sizeof(m) && f_lseek(&gFile, size - sizeof(m)) == FR_OK && f_read(&gFile, &m, sizeof(m), &got) == FR_OK && got == sizeof(m) &&
        memcmp(m.magic, "DBGN", 4) == 0 && m.projectBytes + sizeof(m) == size && m.markCrc == crc32(&m, offsetof(SlotMark, markCrc))) {
        s.marked = true;
        s.generation = m.generation;
        s.projectBytes = m.projectBytes;
        s.crc = m.crc;
        s.save = m.markCrc;
        if (slot >= kLeftSlots) {
            const uint32_t at = s.projectBytes - (uint32_t)sizeof(s.of);
            if (s.projectBytes <= sizeof(s.of) || f_lseek(&gFile, at) != FR_OK || !src.read(&s.of, sizeof(s.of)) || memcmp(s.of.magic, "LEFT", 4) != 0) s.of = {};
        }
    }
    s.unread = f_error(&gFile) != 0;
    f_close(&gFile);
    return true;
}

// which of the two is the project: 0, 1, or -1 for neither
int newest(const SlotFile f[2]) {
    if (f[0].whole && (!f[1].whole || f[0].generation >= f[1].generation)) return 0;
    return f[1].whole ? 1 : -1;
}

// Both files of a slot. Of a song as it was left, those made from `save` (0: from the save the slot has now, which is looked up). False: the card could not say,
// and with a song found but a file `unread` it could not say whether that is the newest (#2196).
bool lookBoth(int slot, SlotFile f[2], uint32_t save = 0) {   // count-ok: a slot's two files
    const auto unread = [f] { return f[0].unread || f[1].unread; };
    bool ofUnread = false;   // the slot's own save, which says whose a left song is
    if (slot >= kLeftSlots && !save) {
        if (!lookAt(slot - kLeftSlots, 0, f[0]) || !lookAt(slot - kLeftSlots, 1, f[1])) return false;
        const int now = newest(f);
        if (now >= 0) save = f[now].save;
        ofUnread = unread();
    }
    for (int i = 0; i < 2; ++i) {   // count-ok: a slot's two files
        if (!lookAt(slot, i, f[i])) return false;
        if (slot >= kLeftSlots && (!save || f[i].of.save != save)) f[i].whole = false;
    }
    f[0].unread = f[0].unread || ofUnread;
    return newest(f) >= 0 || !unread();
}

// A slot nobody saved to with files in it all the same: another firmware's songs, or a newer Folly's. Beside a whole song of ours such a file is a damaged save.
bool someoneElses(const SlotFile f[2]) { return newest(f) < 0 && (f[0].other || f[1].other); }   // count-ok: a slot's two files

bool songIn(int slot, SlotInfo& out) {
    SlotFile f[2];   // count-ok: a slot's two files
    out.unread = !lookBoth(slot, f);
    if (out.unread) return false;
    const int which = newest(f);
    out.other = someoneElses(f);
    if (which < 0) return false;
    char path[32];
    slotPath(path, slot, kSlotExt[which]);
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    FileSource src(gFile);
    ProjectHeader h;
    const bool ok = readHeader(src, h);
    f_close(&gFile);
    if (ok) headerInfo(h, out);
    out.save = f[which].save;
    return ok;
}
}  // namespace

bool Card::slotInfo(int slot, SlotInfo& out) {
    const bool in = mounted(), readOnly = readOnly_;
    const bool has = in && songIn(slot, out);
    if (mounted() && readOnly_ == readOnly) return has;
    out.unread = true;   // (it is out, or had a fault on the way: an older save beside the newest may be all that was read)
    return false;
}

uint32_t Card::songCrc(const Project& pj, const SampleLib& lib, uint32_t* bytes) {
    const uint32_t n = gCheckMap ? encodeProject(pj, gCheckMap, kSongRoom, &lib) : 0;
    if (bytes) *bytes = n;
    return n ? crc32(gCheckMap, n) : 0;
}
bool Card::slotHas(int slot, const Project& pj, const SampleLib& lib) {
    SlotFile f[2];   // count-ok: a slot's two files
    uint32_t bytes = 0;
    if (!mounted() || !lookBoth(slot, f)) return false;
    const int which = newest(f);
    return which >= 0 && f[which].marked && songCrc(pj, lib, &bytes) == f[which].crc && bytes == f[which].projectBytes;
}
bool Card::saveSlot(int slot, const Project& pj, const SampleLib& lib) { return writeSlot(slot, pj, lib, nullptr); }
bool Card::keepWork(const Project& pj, const WorkPlace& at, const SampleLib& lib) { return writeSlot(kWorkSlot, pj, lib, &at); }

namespace {
SlotMark markFor(uint32_t generation, uint32_t bytes, uint32_t crc) {
    SlotMark m;
    memcpy(m.magic, "DBGN", 4);
    m.generation = generation;
    m.projectBytes = bytes;
    m.crc = crc;
    m.markCrc = crc32(&m, offsetof(SlotMark, markCrc));
    return m;
}
}  // namespace

namespace {
// writeSlot's steps, a piece a call
struct KeepJob {
    enum Step : uint8_t { Idle, Pack, Slot, Look, CheckCurrent, Open, Write, Verify } step = Idle;
    uint32_t bytes = 0, crc = 0, projectBytes = 0;   // the whole file as it will be, and how much of it is the song
    uint32_t done = 0, seen = 0;                     // of the step, and its CRC so far
    uint32_t volume = 0;
    SlotFile f[2];   // count-ok: WORK.DBP and WORK.BAK, taken in turn
    int slot = kCardSlots;   // or LEFTn's two, or a slot's own
    LeftMark of = {};        // ... and the save they are of
    WorkMark at = {};        // Pack: where the song stands (WORK's own), and the copy of it that is being packed
    const Project* pj = nullptr;
    const SampleLib* lib = nullptr;
    v10::ProjectPack pack;
    int current = -1;
    char path[32] = "";
    bool open = false;
} gKeep;

constexpr uint32_t kSongMost = kKeepBytes - (uint32_t)(sizeof(WorkMark) + sizeof(SlotMark));   // a song has this much of it
void keepPath(int which) { slotPath(gKeep.path, gKeep.slot, kSlotExt[which]); }
void closeKeep() {
    if (gKeep.open) f_close(&gKeepFile);
    gKeep.open = false;
}
bool openKeep(BYTE how) {
    gKeep.done = gKeep.seen = 0;
    return gKeep.open = f_open(&gKeepFile, gKeep.path, how) == FR_OK;
}
// one piece of the open file into gKeep.seen; false: the card did not give it
bool readKeep(uint32_t upTo) {
    const UINT want = upTo - gKeep.done < sizeof(gBuf) ? (UINT)(upTo - gKeep.done) : (UINT)sizeof(gBuf);
    UINT got;
    if (f_read(&gKeepFile, gBuf, want, &got) != FR_OK || got != want) return false;
    gKeep.seen = crc32(gBuf, got, gKeep.seen);
    gKeep.done += got;
    return true;
}
}  // namespace

bool Card::beginKeep(const Project& pj, const WorkPlace& at, const SampleLib& lib, bool stays) {
    if (leftGoes_) return false;   // (it has this memory, and until it is on the card the kept work is the only copy of it)
    const WorkMark w = workMark(at);
    if (!looked_ && !checked_) return false;
    if (!stays) return begin(pj, lib, kWorkSlot, &w);
    if (!packs(pj, lib, kWorkSlot)) return false;
    gKeep.at = w;
    return true;
}
bool Card::packs(const Project& pj, const SampleLib& lib, int slot) {
    if (!ready(slot == kWorkSlot)) return false;
    gKeep = KeepJob{};
    gKeep.volume = gVolume;
    gKeep.slot = slot;
    gKeep.pj = &pj;
    gKeep.lib = &lib;
    gKeep.pack = v10::ProjectPack(gKeepBytes, kSongMost);
    gKeep.step = KeepJob::Pack;
    goesTo(slot);
    return true;
}
void Card::goesTo(int slot) {
    leftGoes_ = slot != kWorkSlot;
    if (leftGoes_) left_ = app::Left::OnItsWay;
}
uint8_t Card::keepStep() const { return gKeep.step; }
bool Card::packing() const { return gKeep.step == KeepJob::Pack; }
void Card::packRest() { while (gKeep.step == KeepJob::Pack && keepSome() == Keep::More) {} }
bool Card::ready(bool checked) {
    dropKeep();
    return gKeepBytes && mounted() && !readOnly_ && (!checked || beginWrite());
}
bool Card::begin(const Project& pj, const SampleLib& lib, int slot, const void* mark) {
    if (!ready(slot == kWorkSlot)) return false;
    const uint32_t bytes = encodeProject(pj, gKeepBytes, kSongMost, &lib);
    if (bytes) starts(slot, bytes, mark);
    return bytes != 0;
}
// The song in memory, `bytes` of it, is on its way there: `mark` after it, WORK's own; a LEFTn's is known only once its slot has been looked at.
void Card::starts(int slot, uint32_t bytes, const void* mark) {
    static const LeftMark none = {};
    if (slot >= kLeftSlots) mark = &none;
    if (mark) memcpy(gKeepBytes + bytes, mark, sizeof(WorkMark));
    gKeep = KeepJob{};
    gKeep.projectBytes = bytes + (mark ? (uint32_t)sizeof(WorkMark) : 0);
    gKeep.volume = gVolume;
    gKeep.slot = slot;
    gKeep.step = slot >= kLeftSlots ? KeepJob::Slot : KeepJob::Look;
    goesTo(slot);
}

// The song a load leaves with changes no save holds, copied into memory at once (`stays`: a part a call) and written by keepSome: over the older of LEFTn's two files, as every
// keep is, so that a cut leaves the one before it. `fresh`: it is of no slot yet, and slot n, which is empty, gets it.
void Card::beginLeft(int slot, const Project& song, const SampleLib& lib, bool fresh, bool stays) {
    const int to = fresh ? slot : kLeftSlots + slot;
    if (mounted() && readOnly_ && !locked_) startAfterFault();   // (as before a save: this is the only copy there will be of it)
    if (!(stays ? packs(song, lib, to) : begin(song, lib, to, nullptr))) left_ = app::Left::Failed;
}
app::Left Card::leftEnds(bool now) {
    if (now) dropLeft();
    return left_;
}
void Card::dropLeft() {
    if (leftGoes_ && !checked_ && !beginWrite()) letGoKeep();
    while (leftGoes_ && keepSome() == Keep::More) {}
}
bool Card::hasLeft(int slot, uint32_t save) {
    if (!mounted()) return false;
    if (!leftsRead_) {   // (the folder is read once: a card without any is not asked thirty times)
        static DIR dir;
        FILINFO fi;
        lefts_ = 0;
        char home[32];
        strcpy(home, ownPath(""));
        home[strlen(home) - 1] = 0;   // (FatFs wants no slash after a folder)
        if (f_opendir(&dir, home) != FR_OK) return false;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0])
            if (!strncmp(fi.fname, "LEFT", 4)) if (const int n = atoi(fi.fname + 4); n > 0 && n <= kCardSlots) lefts_ |= 1u << (n - 1);
        f_closedir(&dir);
        leftsRead_ = true;
    }
    SlotFile f[2];   // count-ok: a slot's two files
    return (lefts_ >> slot & 1) && lookBoth(kLeftSlots + slot, f, save) && newest(f) >= 0;
}

// Whoever needs the kept work's files takes them. A song on its way to its slot is not in them yet: that is finished first.
void Card::dropKeep() {
    if (leftGoes_) dropLeft();
    else letGoKeep();
}
void Card::letGoKeep() {
    if (leftGoes_) left_ = app::Left::Failed;
    leftGoes_ = false;
    const bool half = gKeep.step == KeepJob::Write || gKeep.step == KeepJob::Verify;
    const bool same = gKeep.volume == gVolume && mounted();
    gKeep.step = KeepJob::Idle;
    if (same) closeKeep();
    gKeep.open = false;
    if (half && same) f_unlink(gKeep.path);   // what was kept is still kept
}

Card::Keep Card::keepSome() {
    if (gKeep.step == KeepJob::Idle) return Keep::Idle;
    if (gKeep.volume != gVolume || !mounted() || readOnly_) { letGoKeep(); return Keep::Failed; }
    if (leftGoes_ && !checked_ && gKeep.step != KeepJob::Pack) {   // (a load on the bar does not hold the panel for the check: the song is in memory, and waits for it)
        if (!looked_) return Keep::Idle;   // (not More: a stop's pass would go on asking, and the check waits for the pass to end)
        if (!beginWrite()) { letGoKeep(); return Keep::Failed; }
    }
    bool ok = true;
    switch (gKeep.step) {
        case KeepJob::Pack: {
            if (packMore(gKeep.pack, *gKeep.pj, gKeep.lib)) break;
            const WorkMark at = gKeep.at;
            const uint32_t bytes = gKeep.pack.bytes();
            const int slot = gKeep.slot;
            if (bytes) starts(slot, bytes, slot == kWorkSlot ? &at : nullptr);
            ok = bytes != 0;
            break;
        }
        case KeepJob::Slot: {   // which save it is of
            SlotFile* f = gKeep.f;
            ok = lookBoth(gKeep.slot - kLeftSlots, f) && newest(f) >= 0;
            if (!ok) break;
            gKeep.of = {{'L', 'E', 'F', 'T'}, f[newest(f)].generation, f[newest(f)].save};
            memcpy(gKeepBytes + gKeep.projectBytes - sizeof(gKeep.of), &gKeep.of, sizeof(gKeep.of));
            gKeep.step = KeepJob::Look;
            break;
        }
        case KeepJob::Look:
            ok = lookBoth(gKeep.slot, gKeep.f, gKeep.of.save);
            ok = ok && !someoneElses(gKeep.f);   // (the next stop says so)
            if (!ok) break;
            gKeep.current = newest(gKeep.f);
            ok = gKeep.current < 0 || gKeep.slot >= kWorkSlot;   // (a slot that was to be empty, and is not)
            if (!ok) break;
            gKeep.step = KeepJob::Open;
            gKeep.crc = crc32(gKeepBytes, gKeep.projectBytes);
            if (gKeep.current >= 0 && gKeep.f[gKeep.current].marked) {   // (writeSlot: the only copy for a while has to be good all through)
                keepPath(gKeep.current);
                if (openKeep(FA_READ)) gKeep.step = KeepJob::CheckCurrent;
                else gKeep.f[gKeep.current].whole = false;
            }
            break;
        case KeepJob::CheckCurrent: {
            SlotFile& f = gKeep.f[gKeep.current];
            const bool read = readKeep(f.projectBytes);
            if (read && gKeep.done < f.projectBytes) break;
            f.whole = read && gKeep.seen == f.crc && f_size(&gKeepFile) == f.projectBytes + sizeof(SlotMark);
            closeKeep();
            if (leftGoes_ && f.whole && f.crc == gKeep.crc && f.projectBytes == gKeep.projectBytes) return leftIs(app::Left::Same);
            gKeep.step = KeepJob::Open;
            break;
        }
        case KeepJob::Open: {
            const SlotFile* f = gKeep.f;
            const int now = newest(f);
            if (!leftGoes_ && now >= 0 && !(f[now].marked && workSeen_.is(f[now].generation, f[now].crc))) { ok = false; break; }   // (keepEarlierWork is the next stop's)
            const SlotMark m = markFor((f[0].generation > f[1].generation ? f[0].generation : f[1].generation) + 1, gKeep.projectBytes, gKeep.crc);
            memcpy(gKeepBytes + gKeep.projectBytes, &m, sizeof(m));
            gKeep.bytes = gKeep.projectBytes + (uint32_t)sizeof(m);
            gKeep.crc = crc32(&m, sizeof(m), m.crc);
            keepPath(newest(f) == 0 ? 1 : 0);
            ok = openKeep(FA_CREATE_ALWAYS | FA_WRITE);
            gKeep.step = KeepJob::Write;
            break;
        }
        case KeepJob::Write: {
            const UINT n = gKeep.bytes - gKeep.done < sizeof(gBuf) ? (UINT)(gKeep.bytes - gKeep.done) : (UINT)sizeof(gBuf);
            if (n) {
                memcpy(gBuf, gKeepBytes + gKeep.done, n);   // (the SD DMA does not reach SDRAM)
                ok = writeAll(gKeepFile, gBuf, n);
                gKeep.done += n;
                break;
            }
            ok = f_close(&gKeepFile) == FR_OK;
            gKeep.open = false;
            ok = ok && openKeep(FA_READ) && f_size(&gKeepFile) == gKeep.bytes;
            gKeep.step = KeepJob::Verify;
            break;
        }
        case KeepJob::Verify:
            ok = readKeep(gKeep.bytes);
            if (ok && gKeep.done < gKeep.bytes) break;
            if (ok && gKeep.seen == gKeep.crc) {
                closeKeep();
                gKeep.step = KeepJob::Idle;
                gFaultStarts = 0;
                if (gKeep.slot >= kLeftSlots) lefts_ |= 1u << (gKeep.slot - kLeftSlots);
                if (leftGoes_) return leftIs(app::Left::Kept);
                SlotMark m;
                memcpy(&m, gKeepBytes + gKeep.projectBytes, sizeof(m));
                workSeen_ = {m.generation, m.crc};
                return Keep::Done;
            }
            SD_BlockWrites();   // (fileIs: a card that hands back something else is not written to again)
            ok = false;
            break;
        case KeepJob::Idle: break;
    }
    if (ok) return Keep::More;
    letGoKeep();
    return Keep::Failed;
}
Card::Keep Card::leftIs(app::Left how) {
    gKeep.step = KeepJob::Idle;
    leftGoes_ = false;
    left_ = how;
    return Keep::Done;
}

bool Card::writeSlot(int slot, const Project& pj, const SampleLib& lib, const WorkPlace* at) {
    if (slot == kWorkSlot || (leftGoes_ && gKeep.slot == slot)) dropKeep();
    if (!beginWrite() || !gCheckMap) return false;
    uint32_t bytes = encodeProject(pj, gCheckMap, kSongRoom - (uint32_t)(sizeof(WorkMark) + sizeof(SlotMark)), &lib);   // (after the check, which has this memory)
    if (!bytes) return false;
    if (at) {
        const WorkMark w = workMark(*at);
        memcpy(gCheckMap + bytes, &w, sizeof(w));
        bytes += (uint32_t)sizeof(w);
    }
    SlotFile f[2];
    if (!lookBoth(slot, f)) return false;
    if (someoneElses(f)) { gWhy = Toast::SlotNotOurs; return false; }
    int current = newest(f);
    char path[32];
    // the file about to stay as the only copy has to be good all the way through; if it is not, it is the one to overwrite
    if (current >= 0 && f[current].marked) {
        slotPath(path, slot, kSlotExt[current]);
        if (!fileHolds(path, f[current].projectBytes + sizeof(SlotMark), f[current].crc, f[current].projectBytes)) f[current].whole = false;
    }
    uint32_t latest = f[0].generation > f[1].generation ? f[0].generation : f[1].generation;
    current = newest(f);
    const uint32_t crc = crc32(gCheckMap, bytes);
    if (current < 0 && slot < kCardSlots) {   // UNDO of a delete: the very save it was, so what it was left with is its own again
        SlotFile l;
        for (int i = 0; i < 2; ++i)   // count-ok: LEFTn's two files
            if (lookAt(kLeftSlots + slot, i, l) && l.of.generation > latest && markFor(l.of.generation, bytes, crc).markCrc == l.of.save) latest = l.of.generation - 1;
    }
    if (at && current >= 0 && !(f[current].marked && workSeen_.is(f[current].generation, f[current].crc)) && !keepEarlierWork(current)) return false;
    slotPath(path, slot, kSlotExt[current == 0 ? 1 : 0]);
    if (openWrite(gFile, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
    const SlotMark m = markFor(latest + 1, bytes, crc);
    memcpy(gCheckMap + bytes, &m, sizeof(m));
    bytes += (uint32_t)sizeof(m);
    bool ok = putBytes(gFile, gCheckMap, bytes);
    ok = (f_close(&gFile) == FR_OK) && ok && fileIs(path, bytes, crc32(&m, sizeof(m), m.crc));
    if (!ok) {
        f_unlink(path);   // what was the project is still the project
        return false;
    }
    if (at) workSeen_ = {m.generation, m.crc};
    return true;
}

bool Card::loadSlot(int slot, Project& pj, Project& scratch, const SampleLib& lib, int& missing, bool left) {
    if (left) dropLeft();   // (it may be this one)
    return readSlot(left ? kLeftSlots + slot : slot, pj, scratch, lib, missing, nullptr);
}

Card::Work Card::loadWork(Project& pj, Project& scratch, const SampleLib& lib, WorkPlace& at, int& missing) {
    if (readSlot(kWorkSlot, pj, scratch, lib, missing, &at)) return Work::Loaded;
    FILINFO fi;
    char path[32];
    for (const char* ext : kSlotExt) {
        slotPath(path, kWorkSlot, ext);
        if (mounted() && f_stat(path, &fi) == FR_OK && fi.fsize != 0) return Work::Damaged;   // (an empty one: the first ever, cut as it began)
    }
    return Work::None;
}

namespace {
// A song's file, copied under another name and read back
bool copySong(const char* from, const char* to) {
    if (f_open(&gSample, from, FA_READ) != FR_OK) return false;
    bool ok = openWrite(gFile, to, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK;
    uint32_t bytes = 0, crc = 0;
    if (ok) {
        while (ok && !f_eof(&gSample)) {
            UINT got = 0;
            ok = f_read(&gSample, gBuf, sizeof(gBuf), &got) == FR_OK && writeAll(gFile, gBuf, got);
            crc = crc32(gBuf, got, crc);
            bytes += got;
        }
        ok = f_close(&gFile) == FR_OK && ok;
    }
    f_close(&gSample);
    return ok && fileIs(to, bytes, crc);
}
// A power cut inside the rename leaves both names on one folder, which the check refuses as files that overlap. The old name goes, and only the name: its
// entry in the root is marked deleted, as FatFs would have done next.
void dropOldName(uint32_t folder) {
    if (SDFatFS.fs_type != FS_FAT32) return;
    uint32_t c = (uint32_t)SDFatFS.dirbase;
    for (uint32_t n = 0; c >= 2 && c < SDFatFS.n_fatent && n < SDFatFS.n_fatent; ++n) {
        for (uint32_t s = 0; s < SDFatFS.csize; ++s) {
            const uint32_t lba = (uint32_t)SDFatFS.database + (c - 2) * SDFatFS.csize + s;
            if (disk_read(0, gBuf, lba, 1) != RES_OK) return;
            for (uint8_t* d = gBuf; d < gBuf + kSectorBytes; d += 32) {   // count-ok: FAT's directory entry
                if (d[0] == 0) return;
                const uint32_t at = (uint32_t)d[21] << 24 | (uint32_t)d[20] << 16 | (uint32_t)d[27] << 8 | d[26];
                if (memcmp(d, "CATHODE    ", 11) != 0 || !(d[11] & AM_DIR) || at != folder) continue;
                d[0] = 0xE5;
                disk_write(0, gBuf, lba, 1);
                f_mount(nullptr, SDPath, 0);   // (FatFs may have the sector in its window)
                return;
            }
        }
        if (disk_read(0, gBuf, (uint32_t)SDFatFS.fatbase + c / 128, 1) != RES_OK) return;   // count-ok: FAT32 entries in a sector
        c = presetRd32(gBuf + c % 128 * 4) & 0x0FFFFFFFu;
    }
}
}  // namespace

// The one time a start writes, but for a preset cut in the middle: a card whose folder still has the old name. The check comes first, as before any write.
void Card::settleHome() {
    if (locked_ || gHome != kHome) return;
    if (gOldHome) {
        if (beginWrite() && f_rename(kOldHome, kHome) == FR_OK) gOldHome = false;
        return;
    }
    const uint32_t old = folderAt(kOldHome);
    if (!old) return;
    if (old == folderAt(kHome)) {
        dropOldName(old);
        mounted_ = mountVolume();
        return;
    }
    // Both: an older build was on this card since, or a backup was copied on. Its songs come over, each to its own row or the first free one, and what else
    // is in there stays there. Copied, read back, then deleted: a cut in between leaves a song twice, never not at all.
    for (int slot = 0; slot < kCardSlots; ++slot) {
        SlotFile f[2];   // count-ok: a slot's two files
        gOldHome = true;
        const bool seen = lookAt(slot, 0, f[0]) && lookAt(slot, 1, f[1]);
        const int which = newest(f);
        char from[2][32], to[32];
        for (int i = 0; i < 2; ++i) slotPath(from[i], slot, kSlotExt[i]);   // count-ok: a slot's two files
        gOldHome = false;
        if (!seen) return;
        if (which < 0) continue;
        if (!beginWrite()) return;
        int row = -1;
        for (int k = 0; k < kCardSlots && row < 0; ++k) {
            const int at = (slot + k) % kCardSlots;
            if (!lookAt(at, 0, f[0]) || !lookAt(at, 1, f[1])) return;
            if (newest(f) < 0 && !someoneElses(f)) row = at;
        }
        if (row < 0) return;   // (every one taken)
        slotPath(to, row, kSlotExt[0]);
        if (!copySong(from[which], to)) { f_unlink(to); return; }
        f_unlink(from[1 - which]);
        f_unlink(from[which]);
    }
}

bool Card::copyWorkAside() {
    if (!mounted() || !beginWrite()) return false;
    SlotFile f[2];   // count-ok: WORK.DBP and WORK.BAK, taken in turn
    if (!lookAt(kWorkSlot, 0, f[0]) || !lookAt(kWorkSlot, 1, f[1])) return false;
    const int which = newest(f);
    if (which < 0) return false;
    dropRead();   // (its file is the second one here)
    char to[32];
    strcpy(to, ownPath("CRASH.DBP"));
    char from[32];
    slotPath(from, kWorkSlot, kSlotExt[which]);
    return copySong(from, to);
}

// The kept work is not what this device loaded or kept last: the card came in after the start, SHIFT was held, or it is another card. Two keeps would
// write over both its files, so what a load would have kept of it is kept first (app::SongLoads::goes): changes to a song of a slot beside that slot, a song the
// player wrote and never saved in the first free one. The rest is let go. True: nothing of it is lost that a load would not have lost, or there is no slot for it.
bool Card::keepEarlierWork(int which) {
    dropRead();
    char path[32];
    slotPath(path, kWorkSlot, kSlotExt[which]);
    SlotFile work;
    if (!gKeepBytes || !lookAt(kWorkSlot, which, work) || f_open(&gFile, path, FA_READ) != FR_OK) return false;
    uint32_t bytes = (uint32_t)f_size(&gFile);
    bool ok = bytes <= kKeepBytes - sizeof(SlotMark);
    for (uint32_t at = 0; ok && at < bytes;) {
        UINT got = 0;
        ok = f_read(&gFile, gBuf, sizeof(gBuf), &got) == FR_OK && got && at + got <= bytes;
        if (ok) memcpy(gKeepBytes + at, gBuf, got);   // (the SD DMA does not reach SDRAM)
        at += got;
    }
    f_close(&gFile);
    if (!ok) return false;
    WorkMark w = {{}, -1, 0, WorkPlace{-1, true}.bits()};
    if (work.marked && work.projectBytes > sizeof(w)) {
        bytes = work.projectBytes - (uint32_t)sizeof(w);
        memcpy(&w, gKeepBytes + bytes, sizeof(w));
    }
    const WorkPlace at = WorkPlace::of(w.slot, w.bits);
    if (!at.edited || at.nudged) return true;
    app::SlotInfo a, b;
    int to = kLeftSlots + w.slot;
    if (w.slot < 0 || w.slot >= kCardSlots || !slotInfo(w.slot, a) || !slotInfo(kWorkSlot, b) || strcmp(a.name, b.name) != 0 || (at.apart && hasLeft(w.slot))) {   // (nor, if the row has another song, or other changes)
        for (to = 0; to < kCardSlots; ++to) {
            SlotFile f[2];   // count-ok: a slot's two files
            if (!lookBoth(to, f)) return false;
            if (newest(f) < 0 && !someoneElses(f)) break;
        }
        if (to == kCardSlots) {   // (no page opens that one, but nothing else has the song)
            char kept[32];
            strcpy(kept, ownPath("KEPT.DBP"));
            if (!copySong(path, kept)) { f_unlink(kept); return false; }
            put_ = app::Toast::WorkNoSlot;
            return true;
        }
    }
    const app::Left was = left_;
    starts(to, bytes, nullptr);
    dropLeft();
    ok = left_ != app::Left::Failed;
    left_ = was;
    if (ok) put_ = app::Toast::WorkSetAside;
    return ok;
}

bool Card::readSlot(int slot, Project& pj, Project& scratch, const SampleLib& lib, int& missing, WorkPlace* at) {
    if (slot == kWorkSlot) dropKeep();
    if (!mounted()) return false;
    SlotFile f[2];
    if ((!lookBoth(slot, f) || f[0].unread || f[1].unread) && (!mounted() || !lookBoth(slot, f))) return false;   // which is the newest is not known: once more, on the card mounted again (#2162)
    // the newest first, and if it does not hold up in full (its CRC is only read here) the one before it
    fellBack_ = false;
    for (int tries = 0; tries < 2; ++tries) {
        const int which = newest(f);
        if (which < 0) return false;
        char path[32];
        slotPath(path, slot, kSlotExt[which]);
        if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
        SongSource src(gFile);
        bool ok = readProject(src, scratch, pj, &lib, &missing);
        if (ok && at) {
            WorkMark w;
            ok = f[which].marked && f[which].projectBytes > sizeof(w) && f_lseek(&gFile, f[which].projectBytes - sizeof(w)) == FR_OK && FileSource(gFile).read(&w, sizeof(w)) &&
                 memcmp(w.magic, "WORK", 4) == 0;
            if (ok) *at = WorkPlace::of(w.slot, w.bits);
            if (ok) workSeen_ = {f[which].generation, f[which].crc};
        }
        f_close(&gFile);
        if (ok) {
            fellBack_ = fellBack_ || f[1 - which].unread;   // (the other may be the newer: said, for it would be the player's loss not to know)
            return true;
        }
        f[which].whole = false;
        fellBack_ = true;
    }
    return false;
}

// The older file goes first: a power cut between the two leaves the project as it was, not the save before it in its place.
bool Card::deleteSlot(int slot) {
    if (leftGoes_ && gKeep.slot == slot) dropLeft();
    if (!beginWrite()) return false;
    SlotFile f[2];
    if (!lookBoth(slot, f)) return false;
    const int current = newest(f);
    char path[32];
    // the file that stays longest has to be the one that loads, and only a read to the end can say which that is
    if (current >= 0 && f[current].marked) {
        slotPath(path, slot, kSlotExt[current]);
        if (!fileHolds(path, f[current].projectBytes + sizeof(SlotMark), f[current].crc, f[current].projectBytes)) f[current].whole = false;
    }
    const int older = newest(f) == 0 ? 1 : 0;
    for (const int which : {older, 1 - older}) {
        slotPath(path, slot, kSlotExt[which]);
        const FRESULT r = f_unlink(path);
        if (r == FR_NO_FILE) continue;
        if (r != FR_OK) {
            // a write can fail with the name already off the card. A card that has gone says nothing either way, and then the project is taken to be there
            return mounted() && lookAt(slot, 0, f[0]) && lookAt(slot, 1, f[1]) && newest(f) < 0;
        }
    }
    return true;
}


bool Card::rewriteIfPresent(const char* path, const char* text, size_t n) {
    FILINFO fi;
    return mounted() && f_stat(path, &fi) == FR_OK && writeText(path, text, n);
}

bool Card::writeText(const char* path, const char* text, size_t n) {
    if (!mounted() || !beginWrite()) return false;
    if (openWrite(gFile, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
    bool ok = writeAll(gFile, text, (UINT)n);
    ok = f_close(&gFile) == FR_OK && ok;
    return ok;
}

bool Card::readIfPresent(const char* path, char* text, size_t cap) {
    FILINFO fi;
    if (cap == 0 || !mounted() || f_stat(path, &fi) != FR_OK) return false;
    UINT got = 0;
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    if (f_read(&gFile, text, (UINT)(cap - 1), &got) != FR_OK) got = 0;
    f_close(&gFile);
    text[got] = 0;
    return true;
}

bool Card::moveFile(const char* from, const char* to) {
    FILINFO fi;
    if (!mounted() || f_stat(from, &fi) != FR_OK || !beginWrite()) return false;
    f_unlink(to);
    return f_rename(from, to) == FR_OK;
}

bool Card::append(const char* path, const char* text, size_t n) {
    if (!mounted() || !beginWrite()) return false;
    if (openWrite(gFile, path, FA_OPEN_APPEND | FA_WRITE) != FR_OK) return false;
    bool ok = writeAll(gFile, text, (UINT)n);
    ok = f_close(&gFile) == FR_OK && ok;
    return ok;
}

bool Card::takeIfPresent(const char* path, char* text, size_t cap) {
    FILINFO fi;
    if (cap == 0 || !mounted() || f_stat(path, &fi) != FR_OK) return false;
    UINT got = 0;
    if (f_open(&gFile, path, FA_READ) == FR_OK) {
        if (f_read(&gFile, text, (UINT)(cap - 1), &got) != FR_OK) got = 0;
        f_close(&gFile);
    }
    text[got] = 0;
    return beginWrite() && f_unlink(path) == FR_OK;
}

}  // namespace board
