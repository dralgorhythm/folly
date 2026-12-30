#include "board/CardTimes.h"

#include <stdio.h>
#include <string.h>

#include "app/CardSlots.h"
#include "app/FileRows.h"
#include "app/Workroom.h"
#include "board/Card.h"
#include "core/Crc32.h"
#include "core/Id.h"
#include "fatfs.h"
#include "main.h"
#include "perf/CycleCounter.h"

namespace board {
namespace {
// in the order of PartTour's kFiles
enum class Job : uint8_t {
    Save,
    Folders,
    Clear,
    Sounds,
    None,
    Rows,
    Uses,
    Names,
    List,
    Tells,
    Large,
    Moves,
    Packs,
    Opens
};
constexpr Job kJobs[] = {Job::Save,  Job::Folders, Job::Save,  Job::Clear, Job::Sounds, Job::None,
                         Job::None,  Job::None,    Job::None,  Job::None,  Job::Tells,  Job::Rows,
                         Job::Uses,  Job::Large,   Job::Moves, Job::Packs, Job::Opens,  Job::Clear,
                         Job::Names, Job::List,    Job::Clear, Job::None};
static_assert(sizeof(kJobs) / sizeof(kJobs[0]) == CardTimes::kTimings, "a job a part");
constexpr const char* kJobName[] = {"save",  "folders", "clear", "sounds", "none",  "rows",  "uses",
                                    "names", "list",    "tells", "large",  "moves", "packs", "opens"};
constexpr const char* kCallName[(int)CardCall::Count] = {"tell", "copy", "ask", "drop", "write", "open"};
// What one call may take, or for `pass` the whole pass of the main loop it is in: docs/BOARD_TESTING.md
struct Most {
    Job job;
    CardCall call;
    uint16_t ms;
    bool pass = false;
};
constexpr Most kMost[] = {{Job::Tells, CardCall::Tells, 40, true}, {Job::Moves, CardCall::Copies, 30},
                          {Job::Moves, CardCall::Asks, 30},        {Job::Moves, CardCall::Drops, 30},
                          {Job::Packs, CardCall::Copies, 30},      {Job::Packs, CardCall::Writes, 300},
                          {Job::Opens, CardCall::Opens, 50}};
constexpr uint32_t kSaveMs = 40000, kAfterMs = 3000;   // a save that never comes; what is played after one
constexpr uint32_t kListMs = 25000, kAwaitMs = 120000;
FIL gTo;
DIR gDir;
FILINFO gInfo;

uint32_t ticks() {
#if defined(__arm__)
    return perf::cycles();
#else
    return HAL_GetTick();
#endif
}
uint32_t usSince(uint32_t from) {
#if defined(__arm__)
    return (perf::cycles() - from) / (SystemCoreClock / 1000000u);
#else
    return (HAL_GetTick() - from) * 1000u;
#endif
}
const char* inFolder(const char* rest) {
    static char path[64];
    snprintf(path, sizeof(path), "%s%s", CardTimes::kFolder, rest);
    return path;
}
constexpr const char kMany[] = "/MANY";
int folder(const char* path) {
    const FRESULT r = f_mkdir(path);
    return r == FR_EXIST ? 0 : (int)r;
}
bool put(const char* path, UINT bytes) {
    UINT did = 0;
    bool ok = f_open(&gTo, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK;
    if (!ok) return false;
    if (bytes) ok = f_write(&gTo, Card::piece(), bytes, &did) == FR_OK && did == bytes;
    return f_close(&gTo) == FR_OK && ok;
}
}   // namespace

void CardTimes::Work::add(uint32_t t) {
    us += t;
    if (t > most) most = t;
    ++passes;
}

void CardTimes::begin(int part, uint32_t now) {
    *this = CardTimes{};
    part_ = part;
    from_ = now;
    const Job j = kJobs[part];
    checks_ = j == Job::Save;
    if (checks_) card.checkFromNew();
    Card::callsAnew();
    if (j != Job::Folders && j != Job::Names && j != Job::Large && j != Job::Clear) return;
    // a check that has failed or a locked card: nothing is made
    if (!card.beginWrite()) failed(-1);
    else if (j != Job::Clear) failed(folder(kFolder));
}

bool CardTimes::step(const app::Project& pj, const app::SampleLib& lib, bool saveWaits, uint32_t now) {
    if (error_) return true;
    watch(now);
    switch (kJobs[part_]) {
        case Job::Save: return !save(saveWaits, now);
        case Job::Folders: return !makeFolders();
        case Job::Clear: return !clearSome();
        case Job::Names: return !makeNames();
        case Job::List: return !list(now);
        case Job::Rows: return !rows(lib);
        case Job::Uses: return !uses();
        case Job::Sounds: sounds(pj, now); return false;
        case Job::Large: return !makeLarge();
        case Job::Moves:
        case Job::Packs:
        case Job::Opens: return !awaits(pj, lib, now);
        case Job::Tells:
        case Job::None: return false;
    }
    return true;
}

// This pass began at `now`, and what it called is counted already: its length is known in the next one.
void CardTimes::watch(uint32_t now) {
    if (called_ && now - passFrom_ > heldMs_) heldMs_ = now - passFrom_;
    uint32_t n = 0;
    for (const Card::IoStats::Call& c : Card::io().calls) n += c.n;
    called_ = n != calls_;
    calls_ = n;
    passFrom_ = now;
}

// Each of these: false once it is done.

bool CardTimes::clearSome() {
    static char path[128];
    strcpy(path, kFolder);
    if (f_stat(path, &gInfo) != FR_OK) {
        strcpy(path, kPack);
        if (f_stat(path, &gInfo) != FR_OK) return false;
    }
    if (!card.beginWrite()) {
        failed(-1);
        return false;
    }
    // down to the first file, or to a folder with nothing in it
    for (;;) {
        FRESULT r = f_opendir(&gDir, path);
        if (r == FR_OK) r = f_readdir(&gDir, &gInfo);
        f_closedir(&gDir);
        if (r != FR_OK) {
            failed((int)r);
            return false;
        }
        if (!gInfo.fname[0]) break;
        const size_t n = strlen(path);
        if (n + strlen(gInfo.fname) + 2 > sizeof(path)) {   // not ours
            failed(-2);
            return false;
        }
        path[n] = '/';
        strcpy(path + n + 1, gInfo.fname);
        if (!(gInfo.fattrib & AM_DIR)) break;
    }
    const FRESULT r = f_unlink(path);
    if (r != FR_OK) {
        failed((int)r);
        return false;
    }
    ++at_;
    return true;
}

bool CardTimes::makeFolders() {
    char rest[24];
    const uint32_t t = ticks();
    snprintf(rest, sizeof(rest), "/D%03d", at_);
    failed(folder(inFolder(rest)));
    for (int i = 0; i < kInEach && !error_; ++i) {
        snprintf(rest, sizeof(rest), "/D%03d/F%d.BIN", at_, i);
        if (!put(inFolder(rest), 1)) failed(FR_DISK_ERR);
    }
    work_.add(usSince(t));
    return ++at_ < kFolders;
}

bool CardTimes::makeNames() {
    char rest[24];
    const uint32_t t = ticks();
    if (at_ == 0) failed(folder(inFolder(kMany)));
    snprintf(rest, sizeof(rest), "%s/%04d.WAV", kMany, at_);
    if (!put(inFolder(rest), 0)) failed(FR_DISK_ERR);
    work_.add(usSince(t));
    return ++at_ < kNames;
}

// 64 KB of one of them
bool CardTimes::makeLarge() {
    const bool large = found_ == 0;
    const uint32_t bytes = 1024 * (large ? kLargeKb : kOwnKb), t = ticks();
    char rest[24];
    if (large && !at_) failed(folder(kTo));
    if (!at_) {
        snprintf(rest, sizeof(rest), "/%s", large ? kLarge : kOwnWav[found_ - 1]);
        failed((int)f_open(&gTo, inFolder(rest), FA_CREATE_ALWAYS | FA_WRITE));
        if (error_) return false;
    }
    constexpr UINT kPiece = 4096;
    for (int k = 0; k < 16 && !error_; ++k) {
        int16_t* const v = (int16_t*)Card::piece();
        for (int i = 0; i < (int)kPiece / 2; ++i) v[i] = (int16_t)((i / 2 % 128 - 64) * 8);
        if (!at_ && !k) {   // 16 bits, stereo, 44.1 kHz
            const uint32_t head[11] = {0x46464952, bytes - 8, 0x45564157, 0x20746d66, 16,        0x00020001,
                                       44100,      176400,    0x00100004, 0x61746164, bytes - 44};
            memcpy(v, head, sizeof(head));
        }
        UINT did = 0;
        if (f_write(&gTo, v, kPiece, &did) != FR_OK || did != kPiece) failed(FR_DISK_ERR);
    }
    at_ += 16 * (int)kPiece;
    if (error_ || (uint32_t)at_ >= bytes) {
        if (f_close(&gTo) != FR_OK) failed(FR_DISK_ERR);
        at_ = 0;
        ++found_;
    }
    work_.add(usSince(t));
    return !error_ && found_ <= kOwn;
}

// What the part's hands began has ended, and is as it should be
bool CardTimes::over(const app::Project& pj, const app::SampleLib& lib) {
    const auto n = [](CardCall c) { return Card::io().calls[(int)c].n; };
    char rest[24];
    switch (kJobs[part_]) {
        case Job::Moves:
            if (!n(CardCall::Drops)) return false;
            snprintf(rest, sizeof(rest), "%s/%s", kTo, kLarge);
            if (f_stat(rest, &gInfo) != FR_OK) return false;
            found_ = (int)(gInfo.fsize / 1024);
            snprintf(rest, sizeof(rest), "/%s", kLarge);
            return f_stat(inFolder(rest), &gInfo) == FR_NO_FILE;
        case Job::Packs: return n(CardCall::Writes) && f_stat(kPacked, &gInfo) == FR_OK;
        default: {
            if (strcmp(pj.name, kFolder)) return false;
            const size_t root = strlen(kFolder);
            found_ = 0;
            for (const app::Sound& s : pj.sounds) {
                const int i = core::playsSample(s.engine) ? s.params[0] : -1;
                const char* const path = i >= 0 && i < lib.count && !lib.items[i].gone ? lib.items[i].path : nullptr;
                found_ += path && !strncmp(path, kFolder, root) && path[root] == '/';
            }
            return found_ == kOwn;
        }
    }
}
bool CardTimes::awaits(const app::Project& pj, const app::SampleLib& lib, uint32_t now) {
    if (phase_) return now - from_ < kAfterMs;
    if (over(pj, lib)) {
        phase_ = 1;
        wallMs_ = now - from_;
        from_ = now;
    } else if (now - from_ >= kAwaitMs) failed(-2);
    return !error_;
}

// The panel's hands press SAVE while the check has hardly begun
bool CardTimes::save(bool waits, uint32_t now) {
    if (phase_ == 0) {
        if (now - from_ >= kSaveMs) failed(-2);
        else if (waits) {
            from_ = now;
            phase_ = 1;
        }
    } else if (phase_ == 1 && !waits) {
        wallMs_ = now - from_;
        if (!card.writesCleared()) failed(-1);
        from_ = now;
        phase_ = 2;
    } else if (phase_ == 1 && now - from_ >= kSaveMs) failed(-3);
    return phase_ < 2 || now - from_ < kAfterMs;
}

// What an earlier save brings back has the mark it was saved with
void CardTimes::sounds(const app::Project& pj, uint32_t now) {
    if (now - from_ < 250) return;
    from_ = now;
    const uint32_t mark = core::crc32((const uint8_t*)pj.sounds, sizeof(pj.sounds), 0);
    if (found_ && seen_[(found_ - 1) % kSeen] == mark) return;
    if (found_ < kSeen) seen_[found_] = mark;
    ++found_;
}

// As FILES reads a folder, again and again
bool CardTimes::list(uint32_t now) {
    static app::FileRows names;
    if (now - from_ >= kListMs && phase_ == 0) return false;
    const uint32_t t = ticks();
    if (phase_ == 0) {
        names.begin(app::workroom() + app::kCardWorkroom, app::kWorkroom - app::kCardWorkroom);
        if (!card.openFolder(inFolder(kMany))) failed(FR_NO_PATH);
        phase_ = 1;
        at_ = (int)now;
    }
    const app::FilesRead r = error_ ? app::FilesRead::Failed : card.readFolder(names);
    work_.add(usSince(t));
    if (r == app::FilesRead::Failed) failed(FR_DISK_ERR);
    if (r == app::FilesRead::Whole) {
        phase_ = 0;
        ++rounds_;
        found_ = names.count();
        if (found_ != kNames) failed(-2);
        if (now - (uint32_t)at_ > wallMs_) wallMs_ = now - (uint32_t)at_;
    }
    return !error_;
}

// What each row of PROJECTS says of its samples
bool CardTimes::rows(const app::SampleLib& lib) {
    app::SlotInfo si;
    if (card.slotInfo(at_, si)) {
        const uint32_t t = ticks();
        found_ += card.songTells(at_, false, lib).missing;
        work_.add(usSince(t));
        ++rounds_;
    }
    return ++at_ < app::kCardSlots;
}

// What FILES asks before it deletes, of a sample that no song has
bool CardTimes::uses() {
    app::SongUse u;
    const uint32_t t = ticks();
    const bool more = card.songUse(at_, "NOBODY/HAS.WAV", "/Sample/NOBODY/HAS.WAV", u);
    if (!more) return false;
    work_.add(usSince(t));
    ++at_;
    found_ += u.uses;
    rounds_ += u.unread;
    return true;
}

int CardTimes::line(char* t, size_t cap) const {
    const Job j = kJobs[part_];
    const auto ul = [](uint32_t v) { return (unsigned long)v; };
    int n = snprintf(t, cap, "files %s error=%d ms=%lu most_us=%lu passes=%lu", kJobName[(int)j], error_,
                     ul(work_.us / 1000u), ul(work_.most), ul(work_.passes));
    const auto add = [&](const char* f, auto... v) {
        if (n > 0 && (size_t)n < cap) n += snprintf(t + n, cap - (size_t)n, f, v...);
    };
    switch (j) {
        case Job::Save: {
            const Card::IoStats& io = Card::io();
            add(" waited_ms=%lu folders=%lu files=%lu reads=%lu", ul(wallMs_), ul(io.checkFolders), ul(io.checkFiles),
                ul(io.checkReads));
            break;
        }
        case Job::Folders:
        case Job::Names:
        case Job::Clear: add(" done=%d", at_); break;
        case Job::Sounds:
            add(" marks=%d", found_);
            for (int i = 0; i < found_ && i < kSeen; ++i) add("%s%08lx", i ? "," : " seen=", ul(seen_[i]));
            break;
        case Job::Rows: add(" songs=%d missing=%d", rounds_, found_); break;
        case Job::Uses: add(" asked=%d uses=%d unread=%d", at_, found_, rounds_); break;
        case Job::List:
            add(" names=%d rounds=%d one_us=%lu wall_ms_max=%lu", found_, rounds_,
                ul(rounds_ ? work_.us / (uint32_t)rounds_ : 0), ul(wallMs_));
            break;
        case Job::Large: add(" files=%d", found_); break;
        case Job::Tells:
        case Job::Moves:
        case Job::Packs:
        case Job::Opens:
            for (int c = 0; c < (int)CardCall::Count; ++c)
                if (const Card::IoStats::Call& of = Card::io().calls[c]; of.n)
                    add(" %s=%lu %s_us=%lu", kCallName[c], ul(of.n), kCallName[c], ul(of.mostUs));
            add(" held_ms=%lu wall_ms=%lu", ul(heldMs_), ul(wallMs_));
            if (j == Job::Moves) add(" kb=%d", found_);
            if (j == Job::Opens) add(" own=%d", found_);
            break;
        case Job::None: break;
    }
    add("%s", "\r\n");
    return n < 0 ? 0 : (size_t)n < cap ? n : (int)cap - 1;
}

int CardTimes::limits(char* t, size_t cap, bool& ok) const {
    int n = 0;
    for (const Most& m : kMost) {
        if (m.job != kJobs[part_] || (size_t)n >= cap) continue;
        const Card::IoStats::Call& of = Card::io().calls[(int)m.call];
        const uint32_t took = m.pass ? heldMs_ * 1000u : of.mostUs, most = m.ms * 1000u;
        ok = ok && !error_ && of.n && took <= most;
        n += snprintf(t + n, cap - (size_t)n, " %s_us=%lu/%lu", m.pass ? "held" : kCallName[(int)m.call],
                      (unsigned long)took, (unsigned long)most);
    }
    return n;
}

}   // namespace board
