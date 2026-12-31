#include "core/capacity/Kits.h"
#include "core/capacity/Phrases.h"
#include "core/capacity/Screen.h"
#include "board/Card.h"
#include "board/Session.h"
#include "gfx/Cast.h"

#include "app/FactoryPhrases.h"
#include "app/MidiPhrase.h"

#include <ctype.h>
#include <initializer_list>
#include <stdlib.h>
#include <string.h>

#include "app/PresetFile.h"
#include "app/ProjectFile.h"
#include "app/Toasts.h"
#include "app/Workroom.h"
#include "fatfs.h"
#include "gfx/Canvas.h"
#include "main.h"
#include "memory/SdramHeap.h"
#include "perf/CycleCounter.h"
#include "sdmmc.h"
#include "storage/CardCheck.h"
#include "storage/Wav.h"

#ifndef DBOY_SD_CLKDIV
#define DBOY_SD_CLKDIV 5
#endif

namespace board {

Card card;

using namespace app;
using core::crc32;

// SDRAM left free after the samples took theirs, last of all. Nobody should need it: past it the board stops
// (memory/SdramHeap.h)
constexpr size_t kReserveBytes = 4u * 1024u;
// each of the two audition buffers: 3 s at 48 kHz, all that a preview plays
constexpr size_t kAuditionFrames = 3u * 48000u;
// one pass of reading a song while another plays: a key waits this long, and one section more
constexpr uint32_t kSongReadMs = 6;
constexpr size_t kPathPool = 160u * 1024u;
// a sample's path below its folder on the card, with the 0: a song file's name for it holds 255
constexpr size_t kSamplePath = 256;
constexpr size_t kFolderPath = 16 + kSamplePath;   // with that folder
constexpr int kMaxFolders = 1024;   // a damaged card's folder may hold itself
constexpr size_t kSectorBytes = 512;
// one pass of reading a sample: a key waits this long at most, and one buffer more
constexpr uint32_t kReadMs = 4;
// the check maps the clusters 2 M at a time: 64 GB at 32 KB each. A bigger card is walked again for the next 2 M
constexpr size_t kClusterMapBytes = app::kCardWorkroom;

static FIL gFile;   // all static, in AXI RAM: the SD DMA reaches them
static FIL gSample;   // stays open over many passes
static FIL gExport;   // and a take's, never at once
static bool gExportOpen = false;
static FIL gPack;   // open from boot
static FIL gKeepFile;
alignas(32) static uint8_t gBuf[4096];

namespace {
struct WavFormat {
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0, dataBytes = 0;
};

struct SampleRead {
    int item = -1;   // -1: none
    bool cut = false;
    uint32_t volume = 0;   // the mount it was opened on
    uint32_t shows = 0;   // SampleLib::shows then
    WavFormat w;
    int16_t* out = nullptr;
    uint32_t frames = 0, done = 0;
};
SampleRead gRead;
}   // namespace

static bool pinSaysCard() { return !(SDMMC2_DETECT_GPIO_Port->IDR & SDMMC2_DETECT_Pin); }   // low with a card in

// The detect switch must say the same for kPinSettleMs: a knock opens it for a moment, a card going in bounces.
constexpr uint32_t kPinSettleMs = 50;
// a card in the slot that does not start (half way in, dirty contacts) is tried again this often,
constexpr uint32_t kReturnRetryMs = 1000;
constexpr int kReturnTries = 5;   // this many times
constexpr int kFaultTries = 3;   // starts in a row on a card that gives faults; then only taking it out helps
static struct {
    bool in = false, raw = false;
    uint32_t since = 0;
} gPin;

static bool cardPresent() {
    const bool raw = pinSaysCard();
    if (raw == gPin.in) {
        gPin.raw = raw;
        return raw;
    }
    const uint32_t now = HAL_GetTick();
    if (raw != gPin.raw) {
        gPin.raw = raw;
        gPin.since = now;
    }
    if (now - gPin.since >= kPinSettleMs) gPin.in = raw;
    return gPin.in;
}

// ---------------------------------------------------------------------------------------------------------------------------------

namespace {
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
constexpr bool kIoTiming = true;   // off by default: the host tests' SD model counts HAL_GetTick calls
#else
constexpr bool kIoTiming = false;
#endif
struct CardSectors : storage::SectorReader {
    uint32_t reads = 0, sectors = 0;   // counted by a session's build
    bool read(uint32_t lba, uint8_t* buf, uint32_t count) override {
        if (kIoTiming) {
            ++reads;
            sectors += count;
        }
        return disk_read(0, buf, lba, count) == RES_OK;
    }
};
storage::CardFault gFault = storage::CardFault::None;
uint32_t gVolume = 0;   // counts the mounts: a file of an earlier one must be opened again
int gFaultStarts = 0;   // since a file last read back whole

bool gShipped = false;   // the card has a /FOLLY

// kOldHome: its name on an older card. settleHome renames that once; if the card refuses, the old name stays in use.
constexpr char kHome[] = "MY FOLLY", kOldHome[] = "CATHODE";
bool gOldHome = false;
const char* gHome = kHome;   // changed only by playIn
uint32_t folderAt(const char* name) {   // its first cluster; 0: none
    static DIR d;
    if (f_opendir(&d, name) != FR_OK) return 0;
    const uint32_t at = (uint32_t)d.obj.sclust;
    f_closedir(&d);
    return at;
}
FRESULT gMounted = FR_OK;
bool mountVolume() {
    gMounted = f_mount(&SDFatFS, SDPath, 1);
    if (gMounted != FR_OK) return false;
    ++gVolume;
    FILINFO fi;
    gShipped = f_stat("FOLLY", &fi) == FR_OK && (fi.fattrib & AM_DIR);
    gOldHome = gHome == kHome && !folderAt(kHome) && folderAt(kOldHome);
    return true;
}

}   // namespace

const char* ownPath(const char* rest) {
    static char path[96];
    strcpy(path, gOldHome ? kOldHome : gHome);
    strcat(path, "/");
    strncat(path, rest, sizeof(path) - strlen(path) - 1);
    return path;
}

void playIn(const char* folder) { gHome = folder ? folder : kHome; }

namespace {
// A release is all in /FOLLY, and nothing of the player's may be written there: an update replaces that folder whole
// (docs/INSTALL.txt).
template <size_t N>
const char* shipped(char (&path)[N], const char* rest) {
    strcpy(path, gShipped ? "FOLLY/" : ownPath(""));
    strncat(path, rest, N - strlen(path) - 1);
    return path;
}

app::Toast gWhy = app::Toast::None;   // a failed write that is not the card's fault

// Every write must go through these two, so that a full card or a taken name is not reported as a card error.
FRESULT openWrite(FIL& f, const char* path, BYTE how) {
    const FRESULT r = f_open(&f, path, how);
    if (r == FR_DENIED && SDFatFS.free_clst == 0) gWhy = app::Toast::CardFull;   // a folder had to grow
    if (r == FR_NO_PATH) gWhy = app::Toast::FolderNameTaken;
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

// Gives FatFs the check's count; else it searches the whole FAT: a minute on a big full card. The flag keeps it from
// writing FSInfo.
void tellFreeSpace(const storage::CardReport& report) {
    SDFatFS.free_clst = report.freeClusters;
    SDFatFS.last_clst = report.firstFree > 2 ? report.firstFree - 1 : 0xFFFFFFFFu;
    SDFatFS.fsi_flag = 0x80;   // ff.c's own value for "no FSInfo"
}

// FSInfo is stale from the first write on, so it is set to unknown.
void forgetFsInfo(uint32_t sector) {
    if (sector == 0 || disk_read(0, gBuf, sector, 1) != RES_OK) return;
    if (core::rd32(gBuf) != 0x41615252u || core::rd32(gBuf + 484) != 0x61417272u) return;
    if (core::rd32(gBuf + 488) == 0xFFFFFFFFu && core::rd32(gBuf + 492) == 0xFFFFFFFFu) return;
    core::wr32(gBuf + 488, 0xFFFFFFFFu);
    core::wr32(gBuf + 492, 0xFFFFFFFFu);
    disk_write(0, gBuf, sector, 1);
}
}   // namespace

bool Card::mount() {
    allocateOnce();
    gPin.in = gPin.raw = pinSaysCard();   // no settling at power-on
    away_ = !gPin.in;
    gFaultStarts = 0;
    const bool ok = start();
    told_ = problem();   // the start-up reports it
    return ok;
}

// PERM_WRITE_PROTECT, TMP_WRITE_PROTECT in the CSD
constexpr uint32_t kCsdWriteProtect = 3u << 12;

bool Card::start() {
    letGoTake(-1);   // the list may change with the card
    mounted_ = readOnly_ = checked_ = looked_ = checking_ = indexTried_ = leftsRead_ = noVolume_ = locked_ = false;
    gWhy = app::Toast::None;
    gFault = storage::CardFault::None;
    if (!cardPresent()) return false;
    // MX_SDMMC2_SD_Init without its Error_Handler: a bad card must not stop the instrument.
    hsd2.Instance = SDMMC2;
    hsd2.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
    hsd2.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
    hsd2.Init.BusWide = SDMMC_BUS_WIDE_4B;
    // SDMMC_CK = 240 MHz / (2 x ClockDiv): 5 = 24 MHz Default Speed. Flow control stops the bus clock instead of
    // over/underrunning the FIFO when the IDMA has to wait for the AXI bus.
    hsd2.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_ENABLE;
    hsd2.Init.ClockDiv = DBOY_SD_CLKDIV;
    // linked anew, so the driver starts the card again
    if (FATFS_GetAttachedDriversNbr()) {
        f_mount(nullptr, SDPath, 0);
        FATFS_UnLinkDriver(SDPath);
    }
    MX_FATFS_Init();
    if (!mountVolume()) {
        noVolume_ = gMounted == FR_NO_FILESYSTEM;
        return false;
    }
    locked_ = (hsd2.CSD[3] & kCsdWriteProtect) != 0;
    mounted_ = true;
    starting_ = true;
    settleHome();
    finishPresetReplace();
    gWhy = app::Toast::None;   // nobody asked for these writes
    starting_ = false;
    return mounted_;
}

// The card's contents are unknown: started as at power-on, with the whole-card check before the first write.
bool Card::startAfterFault() {
    if (starting_ || !canRetry()) return false;
    ++gFaultStarts;
    ++restarts_;
    if (!start()) {
        away_ = true;
        returnTries_ = 0;
        return false;
    }   // poll() tries again
    restarted_ = true;
    return true;
}

bool Card::poll() {
    if (!mounted() && away_ && cardPresent()) {
        const uint32_t now = HAL_GetTick();
        if (returnTries_ < kReturnTries && (returnTries_ == 0 || now - triedAt_ >= kReturnRetryMs)) {
            ++returnTries_;
            triedAt_ = now;
            if (start()) {
                away_ = false;
                restarted_ = true;
                ++restarts_;
            }
        }
    }
    const bool again = restarted_;
    restarted_ = false;
    return again;
}

bool Card::mounted() {
    const bool in = cardPresent();
    if (!in) returnTries_ = 0;
    // until poll() finds a card, later calls fail at once instead of waiting on the bus
    if (!in && !away_) {
        mounted_ = readOnly_ = false;
        away_ = true;
        gFaultStarts = 0;
        gFault = storage::CardFault::None;
        f_mount(nullptr, SDPath, 0);
    }
    if (mounted_ && !readOnly_ && SD_WritesBlocked()) {
        // FatFs may hold a dirty sector it can no longer write, and would not read past it: mount again.
        readOnly_ = true;
        f_mount(nullptr, SDPath, 0);
        mounted_ = mountVolume();
    }
    return mounted_;
}

namespace {
Card::IoStats gIo;
uint32_t ioNow() { return kIoTiming ? HAL_GetTick() : 0; }
void ioWav(uint32_t t0, uint32_t frames, bool whole) {   // one pass
    if (!kIoTiming) return;
    gIo.wavs += whole;
    gIo.wavFrames += frames;
    gIo.wavMs += HAL_GetTick() - t0;
}
// One call, from here to the end of its scope
class Timed {
   public:
    explicit Timed(CardCall c) : call_(c), at_(cycles()) {}
    ~Timed() {
        if (kBoardSessions) Card::called(call_, (cycles() - at_) / (SystemCoreClock / 1000000u));
    }
    Timed(const Timed&) = delete;

