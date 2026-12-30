#include "board/CardTimes.h"

#include <stdio.h>
#include <string.h>

#include "board/Card.h"
#include "core/Crc32.h"
#include "core/Id.h"
#include "fatfs.h"
#include "main.h"
#include "perf/CycleCounter.h"

namespace board {
namespace {
// in the order of PartTour's kFiles
enum class Job : uint8_t { Check, Folders, Clear, Names, List, Copy, Listen, Audition };
constexpr Job kJobs[] = {Job::Check, Job::Folders, Job::Check, Job::Clear,  Job::Names,    Job::List, Job::List,
                         Job::Copy,  Job::Copy,    Job::Clear, Job::Listen, Job::Audition};
static_assert(sizeof(kJobs) / sizeof(kJobs[0]) == CardTimes::kParts, "a job a part");
constexpr const char* kJobName[] = {"check", "folders", "clear", "names", "list", "copy", "listen", "audition"};
constexpr uint32_t kSliceUs = 4000;   // a pass of Card's reads
constexpr uint32_t kListMs = 25000;
constexpr int kPageRows = 8;
constexpr uint32_t kSwapMs = 5000;   // longer than a preview's 3 s, so no voice still reads what is overwritten
constexpr UINT kPiece = 4096;   // Card::piece(). The fast memory has no 16 KB to spare, a card build's or a player's

FIL gFrom, gTo;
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
constexpr const char kLong[] = "/LONG", kSource[] = "/FROM.BIN", kCopy[] = "/TO.BIN";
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
    const bool writes = j != Job::Listen && j != Job::Audition && j != Job::List;
    if (!writes) return;
    // a check that has failed or a locked card: nothing is made
    if (!card.beginWrite()) failed(-1);
    else if (j != Job::Check && j != Job::Clear) failed(folder(kFolder));
}

bool CardTimes::step(app::Project& pj, app::SampleLib& lib, uint32_t now) {
    if (error_) return true;
    switch (kJobs[part_]) {
        case Job::Check: return !check(now);
        case Job::Folders: return !makeFolders();
        case Job::Clear: return !clearSome();
        case Job::Names: return !makeNames();
        case Job::List: return !list(now);
        case Job::Copy: return !copy();
        case Job::Listen: return false;
        case Job::Audition: return !audition(pj, lib, now);
    }
    return true;
}

// Each of these: false once it is done.

bool CardTimes::clearSome() {
    static char path[128];
    strcpy(path, kFolder);
    if (f_stat(path, &gInfo) != FR_OK) return false;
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

// The number comes first: FatFs then finds a free short name at once.
bool CardTimes::makeNames() {
    char rest[48];
    const uint32_t t = ticks();
    if (at_ == 0) failed(folder(inFolder(kLong)));
    snprintf(rest, sizeof(rest), "%s/%04d TAPE FROM THE ATTIC.WAV", kLong, at_);
    if (!put(inFolder(rest), 0)) failed(FR_DISK_ERR);
    work_.add(usSince(t));
    return ++at_ < kNames;
}

// In slices, as at a start; then at once, as the first save does if it comes before that is done
bool CardTimes::check(uint32_t now) {
    if (phase_ == 0) {
        card.checkFromNew();
        from_ = now;
        phase_ = 1;
    }
    if (phase_ == 1) {
        const uint32_t t = ticks();
        const bool more = card.checkSome();
        work_.add(usSince(t));
        if (more) return true;
        wallMs_ = now - from_;
        waitTill_ = now + 2000;
        phase_ = 2;
        return true;
    }
    if ((int32_t)(now - waitTill_) < 0) return true;
    card.checkFromNew();
    const uint32_t t = HAL_GetTick();
    if (!card.beginWrite()) failed(-1);
    onceMs_ = HAL_GetTick() - t;
    return false;
}

// The folder of long names from its start, again and again
bool CardTimes::list(uint32_t now) {
    if (now - from_ >= kListMs && phase_ == 0) return false;
    const uint32_t t = ticks();
    if (phase_ == 0) {
        const FRESULT r = f_opendir(&gDir, inFolder(kLong));
        if (r != FR_OK) {
            failed((int)r);
            return false;
        }
        phase_ = 1;
        at_ = 0;
        waitTill_ = now;
        if (!rounds_) halfUs_ = firstUs_ = 0;
    }
    uint32_t us = 0;
    do {
        if (f_readdir(&gDir, &gInfo) != FR_OK) failed(FR_DISK_ERR);
        us = usSince(t);
        if (error_ || !gInfo.fname[0]) {
            f_closedir(&gDir);
            phase_ = 0;
            ++rounds_;
            if (at_ != kNames) failed(-2);
            if (now - waitTill_ > wallMs_) wallMs_ = now - waitTill_;
            break;
        }
        ++at_;
        if (!rounds_ && at_ == kPageRows) firstUs_ = work_.us + us;
        if (!rounds_ && at_ == kNames / 2) halfUs_ = work_.us + us;
    } while (us < kSliceUs);
    work_.add(us);
    return !error_;
}

// 1 MB made, then copied, then the copy read back
bool CardTimes::copy() {
    enum { Make, Copied, Back };
    const uint32_t t = ticks();
    uint8_t* const piece = Card::piece();
    Work& w = phase_ == Make ? work_ : phase_ == Copied ? copied_ : readBack_;
    uint32_t& crc = phase_ == Back ? backCrc_ : crc_;
    const bool reads = phase_ != Make, writes = phase_ != Back;
    if (at_ == 0) {
        crc = 0;
        if (reads && f_open(&gFrom, inFolder(writes ? kSource : kCopy), FA_READ) != FR_OK) failed(FR_DISK_ERR);
        else if (writes &&
                 f_open(&gTo, inFolder(reads ? kCopy : kSource), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
            if (reads) f_close(&gFrom);
            failed(FR_DISK_ERR);
        }
        if (error_) return false;
    }
    bool ok = true;
    do {
        UINT n = 0;
        if (reads) ok = f_read(&gFrom, piece, kPiece, &n) == FR_OK && n == kPiece;
        else
            for (UINT i = 0; i < kPiece; i += 4) {
                const uint32_t v = ((uint32_t)at_ + i) * 2654435761u;
                memcpy(piece + i, &v, 4);
            }
        if (ok) crc = core::crc32(piece, kPiece, crc);
        if (ok && writes) ok = f_write(&gTo, piece, kPiece, &n) == FR_OK && n == kPiece;
        at_ += (int)kPiece;
    } while (ok && (uint32_t)at_ < kCopied && usSince(t) < kSliceUs);
    if (ok && (uint32_t)at_ < kCopied) {
        w.add(usSince(t));
        return true;
    }
    if (reads) f_close(&gFrom);
    if (writes) ok = f_close(&gTo) == FR_OK && ok;
    else if (ok && backCrc_ != crc_) failed(-3);
    w.add(usSince(t));
    if (!ok) failed(FR_DISK_ERR);
    at_ = 0;
    return ++phase_ <= Back && !error_;
}

// A long take, then one from anywhere on the card
int CardTimes::pick(const app::SampleLib& lib) {
    const int n = picks_++;
    const auto may = [&](int i) { return lib.items[i].path && !lib.items[i].data && !lib.items[i].bad; };
    int takes = 0;
    if (n % 2 == 0)
        for (int i = 0; i < lib.count; ++i)
            if (may(i) && !strncmp(lib.items[i].path, "REC/", 4) && takes++ == n / 2) return i;
    for (int k = 0; k < lib.count; ++k) {
        const int i = (int)(((uint32_t)n * 977u + 311u + (uint32_t)k) % (uint32_t)lib.count);
        if (may(i)) return i;
    }
    return -1;
}

// A sampler lane plays each pick from the preview's buffer, whose samples are never moved to the lanes' own memory
// (SampleFeed.h holdFeed): what a page would do that lets you hear a file before it is brought in
bool CardTimes::audition(app::Project& pj, app::SampleLib& lib, uint32_t now) {
    if (wanted_ < 0) {
        if (now - from_ < kSwapMs) return true;
        if (lane_ < 0) {
            for (int l = 0; l < app::kSounds && lane_ < 0; ++l)
                if (pj.sounds[l].engine == core::unit::Sampler && !pj.sounds[l].mute) lane_ = l;
            if (lane_ < 0) {
                failed(-4);
                return false;
            }
            own_ = pj.sounds[lane_].params[0];
        }
        wanted_ = pick(lib);
        if (wanted_ < 0) {
            failed(-4);
            return false;
        }
        from_ = now;
    }
    const uint32_t t = ticks();
    const Card::Load r = card.auditionSome(lib, wanted_);
    work_.add(usSince(t));
    if (r == Card::Load::More) return true;
    if (r == Card::Load::Ok) {
        pj.sounds[lane_].params[0] = (int16_t)wanted_;
        ++swapped_;
        frames_ += lib.items[wanted_].length;
        const uint32_t ms = now - from_;
        wallMs_ += ms;
        if (ms > longest_) longest_ = ms;
    } else ++rounds_;
    wanted_ = -1;
    return true;
}

void CardTimes::end(app::Project& pj) {
    if (swapped_ && lane_ >= 0) pj.sounds[lane_].params[0] = (int16_t)own_;
    swapped_ = 0;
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
        case Job::Check: {
            const Card::IoStats& io = Card::io();
            add(" wall_ms=%lu at_once_ms=%lu folders=%lu files=%lu reads=%lu sectors=%lu", ul(wallMs_), ul(onceMs_),
                ul(io.checkFolders), ul(io.checkFiles), ul(io.checkReads), ul(io.checkSectors));
            break;
        }
        case Job::Folders:
        case Job::Names:
        case Job::Clear: add(" done=%d", at_); break;
        case Job::List:
            add(" names=%d rounds=%d first_%d_us=%lu half_us=%lu one_us=%lu wall_ms_max=%lu", kNames, rounds_,
                kPageRows, ul(firstUs_), ul(halfUs_), ul(rounds_ ? work_.us / (uint32_t)rounds_ : 0), ul(wallMs_));
            break;
        case Job::Copy:
            add(" kb=%lu copy_ms=%lu copy_most_us=%lu back_ms=%lu back_most_us=%lu", ul(kCopied / 1024u),
                ul(copied_.us / 1000u), ul(copied_.most), ul(readBack_.us / 1000u), ul(readBack_.most));
            break;
        case Job::Listen: break;
        case Job::Audition:
            add(" lane=%d swaps=%d refused=%d frames=%lu to_sound_ms=%lu to_sound_ms_max=%lu", lane_ + 1, swapped_,
                rounds_, ul(frames_), ul(swapped_ ? wallMs_ / (uint32_t)swapped_ : 0), ul(longest_));
            break;
    }
    add("%s", "\r\n");
    return n < 0 ? 0 : (size_t)n < cap ? n : (int)cap - 1;
}

}   // namespace board