   private:
    static uint32_t cycles() {
#if defined(__arm__)
        return kBoardSessions ? perf::cycles() : 0;
#else
        return 0;   // the host only counts: its SD model steps with every HAL_GetTick
#endif
    }
    CardCall call_;
    uint32_t at_;
};
storage::CardCheck gCheck;
CardSectors gCheckDisk;
uint8_t* gCheckMap = nullptr;   // app/Workroom.h
uint32_t* gCheckFolders = nullptr;
uint32_t gCheckMs = 0;
void checkBegins() {
    DWORD sectors = 0;
    // 0: fits no volume, so the check reports a fault
    if (!gCheckMap || !gCheckFolders || disk_ioctl(0, GET_SECTOR_COUNT, &sectors) != RES_OK) sectors = 0;
    gCheckMs = 0;
    gCheckDisk.reads = gCheckDisk.sectors = 0;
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
        gIo.checkReads = gCheckDisk.reads;
        gIo.checkSectors = gCheckDisk.sectors;
        gIo.checkFolders = gCheck.report().folders;
        gIo.checkFiles = gCheck.report().files;
    }
    return more;
}
}   // namespace

const Card::IoStats& Card::io() { return gIo; }
void Card::callsAnew() {
    for (IoStats::Call& c : gIo.calls) c = {};
}
void Card::called(CardCall c, uint32_t us) {
    IoStats::Call& of = gIo.calls[(int)c];
    ++of.n;
    if (us > of.mostUs) of.mostUs = us;
}
uint8_t* Card::piece() { return gBuf; }

const char* Card::checkAgain() {
    checkBegins();
    checkGoesOn(kAllOfIt);
    checking_ = looked_ = false;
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
    // waits out a knock
    for (const uint32_t from = HAL_GetTick(); !pinSaysCard() && HAL_GetTick() - from <= kPinSettleMs;) {}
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
    // Old data behind the end of a folder would come to life with the next new file. FAT says it is not there, so it
    // may be cleared.
    for (int i = 0; i < report.tailCount; ++i) {
        const storage::FolderTail& t = report.tails[i];
        for (uint32_t s = 0; s < t.sectors; ++s) {
            memset(gBuf, 0, kSectorBytes);
            if (s == 0 && t.offset != 0 && disk_read(0, gBuf, t.lba, 1) != RES_OK) return false;
            if (s == 0) memset(gBuf + t.offset, 0, kSectorBytes - t.offset);
            if (disk_write(0, gBuf, t.lba + s, 1) != RES_OK) {
                mounted();
                return false;
            }
        }
    }
    if (report.tailCount) {   // FatFs may hold an old copy
        f_mount(nullptr, SDPath, 0);
        if (!mountVolume()) {
            mounted_ = false;
            return false;
        }
    }
    tellFreeSpace(report);
    // Here, not at the start: a card that is only read stays as it came.
    char folder[96];   // not ownPath's: the caller's own path is in there
    strcpy(folder, gOldHome ? kOldHome : gHome);
    for (const char* d : {"", "/PRESETS"}) {
        const FRESULT r = f_mkdir(strcat(folder, d));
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
    if (!mounted())
        return !gPin.in ? app::Toast::NoCard : noVolume_ ? app::Toast::CardFormat : app::Toast::CardNoAnswer;
    // FAT12 and FAT16: read, never written
    if (gFault == storage::CardFault::NoVolume) return app::Toast::CardFormat;
    if (gFault == storage::CardFault::TooManyFolders) return app::Toast::TooManyFiles;   // a healthy card
    if (locked_) return app::Toast::CardLocked;
    if (writeProblem()) return canRetry() ? app::Toast::CardRetry : app::Toast::CardError;
    return gWhy;
}

app::Toast Card::news() {
    if (put_ != app::Toast::None) {
        const app::Toast put = put_;
        put_ = app::Toast::None;
        return put;
    }
    const bool trying = away_ && gPin.in && returnTries_ < kReturnTries;   // poll() may still start it
    const bool well =
        mounted() && !locked_ && (!(looked_ || checked_) || gFault == storage::CardFault::None || canRetry());
    const app::Toast now = well || trying ? app::Toast::None : problem();
    if (now == told_) return app::Toast::None;
    told_ = now;
    return now;
}

// One failed read may be a bad contact; a damaged file system, or a card that fails every time, needs a computer.
bool Card::canRetry() const {
    return (gFault == storage::CardFault::None || gFault == storage::CardFault::ReadFailed) &&
        gFaultStarts < kFaultTries;
}

// ---- samples

// A Mac puts a "._NAME.WAV", which is no sound, beside every NAME.WAV.
static bool computers(const FILINFO& fi) { return fi.fname[0] == '.' || (fi.fattrib & (AM_HID | AM_SYS)); }
static bool endsIn(const FILINFO& fi, const char* ext) {
    const char* n = fi.fname;
    const size_t l = strlen(n);
    if (computers(fi) || (fi.fattrib & AM_DIR)) return false;
    return l > 4 && !strcasecmp(n + l - 4, ext);
}
static bool isWav(const FILINFO& fi) { return endsIn(fi, ".wav"); }

static int byPath(const void* a, const void* b) {
    return strcmp(static_cast<const SampleItem*>(a)->path, static_cast<const SampleItem*>(b)->path);
}

static constexpr const char* kTagsFile = "TAGS.TXT";
static constexpr size_t kTagsBuf = 1024;
static constexpr size_t kKeptPaths = 8u * 1024u;   // for the entries past kCardSamples
static constexpr size_t kTakePaths = kTakePlaces * sizeof("REC/LONGWORD TAKE 0000.wav");
static void readTags(SampleLib& lib, int first, int end, const char* dirPath, char* buf) {
    if (first >= end) return;
    char path[kFolderPath + sizeof("/TAGS.TXT")];
    strcpy(path, dirPath);
    strncat(path, "/", sizeof(path) - strlen(path) - 1);
    strncat(path, kTagsFile, sizeof(path) - strlen(path) - 1);
    if (f_open(&gFile, path, FA_READ) != FR_OK) return;
    size_t have = 0;
    for (;;) {
        UINT got = 0;
        if (f_read(&gFile, buf + have, (UINT)(kTagsBuf - have), &got) != FR_OK) break;
        have += got;
        const bool last = got == 0 || have < kTagsBuf;
        size_t used = 0;
        lib.applyTags(first, end, buf, have, last ? nullptr : &used);
        if (last) break;
        if (used == 0) used = have;
        memmove(buf, buf + used, have - used);
        have -= used;
    }
    f_close(&gFile);
}

static constexpr const char* kShippedSamples = "FOLLY/SAMPLES/";

int Card::indexSamples(SampleLib& lib) {
    // with no card too: takes need it
    if (!paths_) {
        paths_ = new char[kPathPool];
        pathsCap_ = kPathPool - kTagsBuf;
    }
    lib.onCard = [](const char* key) { return card.mounted() && f_stat(key, nullptr) == FR_OK; };
    lib.pathRoom = [](int bytes) -> char* {
        const bool takes = bytes > 0 && card.pathsUsed_ + (size_t)bytes + kTakePaths > card.pathsCap_;
        return takes ? nullptr : card.pathRoom(bytes);
    };
    pathsUsed_ = 0;
    samplesIgnored_ = foldersIgnored_ = 0;
    // with no card too: loads empty the memory of the samples from here on, and the built-in drums have no file
    firstCardSample_ = lib.sortedEnd = lib.count;
    if (!mounted()) return 0;
    const int cats = lib.catCount;
    readFolders(lib, kShippedSamples, false);
    readFolders(lib, "Sample/", false);
    lib.sortCategories(cats);
    // Sorted: a project's sample numbers hold while the card is the same.
    qsort(&lib.items[firstCardSample_], (size_t)(lib.count - firstCardSample_), sizeof(SampleItem), byPath);
    lib.sortedEnd = lib.count;
    lib.leftOut = samplesIgnored_ || foldersIgnored_;
    return lib.count - firstCardSample_;
}

char* Card::pathRoom(int bytes) {
    if (!paths_ || (int)pathsUsed_ + bytes > (int)pathsCap_) return nullptr;
    char* const p = paths_ + pathsUsed_;
    pathsUsed_ = (size_t)((int)pathsUsed_ + bytes);
    return p;
}

int Card::indexNew(SampleLib& lib) {
    if (!mounted() || !paths_) return 0;
    if (lib.count == firstCardSample_) return indexSamples(lib);
    const int had = lib.count;
    samplesIgnored_ = foldersIgnored_ = 0;
    if (!shippedPaths_) readFolders(lib, kShippedSamples, true);
    readFolders(lib, "Sample/", true);
    lib.leftOut = samplesIgnored_ || foldersIgnored_;
    return lib.count - had;
}

// Adds every WAV in `from` and its folders to the end of the list. `again`: only those not listed yet.
void Card::readFolders(SampleLib& lib, const char* from, bool again) {
    static DIR dir;
    static FILINFO fi;
    static char at[kFolderPath];
    int folders = 0;
    if (!again) shippedPaths_ = pathsUsed_;
    const int shippedEnd = again ? firstCardSample_ : lib.count;
    // The folders still to read wait in the free end of the paths, as only one folder may be open (FF_FS_LOCK). `next`:
    // the end of the next one's name; `last`: the start of the last one's.
    char *next = paths_ + pathsCap_, *last = next;
    *--last = 0;   // `from` itself
    while (next > last) {
        char* folder = next - 1;
        while (folder > last && folder[-1]) --folder;
        next = folder;
        strcpy(at, from);
        strcat(at, folder);
        const char* const name = strrchr(at, '/') + 1;
        const size_t folderLen = strlen(folder), inFolder = folderLen ? folderLen + 1 : 0;
        if (++folders > kMaxFolders || lib.count >= kCardSamples || f_opendir(&dir, at) != FR_OK) {
            foldersIgnored_ += folderLen != 0;
            continue;
        }
        // A file that is in /FOLLY too is an older release's copy: skipped.
        const auto ofFolder = [&](int i) {
            return !strncmp(lib.items[i].path, folder, folderLen) && lib.items[i].path[folderLen] == '/';
        };
        int ours = firstCardSample_, oursEnd;
        while (ours < shippedEnd && !ofFolder(ours)) ++ours;
        for (oursEnd = ours; oursEnd < shippedEnd && ofFolder(oursEnd);) ++oursEnd;
        const bool rec = !strcasecmp(folder, "REC");   // a take is always listed as REC/, whatever the folder's case
        int cat = -1;
        const int first = lib.count;
        bool tags = false;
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
                if (!fits) {
                    ++foldersIgnored_;
                    continue;
                }
                put(last -= need);
                continue;
            }
            tags = tags || !strcasecmp(fi.fname, kTagsFile);
            if (!isWav(fi)) continue;
            if (!fits) {
                ++samplesIgnored_;
                continue;
            }
            char* path = paths_ + pathsUsed_;
            put(path);
            int k = ours;
            while (k < oursEnd && strcmp(lib.items[k].path, path)) ++k;
            if (k < oursEnd) continue;
            const int listed = !again ? -1 : rec ? lib.find(path) : lib.whole(path);
            if (listed >= 0) {   // one a song missed knows no tags yet
                if (lib.items[listed].untagged && !rec) readTags(lib, listed, listed + 1, at, paths_ + pathsCap_);
                lib.items[listed].untagged = 0;
                continue;
            }
            if (lib.count >= kCardSamples || pathsUsed_ + need + kKeptPaths > pathsCap_) {
                ++samplesIgnored_;
                continue;
            }
            pathsUsed_ += need;
            if (cat < 0) cat = lib.addCategory(SampleLib::folderName(folder));
            SampleItem& it = lib.items[lib.count];
            memset(&it, 0, sizeof(it));
            SampleLib::nameOf(fi.fname, it.name);
            it.cat = (uint8_t)cat;
            it.path = path;
            ++lib.count;
        }
        f_closedir(&dir);
        const uint8_t role = SampleLib::roleOfFolder(name);   // TAGS.TXT may correct it
        for (int i = first; i < lib.count; ++i) lib.items[i].role = role;
        if (tags) readTags(lib, first, lib.count, at, paths_ + pathsCap_);
    }
}

void Card::allocate() {
    if (cache_) return;
    // Takes what SDRAM has left, so it must come after the instrument.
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
    room = holeFrames_ ? holeFrames_ : cacheFrames_ - top_ - cacheUsed_;
    holeFrames_ = 0;   // one try each: a file that will not read leaves a gap for the next hole
    return out;
}

void Card::placed(const int16_t* at, size_t frames) {
    const size_t end = (size_t)(at - cache_) + frames;
    if (end > cacheUsed_) cacheUsed_ = end;
    movedAt_ = HAL_GetTick();
}

void Card::openPool() { allocate(); }

int16_t* Card::lendPool(size_t& frames) {
    allocate();
    if (!gRead.cut) dropRead();
    frames = cacheFrames_ - top_ - cacheUsed_;
    lent_ = true;
    return cache_ + cacheUsed_;
}

static constexpr char kLate[] = "UNSAV00";   // a take in memory only
constexpr size_t kLateName = sizeof kLate - 1;
static bool isLateTake(const SampleItem& it) {
    return !it.path && it.data && !strncmp(it.name, kLate, 5) && isdigit((unsigned char)it.name[5]) &&
        isdigit((unsigned char)it.name[6]) && !it.name[kLateName];
}

namespace {
// What a take in memory only keeps in its name's bytes, after UNSAV01 and its end.
struct Behind {
    char song[9] = "";   // the word it is called after
    uint8_t number[2] = {};   // the last one it had: a song kept then names that file. 0: none
    int last() const { return number[0] | number[1] << 8; }
    void had(int n) {
        number[0] = (uint8_t)n;
        number[1] = (uint8_t)(n >> 8);
    }
};
static_assert(kLateName + 1 + sizeof(Behind) <= app::kSampleNameLen);
Behind behindOf(const SampleItem& it) {
    Behind b;
    memcpy(&b, it.name + kLateName + 1, sizeof b);
    return b;
}
// A take on its way to its file, a piece a call: main loop.
struct TakeJob {
    enum Step : uint8_t { Idle, Open, Write, Verify } step = Idle;
    bool open = false;
    SampleLib* lib = nullptr;
    int item = 0;
    char* path = nullptr;   // the item's
    char was[8] = "";   // its name until now
    Behind behind;
    char own[sizeof("REC/LONGWORD TAKE 0000.wav")] = "";   // for `path` when the list's paths are full: until the end
    uint32_t volume = 0, restarts = 0;
    uint32_t done = 0, crc = 0, seen = 0;
} gTake;
constexpr char kRecFolder[] = "Sample/REC";
void stopCopy();
// False: too many. `again`: the number it had before, if no other sample has it.
bool numberTake(int i, bool again) {
    SampleLib& lib = *gTake.lib;
    SampleItem& it = lib.items[i];
    int above = gTake.behind.last();
    for (int k = 0; k < lib.count; ++k) {   // a song may name the file of a take that has none yet
        if (k == i || !isLateTake(lib.items[k])) continue;
        const Behind b = behindOf(lib.items[k]);
        if (!strcasecmp(b.song, gTake.behind.song) && b.last() > above) above = b.last();
    }
    char name[app::kSampleNameLen];
    const int n = lib.takeName(gTake.behind.song, i, above, name, again ? gTake.behind.last() : 0);
    if (!n) return false;
    gTake.behind.had(n);
    memset(it.name, 0, sizeof it.name);
    strcpy(it.name, name);
    strcpy(gTake.path, "REC/");
    strcat(gTake.path, name);
    strcat(gTake.path, ".wav");
    return true;
}
void takeFile(char (&path)[40]) {
    strcpy(path, "Sample/");
    strcat(path, gTake.path);
}
}   // namespace

bool Card::takeGoes() const { return gTake.step != TakeJob::Idle; }

// The item has its name and path from here on, so that a song kept meanwhile names the file.
bool Card::beginTake(SampleLib& lib, int i) {
    SampleItem& it = lib.items[i];
    lateTriedAt_ = restarts_;
    saveError_ = -1;   // see writeProblem()
    // the check may take seconds: takeSome waits for it
    if (gExportOpen || (checked_ || readOnly_ ? !beginWrite() : !mounted() || locked_)) return false;
    saveError_ = 0;
    stopCopy();
    gTake = TakeJob{};
    gTake.step = TakeJob::Open;
    gTake.lib = &lib;
    gTake.item = i;
    gTake.restarts = restarts_;
    memcpy(gTake.was, it.name, kLateName);
    gTake.behind = behindOf(it);
    gTake.path = gTake.own;
    if (!numberTake(i, true)) {   // it stays as it is
        gTake.step = TakeJob::Idle;
        saveError_ = 102;
        return false;
    }
    if (char* room = pathRoom(sizeof(gTake.own))) gTake.path = strcpy(room, gTake.own);
    it.path = gTake.path;
    return true;
}

// It stays in memory only.
void Card::letGoTake(int why) {
    if (!takeGoes()) return;
    SampleItem& it = gTake.lib->items[gTake.item];
    if (gTake.volume == gVolume && mounted()) {
        if (gTake.open) f_close(&gExport);
        char path[40];
        takeFile(path);
        if (gTake.step != TakeJob::Open) f_unlink(path);
    }
    gTake.step = TakeJob::Idle;
    it.path = nullptr;
    memset(it.name, 0, sizeof it.name);
    memcpy(it.name, gTake.was, kLateName);
    memcpy(it.name + kLateName + 1, &gTake.behind, sizeof gTake.behind);
    lateTriedAt_ = gTake.restarts;
    saveError_ = why;
}

Card::Keep Card::takeSome(bool now) {
    if (!takeGoes()) return Keep::Idle;
    SampleItem& it = gTake.lib->items[gTake.item];
    const auto fails = [this](int why) {
        letGoTake(why);
        return Keep::Failed;
    };
    if (!mounted() || readOnly_ || !it.data || (gTake.step != TakeJob::Open && gTake.volume != gVolume))
        return fails(-1);
    char path[40];
    const uint32_t bytes = (uint32_t)storage::kWavHeader + it.length * 2;
    const uint32_t left = bytes - gTake.done;
    const UINT n = left < sizeof(gBuf) ? (UINT)left : (UINT)sizeof(gBuf);
    UINT did = 0;
    switch (gTake.step) {
        case TakeJob::Open: {
            if (!checked_) {
                if (!looked_ && !now) return Keep::Idle;
                if (!beginWrite()) return fails(-1);
                if (!takeGoes()) return Keep::Failed;   // the card was started again
            }
            for (const char* d : {"Sample", kRecFolder})
                if (const FRESULT made = f_mkdir(d); made != FR_OK && made != FR_EXIST) return fails((int)made);
            takeFile(path);
            const FRESULT r = openWrite(gExport, path, FA_CREATE_NEW | FA_WRITE);
            if (r == FR_EXIST) {   // not in the list
                if (!numberTake(gTake.item, false)) return fails(102);   // too many
                return Keep::More;
            }
            if (r != FR_OK) return fails((int)r);
            gTake.volume = gVolume;
            gTake.open = true;
            gTake.step = TakeJob::Write;
            return Keep::More;
        }
        case TakeJob::Write: {
            if (n) {   // through gBuf, as the SD DMA does not reach SDRAM
                const uint32_t head = gTake.done ? 0 : (uint32_t)storage::kWavHeader;
                if (head)
                    storage::wavHeader(reinterpret_cast<uint8_t(&)[storage::kWavHeader]>(gBuf), 1, it.rate, it.length);
                memcpy(gBuf + head, reinterpret_cast<const uint8_t*>(it.data) + gTake.done + head - storage::kWavHeader,
                       n - head);
                gTake.crc = crc32(gBuf, n, gTake.crc);
                const FRESULT r = writeAll(gExport, gBuf, n, did);
                if (r != FR_OK || did != n) return fails(r != FR_OK ? (int)r : 100);   // 100: the card is full
                gTake.done += n;
                return Keep::More;
            }
            gTake.open = false;
            FRESULT r = f_close(&gExport);
            takeFile(path);
            if (r == FR_OK) r = f_open(&gExport, path, FA_READ);
            if (r != FR_OK) return fails((int)r);
            gTake.open = true;
            gTake.done = 0;
            gTake.step = TakeJob::Verify;
            return Keep::More;
        }
        case TakeJob::Verify: {
            const bool read = f_read(&gExport, gBuf, n, &did) == FR_OK && did == n;
            gTake.seen = crc32(gBuf, did, gTake.seen);
            gTake.done += did;
            if (read && gTake.done < bytes) return Keep::More;
            if (!read || gTake.seen != gTake.crc || f_size(&gExport) != bytes) {
                SD_BlockWrites();   // as in fileIs
                return fails(101);   // 101: it did not read back the same
            }
            f_close(&gExport);
            gFaultStarts = 0;
            if (gTake.path == gTake.own) it.path = nullptr;
            gTake.step = TakeJob::Idle;
            return Keep::Done;
        }
        case TakeJob::Idle: break;
    }
    return Keep::Idle;
}

bool Card::finishTake() {
    Keep k;
    do k = takeSome(true);
    while (k == Keep::More);
    return k != Keep::Failed;
}

int Card::keepRecording(SampleLib& lib, uint32_t frames, uint32_t rate, const char* song) {
    if (lib.count >= kMaxSamples || !frames) return -1;
    finishTake();   // the one before
    const int i = lib.count;
    SampleItem& it = lib.items[i];
    memset(&it, 0, sizeof(it));
    it.length = frames;
    it.rate = rate;
    it.data = cache_ + cacheUsed_;
    // Its name in memory only, until keepLateTakes. Numbered, as a project finds a sample by its name.
    static int unsaved = 0;
    unsaved = unsaved % 99 + 1;
    memcpy(it.name, kLate, kLateName);
    it.name[5] = (char)('0' + unsaved / 10);
    it.name[6] = (char)('0' + unsaved % 10);
    Behind behind;
    memcpy(behind.song, song, std::min(strcspn(song, " "), sizeof behind.song - 1));
    memcpy(it.name + kLateName + 1, &behind, sizeof behind);
    it.cat = (uint8_t)lib.addCategory("REC");
    placed(it.data, frames);
    ++lib.count;
    beginTake(lib, i);
    return i;
}

bool Card::hasLateTakes(const SampleLib& lib, bool anew) const {
    if (takeGoes()) return true;
    if (anew && lateTriedAt_ == restarts_) return false;
    for (int i = firstCardSample_; i < lib.count; ++i)
        if (isLateTake(lib.items[i])) return true;
    return false;
}
int Card::keepLateTakes(SampleLib& lib) {
    int left = 0;
    bool ok = finishTake();
    for (int i = firstCardSample_; i < lib.count; ++i)
        if (isLateTake(lib.items[i]) && !(ok = ok && beginTake(lib, i) && finishTake())) ++left;
    return left;
}

namespace {
// Leaves the file at the first byte of the audio.
bool readWavHeader(FIL& f, WavFormat& w) {
    uint8_t h[40];
    UINT got;
    if (f_read(&f, h, 12, &got) != FR_OK || got != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    bool haveFmt = false;
    for (int guard = 0; guard < 32; ++guard) {
        if (f_read(&f, h, 8, &got) != FR_OK || got != 8) return false;
        const uint32_t size = core::rd32(h + 4);
        const FSIZE_t next = f_tell(&f) + size + (size & 1);
        if (next > f_size(&f) + 1 && memcmp(h, "data", 4)) return false;
        if (!memcmp(h, "fmt ", 4)) {
            const UINT n = size < sizeof(h) ? size : sizeof(h);
            if (n < 16 || f_read(&f, h, n, &got) != FR_OK || got != n) return false;
            w.format = core::rd16(h);
            w.channels = core::rd16(h + 2);
            w.rate = core::rd32(h + 4);
            w.bits = core::rd16(h + 14);
            if (w.format == 0xFFFE && n >= 26)
                w.format = core::rd16(h + 24);   // WAVE_FORMAT_EXTENSIBLE: the sub-format
            haveFmt = true;
            if (f_lseek(&f, next) != FR_OK) return false;
        } else if (!memcmp(h, "data", 4)) {
            w.dataBytes = size;
            // PCM 8/16/24/32 or float 32, 1..8 channels
            return haveFmt && w.channels >= 1 && w.channels <= 8 && w.rate >= 4000 && w.rate <= 192000 &&
                (((w.format == 1) && (w.bits == 8 || w.bits == 16 || w.bits == 24 || w.bits == 32)) ||
                 (w.format == 3 && w.bits == 32));
        } else {
            if (f_lseek(&f, next) != FR_OK) return false;
        }
    }
    return false;
}
}   // namespace

bool Card::reading() const { return gRead.item >= 0; }

namespace {
struct FileCopy {
    bool on = false, reads = false;   // reads: back
    bool from = false;   // gSample is its file; a sample's read may take it
    bool stopped = false;   // what it wrote is still on the card
    uint32_t volume = 0, size = 0, done = 0, crc = 0, seen = 0;
} gCopy;
// An export and a take need gExport: the copy begins anew after them.
void stopCopy() {
    if (!gCopy.on) return;
    const uint32_t volume = gCopy.volume;
    if (volume == gVolume) {
        f_close(&gExport);
        if (gCopy.from) f_close(&gSample);
    }
    gCopy = {};
    gCopy.stopped = true;
    gCopy.volume = volume;
}
// Whether the folder's TAGS.TXT has a line for the file: a copy elsewhere would lose its root and level.
bool tagged(const char* file) {
    const char* const slash = strrchr(file, '/');
    if (!slash || slash - file >= (int)kSamplePath) return false;
    char path[kSamplePath + sizeof("/TAGS.TXT")];
    memcpy(path, file, (size_t)(slash - file));
    strcpy(path + (slash - file), "/TAGS.TXT");
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
    const char* const name = slash + 1;
    int same = 0;   // of its letters, from the line's start; -1: another name
    bool is = false;
    for (UINT got = 1; got && !is && f_read(&gFile, gBuf, sizeof gBuf, &got) == FR_OK;)
        for (UINT i = 0; i < got && !is; ++i) {
            const char c = (char)gBuf[i];
            if (c == '\n') same = 0;
            else if (same >= 0) {
                is = !name[same] && c == '\t';
                same = name[same] && lower(c) == lower(name[same]) ? same + 1 : -1;
            }
        }
    f_close(&gFile);
    return is;
}
}   // namespace

app::FilesRead Card::copySome(const char* from, const char* to, int& done) {
    const Timed timed(CardCall::Copies);
    using app::FilesRead;
    const auto ends = [&](FilesRead r) {
        if (r != FilesRead::Whole) stopCopy();
        if (gCopy.stopped && mounted() && gCopy.volume == gVolume) f_unlink(to);   // never on another card
        gCopy = {};
        return r;
    };
    if (!from) return ends(FilesRead::Failed);
    if (gCopy.stopped) ends(FilesRead::More);
    if (!gCopy.on) {
        done = 0;
        if (gExportOpen || takeGoes() || (mounted() && !checked_ && !looked_)) return FilesRead::More;
        if (!beginWrite()) return FilesRead::Failed;
        if (tagged(from)) {
            gWhy = app::Toast::TagsNameIt;
            return FilesRead::Failed;
        }
        FRESULT r = openWrite(gExport, to, FA_CREATE_NEW | FA_WRITE);
        if (r == FR_EXIST) {
            r = f_open(&gExport, to, FA_WRITE);
            if (r != FR_OK || f_size(&gExport)) {   // an empty one is what a copy cut off leaves
                if (r == FR_OK) f_close(&gExport);
                gWhy = app::Toast::FileNameTaken;
                return FilesRead::Failed;
            }
        }
        if (r != FR_OK) return FilesRead::Failed;
        gCopy.on = true;
        gCopy.volume = gVolume;
        return FilesRead::More;
    }
    if (!mounted() || readOnly_ || gCopy.volume != gVolume) return ends(FilesRead::Failed);
    if (reading()) return FilesRead::More;
    if (!gCopy.reads && !gCopy.from) {
        if (f_open(&gSample, from, FA_READ) != FR_OK) return ends(FilesRead::Failed);
        gCopy.from = true;
        gCopy.size = (uint32_t)f_size(&gSample);
        if (f_lseek(&gSample, gCopy.done) != FR_OK) return ends(FilesRead::Failed);
    }
    for (const uint32_t at = HAL_GetTick(); HAL_GetTick() - at < kReadMs;) {
        UINT got = 0;
        FIL& f = gCopy.reads ? gExport : gSample;
        if (f_read(&f, gBuf, sizeof gBuf, &got) != FR_OK) return ends(FilesRead::Failed);
        uint32_t& sum = gCopy.reads ? gCopy.seen : gCopy.crc;
        sum = crc32(gBuf, got, sum);
        gCopy.done += got;
        if (!gCopy.reads && got && !writeAll(gExport, gBuf, got)) return ends(FilesRead::Failed);
        if (got) continue;
        if (gCopy.reads) {
            if (gCopy.done != gCopy.size || gCopy.seen != gCopy.crc) {
                SD_BlockWrites();   // as in fileIs
                return ends(FilesRead::Failed);
            }
            f_close(&gExport);
            return ends(FilesRead::Whole);
        }
        f_close(&gSample);
        gCopy.from = false;
        const bool whole = f_close(&gExport) == FR_OK && gCopy.done == gCopy.size;
        if (f_open(&gExport, to, FA_READ) != FR_OK || !whole) return ends(FilesRead::Failed);
        gCopy.reads = true;
        gCopy.done = 0;
    }
    const uint32_t half = gCopy.size / 50 + 1;
    done = (int)(gCopy.done / half) + (gCopy.reads ? 50 : 0);
    return FilesRead::More;
}

void Card::dropRead() {
    if (gCopy.from) f_close(&gSample);
    gCopy.from = false;
    if (gRead.item < 0) return;
    gRead.item = -1;
    f_close(&gSample);
}

Card::Load Card::beginRead(const SampleLib& lib, int i, int16_t* out, size_t capacity, bool cut) {
    dropRead();
    if (!mounted()) return Load::NoCard;
    const auto open = [&](const char* root) {
        char path[300];
        strcpy(path, root);
        strncat(path, lib.items[i].path, sizeof(path) - strlen(path) - 1);
        return f_open(&gSample, path, FA_READ) == FR_OK;
    };
    // what joined the list after the start may be in either place, or anywhere ("/")
    const bool shipped = isShipped(lib.items[i].path);
    const bool away = lib.items[i].path[0] == '/';
    if (away ? !open("")
             : !open(shipped ? kShippedSamples : "Sample/") && (shipped || !mounted() || !open(kShippedSamples)))
        return mounted() ? Load::Bad : Load::NoCard;
    gRead = SampleRead{};
    WavFormat& w = gRead.w;
    Load result = readWavHeader(gSample, w) ? Load::Ok : Load::Bad;
    uint32_t frames = result == Load::Ok ? w.dataBytes / (w.bits / 8u * w.channels) : 0;
    if (frames > 120u * w.rate) frames = 120u * w.rate;   // at most 120 s
    if (result == Load::Ok && frames < 2) result = Load::Bad;
    if (result == Load::Ok && frames > capacity) {
        if (cut) frames = (uint32_t)capacity;
        else {
            refused_ = frames;
            result = Load::Full;
        }
    }
    if (result != Load::Ok) {
        f_close(&gSample);
        return result;
    }
    gRead.item = i;
    gRead.cut = cut;
    gRead.volume = gVolume;
    gRead.shows = lib.shows;
    gRead.out = out;
    gRead.frames = frames;
    return Load::More;
}

Card::Load Card::readMore() {
    const uint32_t from = HAL_GetTick(), t0 = ioNow();
    if (!mounted() || gRead.volume != gVolume) {
        dropRead();
        return Load::NoCard;
    }
    const WavFormat& w = gRead.w;
    const uint32_t bytesPerSample = w.bits / 8, frameBytes = bytesPerSample * w.channels;
    const uint32_t perRead = (uint32_t)(sizeof(gBuf) / frameBytes);
    do {
        const uint32_t left = gRead.frames - gRead.done, n = left < perRead ? left : perRead;
        UINT got;
        if (f_read(&gSample, gBuf, n * frameBytes, &got) != FR_OK || got != n * frameBytes) {
            dropRead();
            return mounted() ? Load::Bad : Load::NoCard;
        }
        for (uint32_t f = 0; f < n; ++f) {
            int32_t sum = 0;
            for (uint32_t c = 0; c < w.channels; ++c) {
                const uint8_t* p = gBuf + f * frameBytes + c * bytesPerSample;
                int32_t v;
                if (w.format == 3) {
                    float x;
                    memcpy(&x, p, 4);
                    x = x > 1 ? 1 : x < -1 ? -1 : x;
                    v = (int32_t)(x * 32767.0f);
                } else if (bytesPerSample == 1) v = ((int32_t)p[0] - 128) << 8;
                else if (bytesPerSample == 2) v = (int16_t)core::rd16(p);
                else if (bytesPerSample == 3)
                    v = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 16;
                else v = (int32_t)core::rd32(p) >> 16;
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

// For the audio interrupt: the length and rate first, the pointer last.
static void publish(SampleItem& it, const int16_t* data, uint32_t frames, uint32_t rate, bool partial = false) {
    it.data = nullptr;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    it.partial = partial;
    it.gone = 0;
    it.length = frames;
    it.rate = rate;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    it.data = data;
    it.standIn = 0;
}

Card::Load Card::ensureLoaded(SampleLib& lib, int i) {
    Load r;
    do r = loadSome(lib, i);
    while (r == Load::More);
    return r;
}

Card::Load Card::loadSome(SampleLib& lib, int i) {
    if (i < 0 || i >= lib.count) return Load::Bad;
    SampleItem& it = lib.items[i];
    const bool inAudition = audition_ && it.data >= audition_ && it.data < audition_ + 2 * auditionFrames_;
    if (it.data && !inAudition) return Load::Ok;
    if (!it.path) return Load::Bad;
    if (it.bad) return Load::Bad;
    allocate();
    refused_ = 0;
    if (lent_) return Load::Full;   // a recording is in the free memory
    const bool onItsWay = gRead.item == i && !gRead.cut;
    size_t room = 0;
    int16_t* out = nullptr;
    if (!onItsWay) {
        dropRead();   // its place is free again
        out = place(room);
    }
    if (inAudition && !it.partial && !it.untagged) {
        if (it.length > room) {
            refused_ = it.length;
            return Load::Full;
        }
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
    if (auditionItem_ == i) auditionItem_ = -1;
    placed(gRead.out, gRead.frames);
    if (it.untagged) {
        it.untagged = 0;
        for (const char* root : {kShippedSamples, "Sample/", ""}) {
            if ((it.path[0] == '/') != !*root) continue;
            char folder[kFolderPath] = "";
            strcpy(folder, root);
            strncat(folder, it.path, sizeof(folder) - strlen(folder) - 1);
            *strrchr(folder, '/') = 0;
            readTags(lib, i, i + 1, folder, paths_ + pathsCap_);
        }
    }
    return Load::Ok;
}

Card::Load Card::auditionSome(SampleLib& lib, int i) {
    if (!lib.plays(i)) return Load::Bad;
    SampleItem& it = lib.items[i];
    if (it.data) {
        if (audition_ && it.data >= audition_ && it.data < audition_ + 2 * auditionFrames_)
            auditionHalf_ = it.data < audition_ + auditionFrames_;
        return Load::Ok;
    }
    if (!it.path || it.bad) return Load::Bad;
    allocate();
    if (!audition_) return Load::Full;
    if (gRead.item != i || !gRead.cut || (i >= kMaxSamples && gRead.shows != lib.shows)) {
        int16_t* buf = audition_ + auditionHalf_ * auditionFrames_;
        const Load r = beginRead(lib, i, buf, auditionFrames_, true);
        if (r == Load::Bad) it.bad = 1;
        if (r != Load::More) return r;
        for (int k = firstCardSample_; k < kMaxSamples + app::kShownSamples; ++k) {
            if (k == lib.count) k = kMaxSamples;
            if (lib.items[k].data >= buf && lib.items[k].data < buf + auditionFrames_) {
                lib.items[k].data = nullptr;
                __atomic_signal_fence(__ATOMIC_SEQ_CST);
            }
        }
        auditionTook_ = true;
        return r;
    }
    const Load r = readMore();
    if (r == Load::Bad) it.bad = 1;
    if (r != Load::Ok) return r;
    // one exactly 3 s long counts as cut: read again, harmlessly
    publish(it, gRead.out, gRead.frames, gRead.w.rate, gRead.frames == auditionFrames_);
    auditionHalf_ ^= 1;
    auditionItem_ = i;
    return Load::Ok;
}

bool Card::auditionTook(const int16_t*& lo, const int16_t*& hi) {
    if (!auditionTook_) return false;
    auditionTook_ = false;
    lo = audition_ + auditionHalf_ * auditionFrames_;
    hi = lo + auditionFrames_;
    return true;
}

int Card::auditionHolds(const SampleLib& lib, const Project& pj) const {
    if (!audition_ || (reading() && gRead.cut)) return -1;
    const int16_t* const lo = audition_ + auditionHalf_ * auditionFrames_;
    for (const app::Sound& so : pj.sounds) {
        const int i = so.params[0];
        if (core::playsSample(so.engine) && i >= 0 && i < lib.count && lib.items[i].data >= lo &&
            lib.items[i].data < lo + auditionFrames_)
            return i;
    }
    return -1;
}

// ---- FILES: the card as it is
static DIR gFolder;   // stays open over many passes, on the mount gFolderOn (0: closed)
static uint32_t gFolderOn = 0;
static FILINFO gEntry;   // good until the next call that looks through a folder

uint32_t Card::now() { return mounted() ? gVolume : 0; }

bool Card::openFolder(const char* path) {
    if (gFolderOn == gVolume && mounted()) f_closedir(&gFolder);
    gFolderOn = 0;
    if (!path || !mounted() || f_opendir(&gFolder, path) != FR_OK) return false;
    gFolderOn = gVolume;
    return true;
}

app::FilesRead Card::readFolder(app::FileRows& rows) {
    static FILINFO fi;
    const uint32_t from = HAL_GetTick();
    while (gFolderOn && gFolderOn == gVolume && f_readdir(&gFolder, &fi) == FR_OK) {
        const bool more = fi.fname[0] &&
            (computers(fi) ||
             rows.add(fi.fname,
                      fi.fattrib & AM_DIR      ? app::FileKind::Folder
                          : isWav(fi)          ? app::FileKind::Wav
                          : endsIn(fi, ".DBP") ? app::FileKind::Song
                                               : app::FileKind::Other));
        if (!more) {
            openFolder(nullptr);
            return app::FilesRead::Whole;
        }
        if (HAL_GetTick() - from >= kReadMs) return app::FilesRead::More;
    }
    openFolder(nullptr);
    return app::FilesRead::Failed;
}

bool Card::fileLook(const char* path, app::FileLook& out) {
    out = {};
    if (!mounted() || f_open(&gFile, path, FA_READ) != FR_OK) return false;
    out.bytes = (uint32_t)f_size(&gFile);
    if (WavFormat w; readWavHeader(gFile, w)) {
        out.rate = w.rate;
        out.bits = (uint8_t)w.bits;
        out.channels = (uint8_t)w.channels;
        out.frames = w.dataBytes / (w.bits / 8u * w.channels);
    }
    f_close(&gFile);
    return true;
}

int64_t Card::bytesLeft() {
    if (!mounted() || gFault != storage::CardFault::None || !(checked_ || looked_)) return -1;
    const uint32_t clusters = checked_ ? SDFatFS.free_clst : gCheck.report().freeClusters;
    return (int64_t)clusters * SDFatFS.csize * (int64_t)kSectorBytes;
}

// Scratch, marked afresh by each of its users: main loop only.
static SampleSet gPlayed;

// What stays in the cache: the project's samples, and the stand-ins its lanes play until a picked sample is loaded.
static const SampleSet& inUse(const SampleLib& lib, const Project& pj) {
    SampleSet& used = gPlayed;
    samplesUsed(pj, used, lib.count);
    for (int i = 0; i < lib.count; ++i) {
        const int other = lib.items[i].standIn;
        if (used[i] && !lib.items[i].data && other > 0 && other <= lib.count) used[other - 1] = true;
        if (isLateTake(lib.items[i])) used[i] = true;   // its only copy
    }
    if (gTake.step != TakeJob::Idle) used[gTake.item] = true;
    return used;
}

// All but the takes that no card has: each is its only copy
void Card::resetCache(SampleLib& lib) {
    dropRead();
    SampleSet& late = gPlayed;
    late.reset();
    for (int i = firstCardSample_; i < lib.count; ++i) {
        late[i] = isLateTake(lib.items[i]);
        lib.items[i].standIn = 0;
    }
    if (room_) {
        room_->lift(lib, cache_, cacheUsed_, late);
        cacheUsed_ = room_->pack(lib, cache_);
    }
    holeFrames_ = 0;
}

bool Card::canEvict(const SampleLib& lib, const Project& pj) {
    if (lent_) return false;
    const SampleSet& used = inUse(lib, pj);
    size_t kept = 0;
    for (int i = 0; i < lib.count; ++i)
        if (used[i] && lib.items[i].data >= cache_ && lib.items[i].data < cache_ + cacheUsed_)
            kept += lib.items[i].length;
    return kept < cacheUsed_;
}

bool Card::makeHole(SampleLib& lib, const Project& pj, const int16_t*& lo, const int16_t*& hi) {
    if (lent_ || !room_) return false;
    if (!gRead.cut) dropRead();   // nothing may be on its way into what moves
    const size_t at = room_->makeHole(lib, cache_, cacheUsed_, cacheFrames_ - top_, inUse(lib, pj), refused_);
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
    movedAt_ = HAL_GetTick();
}

size_t Card::topFree(const SampleLib& lib, const Project& pj, bool packed) const {
    if (lent_) return 0;
    const SampleSet& used = inUse(lib, pj);
    size_t end = 0, kept = 0;
    for (int i = 0; i < lib.count; ++i) {
        const SampleItem& it = lib.items[i];
        if (!used[i] || it.data < cache_ || it.data >= cache_ + cacheUsed_) continue;
        const size_t e = (size_t)(it.data - cache_) + it.length;
        if (e > end) end = e;
        kept += it.length;
    }
    return cacheFrames_ - (packed ? kept : end);
}

int16_t* Card::takeTop(SampleLib& lib, size_t frames, const int16_t*& lo, const int16_t*& hi) {
    if (!gRead.cut) dropRead();   // nothing may be on its way there
    holeFrames_ = 0;
    const int16_t* const edge = cache_ + (cacheFrames_ - frames);
    size_t end = 0;
    lo = hi = edge;
    for (int i = 0; i < lib.count; ++i) {
        SampleItem& it = lib.items[i];
        if (it.data < cache_ || it.data >= cache_ + cacheUsed_) continue;
        if (it.data + it.length > edge) {
            if (it.data < lo) lo = it.data;
            hi = cache_ + cacheFrames_;
            it.data = nullptr;
        } else if ((size_t)(it.data - cache_) + it.length > end) end = (size_t)(it.data - cache_) + it.length;
    }
    cacheUsed_ = end;
    top_ = frames;
    return cache_ + (cacheFrames_ - frames);
}

void Card::loadProjectSamples(SampleLib& lib, const Project& pj) {
    SampleSet& used = gPlayed;
    allocate();
    resetCache(lib);
    samplesUsed(pj, used, lib.count);
    for (int i = firstCardSample_; i < lib.count; ++i) {
        if (!used[i]) continue;
        const Load r = ensureLoaded(lib, i);
        if (r == Load::Full || r == Load::NoCard) break;   // a bad file is skipped
    }
}

namespace {
constexpr uint32_t kKeepBytes = 256u * 1024u;   // a full project is about 135 KB; a bigger one is kept at a stop
uint8_t* gKeepBytes = nullptr;
// The song as its file will hold it, in the card check's memory, unused between checks. All steps and locks are 176 KB,
// which leaves 80 KB for the samples' names. A bigger song is not saved.
constexpr uint32_t kSongRoom = kClusterMapBytes;
// through gBuf, as the SD DMA does not reach SDRAM
bool putBytes(FIL& f, const uint8_t* from, uint32_t bytes) {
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
    bool skip(size_t n) override { return f_lseek(&f, f_tell(&f) + (FSIZE_t)n) == FR_OK; }
};
// Reads 4 KB at once through gBuf, which nobody else may use meanwhile.
struct SongSource : ByteSource {
    FIL& f;
    UINT at = 0, has = 0;
    explicit SongSource(FIL& x) : f(x) {}
    bool skip(size_t n) override {
        const size_t here = has - at;
        if (n <= here) {
            at += (UINT)n;
            return true;
        }
        at = has = 0;
        return f_lseek(&f, f_tell(&f) + (FSIZE_t)(n - here)) == FR_OK;
    }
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
constexpr int kLeftSlots = kCardSlots + 1;   // LEFTn's, after the slots and the kept work
constexpr int kFileSlot = app::kFileRow;   // one file, wherever it lies: it has no .BAK
char gSongFile[app::kSamplePathMax] = "";   // its path
void slotPath(char* out, int slot, const char* ext) {
    if (slot == kCardSlots) {
        strcpy(out, ownPath("WORK"));
        strcat(out, ext);
        return;
    }
    strcpy(out, ownPath(slot > kCardSlots ? "LEFT" : "PROJ"));
    if (slot > kCardSlots) slot -= kLeftSlots;
    const size_t l = strlen(out);
    size_t at = l;
    if (slot + 1 >= 10) out[at++] = (char)('0' + (slot + 1) / 10);
    out[at++] = (char)('0' + (slot + 1) % 10);
    out[at] = 0;
    strcat(out, ext);
}

// Checks the CRC of the first `covered` bytes.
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

// A write counts by what reads back. A card that returns something else is not written to again.
bool fileIs(const char* path, uint32_t size, uint32_t crc) {
    if (fileHolds(path, size, crc, size)) {
        gFaultStarts = 0;
        return true;
    }
    SD_BlockWrites();
    return false;
}
}   // namespace

namespace {
// Read through gBuf, as the SD DMA does not reach SDRAM.
struct CardPack : storage::NpkSource {
    bool open = false;
    uint32_t volume = 0, bytes = 0;   // the mount it was opened on, and its size then
    bool openFile() {
        volume = gVolume;
        char path[40];
        open = f_open(&gPack, shipped(path, "PACKS/PRISM/BANKS.NPK"), FA_READ) == FR_OK;
        return open;
    }
    // Another size is another pack, whose banks lie elsewhere.
    bool follow() {
        if (volume == gVolume || !bytes) return open;
        if (openFile() && (uint32_t)f_size(&gPack) != bytes) {
            f_close(&gPack);
            open = false;
        }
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
}   // namespace

storage::NpkSource* Card::openBanks() {
    if (gPackSource.open) {
        f_close(&gPack);
        gPackSource.open = false;
    }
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
}   // namespace

bool Card::exportOpen(const char* folder, const char* name) {
    if (gExportOpen) return false;
    finishTake();
    stopCopy();
    if (!beginWrite()) return false;
    saveError_ = 0;
    for (const char* d : {"Export", folder}) {
        const FRESULT made = f_mkdir(d);
        if (made != FR_OK && made != FR_EXIST) {
            saveError_ = (int)made;
            return false;
        }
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
        if (r != FR_OK) {
            saveError_ = (int)r;
            return false;
        }
        strcpy(gExportPath, p.c_str());
        gExportBytes = 0;
        gExportCrc = 0;
        gExportOpen = true;
        return true;
    }
    saveError_ = 102;   // a hundred of that name
    return false;
}

const char* Card::exportedTo(bool folder) {
    if (char* slash = folder && gExportPath[0] ? strchr(gExportPath + sizeof("Export/") - 1, '/') : nullptr) *slash = 0;
    return gExportPath;
}

app::Toast Card::exportProblem() const {
    // a new folder on a full card gives DENIED
    if (saveError_ == 100 || saveError_ == FR_DENIED) return app::Toast::CardFull;
    if (saveError_ == 102) return app::Toast::TooManyFiles;
    if (saveError_ == FR_NO_PATH || saveError_ == FR_EXIST) return app::Toast::FolderNameTaken;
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
    while (n > 0) {   // the SD DMA needs the internal buffer
        const size_t c = n < sizeof(gBuf) ? n : sizeof(gBuf);
        memcpy(gBuf, d, c);
        const uint32_t past = gExportBytes >= gExportSkip ? 0 : gExportSkip - gExportBytes;
        if (c > past) gExportCrc = crc32(gBuf + past, c - past, gExportCrc);
        UINT did = 0;
        const FRESULT r = writeAll(gExport, gBuf, (UINT)c, did);
        if (r != FR_OK || did != c) {
            saveError_ = r != FR_OK ? (int)r : 100;
            return false;
        }   // 100: the card is full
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
    const bool ok =
        f_lseek(&gExport, at) == FR_OK && writeAll(gExport, gBuf, (UINT)n) && f_lseek(&gExport, gExportBytes) == FR_OK;
    if (!ok) saveError_ = 100;
    return ok;
}

bool Card::exportClose(bool keep) {
    if (!gExportOpen) return false;
    gExportOpen = false;
    const FRESULT closed = f_close(&gExport);
    if (closed != FR_OK && keep) {
        saveError_ = (int)closed;
        keep = false;
    }
    if (!keep) {
        f_unlink(gExportPath);
        return false;
    }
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
    if (ok && crc == gExportCrc) {
        gFaultStarts = 0;
        return true;
    }
    saveError_ = 101;
    f_unlink(gExportPath);
    SD_BlockWrites();
    return false;
}

namespace {
const char kShippedPresets[] = "FOLLY/PRESETS";
const char kPresets[] = "PRESETS", kIndex[] = "PRESETS/INDEX.PIX";   // under ownPath
// A preset's old bytes, until the new ones are read back. Not in the folder, whose fingerprint it would change.
const char kJournal[] = "PRESET.JNL";
struct PresetJournal {
    char name[kPresetFileMax + 1];
    uint32_t size;
    uint8_t body[kPresetMaxBytes];
    uint32_t crc;   // of everything before it
};
// The fixed date FatFs gives every file it writes (ffconf.h: no clock).
bool byTheBoard(const FILINFO& fi) {
    return fi.fdate == ((FF_NORTC_YEAR - 1980) << 9 | FF_NORTC_MON << 5 | FF_NORTC_MDAY) && fi.ftime == 0;
}
struct CardPresets : PresetStorage {
    bool indexOpen_ = false;
    // Which sounds come from /FOLLY/PRESETS, by their number, as list() last found.
    uint8_t ours_[(kPresetFactorySlots + 7) / 8] = {};
    static int slotOf(const char* name) {   // 0: no number, or not the factory's
        int id = 0;
        // an id has 16 bits
        for (; *name >= '0' && *name <= '9' && id < 1 << 16; ++name) id = id * 10 + (*name - '0');
        return presetFactorySlot(id);
    }
    bool isOurs(int slot) const { return ours_[slot >> 3] >> (slot & 7) & 1; }
    // A player's file with a number that is in /FOLLY is an older release's, and skipped, unless the board wrote it:
    // older builds let a player save over a library sound.
    enum class Pass : uint8_t { Number, Theirs, Ours };
    bool list(void (*fn)(void*, const char*, uint32_t, uint32_t), void* ctx) override {
        static DIR dir;
        if (!card.mounted()) return false;
        memset(ours_, 0, sizeof ours_);
        for (const Pass pass : {Pass::Number, Pass::Theirs, Pass::Ours}) {
            const bool theirs = pass == Pass::Theirs;
            if (!theirs && !gShipped) continue;
            FRESULT r = f_opendir(&dir, theirs ? ownPath(kPresets) : kShippedPresets);
            if (r == FR_NO_PATH) continue;   // never saved to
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
                if (isOurs(slot) != theirs)
                    fn(ctx, fi.fname, (uint32_t)fi.fsize, ((uint32_t)fi.fdate << 16) | fi.ftime);
            }
            f_closedir(&dir);
            if (r != FR_OK) return false;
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
        if (offset == 0) {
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
        // empty: a new file that was cut short, see writeFile
        return card.mounted() && f_stat(path, &fi) == FR_OK && fi.fsize != 0;
    }
    // A new file is removed if it does not read back. A replace first puts the old bytes in the journal, then writes
    // over the file: a power cut leaves one of the two whole, and finishPresetReplace() sorts it out.
    bool writeFile(const char* name, const uint8_t* buf, size_t n) override {
        char path[64];
        pathOf(path, name);
        if (!card.beginWrite()) return false;
        FILINFO fi;
        FRESULT st = f_stat(path, &fi);
        if (st != FR_OK && st != FR_NO_FILE && st != FR_NO_PATH) return false;
        if (st == FR_OK && fi.fsize == 0) {   // cut before its first byte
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
            f_unlink(ownPath(kJournal));   // nothing was replaced
            return false;
        }
        if (openWrite(gFile, path, FA_OPEN_EXISTING | FA_WRITE) != FR_OK) return false;
        ok = writeAll(gFile, buf, (UINT)n) && f_truncate(&gFile) == FR_OK;
        ok = (f_close(&gFile) == FR_OK) && ok && fileIs(path, (uint32_t)n, crc);
        if (ok) return f_unlink(ownPath(kJournal)) == FR_OK;
        return false;   // the journal stays: the next start restores the old preset
    }
    bool removeFile(const char* name) override {
        char path[64];
        pathOf(path, name);
        return card.beginWrite() && f_unlink(path) == FR_OK;
    }
    bool writeIndex(size_t offset, const uint8_t* buf, size_t len) override {
        // a start leaves the card as it is: the index goes with a save, or by keepIndex
        if (!card.writesCleared()) return false;
        // one open for all of it: each searches the folder
        if (offset == 0) {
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
}   // namespace

app::PresetStorage& Card::presets() { return gPresets; }

bool Card::keepIndex() {
    if (indexTried_ || !(looked_ || checked_) || !app::presetsIndexWanted()) return false;
    indexTried_ = true;
    // not worth restarting a card for
    if (!mounted() || readOnly_ || gFault != storage::CardFault::None) return false;
    // The last room is for songs: both files of the kept work, and the index itself.
    constexpr uint64_t kRoom = 2 * kKeepBytes + kPresetIndexHeader + kPresetCap * kPresetIndexEntry;
    if (beginWrite() && (uint64_t)SDFatFS.free_clst * SDFatFS.csize * kSectorBytes >= kRoom) app::presetsWriteIndex();
    gWhy = app::Toast::None;   // nobody asked for it
    return true;
}

void Card::finishPresetReplace() {
    FILINFO fi;
    if (f_stat(ownPath(kJournal), &fi) != FR_OK) return;
    static PresetJournal j;
    UINT got = 0;
    bool whole = fi.fsize == sizeof(j) && f_open(&gFile, ownPath(kJournal), FA_READ) == FR_OK;
    if (whole) {
        whole = f_read(&gFile, &j, sizeof(j), &got) == FR_OK && got == sizeof(j) &&
            j.crc == crc32(&j, offsetof(PresetJournal, crc)) && app::presetSizeOk(j.size);
        f_close(&gFile);
    }
    if (!beginWrite()) return;
    if (whole) {
        j.name[kPresetFileMax] = 0;
        char path[64];
        strcpy(path, ownPath(kPresets));   // nothing is ever saved into /FOLLY
        strcat(path, "/");
        strcat(path, j.name);
        static uint8_t now[kPresetMaxBytes + 1];
        static PresetRecord r;
        const FRESULT there = f_open(&gFile, path, FA_READ);
        bool newOk = there == FR_OK;
        if (newOk) {
            newOk = f_read(&gFile, now, sizeof(now), &got) == FR_OK && got <= (UINT)kPresetMaxBytes;
            f_close(&gFile);
        }
        // no file: the player deleted it since
        if (there != FR_NO_FILE && (!newOk || parsePresetFile(now, got, r) != PresetParse::Ok)) {
            if (openWrite(gFile, path, FA_OPEN_ALWAYS | FA_WRITE) != FR_OK) return;
            const bool wrote = writeAll(gFile, j.body, (UINT)j.size) && f_truncate(&gFile) == FR_OK;
            if (f_close(&gFile) != FR_OK || !wrote || !fileIs(path, j.size, crc32(j.body, j.size))) return;
        }
    }
    f_unlink(ownPath(kJournal));
}

// 0: not bdNNNNN.nbd.
constexpr int kIdDigits = 5;
static core::UnitId backdropId(const char* f) {
    if (strlen(f) != 11 || (f[0] | 32) != 'b' || (f[1] | 32) != 'd' || f[7] != '.' || (f[8] | 32) != 'n' ||
        (f[9] | 32) != 'b' || (f[10] | 32) != 'd')
        return core::kNoUnit;
    uint32_t id = 0;
    for (int i = 2; i < 2 + kIdDigits; ++i) {
        if (f[i] < '0' || f[i] > '9') return core::kNoUnit;
        id = id * 10 + (uint32_t)(f[i] - '0');
    }
    return id > 0xFFFF ? core::kNoUnit : (core::UnitId)id;
}

namespace {
constexpr char kShippedKits[] = "FOLLY/KITS/";
constexpr int kKitNameMax = 40;   // a longer one is skipped
bool kitFile(const FILINFO& fi) {
    const size_t n = strlen(fi.fname);
    if ((fi.fattrib & AM_DIR) || computers(fi) || n < 5 || n >= (size_t)kKitNameMax) return false;
    const char* e = fi.fname + n - 4;
    return e[0] == '.' && (e[1] | 0x20) == 'k' && (e[2] | 0x20) == 'i' && (e[3] | 0x20) == 't';
}
constexpr char kKit[] = ".KIT", kFreshKit[] = ".NEW";
void kitPath(char* path, const char* name, const char* ext = kKit) {
    strcpy(path, ownPath("KITS/"));
    strncat(path, name, sizeof(app::Kit::name) - 1);
    strcat(path, ext);
}
bool kitWhole(const char* path) {   // by its header
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    FileSource src(gFile);
    app::ProjectHeader h;
    bool ok = readHeader(src, h) && f_size(&gFile) == h.size;
    uint32_t crc = 0;
    for (UINT got = 1; ok && got; crc = crc32(gBuf, got, crc)) ok = f_read(&gFile, gBuf, sizeof(gBuf), &got) == FR_OK;
    f_close(&gFile);
    return ok && crc == h.crc;
}
bool kitNamed(const char* file, const char* name) {   // FAT names match in any case
    const size_t n = strnlen(name, sizeof(app::Kit::name));
    if (strlen(file) != n + 4) return false;
    for (size_t i = 0; i < n; ++i)
        if ((file[i] ^ name[i]) & ~((file[i] | 0x20) >= 'a' && (file[i] | 0x20) <= 'z' ? 0x20 : 0)) return false;
    return true;
}
}   // namespace

namespace {
struct KitFile {
    char name[kKitNameMax];
    bool ours, board;
};   // ours: from /FOLLY
// 3 KB of SDRAM, taken at start-up
struct {
    KitFile* files = nullptr;
    int n = 0, at = 0, skipped = 0;
} gKitRead;
}   // namespace

void Card::beginKits(app::KitBank& bank) {
    bank.clear();
    gKitRead.n = gKitRead.at = gKitRead.skipped = 0;
    if (!mounted()) return;
    // Sorted, so which ones load does not depend on the directory's order.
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
            if (at < n && !strcmp(names[at].name, fi.fname)) continue;   // an older release's copy
            if (at == cap::kKitBank) {
                ++gKitRead.skipped;
                continue;
            }
            if (n == cap::kKitBank) {
                --n;
                ++gKitRead.skipped;
            }
            memmove(&names[at + 1], &names[at], (size_t)(n - at) * sizeof names[0]);
            strcpy(names[at].name, fi.fname);
            names[at].ours = ours;
            names[at].board = !ours && byTheBoard(fi);
            ++n;
        }
        f_closedir(&dir);
    }
}

bool Card::readKit(app::KitBank& bank, app::Project& scratch, app::SampleLib& lib) {
    if (gKitRead.at >= gKitRead.n) return false;
    if (!mounted()) return true;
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
    if (!ok && file.board) {   // the power went during saveKit
        strcpy(path + strlen(path) - strlen(kKit), kFreshKit);
        ok = read();
    }
    // Written by the board under the kit's name: the player may replace or delete it.
    if (ok) bank.add(file.board && kitNamed(file.name, kit->name));
    else ++gKitRead.skipped;
    return gKitRead.at < gKitRead.n;
}

int Card::kitsSkipped() const { return gKitRead.skipped; }

// The kit goes to <name>.NEW first, then over the old one: never a rename (docs/STORAGE.md). readKit takes the .NEW
// when the kit does not read, and a whole .NEW may be the only copy, so it must stay until the kit is written.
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
    if (!kitWhole(fresh) && !put(fresh)) {
        f_unlink(fresh);
        return false;
    }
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
    constexpr UINT kMax = 8192;
    const UINT size = f_size(&gFile) < kMax ? (UINT)f_size(&gFile) : kMax;
    char* text = new char[size + 1];   // read once, before the samples take the rest: SDRAM is never given back
    UINT got = 0;
    const bool ok = f_read(&gFile, text, size, &got) == FR_OK;
    f_close(&gFile);
    const int n = ok ? alts.parse(text, got, skipped) : 0;
    delete[] text;
    return n;
}

namespace {
constexpr int kPhrasePathMax = 96;   // a longer one is skipped
enum PhraseFileKind { PF_NONE, PF_MIDI, PF_NATIVE };
PhraseFileKind phraseFile(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot) return PF_NONE;
    char e[6] = {};
    for (int i = 0; i < 5 && dot[1 + i]; ++i) e[i] = (char)(dot[1 + i] & ~0x20);
    return !strcmp(e, "MID") || !strcmp(e, "MIDI") ? PF_MIDI : !strcmp(e, "PHR") ? PF_NATIVE : PF_NONE;
}
int byText(const void* a, const void* b) { return strcmp(static_cast<const char*>(a), static_cast<const char*>(b)); }

// About 31 KB, taken at start-up.
struct PhraseRead {
    char paths[cap::kPhraseBank][kPhrasePathMax];
    uint8_t file[cap::kPhraseFileBytes];
    app::Phrase got[app::kMidiPhrasesMax];
};
PhraseRead* gPhraseRead = nullptr;

// Another key changes the bank from the first .MID on.
struct PhraseJob {
    struct Place {
        int file = 0, bank = 0, skipped = 0;
        uint16_t id = app::kCardPhraseId0;
    } at, midi;
    bool hasMidi = false;   // `midi` has been passed
    bool listed = false;
    int files = 0, listSkipped = 0, first = 0;   // first: what the bank held before the card's
    int key = 0, scale = 0;
    uint32_t volume = 0;
} gPhraseJob;

// Sorted: a card's phrases get the same ids at every start.
void listPhrases() {
    PhraseJob& job = gPhraseJob;
    char(*paths)[kPhrasePathMax] = gPhraseRead->paths;
    int n = 0, skip = 0;
    static DIR dir, sub;
    FILINFO fi;
    for (const char* from : {"FOLLY/PHRASES/", "PHRASES/"}) {
        if (f_opendir(&dir, from) != FR_OK) continue;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
            char at[kPhrasePathMax];
            if (computers(fi)) continue;
            if (strlen(fi.fname) + strlen(from) + 1 >= sizeof at) {
                ++skip;
                continue;
            }
            strcpy(at, from);
            strcat(at, fi.fname);
            if (!(fi.fattrib & AM_DIR)) {
                if (!phraseFile(fi.fname)) continue;
                if (n < cap::kPhraseBank) strcpy(paths[n++], at);
                else ++skip;
                continue;
            }
            if (gShipped && !strcasecmp(at, "PHRASES/FACTORY")) continue;   // an older release's
            if (f_opendir(&sub, at) != FR_OK) continue;
            FILINFO fj;
            while (f_readdir(&sub, &fj) == FR_OK && fj.fname[0]) {
                if ((fj.fattrib & AM_DIR) || computers(fj) || !phraseFile(fj.fname)) continue;
                if (n == cap::kPhraseBank || strlen(at) + 1 + strlen(fj.fname) >= (size_t)kPhrasePathMax) {
                    ++skip;
                    continue;
                }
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
}   // namespace

void Card::allocateOnce() {
    if (gCheckMap) return;
    static_assert(kClusterMapBytes <= app::kWorkroom);
    gCheckMap = app::workroom();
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
    if (mounted() && (!job.listed || job.volume != gVolume)) {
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

void Card::readPhrases(app::PhraseBank& bank, app::Project& scratch) {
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
    const auto add = [&](const app::Phrase& ph, const app::PhraseChords* chords) {
        if (!bank.add(ph, chords)) ++job.at.skipped;
    };
    const auto read = [&] {
        if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
        if (!midi) {
            SongSource src(gFile);
            const bool ok = app::readProject(src, scratch, scratch);
            f_close(&gFile);
            if (!ok) return false;
            for (app::Phrase& ph : scratch.phrases) {   // each keeps its id unless the bank has it
                if (!ph.id) continue;
                if (bank.find(ph.id) >= 0) ph.id = (uint16_t)(job.at.id + made++);
                add(ph, nullptr);
            }
            return true;
        }
        uint8_t* buf = gPhraseRead->file;
        app::Phrase* got = gPhraseRead->got;
        UINT len = 0;
        const bool whole = f_size(&gFile) <= (FSIZE_t)cap::kPhraseFileBytes &&
            f_read(&gFile, buf, cap::kPhraseFileBytes, &len) == FR_OK;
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
// SDRAM is never given back: a block is taken only for a file whose header fits its size, and one whose file still
// fails is kept in `spare`.
bool readNbd(const char* path, bool figures, gfx::Backdrop& bd, uint8_t*& spare, size_t& spareBytes) {
    const bool opened = f_open(&gFile, path, FA_READ) == FR_OK;
    bool ok = opened;
    const size_t bytes = ok ? (size_t)f_size(&gFile) : 0;
    UINT first = (UINT)(bytes > sizeof(gBuf) ? sizeof(gBuf) : bytes), got = 0;
    ok = ok && bytes >= gfx::kBackdropHeader && bytes <= gfx::kBackdropFileMax &&
        f_read(&gFile, gBuf, first, &got) == FR_OK && got == first;
    if (ok) {
        const int art = gBuf[4], left = gBuf[6] | gBuf[7] << 8, w = gBuf[8] | gBuf[9] << 8,
                  h = gBuf[10] | gBuf[11] << 8;
        ok = memcmp(gBuf, "NBD1", 4) == 0 && art && w * art == gfx::kWidth && h * art == gfx::kHeight &&
            left < (figures ? h : 1) && bytes == gfx::kBackdropHeader + (size_t)w * (size_t)(h - left) / 2;
    }
    uint8_t* block = nullptr;
    size_t room = bytes;
    if (ok) {
        if (spare && spareBytes >= bytes) {
            block = spare;
            room = spareBytes;
            spare = nullptr;
        } else block = new uint8_t[bytes];   // kept until the board restarts
        memcpy(block, gBuf, first);
    }
    for (size_t at = first; ok && at < bytes;) {   // the SD DMA needs the internal buffer
        const UINT want = (UINT)(bytes - at > sizeof(gBuf) ? sizeof(gBuf) : bytes - at);
        ok = f_read(&gFile, gBuf, want, &got) == FR_OK && got == want;
        if (ok) memcpy(block + at, gBuf, got);
        at += want;
    }
    if (opened) f_close(&gFile);
    if (ok && gfx::Backdrop::parse(block, bytes, bd)) return true;
    if (block && (!spare || room > spareBytes)) {   // keep the larger block
        delete[] spare;   // a no-op on the board's SDRAM
        spare = block;
        spareBytes = room;
    } else {
        delete[] block;
    }
    return false;
}
}   // namespace

int Card::loadBackdrops(gfx::BackdropShelf& shelf) {
    shelf = gfx::BackdropShelf{};
    if (!mounted()) return 0;
    static DIR dir;
    char path[24];
    if (f_opendir(&dir, shipped(path, "BD")) != FR_OK) return 0;
    core::UnitId ids[cap::kBackdrops];
    int n = 0;
    FILINFO fi;
    while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0]) {
        const core::UnitId id = (fi.fattrib & AM_DIR) ? core::kNoUnit : backdropId(fi.fname);
        if (id == core::kNoUnit) continue;
        int at = 0;   // the lowest kBackdrops ids
        while (at < n && ids[at] < id) ++at;
        if (at < n && ids[at] == id) continue;
        if (at == cap::kBackdrops) {
            ++shelf.skipped;
            continue;
        }
        if (n == cap::kBackdrops) {
            --n;
            ++shelf.skipped;
        }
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
        if (readNbd(path, ids[k] >= gfx::kCast, shelf.bd[shelf.count], spare, spareBytes))
            shelf.world[shelf.count++] = ids[k];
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

// Project slots: two files taken in turn, PROJn.DBP and PROJn.BAK. A save overwrites the older one and counts once it
// reads back: the newest whole file is the project, the other the fallback. Never a rename: FatFs's is two directory
// writes, and a power cut between them leaves two names on one chain. A mark after what readProject reads counts the
// saves; a file without one is older than any with one.
namespace {
struct SlotMark {
    char magic[4];
    uint32_t generation;
    uint32_t projectBytes;
    uint32_t crc;   // of the project bytes
    uint32_t markCrc;   // of the fields above: the count decides which file is the project
};
// Between the kept work's project and its mark: in one file, so they always agree.
struct WorkMark {
    char magic[4];
    int16_t slot, spare;   // spare: a Starter's place in old marks
    uint32_t bits;   // WorkPlace::bits
};
// The same for a left song: the save it was made from. Void once the slot holds another.
struct LeftMark {
    char magic[4];
    uint32_t generation, save;   // SlotFile's
};
static_assert(sizeof(LeftMark) == sizeof(WorkMark), "either one, before the mark");
WorkMark workMark(const WorkPlace& at) { return {{'W', 'O', 'R', 'K'}, at.slot, 0, at.bits()}; }
constexpr const char* kSlotExt[2] = {".DBP", ".BAK"};

struct SlotFile {
    bool whole = false;   // by its two ends
    bool marked = false;
    bool other = false;   // not empty, and not a song of ours
    bool unread = false;   // a read failed: the rest may be incomplete
    uint32_t generation = 0, projectBytes = 0, crc = 0;
    uint32_t save = 0;   // its mark's own CRC, or without a mark the file's size
    LeftMark of = {};   // of a left song
};

const char* songPath(char (&room)[40], int slot, int which) {
    if (slot == kFileSlot) return gSongFile;
    slotPath(room, slot, kSlotExt[which]);
    return room;
}

// false: the card could not say, which is not the same as no file
bool lookAt(int slot, int which, SlotFile& s) {
    s = SlotFile{};
    if (slot == kFileSlot && which) return true;
    char room[40];
    const FRESULT r = f_open(&gFile, songPath(room, slot, which), FA_READ);
    if (r == FR_NO_FILE || r == FR_NO_PATH) return true;
    if (r != FR_OK) return false;
    FileSource src(gFile);
    ProjectHeader h;
    s.whole = readHeader(src, h);
    s.other = !s.whole && f_size(&gFile) != 0;   // an empty one is ours: a save cut as it began
    SlotMark m;
    UINT got = 0;
    const FSIZE_t size = f_size(&gFile);
    s.save = (uint32_t)size;
    if (s.whole && size >= sizeof(m) && f_lseek(&gFile, size - sizeof(m)) == FR_OK &&
        f_read(&gFile, &m, sizeof(m), &got) == FR_OK && got == sizeof(m) && memcmp(m.magic, "DBGN", 4) == 0 &&
        m.projectBytes + sizeof(m) == size && m.markCrc == crc32(&m, offsetof(SlotMark, markCrc))) {
        s.marked = true;
        s.generation = m.generation;
        s.projectBytes = m.projectBytes;
        s.crc = m.crc;
        s.save = m.markCrc;
        if (slot >= kLeftSlots) {
            const uint32_t at = s.projectBytes - (uint32_t)sizeof(s.of);
            if (s.projectBytes <= sizeof(s.of) || f_lseek(&gFile, at) != FR_OK || !src.read(&s.of, sizeof(s.of)) ||
                memcmp(s.of.magic, "LEFT", 4) != 0)
                s.of = {};
        }
    }
    s.unread = f_error(&gFile) != 0;
    f_close(&gFile);
    return true;
}

// Which of the two is the project; -1: neither.
int newest(const SlotFile f[2]) {
    if (f[0].whole && (!f[1].whole || f[0].generation >= f[1].generation)) return 0;
    return f[1].whole ? 1 : -1;
}

// Both files of a slot; of a left song, those made from `save` (0: the slot's current one). False: the card failed, and
// the song found may not be the newest.
bool lookBoth(int slot, SlotFile f[2], uint32_t save = 0) {
    const auto unread = [f] { return f[0].unread || f[1].unread; };
    bool ofUnread = false;   // the slot's own save
    if (slot >= kLeftSlots && !save) {
        if (!lookAt(slot - kLeftSlots, 0, f[0]) || !lookAt(slot - kLeftSlots, 1, f[1])) return false;
        const int now = newest(f);
        if (now >= 0) save = f[now].save;
        ofUnread = unread();
    }
    for (int i = 0; i < 2; ++i) {
        if (!lookAt(slot, i, f[i])) return false;
        if (slot >= kLeftSlots && (!save || f[i].of.save != save)) f[i].whole = false;
    }
    f[0].unread = f[0].unread || ofUnread;
    return newest(f) >= 0 || !unread();
}

// A slot nobody saved to, with files in it: another firmware's songs, or a newer Folly's.
bool someoneElses(const SlotFile f[2]) { return newest(f) < 0 && (f[0].other || f[1].other); }

bool songIn(int slot, SlotInfo& out, bool before) {
    SlotFile f[2];
    out.unread = !lookBoth(slot, f);
    if (out.unread) return false;
    const int now = newest(f), which = before && now >= 0 ? 1 - now : now;
    out.other = someoneElses(f);
    if (which < 0 || !f[which].whole) return false;
    char path[40];
    slotPath(path, slot, kSlotExt[which]);
    if (f_open(&gFile, path, FA_READ) != FR_OK) return false;
    FileSource src(gFile);
    ProjectHeader h;
    const bool ok = readHeader(src, h);
    f_close(&gFile);
    if (ok) headerInfo(h, out);
    out.before = f[1 - which].whole;
    out.save = f[which].save;
    return ok;
}
}   // namespace

bool Card::slotInfo(int slot, SlotInfo& out, app::Which which) {
    const bool in = mounted(), readOnly = readOnly_;
    const bool has = in && songIn(slot, out, which == app::Which::Before);
    if (mounted() && readOnly_ == readOnly) return has;
    out.unread = true;   // maybe only an older save was read
    return false;
}

app::SongTold Card::songTells(int slot, bool left, const SampleLib& lib) {
    const Timed timed(CardCall::Tells);
    SlotFile f[2];
    if (left) slot += kLeftSlots;
    const int which = mounted() && lookBoth(slot, f) ? newest(f) : -1;
    if (which < 0) return {};
    char path[40];
    slotPath(path, slot, kSlotExt[which]);
    if (f_open(&gFile, path, FA_READ) != FR_OK) return {};
    SongSource src(gFile);
    const app::SongTold t = app::songTells(src, lib);
    f_close(&gFile);
    return t;
}

uint32_t Card::songCrc(const Project& pj, const SampleLib& lib, uint32_t* bytes) {
    checking_ = false;   // a check under way loses its map to the song: it begins again
    const uint32_t n = gCheckMap ? encodeProject(pj, gCheckMap, kSongRoom, &lib) : 0;
    if (bytes) *bytes = n;
    return n ? crc32(gCheckMap, n) : 0;
}
bool Card::slotHas(int slot, const Project& pj, const SampleLib& lib) {
    SlotFile f[2];
    uint32_t bytes = 0;
    if (!mounted() || !lookBoth(slot, f)) return false;
    const int which = newest(f);
    return which >= 0 && f[which].marked && songCrc(pj, lib, &bytes) == f[which].crc && bytes == f[which].projectBytes;
}
bool Card::saveSlot(int slot, const Project& pj, const SampleLib& lib) { return writeSlot(slot, pj, lib, nullptr); }
bool Card::keepWork(const Project& pj, const WorkPlace& at, const SampleLib& lib) {
    return writeSlot(kWorkSlot, pj, lib, &at);
}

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
}   // namespace

namespace {
// writeSlot's steps, a piece a call: main loop.
struct KeepJob {
    enum Step : uint8_t { Idle, Pack, Slot, Look, CheckCurrent, Open, Write, Verify } step = Idle;
    uint32_t bytes = 0, crc = 0, projectBytes = 0;   // projectBytes: the song's part
    uint32_t done = 0, seen = 0;   // of this step
    uint32_t volume = 0;
    SlotFile f[2];
    int slot = kCardSlots;   // or a left song's, or a slot's own
    LeftMark of = {};   // of a left song
    WorkMark at = {};   // for Pack
    const Project* pj = nullptr;
    const SampleLib* lib = nullptr;
    ProjectPack pack;
    int current = -1;
    char path[32] = "";
    bool open = false;
} gKeep;
bool gLeftOpened = false;   // beginLeft's `opened`; one left song at a time

constexpr uint32_t kSongMost = kKeepBytes - (uint32_t)(sizeof(WorkMark) + sizeof(SlotMark));
void keepPath(int which) { slotPath(gKeep.path, gKeep.slot, kSlotExt[which]); }
void closeKeep() {
    if (gKeep.open) f_close(&gKeepFile);
    gKeep.open = false;
}
bool openKeep(BYTE how) {
    gKeep.done = gKeep.seen = 0;
    return gKeep.open = f_open(&gKeepFile, gKeep.path, how) == FR_OK;
}
// False: a read failed.
bool readKeep(uint32_t upTo) {
    const UINT want = upTo - gKeep.done < sizeof(gBuf) ? (UINT)(upTo - gKeep.done) : (UINT)sizeof(gBuf);
    UINT got;
    if (f_read(&gKeepFile, gBuf, want, &got) != FR_OK || got != want) return false;
    gKeep.seen = crc32(gBuf, got, gKeep.seen);
    gKeep.done += got;
    return true;
}
}   // namespace

bool Card::beginKeep(const Project& pj, const WorkPlace& at, const SampleLib& lib, bool stays) {
    if (leftGoes_) return false;   // it has this memory, and may be the only copy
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
    gKeep.pack = ProjectPack(gKeepBytes, kSongMost);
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
void Card::packRest() {
    while (gKeep.step == KeepJob::Pack && keepSome() == Keep::More) {}
}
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
// `mark` goes after it; a left song's is known only once its slot has been looked at.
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

// `fresh`: the song is of no slot yet, and goes to slot n itself, which is empty.
void Card::beginLeft(int slot, const Project& song, const SampleLib& lib, bool fresh, bool stays, bool opened) {
    gLeftOpened = opened;
    const int to = fresh ? slot : kLeftSlots + slot;
    if (mounted() && readOnly_ && !locked_) startAfterFault();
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
bool Card::readLefts() {
    if (!leftsRead_) {
        static DIR dir;
        FILINFO fi;
        lefts_ = 0;
        char home[32];
        strcpy(home, ownPath(""));
        home[strlen(home) - 1] = 0;   // FatFs wants no slash after a folder
        if (f_opendir(&dir, home) != FR_OK) return false;
        while (f_readdir(&dir, &fi) == FR_OK && fi.fname[0])
            if (!strncmp(fi.fname, "LEFT", 4))
                if (const int n = atoi(fi.fname + 4); n > 0 && n <= kCardSlots) lefts_ |= 1u << (n - 1);
        f_closedir(&dir);
        leftsRead_ = true;
    }
    return true;
}
bool Card::hasLeft(int slot, uint32_t save) {
    if (!mounted() || !readLefts()) return false;
    SlotFile f[2];
    return (lefts_ >> slot & 1) && lookBoth(kLeftSlots + slot, f, save) && newest(f) >= 0;
}

// Call before using the kept work's files; a left song on its way is finished first.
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
    if (half && same) f_unlink(gKeep.path);
}

Card::Keep Card::keepSome() {
    if (gKeep.step == KeepJob::Idle) return Keep::Idle;
    if (gKeep.volume != gVolume || !mounted() || readOnly_) {
        letGoKeep();
        return Keep::Failed;
    }
    // a load on the bar must not hold the panel for the check
    if (leftGoes_ && !checked_ && gKeep.step != KeepJob::Pack) {
        // not More: a stop would go on asking, and the check waits for its pass to end
        if (!looked_) return Keep::Idle;
        if (!beginWrite()) {
            letGoKeep();
            return Keep::Failed;
        }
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
            // the save before, only listened to: the card has it
            if (const SlotFile& old = f[1 - newest(f)]; gLeftOpened && old.whole && old.marked &&
                old.projectBytes + sizeof(gKeep.of) == gKeep.projectBytes &&
                old.crc == crc32(gKeepBytes, old.projectBytes))
                return leftIs(app::Left::Same);
            gKeep.step = KeepJob::Look;
            break;
        }
        case KeepJob::Look:
            ok = lookBoth(gKeep.slot, gKeep.f, gKeep.of.save);
            ok = ok && !someoneElses(gKeep.f);   // the next stop reports it
            if (!ok) break;
            gKeep.current = newest(gKeep.f);
            ok = gKeep.current < 0 || gKeep.slot >= kWorkSlot;   // it had to be empty
            if (!ok) break;
            gKeep.step = KeepJob::Open;
            gKeep.crc = crc32(gKeepBytes, gKeep.projectBytes);
            // the only copy for a while has to be good all through
            if (gKeep.current >= 0 && gKeep.f[gKeep.current].marked) {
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
            if (leftGoes_ && f.whole && f.crc == gKeep.crc && f.projectBytes == gKeep.projectBytes)
                return leftIs(app::Left::Same);
            gKeep.step = KeepJob::Open;
            break;
        }
        case KeepJob::Open: {
            const SlotFile* f = gKeep.f;
            const int now = newest(f);
            // keepEarlierWork does it at the next stop
            if (!leftGoes_ && now >= 0 && !(f[now].marked && workSeen_.is(f[now].generation, f[now].crc))) {
                ok = false;
                break;
            }
            const SlotMark m = markFor((f[0].generation > f[1].generation ? f[0].generation : f[1].generation) + 1,
                                       gKeep.projectBytes, gKeep.crc);
            memcpy(gKeepBytes + gKeep.projectBytes, &m, sizeof(m));
            gKeep.bytes = gKeep.projectBytes + (uint32_t)sizeof(m);
            gKeep.crc = crc32(&m, sizeof(m), m.crc);
            keepPath(newest(f) == 0 ? 1 : 0);
            ok = openKeep(FA_CREATE_ALWAYS | FA_WRITE);
            gKeep.step = KeepJob::Write;
            break;
        }
        case KeepJob::Write: {
            const UINT n =
                gKeep.bytes - gKeep.done < sizeof(gBuf) ? (UINT)(gKeep.bytes - gKeep.done) : (UINT)sizeof(gBuf);
            if (n) {
                memcpy(gBuf, gKeepBytes + gKeep.done, n);   // the SD DMA does not reach SDRAM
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
            SD_BlockWrites();   // as in fileIs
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

// newest(), with the file it names read to the end first: one whose CRC is wrong is no longer `whole`.
static int newestRead(int slot, SlotFile f[2]) {
    const int i = newest(f);
    if (i < 0 || !f[i].marked) return i;
    char path[40];
    slotPath(path, slot, kSlotExt[i]);
    f[i].whole = fileHolds(path, f[i].projectBytes + sizeof(SlotMark), f[i].crc, f[i].projectBytes);
    return newest(f);
}

// The song in gCheckMap and its mark.
static bool putSong(const char* path, const SlotMark& m) {
    if (openWrite(gFile, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
    memcpy(gCheckMap + m.projectBytes, &m, sizeof(m));
    const uint32_t bytes = m.projectBytes + (uint32_t)sizeof(m);
    bool ok = putBytes(gFile, gCheckMap, bytes);
    ok = (f_close(&gFile) == FR_OK) && ok && fileIs(path, bytes, crc32(&m, sizeof(m), m.crc));
    if (!ok) f_unlink(path);
    return ok;
}

bool Card::writeSlot(int slot, const Project& pj, const SampleLib& lib, const WorkPlace* at) {
    if (slot == kWorkSlot || (leftGoes_ && gKeep.slot == slot)) dropKeep();
    if (!beginWrite() || !gCheckMap) return false;
    // after the check, which uses this memory
    uint32_t bytes = encodeProject(pj, gCheckMap, kSongRoom - (uint32_t)(sizeof(WorkMark) + sizeof(SlotMark)), &lib);
    if (!bytes) return false;
    if (at) {
        const WorkMark w = workMark(*at);
        memcpy(gCheckMap + bytes, &w, sizeof(w));
        bytes += (uint32_t)sizeof(w);
    }
    SlotFile f[2];
    if (!lookBoth(slot, f)) return false;
    if (someoneElses(f)) {
        gWhy = Toast::SlotNotOurs;
        return false;
    }
    // the file about to be the only copy; one that is bad is the one to overwrite
    const int current = newestRead(slot, f);
    uint32_t latest = f[0].generation > f[1].generation ? f[0].generation : f[1].generation;
    const uint32_t crc = crc32(gCheckMap, bytes);
    // UNDO of a delete must give back the very save it was (same generation), so its left song counts again
    if (current < 0 && slot < kCardSlots) {
        SlotFile l;
        for (int i = 0; i < 2; ++i)
            if (lookAt(kLeftSlots + slot, i, l) && l.of.generation > latest &&
                markFor(l.of.generation, bytes, crc).markCrc == l.of.save)
                latest = l.of.generation - 1;
    }
    if (at && current >= 0 && !(f[current].marked && workSeen_.is(f[current].generation, f[current].crc)) &&
        !keepEarlierWork(current))
        return false;
    char path[40];
    slotPath(path, slot, kSlotExt[current == 0 ? 1 : 0]);
    const SlotMark m = markFor(latest + 1, bytes, crc);
    if (!putSong(path, m)) return false;   // the old project still counts
    if (at) workSeen_ = {m.generation, m.crc};
    return true;
}

bool Card::newFolder(app::Str<48>& path) {
    if (!beginWrite()) return false;
    const app::Str<48> want = path;
    for (int n = 2; n < 100; ++n) {
        Str<80> twin;
        twin.add("FOLLY/SAMPLES/").add(strrchr(path.c_str(), '/') + 1);
        if (f_stat(twin.c_str(), nullptr) != FR_OK) {
            f_mkdir("Sample");
            const FRESULT r = f_mkdir(path.c_str());
            if (r == FR_OK) return true;
            if (r != FR_EXIST) return false;
        }
        path = want;
        path.ch(' ').num(n);
    }
    gWhy = Toast::TooManyFiles;
    return false;
}
void Card::dropFolder(const char* path) { f_unlink(path); }
bool Card::writeSong(const char* path, const Project& pj, const SampleLib& lib) {
    const Timed timed(CardCall::Writes);
    if (!beginWrite() || !gCheckMap) return false;
    const uint32_t bytes = encodeProject(pj, gCheckMap, kSongRoom - (uint32_t)sizeof(SlotMark), &lib);
    return bytes && putSong(path, markFor(1, bytes, crc32(gCheckMap, bytes)));
}
app::SongFile Card::openSong(const char* path) {
    const Timed timed(CardCall::Opens);
    char was[sizeof gSongFile];
    strcpy(was, gSongFile);
    if (strlen(path) >= sizeof gSongFile) return app::SongFile::None;
    strcpy(gSongFile, path);
    SlotFile f;
    if (!mounted() || !lookAt(kFileSlot, 0, f) || !f.whole) {
        strcpy(gSongFile, was);   // it may still be read, for its bar
        return app::SongFile::None;
    }
    return !strcasecmp(path, was) ? app::SongFile::Same : app::SongFile::Other;
}

namespace {
// A song being read, a part a pass: its file is opened again for each, so nothing is held between them.
struct SongInParts {
    SlotFile f[2];   // as they were at the start
    app::ProjectReader reader;
    int slot = 0, which = 0;   // all 0, as it lies in SDRAM
    bool fell = false, spoilt = false, before = false;
    uint8_t misses = 0;   // the file would not open: one failed transfer costs no song
    WorkMark work = {};
} gSong;
bool workIn(const SlotFile& s, WorkMark& w) {
    return s.marked && s.projectBytes > sizeof(w) && f_lseek(&gFile, s.projectBytes - sizeof(w)) == FR_OK &&
        FileSource(gFile).read(&w, sizeof(w)) && memcmp(w.magic, "WORK", 4) == 0;
}
}   // namespace

// The CRC is only checked at the end: if the newest fails, the one before is read.
app::SongRead Card::readSome(int slot, Project& into, SampleLib& lib, bool first, uint32_t ms, bool before) {
    const uint32_t from = HAL_GetTick();
    SongInParts& s = gSong;
    if (first) {
        s = SongInParts();
        s.slot = slot;
        // a read failed, so the newest is unknown: try again
        if ((!lookBoth(slot, s.f) || s.f[0].unread || s.f[1].unread) && (!mounted() || !lookBoth(slot, s.f)))
            return SongRead::Failed;
        s.which = newest(s.f);
        if (before && s.which >= 0) s.which = s.f[1 - s.which].whole ? 1 - s.which : -1;
        s.before = before;
    }
    const SongRead failed = s.spoilt ? SongRead::Spoilt : SongRead::Failed;
    if (s.which < 0 || !mounted()) return failed;
    char room[40];
    if (f_open(&gFile, songPath(room, s.slot, s.which), FA_READ) != FR_OK)
        return mounted() && ++s.misses < 3 ? SongRead::More : failed;
    using Part = app::ProjectReader::Part;
    Part p = f_lseek(&gFile, s.reader.at()) == FR_OK ? Part::More : Part::Bad;
    SongSource src(gFile);
    lib.songAt = s.slot == kFileSlot ? gSongFile : nullptr;
    while (p == Part::More) {
        p = readPart(s.reader, src, into, &lib);
        s.spoilt = s.spoilt || s.reader.at();
        if (HAL_GetTick() - from >= ms) break;
    }
    lib.songAt = nullptr;
    if (p == Part::Whole && s.slot == kWorkSlot && !workIn(s.f[s.which], s.work)) p = Part::Bad;
    f_close(&gFile);
    if (p == Part::Whole) {
        fellBack_ =
            !s.before && (s.fell || s.f[1 - s.which].unread);   // the other may be the newer: the player must be told
        return SongRead::Whole;
    }
    if (p == Part::Bad) {
        s.f[s.which].whole = false;
        s.which = s.before ? -1 : newest(s.f);
        s.reader = app::ProjectReader();
        s.fell = true;
    }
    s.reader.pauses();
    return SongRead::More;
}
app::SongRead Card::readSong(int slot, app::Which which, Project& into, SampleLib& lib, int& missing, bool first) {
    const Timed timed(CardCall::Opens);
    const bool left = which == app::Which::Left;
    if (first && left) dropLeft();   // it may be this one
    first = first || !inParts_;   // another song was read between: from the start
    inParts_ = true;
    const SongRead r =
        readSome(left ? kLeftSlots + slot : slot, into, lib, first, kSongReadMs, which == app::Which::Before);
    missing = gSong.reader.missing();
    return r;
}
bool Card::readWhole(int slot, Project& pj, Project& scratch, SampleLib& lib, int& missing, bool before) {
    if (slot == kWorkSlot) dropKeep();
    inParts_ = false;
    SongRead r = readSome(slot, scratch, lib, true, ~0u, before);
    while (r == SongRead::More) r = readSome(slot, scratch, lib, false, ~0u);
    missing = gSong.reader.missing();
    if (r != SongRead::Whole) return false;
    if (&pj != &scratch) pj = scratch;
    return true;
}
bool Card::loadSlot(int slot, Project& pj, Project& scratch, SampleLib& lib, int& missing, app::Which which) {
    const bool left = which == app::Which::Left;
    if (left) dropLeft();   // it may be this one
    return readWhole(left ? kLeftSlots + slot : slot, pj, scratch, lib, missing, which == app::Which::Before);
}

Card::Work Card::loadWork(Project& pj, Project& scratch, SampleLib& lib, WorkPlace& at, int& missing) {
    if (readWhole(kWorkSlot, pj, scratch, lib, missing)) {
        const WorkMark& w = gSong.work;
        at = WorkPlace::of(w.slot, w.bits);
        workSeen_ = {gSong.f[gSong.which].generation, gSong.f[gSong.which].crc};
        return Work::Loaded;
    }
    FILINFO fi;
    char path[40];
    for (const char* ext : kSlotExt) {
        slotPath(path, kWorkSlot, ext);
        if (mounted() && f_stat(path, &fi) == FR_OK && fi.fsize != 0) return Work::Damaged;   // 0: cut as it began
    }
    return Work::None;
}

namespace {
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
// A power cut inside the rename leaves both names on one folder, which the check refuses. Only the old name goes: its
// entry in the root is marked deleted, as FatFs would have done.
void dropOldName(uint32_t folder) {
    if (SDFatFS.fs_type != FS_FAT32) return;
    uint32_t c = (uint32_t)SDFatFS.dirbase;
    for (uint32_t n = 0; c >= 2 && c < SDFatFS.n_fatent && n < SDFatFS.n_fatent; ++n) {
        for (uint32_t s = 0; s < SDFatFS.csize; ++s) {
            const uint32_t lba = (uint32_t)SDFatFS.database + (c - 2) * SDFatFS.csize + s;
            if (disk_read(0, gBuf, lba, 1) != RES_OK) return;
            for (uint8_t* d = gBuf; d < gBuf + kSectorBytes; d += 32) {   // a directory entry
                if (d[0] == 0) return;
                const uint32_t at = (uint32_t)d[21] << 24 | (uint32_t)d[20] << 16 | (uint32_t)d[27] << 8 | d[26];
                if (memcmp(d, "CATHODE    ", 11) != 0 || !(d[11] & AM_DIR) || at != folder) continue;
                d[0] = 0xE5;
                disk_write(0, gBuf, lba, 1);
                f_mount(nullptr, SDPath, 0);   // FatFs may hold an old copy
                return;
            }
        }
        if (disk_read(0, gBuf, (uint32_t)SDFatFS.fatbase + c / 128, 1) != RES_OK) return;   // FAT32 entries in a sector
        c = core::rd32(gBuf + c % 128 * 4) & 0x0FFFFFFFu;
    }
}
}   // namespace

// A write at a start, after the check.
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
    // Both folders exist: an older build used this card since, or a backup was copied on. The old one's songs come
    // over, each to its own row or the first free one. Copied, read back, then deleted: a power cut leaves a song
    // twice, never not at all.
    for (int slot = 0; slot < kCardSlots; ++slot) {
        SlotFile f[2];
        gOldHome = true;
        const bool seen = lookAt(slot, 0, f[0]) && lookAt(slot, 1, f[1]);
        const int which = newest(f);
        char from[2][32], to[32];
        for (int i = 0; i < 2; ++i) slotPath(from[i], slot, kSlotExt[i]);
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
        if (row < 0) return;
        slotPath(to, row, kSlotExt[0]);
        if (!copySong(from[which], to)) {
            f_unlink(to);
            return;
        }
        f_unlink(from[1 - which]);
        f_unlink(from[which]);
    }
}

bool Card::copyWorkAside() {
    if (!mounted() || !beginWrite()) return false;
    SlotFile f[2];
    if (!lookAt(kWorkSlot, 0, f[0]) || !lookAt(kWorkSlot, 1, f[1])) return false;
    const int which = newest(f);
    if (which < 0) return false;
    dropRead();   // copySong uses its file
    char to[32];
    strcpy(to, ownPath("CRASH.DBP"));
    char from[32];
    slotPath(from, kWorkSlot, kSlotExt[which]);
    return copySong(from, to);
}

// The kept work is not what this device loaded or kept last: the card came in after the start, SHIFT was held, or it is
// another card. Two keeps would write over both its files, so it is saved first, like a load would
// (app::SongLoads::goes). True: no more is lost than a load would lose, or no slot is free.
bool Card::keepEarlierWork(int which) {
    dropRead();
    char path[40];
    slotPath(path, kWorkSlot, kSlotExt[which]);
    SlotFile work;
    if (!gKeepBytes || !lookAt(kWorkSlot, which, work) || f_open(&gFile, path, FA_READ) != FR_OK) return false;
    uint32_t bytes = (uint32_t)f_size(&gFile);
    bool ok = bytes <= kKeepBytes - sizeof(SlotMark);
    for (uint32_t at = 0; ok && at < bytes;) {
        UINT got = 0;
        ok = f_read(&gFile, gBuf, sizeof(gBuf), &got) == FR_OK && got && at + got <= bytes;
        if (ok) memcpy(gKeepBytes + at, gBuf, got);   // the SD DMA does not reach SDRAM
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
    // not beside its slot if that has another song, or other changes
    if (w.slot < 0 || w.slot >= kCardSlots || !slotInfo(w.slot, a) || !slotInfo(kWorkSlot, b) ||
        strcmp(a.name, b.name) != 0 || (at.apart && hasLeft(w.slot))) {
        for (to = 0; to < kCardSlots; ++to) {
            SlotFile f[2];
            if (!lookBoth(to, f)) return false;
            if (newest(f) < 0 && !someoneElses(f)) break;
        }
        if (to == kCardSlots) {   // no page opens that file, but it is the only copy
            char kept[32];
            strcpy(kept, ownPath("KEPT.DBP"));
            if (!copySong(path, kept)) {
                f_unlink(kept);
                return false;
            }
            put_ = app::Toast::WorkNoSlot;
            return true;
        }
    }
    const app::Left was = left_;
    gLeftOpened = false;
    starts(to, bytes, nullptr);
    dropLeft();
    ok = left_ != app::Left::Failed;
    left_ = was;
    if (ok) put_ = app::Toast::WorkSetAside;
    return ok;
}

// Two places a slot: its two saves, then what was left of it. Then the songs kept beside the slots, and the kept work
// where it is not the song in hand.
bool Card::songUse(int at, const char* key, const char* orKey, app::SongUse& out) {
    const Timed timed(CardCall::Asks);
    constexpr const char* kBeside[] = {"KEPT.DBP", "CRASH.DBP"};
    constexpr int kSlotPlaces = 2 * kCardSlots, kWorkPlace = kSlotPlaces + (int)(sizeof kBeside / sizeof kBeside[0]);
    out = {};
    if (!mounted()) return false;
    char path[app::kSamplePathMax + 8];
    const auto ask = [&](const char* own) {
        const FRESULT r = f_open(&gFile, path, FA_READ);
        if (r == FR_NO_FILE || r == FR_NO_PATH) return;
        bool whole = false;
        if (r == FR_OK) {
            FileSource src(gFile);
            out.uses |= app::namesSample(src, own, orKey, out.name, whole);
            f_close(&gFile);
        }
        out.unread |= !whole;
    };
    if (at > kWorkPlace) {   // the songs beside it, one a call: to NAME.DBP it is NAME/file.wav as well
        constexpr int kLast = 255;   // SongUse::song is a byte
        if (at > kLast) return false;
        const char* const file = strrchr(orKey, '/') + 1;
        const size_t folder = (size_t)(file - orKey) - 1;
        memcpy(path, orKey + 1, folder);
        path[folder ? folder - 1 : 0] = 0;
        static DIR dir;
        FRESULT r = f_opendir(&dir, path);
        if (r == FR_NO_PATH) return false;
        for (int left = at - kWorkPlace; r == FR_OK && left;) {
            r = f_readdir(&dir, &gEntry);
            if (r == FR_OK && !gEntry.fname[0]) {
                f_closedir(&dir);
                return false;
            }
            left -= !(gEntry.fattrib & AM_DIR) && !computers(gEntry) && endsIn(gEntry, ".DBP");
        }
        f_closedir(&dir);
        out.song = (uint8_t)at;
        out.unread = r != FR_OK || at == kLast;
        if (out.unread) return true;
        const size_t name = strlen(gEntry.fname);
        if (folder + name >= app::kSamplePathMax) return true;   // openSong takes none so long
        if (folder) path[folder - 1] = '/';
        strcpy(path + folder, gEntry.fname);
        ask(key);
        char* const own = (char*)gBuf;   // nothing that asks reads through it
        memcpy(own, gEntry.fname, name - 4);
        own[name - 4] = '/';
        strcpy(own + name - 3, file);
        if (!out.uses) ask(own);
        return true;
    }
    if (at == kWorkPlace) {   // the next start brings it back, though the song in hand has changed since
        SlotFile w[2];
        out.song = (uint8_t)at;
        out.unread = !lookBoth(kWorkSlot, w);
        const int now = newest(w);
        if (now < 0) return true;
        slotPath(path, kWorkSlot, kSlotExt[now]);
        ask(key);
        return true;
    }
    if (at >= kSlotPlaces) {
        out.song = (uint8_t)at;
        strcpy(path, ownPath(kBeside[at - kSlotPlaces]));
        ask(key);
        return true;
    }
    const bool left = at & 1;
    int slot = at / 2;
    out.song = (uint8_t)slot;
    if (left && !readLefts()) out.unread = true;
    if (left && !(lefts_ >> slot & 1)) return true;
    if (left) slot += kLeftSlots;
    SlotFile f[2];
    const bool read = lookBoth(slot, f);
    for (int i = 0; i < 2; ++i) {
        slotPath(path, slot, kSlotExt[i]);
        if (f[i].whole) ask(key);
        out.unread |= f[i].unread || f[i].other;
    }
    out.unread |= !read;
    return true;
}

app::FilesRead Card::dropFile(const char* path, bool now) {
    const Timed timed(CardCall::Drops);
    if (!now && mounted() && !checked_ && !looked_) return app::FilesRead::More;
    if (!path) return app::FilesRead::Whole;
    if (!beginWrite()) return app::FilesRead::Failed;
    const FRESULT r = f_unlink(path);
    if (r == FR_LOCKED && !now) return app::FilesRead::More;
    return r == FR_OK || r == FR_NO_FILE || r == FR_NO_PATH ? app::FilesRead::Whole : app::FilesRead::Failed;
}

bool Card::forgetLeft(int slot) { return deleteSlot(kLeftSlots + slot); }
// The older file goes first: a power cut between the two leaves the project as it was.
bool Card::deleteSlot(int slot) {
    if (leftGoes_ && gKeep.slot == slot) dropLeft();
    if (!beginWrite()) return false;
    SlotFile f[2];
    if (!lookBoth(slot, f)) return false;
    const int older = newestRead(slot, f) == 0 ? 1 : 0;   // what stays longest has to be the one that loads
    char path[40];
    for (const int which : {older, 1 - older}) {
        slotPath(path, slot, kSlotExt[which]);
        const FRESULT r = f_unlink(path);
        if (r == FR_NO_FILE) continue;
        if (r != FR_OK) {
            // If the card is gone, the project is taken to be there still.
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

}   // namespace board
