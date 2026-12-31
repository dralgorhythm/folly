// The firmware's own saving (board/Card.cpp, the preset library) on the modelled card.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "../core/Check.h"
#include "core/capacity/Kits.h"
#include "core/capacity/Phrases.h"
#include "core/capacity/Screen.h"
#include "../app/SaveTo.h"
#include "../app/FinishedSong.h"
#include "../app/HeapSeal.h"
#include "FatAudit.h"
#include "SdModel.h"
#include "sdmmc.h"
#include "Smf.h"
#include "app/PanelState.h"
#include "app/Params.h"
#include "app/PresetFile.h"
#include "app/Roles.h"
#include "app/StripRoom.h"
#include "audio/Strip.h"
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/MidiPhrase.h"
#include "app/ProjectFile.h"
#include "app/ProjectMark.h"
#include "board/Card.h"
#include "board/CardSoak.h"
#include "board/CardTimes.h"
#include "board/CrashGuard.h"
#include "board/Session.h"
#include "engines/ColourParams.h"
#include "fatfs.h"
#include "main.h"
#include "memory/SdramHeap.h"
#include "app/Toasts.h"
#include "app/Workroom.h"
#include "gfx/Cast.h"

using namespace app;

extern "C" Disk_drvTypeDef disk;

namespace memory {
size_t sdramHeapBytesFree() { return 8u * 1024 * 1024; }
size_t sdramHeapBytesUsed() { return 0; }
}

constexpr int kCardPresets = 40 + 38;   // on the card, and the engines' own

static SampleLib* lib;
static Project* pj;
static Project* scratch;
static PresetInfo* presetMem;

static PresetOpen opened;
static bool boot() {
    sd::powerCycle();
    static bool linked = false;
    if (!linked) {
        MX_FATFS_Init();
        linked = true;
    }
    disk.is_initialized[0] = 0;
    memset(&SDFatFS, 0, sizeof SDFatFS);
    new (&board::card) board::Card();
    const bool ok = board::card.mount();
    presetsInit(presetMem, kPresetCap);
    opened = PresetOpen{};
    if (ok) opened = presetsOpen(board::card.presets());
    return ok;
}

static int readKits(KitBank& bank, SampleLib& from, int* skipped = nullptr) {
    board::card.beginKits(bank);
    while (board::card.readKit(bank, *scratch, from)) {}
    if (skipped) *skipped = board::card.kitsSkipped();
    return bank.count();
}

static void project(int mark) {
    makeDefaultProject(*pj);
    pj->bpm = (uint16_t)(60 + mark);
}
static PresetRecord preset(const char* name, int value) {
    PresetRecord r;
    memset(&r, 0, sizeof r);
    r.engine = core::unit::Prism;
    r.role = (uint8_t)Role::Bass;
    r.voices = 2;
    strncpy(r.name, name, kPresetNameMax);
    r.v[2] = (int16_t)value;
    return r;
}
static int loaded(int slot) {   // its mark, -1: nothing
    int missing = 0;
    if (!board::card.loadSlot(slot, *pj, *scratch, *lib, missing)) return -1;
    return pj->bpm - 60;
}
static size_t problems(bool print) {
    FatAudit a(sd::view());
    if (print)
        for (size_t i = 0; i < a.problems.size() && i < 5; ++i) printf("    %s\n", a.problems[i].c_str());
    size_t bad = a.problems.size();
    for (const auto& p : a.longer)
        if (p != "/MY FOLLY/PRESETS/INDEX.PIX") {
            ++bad;
            if (print) printf("    chain longer than the file: %s\n", p.c_str());
        }
    return bad;
}

static void baseCard(uint32_t cluster = 1) {   // sectors
    sd::open(90000 * cluster);
    sd::format(cluster);
    sd::faults = sd::Faults{};
    sd::powerCycle();
    disk.is_initialized[0] = 0;
    static bool linked = false;
    if (!linked) {
        MX_FATFS_Init();
        linked = true;
    }
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY") == FR_OK);
    CHECK(f_mkdir("MY FOLLY/PRESETS") == FR_OK);
    CHECK(f_mkdir("Sample") == FR_OK);
    CHECK(f_mkdir("Sample/Kick") == FR_OK);
    static FIL f;
    UINT n;
    for (int i = 0; i < 40; ++i) {
        uint8_t body[kPresetSize];
        char name[32], p[64];
        snprintf(name, sizeof name, "Preset %d", i);
        PresetRecord r = preset(name, i);
        r.id = (uint16_t)(100 + i);
        encodePresetFile(r, body);
        snprintf(p, sizeof p, "MY FOLLY/PRESETS/%04d %s.PRS", 100 + i, name);
        CHECK(f_open(&f, p, FA_CREATE_NEW | FA_WRITE) == FR_OK);
        CHECK(f_write(&f, body, sizeof body, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    static uint8_t junk[9000];
    memset(junk, 0x33, sizeof junk);
    CHECK(f_open(&f, "Sample/Kick/A long sample name.wav", FA_CREATE_NEW | FA_WRITE) == FR_OK);
    CHECK(f_write(&f, junk, sizeof junk, &n) == FR_OK);
    CHECK(f_close(&f) == FR_OK);
    f_mount(nullptr, SDPath, 0);
}

static void testBootWritesNothing() {
    baseCard();
    std::vector<uint8_t> before(sd::image(), sd::image() + (size_t)sd::sectors() * 512);
    sd::resetCounts();
    CHECK(boot());
    int found = 0;
    SlotInfo info;
    for (int s = 0; s < kCardSlots; ++s) found += board::card.slotInfo(s, info);
    CHECK(found == 0);
    printf("  (presets listed: %d)\n", presetCount());
    CHECK(presetCount() == kCardPresets);
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    printf("  card: a start writes nothing\n");
}

// A read that fails twice is unknown: never "empty", nor the older save as the newest.
static void testSlotUnread() {
    baseCard();
    CHECK(boot());
    for (int m = 1; m <= 2; ++m) {
        project(m);
        CHECK(board::card.saveSlot(2, *pj, *lib));
    }
    CHECK(boot());
    SlotInfo good;
    sd::resetCounts();
    CHECK(board::card.slotInfo(2, good) && !good.unread);
    const long transfers = sd::stats.transfers;
    long unread = 0, wrong = 0;
    for (long n = 0; n < transfers; ++n) {
        CHECK(boot());
        sd::faults.transferFails = n;
        sd::faults.transferHangs = n + 1;   // the second try
        SlotInfo si;
        const bool has = board::card.slotInfo(2, si);
        sd::faults = sd::Faults{};
        if (si.unread) unread += !has;
        else if (!has || si.save != good.save) ++wrong;
    }
    printf("  card: a slot read, each of its %ld transfers failing twice: %ld unread, %ld wrong\n", transfers, unread,
           wrong);
    CHECK(unread > 0 && wrong == 0);
}

// Read 4 KB of the card at a time, so that nothing holds the panel longer.
static void testSongRead() {
    static Project want, got;
    baseCard(8);
    CHECK(boot());
    int missing = 0;
    project(1);
    CHECK(board::card.saveSlot(3, *pj, *lib));
    app::makeFactoryProject(app::kFactoryProjects - 1, *pj);
    CHECK(board::card.saveSlot(3, *pj, *lib) && board::card.loadSlot(3, want, *scratch, *lib, missing));
    CHECK(app::projectMark(want) == app::projectMark(*pj));
    uint32_t bytes = 0;
    board::card.songCrc(*pj, *lib, &bytes);
    CHECK(boot());
    sd::faults.directAll = true;   // as the board's memory is: many sectors in one transfer
    sd::resetCounts();
    CHECK(board::card.loadSlot(3, got, *scratch, *lib, missing));
    const long transfers = sd::stats.transfers;
    long none = 0, before = 0, whole = 0, wrong = 0, unsaid = 0;
    for (long n = 0; n < transfers; ++n) {
        CHECK(boot());
        sd::faults.directAll = true;
        sd::faults.transferFails = n;
        sd::faults.transferHangs = n + 1;
        const bool ok = board::card.loadSlot(3, got, *scratch, *lib, missing);
        sd::faults = sd::Faults{};
        if (!ok) ++none;
        else if (got.bpm == 61) {
            ++before;
            unsaid += !board::card.loadFellBack();
        } else if (!memcmp((const void*)&got, (const void*)&want, sizeof(got))) ++whole;
        else ++wrong;
    }
    printf(
        "  card: a song of %u bytes read in %ld transfers; each failing twice: %ld none, %ld the save before, %ld whole, %ld wrong\n",
        (unsigned)bytes, transfers, none, before, whole, wrong);
    CHECK(unsaid == 0);
    CHECK(transfers < (long)bytes / 4096 + 24 && wrong == 0 && none + before + whole == transfers);
}

// One sector dead for good.
static void testDeadSector() {
    static Project got;
    baseCard(8);
    CHECK(boot());
    int missing = 0;
    for (int m = 1; m <= 2; ++m) {
        project(m);
        CHECK(board::card.saveSlot(3, *pj, *lib));
    }
    const auto card = sd::copy();
    std::vector<uint32_t> of;
    for (uint32_t s = 0; s < sd::sectors(); ++s) {
        const uint8_t* b = sd::view() + (size_t)s * 512;
        if (!memcmp(b, "NMPJ", 4))
            for (uint32_t k = 0; k < 400 && s + k < sd::sectors(); ++k) of.push_back(s + k);
    }
    std::sort(of.begin(), of.end());
    of.erase(std::unique(of.begin(), of.end()), of.end());
    long none = 0, before = 0, newest = 0, unsaid = 0, asTold = 0;
    for (const uint32_t s : of) {
        sd::restore(card);
        CHECK(boot());
        sd::faults.deadSector = (long)s;
        const bool ok = board::card.loadSlot(3, got, *scratch, *lib, missing);
        sd::faults = sd::Faults{};
        if (!ok) ++none;
        else if (got.bpm == 61) {
            ++before;
            unsaid += !board::card.loadFellBack();
        } else {
            ++newest;
            asTold += board::card.loadFellBack();
        }
    }
    printf(
        "  card: one dead sector, each of %u: %ld none, %ld the save before (%ld unsaid), %ld the newest (%ld called older)\n",
        (unsigned)of.size(), none, before, unsaid, newest, asTold);
    CHECK(before > 0 && newest > 0 && unsaid == 0 && none == 0);
}

// A transfer of a save fails, once or on one sector for good: the newest save or the new one loads, never the one
// before.
static void testSaveFaults() {
    using Keep = board::Card::Keep;
    static Project got;
    for (int kind = 0; kind < 5; ++kind) {
        const auto load = [&] {
            int missing = 0;
            WorkPlace at;
            const bool ok = kind == 1 || kind == 2 || kind == 4
                ? board::card.loadWork(got, *scratch, *lib, at, missing) == board::Card::Work::Loaded
                : board::card.loadSlot(3, got, *scratch, *lib, missing,
                                       kind == 3 ? app::Which::Left : app::Which::Saved);
            return ok ? got.bpm - 60 : -1;
        };
        const auto rest = [] {
            Keep k;
            do k = board::card.keepSome();
            while (k == Keep::More);
            return k;
        };
        const auto save = [&](int m) {
            project(m);
            if (kind == 0) return board::card.saveSlot(3, *pj, *lib);
            if (kind == 1 || kind == 4) return board::card.keepWork(*pj, WorkPlace{-5, true}, *lib);
            if (kind == 2) return board::card.beginKeep(*pj, WorkPlace{-5, true}, *lib) && rest() == Keep::Done;
            board::card.beginLeft(3, *pj, *lib, false, m == 3);   // as the main loop does on a bar line
            app::Left how = board::card.leftEnds(m != 3);
            for (int pass = 0; how == app::Left::OnItsWay && pass < 100000; ++pass) {
                board::card.poll();
                board::card.checkSome();
                board::card.keepSome();
                how = board::card.leftEnds(false);
            }
            return how == app::Left::Kept || how == app::Left::Same;   // Same: only the reading back failed
        };
        const auto on = [] {
            const bool in = boot();
            board::card.checkSome(board::Card::kAllOfIt);
            return in;
        };
        baseCard(8);
        CHECK(on());
        if (kind == 3) {
            project(9);
            CHECK(board::card.saveSlot(3, *pj, *lib));
        }
        for (int m = 1; m <= 2; ++m) CHECK(save(m));
        const auto card = sd::copy();
        const auto start = [&] {
            sd::restore(card);
            CHECK(on() && (kind == 4 || load() == 2));
            sd::faults.directAll = true;
        };
        long failed = 0, done = 0, older = 0, lied = 0, stuck = 0;
        const auto look = [&](bool ok) {
            (ok ? done : failed)++;
            sd::faults = sd::Faults{};
            CHECK(boot());
            const int now = load();
            bool there = now == 2 || (kind != 4 && now == 3);
            for (int k = 0; kind == 4 && k < kCardSlots && !there; ++k) there = loaded(k) == 2;
            older += !there;
            lied += ok && now != 3;
        };
        start();
        sd::resetCounts();
        CHECK(save(3));
        const long transfers = sd::stats.transfers;
        for (long n = 0; n < transfers; ++n) {
            for (int again = 0; again < 2; ++again) {
                start();
                sd::faults.transferFails = n;
                sd::faults.transferHangs = n + 1;
                bool ok = save(3);
                sd::faults = sd::Faults{};
                sd::faults.directAll = true;
                if (again && !ok) {
                    ok = save(3);
                    stuck += !ok;
                }
                look(ok);
            }
        }
        std::vector<uint32_t> of;
        for (uint32_t at = 0; at < sd::sectors(); ++at)
            // each file's first, and every seventh
            if (!memcmp(&card.bytes[(size_t)at * 512], "NMPJ", 4))
                for (uint32_t k = 0; k < 400 && at + k < sd::sectors(); k += k ? 7 : 1 + (uint32_t)kind)
                    of.push_back(at + k);
        std::sort(of.begin(), of.end());
        of.erase(std::unique(of.begin(), of.end()), of.end());
        const long f = failed, d = done, o = older;
        printf(
            "  card: save %d, each of %ld transfers failing: %ld failed, %ld done, %ld lost the newest, %ld said done and weren't, %ld failed again\n",
            kind, transfers, f, d, o, lied, stuck);
        long shut = 0;
        for (const uint32_t at : of) {
            sd::restore(card);
            sd::faults.directAll = true;
            CHECK(on());
            if (kind != 4) load();
            sd::faults.deadSector = (long)at;
            bool ok = save(3);
            if (!ok) ok = save(3);
            shut += !ok;
            look(ok);
        }
        printf(
            "  card: save %d, each of %u sectors dead: %ld failed twice, %ld lost the newest, %ld said done and weren't\n",
            kind, (unsigned)of.size(), shut, older - o, lied);
        CHECK(older == 0 && lied == 0);
        CHECK(kind == 2 || stuck == 0);   // a keep while playing waits for the next stop: kind 1
        long none = 0;
        start();
        sd::resetCounts();
        CHECK(load() == 2);
        const long reads = sd::stats.transfers;
        for (long n = 0; n < reads; ++n) {
            start();
            sd::faults.transferFails = n;
            sd::faults.transferHangs = n + 1;
            none += load() < 0;
            sd::faults = sd::Faults{};
        }
        printf("  card: save %d loaded, each of %ld transfers failing: %ld found nothing\n", kind, reads, none);
        CHECK(none <= 2);   // the song's own file, not answered
    }
}

static void testSaves() {
    baseCard();
    CHECK(boot());
    for (int m = 1; m <= 5; ++m) {
        project(m);
        CHECK(board::card.saveSlot(2, *pj, *lib));
        CHECK(loaded(2) == m);
    }
    CHECK(problems(true) == 0);
    SlotInfo info;
    CHECK(board::card.slotInfo(2, info));
    CHECK(info.bpm == 65);
    project(6);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    CHECK(loaded(2) == 6);
    CHECK(problems(true) == 0);
    printf("  card: saves count\n");

    CHECK(board::card.deleteSlot(2));
    CHECK(!board::card.slotInfo(2, info));
    CHECK(loaded(2) == -1);
    CHECK(problems(true) == 0);
    CHECK(boot());
    CHECK(!board::card.slotInfo(2, info));
    CHECK(board::card.deleteSlot(2));
    project(7);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    CHECK(loaded(2) == 7);
    CHECK(board::card.deleteSlot(2));
    CHECK(loaded(2) == -1);
    project(1);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    const sd::Image two = sd::copy();
    for (long n = 0; n < 12; ++n) {
        sd::restore(two);
        CHECK(boot());
        sd::faults.writeRejected = n;
        const bool said = board::card.deleteSlot(4);
        const bool hit = sd::faults.writeRejected < 0;
        sd::faults = sd::Faults{};
        const int was = loaded(4);
        CHECK(was == 2 || was == -1);
        CHECK(said == (was == -1));
        if (hit && !said) {
            CHECK(board::card.deleteSlot(4));
            CHECK(loaded(4) == -1);
            continue;
        }
        CHECK(boot());
        CHECK(loaded(4) == was);
        CHECK(board::card.deleteSlot(4));
        CHECK(loaded(4) == -1);
    }
    CHECK(problems(true) == 0);

    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    CHECK(boot());
    {
        uint8_t* d = sd::image();
        const size_t n = (size_t)sd::sectors() * 512;
        bool found = false;
        for (size_t o = 0; o + 32 <= n; o += 32)
            if (memcmp(d + o, "PROJ2   BAK", 11) == 0) {
                d[o + 11] |= 0x01;
                found = true;
            }
        CHECK(found);
    }
    CHECK(boot());
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    CHECK(!board::card.deleteSlot(1));
    CHECK(loaded(1) == 3);

    project(4);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    project(5);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    {
        uint8_t* d = sd::image();
        const size_t n = (size_t)sd::sectors() * 512;
        bool found = false;
        for (size_t o = 0; o + 32 <= n; o += 32)
            if (memcmp(d + o, "PROJ3   BAK", 11) == 0) {
                d[o + 11] |= 0x01;
                found = true;
            }
        CHECK(found);
        static FILINFO other;
        CHECK(f_stat("Sample/Kick/A long sample name.wav", &other) == FR_OK);
    }
    CHECK(!board::card.deleteSlot(2));
    CHECK(loaded(2) == 5);
    CHECK(loaded(2) == 5);
    printf("  card: a delete empties the slot\n");

    for (const int slot : {0, 8, 9, 19, 29}) {
        project(slot + 1);
        CHECK(board::card.saveSlot(slot, *pj, *lib));
    }
    static FILINFO fi;
    CHECK(f_stat("MY FOLLY/PROJ1.DBP", &fi) == FR_OK);
    CHECK(f_stat("MY FOLLY/PROJ9.DBP", &fi) == FR_OK);
    CHECK(f_stat("MY FOLLY/PROJ10.DBP", &fi) == FR_OK);
    CHECK(f_stat("MY FOLLY/PROJ30.DBP", &fi) == FR_OK);
    CHECK(boot());
    for (const int slot : {0, 8, 9, 19, 29}) CHECK(loaded(slot) == slot + 1);
    CHECK(board::card.deleteSlot(29));
    CHECK(loaded(29) == -1);
    CHECK(loaded(9) == 10);
    CHECK(problems(true) == 0);
}

// Runs `op` with the power cut after each of its sectors in turn (inside a file's body only now and then); judge()
// looks at what the next start finds.
template <class Op, class Judge>
static long sweep(const sd::Image& base, Op op, Judge judge, bool tornInWord = false) {
    sd::restore(base);
    sd::faults = sd::Faults{};
    CHECK(boot());
    sd::resetCounts();
    op();
    const long sectors = sd::stats.sectorsWritten;
    CHECK((long)sd::order().size() >= sectors);
    const std::vector<uint32_t> order(sd::order().end() - sectors, sd::order().end());
    const uint8_t* card = sd::view();
    const uint32_t part = FatAudit::r32(card + 446 + 8);
    const uint8_t* b = card + (size_t)part * 512;
    // a run in the file table is no body
    const uint32_t files = part + FatAudit::r16(b + 14) + 2u * FatAudit::r32(b + 36);
    const auto inBody = [&](long cut) {
        if (cut < 3 || cut + 3 > sectors) return false;
        for (long i = cut - 2; i < cut + 3; ++i)
            if (order[(size_t)i - 1] < files || order[(size_t)i] != order[(size_t)i - 1] + 1) return false;
        return true;
    };
    long runs = 0;
    for (long cut = 0; cut <= sectors; ++cut) {
        if ((inBody(cut) || (cut >= 60 && cut <= sectors - 60)) && cut % 37) continue;
        for (int kind = 0; kind < 3; ++kind) {
            sd::restore(base);
            sd::Faults f;
            f.seed = (uint32_t)(cut * 3 + kind + 1);
            f.cutAfterSectors = cut;
            f.torn = kind == 1 || tornInWord;
            f.tornInWord = tornInWord;
            f.lostOnCut = kind == 2 ? 1 : 0;
            sd::faults = f;
            if (boot()) op();
            sd::faults = sd::Faults{};
            judge(cut, kind);
            ++runs;
        }
    }
    sd::restore(base);
    CHECK(sd::same(base));   // restore() copies back only the sectors it saw written
    return runs;
}

// A cut keep leaves the work of this stop or the one before, and never touches the slot the song came from.
static void testWorkCuts() {
    const auto resumed = [](WorkPlace& at) {
        int missing = 0;
        return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1;
    };
    WorkPlace at;
    int missing = 0;
    baseCard();
    CHECK(boot());
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::None);
    const sd::Image none = sd::copy();
    long lost = 0, wrong = 0, unclean = 0, slotLost = 0;
    long runs = sweep(
        none,
        [] {
            project(1);
            board::card.keepWork(*pj, {4, true}, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++lost;
                return;
            }
            WorkPlace p;
            const int m = resumed(p);
            if (m != 1 && m != -1) ++wrong;
            project(2);
            if (!board::card.keepWork(*pj, {4, true}, *lib) || resumed(p) != 2) ++lost;
        });
    printf("  power cuts, first keep: %ld cuts, %ld wrong, %ld refused afterwards, %ld unclean\n", runs, wrong, lost,
           unclean);
    CHECK(wrong == 0 && lost == 0 && unclean == 0);

    baseCard();
    CHECK(boot());
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    for (int m = 1; m <= 2; ++m) {
        project(m);
        CHECK(board::card.keepWork(*pj, {(int16_t)m, m == 1}, *lib));
    }
    const sd::Image base = sd::copy();
    long older = 0, newer = 0;
    lost = wrong = unclean = 0;
    runs = sweep(
        base,
        [] {
            project(3);
            board::card.keepWork(*pj, {3, true}, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++lost;
                return;
            }
            WorkPlace p;
            const int m = resumed(p);
            if (m == 3) ++newer;
            else if (m == 2) ++older;
            else ++lost;
            if (m > 0 && (p.slot != m || p.edited != (m == 3))) ++wrong;
            if (loaded(4) != 9) ++slotLost;
        });
    printf(
        "  power cuts, a keep: %ld cuts, %ld the last stop, %ld the one before, %ld lost, %ld wrong place, %ld slots touched, %ld unclean\n",
        runs, newer, older, lost, wrong, slotLost, unclean);
    CHECK(older > 0 && newer > 0 && lost == 0 && wrong == 0 && slotLost == 0 && unclean == 0);

    sd::restore(base);
    CHECK(boot());
    static FIL f;
    for (const char* p : {"MY FOLLY/WORK.DBP", "MY FOLLY/WORK.BAK"}) {
        UINT n;
        CHECK(f_open(&f, p, FA_WRITE) == FR_OK);
        CHECK(f_lseek(&f, 3000) == FR_OK);
        CHECK(f_write(&f, "not a project", 13, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Damaged);
    CHECK(loaded(4) == 9);

    sd::resetCounts();
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(sd::stats.sectorsWritten == 0);
}

// 2 and 3 saves: either file can be the newest
static void testDeleteCuts() {
    for (int saves = 2; saves <= 3; ++saves) {
        baseCard();
        CHECK(boot());
        for (int m = 1; m <= saves; ++m) {
            project(m);
            CHECK(board::card.saveSlot(0, *pj, *lib));
        }
        const sd::Image base = sd::copy();
        long old = 0, broken = 0, gone = 0, stayed = 0;
        const long runs = sweep(
            base, [] { board::card.deleteSlot(0); },
            [&](long, int) {
                if (!boot()) {
                    ++broken;
                    return;
                }
                const int m = loaded(0);
                if (m == saves) ++stayed;
                else if (m == -1) ++gone;
                else ++old;
                if (problems(false)) ++broken;
            });
        CHECK(runs > 0 && stayed > 0 && gone > 0);
        CHECK(old == 0);
        CHECK(broken == 0);
        printf(
            "  card: %ld cuts in a delete: %ld kept it, %ld emptied the slot, %ld brought an old save back, %ld left the card damaged\n",
            runs, stayed, gone, old, broken);
    }
}

// The save before a damaged newest is what loads, so it must go last.
static void testDeleteDamaged() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    static FIL f;
    CHECK(f_open(&f, "MY FOLLY/PROJ1.BAK", FA_READ | FA_WRITE) == FR_OK);
    uint8_t b = 0;
    UINT n;
    CHECK(f_lseek(&f, 5000) == FR_OK && f_read(&f, &b, 1, &n) == FR_OK && n == 1);
    b ^= 0xFF;
    CHECK(f_lseek(&f, 5000) == FR_OK && f_write(&f, &b, 1, &n) == FR_OK && n == 1);
    CHECK(f_close(&f) == FR_OK);
    CHECK(boot());
    CHECK(loaded(0) == 1 && board::card.loadFellBack());
    const sd::Image base = sd::copy();
    long lost = 0, kept = 0, gone = 0;
    sweep(
        base, [] { board::card.deleteSlot(0); },
        [&](long, int) {
            SlotInfo si;
            if (!boot()) return;
            const int m = loaded(0);
            if (m == 1) ++kept;
            else if (!board::card.slotInfo(0, si)) ++gone;
            else ++lost;
        });
    CHECK(lost == 0 && kept > 0 && gone > 0);
    printf(
        "  card: cuts in a delete with the newest file damaged: %ld kept the save that loads, %ld emptied the slot, %ld lost it\n",
        kept, gone, lost);
}

static void testExport() {
    baseCard();
    CHECK(boot());
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    static uint8_t chunk[5000];
    for (size_t i = 0; i < sizeof chunk; ++i) chunk[i] = (uint8_t)(i * 7);
    uint8_t head[44];
    memset(head, 0, sizeof head);
    const char* const folder = "Export/MY SONG";
    const auto file = [&](const char* name, int chunks) {
        if (!board::card.exportOpen(folder, name)) return false;
        bool ok = board::card.exportWrite(head, sizeof head);
        for (int i = 0; i < chunks && ok; ++i) ok = board::card.exportWrite(chunk, sizeof chunk);
        memcpy(head, "RIFF", 4);
        ok = ok && board::card.exportRewrite(0, head, sizeof head);
        const bool closed = board::card.exportClose(ok);
        if (closed)
            CHECK(!strncmp(board::card.exportedTo(false), folder, strlen(folder)) &&
                  strchr(board::card.exportedTo(false), '.'));
        return closed && ok;
    };
    static FILINFO fi;
    CHECK(file("Song 1.wav", 200));
    CHECK(f_stat("Export/MY SONG/Song 1.wav", &fi) == FR_OK && fi.fsize == 44 + 200 * sizeof chunk);
    CHECK(file("Song 1.wav", 3));
    CHECK(f_stat("Export/MY SONG/Song 1 (2).wav", &fi) == FR_OK && fi.fsize == 44 + 3 * sizeof chunk);
    CHECK(f_stat("Export/MY SONG/Song 1.wav", &fi) == FR_OK && fi.fsize == 44 + 200 * sizeof chunk);
    CHECK(file("Song 1.mid", 1));
    CHECK(problems(true) == 0);
    {   // the header is written last
        static FIL f;
        uint8_t b[4];
        UINT n;
        CHECK(f_open(&f, "Export/MY SONG/Song 1.wav", FA_READ) == FR_OK && f_read(&f, b, 4, &n) == FR_OK &&
              memcmp(b, "RIFF", 4) == 0);
        f_close(&f);
    }
    // one byte changed on the card behind the open file
    for (const char* const name : {"Damaged.wav", "Damaged.mid"}) {
        CHECK(boot());
        static uint8_t mark[5000];
        memcpy(mark, chunk, sizeof mark);
        memcpy(mark, "BREAKAUDIO", 10);
        CHECK(board::card.exportOpen(folder, name));
        CHECK(board::card.exportWrite(head, sizeof head));
        CHECK(board::card.exportWrite(mark, sizeof mark));
        // so the marked data has left FatFs's buffer
        for (int i = 0; i < 8; ++i) CHECK(board::card.exportWrite(chunk, sizeof chunk));
        CHECK(board::card.exportRewrite(0, head, sizeof head));
        uint8_t* img = sd::image();
        const size_t all = (size_t)sd::sectors() * 512;
        bool hit = false;
        for (size_t i = 0; i + 10 <= all && !hit; ++i)
            if (img[i] == 'B' && !memcmp(img + i, "BREAKAUDIO", 10)) {
                img[i + 40] ^= 0x40;
                hit = true;
            }
        CHECK(hit);
        CHECK(!board::card.exportClose(true));
        CHECK(board::card.lastSaveError() == 101);
        project(4);
        CHECK(board::card.writeProblem() != nullptr);
        CHECK(board::card.saveSlot(2, *pj, *lib));
        CHECK(loaded(2) == 4 && problems(true) == 0);
        CHECK(boot());
        char path[64];
        snprintf(path, sizeof path, "Export/MY SONG/%s", name);
        CHECK(f_stat(path, &fi) == FR_NO_FILE);
        CHECK(loaded(1) == 3);
        CHECK(problems(true) == 0);
    }
    CHECK(boot());
    {
        static FIL f;
        CHECK(f_open(&f, "Export/IN THE WAY", FA_CREATE_NEW | FA_WRITE) == FR_OK && f_close(&f) == FR_OK);
        CHECK(!board::card.exportOpen("Export/IN THE WAY", "Song 1.wav"));
    }
    CHECK(board::card.exportOpen(folder, "Gone.wav"));
    CHECK(board::card.exportWrite(chunk, sizeof chunk));
    CHECK(!board::card.exportClose(false));
    CHECK(f_stat("Export/MY SONG/Gone.wav", &fi) == FR_NO_FILE);
    CHECK(problems(true) == 0);
    CHECK(boot());
    CHECK(board::card.exportOpen(folder, "Bad.wav"));
    sd::faults.writeRejected = 2;
    bool wrote = true;
    for (int i = 0; i < 50 && wrote; ++i) wrote = board::card.exportWrite(chunk, sizeof chunk);
    sd::faults = sd::Faults{};
    CHECK(!wrote);
    CHECK(!board::card.exportClose(false));
    CHECK(boot());
    CHECK(loaded(1) == 3);
    CHECK(problems(true) == 0);
    CHECK(boot());
    CHECK(board::card.exportOpen(folder, "Huge.wav"));
    wrote = true;
    for (int i = 0; i < 20000 && wrote; ++i) wrote = board::card.exportWrite(chunk, sizeof chunk);
    CHECK(!wrote && board::card.lastSaveError() == 100);
    CHECK(!board::card.exportClose(false));
    CHECK(f_stat("Export/MY SONG/Huge.wav", &fi) == FR_NO_FILE);
    CHECK(loaded(1) == 3);
    CHECK(problems(true) == 0);
    project(4);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    baseCard();
    CHECK(boot());
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    const sd::Image base = sd::copy();
    long lost = 0, broken = 0;
    const long runs = sweep(
        base, [&] { file("Song 1.wav", 12); },
        [&](long, int) {
            if (!boot()) {
                ++broken;
                return;
            }
            if (loaded(1) != 3) ++lost;
            project(5);
            if (!board::card.saveSlot(3, *pj, *lib)) ++broken;
        });
    CHECK(runs > 0 && lost == 0 && broken == 0);
    printf("  card: %ld cuts in an export: %ld lost a project, %ld left the card unusable\n", runs, lost, broken);
}

// A sound deleted, and brought back: whole and listed, or gone, and never another one's trouble.
static void testPresetDropCuts() {
    baseCard();
    CHECK(boot());
    int id = -1, sampled = -1;
    PresetRecord synth = preset("Mine", 5), smp = preset("My Kick", 0);
    smp.engine = core::unit::Sampler;
    CHECK(presetSave(synth, -1, id) == PresetSave::Ok && id == kPresetFirstUser);
    CHECK(presetSave(smp, -1, sampled) == PresetSave::Ok && sampled == kPresetFirstSample);
    CHECK(boot());
    const sd::Image base = sd::copy();
    const int before = kCardPresets + 2;
    for (const bool back : {false, true}) {
        long bad = 0, unclean = 0, there = 0, gone = 0;
        const long runs = sweep(
            base,
            [&] {
                presetDrop(sampled);
                if (back) presetBack();
            },
            [&](long, int kind) {
                if (problems(false) && kind != 1) ++unclean;
                CHECK(boot());
                const bool has = presetExists(sampled);
                ++(has ? there : gone);
                if (presetCount() != before - !has || (has && !presetLoad(sampled)) || !presetLoad(id)) ++bad;
                int next = -1;
                PresetRecord r = preset("Next", 9);
                r.engine = core::unit::Sampler;
                if (presetSave(r, -1, next) != PresetSave::Ok || !presetLoad(next)) ++bad;
            });
        printf("  power cuts, a sound deleted%s: %ld cuts, %ld there, %ld gone, %ld wrong, %ld unclean\n",
               back ? " and brought back" : "", runs, there, gone, bad, unclean);
        CHECK(bad == 0 && unclean == 0 && there && gone);
    }

    // a save over it that failed left its journal: a delete after it holds
    sd::restore(base);
    sd::faults = sd::Faults{};
    CHECK(boot());
    sd::Image cut;
    bool found = false;
    for (long at = 1; at < 200 && !found; ++at) {
        sd::restore(base);
        sd::faults = sd::Faults{};
        CHECK(boot());
        sd::faults.cutAfterSectors = at;
        PresetRecord r = preset("Over", 8);
        int same = -1;
        presetSave(r, id, same);
        sd::faults = sd::Faults{};
        sd::powerCycle();
        static FATFS fs;
        FILINFO fi;
        disk.is_initialized[0] = 0;
        found = f_mount(&fs, SDPath, 1) == FR_OK && f_stat("MY FOLLY/PRESET.JNL", &fi) == FR_OK && fi.fsize > 0 &&
            f_unlink("MY FOLLY/PRESETS/1000 Mine.PRS") == FR_OK;
        f_mount(nullptr, SDPath, 0);
    }
    CHECK(found);
    CHECK(boot());
    CHECK(!presetExists(id) && presetCount() == before - 1);
}

static void testPowerCuts() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    sd::Image base = sd::copy();
    long lost = 0, unclean = 0, refused = 0, newer = 0, older = 0;
    long runs = sweep(
        base,
        [] {
            project(3);
            board::card.saveSlot(0, *pj, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++lost;
                return;
            }
            const int m = loaded(0);
            if (m == 3) ++newer;
            else if (m == 2) ++older;
            else ++lost;
            project(4);
            if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 4) ++refused;
            if (problems(false)) ++unclean;
        });
    printf("  power cuts, project: %ld cuts, %ld old kept, %ld new, %ld lost, %ld unclean, %ld refused afterwards\n",
           runs, older, newer, lost, unclean, refused);
    CHECK(lost == 0);
    CHECK(unclean == 0);
    CHECK(refused == 0);
    CHECK(older > 0 && newer > 0);

    // torn inside a word: a refusal is allowed (docs/STORAGE.md), a lost save is not
    long gone = 0, refusals = 0;
    runs = sweep(
        base,
        [] {
            project(3);
            board::card.saveSlot(0, *pj, *lib);
        },
        [&](long, int) {
            const int m = boot() ? loaded(0) : -1;
            if (m != 3 && m != 2) ++gone;
            project(4);
            if (!board::card.saveSlot(0, *pj, *lib)) ++refusals;
        },
        true);
    printf("  power cuts, project, torn inside a word: %ld cuts, %ld lost, %ld refused afterwards\n", runs, gone,
           refusals);
    CHECK(runs > 0 && gone == 0);

    baseCard();
    base = sd::copy();
    unclean = refused = 0;
    runs = sweep(
        base,
        [] {
            project(1);
            board::card.saveSlot(1, *pj, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++refused;
                return;
            }
            project(2);
            if (!board::card.saveSlot(1, *pj, *lib) || loaded(1) != 2) ++refused;
        });
    printf("  power cuts, first save: %ld cuts, %ld unclean, %ld refused afterwards\n", runs, unclean, refused);
    CHECK(unclean == 0);
    CHECK(refused == 0);

    // and a second cut during the repair at the next start
    baseCard();
    CHECK(boot());
    int id = -1;
    PresetRecord own = preset("Preset 0", 5);   // only the player's are written over
    CHECK(presetSave(own, -1, id) == PresetSave::Ok && id == kPresetFirstUser);
    base = sd::copy();
    auto replace = [&] {
        PresetRecord r = preset("Replaced", 77);
        presetSave(r, kPresetFirstUser, id);
    };
    CHECK(boot());
    replace();
    CHECK(!strcmp(presetName(kPresetFirstUser), "Replaced"));
    long badPreset = 0, second = 0;
    long tornInside = 0;   // inside a directory entry: reported, not failed, as real flash tears at pages, if at all
    auto presetWhole = [&] {
        CHECK(boot());
        static FIL f;
        uint8_t body[kPresetMaxBytes + 1];
        UINT n = 0;
        if (f_open(&f, "MY FOLLY/PRESETS/1000 Preset 0.PRS", FA_READ) != FR_OK) return false;
        const bool read = f_read(&f, body, sizeof body, &n) == FR_OK;
        f_close(&f);
        PresetRecord r;
        return read && presetCount() == kCardPresets + 1 && parsePresetFile(body, n, r) == PresetParse::Ok &&
            ((strcmp(r.name, "Replaced") == 0 && n == (UINT)kPresetSize) ||
             (strcmp(r.name, "Preset 0") == 0 && n == (UINT)kPresetSize));
    };
    unclean = 0;
    runs = sweep(base, replace, [&](long cut, int kind) {
        if (problems(false)) ++(kind == 1 ? tornInside : unclean);
        const bool again = kind == 0 && cut < 40;
        sd::Image crashed;
        if (again) crashed = sd::copy();
        if (!presetWhole()) ++badPreset;
        if (problems(false)) ++(kind == 1 ? tornInside : unclean);
        for (long c2 = 0; c2 < 6 && again; ++c2) {
            sd::restore(crashed);
            sd::faults = sd::Faults{};
            sd::faults.cutAfterSectors = c2;
            boot();
            sd::faults = sd::Faults{};
            if (!presetWhole()) ++badPreset;
            if (problems(false)) ++unclean;
            ++second;
        }
    });
    printf(
        "  power cuts, preset replace: %ld cuts, %ld more during the repair, %ld presets lost, %ld unclean, %ld after a tear inside an entry\n",
        runs, second, badPreset, unclean, tornInside);
    CHECK(badPreset == 0);
    CHECK(unclean == 0);
    testPresetDropCuts();

    // the sweep must catch a bad save: here the project is written over itself
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    base = sd::copy();
    lost = 0;
    sweep(
        base,
        [] {
            static FIL f;
            struct : ByteSink {
                bool write(const void* d, size_t n) override {
                    UINT p;
                    return f_write(&f, d, (UINT)n, &p) == FR_OK;
                }
            } sink;
            project(2);
            if (f_open(&f, "MY FOLLY/PROJ1.DBP", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK) {
                writeProject(*pj, sink, lib);
                f_close(&f);
            }
        },
        [&](long, int) {
            if (!boot() || loaded(0) < 0) ++lost;
        });
    printf("  power cuts, a save done badly: %ld projects lost (the sweep must see these)\n", lost);
    CHECK(lost > 0);
}

// One 32-byte line of a preset's name in the FAT: the card reads, and must not be written.
static void testDamagedCard() {
    baseCard();
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const uint32_t fat1 = part + FatAudit::r16(b + 14), size = FatAudit::r32(b + 36);
    for (uint32_t f = 0; f < 2; ++f)
        memcpy(img + (size_t)(fat1 + f * size) * 512 + 96,
               "\xff\xff\xff\x0f\x1a\0\0\0\x98\x35\0\0"
               "0011 Chorus Arp.PRS",
               32);
    std::vector<uint8_t> before(img, img + (size_t)sd::sectors() * 512);
    CHECK(boot());
    const int listed = presetCount();
    CHECK(listed > 3);
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    CHECK(board::card.writeProblem() != nullptr);
    PresetRecord r = preset("New one", 1);
    int id = -1;
    CHECK(presetSave(r, -1, id) == PresetSave::WriteFailed);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    CHECK(presetCount() == listed);
    printf("  card: a damaged file table is refused: \"%s\", nothing written, still read\n",
           board::card.writeProblem());
}

static void testWriteErrors() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    const sd::Image base = sd::copy();
    long bad = 0, runs = 0;
    for (long n = 0; n < 60; ++n) {
        sd::restore(base);
        sd::faults = sd::Faults{};
        CHECK(boot());
        sd::faults.writeRejected = n;
        project(2);
        const bool saved = board::card.saveSlot(0, *pj, *lib);
        const bool hit = sd::faults.writeRejected < 0;
        sd::faults = sd::Faults{};
        if (hit && saved) ++bad;
        if (hit && !board::card.writeProblem()) ++bad;
        const int m = loaded(0);
        if (saved ? m != 2 : m != 1) ++bad;
        project(3);
        if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 3) ++bad;
        if (board::card.writeProblem()) ++bad;
        if (hit && !board::card.poll()) ++bad;   // the main loop hears of a restart once
        if (board::card.poll()) ++bad;
        if (problems(false) != 0) ++bad;
        CHECK(boot());
        if (loaded(0) != 3) ++bad;
        ++runs;
    }
    printf("  card: %ld writes failed in a save, %ld wrong\n", runs, bad);
    CHECK(bad == 0);
}

static void pin(bool in) { gDetectPort.IDR = in ? 0 : SDMMC2_DETECT_Pin; }
// how often the main loop, run for `ms`, heard that the card started again
static int loopFor(uint32_t ms) {
    int again = 0;
    for (const uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 < ms;) again += board::card.poll();
    return again;
}

static void testCardComesBack() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));

    // open for less than the switch is given
    pin(false);
    CHECK(board::card.mounted());
    pin(true);
    CHECK(loaded(0) == 1);
    pin(false);
    CHECK(loopFor(20) == 0 && board::card.mounted());
    pin(true);
    CHECK(loopFor(200) == 0);
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    CHECK(board::card.restarts() == 0);

    pin(false);
    CHECK(loopFor(200) == 0 && !board::card.mounted());
    CHECK(!board::card.saveSlot(0, *pj, *lib) && loaded(0) == -1);
    CHECK(board::card.writeProblem() == nullptr);
    pin(true);
    CHECK(loopFor(200) == 1 && board::card.mounted());
    CHECK(loaded(0) == 2);
    project(3);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 3);
    CHECK(problems(true) == 0);

    pin(false);
    CHECK(!boot());
    CHECK(loopFor(200) == 0 && !board::card.saveSlot(1, *pj, *lib));
    pin(true);
    CHECK(loopFor(200) == 1);
    CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 3);

    // left alone after a few tries, until it is put back
    CHECK(boot());
    for (int k = 0; k < 4; ++k) {
        CHECK(board::card.writeProblem() == nullptr || board::card.canRetry());
        sd::faults.writeRejected = 0;
        CHECK(!board::card.saveSlot(0, *pj, *lib));
        CHECK(sd::faults.writeRejected < 0);
    }
    sd::faults = sd::Faults{};
    CHECK(board::card.writeProblem() != nullptr && !board::card.canRetry());
    long sent = sd::stats.sectorsWritten;
    CHECK(!board::card.saveSlot(0, *pj, *lib) && sd::stats.sectorsWritten == sent);
    CHECK(loaded(0) == 3);
    pin(false);
    loopFor(200);
    pin(true);
    CHECK(loopFor(200) >= 1 && board::card.saveSlot(0, *pj, *lib));

    sd::faults.transferFails = 0;
    sd::faults.transferHangs = 1;
    loaded(0);
    sd::faults = sd::Faults{};
    CHECK(board::card.writeProblem() != nullptr && board::card.canRetry());
    project(5);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 5);
    CHECK(problems(true) == 0);
    printf(
        "  card: a knock is ignored, a card put back or put in late saves, a fault costs one save, a dead card is left alone\n");
}

// PRISM's pack stays open from the start: a card started again takes the file with it.
static void testPackSurvives() {
    baseCard();
    static FATFS fs;
    static FIL f;
    UINT n;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    std::vector<uint8_t> pack(20000);
    for (size_t i = 0; i < pack.size(); ++i) pack[i] = (uint8_t)(i * 31 + (i >> 8));
    const auto putPack = [&](size_t bytes) {
        CHECK(f_open(&f, "MY FOLLY/PACKS/PRISM/BANKS.NPK", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
        CHECK(f_write(&f, pack.data(), (UINT)bytes, &n) == FR_OK && n == bytes);
        CHECK(f_close(&f) == FR_OK);
    };
    CHECK(f_mkdir("MY FOLLY/PACKS") == FR_OK && f_mkdir("MY FOLLY/PACKS/PRISM") == FR_OK);
    putPack(pack.size());
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    storage::NpkSource* src = board::card.openBanks();
    CHECK(src && src->size() == pack.size());
    if (!src) return;
    std::vector<uint8_t> got(5000);
    const auto reads = [&] {
        std::fill(got.begin(), got.end(), 0);
        return src->readAt(7001, got.data(), (uint32_t)got.size()) &&
            memcmp(got.data(), pack.data() + 7001, got.size()) == 0;
    };
    CHECK(reads());
    project(1);
    sd::faults.writeRejected = 2;
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults = sd::Faults{};
    CHECK(reads());
    CHECK(board::card.saveSlot(0, *pj, *lib) && reads());
    pin(false);
    loopFor(200);
    CHECK(!reads());
    pin(true);
    loopFor(200);
    CHECK(reads());
    // another pack: its banks lie elsewhere
    pin(false);
    loopFor(200);
    sd::powerCycle();
    disk.is_initialized[0] = 0;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    putPack(15000);
    f_mount(nullptr, SDPath, 0);
    pin(true);
    loopFor(200);
    CHECK(!reads());
    printf("  card: the open bank pack reads on after a fault and after a pull, and not from another card's pack\n");
}

static void testReviewCases() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    sd::faults.writeRejected = 3;
    project(3);
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults = sd::Faults{};
    CHECK(loaded(0) == 2);
    CHECK(boot());
    CHECK(loaded(0) == 2);
    CHECK(loaded(0) == 2);

    // a fresh card has no preset folder
    sd::open(90000);
    sd::format(1);
    CHECK(boot());
    PresetRecord r = preset("First", 1);
    int id = -1;
    CHECK(presetSave(r, -1, id) == PresetSave::Ok);
    CHECK(boot());
    CHECK(presetCount() == kCardPresets - 40 + 1);
    CHECK(problems(true) == 0);

    // a computer sets its dirty flag in the first boot sector only; and a backup never written
    baseCard();
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    img[(size_t)part * 512 + 65] |= 1;
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    baseCard();
    img = sd::image();
    memset(img + (size_t)(part + 6) * 512, 0, 512);
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    // a backup that describes another volume
    baseCard();
    img = sd::image();
    img[(size_t)(part + 6) * 512 + 13] = 8;
    CHECK(boot());
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));

    baseCard();
    img = sd::image();
    memcpy(img + 446 + 32, img + 446, 16);
    memset(img + 446, 0, 16);
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));

    // the newest file rots: the next save goes over it, not the good one
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    f_mount(nullptr, SDPath, 0);
    {
        CHECK(boot());
        static FIL f;
        UINT n;
        CHECK(f_open(&f, "MY FOLLY/PROJ1.BAK", FA_OPEN_EXISTING | FA_WRITE) == FR_OK);
        CHECK(f_lseek(&f, 1000) == FR_OK);
        CHECK(f_write(&f, "x", 1, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(boot());
    CHECK(loaded(0) == 1);
    CHECK(board::card.loadFellBack());
    const sd::Image rotten = sd::copy();
    long lost = 0;
    for (long cut = 0; cut < 400; cut += 3) {
        sd::restore(rotten);
        sd::faults = sd::Faults{};
        CHECK(boot());
        sd::faults.cutAfterSectors = cut;
        project(3);
        board::card.saveSlot(0, *pj, *lib);
        sd::faults = sd::Faults{};
        CHECK(boot());
        if (loaded(0) < 0) ++lost;
    }
    CHECK(lost == 0);

    printf("  card: the review's cases hold, %ld cuts on a rotten newest file lost nothing\n", lost);
}

// Free clusters full of old data: a folder that grows must never run into it.
static void testFolderGrowth() {
    sd::open(600000);
    sd::format(8);
    sd::powerCycle();
    CHECK(boot());
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const size_t data = part + FatAudit::r16(b + 14) + 2u * FatAudit::r32(b + 36);
    // entries of a file on clusters in use
    uint8_t old[32];
    memset(old, 0, sizeof old);
    memcpy(old, "OLDFILE BIN", 11);
    old[11] = 0x20;
    old[26] = 3;
    old[28] = 0xFF;
    for (size_t i = data * 512 + 8 * 512; i + 32 <= (size_t)sd::sectors() * 512; i += 32)
        memcpy(sd::image() + i, old, 32);
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    int id = -1;
    int made = 0;
    auto add = [&](int n) {
        char name[24];
        snprintf(name, sizeof name, "Preset number %d", n);
        PresetRecord r = preset(name, n % 100);
        return presetSave(r, -1, id);
    };
    // just short of the folder's first cluster filling up
    while (made < 41) {
        CHECK(add(made) == PresetSave::Ok);
        ++made;
    }
    const sd::Image base = sd::copy();
    long refused = 0, failed = 0, unclean = 0, runs = 0;
    for (long cut = 0; cut < 70; ++cut) {
        sd::restore(base);
        sd::faults = sd::Faults{};
        CHECK(boot());
        sd::faults.cutAfterSectors = cut;
        for (int k = 0; k < 4 && !sd::poweredOff(); ++k) add(made + k);
        sd::faults = sd::Faults{};
        if (problems(false)) ++unclean;
        CHECK(boot());
        for (int k = 0; k < 80; ++k) {
            const PresetSave r = add(made + k);
            if (r != PresetSave::Ok && r != PresetSave::Exists) {
                ++failed;
                if (board::card.writeProblem()) ++refused;
                break;
            }
        }
        if (problems(false)) ++unclean;
        ++runs;
    }
    printf("  card: a folder growing, %ld cuts: %ld saves failed, %ld refused, %ld unclean\n", runs, failed, refused,
           unclean);
    CHECK(failed == 0);
    CHECK(unclean == 0);
}

// Old data behind a folder's end mark must not come back as entries.
static void testFolderTail() {
    sd::open(600000);
    sd::format(8);
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    f_mount(nullptr, SDPath, 0);
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const size_t data = part + FatAudit::r16(b + 14) + 2u * FatAudit::r32(b + 36);
    const FatAudit before(img);
    (void)before;
    // a dead entry a few places past the end mark
    uint8_t* root = img + data * 512;
    size_t end = 0;
    while (root[end] != 0) end += 32;
    memcpy(root + end + 96, "GHOST   BIN\x20", 12);
    root[end + 96 + 26] = 3;
    root[end + 96 + 28] = 0xFF;
    CHECK(boot());
    for (int m = 0; m < 12; ++m) {
        char name[24];
        snprintf(name, sizeof name, "PROBE%02d.BIN", m);
        static FIL f;
        if (m == 0) CHECK(board::card.beginWrite());
        CHECK(f_open(&f, name, FA_CREATE_NEW | FA_WRITE) == FR_OK);
        f_close(&f);
    }
    CHECK(problems(true) == 0);
    FatAudit a(sd::view());
    CHECK(a.files.count("/GHOST.BIN") == 0);
    printf("  card: old data behind a folder's end is cleared before it can come back\n");
}

static void testAttackCases() {
    int id = -1;
    baseCard();
    CHECK(boot());
    {
        static FIL f;
        CHECK(f_open(&f, "MY FOLLY/PRESETS/1000 Again.PRS", FA_CREATE_NEW | FA_WRITE) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(boot());
    PresetRecord r = preset("Again", 3);
    CHECK(presetSave(r, -1, id) == PresetSave::Ok);
    CHECK(boot());
    CHECK(presetCount() == kCardPresets + 1);

    baseCard();
    CHECK(boot());
    sd::resetCounts();
    CHECK(boot());
    CHECK(sd::stats.sectorsWritten == 0);

    // one bad bit in the older file's count must not make it the newer
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(3);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    {
        static FIL f;
        CHECK(f_open(&f, "MY FOLLY/PROJ1.BAK", FA_OPEN_EXISTING | FA_WRITE | FA_READ) == FR_OK);
        CHECK(f_lseek(&f, f_size(&f) - 16) == FR_OK);
        UINT n;
        const uint8_t highBit = 0x40;
        CHECK(f_lseek(&f, f_size(&f) - 13) == FR_OK);
        CHECK(f_write(&f, &highBit, 1, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(boot());
    CHECK(loaded(0) == 3);

    // the save being taken back is the last good copy
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    {
        static FIL f;
        UINT n;
        CHECK(f_open(&f, "MY FOLLY/PROJ1.DBP", FA_OPEN_EXISTING | FA_WRITE) == FR_OK);
        CHECK(f_lseek(&f, 1000) == FR_OK);
        CHECK(f_write(&f, "x", 1, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(loaded(0) == 2);

    baseCard();
    CHECK(boot());
    FILINFO fi;
    CHECK(f_stat("MY FOLLY/PRESETS/INDEX.PIX", &fi) == FR_NO_FILE);
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    presetsWriteIndex();
    CHECK(f_stat("MY FOLLY/PRESETS/INDEX.PIX", &fi) == FR_OK);
    sd::resetCounts();
    CHECK(boot());
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(presetCount() == kCardPresets);
    printf("  card: the attack's small cases hold\n");
}

// The board's soak test must stop when the cache rules are broken.
static void testSoak() {
    baseCard();
    CHECK(boot());
    project(1);
    board::soakStart(300);
    while (board::soakStatus.running) board::soakStep(*pj, *scratch, *lib);
    CHECK(board::soakStatus.error == 0);
    CHECK(board::soakStatus.rounds == 300);
    CHECK(board::soakStatus.projectSaves == 37 && board::soakStatus.presetSaves == 18 &&
          board::soakStatus.cardChecks == 4);
    CHECK(problems(true) == 0);
    printf("  soak: %u rounds, %u writes, %u reads, %u MB, clean\n", board::soakStatus.rounds,
           board::soakStatus.fileWrites, board::soakStatus.fileReads, board::soakStatus.megabytes);

    baseCard();
    CHECK(boot());
    sd::faults.noClean = true;
    sd::faults.noInvalidateBefore = true;
    sd::faults.evictPercent = 20;
    board::soakStart(300);
    while (board::soakStatus.running) board::soakStep(*pj, *scratch, *lib);
    sd::faults = sd::Faults{};
    printf("  soak on a build with no cache rules: stopped in round %u, error %u\n", board::soakStatus.errorRound,
           board::soakStatus.error);
    CHECK(board::soakStatus.error != 0);
}

static void testTakes() {
    const uint32_t frames = 30000;
    auto take = [&](int mark) -> int {
        board::card.openPool();
        size_t room = 0;
        int16_t* at = board::card.lendPool(room);
        CHECK(at != nullptr && room >= frames);
        for (uint32_t i = 0; i < frames; ++i) at[i] = (int16_t)(i * 7 + mark);
        const int n = board::card.keepRecording(*lib, frames, 44100, "PAPER TRAM");
        board::card.keepLateTakes(*lib);
        return n;
    };
    auto whole = [&](const char* path, int mark, bool& there) {
        static FIL f;
        FILINFO fi;
        there = f_stat(path, &fi) == FR_OK && fi.fsize != 0;
        if (!there) return true;
        if (fi.fsize != 44 + frames * 2 || f_open(&f, path, FA_READ) != FR_OK) return false;
        static int16_t d[30000];
        UINT n = 0;
        f_lseek(&f, 44);
        const bool ok = f_read(&f, d, frames * 2, &n) == FR_OK && n == frames * 2;
        f_close(&f);
        if (!ok) return false;
        for (uint32_t i = 0; i < frames; ++i)
            if (d[i] != (int16_t)(i * 7 + mark)) return false;
        return true;
    };
    baseCard();
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(take(1) >= 0);
    CHECK(strncmp(lib->items[0].name, "UNSAV", 5) != 0);
    bool there = false;
    CHECK(whole("Sample/REC/PAPER TAKE 1.wav", 1, there) && there);
    CHECK(problems(true) == 0);
    const sd::Image base = sd::copy();
    long bad = 0, unclean = 0, kept = 0, none = 0, stuck = 0;
    const long runs = sweep(
        base,
        [&] {
            new (lib) SampleLib;
            take(2);
        },
        [&](long, int kind) {
            if (kind != 1 && problems(false)) ++unclean;
            if (!boot()) {
                ++bad;
                return;
            }
            bool t2 = false, t1 = false;
            if (!whole("Sample/REC/PAPER TAKE 1.wav", 1, t1) || !t1) ++bad;
            if (!whole("Sample/REC/PAPER TAKE 2.wav", 2, t2)) ++bad;
            ++(t2 ? kept : none);
            new (lib) SampleLib;
            if (take(3) < 0 || !strncmp(lib->items[0].name, "UNSAV", 5)) ++stuck;
        });
    printf("  takes, power cuts: %ld cuts, %ld saved, %ld not, %ld bad, %ld unclean, %ld could not record afterwards\n",
           runs, kept, none, bad, unclean, stuck);
    CHECK(bad == 0 && unclean == 0 && stuck == 0);

    // the card spells it Sample/Rec, the index REC
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Rec") == FR_OK);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 1);
    const int taken = take(5);
    CHECK(taken >= 0 && strncmp(lib->items[taken].name, "UNSAV", 5) != 0);
    char key[48];
    lib->keyOf(taken, key, sizeof key);
    CHECK(strcmp(key, "REC/PAPER TAKE 1.wav") == 0);
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 2);
    const int found = lib->find(key);
    char real[48];
    if (found >= 0) lib->keyOf(found, real, sizeof real);
    CHECK(found >= 0 && strcmp(real, "Rec/PAPER TAKE 1.wav") == 0);
    CHECK(strcmp(lib->cats[lib->items[found].cat], "REC") == 0);
    printf("  takes: a key with other capitals finds %s\n", real);

    {   // read a kilobyte at a time: a line cut at the edge waits for the rest
        baseCard();
        CHECK(boot());
        CHECK(f_mkdir("Sample/Keys") == FR_OK);
        FIL f;
        UINT n = 0;
        auto put = [&](const char* path, const std::string& body) {
            CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK &&
                  f_write(&f, body.data(), (UINT)body.size(), &n) == FR_OK && f_close(&f) == FR_OK);
        };
        put("Sample/Keys/Rhodes.wav", "RIFF");
        put("Sample/Keys/Pad.wav", "RIFF");
        put("Sample/Keys/Other.wav", "RIFF");
        std::string tags = "# name\trole\troot\n";
        while (tags.size() < 1000) tags += "Not here.wav\tLEAD\t60\t-20.0\t-\t1.000\n";
        tags += "Rhodes.wav\tCHORD\t48\t-20.0\t-\t1.000\nPAD.WAV\tPAD\t57\n";
        put("Sample/Keys/TAGS.TXT", tags);
        new (lib) SampleLib;
        const int indexed = board::card.indexSamples(*lib);
        int tagsTxt = 0;
        for (int i = 0; i < lib->count; ++i)
            tagsTxt += lib->items[i].path && strstr(lib->items[i].path, "TAGS") != nullptr;
        CHECK(indexed >= 3 && tagsTxt == 0);
        int rh = -1, pd = -1, ot = -1;
        for (int i = 0; i < lib->count; ++i) {
            if (!strcmp(lib->items[i].name, "Rhodes")) rh = i;
            if (!strcmp(lib->items[i].name, "Pad")) pd = i;
            if (!strcmp(lib->items[i].name, "Other")) ot = i;
        }
        CHECK(rh >= 0 && lib->items[rh].role == (uint8_t)app::Role::Chord && lib->items[rh].root == 48);
        CHECK(pd >= 0 && lib->items[pd].role == (uint8_t)app::Role::Pad && lib->items[pd].root == 57);
        CHECK(ot >= 0 && lib->items[ot].role == (uint8_t)app::Role::Chord && lib->items[ot].root == 0);
        printf("  tags: TAGS.TXT across the read buffer's edge, the folder's role for the rest\n");
    }

    baseCard();
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const uint32_t fat1 = part + FatAudit::r16(b + 14), size = FatAudit::r32(b + 36);
    for (uint32_t f = 0; f < 2; ++f)
        memcpy(img + (size_t)(fat1 + f * size) * 512 + 96,
               "\xff\xff\xff\x0f\x1a\0\0\0\x98\x35\0\0"
               "0011 Chorus Arp.PRS",
               32);
    std::vector<uint8_t> before(img, img + (size_t)sd::sectors() * 512);
    CHECK(boot());
    new (lib) SampleLib;
    const int kept2 = take(4);
    CHECK(kept2 >= 0 && strncmp(lib->items[kept2].name, "UNSAV", 5) == 0);
    CHECK(board::card.lastSaveError() != 0);
    CHECK(board::card.writeProblem() != nullptr);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    printf("  takes: a refused card keeps the take in memory and is not written\n");

    // takes made with no card in
    baseCard();
    pin(false);
    CHECK(!boot());
    new (lib) SampleLib;
    static int16_t drums[app::kFactoryFrames];
    app::buildFactorySamples(*lib, drums, app::kFactoryFrames);
    const int builtIn = lib->count;
    CHECK(board::card.indexSamples(*lib) == 0);
    project(1);
    board::card.loadProjectSamples(*lib, *pj);
    int sound = 0;
    for (int i = 0; i < builtIn; ++i) sound += lib->items[i].data != nullptr;
    CHECK(builtIn > 0 && sound == builtIn);
    const int late = take(5), late2 = take(6);
    board::card.endLend();
    CHECK(late >= 0 && late2 >= 0 && !strncmp(lib->items[late].name, "UNSAV", 5) && !lib->items[late].path);
    const int16_t* audio = lib->items[late].data;
    const std::vector<int16_t> was(audio, audio + lib->items[late].length);
    CHECK(board::card.hasLateTakes(*lib) && !board::card.hasLateTakes(*lib, true));
    CHECK(board::card.keepLateTakes(*lib) == 2 && !strncmp(lib->items[late].name, "UNSAV", 5));
    board::card.loadProjectSamples(*lib, *pj);   // another song comes, and they stay: nobody else has them
    CHECK(lib->items[late].data && lib->items[late2].data && lib->items[late].data != lib->items[late2].data &&
          !memcmp(lib->items[late].data, was.data(), was.size() * 2));
    CHECK(board::card.cacheUsedBytes() == 2 * (lib->items[late].length + lib->items[late2].length));
    pin(true);
    CHECK(loopFor(200) == 1 && board::card.hasLateTakes(*lib, true));
    CHECK(board::card.keepLateTakes(*lib) == 0 && !board::card.hasLateTakes(*lib));
    CHECK(!strncmp(lib->items[late].name, "PAPER TAKE ", 11) && lib->items[late].path && lib->items[late2].path &&
          strcmp(lib->items[late].path, lib->items[late2].path));
    project(1);
    pj->sounds[0].engine = core::unit::Sampler;
    pj->sounds[0].params[0] = (int16_t)late;
    board::card.loadProjectSamples(*lib, *pj);
    CHECK(lib->items[late].data && lib->items[late].length == was.size() &&
          !memcmp(lib->items[late].data, was.data(), was.size() * 2));
    CHECK(problems(true) == 0);
    printf("  takes: made with no card, on the card once it is back\n");

    // while a song plays: a piece a pass
    using Keep = board::Card::Keep;
    const auto begin = [&](int mark, const char* song = "PAPER TRAM") {
        size_t room = 0;
        int16_t* at = board::card.lendPool(room);
        for (uint32_t i = 0; i < frames; ++i) at[i] = (int16_t)(i * 7 + mark);
        const int n = board::card.keepRecording(*lib, frames, 44100, song);
        board::card.endLend();
        return n;
    };
    const auto comes = [&](bool checked) {
        baseCard();
        CHECK(boot());
        new (lib) SampleLib;
        board::card.indexSamples(*lib);
        board::card.openPool();
        while (checked && board::card.checkSome()) {}
    };
    comes(true);
    int n = begin(1), pieces = 0;
    char named[48];
    lib->keyOf(n, named, sizeof named);
    CHECK(board::card.takeGoes() && !strcmp(named, "REC/PAPER TAKE 1.wav") && board::card.lastSaveError() == 0);
    project(1);
    pj->sounds[0].engine = core::unit::Sampler;
    pj->sounds[0].params[0] = (int16_t)n;
    CHECK(board::card.beginKeep(*pj, {1, true}, *lib));   // the song beside it
    Keep k = Keep::More, song = Keep::More;
    long most = 0;
    const auto moved = [] { return sd::stats.sectorsWritten + sd::stats.sectorsRead; };
    while (k == Keep::More) {
        const long was = moved();
        k = board::card.takeSome();
        most = std::max(most, moved() - was);
        ++pieces;
        if (song == Keep::More) song = board::card.keepSome();
    }
    while (song == Keep::More) song = board::card.keepSome();
    CHECK(k == Keep::Done && song == Keep::Done && !board::card.takeGoes() && !board::card.hasLateTakes(*lib));
    CHECK(whole("Sample/REC/PAPER TAKE 1.wav", 1, there) && there);
    CHECK(problems(true) == 0);
    printf("  takes: in %d pieces of %ld sectors at most, a song kept meanwhile\n", pieces, most);
    CHECK(most < 40);

    // the card goes at any piece: it stays in memory under another name, and goes to the card that comes back
    int gone = 0;
    for (int at = 0; at < pieces; ++at) {
        comes(true);
        n = begin(2);
        for (int i = 0; i < at; ++i) CHECK(board::card.takeSome() == Keep::More);
        pin(false);
        loopFor(200);
        CHECK(board::card.takeSome() == Keep::Failed && board::card.lastSaveError() != 0);
        CHECK(!strncmp(lib->items[n].name, "UNSAV", 5) && !lib->items[n].path && lib->items[n].data);
        pin(true);
        CHECK(loopFor(200) == 1 && board::card.hasLateTakes(*lib, true));
        CHECK(board::card.keepLateTakes(*lib) == 0 && !strncmp(lib->items[n].name, "PAPER TAKE ", 11));
        char path[48] = "Sample/";
        CHECK(lib->items[n].path && whole(strcat(path, lib->items[n].path), 2, there) && there);
        ++gone;
    }
    printf("  takes: the card pulled out at each of %d pieces\n", gone);

    // it waits for the card's check; a name the list doesn't have is left alone; the next take ends the one before
    comes(false);
    static FIL other;
    CHECK(f_mkdir("Sample/REC") == FR_OK &&
          f_open(&other, "Sample/REC/PAPER TAKE 1.wav", FA_CREATE_NEW | FA_WRITE) == FR_OK);
    CHECK(f_close(&other) == FR_OK);
    SampleItem& odd = lib->items[lib->count++];   // no take's name
    odd = {};
    strcpy(odd.name, "PAPER TAKE 20260101");
    odd.path = "REC/PAPER TAKE 20260101.wav";
    n = begin(3);
    CHECK(board::card.takeSome() == Keep::Idle && board::card.takeGoes());
    while (board::card.checkSome()) {}
    CHECK(board::card.takeSome() == Keep::More);
    const int second = begin(4);
    CHECK(!strcmp(lib->items[n].path, "REC/PAPER TAKE 2.wav") && whole("Sample/REC/PAPER TAKE 2.wav", 3, there) &&
          there);
    CHECK(board::card.keepLateTakes(*lib) == 0 && !strcmp(lib->items[second].path, "REC/PAPER TAKE 3.wav"));
    CHECK(whole("Sample/REC/PAPER TAKE 3.wav", 4, there) && there);
    n = begin(5);   // an export writes through the same file: the take is finished first
    CHECK(board::card.takeSome() == Keep::More && board::card.exportOpen("Song", "x.wav") && !board::card.takeGoes());
    CHECK(whole("Sample/REC/PAPER TAKE 4.wav", 5, there) && there && !board::card.exportClose(false));

    // The write fails after a song named the file: takes of its song and of another in between change nothing for it.
    comes(true);
    n = begin(6, "PAPER TRAM");
    CHECK(board::card.takeSome() == Keep::More && !strcmp(lib->items[n].path, "REC/PAPER TAKE 1.wav"));
    pin(false);
    loopFor(200);
    CHECK(board::card.takeSome() == Keep::Failed);
    pin(true);
    CHECK(loopFor(200) == 1);
    const int tin = begin(7, "TIN"), paper = begin(8, "PAPER BOAT");
    CHECK(board::card.keepLateTakes(*lib) == 0 && !strcmp(lib->items[tin].path, "REC/TIN TAKE 1.wav") &&
          !strcmp(lib->items[paper].path, "REC/PAPER TAKE 2.wav") &&
          !strcmp(lib->items[n].path, "REC/PAPER TAKE 1.wav"));
    CHECK(whole("Sample/REC/PAPER TAKE 1.wav", 6, there) && there);

    // after 9999 a free number is taken
    comes(true);
    const auto lists = [&](const char* name, const char* path) {
        SampleItem& it = lib->items[lib->count++];
        it = {};
        strcpy(it.name, name);
        it.path = path;
    };
    lists("PAPER TAKE 9999", "REC/PAPER TAKE 9999.wav");
    n = begin(9, "PAPER");
    CHECK(board::card.keepLateTakes(*lib) == 0 && !strcmp(lib->items[n].path, "REC/PAPER TAKE 1.wav"));

    // a song called UNSAVED, with no room for paths: a take that has its file is not a late one
    comes(true);
    n = begin(10, "UNSAVED");
    CHECK(board::card.keepLateTakes(*lib) == 0 && !strcmp(lib->items[n].name, "UNSAVED TAKE 1"));
    lib->items[n].path = nullptr;
    CHECK(!board::card.hasLateTakes(*lib));
    CHECK(problems(true) == 0);
}

// Heap blocks of a backdrop's size are counted, as the board's SDRAM never gives one back.
static long gBigBlocks = 0;
static long gFirmwareBytes = -1;   // while >= 0, every byte taken, given back or not, as the board's bump heap sees it
void* operator new(size_t n) {
    if (gFirmwareBytes >= 0 && !gHeapOpen) gFirmwareBytes += (long)n;
    void* p = malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
void* operator new[](size_t n) {
    if (gFirmwareBytes >= 0 && !gHeapOpen) gFirmwareBytes += (long)n;
    if (n >= gfx::kBackdropHeader + 1000 && n <= gfx::kBackdropFileMax) ++gBigBlocks;
    void* p = malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete[](void* p) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }

static std::vector<uint8_t> backdropFile(const char* world) {
    std::vector<uint8_t> v;
    if (FILE* f = fopen((std::string(DBOY_BACKDROP_DIR) + "/" + world + ".nbd").c_str(), "rb")) {
        uint8_t b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
        fclose(f);
    }
    return v;
}

static void putFile(const char* path, const std::vector<uint8_t>& d) {
    static FIL f;
    UINT n;
    CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK);
    CHECK(f_write(&f, d.data(), (UINT)d.size(), &n) == FR_OK && n == d.size());
    CHECK(f_close(&f) == FR_OK);
}

// A song in a format this build refuses is still ours: named, not loaded, and a save or a keep may replace it.
static void testOldSong() {
    std::vector<uint8_t> old;
    if (FILE* f = fopen(DBOY_STORAGE_FIXTURES "/before_pitch_song.nmpj", "rb")) {
        uint8_t part[4096];
        for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) old.insert(old.end(), part, part + n);
        fclose(f);
    }
    CHECK(!old.empty());
    baseCard();
    CHECK(boot());
    putFile("MY FOLLY/PROJ7.DBP", old);
    putFile("MY FOLLY/WORK.DBP", old);
    CHECK(boot());
    app::SlotInfo si;
    CHECK(board::card.slotInfo(6, si) && !si.other && si.name[0]);
    int missing = 0;
    makeDefaultProject(*pj);
    pj->bpm = 77;
    CHECK(!board::card.loadSlot(6, *pj, *scratch, *lib, missing) && pj->bpm == 77);
    WorkPlace at;
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) != board::Card::Work::Loaded && pj->bpm == 77);
    pj->bpm = 91;
    CHECK(board::card.keepWork(*pj, {6, true}, *lib));
    CHECK(board::card.saveSlot(6, *pj, *lib));
    CHECK(boot());
    makeDefaultProject(*pj);
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded && pj->bpm == 91);
    makeDefaultProject(*pj);
    CHECK(board::card.loadSlot(6, *pj, *scratch, *lib, missing) && pj->bpm == 91);
    CHECK(!problems(false));
}

static void testBackdrops() {
    const std::vector<uint8_t> ff = backdropFile("fireflies"), sand = backdropFile("sandpile"),
                               figures = backdropFile("pets_cast");
    CHECK(!ff.empty() && !sand.empty() && figures.size() > gfx::kBackdropHeader && figures.size() < ff.size());
    gfx::Backdrop want;
    CHECK(gfx::Backdrop::parse(ff.data(), ff.size(), want));
    std::vector<uint8_t> bad = sand;
    bad[5] = 15;   // claims 15 colours, so index 15 names none,
    bad.back() = 0xFF;   // which only the whole-file check finds
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/BD") == FR_OK);
    putFile("MY FOLLY/BD/bd00011.nbd", ff);
    putFile("MY FOLLY/BD/BD00014.NBD", sand);
    for (int i = 0; i < 5; ++i) {   // good headers, bad files: one block between them
        char p[32];
        snprintf(p, sizeof p, "MY FOLLY/BD/bd%05d.nbd", 20 + i);
        putFile(p, bad);
    }
    putFile("MY FOLLY/BD/bd00030.nbd", std::vector<uint8_t>(ff.begin(), ff.begin() + 5000));
    putFile("MY FOLLY/BD/bd00031.nbd", figures);   // only a sheet of figures may leave rows out
    putFile("MY FOLLY/BD/bd01011.nbd", figures);
    std::vector<uint8_t> small = figures;
    small[5] = 15;
    small.back() = 0xFF;
    putFile("MY FOLLY/BD/bd01012.nbd", bad);
    putFile("MY FOLLY/BD/bd01013.nbd", small);   // shorter than the block it reads into: that keeps its size,
    putFile("MY FOLLY/BD/bd01014.nbd", ff);   // so a whole picture still fits it
    putFile("MY FOLLY/BD/bd00000.nbd", ff);
    putFile("MY FOLLY/BD/bd70000.nbd", ff);
    putFile("MY FOLLY/BD/bd011.nbd", ff);   // a three-digit name
    putFile("MY FOLLY/BD/notes.txt", ff);
    f_mount(nullptr, SDPath, 0);
    std::vector<uint8_t> before(sd::image(), sd::image() + (size_t)sd::sectors() * 512);
    CHECK(boot());
    sd::resetCounts();
    gfx::BackdropShelf shelf;
    gBigBlocks = 0;
    CHECK(board::card.loadBackdrops(shelf) == 4);
    CHECK(shelf.skipped == 9);
    CHECK(gBigBlocks == 4);
    CHECK(shelf.world[0] == core::unit::Fireflies && shelf.world[1] == core::unit::Aftershock);
    const gfx::Backdrop* a = shelf.find(core::unit::Fireflies);
    CHECK(a && a->hash == want.hash && a->art == 3 &&
          memcmp(a->px, ff.data() + gfx::kBackdropHeader, ff.size() - gfx::kBackdropHeader) == 0);
    CHECK(!shelf.find(20) && !shelf.find(30) && !shelf.find(31) && !shelf.find(core::kNoUnit));
    CHECK(shelf.find(core::unit::Fireflies + gfx::kCast) &&
          shelf.bytes() == 2 * ff.size() + sand.size() + figures.size());
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/BD") == FR_OK);
    for (int i = cap::kBackdrops + 2; i >= 0; --i) {
        char p[32];
        snprintf(p, sizeof p, "MY FOLLY/BD/bd%05d.nbd", 100 + i);
        putFile(p, ff);
    }
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    CHECK(board::card.loadBackdrops(shelf) == cap::kBackdrops);
    CHECK(shelf.skipped == 3);
    for (int i = 0; i < cap::kBackdrops; ++i) CHECK(shelf.world[i] == 100 + i);
    printf(
        "  card: backdrops loaded at boot in id order (%zu bytes for 4), damaged and extra ones skipped and counted, nothing written\n",
        2 * ff.size() + sand.size() + figures.size());
}

// Kits (app/Kit.h): /MY FOLLY/KITS/*.KIT, in name order.
static std::vector<uint8_t> kitBytes(const char* name, int pan) {
    struct : ByteSink {
        std::vector<uint8_t> b;
        bool write(const void* d, size_t n) override {
            b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n);
            return true;
        }
    } sink;
    makeNewProject(*scratch);
    scratch->sounds[2].colour[engines::colour::PAN] = (int16_t)pan;
    static Kit k;
    kitOf(*scratch, name, k);
    CHECK(writeKit(k, sink));
    return sink.b;
}
static void testKits() {
    static Kit mem[cap::kKitBank];
    KitBank bank;
    bank.init(mem, cap::kKitBank);
    const std::vector<uint8_t> zed = kitBytes("ZED", -200), amber = kitBytes("AMBER", 300);
    std::vector<uint8_t> bad = amber;
    bad[bad.size() - 3] ^= 0x10;
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/KITS") == FR_OK);
    putFile("MY FOLLY/KITS/ZED.KIT", zed);
    putFile("MY FOLLY/KITS/amber.kit", amber);
    putFile("MY FOLLY/KITS/BROKEN.KIT", bad);
    putFile("MY FOLLY/KITS/NOTES.TXT", amber);
    f_mount(nullptr, SDPath, 0);
    std::vector<uint8_t> before(sd::image(), sd::image() + (size_t)sd::sectors() * 512);
    CHECK(boot());
    sd::resetCounts();
    int skipped = -1;
    CHECK(readKits(bank, *lib, &skipped) == 2);
    CHECK(skipped == 1);
    // by file name: ZED.KIT sorts before amber.kit
    CHECK(!strcmp(bank.at(0).name, "ZED") && !strcmp(bank.at(1).name, "AMBER"));
    CHECK(bank.at(0).sounds[2].colour[engines::colour::PAN] == -200 &&
          bank.at(1).sounds[2].colour[engines::colour::PAN] == 300 && bank.find("AMBER") == 1);
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/KITS") == FR_OK);
    for (int i = cap::kKitBank + 2; i >= 0; --i) {
        char p[40];
        snprintf(p, sizeof p, "MY FOLLY/KITS/K%02d.KIT", i);
        putFile(p, zed);
    }
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    sd::resetCounts();
    CHECK(readKits(bank, *lib, &skipped) == cap::kKitBank);
    CHECK(skipped == 3);
    CHECK(!strcmp(bank.at(cap::kKitBank - 1).name, "ZED"));
    printf("  card: a full kit bank (%d) is %ld sectors read at start-up\n", cap::kKitBank,
           (long)sd::stats.sectorsRead);
    // about 0.3 s at the card's 1.9 MB/s: a start must not wait for a bigger bank
    CHECK(sd::stats.sectorsRead < 20L * cap::kKitBank);
    bank.clear();
    while (Kit* k = bank.next()) {
        snprintf(k->name, sizeof k->name, "K%d", bank.count());
        bank.add(bank.count() % 3 == 0);
    }
    CHECK(bank.count() == cap::kKitBank && !bank.add(true));
    bank.remove(1);
    bank.remove(bank.count() - 1);
    for (int i = 0; i < bank.count(); ++i) CHECK(bank.own(i) == (atoi(bank.at(i).name + 1) % 3 == 0));
    baseCard();
    CHECK(boot());
    CHECK(readKits(bank, *lib, &skipped) == 0 && skipped == 0);
    {
        Kit k;
        kitOf(*scratch, "My Kit 2", k);
        k.sounds[2].colour[engines::colour::PAN] = 150;
        CHECK(board::card.saveKit(k, *lib));
        k.sounds[2].colour[engines::colour::PAN] = -150;
        CHECK(board::card.saveKit(k, *lib));
        static FATFS fs2;
        FILINFO fi;
        CHECK(f_stat("MY FOLLY/KITS/My Kit 2.KIT", &fi) == FR_OK &&
              f_stat("MY FOLLY/KITS/KEEP.NEW", &fi) == FR_NO_FILE);
        f_mount(nullptr, SDPath, 0);
        CHECK(f_mount(&fs2, SDPath, 1) == FR_OK);
        putFile("MY FOLLY/KITS/COPIED.KIT", zed);   // dated as the board dates, but its name is not its kit's
        f_mount(nullptr, SDPath, 0);
        CHECK(boot());
        CHECK(readKits(bank, *lib, &skipped) == 2 && skipped == 0);
        const int mine = bank.find("My Kit 2"), theirs = bank.find("ZED");
        CHECK(mine >= 0 && theirs >= 0 && bank.own(mine) && !bank.own(theirs));
        CHECK(bank.at(mine).sounds[2].colour[engines::colour::PAN] == -150);
        Kit taken = bank.at(theirs);
        CHECK(bank.put(taken) < 0);
        taken.name[0] = 'Q';
        CHECK(bank.put(taken) == 2 && bank.own(2) && bank.count() == 3);
        bank.remove(mine);
        CHECK(bank.count() == 2 && bank.find("My Kit 2") < 0 && bank.own(bank.find("QED")) &&
              !bank.own(bank.find("ZED")));
        CHECK(board::card.deleteKit("My Kit 2"));
        CHECK(f_stat("MY FOLLY/KITS/My Kit 2.KIT", &fi) == FR_NO_FILE &&
              f_stat("MY FOLLY/KITS/COPIED.KIT", &fi) == FR_OK);
        CHECK(board::card.deleteKit("My Kit 2"));
    }
    printf(
        "  card: kits read at boot in name order (%zu bytes each), damaged, foreign and extra files skipped, nothing written\n",
        zed.size());
}

// Cut after each sector, and again during the next keep: the old or the new kit is there.
static void testKitCuts() {
    static Kit mem[cap::kKitBank];
    static Kit kit;
    KitBank bank;
    bank.init(mem, cap::kKitBank);
    constexpr const char* kName = "My Longest Kit";
    kitOf(*scratch, kName, kit);
    const auto keep = [](int pan) {
        kit.sounds[2].colour[engines::colour::PAN] = (int16_t)pan;
        return board::card.saveKit(kit, *lib);
    };
    const auto pan = [&](int kits) {
        if (!boot() || readKits(bank, *lib) != kits) return 0;
        const int at = bank.find(kName);
        return at >= 0 && bank.own(at) ? (int)bank.at(at).sounds[2].colour[engines::colour::PAN] : 0;
    };
    for (const int kits : {1, 12}) {
        baseCard();
        CHECK(boot());
        for (int i = 1; i < kits; ++i) {
            Kit other = kit;
            snprintf(other.name, sizeof other.name, "Kit Number %d", i % 10000);
            CHECK(board::card.saveKit(other, *lib));
        }
        CHECK(keep(100));
        CHECK(pan(kits) == 100);
        const sd::Image base = sd::copy();
        long lost = 0, refused = 0, unclean = 0, second = 0;
        const auto whole = [&](std::initializer_list<int> any) {
            const int is = pan(kits);
            if (std::find(any.begin(), any.end(), is) == any.end()) ++lost;
            if (problems(false)) ++unclean;
        };
        const long runs = sweep(
            base, [&] { keep(200); },
            [&](long, int kind) {
                const sd::Image crashed = sd::copy();
                whole({100, 200});
                if (!keep(300) || pan(kits) != 300) ++refused;
                if (problems(false)) ++unclean;
                for (long cut = 0; cut < 60 && kind == 0 && kits == 1; ++cut) {
                    sd::restore(crashed);
                    sd::faults = sd::Faults{};
                    sd::faults.cutAfterSectors = cut;
                    if (boot()) keep(300);
                    sd::faults = sd::Faults{};
                    whole({100, 200, 300});
                    ++second;
                }
            });
        printf(
            "  power cuts, a kit kept over itself, %d on the card: %ld cuts, %ld more during the next keep, %ld lost, %ld refused afterwards, %ld unclean\n",
            kits, runs, second, lost, refused, unclean);
        CHECK(lost == 0);
        CHECK(refused == 0);
        CHECK(unclean == 0);
        CHECK(boot() && board::card.deleteKit(kName) && pan(kits - 1) == 0 && problems(true) == 0);
    }
}

// The new sample goes where unused ones lay; those the project uses don't move.
static void wav(const char* path, int16_t value, uint32_t frames) {
    std::vector<int16_t> b(22 + frames, value);
    uint8_t* h = (uint8_t*)b.data();
    const auto put = [&](int at, uint32_t v, int n) {
        for (int i = 0; i < n; ++i) h[at + i] = (uint8_t)(v >> (8 * i));
    };
    memcpy(h, "RIFF", 4);
    put(4, 36 + frames * 2, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    put(16, 16, 4);
    put(20, 1, 2);
    put(22, 1, 2);
    put(24, 44100, 4);
    put(28, 88200, 4);
    put(32, 2, 2);
    put(34, 16, 2);
    memcpy(h + 36, "data", 4);
    put(40, frames * 2, 4);
    FIL f;
    UINT n = 0;
    CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK &&
          f_write(&f, h, (UINT)(44 + frames * 2), &n) == FR_OK && n == 44 + frames * 2 && f_close(&f) == FR_OK);
}
static void testFullCache() {
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Full") == FR_OK);
    constexpr uint32_t kFrames = 600000;
    wav("Sample/Full/A.wav", 1000, kFrames);
    wav("Sample/Full/B.wav", 2000, kFrames);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) >= 2);
    const int a = lib->find("Full/A.wav"), b = lib->find("Full/B.wav");
    CHECK(a >= 0 && b >= 0);
    const int first = lib->count;
    for (int i = 0; i < 8; ++i) lib->items[lib->count++] = lib->items[i & 1 ? b : a];
    board::card.openPool();
    int n = 0;
    while (n < 8 && board::card.ensureLoaded(*lib, first + n) == board::Card::Load::Ok) ++n;
    CHECK(n >= 4 && n < 8);   // as many as fit
    makeNewProject(*pj);
    core::UnitId was = pj->sounds[0].engine;
    pj->sounds[0].engine = pj->sounds[1].engine = core::unit::Sampler;
    pj->sounds[0].params[0] = (int16_t)first;
    pj->sounds[1].params[0] = (int16_t)(first + 2);
    const int16_t *kept0 = lib->items[first].data, *kept2 = lib->items[first + 2].data, *lo = nullptr, *hi = nullptr;
    CHECK(board::card.canEvict(*lib, *pj) && board::card.makeHole(*lib, *pj, lo, hi));
    CHECK(lo == kept0 + kFrames && hi == kept2 && !lib->items[first + 1].data && lib->items[first + 3].data);
    CHECK(board::card.ensureLoaded(*lib, first + n) == board::Card::Load::Ok && lib->items[first + n].data == lo);
    CHECK(lib->items[first].data == kept0 && lib->items[first + 2].data == kept2);
    const int16_t made = n & 1 ? 2000 : 1000;
    CHECK(kept0[0] == 1000 && kept0[kFrames - 1] == 1000 && kept2[0] == 1000 && lo[0] == made &&
          lo[kFrames - 1] == made);
    {
        const int16_t* const gone = lib->items[first + 1].data;
        CHECK(!gone);
        for (int i = 0; i <= n; ++i)
            if (i > 2) lib->items[first + i].data = nullptr;
        CHECK(board::card.canEvict(*lib, *pj));
        for (int i = 3; i < n; ++i) lib->items[first + i].data = kept0 + (size_t)i * kFrames;
        lib->items[first + n].data = kept0 + kFrames;
    }
    {   // the lane still plays its old sample while the new one is read
        const int next = lib->count++;
        lib->items[next] = lib->items[b];
        lib->items[next].data = nullptr;
        pj->sounds[1].params[0] = (int16_t)next;
        lib->items[next].standIn = (uint16_t)(first + 2 + 1);
        using Load = board::Card::Load;
        CHECK(board::card.loadSome(*lib, next) == Load::Full && board::card.makeHole(*lib, *pj, lo, hi) &&
              lo != kept2 && lib->items[first + 2].data == kept2);
        int pieces = 0;
        Load r;
        while ((r = board::card.loadSome(*lib, next)) == Load::More) {
            ++pieces;
            CHECK(!lib->items[next].data && lib->items[first + 2].data == kept2 && kept2[0] == 1000);
        }
        CHECK(r == Load::Ok && pieces > 2 && lib->items[next].data == lo && lo[0] == 2000 && lo[kFrames - 1] == 2000 &&
              !lib->items[next].standIn);
        pj->sounds[1].params[0] = (int16_t)(first + 2);
        lib->items[next].data = nullptr;
    }
    // no gap long enough: the cache packs, and takes it at the end
    wav("Sample/Full/C.wav", 3000, kFrames * 2);
    lib->items[b].data = nullptr;
    const int c = lib->count++;
    lib->items[c] = lib->items[a];
    lib->items[c].data = nullptr;
    lib->items[c].path = "Full/C.wav";
    for (int i = 1; i < n; ++i)
        if (i % 2 == 0) pj->sounds[i].engine = core::unit::Sampler, pj->sounds[i].params[0] = (int16_t)(first + i);
    pj->sounds[1].engine = was;
    CHECK(board::card.ensureLoaded(*lib, c) == board::Card::Load::Full && !board::card.makeHole(*lib, *pj, lo, hi));
    board::card.liftCache(*lib, *pj);
    CHECK(!lib->items[first].data && !lib->items[first + 2].data);
    board::card.packCache(*lib);
    CHECK(lib->items[first].data == kept0 && lib->items[first + 2].data == kept0 + kFrames &&
          lib->items[first + 2].data[kFrames - 1] == 1000);
    CHECK(board::card.ensureLoaded(*lib, c) == board::Card::Load::Ok && lib->items[c].data[0] == 3000);
    printf(
        "  full sample cache: a picked sample takes an unused one's place, the project's stay; packed only when no gap is long enough\n");
}

// The strip's room at the top of the samples' memory (board/SampleFeed.cpp stripRoom, stripBack): loads, takes and
// the strip in any order. No sample reaches into the strip, no kept one changes, none is refused because of it.
static void testStripRoom() {
    CHECK(app::stripRoom(882000, 44100, 88200) == 882000 && app::stripRoom(881999, 44100, 88200) == 441000 &&
          app::stripRoom(440999, 44100, 88200) == 220500 && app::stripRoom(220499, 44100, 88200) == 0);
    CHECK(app::stripRoom(300000, 44100, 120000) == 0 && app::stripRoom(500000, 44100, 220501) == 0 &&
          app::stripRoom(900000, 44100, 600000) == 882000);   // under two bars: none, but for the longest
    baseCard();
    CHECK(board::card.mount());
    f_mkdir("Sample/Room");
    board::card.openPool();
    const size_t all = board::card.cacheBytes() / 2;
    const auto length = [&](int i) { return (uint32_t)(all / 40 + all / 38 * (size_t)i); };
    constexpr int kFiles = 6;
    static char path[kFiles][32];
    for (int i = 0; i < kFiles; ++i) {
        snprintf(path[i], sizeof path[i], "Sample/Room/%c.wav", 'A' + i);
        wav(path[i], (int16_t)(1000 + i), length(i));
    }
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) >= kFiles);
    const int first = lib->count;
    for (int i = 0; i < 40; ++i) {   // more than fits, each file many times
        SampleItem it = lib->items[lib->find(path[i % kFiles] + 7)];
        lib->items[lib->count++] = it;
    }
    makeNewProject(*pj);
    for (int l = 0; l < kLanes; ++l) pj->sounds[l].engine = core::unit::Sampler, pj->sounds[l].params[0] = first;
    std::vector<int16_t> own(audio::Strip::kOwn);
    audio::Strip strip;
    strip.init(own.data(), 44100);
    int16_t* pool = nullptr;
    uint32_t seed = 7, moved = 0, refused = 0, lent = 0, takes = 0;
    const auto pick = [&](uint32_t n) { return (seed = seed * 1664525u + 1013904223u) / 7u % n; };
    const auto render = [&] {   // the interrupt: it writes wherever the strip is
        float x[32];
        for (float& v : x) v = 0.25f;
        for (int b = 0; b < 40; ++b) strip.block(x, 32, BarNow{}, 0);
    };
    const auto back = [&] {
        if (!board::card.top()) return false;
        strip.lend(nullptr, 0);
        render();
        board::card.giveTop();
        return true;
    };
    using Load = board::Card::Load;
    for (int step = 0; step < 1500; ++step) {
        const int what = (int)pick(8);
        if (what < 5) {   // a lane has another sample, as need() gets it
            const int l = (int)pick(kLanes), i = first + (int)pick(40);
            pj->sounds[l].params[0] = (int16_t)i;
            Load r = board::card.ensureLoaded(*lib, i);
            render();
            if (r == Load::Full && board::card.canEvict(*lib, *pj)) {
                const int16_t *lo, *hi;
                if (!board::card.makeHole(*lib, *pj, lo, hi)) {
                    board::card.liftCache(*lib, *pj);
                    render();
                    board::card.packCache(*lib);
                }
                render();
                r = board::card.ensureLoaded(*lib, i);
            }
            if (r == Load::Full && board::card.fitsWithoutTop()) {
                CHECK(back());
                r = board::card.ensureLoaded(*lib, i);
                CHECK(r == Load::Ok);
                ++moved;
            }
            size_t kept = 0;
            for (int k = first; k < lib->count; ++k) {
                bool used = false;
                for (int q = 0; q < kLanes; ++q) used = used || pj->sounds[q].params[0] == k;
                if (used && k != i && lib->items[k].data) kept += lib->items[k].length;
            }
            // refused only when it doesn't fit without the strip either
            if (r == Load::Full) {
                ++refused;
                CHECK(kept + length((i - first) % kFiles) > all);
            } else CHECK(r == Load::Ok);
        } else if (what < 7) {   // the strip has what is left
            const size_t room = board::card.topFree(*lib, *pj);
            const uint32_t n = app::stripRoom(room, (uint32_t)all / 40, 1000);
            if (n > board::card.top()) {
                back();
                const int16_t *lo, *hi;
                int16_t* const at = board::card.takeTop(*lib, n, lo, hi);
                CHECK(lo <= hi && lo <= at);
                strip.lend(at, n);
                pool = at + n - all;
                ++lent;
            }
        } else if (lib->count < kCardSamples - 1 && step % 5 == 0 && takes < 20) {   // a take beside it
            size_t room = 0;
            int16_t* const at = board::card.lendPool(room);
            const uint32_t n = 5000;
            if (room >= n) {
                for (uint32_t i = 0; i < n; ++i) at[i] = 77;
                render();
                const int k = board::card.keepRecording(*lib, n, 44100);
                CHECK(k >= 0);
                ++takes;
            }
            board::card.endLend();
        }
        const int last = lib->count - 1;
        const bool goes = board::card.takeGoes();
        if (step % 3 == 0) CHECK(board::card.takeSome() != board::Card::Keep::Failed);
        CHECK(!goes || lib->items[last].data);   // its only copy until then
        render();
        const int16_t* const edge = pool ? pool + (all - board::card.top()) : nullptr;
        for (int k = first; k < lib->count; ++k) {
            const SampleItem& it = lib->items[k];
            if (!it.data) continue;
            const int16_t v = k < first + 40 ? (int16_t)(1000 + (k - first) % kFiles) : (int16_t)77;
            CHECK(it.data[0] == v && it.data[it.length / 2] == v && it.data[it.length - 1] == v);
            CHECK(!edge || !board::card.top() || it.data + it.length <= edge);
        }
    }
    // An export asks for all the song's samples at once: what the strip kept out comes in when it has given its room
    // back
    back();
    board::card.endLend();
    board::card.giveTop();
    for (int l = 0; l < kLanes; ++l) pj->sounds[l].params[0] = (int16_t)(first + l % kFiles);
    board::card.liftCache(*lib, *pj);
    board::card.packCache(*lib);
    size_t song = 0;
    for (int i = 0; i < kFiles; ++i) lib->items[first + i].data = nullptr, song += length(i);
    board::card.packCache(*lib);
    CHECK(!board::card.cacheUsedBytes() && song <= all);
    const int16_t *lo, *hi;
    int16_t* const at = board::card.takeTop(*lib, all - song / 2, lo, hi);
    strip.lend(at, (uint32_t)(all - song / 2));
    const int missing = board::card.ensureProjectSamples(*lib, *pj);
    CHECK(missing > 0 && missing < kFiles && back() && board::card.ensureProjectSamples(*lib, *pj) == 0);
    for (int i = 0; i < kFiles; ++i)
        CHECK(lib->items[first + i].data && lib->items[first + i].data[length(i) - 1] == (int16_t)(1000 + i));
    // or when the sounds no lane plays any more have gone
    for (int l = 0; l < kLanes; ++l) pj->sounds[l].params[0] = (int16_t)first;
    int tried = kFiles;
    while (board::card.ensureLoaded(*lib, first + tried) == Load::Ok) ++tried;
    CHECK(tried < 40 && board::card.ensureProjectSamples(*lib, *pj) == 0);
    for (int l = 0; l < kLanes; ++l) pj->sounds[l].params[0] = (int16_t)(first + 34 + l % kFiles);
    CHECK(board::card.ensureProjectSamples(*lib, *pj) > 0 && board::card.canEvict(*lib, *pj));
    board::card.liftCache(*lib, *pj);
    board::card.packCache(*lib);
    CHECK(board::card.ensureProjectSamples(*lib, *pj) == 0);
    printf("  the strip's room: lent %u times, taken back %u times, %u samples too many, %u takes beside it\n", lent,
           moved, refused, takes);
    CHECK(lent > 20 && moved > 10 && takes > 5);
}

// /PHRASES and one folder down, sorted by path. Returns how many came after what `bank` holds.
static int loadPhrases(app::PhraseBank& bank, app::Project& scratch, int key, int scale, int* skipped = nullptr) {
    const int was = bank.count();
    board::card.beginPhrases(bank);
    board::card.phrasesFor(bank, key, scale);
    while (board::card.phrasesLeft()) board::card.readPhrases(bank, scratch);
    if (skipped) *skipped = board::card.phrasesSkipped();
    return bank.count() - was;
}
static void testPhrases() {
    static app::Phrase mem[cap::kPhraseBank];
    app::PhraseBank bank;
    static app::PhraseChords chordMem[cap::kPhraseBank];
    bank.init(mem, cap::kPhraseBank, chordMem);
    constexpr int kDiv = 96, kStep = kDiv / 4;
    const uint32_t kBar = 16 * kStep;
    const std::vector<uint8_t> pads = smf::file(kDiv,
                                                {{{0, kBar, 57, 90, 0},
                                                  {0, kBar, 60, 90, 0},
                                                  {0, kBar, 64, 90, 0},
                                                  {kBar, kBar, 53, 90, 0},
                                                  {kBar, kBar, 57, 90, 0},
                                                  {kBar, kBar, 60, 90, 0}}});
    const std::vector<uint8_t> lead =
        smf::file(kDiv, {{{0, kStep, 69, 100, 0}, {(uint32_t)kStep * 4, kStep, 72, 90, 0}}});
    std::vector<smf::Note> beat;
    for (uint32_t s = 0; s < 16; s += 4) beat.push_back({s * kStep, kStep, 36, 110, 9});
    beat.push_back({(uint32_t)kStep * 2, kStep, 42, 60, 9});
    const std::vector<uint8_t> drums = smf::file(kDiv, {beat});
    struct : ByteSink {
        std::vector<uint8_t> b;
        bool write(const void* d, size_t n) override {
            b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n);
            return true;
        }
    } sink;
    makeNewProject(*scratch);
    app::Phrase kept;
    memset(&kept, 0, sizeof kept);
    kept.id = 7;
    kept.kind = (uint8_t)app::Role::Arp;
    kept.len = 8;
    memcpy(kept.name, "KEPT", 5);
    for (int i = 0; i < kept.len; ++i) {
        app::freshStep(kept.steps[i], 20);
        app::setStepOn(kept.steps[i], true);
        app::setPhraseNotch(kept.steps[i], i);
    }
    CHECK(app::keepPhrase(*scratch, kept) == 0);
    CHECK(writeProject(*scratch, sink));
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("PHRASES") == FR_OK && f_mkdir("PHRASES/BASS") == FR_OK && f_mkdir("PHRASES/DRUMS") == FR_OK);
    putFile("PHRASES/B.MID", lead);
    putFile("PHRASES/BAD.MID", std::vector<uint8_t>(lead.begin(), lead.begin() + 10));
    putFile("PHRASES/BASS/LOW.mid", lead);
    putFile("PHRASES/DRUMS/BEAT.MID", drums);
    putFile("PHRASES/KEEP.PHR", sink.b);
    putFile("PHRASES/NOTES.TXT", lead);
    f_mount(nullptr, SDPath, 0);
    std::vector<uint8_t> before(sd::image(), sd::image() + (size_t)sd::sectors() * 512);
    CHECK(boot());
    sd::resetCounts();
    int skipped = -1;
    CHECK(loadPhrases(bank, *scratch, 9, 2, &skipped) == 5);
    CHECK(skipped == 1);
    CHECK(bank.at(0).id == 1000 && bank.at(0).kind == (uint8_t)app::Role::Lead && !strcmp(bank.at(0).name, "B") &&
          phraseNotch(bank.at(0).steps[4]) == 2);
    CHECK(bank.at(1).id == 1001 && bank.at(1).kind == (uint8_t)app::Role::Bass && !strcmp(bank.at(1).name, "LOW"));
    CHECK(bank.at(2).id == 1002 && bank.at(2).kind == (uint8_t)app::Role::Kick &&
          bank.at(3).kind == (uint8_t)app::Role::Hat);
    CHECK(bank.at(4).id == 7 && bank.at(4).kind == (uint8_t)app::Role::Arp && !strcmp(bank.at(4).name, "KEPT") &&
          phraseNotch(bank.at(4).steps[7]) == 7);
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    // it runs at every project load and the board's heap gives nothing back: only the first read may take memory
    gFirmwareBytes = 0;
    for (int load = 0; load < 100; ++load) {
        bank.clear();
        CHECK(loadPhrases(bank, *scratch, load % 12, 2, &skipped) == 5);
    }
    CHECK(gFirmwareBytes == 0);
    gFirmwareBytes = -1;
    // what the key cannot change is not read again, and the result is a first read's wherever a load cut the last one
    // short
    const auto same = [&] {
        static app::Phrase freshMem[cap::kPhraseBank];
        static app::PhraseChords freshChords[cap::kPhraseBank];
        app::PhraseBank fresh;
        fresh.init(freshMem, cap::kPhraseBank, freshChords);
        CHECK(boot());
        loadPhrases(fresh, *scratch, 4, 1);
        return fresh.count() == bank.count() &&
            !memcmp((const void*)freshMem, (const void*)mem, sizeof(app::Phrase) * (size_t)bank.count());
    };
    for (int cut = 0; cut <= 4; ++cut) {
        bank.clear();
        loadPhrases(bank, *scratch, 9, 2);
        sd::resetCounts();
        board::card.phrasesFor(bank, 9, 2);
        CHECK(!board::card.phrasesLeft() && bank.count() == 5 && sd::stats.sectorsRead == 0);
        board::card.phrasesFor(bank, 7, 2);
        CHECK(sd::stats.sectorsRead == 0 && bank.count() == 0);
        for (int i = 0; i < cut; ++i) board::card.readPhrases(bank, *scratch);
        board::card.phrasesFor(bank, 4, 1);
        int files = 0;
        while (board::card.phrasesLeft()) {
            board::card.readPhrases(bank, *scratch);
            ++files;
        }
        CHECK(files == 5 && board::card.phrasesSkipped() == 1 && same());
    }
    bank.clear();
    CHECK(bank.add(kept));
    loadPhrases(bank, *scratch, 9, 2);
    CHECK(bank.count() == 6 && boot());
    board::card.phrasesFor(bank, 9, 2);
    CHECK(board::card.phrasesLeft() && bank.count() == 1);
    while (board::card.phrasesLeft()) board::card.readPhrases(bank, *scratch);
    CHECK(bank.count() == 6 && bank.at(5).id == 1004);
    bank.clear();
    app::Phrase seven = kept;
    seven.kind = (uint8_t)app::Role::Kick;
    CHECK(bank.add(seven));
    CHECK(loadPhrases(bank, *scratch, 9, 2, &skipped) == 5 && bank.at(5).id == 1004 &&
          bank.at(5).kind == (uint8_t)app::Role::Arp);
    char text[32];
    CHECK(!board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text));
    CHECK(board::card.writeText("MY FOLLY/MIDI.TXT", "74 1 V 0 5 12\n75 1 M 0 0 0\n", 27) &&
          board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text) && strlen(text) == 27);
    CHECK(board::card.writeText("MY FOLLY/MIDI.TXT", "", 0) &&
          board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text) && !text[0]);
    // the first write of a start makes the player's folders on the way: the file must still get its own name
    baseCard();
    CHECK(boot() && board::card.writeText(board::ownPath("KNOCK.TXT"), "HEARD\n", 6) &&
          board::card.readIfPresent("MY FOLLY/KNOCK.TXT", text, sizeof text) && !strcmp(text, "HEARD\n"));
    CHECK(boot() && board::card.append(board::ownPath("CRASH.TXT"), "a line\n", 7) &&
          board::card.readIfPresent("MY FOLLY/CRASH.TXT", text, sizeof text) && !strcmp(text, "a line\n"));
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK && f_mkdir("PHRASES") == FR_OK);
    putFile("PHRASES/A.MID", lead);
    putFile("PHRASES/PADS.MID", pads);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    bank.clear();
    CHECK(loadPhrases(bank, *scratch, 9, 2, &skipped) == 2 && !bank.chordsOf(1000));
    const app::PhraseChords* pc = bank.chordsOf(1001);
    CHECK(pc && pc->length == 2 && pc->rate == 1 && pc->slots[0].degree == 0 && pc->slots[1].degree == 5);
    baseCard();
    CHECK(boot());
    bank.clear();
    CHECK(loadPhrases(bank, *scratch, 0, 0, &skipped) == 0 && skipped == 0);
    printf(
        "  card: phrases read at boot by path (.MID by folder role or drum split, .PHR), damaged and other files skipped, nothing written\n");
}

// A piece a pass, cut after each sector: other card work goes on between, and whoever needs the kept work's files gets
// them.
static void testKeepWhilePlaying() {
    using Keep = board::Card::Keep;
    const auto resumed = [](WorkPlace& at) {
        int missing = 0;
        return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1;
    };
    long worst = 0;
    const auto finish = [&](auto between) {
        Keep k;
        do {
            const long was = sd::stats.sectorsRead + sd::stats.sectorsWritten;
            k = board::card.keepSome();
            const long took = sd::stats.sectorsRead + sd::stats.sectorsWritten - was;
            if (took > worst) worst = took;
            if (k == Keep::More) between();
        } while (k == Keep::More);
        return k;
    };
    const auto keep = [&](int m, auto between) {
        project(m);
        return board::card.beginKeep(*pj, {(int16_t)m, true}, *lib) ? finish(between) : Keep::Failed;
    };
    WorkPlace p;
    baseCard();
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(board::card.keepSome() == Keep::Idle);
    CHECK(keep(1, [] {}) == Keep::Done && resumed(p) == 1 && p.slot == 1);
    CHECK(keep(2, [] {}) == Keep::Done && resumed(p) == 2 && p.slot == 2 && p.edited);
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    CHECK(worst < 20);   // 8 sectors and what FatFs reads around them: no pass of the main loop waits for more
    const long largest = worst;
    const sd::Image base = sd::copy();

    long older = 0, newer = 0, lost = 0, wrong = 0, unclean = 0, slotLost = 0;
    const long runs = sweep(
        base,
        [&] {
            board::card.checkSome(board::Card::kAllOfIt);
            resumed(p);
            keep(3, [] {});
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++lost;
                return;
            }
            WorkPlace q;
            const int m = resumed(q);
            if (m == 3) ++newer;
            else if (m == 2) ++older;
            else ++lost;
            if (m > 0 && q.slot != m) ++wrong;
            if (loaded(4) != 9) ++slotLost;
        });
    printf(
        "  power cuts, a keep while playing: %ld cuts, %ld it, %ld the one before, %ld lost, %ld wrong place, %ld slots touched, %ld unclean; largest piece %ld sectors\n",
        runs, newer, older, lost, wrong, slotLost, unclean, largest);
    CHECK(older > 0 && newer > 0 && lost == 0 && wrong == 0 && slotLost == 0 && unclean == 0);

    // what is kept is what was handed over
    sd::restore(base);
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    project(5);
    // only a stop may give a slot to a song this start did not load
    CHECK(board::card.beginKeep(*pj, {5, true}, *lib) && finish([] {}) == Keep::Failed);
    CHECK(resumed(p) == 2);
    int n = 0;
    CHECK(keep(5,
               [&] {
                   SlotInfo info;
                   project(8);
                   if (++n % 8 == 0) CHECK(board::card.saveSlot(6, *pj, *lib));
                   else CHECK(board::card.slotInfo(4, info));
               }) == Keep::Done &&
          n > 16 && resumed(p) == 5 && loaded(6) == 8);

    for (int at = 0; at <= n; ++at) {
        project(6);
        CHECK(board::card.beginKeep(*pj, {6, true}, *lib));
        for (int i = 0; i < at; ++i) board::card.keepSome();
        if (at & 1) {
            project(7);
            CHECK(board::card.keepWork(*pj, {7, true}, *lib) && resumed(p) == 7);
        } else {
            const int m = resumed(p);
            CHECK(m == 5 || m == 6 || m == 7);
        }
        CHECK(board::card.keepSome() == Keep::Idle);
    }

    // packed a piece a call as well
    const auto work = [] {
        WorkPlace at;
        int missing = 0;
        CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded);
        return at;
    };
    project(9);
    CHECK(board::card.keepWork(*pj, {4, false}, *lib));
    work();
    const uint32_t crc = board::card.songCrc(*pj, *lib, nullptr);
    int halves = 0, wholes = 0;
    for (int at = 0; at <= 30; ++at) {
        project(8);
        CHECK(board::card.keepWork(*pj, {6, true}, *lib));
        project(9);
        CHECK(board::card.beginKeep(*pj, {4, false}, *lib, true) && board::card.packing());
        int pieces = 0;
        while (pieces < at && board::card.keepSome() == Keep::More) ++pieces;
        const bool half = board::card.packing();
        ++(half ? halves : wholes);
        if (at & 1) {
            board::card.packRest();
            CHECK(!board::card.packing());
            project(50);
        } else if (half) {
            const int p2 = resumed(p);
            CHECK(p2 == 8);
            continue;
        } else project(50);
        CHECK(finish([] {}) == Keep::Done);
        const WorkPlace is = work();
        CHECK(is.slot == 4 && !is.edited && board::card.songCrc(*pj, *lib, nullptr) == crc);
    }
    CHECK(halves > cap::kGrounds && wholes > 5);

    // changed while it is packed: Panel::clean's copy is what is kept
    const auto packs = [&](int m, auto between) {
        project(m);
        *scratch = *pj;
        Keep k = board::card.beginKeep(*scratch, {(int16_t)m, true}, *lib, true) ? Keep::More : Keep::Failed;
        while (k == Keep::More) {
            between();
            k = board::card.keepSome();
        }
        return k;
    };
    int hands = 0;
    CHECK(packs(9,
                [&] {
                    ++hands;
                    pj->bpm = (uint16_t)(70 + hands);
                    Ground& g = pj->grounds[hands % kGrounds];
                    g.lanes[hands % kLanes].len = (uint8_t)(1 + hands % 15);
                    pj->sounds[hands % kSounds].params[0] += 1;
                    g.bars = (uint8_t)(1 + hands % 2);
                }) == Keep::Done &&
          hands > 30);
    CHECK(work().slot == 9 && board::card.songCrc(*pj, *lib, nullptr) == crc);

    sd::restore(base);
    long before = 0, after = 0, bad = 0;
    const long cuts = sweep(
        base,
        [&] {
            board::card.checkSome(board::Card::kAllOfIt);
            resumed(p);
            packs(3, [&] { ++pj->bpm; });
        },
        [&](long, int) {
            WorkPlace q;
            const int m = !problems(false) && boot() ? resumed(q) : -1;
            if (m == 3 && q.slot == 3) ++after;
            else if (m == 2 && q.slot == 2) ++before;
            else ++bad;
        });
    printf("  power cuts, a keep packed a part a pass: %ld cuts, %ld it, %ld the one before, %ld neither\n", cuts,
           after, before, bad);
    CHECK(before > 0 && after > 0 && bad == 0);
    sd::restore(base);
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(resumed(p) == 2);

    for (int fault = 0; fault < 2; ++fault) {
        CHECK(keep(1, [] {}) == Keep::Done);
        project(2);
        CHECK(board::card.beginKeep(*pj, {2, true}, *lib));
        for (int i = 0; i < n / 2; ++i) CHECK(board::card.keepSome() == Keep::More);
        if (fault) {
            pin(false);
            loopFor(200);
        } else sd::faults.writeRejected = 1;
        CHECK(finish([] {}) == Keep::Failed);
        sd::faults = sd::Faults{};
        pin(true);
        loopFor(200);
        project(3);
        CHECK(board::card.keepWork(*pj, {3, true}, *lib) && resumed(p) == 3);
    }
    CHECK(problems(false) == 0);
}

// The card holds a song never saved and the device is on another: it is copied where the next keep does not reach.
static void testEarlierWork() {
    const auto works = [](int mark, bool edited = true) {
        project(mark);
        return board::card.keepWork(*pj, {(int16_t)(edited ? -1 : 0), edited}, *lib);
    };
    const auto resumes = [] {
        WorkPlace at;
        int missing = 0;
        return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1;
    };
    baseCard();
    CHECK(boot());
    project(9);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    CHECK(works(1) && works(2) && loaded(1) == -1);
    pin(false);
    CHECK(!boot());
    pin(true);
    CHECK(loopFor(200) == 1);
    CHECK(works(3));
    CHECK(board::card.news() == Toast::WorkSetAside && board::card.news() == Toast::None);
    CHECK(works(4) && works(5));
    CHECK(board::card.news() == Toast::None);
    CHECK(loaded(0) == 9 && loaded(1) == 2 && loaded(2) == -1);
    CHECK(boot() && resumes() == 5);
    CHECK(works(6) && works(7) && loaded(2) == -1);
    pin(false);
    loopFor(200);
    pin(true);
    loopFor(200);
    CHECK(works(8) && works(9) && loaded(2) == -1);
    CHECK(works(10, false));
    CHECK(boot() && works(11) && works(12) && loaded(2) == -1);
    for (int s = 2; s < kCardSlots; ++s) {
        project(s);
        CHECK(board::card.saveSlot(s, *pj, *lib));
    }
    CHECK(boot() && works(13) && works(14) && board::card.news() == Toast::WorkNoSlot);   // it is in a file beside them
    FILINFO fi;
    CHECK(f_stat("MY FOLLY/KEPT.DBP", &fi) == FR_OK && fi.fsize > 0 && loaded(kCardSlots - 1) == kCardSlots - 1 &&
          resumes() == 14);
    CHECK(problems(true) == 0);

    const auto keeps = [](int mark, WorkPlace at) {
        project(mark);
        return board::card.keepWork(*pj, at, *lib);
    };
    const auto left = [](int slot) {
        int missing = 0;
        return board::card.loadSlot(slot, *pj, *scratch, *lib, missing, app::Which::Left) ? pj->bpm - 60 : -1;
    };
    baseCard();
    CHECK(boot());
    for (int s : {0, 3}) {
        project(9 + s);
        CHECK(board::card.saveSlot(s, *pj, *lib));
    }
    CHECK(keeps(1, {-5, true, false, true}) && boot() && keeps(2, {-5, true}) && loaded(1) == -1 &&
          board::card.news() == Toast::None);
    CHECK(boot() && keeps(3, {3, true}) && loaded(1) == 2 && board::card.news() == Toast::WorkSetAside);
    CHECK(boot() && keeps(4, {3, false}) && loaded(2) == -1 && left(3) == 3 && loaded(3) == 12 &&
          board::card.news() == Toast::WorkSetAside);
    // one that came of the saved song does not go over changes that are there
    CHECK(keeps(7, {3, true, true, true}) && boot() && keeps(4, {3, false}) && loaded(2) == -1 && left(3) == 3 &&
          board::card.news() == Toast::None);
    CHECK(keeps(7, {3, true, true}) && boot() && keeps(4, {3, false}) && loaded(2) == 7 && left(3) == 3 &&
          board::card.news() == Toast::WorkSetAside);
    CHECK(board::card.deleteSlot(2));
    CHECK(keeps(5, {3, true}));
    strcpy(pj->name, "ANOTHER");
    pj->bpm = 80;
    CHECK(board::card.saveSlot(3, *pj, *lib) && boot() && keeps(6, {0, false}) && loaded(2) == 5 && left(3) == -1);
    CHECK(problems(true) == 0);

    baseCard();
    CHECK(boot() && works(1) && works(2) && boot());
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0;
    const long runs = sweep(
        base,
        [&] {
            works(3);
            works(4);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot() || (loaded(0) != 2 && resumes() != 2)) ++lost;
        });
    printf("  power cuts, an earlier song given a slot: %ld cuts, %ld lost, %ld unclean\n", runs, lost, unclean);
    CHECK(runs > 0 && lost == 0 && unclean == 0);
}

// A slot's song left with changes, good for as long as the slot holds the save it was made from.
static void testLeft() {
    using Keep = board::Card::Keep;
    const auto start = [] {
        const bool up = boot();
        board::card.checkSome(board::Card::kAllOfIt);
        return up;
    };
    const auto resumes = [] {
        WorkPlace at;
        int missing = 0;
        return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1;
    };
    long worst = 0;
    const auto rest = [&] {
        Keep k;
        do {
            const long was = sd::stats.sectorsRead + sd::stats.sectorsWritten;
            k = board::card.keepSome();
            worst = std::max(worst, (long)(sd::stats.sectorsRead + sd::stats.sectorsWritten) - was);
        } while (k == Keep::More);
        return k;
    };
    const auto leaves = [&](int slot, int m) {
        project(m);
        board::card.beginLeft(slot, *pj, *lib);
        project(50);
        rest();
        return board::card.leftEnds(false);
    };
    const auto left = [](int slot) {
        int missing = 0;
        const bool there = board::card.hasLeft(slot),
                   read = board::card.loadSlot(slot, *pj, *scratch, *lib, missing, app::Which::Left);
        CHECK(there == read);
        return read ? pj->bpm - 60 : -1;
    };
    baseCard();
    CHECK(start() && left(0) == -1);
    CHECK(leaves(0, 2) == Left::Failed && left(0) == -1);
    for (int m : {8, 9}) {
        project(m);
        CHECK(board::card.saveSlot(0, *pj, *lib));
    }
    CHECK(leaves(0, 2) == Left::Kept && left(0) == 2 && loaded(0) == 9);
    CHECK(worst < 20);
    {
        const auto before = [](int slot) {
            SlotInfo si;
            int missing = 0;
            const bool named = board::card.slotInfo(slot, si, app::Which::Before),
                       read = board::card.loadSlot(slot, *pj, *scratch, *lib, missing, app::Which::Before);
            CHECK(named == read && (!read || si.bpm == pj->bpm) && !board::card.loadFellBack());
            return read ? pj->bpm - 60 : -1;
        };
        SlotInfo si;
        project(20);
        CHECK(board::card.saveSlot(4, *pj, *lib) && board::card.slotInfo(4, si) && !si.before && before(4) == -1);
        for (int m = 21; m < 25; ++m) {
            project(m);
            CHECK(board::card.saveSlot(4, *pj, *lib) && board::card.slotInfo(4, si) && si.before && si.bpm == 60 + m &&
                  before(4) == m - 1 && loaded(4) == m);
        }
        CHECK(start() && before(4) == 23 && loaded(4) == 24);
        long wrote = sd::stats.sectorsWritten;
        project(23);
        board::card.beginLeft(4, *pj, *lib, false, false, true);
        rest();
        CHECK(board::card.leftEnds(false) == Left::Same && left(4) == -1 &&
              sd::stats.sectorsWritten == wrote);   // only listened to
        CHECK(leaves(4, 23) == Left::Kept && left(4) == 23);   // UNDO made it the same: changes like any other
        CHECK(leaves(4, 30) == Left::Kept && left(4) == 30);
        CHECK(board::card.forgetLeft(4) && left(4) == -1 && loaded(4) == 24 && before(4) == 23);
        CHECK(start() && left(4) == -1 && loaded(4) == 24);
        // opened and saved, it is the newest, and the one it was opened over is the save before
        before(4);
        CHECK(board::card.saveSlot(4, *pj, *lib) && loaded(4) == 23 && before(4) == 24);
        CHECK(board::card.deleteSlot(4) && before(4) == -1 && before(0) == 8);
    }
    long wrote = sd::stats.sectorsWritten;
    CHECK(leaves(0, 2) == Left::Same && sd::stats.sectorsWritten == wrote);
    CHECK(leaves(0, 3) == Left::Kept && leaves(0, 4) == Left::Kept && left(0) == 4 && loaded(0) == 9);
    CHECK(start() && left(0) == 4 && loaded(0) == 9);
    int half = 0;
    for (int cut = 0; cut < 24; ++cut) {
        project(cut % 2 ? 4 : 3);
        const std::unique_ptr<Project> stays(new Project(*pj));
        board::card.beginLeft(0, *stays, *lib, false, true);
        CHECK(board::card.packing() && board::card.leftEnds(false) == Left::OnItsWay);
        for (int i = 0; i < cut; ++i) board::card.keepSome();
        half += board::card.packing();
        if (cut % 3) {
            board::card.packRest();
            makeNewProject(*stays);
        }
        CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == (cut % 2 ? 4 : 3) && loaded(0) == 9);
    }
    CHECK(half > 10 && half < 24);
    // a keep while playing comes back later, one at a stop finishes the other first
    project(5);
    board::card.beginLeft(0, *pj, *lib);
    CHECK(board::card.keepSome() == Keep::More && board::card.leftGoes() &&
          board::card.leftEnds(false) == Left::OnItsWay);
    project(6);
    CHECK(!board::card.beginKeep(*pj, {0, true}, *lib) && board::card.leftGoes());
    CHECK(board::card.keepWork(*pj, {0, true}, *lib) && !board::card.leftGoes() &&
          board::card.leftEnds(false) == Left::Kept);
    CHECK(left(0) == 5 && resumes() == 6);
    for (const app::WorkPlace at :
         {app::WorkPlace{0, false, true}, app::WorkPlace{0, true, true}, app::WorkPlace{0, true, false}}) {
        CHECK(board::card.keepWork(*pj, at, *lib));
        app::WorkPlace back;
        int missing = 0;
        CHECK(board::card.loadWork(*pj, *scratch, *lib, back, missing) == board::Card::Work::Loaded &&
              pj->bpm - 60 == 6 && back.slot == 0 && back.edited == at.edited && back.apart == at.apart);
    }
    // on a card not checked yet it waits, without holding the panel; whoever can't wait has the check first
    for (int now = 0; now < 2; ++now) {
        CHECK(boot());
        project(5 + now);
        board::card.beginLeft(0, *pj, *lib);
        const long read = sd::stats.sectorsRead;
        for (int i = 0; i < 5; ++i) CHECK(board::card.keepSome() == Keep::Idle);
        CHECK(sd::stats.sectorsRead == read && board::card.leftGoes());
        if (now) {
            CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == 6);
            continue;
        }
        while (board::card.checkSome()) {}
        CHECK(rest() != Keep::Failed && board::card.leftEnds(false) == Left::Same);
    }
    CHECK(boot());
    project(7);
    board::card.beginLeft(0, *pj, *lib, false, true);
    board::card.packRest();
    CHECK(!board::card.packing() && board::card.keepSome() == Keep::Idle && board::card.leftGoes());
    project(50);
    CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == 7);
    CHECK(leaves(0, 5) == Left::Kept);
    project(7);
    board::card.beginLeft(0, *pj, *lib);
    while (board::card.leftGoes() && sd::stats.sectorsWritten == wrote)
        board::card.keepSome(), wrote = sd::stats.sectorsWritten;
    sd::faults.writeRejected = 1;
    CHECK(rest() == Keep::Failed && board::card.leftEnds(false) == Left::Failed);
    sd::faults = sd::Faults{};
    CHECK(start() && left(0) == 5);
    // UNDO saves the same song into the empty slot, which brings its left song back
    CHECK(board::card.deleteSlot(0) && left(0) == -1 && loaded(0) == -1);
    project(9);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == 5 && loaded(0) == 9);
    CHECK(board::card.deleteSlot(0));
    project(10);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == -1 && loaded(0) == 10);
    // a save ends the left one, even of the very same song
    CHECK(leaves(0, 11) == Left::Kept && left(0) == 11);
    project(10);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == -1);
    CHECK(problems(true) == 0);

    const auto takes = [&](int slot, int m) {
        project(m);
        board::card.beginLeft(slot, *pj, *lib, true);
        project(50);
        rest();
        return board::card.leftEnds(false);
    };
    CHECK(takes(1, 20) == Left::Kept && loaded(1) == 20 && left(1) == -1);
    CHECK(takes(1, 21) == Left::Failed && loaded(1) == 20);
    CHECK(worst < 25);   // up to 24 where a tag or mark lies across a sector line: both files are read again for it
    project(20);
    CHECK(board::card.slotHas(1, *pj, *lib) && !board::card.slotHas(0, *pj, *lib) &&
          !board::card.slotHas(2, *pj, *lib));
    CHECK(leaves(1, 22) == Left::Kept && left(1) == 22 && loaded(1) == 20);
    project(23);
    board::card.beginLeft(2, *pj, *lib, true);
    CHECK(board::card.deleteSlot(2) && loaded(2) == -1 && !board::card.leftGoes());
    project(23);
    board::card.beginLeft(2, *pj, *lib, true);
    project(24);
    CHECK(board::card.saveSlot(2, *pj, *lib) && loaded(2) == 24 && !board::card.leftGoes());
    CHECK(problems(true) == 0);

    baseCard();
    CHECK(start());
    for (int s = 0; s < kCardSlots; ++s) {
        project(s);
        CHECK(board::card.saveSlot(s, *pj, *lib));
    }
    const auto reads = [&](auto&& what) {
        CHECK(start());
        const long was = sd::stats.sectorsRead;
        what();
        return sd::stats.sectorsRead - was;
    };
    const auto slots = [] {
        SlotInfo si;
        for (int s = 0; s < kCardSlots; ++s) CHECK(board::card.slotInfo(s, si));
    };
    const auto both = [&] {
        SlotInfo si;
        for (int s = 0; s < kCardSlots; ++s)
            if (board::card.slotInfo(s, si)) board::card.hasLeft(s, si.save);
    };
    const auto bothOf = [&](long& a, long& b) {
        a = reads(slots);
        b = reads(both);
    };
    long slotsOnly, none, slotsOnly30, all;
    bothOf(slotsOnly, none);
    for (int s = 0; s < kCardSlots; ++s) CHECK(leaves(s, s + 1) == Left::Kept);
    bothOf(slotsOnly30, all);
    for (int s = 0; s < kCardSlots; ++s) CHECK(left(s) == s + 1 && loaded(s) == s);
    printf(
        "  PROJECTS' thirty slots: %ld sectors read, %ld with a look for songs as they were left, %ld and %ld with thirty of those\n",
        slotsOnly, none, slotsOnly30, all);
    CHECK(none - slotsOnly < 20);

    // cut in a load over a changed song whose tape has an older change
    baseCard();
    CHECK(start());
    for (int m : {8, 9}) {
        project(m);
        CHECK(board::card.saveSlot(0, *pj, *lib));
    }
    CHECK(leaves(0, 1) == Left::Kept);
    project(2);
    CHECK(board::card.keepWork(*pj, {0, true}, *lib));
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0, slot = 0, before = 0, after = 0;
    long runs = sweep(
        base,
        [&] {
            start();
            resumes();
            leaves(0, 2);
            project(3);
            board::card.keepWork(*pj, {4, false}, *lib);
            project(4);
            board::card.keepWork(*pj, {4, true}, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!boot()) {
                ++lost;
                return;
            }
            const int l = left(0), w = resumes();
            if (l == 1) ++before;
            else if (l == 2) ++after;
            else ++lost;
            if (l != 2 && w != 2) ++lost;
            if (loaded(0) != 9) ++slot;
        });
    printf(
        "  power cuts, a load over a changed song: %ld cuts, %ld the older change, %ld the last one, %ld lost, %ld slots touched, %ld unclean\n",
        runs, before, after, lost, slot, unclean);
    CHECK(before > 0 && after > 0 && lost == 0 && slot == 0 && unclean == 0);

    // ... over a song never saved: the kept work, or in its slot
    long wrong = 0, only = 0;
    before = after = unclean = 0;
    baseCard();
    CHECK(start());
    project(9);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.keepWork(*pj, {-5, true}, *lib));
    const sd::Image fresh = sd::copy();
    runs = sweep(
        fresh,
        [&] {
            start();
            resumes();
            takes(1, 2);
            project(3);
            board::card.keepWork(*pj, {0, false}, *lib);
            project(4);
            board::card.keepWork(*pj, {0, true}, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            if (!start()) {
                ++wrong;
                return;
            }
            const int s = loaded(1), w = resumes();
            if (s == -1) ++before;
            else if (s == 2) ++after;
            else ++wrong;
            if (s != 2 && w != 2) ++wrong;
            if (s == 2 && w == 2) ++only;
            if (loaded(0) != 9) ++wrong;
            SlotInfo si;
            if (s == -1 && (board::card.slotInfo(1, si) || si.other || takes(1, 2) != Left::Kept)) ++wrong;
        });
    printf(
        "  power cuts, a load over a song of no slot: %ld cuts, %ld the kept work alone, %ld in its slot (%ld in both), %ld wrong, %ld unclean\n",
        runs, before, after, only, wrong, unclean);
    CHECK(before > 0 && after > 0 && wrong == 0 && unclean == 0);

    // ... in a save over a song with one
    wrong = before = after = unclean = 0;
    runs = sweep(
        base,
        [&] {
            start();
            project(12);
            board::card.saveSlot(0, *pj, *lib);
        },
        [&](long, int) {
            if (problems(false)) ++unclean;
            const bool up = boot();
            const int l = up ? left(0) : -2, s = up ? loaded(0) : -2;
            if (s == 9 && l == 1) ++before;
            else if (s == 12 && l == -1) ++after;
            else ++wrong;
        });
    printf("  power cuts, a save over it: %ld cuts, %ld as before, %ld saved, %ld wrong, %ld unclean\n", runs, before,
           after, wrong, unclean);
    CHECK(before > 0 && after > 0 && wrong == 0 && unclean == 0);
}

static void testWorkSetAside() {
    baseCard();
    CHECK(boot());
    CHECK(!board::card.copyWorkAside());
    for (int m = 1; m <= 2; ++m) {
        project(m);
        CHECK(board::card.keepWork(*pj, {0, true}, *lib));
    }
    const auto bpmOf = [](const char* path) {   // CRASH.DBP put in a slot on a computer
        FIL f;
        if (f_open(&f, path, FA_READ) != FR_OK) return -1;
        std::vector<uint8_t> all(f_size(&f));
        UINT got = 0;
        const bool read = f_read(&f, all.data(), (UINT)all.size(), &got) == FR_OK;
        f_close(&f);
        if (!read || f_open(&f, "MY FOLLY/PROJ7.DBP", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return -1;
        f_write(&f, all.data(), (UINT)all.size(), &got);
        f_close(&f);
        return loaded(6);
    };
    CHECK(board::card.copyWorkAside());
    for (int m = 3; m <= 4; ++m) {
        project(m);
        CHECK(board::card.keepWork(*pj, {0, true}, *lib));
    }
    CHECK(bpmOf("MY FOLLY/CRASH.DBP") == 2);
    CHECK(board::card.copyWorkAside() && bpmOf("MY FOLLY/CRASH.DBP") == 4);
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0;
    const long runs = sweep(
        base, [] { board::card.copyWorkAside(); },
        [&](long, int) {
            if (problems(false)) ++unclean;
            WorkPlace at;
            int missing = 0;
            if (!boot() || board::card.loadWork(*pj, *scratch, *lib, at, missing) != board::Card::Work::Loaded ||
                pj->bpm != 64)
                ++lost;
        });
    printf("  power cuts, the song set aside: %ld cuts, %ld lost, %ld unclean\n", runs, lost, unclean);
    CHECK(runs > 0 && lost == 0 && unclean == 0);
}

static std::vector<uint8_t> fileBytes(const char* path);

// The timings of a session's `files gov` (issue 2546) leave the card as it was, also after a power cut. What the
// panel's hands do in a part is done here by the calls it makes.
static void testFileTimes() {
    using board::Card;
    using board::CardTimes;
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Mine") == FR_OK);
    wav("Sample/Mine/Own.WAV", 7, 9000);
    CHECK(boot());
    static SampleLib own;
    memset(&own, 0, sizeof own);
    CHECK(board::card.indexSamples(own) > 0);
    project(1);
    CHECK(board::card.saveSlot(0, *pj, own) && board::card.saveSlot(7, *pj, own));
    FILINFO fi;
    static CardTimes t;
    uint32_t now = 1000;
    char line[600];
    const auto there = [&](const std::string& path) { return f_stat(path.c_str(), &fi) == FR_OK; };
    const auto gone = [&] { return !there(CardTimes::kFolder) && !there(CardTimes::kPack); };
    const std::string root = std::string(CardTimes::kFolder) + "/", large = root + CardTimes::kLarge,
                      pack = std::string(CardTimes::kPack) + "/";
    const auto copied = [&](const std::string& from, const std::string& to) {
        int done;
        app::FilesRead r;
        do {
            r = board::card.copySome(from.c_str(), to.c_str(), done);
            t.step(*pj, own, false, now += 5);
        } while (r == app::FilesRead::More);
        return r == app::FilesRead::Whole;
    };
    const auto moves = [&] {
        app::SongUse u;
        char key[app::kSamplePathMax];
        app::SampleLib::keyOfFile(large.c_str(), key);
        CHECK(copied(large, std::string(CardTimes::kTo) + "/" + CardTimes::kLarge));
        for (int n = 0; board::card.songUse(n, key, ("/" + large).c_str(), u); ++n) CHECK(!u.uses && !u.unread);
        CHECK(board::card.dropFile(large.c_str(), true) == app::FilesRead::Whole);
    };
    const auto packs = [&] {
        own.leftOut = true;
        project(2);
        strcpy(pj->name, CardTimes::kFolder);
        for (app::Sound& a : pj->sounds)   // this library has none of the samples Folly brings
            if (core::playsSample(a.engine)) a.params[0] = 0;
        app::Str<48> folder(CardTimes::kPack);
        CHECK(board::card.newFolder(folder) && !strcmp(folder.c_str(), CardTimes::kPack));
        for (int i = 0; i < CardTimes::kOwn; ++i) {
            const std::string from = root + CardTimes::kOwnWav[i];
            const int at = own.fileAt(from.c_str(), true);
            CHECK(at >= 0);
            pj->sounds[i].engine = core::unit::Sampler;
            pj->sounds[i].params[0] = (int16_t)at;
            own.items[at].packed = 1;
            CHECK(copied(from, pack + CardTimes::kOwnWav[i]));
        }
        own.packs = CardTimes::kFolder;
        CHECK(board::card.writeSong(CardTimes::kPacked, *pj, own));
        own.packs = nullptr;
    };
    const auto opens = [&] {
        project(3);
        int missing = -1;
        CHECK(board::card.openSong(CardTimes::kPacked) != app::SongFile::None);
        app::SongRead r;
        bool first = true;
        do {
            r = board::card.readSong(app::kFileRow, app::Which::Saved, *pj, own, missing, first);
            first = false;
        } while (r == app::SongRead::More);
        CHECK(r == app::SongRead::Whole && missing == 0);
    };
    int saves = 0, songs = 0, limited = 0;
    std::set<std::string> jobs;
    for (int part = 0; part < CardTimes::kTimings; ++part) {
        t.begin(part, now);
        t.line(line, sizeof(line));
        const std::string job = std::string(line).substr(6, strcspn(line + 6, " "));
        jobs.insert(job);
        const uint32_t from = now;
        bool waits = false, over = false;
        while (now - from < 60000) {
            // the panel's save, which waits as Ui::saveWaits() does, and the main loop's check
            if (t.checksInPieces() && now - from == 100) waits = board::card.toCheck();
            if (waits && !board::card.toCheck()) {
                waits = false;
                CHECK(board::card.saveSlot(1, *pj, own));
                ++saves;
            }
            if (t.checksInPieces()) board::card.checkSome();
            if (now - from == 2000) {
                pj->sounds[2].trim ^= 1;
                if (job == "tells") CHECK(board::card.songTells(0, false, own).missing == 0);
                if (job == "moves") moves();
                if (job == "packs") packs();
                if (job == "opens") opens();
            }
            over = t.step(*pj, own, waits, now);
            if (over) break;
            now += 5;
        }
        t.line(line, sizeof(line));
        printf("  %s", line);
        char most[200];
        bool ok = true;
        if (t.limits(most, sizeof(most), ok)) {
            printf("    %s\n", most);
            CHECK(ok);
            ++limited;
        }
        CHECK(strstr(line, " error=0 ") != nullptr);
        CHECK(over == (job != "none" && job != "sounds" && job != "tells"));
        if (job == "clear") CHECK(gone());
        if (job == "sounds") CHECK(strstr(line, " marks=2 ") != nullptr);
        if (job == "list") CHECK(strstr(line, " names=1000 ") != nullptr);
        if (job == "rows") songs += strstr(line, " songs=3 ") != nullptr;
        if (job == "uses") CHECK(strstr(line, " uses=0 unread=0") != nullptr);
        if (job == "tells") CHECK(strstr(line, " tell=1 tell_us=0 held_ms=5 ") != nullptr);
        if (job == "large") {   // as the sampler reads them
            CHECK(strstr(line, " files=3") != nullptr);
            for (const std::string& f : {large, root + CardTimes::kOwnWav[0], root + CardTimes::kOwnWav[1]}) {
                const std::vector<uint8_t> v = fileBytes(f.c_str());
                const uint32_t kb = f == large ? CardTimes::kLargeKb : CardTimes::kOwnKb;
                uint32_t data = 0;
                if (v.size() > 44) memcpy(&data, v.data() + 40, 4);
                CHECK(v.size() == kb * 1024 && data == kb * 1024 - 44 && !memcmp(v.data(), "RIFF", 4));
                const int at = own.fileAt(f.c_str(), true);
                CHECK(at >= 0);
            }
        }
        if (job == "moves") CHECK(strstr(line, " kb=8192") && strstr(line, " drop=1 "));
        if (job == "packs") CHECK(strstr(line, " write=1 ") && there(CardTimes::kPacked));
        if (job == "opens") CHECK(strstr(line, " own=2") != nullptr);
    }
    CHECK(gone() && saves == 2 && songs == 1 && limited == 4 && jobs.size() == 14 && problems(true) == 0);

    // a limit that is passed, one that nothing was measured for, and a pass that a call made long
    const auto partOf = [&](const char* job) {
        for (int part = 0; part < CardTimes::kTimings; ++part) {
            t.begin(part, now);
            t.line(line, sizeof(line));
            if (!strncmp(line + 6, job, strlen(job))) return;
        }
        CHECK(!"such a part");
    };
    const auto says = [&](bool good, const char* what) {
        char most[200];
        bool ok = true;
        const bool any = t.limits(most, sizeof(most), ok) > 0;
        CHECK(any && ok == good && strstr(most, what));
    };
    partOf("packs");
    says(false, " write_us=0/300000");
    Card::called(board::CardCall::Copies, 30000);
    Card::called(board::CardCall::Writes, 300000);
    says(true, " copy_us=30000/30000 write_us=300000/300000");
    Card::called(board::CardCall::Writes, 300001);
    Card::called(board::CardCall::Writes, 5);
    says(false, " write_us=300001/300000");
    partOf("tells");
    t.step(*pj, own, false, now);
    t.step(*pj, own, false, now += 90);   // with nothing told in it
    Card::called(board::CardCall::Tells, 1000);
    t.step(*pj, own, false, now += 5);
    t.step(*pj, own, false, now += 40);
    says(true, " held_us=40000/40000");
    Card::called(board::CardCall::Tells, 1000);
    t.step(*pj, own, false, now += 5);
    t.step(*pj, own, false, now += 41);
    says(false, " held_us=41000/40000");
    partOf("moves");   // and hands that never do it
    for (int i = 0; i < 130 && !t.step(*pj, own, false, now); ++i) now += 1000;
    t.line(line, sizeof(line));
    CHECK(strstr(line, "files moves error=-2 ") != nullptr);

    t.begin(1, now);
    for (int i = 0; i < 3; ++i) t.step(*pj, own, false, now);
    CHECK(f_mkdir(CardTimes::kPack) == FR_OK);
    wav((pack + CardTimes::kOwnWav[0]).c_str(), 3, 100);
    CHECK(there(CardTimes::kFolder));
    CardTimes next;
    int took = 0;
    while (next.clearSome()) ++took;
    CHECK(gone() && took == 3 * CardTimes::kInEach + 3 + 1 + 2 && problems(true) == 0);
    CHECK(there("Sample/Mine/Own.WAV"));
    printf("  file timings: the card is as before, after a power cut too\n");
}

// In pieces with the keys polled between: the same audio as one read whole, and nothing half published.
static void testReadsInPieces() {
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    constexpr uint32_t kFrames = 240000;   // 5 s: 960 KB
    const auto wav = [](uint32_t frames, int mark) {
        std::vector<uint8_t> v(44 + (size_t)frames * 4);
        const auto w32 = [&](size_t at, uint32_t x) {
            for (int k = 0; k < 4; ++k) v[at + k] = (uint8_t)(x >> (8 * k));
        };
        memcpy(&v[0], "RIFF", 4);
        w32(4, (uint32_t)v.size() - 8);
        memcpy(&v[8], "WAVEfmt ", 8);
        w32(16, 16);
        v[20] = 1;
        v[22] = 2;
        w32(24, 48000);
        w32(28, 192000);
        v[32] = 4;
        v[34] = 16;
        memcpy(&v[36], "data", 4);
        w32(40, frames * 4);
        for (uint32_t i = 0; i < frames * 2; ++i) {
            const int16_t x = (int16_t)(i * 7 + mark);
            memcpy(&v[44 + i * 2], &x, 2);
        }
        return v;
    };
    putFile("Sample/Kick/Long.wav", wav(kFrames, 1));
    putFile("Sample/Kick/Other.wav", wav(20000, 99));
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    static SampleLib own;
    memset(&own, 0, sizeof own);
    CHECK(board::card.indexSamples(own) == 3);
    board::card.openPool();
    const auto item = [&](const char* name) {
        for (int i = 0; i < own.count; ++i)
            if (!strcmp(own.items[i].name, name)) return i;
        return -1;
    };
    const int big = item("Long"), other = item("Other");
    CHECK(big >= 0 && other >= 0);
    if (big < 0 || other < 0) return;
    const auto good = [&](int i, int mark) {
        const SampleItem& it = own.items[i];
        if (!it.data) return false;
        for (uint32_t f = 0; f < it.length; ++f)
            if (it.data[f] != (int16_t)(((int16_t)(f * 14 + mark) + (int16_t)(f * 14 + 7 + mark)) / 2)) return false;
        return true;
    };
    using Load = board::Card::Load;
    long worst = 0, calls = 0;
    const auto whole = [&](bool audition, int i, auto between) {
        Load r;
        do {
            const long was = sd::stats.sectorsRead;
            r = audition ? board::card.auditionSome(own, i) : board::card.loadSome(own, i);
            const long took = sd::stats.sectorsRead - was;
            if (took > worst) worst = took;
            ++calls;
            if (r == Load::More) CHECK((!own.items[i].data || own.items[i].partial) && board::card.reading());
            between();
        } while (r == Load::More);
        return r;
    };
    sd::resetCounts();
    CHECK(whole(false, big, [] {}) == Load::Ok && good(big, 1) && own.items[big].length == kFrames);
    CHECK(!board::card.reading());
    CHECK(calls > 20 && worst * 10 < sd::stats.sectorsRead);
    printf("  card: a 960 KB sample read in %ld pieces, the largest %ld of %ld sectors\n", calls, worst,
           sd::stats.sectorsRead);

    board::card.loadProjectSamples(own, *pj);
    CHECK(!own.items[big].data);
    int k = 0;
    project(1);
    CHECK(whole(false, big,
                [&] {
                    SlotInfo info;
                    if (++k % 16 == 0) CHECK(board::card.saveSlot(0, *pj, *lib));
                    else if (k % 4 == 0) CHECK(k < 16 || board::card.slotInfo(0, info));
                    board::card.poll();
                }) == Load::Ok &&
          good(big, 1));

    board::card.loadProjectSamples(own, *pj);
    CHECK(board::card.loadSome(own, big) == Load::More);
    CHECK(whole(false, other, [] {}) == Load::Ok && good(other, 99) && !own.items[big].data);
    CHECK(board::card.loadSome(own, big) == Load::More);
    CHECK(whole(true, big, [] {}) == Load::Ok && good(big, 1) && own.items[big].partial &&
          own.items[big].length == 144000);
    CHECK(whole(false, big, [] {}) == Load::Ok && good(big, 1) && good(other, 99) && !own.items[big].partial);
    board::card.loadProjectSamples(own, *pj);
    CHECK(board::card.loadSome(own, big) == Load::More);
    size_t room = 0;
    CHECK(board::card.lendPool(room) != nullptr && !board::card.reading());
    CHECK(board::card.loadSome(own, big) == Load::Full);
    board::card.endLend();
    CHECK(board::card.ensureLoaded(own, big) == Load::Ok && good(big, 1));

    // not a bad file, and read from the top afterwards
    board::card.loadProjectSamples(own, *pj);
    CHECK(board::card.loadSome(own, big) == Load::More);
    pin(false);
    loopFor(200);
    CHECK(board::card.loadSome(own, big) == Load::NoCard && !own.items[big].bad);
    pin(true);
    loopFor(200);
    CHECK(board::card.loadSome(own, big) == Load::More);
    sd::faults.writeRejected = 1;
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults = sd::Faults{};
    CHECK(board::card.saveSlot(0, *pj, *lib));
    CHECK(!own.items[big].bad);
    Load r = board::card.loadSome(own, big);
    if (r == Load::NoCard) r = board::card.ensureLoaded(own, big);
    else if (r == Load::More) r = board::card.ensureLoaded(own, big);
    CHECK(r == Load::Ok && good(big, 1) && good(other, 99) == (own.items[other].data != nullptr));
    printf("  card: a read in pieces survives saves, a preview, a recording, a pull and a fault\n");
}

// The board's heap is sealed after start-up (memory/SdramHeap.h); with the card out at the start, everything a card
// needs must be there already.
static void testSealedHeap() {
    static app::Phrase mem[cap::kPhraseBank];
    app::PhraseBank bank;
    bank.init(mem, cap::kPhraseBank);
    baseCard();
    pin(false);
    CHECK(!boot());
    projectFileInit();
    midiPhrasesInit();
    project(1);
    int missing = 0, id = -1;
    SlotInfo info;
    const PresetRecord r = preset("Sealed", 3);
    PresetRecord rec = r;
    gFirmwareBytes = 0;
    pin(true);
    CHECK(loopFor(200) == 1);
    presetsOpen(board::card.presets());
    CHECK(board::card.saveSlot(0, *pj, *lib) && board::card.saveSlot(0, *pj, *lib) && board::card.slotInfo(0, info));
    CHECK(board::card.loadSlot(0, *pj, *scratch, *lib, missing));
    CHECK(board::card.keepWork(*pj, {0, true}, *lib));
    loadPhrases(bank, *scratch, 0, 0);
    CHECK(presetSave(rec, -1, id) == PresetSave::Ok);
    sd::faults.writeRejected = 2;
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults.writeRejected = -1;
    CHECK(board::card.saveSlot(0, *pj, *lib) && board::card.deleteSlot(0));
    CHECK(board::card.exportOpen("Export/A", "B.wav") && board::card.exportWrite(mem, 100) &&
          board::card.exportRewrite(0, mem, 44) && board::card.exportClose(true));
    CHECK(gFirmwareBytes == 0);
    gFirmwareBytes = -1;
    printf("  card: a session with a late card, a fault, saves, loads and an export takes no memory\n");
}

// The ordinary diagnostics must not overwrite a session's log. The real board/Session.cpp plays K7's table, a restart
// in every run.
struct Restart {};
extern "C" {
RccStub gRcc;
PwrStub gPwr;
RtcStub gRtc;
uint32_t SystemCoreClock = 520000000u;
void NVIC_SystemReset(void) { throw Restart{}; }
}
namespace board {
uint32_t resetFlags() { return 0; }
bool crashDrilling() { return false; }
}
static void putText(const char* path, const char* text) {
    static FIL f;
    UINT n;
    CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK &&
          f_write(&f, text, (UINT)strlen(text), &n) == FR_OK && f_close(&f) == FR_OK);
}
static std::string diagText() {
    static char t[4096];
    return board::card.readIfPresent("NEMDIAG.TXT", t, sizeof t) ? t : "(no file)";
}
static void testSessionLog() {
    constexpr int kHung = 4;   // the power goes in this run, and the next start skips it
    baseCard();
    CHECK(boot());
    putText("NEMRUN.TXT", "T1");
    std::string want;
    int index = 0, count = 0, starts = 0;
    bool done = false;
    while (starts < 60) {
        CHECK(boot());
        const board::SessionRun* run = board::sessionBegin(index, count, done);
        ++starts;
        if (index == kHung + 1)
            want += "\r\n=== T1 run 5/" + std::to_string(count) + " did not finish (hang or power cut): skipped\r\n";
        CHECK(board::sessionActive());
        const std::string mid = "status " + std::to_string(starts) + "\r\n",
                          block = "block " + std::to_string(index) + "\r\n";
        CHECK(board::writeDiag(mid.data(), mid.size()));
        want += mid;
        if (!run) break;
        if (index == kHung) continue;
        want += block;
        bool restarted = false;
        try {
            board::sessionFinish(index, block.data(), block.size());
        } catch (const Restart&) { restarted = true; }
        CHECK(restarted);
    }
    CHECK(done && count > kHung + 1 && starts == count + 1);
    CHECK(diagText() == want);
    // without a session they replace the file, and never make one
    CHECK(f_unlink("NEMRUN.TXT") == FR_OK);
    CHECK(boot());
    CHECK(!board::sessionBegin(index, count, done) && !done && !board::sessionActive());
    CHECK(board::writeDiag("now\r\n", 5) && diagText() == "now\r\n");
    CHECK(f_unlink("NEMDIAG.TXT") == FR_OK);
    CHECK(!board::writeDiag("now\r\n", 5) && diagText() == "(no file)");
    printf("  session log: %d starts, every run's block kept\n", starts);
}

// One left off the card is passed over.
static void testSessionNextBuild() {
    for (const bool waits : {true, false}) {
        baseCard();
        CHECK(boot());
        CHECK(f_mkdir("_next") == FR_OK);
        if (waits) putText("_next/Drumboy_Pro_Fw_T1B.bin", "second");
        putText("NEMRUN.TXT", "T1");
        int index = 0, count = 0;
        bool done = false;
        CHECK(board::sessionBegin(index, count, done) && std::string(board::sessionId()) == "T1");
        try {
            board::sessionFinish(count - 1, "end\r\n", 5);
        } catch (const Restart&) {}
        char t[48] = "";
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) &&
              std::string(t).rfind(waits ? "T1B\r\n" : "T1 done", 0) == 0);
        CHECK(board::card.readIfPresent("Drumboy_Pro_Fw_T1B.bin", t, sizeof t) == waits);
        CHECK(!board::card.readIfPresent("_next/Drumboy_Pro_Fw_T1B.bin", t, sizeof t));
        const board::SessionRun* r = board::sessionBegin(index, count, done);
        CHECK(waits ? r && !(r->load & board::LoadByHand) && std::string(board::sessionId()) == "T1B" : !r && done);
        if (!waits) continue;
        try {
            board::sessionFinish(count - 1, "end\r\n", 5);
        } catch (const Restart&) {}
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) && std::string(t).rfind("T1B done", 0) == 0);
        CHECK(!board::sessionBegin(index, count, done) && done);
    }
    CHECK(f_unlink("NEMRUN.TXT") == FR_OK);
}

static std::vector<uint8_t> fileBytes(const char* path) {
    FIL f;
    UINT got = 0;
    if (f_open(&f, path, FA_READ) != FR_OK) return {};
    std::vector<uint8_t> b(f_size(&f));
    CHECK(f_read(&f, b.data(), (UINT)b.size(), &got) == FR_OK && got == b.size() && f_close(&f) == FR_OK);
    return b;
}
// Random hands work in a folder of their own: the player's files stay byte for byte.
static void testHandsHaveTheirOwnFolder() {
    baseCard();
    CHECK(boot());
    Project* pj = new Project;
    SampleLib* lib = new SampleLib;
    makeDemo(*pj);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    char path[32];
    snprintf(path, sizeof path, "%s", board::ownPath("PROJ2.DBP"));
    const std::vector<uint8_t> mine = fileBytes(path);
    CHECK(!mine.empty());
    const auto homeAt = [&](const char* run) {
        putText("NEMRUN.TXT", run);
        CHECK(boot());
        board::sessionHome();
        return std::string(board::ownPath(""));
    };
    CHECK(homeAt("K16 next=0") == "MY FOLLY/");
    CHECK(homeAt("T1 next=1") == "MY FOLLY/");
    CHECK(homeAt("T1 next=0") == "MY FOLLY/");
    CHECK(homeAt("T1 next=5") == std::string(board::kHandsHome) + "/");
    CHECK(homeAt("T1 next=2") == std::string(board::kHandsHome) + "/");
    CHECK(homeAt("K16 next=12") == std::string(board::kHandsHome) + "/");
    for (const char* run : {"K30", "K30 next=1", "K30 next=8"})
        CHECK(homeAt(run) == std::string(board::kLiveHome) + "/");
    CHECK(homeAt("T1 next=5") == std::string(board::kHandsHome) + "/");
    app::SlotInfo si;
    CHECK(!board::card.slotInfo(1, si));
    pj->bpm = 77;
    CHECK(board::card.saveSlot(1, *pj, *lib) && board::card.saveSlot(1, *pj, *lib) && board::card.slotInfo(1, si) &&
          board::card.deleteSlot(1));
    CHECK(boot() && std::string(board::ownPath("")) == std::string(board::kHandsHome) + "/");
    CHECK(fileBytes(path) == mine);
    board::playIn(nullptr);
    CHECK(boot() && board::card.slotInfo(1, si) && f_unlink("NEMRUN.TXT") == FR_OK);
    delete lib;
    delete pj;
}

// A release writes NEMDIAG.TXT over at every STOP: the log must go by another name first.
static void testSessionLeavesARelease(const std::vector<std::string>& builds) {
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("_next") == FR_OK);
    for (size_t b = 1; b < builds.size(); ++b) putText(("_next/Drumboy_Pro_Fw_" + builds[b] + ".bin").c_str(), "x");
    putText("NEMRUN.TXT", builds[0].c_str());
    putText("NEMDIAG.TXT", "");
    std::string log;
    char t[64] = "";
    int index = 0, count = 0;
    bool done = false;
    for (size_t b = 1; b < builds.size(); ++b) {
        CHECK(board::sessionBegin(index, count, done) && diagText() == log && board::sessionId() == builds[b - 1]);
        try {
            board::sessionFinish(count - 1, "end\r\n", 5);
        } catch (const Restart&) {}
        log += "end\r\n";
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) && std::string(t) == builds[b] + "\r\n");
    }
    CHECK(board::card.readIfPresent("Drumboy_Pro_Fw_PLAY.bin", t, sizeof t));
    CHECK(board::card.readIfPresent("NEMDIAG_CARD.TXT", t, sizeof t) && std::string(t).rfind(log, 0) == 0);
    CHECK(!board::sessionBegin(index, count, done) && !done && !board::sessionActive());
    CHECK(board::writeDiag("now\r\n", 5) && diagText() == "now\r\n");
    for (const char* f : {"NEMRUN.TXT", "NEMDIAG.TXT", "NEMDIAG_CARD.TXT"}) CHECK(f_unlink(f) == FR_OK);
}

// The cables need nobody; a person's run comes back after every power cut until they end it.
static void testHandsComeAfterTheCables() {
    baseCard();
    CHECK(boot());
    putText("NEMRUN.TXT", "T1");
    putText("NEMDIAG.TXT", "");
    int index = -1, count = 0;
    bool done = false;
    const board::SessionRun* r = board::sessionBegin(index, count, done);
    CHECK(r && index == 0 && r->parts == board::SessionParts::Cables && !(r->load & board::LoadByHand));
    try {
        board::sessionFinish(index, "", 0);
    } catch (const Restart&) {}
    for (int start = 0; start < 3; ++start) {
        r = board::sessionBegin(index, count, done);
        CHECK(r && index == 1 && (r->load & board::LoadByHand) && r->secs > 0);
    }
    CHECK(diagText().empty());
    try {
        board::sessionFinish(index, "end\r\n", 5);
    } catch (const Restart&) {}
    while ((r = board::sessionBegin(index, count, done))) {
        CHECK(index > 1 && !(r->load & board::LoadByHand));
        try {
            board::sessionFinish(index, "end\r\n", 5);
        } catch (const Restart&) {}
    }
    CHECK(done);
    for (const char* f : {"NEMRUN.TXT", "NEMDIAG.TXT"}) CHECK(f_unlink(f) == FR_OK);
}

// Three samples more than the list holds.
static void testFullSampleList() {
    baseCard();
    CHECK(boot());
    SampleLib* lib = new SampleLib;
    board::card.indexSamples(*lib);
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    constexpr int kFiles = kMaxSamples + 3, kFolder = 100;
    for (int i = 0; i < kFiles; ++i) {
        char p[48];
        const int d = i / kFolder;
        snprintf(p, sizeof p, "Sample/F%02d", d);
        if (i % kFolder == 0) CHECK(f_mkdir(p) == FR_OK);
        snprintf(p, sizeof p, "Sample/F%02d/Hit %02d.wav", d, i % kFolder);
        putFile(p, {'R', 'I', 'F', 'F'});
    }
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    new (lib) SampleLib;
    sd::resetCounts();
    CHECK(board::card.indexSamples(*lib) == kCardSamples && lib->count == kCardSamples);
    // files of a folder not opened aren't counted
    CHECK(board::card.samplesIgnored() > 0 && board::card.foldersIgnored() > 0);
    int lost = 0, unsorted = 0;
    for (int i = 0; i < lib->count; ++i) {
        lost += lib->find(lib->items[i].path) != i;
        unsorted += i > 0 && strcmp(lib->items[i - 1].path, lib->items[i].path) >= 0;
    }
    CHECK(lost == 0 && unsorted == 0);

    // a song's samples that found no place in the list are kept, and play
    CHECK(f_mkdir("Sample/F00/Mine") == FR_OK);
    for (int l = 0; l < cap::kLanes; ++l) {
        char p[48];
        snprintf(p, sizeof p, "Sample/F00/Mine/%d.wav", l);
        wav(p, (int16_t)(100 * (l + 1)), 500);
    }
    const std::string tags = "0.wav\t-\t69\t-\t-\t-\t-6.0\n";
    putFile("Sample/F00/Mine/TAGS.TXT", {tags.begin(), tags.end()});
    SampleLib* small = new SampleLib;
    makeDefaultProject(*pj);
    for (int l = 0; l < cap::kLanes; ++l) {
        char p[24];
        snprintf(p, sizeof p, "F00/Mine/%d.wav", l);
        small->pathRoom = lib->pathRoom;
        pj->sounds[l].engine = core::unit::Sampler;
        pj->sounds[l].params[0] = (int16_t)small->addMissing(p);
        CHECK(pj->sounds[l].params[0] == l && lib->find(p) < 0);
    }
    CHECK(board::card.saveSlot(6, *pj, *small));
    delete small;
    int missing = 0;
    for (int round = 0; round < 2; ++round) {
        CHECK(boot());
        new (lib) SampleLib;
        CHECK(board::card.indexSamples(*lib) == kCardSamples);
        board::card.openPool();
        CHECK(board::card.loadSlot(6, *pj, *scratch, *lib, missing) && missing == 0);
        for (int l = 0; l < cap::kLanes; ++l) {
            const int i = pj->sounds[l].params[0];
            CHECK(i >= kCardSamples && board::card.ensureLoaded(*lib, i) == board::Card::Load::Ok &&
                  lib->items[i].data[0] == 100 * (l + 1) && lib->items[i].root == (l ? 0 : 69));
        }
        CHECK(board::card.loadSlot(6, *pj, *scratch, *lib, missing) && missing == 0);
        ++pj->bpm;
        CHECK(board::card.saveSlot(6, *pj, *lib));
    }

    // the paths' memory is full before the list: the same places are kept
    baseCard();
    CHECK(boot() && f_mkdir("Sample/Long") == FR_OK);
    const std::string tail(200, 'x');
    for (int i = 0; i < 800; ++i) putFile(("Sample/Long/" + std::to_string(i) + tail + ".wav").c_str(), {'R'});
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) < 800 && board::card.samplesIgnored() > 0);
    for (int i = 0; i < 128 - kTakePlaces; ++i)
        CHECK(lib->addMissing(
                  ("Gone/A sample of some fifty letters, a long name " + std::to_string(i) + ".wav").c_str()) >= 0);
    // whatever names fill, the last places and paths stay a take's
    while (lib->pathRoom(12)) {}
    const auto take = [&] {
        size_t room = 0;
        int16_t* const to = board::card.lendPool(room);
        for (int i = 0; i < 400; ++i) to[i] = 7777;
        board::card.endLend();
        return board::card.keepRecording(*lib, 400, 44100);
    };
    for (int i = 0; i < kTakePlaces; ++i) {
        const int at = take();
        CHECK(at >= 0 && lib->items[at].path);
    }
    new (lib) SampleLib;
    board::card.indexSamples(*lib);
    lib->count = kMaxSamples - kTakePlaces;
    CHECK(lib->addMissing("Gone/One more.wav") < 0);
    printf("  a full list: its last places keep a song's missing samples\n");
    delete lib;
}

// Nested folders, none, long names, names alike when cut, any capitals.
static void testStrangersSamples() {
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    std::vector<uint8_t> wav = {'R', 'I', 'F', 'F', 236, 0, 0,   0,   'W', 'A',  'V',  'E', 'f', 'm', 't',
                                ' ', 16,  0,   0,   0,   1, 0,   1,   0,   0x80, 0xBB, 0,   0,   0,   0x77,
                                1,   0,   2,   0,   16,  0, 'd', 'a', 't', 'a',  200,  0,   0,   0};
    wav.resize(44 + 200, 7);
    const std::string longName(100, 'x');
    const struct {
        const char* folder;
        const char* file;
        const char* cat;
        int role;
    } kFiles[] = {
        {"", "Loose.wav", "NO FOLDER", 0},
        {"Pack/Drums/Snares", "Tight.Wav", "SNARES", (int)Role::Snare},
        {"Pack/Drums/Snares/Brushes and Rods", "Soft.WaV", "BRUSHES AND", 0},
        {"Pack/Drums", "Loop.wav", "DRUMS", 0},
        {"Other/Snares", "Tight.wav", "SNARES", (int)Role::Snare},
        {"Drum Machine 808", "Boom.wav", "DRUM MACHIN", 0},
        {"Drum Machine 909", "Boom.wav", "DRUM M~909", 0},
        {"Drum Machinery 909", "Boom.wav", "DRUM MAC~2", 0},
        {longName.c_str(), "Far.wav", "XXXXXXXXXXX", 0},
        {"Pack/rec", "Room.wav", "REC IN PACK", 0},
        {"all", "Any.wav", "ALL~2", 0},
        {"Pack/__MACOSX", "._Tight.wav", nullptr, 0},
        {"Pack/Papers", "Read me.txt", nullptr, 0},
    };
    for (const auto& k : kFiles) {
        std::string at = "Sample";
        const std::string folder = k.folder;
        for (size_t from = 0; from < folder.size();) {
            const size_t to = std::min(folder.find('/', from), folder.size());
            at += "/" + folder.substr(from, to - from);
            const FRESULT r = f_mkdir(at.c_str());
            CHECK(r == FR_OK || r == FR_EXIST);
            from = to + 1;
        }
        putFile((at + "/" + k.file).c_str(), wav);
    }
    putFile("Sample/Drum Machine 909/TAGS.TXT",
            {'B', 'o', 'o', 'm', '.', 'w', 'a', 'v', '\t', 'K', 'I', 'C', 'K', '\n'});
    CHECK(f_mkdir(("Sample/" + longName + "/" + longName).c_str()) == FR_OK);
    putFile(("Sample/" + longName + "/" + longName + "/" + longName + ".wav").c_str(), wav);
    CHECK(f_mkdir(("Sample/" + longName + "/" + longName + "/" + longName).c_str()) == FR_OK);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    new (lib) SampleLib;
    int listed = 0;
    CHECK(board::card.indexSamples(*lib) == 12);
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1 && lib->foldersInMore() == 0);
    board::card.openPool();
    for (const auto& k : kFiles) {
        const std::string key = std::string(k.folder) + (*k.folder ? "/" : "") + k.file;
        const int i = lib->find(key.c_str());
        CHECK((i >= 0) == (k.cat != nullptr));
        if (i < 0 || !k.cat) continue;
        ++listed;
        if (strcmp(lib->cats[lib->items[i].cat], k.cat))
            printf("  %s is in %s\n", key.c_str(), lib->cats[lib->items[i].cat]);
        CHECK(!strcmp(lib->cats[lib->items[i].cat], k.cat));
        CHECK(lib->items[i].role == (strstr(k.folder, "Machine 909") ? (int)Role::Kick : k.role));
        CHECK(board::card.ensureLoaded(*lib, i) == board::Card::Load::Ok && lib->items[i].length == 100);
    }
    CHECK(listed == 11);
    for (int c = 2; c < lib->catCount; ++c) CHECK(strcmp(lib->cats[c - 1], lib->cats[c]) < 0);
    for (int c = 1; c < lib->catCount; ++c) CHECK(strcmp(lib->cats[c], "PACK") && strcmp(lib->cats[c], "PAPERS"));

    // more on the card: added at the end, so the numbers songs hold stay
    const int had = lib->count;
    std::vector<std::string> paths;
    for (int i = 0; i < had; ++i) paths.push_back(lib->items[i].path);
    const std::string take = "Field recording at the lake take ";
    for (const char* d : {"Sample/Rec", "Sample/Lake", "Sample/Lake/Night"}) CHECK(f_mkdir(d) == FR_OK);
    putFile("Sample/Rec/REC0001.wav", wav);
    strcpy(lib->items[had].name, "REC0001");   // kept since the start: REC/ whatever the card calls the folder
    lib->items[had].path = "REC/REC0001.wav";
    lib->items[had].cat = (uint8_t)lib->addCategory("REC");
    ++lib->count;
    putFile(("Sample/Lake/" + take + "1.wav").c_str(), wav);
    putFile(("Sample/Lake/Night/" + take + "2.wav").c_str(), wav);
    putFile("Sample/Pack/Drums/Snares/Late.wav", wav);
    CHECK(board::card.indexNew(*lib) == 3 && lib->count == had + 4);
    int moved = 0;
    for (int i = 0; i < had; ++i) moved += paths[(size_t)i] != lib->items[i].path;
    CHECK(moved == 0);
    const int one = lib->find(("Lake/" + take + "1.wav").c_str()),
              two = lib->find(("Lake/Night/" + take + "2.wav").c_str()), late = lib->find("Pack/Drums/Snares/Late.wav");
    CHECK(one > had && two > had && late > had);
    if (one > had && two > had && late > had) {
        CHECK(!strcmp(lib->items[one].name, "Field re~e take 1") && !strcmp(lib->items[two].name, "Field re~e take 2"));
        CHECK(!strcmp(lib->cats[lib->items[late].cat], "SNARES") && lib->items[late].role == (int)Role::Snare &&
              !strcmp(lib->cats[lib->items[two].cat], "NIGHT"));
        for (const int i : {one, two, late}) CHECK(board::card.ensureLoaded(*lib, i) == board::Card::Load::Ok);
    }
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1);
    CHECK(board::card.indexNew(*lib) == 0);
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1);

    pin(false);
    CHECK(!boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 0 && board::card.indexNew(*lib) == 0);
    pin(true);
    CHECK(loopFor(3000) == 1);
    CHECK(board::card.indexNew(*lib) == 16 && lib->sortedEnd == 16);

    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    constexpr int kFolders = kMaxSampleCats + 20;
    for (int i = 0; i < kFolders; ++i) {
        char p[48];
        snprintf(p, sizeof p, "Sample/Box %03d", i);
        CHECK(f_mkdir(p) == FR_OK);
        strcat(p, "/One.wav");
        putFile(p, wav);
    }
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == kFolders + 1);
    const int more = kMaxSampleCats - 2;
    CHECK(!strcmp(lib->cats[more], "MORE") && lib->foldersInMore() == lib->catSize(more) &&
          lib->catSize(more) == kFolders + 1 - (more - 1));
    int wrong = 0;
    for (int i = 0; i < lib->count; ++i) {
        const char* cat = lib->cats[lib->items[i].cat];
        wrong += strcmp(cat, "MORE") && strcmp(cat, "KICK") && strncmp(cat + 4, lib->items[i].path + 4, 3);
    }
    CHECK(wrong == 0);
    CHECK(!strcmp(lib->cats[lib->addCategory("REC")], "REC"));
    new (lib) SampleLib;
}

// In sectors, because time is the card's own (some 12 a millisecond on the board).
static void testReadsOnePass() {
    constexpr int kShipped = 440;
    // one search of a folder that size in one-sector clusters. A sold card (64) needs half: some 5 ms
    constexpr long kOnePass = 115;
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/KITS") == FR_OK);
    const auto file = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {});
    };
    putFile("MY FOLLY/KITS/ALTS.TXT", file(DBOY_KIT_ALTS));
    std::vector<std::filesystem::path> own;
    for (const auto& e : std::filesystem::directory_iterator(DBOY_ENGINE_PRESETS))
        if (e.path().extension() == ".PRS") own.push_back(e.path());
    std::sort(own.begin(), own.end());
    int files = 40;
    for (const auto& p : own) {
        putFile(("MY FOLLY/PRESETS/" + p.filename().string()).c_str(), file(p));
        ++files;
    }
    for (int i = 0; files < kShipped; ++i, ++files) {
        uint8_t body[kPresetSize];
        char name[32], p[64];
        snprintf(name, sizeof name, "Another sound %d", i);
        PresetRecord r = preset(name, i);
        r.id = (uint16_t)(2000 + i);
        encodePresetFile(r, body);
        snprintf(p, sizeof p, "MY FOLLY/PRESETS/%04d %s.PRS", 2000 + i, name);
        putFile(p, std::vector<uint8_t>(body, body + sizeof body));
    }
    f_mount(nullptr, SDPath, 0);

    const auto reads = [] { return (long)sd::stats.sectorsRead; };
    sd::resetCounts();
    CHECK(boot());
    const long without = reads();
    CHECK(presetCount() >= kShipped);
    CHECK(sd::stats.sectorsWritten == 0);
    finishedSong(*pj);
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(board::card.keepWork(*pj, WorkPlace{kNoSlot, true}, *lib));
    presetsWriteIndex();
    CHECK(boot());
    sd::resetCounts();
    presetsForget();
    presetsOpen(board::card.presets());
    const long with = reads();
    CHECK(with < without / 8);

    // a kit lands while the song plays: a file a pass
    static KitAltRow rows[cap::kKitAltRows];
    static HotSound heldMem[cap::kHotSet], wholeMem[cap::kHotSet];
    KitAlts alts;
    alts.init(rows, cap::kKitAltRows);
    CHECK(board::card.loadKitAlts(alts) > 0);
    long worst = 0, most = 0;
    int passes = 0;
    HotSet held;
    held.init(heldMem, cap::kHotSet);
    static Kit kit;
    for (const FactoryKitDef& k : kFactoryKits) {
        CHECK(factoryKitInto(k.id, kit));
        applyKit(*pj, kit);
        CHECK(held.stale(*pj) || k.id == kFactoryKits[0].id);
        const long from = reads();
        for (bool more = true; more; ++passes) {
            const long at = reads();
            more = held.step(*pj, alts);
            worst = std::max(worst, reads() - at);
        }
        most = std::max(most, reads() - from);
        CHECK(held.size() > 0);
        HotSet whole;
        whole.init(wholeMem, cap::kHotSet);
        CHECK(whole.fill(*pj, alts) == held.size());
        for (int i = 0; i < held.size() && i < whole.size(); ++i)
            CHECK(heldMem[i].id == wholeMem[i].id && heldMem[i].role == wholeMem[i].role);
        CHECK(!held.step(*pj, alts) && held.size() == whole.size());
    }
    CHECK(worst <= kOnePass);
    CHECK(most > 5 * worst);   // the whole kit is too much for one pass

    presetsForget();
    CHECK(factoryKitInto(kFactoryKits[1].id, kit));
    applyKit(*pj, kit);
    while (held.step(*pj, alts)) {}
    CHECK(held.size() == 0);
    presetsOpen(board::card.presets());
    held.cardBack();
    while (held.step(*pj, alts)) {}
    HotSet whole;
    whole.init(wholeMem, cap::kHotSet);
    CHECK(held.size() == whole.fill(*pj, alts) && held.size() > 0);
    // not read again for a card put back
    held.cardBack();
    CHECK(!held.stale(*pj));
    printf(
        "  a card of %d presets: the list %ld sectors from the files, %ld from the index a keep leaves; a kit's alternates %ld at most in a pass of %ld\n",
        files, without, with, worst, most);
}

// An update (docs/INSTALL.txt): the release's files come from /FOLLY, which is never written, the player's stay.
static void testShippedFolder() {
    static FATFS fs;
    const auto prs = [](int id, const char* name) {
        uint8_t body[kPresetSize];
        PresetRecord r = preset(name, id);
        r.id = (uint16_t)id;
        encodePresetFile(r, body);
        char file[kPresetFileMax + 1];
        presetFileNameFor(id, name, file);
        return std::make_pair(std::string(file), std::vector<uint8_t>(body, body + sizeof body));
    };
    const auto phr = [](int id, const char* name) {
        struct : ByteSink {
            std::vector<uint8_t> b;
            bool write(const void* d, size_t n) override {
                b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n);
                return true;
            }
        } sink;
        makeNewProject(*scratch);
        app::Phrase ph;
        memset(&ph, 0, sizeof ph);
        ph.id = (uint16_t)id;
        ph.kind = (uint8_t)app::Role::Lead;
        ph.len = 8;
        strcpy(ph.name, name);
        for (int i = 0; i < ph.len; ++i) {
            app::freshStep(ph.steps[i], 20);
            app::setStepOn(ph.steps[i], true);
        }
        CHECK(app::keepPhrase(*scratch, ph) == 0 && writeProject(*scratch, sink));
        return sink.b;
    };
    const auto tone = [](uint8_t v) {
        constexpr uint8_t kHead[] = {'R', 'I', 'F', 'F', 0,  0, 0,   0,   'W', 'A',  'V',  'E', 'f', 'm',  't',
                                     ' ', 16,  0,   0,   0,  1, 0,   1,   0,   0x44, 0xAC, 0,   0,   0x88, 0x58,
                                     1,   0,   2,   0,   16, 0, 'd', 'a', 't', 'a',  0xD0, 7,   0,   0};
        std::vector<uint8_t> b(sizeof kHead + 2000, v);
        memcpy(b.data(), kHead, sizeof kHead);
        return b;
    };
    const std::vector<uint8_t> wav = tone(0x33), ff = backdropFile("fireflies"), sand = backdropFile("sandpile");
    // a computer dates its files; the board's all have FatFs's one date
    const auto fromComputer = [&](const char* at) {
        static FIL f;
        CHECK(f_open(&f, at, FA_READ) == FR_OK);
        const size_t entry = (size_t)(f.dir_ptr - fs.win);
        for (uint8_t* sec :
             {sd::image() + (size_t)f.dir_sect * 512, fs.winsect == f.dir_sect ? (uint8_t*)fs.win : nullptr})
            if (sec) {
                sec[entry + 22] = 0x40;
                sec[entry + 23] = 0x51;
            }
        CHECK(f_close(&f) == FR_OK);
        FILINFO fi;
        CHECK(f_stat(at, &fi) == FR_OK && fi.ftime == 0x5140);
    };
    const auto put = [&](const std::string& at, const std::vector<uint8_t>& b, bool board = false) {
        for (size_t k = at.find('/'); k != std::string::npos; k = at.find('/', k + 1)) {
            const FRESULT r = f_mkdir(at.substr(0, k).c_str());
            CHECK(r == FR_OK || r == FR_EXIST);
        }
        putFile(at.c_str(), b);
        if (!board) fromComputer(at.c_str());
    };
    // baseCard's presets 100-139 are the older release's
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (int i = 0; i < 40; ++i)
        fromComputer(("MY FOLLY/PRESETS/" + prs(100 + i, ("Preset " + std::to_string(i)).c_str()).first).c_str());
    const auto over = prs(105, "Preset 5"), kick = prs(1500, "Copied Kick");
    // a player's save over a library sound
    put("MY FOLLY/PRESETS/" + over.first, prs(105, "Mine Over 5").second, true);
    put("MY FOLLY/PRESETS/808 Kick.PRS", kick.second);
    put("MY FOLLY/KITS/BELFRY.KIT", kitBytes("OLD BELFRY", 1));
    put("MY FOLLY/KITS/MINE.KIT", kitBytes("MINE", 2));
    put("MY FOLLY/BD/bd00011.nbd", sand);
    put("PHRASES/Factory/FACTORY1.PHR", phr(300, "OLD"));
    put("PHRASES/Factory/FACTORY4.PHR", phr(301, "GONE"));
    put("PHRASES/MINE.PHR", phr(302, "MINE"));
    put("Sample/Kick/Shared.wav", wav);
    put("Sample/Kick/Mine.wav", wav);
    const auto own = prs(1000, "My Bass");
    put("MY FOLLY/PRESETS/" + own.first, own.second);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    CHECK(presetCount() == kCardPresets + 2);
    project(3);
    CHECK(board::card.saveSlot(4, *pj, *lib));

    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    const auto same = prs(100, "Preset 0"), added = prs(150, "Added");
    std::vector<uint8_t> newer = prs(100, "Preset 0 B").second;
    put("FOLLY/PRESETS/" + same.first, newer);
    put("FOLLY/PRESETS/" + added.first, added.second);
    put("FOLLY/PRESETS/" + over.first, over.second);
    const auto more = prs(32001, "Second Range");   // past the player's numbers
    put("FOLLY/PRESETS/" + more.first, more.second);
    put("MY FOLLY/PRESETS/" + more.first, prs(32001, "Old Copy").second);
    put("FOLLY/KITS/BELFRY.KIT", kitBytes("BELFRY", 3));
    put("FOLLY/BD/bd00011.nbd", ff);
    put("FOLLY/PHRASES/FACTORY1.PHR", phr(300, "NEW"));
    put("FOLLY/SAMPLES/Kick/Shared.wav", tone(0x44));
    put("FOLLY/SAMPLES/ATTIC/Ours.wav", wav);
    std::vector<uint8_t> pack(20000, 7);
    put("FOLLY/PACKS/PRISM/BANKS.NPK", pack);
    for (const char* mac : {"FOLLY/PRESETS/._0150 Added.PRS", "FOLLY/KITS/._BELFRY.KIT", "FOLLY/BD/._bd00011.nbd",
                            "FOLLY/PHRASES/._FACTORY1.PHR", "FOLLY/SAMPLES/ATTIC/._Ours.wav", "FOLLY/SAMPLES/._ATTIC"})
        put(mac, wav);   // Finder leaves one beside every file it copies
    f_mount(nullptr, SDPath, 0);
    sd::powerCycle();
    disk.is_initialized[0] = 0;
    CHECK(boot());
    CHECK(loaded(4) == 3);
    // 100, 105, 150 and 32001 are in /FOLLY
    const int listed = presetCount();
    CHECK(listed == kCardPresets + 4);
    CHECK(!strcmp(presetName(32001), "Second Range") && presetLoad(32001));
    CHECK(!strcmp(presetName(100), "Preset 0 B") && !strcmp(presetName(150), "Added") &&
          !strcmp(presetName(101), "Preset 1"));
    CHECK(!strcmp(presetName(1000), "My Bass") && !strcmp(presetName(1500), "Copied Kick"));
    CHECK(!strcmp(presetName(105), "Mine Over 5") && presetLoad(105) && presetLoad(1500));
    CHECK(presetLoad(100) && presetLoad(1000));
    static Kit kits[cap::kKitBank];
    KitBank bank;
    bank.init(kits, cap::kKitBank);
    int skipped = -1;
    CHECK(readKits(bank, *lib, &skipped) == 2 && skipped == 0 && bank.find("BELFRY") >= 0 && bank.find("MINE") >= 0 &&
          bank.find("OLD BELFRY") < 0);
    gfx::BackdropShelf shelf;
    CHECK(board::card.loadBackdrops(shelf) == 1 && shelf.bytes() == ff.size());
    static app::Phrase phrases[cap::kPhraseBank];
    static app::PhraseChords chords[cap::kPhraseBank];
    app::PhraseBank pb;
    pb.init(phrases, cap::kPhraseBank, chords);
    CHECK(loadPhrases(pb, *scratch, 0, 0, &skipped) == 2 && skipped == 0 && !strcmp(pb.at(0).name, "NEW") &&
          !strcmp(pb.at(1).name, "MINE"));
    new (lib) SampleLib;
    lib->count = kCardSamples - 4;   // exactly these four: a file in both folders takes one place
    CHECK(board::card.indexSamples(*lib) == 4);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 4);
    CHECK(lib->find("Kick/Shared.wav") >= 0 && lib->find("Kick/Mine.wav") >= 0 &&
          lib->find("Kick/A long sample name.wav") >= 0 && lib->find("ATTIC/Ours.wav") >= 0);
    const int shared = lib->find("Kick/Shared.wav"), mine = lib->find("Kick/Mine.wav");
    board::card.openPool();
    CHECK(board::card.ensureLoaded(*lib, shared) == board::Card::Load::Ok && lib->items[shared].data[0] == 0x4444);
    CHECK(board::card.ensureLoaded(*lib, mine) == board::Card::Load::Ok && lib->items[mine].data[0] == 0x3333);
    storage::NpkSource* src = board::card.openBanks();
    CHECK(src && src->size() == pack.size());

    PresetRecord r = preset("Another", 5);
    int id = -1;
    CHECK(presetSave(r, 100, id) == PresetSave::Missing);
    CHECK(presetSave(r, 105, id) == PresetSave::Missing);
    CHECK(presetSave(r, 32001, id) == PresetSave::Missing);
    CHECK(presetSave(r, -1, id) == PresetSave::Ok && id == 1501);
    CHECK(presetSave(r, 1000, id) == PresetSave::Ok);
    FILINFO fi;
    CHECK(f_stat("MY FOLLY/PRESETS/1501 Another.PRS", &fi) == FR_OK &&
          f_stat("FOLLY/PRESETS/1501 Another.PRS", &fi) == FR_NO_FILE);
    CHECK(boot());
    CHECK(presetCount() == listed + 1 && !strcmp(presetName(100), "Preset 0 B") &&
          !strcmp(presetName(1000), "Another"));
    CHECK(problems(true) == 0);
    printf(
        "  an update: ours from /FOLLY once each, the player's songs, sounds, kits, phrases and samples all there\n");
}

// ---- the card as strangers bring it (docs/STORAGE.md)

static uint8_t* sector(uint32_t lba) { return sd::image() + (size_t)lba * 512; }
static void le(uint8_t* p, uint32_t v, int n) {
    for (int i = 0; i < n; ++i) p[i] = (uint8_t)(v >> (8 * i));
}
static void partition(uint8_t type, uint32_t start, uint32_t size) {
    uint8_t* e = sector(0) + 446;
    e[4] = type;
    le(e + 8, start, 4);
    le(e + 12, size, 4);
    le(sector(0) + 510, 0xAA55, 2);
}
static uint32_t sum() { return core::crc32(sd::view(), (size_t)sd::sectors() * 512); }
// No byte of the card may change, and each time the reason is `why`.
static void refuses(const char* what, bool mounts, Toast why) {
    const uint32_t before = sum();
    CHECK(boot() == mounts);
    CHECK(board::card.news() == Toast::None);
    const bool said = board::card.problem() == why;
    if (mounts)
        while (board::card.checkSome()) {}
    CHECK(board::card.problem() == why);
    CHECK(board::card.news() == (said ? Toast::None : why) && board::card.news() == Toast::None);
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    CHECK(board::card.problem() == why);
    CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib));
    CHECK(!board::card.exportOpen("Export/X", "x.wav"));
    CHECK(sum() == before);
    if (!mounts) CHECK(board::card.news() == Toast::None);
    printf("  card: %s: \"%s\", nothing written\n", what, kToastText[(int)why]);
}

// Card::settleHome renames the old CATHODE folder at the first start; a card that will not take the new name goes on
// under the old.
static void testOldFolder() {
    static FATFS fs;
    FILINFO fi;
    const auto rename = [&](const char* from, const char* to) {
        CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
        CHECK(f_rename(from, to) == FR_OK);
        f_mount(nullptr, SDPath, 0);
    };
    const auto there = [&](const char* at) {
        CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
        const bool is = f_stat(at, &fi) == FR_OK;
        f_mount(nullptr, SDPath, 0);
        return is;
    };
    // not sweep(): its own first start would do the rename
    const auto startCuts = [&](const sd::Image& base, auto judge) {
        sd::restore(base);
        sd::faults = sd::Faults{};
        sd::resetCounts();
        CHECK(boot());
        const long sectors = sd::stats.sectorsWritten;
        long runs = 0;
        for (long cut = 0; cut <= sectors; ++cut) {
            if (cut >= 40 && cut <= sectors - 40 && cut % 41) continue;
            for (int kind = 0; kind < 3; ++kind, ++runs) {
                sd::restore(base);
                sd::Faults f;
                f.seed = (uint32_t)(cut * 3 + kind + 1);
                f.cutAfterSectors = cut;
                f.torn = kind == 1;
                f.lostOnCut = kind == 2 ? 1 : 0;
                sd::faults = f;
                boot();
                sd::faults = sd::Faults{};
                judge();
            }
        }
        return runs;
    };
    // `more` files in the root: the new name lands in another sector than the old
    const auto oldCard = [&](int more) {
        baseCard();
        CHECK(boot());
        project(1);
        CHECK(board::card.saveSlot(0, *pj, *lib));
        project(2);
        CHECK(board::card.saveSlot(0, *pj, *lib));
        CHECK(board::card.writeText(board::ownPath("LIGHT.TXT"), "SCREEN 4", 8));
        rename("MY FOLLY", "CATHODE");
        CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
        for (int i = 0; i < more; ++i) putFile(("PAD" + std::to_string(i) + ".TXT").c_str(), {1, 2, 3});
        f_mount(nullptr, SDPath, 0);
    };
    for (const int more : {0, 40}) {
        oldCard(more);
        sd::Image base = sd::copy();
        CHECK(boot());
        CHECK(loaded(0) == 2 && presetCount() == kCardPresets && !strncmp(board::ownPath(""), "MY FOLLY/", 9));
        CHECK(board::card.problem() == app::Toast::None);
        char text[16];
        CHECK(board::card.readIfPresent(board::ownPath("LIGHT.TXT"), text, sizeof text) && !strcmp(text, "SCREEN 4"));
        CHECK(problems(true) == 0 && there("MY FOLLY/PROJ1.DBP") && !there("CATHODE"));
        sd::resetCounts();
        CHECK(boot());
        CHECK(sd::stats.sectorsWritten == 0);
        long lost = 0, unclean = 0, refused = 0, both = 0;
        const long runs = startCuts(base, [&] {
            FatAudit cut(sd::view());
            both += !cut.problems.empty();   // two names on one folder
            if (!boot() || loaded(0) != 2 || presetCount() != kCardPresets) {
                ++lost;
                return;
            }
            if (problems(false)) ++unclean;
            project(4);
            if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 4) ++refused;
            if (there("CATHODE")) ++refused;
            if (problems(false)) ++unclean;
        });
        printf(
            "  the old folder, %d files beside it: %ld cuts, %ld left with both names, %ld lost, %ld unclean, %ld refused afterwards\n",
            more, runs, both, lost, unclean, refused);
        CHECK(lost == 0 && unclean == 0 && refused == 0);
        CHECK(more == 0 || both > 0);
    }
    // a file has the new name
    oldCard(0);
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    putFile("MY FOLLY", {1, 2, 3});
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    CHECK(loaded(0) == 2 && !strncmp(board::ownPath(""), "CATHODE/", 8));
    project(5);
    CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 5 && problems(true) == 0);
    // an older build made its folder again: its songs come over once
    oldCard(0);
    CHECK(boot());
    project(7);
    CHECK(board::card.saveSlot(3, *pj, *lib));
    rename("MY FOLLY", "ASIDE");
    CHECK(boot());
    project(8);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    rename("MY FOLLY", "CATHODE");
    rename("ASIDE", "MY FOLLY");
    sd::Image two = sd::copy();
    const auto songs = [&] {
        std::vector<int> all;
        SlotInfo info;
        for (int s = 0; s < kCardSlots; ++s)
            if (board::card.slotInfo(s, info)) all.push_back(loaded(s));
        return all;
    };
    CHECK(boot());
    CHECK(songs() == (std::vector<int>{2, 8, 7, 9}) && loaded(3) == 7 && loaded(4) == 9 && problems(true) == 0);
    CHECK(!there("CATHODE/PROJ1.DBP") && !there("CATHODE/PROJ5.DBP"));
    sd::resetCounts();
    CHECK(boot());
    CHECK(sd::stats.sectorsWritten == 0 && songs().size() == 4);
    long lost = 0, unclean = 0, twice = 0;
    const long runs = startCuts(two, [&] {
        if (!boot()) {
            ++lost;
            return;
        }
        const std::vector<int> all = songs();
        for (const int m : {2, 7, 8, 9}) lost += std::count(all.begin(), all.end(), m) == 0;
        twice += all.size() > 4;
        if (problems(false)) ++unclean;
    });
    printf("  two folders: %ld cuts, %ld songs lost, %ld times one twice, %ld unclean\n", runs, lost, twice, unclean);
    CHECK(lost == 0 && unclean == 0);
}

static void testStrangeCards() {
    constexpr uint32_t kSmall = 90000, kStart = 2048;
    pin(false);
    baseCard();
    refuses("none in the slot", false, Toast::NoCard);
    pin(true);
    CHECK(loopFor(200) == 1 && board::card.news() == Toast::None && board::card.problem() == Toast::None);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    for (int twice = 0; twice < 2; ++twice) {
        pin(false);
        loopFor(200);
        CHECK(board::card.news() == Toast::NoCard && board::card.news() == Toast::None);
        pin(true);
        CHECK(loopFor(200) == 1 && board::card.news() == Toast::None);
    }

    sd::open(kSmall);
    refuses("blank", false, Toast::CardFormat);

    sd::open(kSmall);   // how 64 GB and more are sold
    partition(0x07, kStart, kSmall - kStart);
    memcpy(sector(kStart),
           "\xEB\x76\x90"
           "EXFAT   ",
           11);
    le(sector(kStart) + 510, 0xAA55, 2);
    refuses("exFAT", false, Toast::CardFormat);

    sd::open(kSmall);
    partition(0x07, kStart, kSmall - kStart);
    memcpy(sector(kStart),
           "\xEB\x52\x90"
           "NTFS    ",
           11);
    le(sector(kStart) + 510, 0xAA55, 2);
    refuses("NTFS", false, Toast::CardFormat);

    sd::open(kSmall);
    sd::format(1);   // a good FAT32 volume behind a GUID partition table, which a Mac offers first
    partition(0xEE, 1, kSmall - 1);
    memcpy(sector(1), "EFI PART", 8);
    refuses("FAT32 with a GUID partition table", false, Toast::CardFormat);

    // FAT16, as a card of 2 GB comes
    sd::open(kSmall);
    partition(0x06, kStart, kSmall - kStart);
    uint8_t* b = sector(kStart);
    memcpy(b,
           "\xEB\x3C\x90"
           "MSDOS5.0",
           11);
    le(b + 11, 512, 2);
    b[13] = 4;
    le(b + 14, 1, 2);
    b[16] = 2;
    le(b + 17, 512, 2);
    b[21] = 0xF8;
    le(b + 22, 100, 2);
    le(b + 32, kSmall - kStart, 4);
    memcpy(b + 54, "FAT16   ", 8);
    le(b + 510, 0xAA55, 2);
    for (uint32_t f = 0; f < 2; ++f) le(sector(kStart + 1 + f * 100), 0xFFFFFFF8u, 4);
    refuses("FAT16", true, Toast::CardFormat);

    // half way in: tried for a few seconds before it is said
    baseCard();
    pin(false);
    CHECK(!boot() && board::card.news() == Toast::None);
    sd::faults.noAnswer = true;
    pin(true);
    loopFor(500);
    CHECK(board::card.news() == Toast::None);
    loopFor(6000);
    CHECK(board::card.news() == Toast::CardNoAnswer && board::card.news() == Toast::None);
    sd::faults.noAnswer = false;
    pin(false);
    loopFor(200);
    pin(true);
    CHECK(loopFor(200) == 1);
    CHECK(board::card.saveSlot(0, *pj, *lib) && problems(true) == 0);
}

static void setFat(uint32_t c, uint32_t v) {
    const uint32_t part = FatAudit::r32(sector(0) + 446 + 8);
    const uint8_t* b = sector(part);
    const uint32_t fat1 = part + FatAudit::r16(b + 14), size = FatAudit::r32(b + 36);
    for (uint32_t f = 0; f < 2; ++f) le(sector(fat1 + f * size) + (size_t)c * 4, v, 4);
}
static uint32_t clustersOf() {
    const uint8_t* b = sector(FatAudit::r32(sector(0) + 446 + 8));
    return (FatAudit::r32(b + 32) - FatAudit::r16(b + 14) - 2 * FatAudit::r32(b + 36)) / b[13] + 2;
}

// Every size a shop sells, as a computer formats it: empty, and with only the end free.
static void testCardSizes() {
    const struct {
        uint32_t gb, sectorsPerCluster;
    } kCards[] = {{4, 8}, {8, 8}, {16, 16}, {32, 32}, {64, 64}, {128, 64}, {256, 128}, {512, 128}};
    for (const auto& k : kCards) {
        for (const bool nearlyFull : {false, true}) {
            sd::openSparse(k.gb * (1000000000u / 512u));
            sd::format(k.sectorsPerCluster);
            const uint32_t n = clustersOf(), room = 400;
            if (nearlyFull)
                for (uint32_t c = 3; c < n - room; ++c) setFat(c, 0x0FFFFFFFu);
            CHECK(boot());
            board::card.checkSome(board::Card::kAllOfIt);
            CHECK(board::card.problem() == Toast::None);
            sd::resetCounts();
            project(7);
            CHECK(board::card.saveSlot(0, *pj, *lib));
            const long looked = sd::stats.sectorsRead;
            CHECK(looked < 2000);
            project(8);
            CHECK(board::card.saveSlot(0, *pj, *lib) && board::card.keepWork(*pj, WorkPlace{}, *lib));
            CHECK(boot() && loaded(0) == 8);
            CHECK(board::card.checkAgain() == nullptr);
            CHECK(problems(true) == 0);
            if (!nearlyFull) continue;
            // two files on one cluster, at the far end: the check's last pass has to see it
            FatAudit a(sd::view());
            uint32_t mine = 0, other = 0;
            for (const auto& o : a.owner) {
                if (o.second == "/MY FOLLY/PROJ1.DBP") mine = o.first;
                if (o.second == "/MY FOLLY/PROJ1.BAK") other = o.first;
            }
            CHECK(mine > n - room - 1 && other > n - room - 1);
            setFat(mine, other);
            CHECK(boot() && !board::card.saveSlot(1, *pj, *lib) && board::card.problem() == Toast::CardError);
            CHECK(!strcmp(board::card.writeProblem(), "FILES OVERLAP"));
            printf(
                "  card: %u GB FAT32, %u clusters: saves, also with only the end free (%ld sectors read by a first save), and damage there is seen\n",
                k.gb, n, looked);
        }
    }
    sd::open(0);
}

static void testFullCard() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    const uint32_t n = clustersOf();
    for (const uint32_t left : {0u, 3u}) {
        std::vector<uint32_t> filled;
        const uint32_t part = FatAudit::r32(sector(0) + 446 + 8);
        const uint8_t* fat = sector(part + FatAudit::r16(sector(part) + 14));
        uint32_t keep = left;
        for (uint32_t c = 2; c < n; ++c)
            if (FatAudit::r32(fat + (size_t)c * 4) == 0) {
                if (keep) --keep;
                else filled.push_back(c);
            }
        for (const uint32_t c : filled) setFat(c, 0x0FFFFFFFu);
        CHECK(boot());
        CHECK(board::card.problem() == Toast::None);
        project(2);
        CHECK(!board::card.saveSlot(1, *pj, *lib) && board::card.problem() == Toast::CardFull);
        CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib) && board::card.problem() == Toast::CardFull);
        CHECK(loaded(0) == 1 && problems(true) == 0);
        SlotInfo info;
        CHECK(!board::card.slotInfo(1, info));
        project(1);
        CHECK(board::card.deleteSlot(0));
        CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 1 && board::card.problem() == Toast::None);
        CHECK(problems(true) == 0);
        for (const uint32_t c : filled) setFat(c, 0);
        CHECK(boot() && board::card.deleteSlot(1) && board::card.saveSlot(0, *pj, *lib));
    }
    printf("  card: a full one says so, keeps every song, and saves again once a song is deleted\n");
}

static void testOtherPeoplesFiles() {
    const std::vector<uint8_t> theirs(3000, 0x5A);
    static FATFS fs;
    // another firmware's songs under our names
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (const char* p :
         {"MY FOLLY/PROJ1.DBP", "MY FOLLY/PROJ2.BAK", "MY FOLLY/WORK.DBP", "MY FOLLY/PROJ3.DBP", "MY FOLLY/PROJ3.BAK"})
        putFile(p, theirs);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    project(3);
    for (int s = 0; s < 3; ++s)
        CHECK(!board::card.saveSlot(s, *pj, *lib) && board::card.problem() == Toast::SlotNotOurs);
    CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib) && board::card.problem() == Toast::SlotNotOurs);
    CHECK(board::card.saveSlot(3, *pj, *lib) && loaded(3) == 3 && board::card.problem() == Toast::None);
    {
        FatAudit a(sd::view());
        for (const char* p : {"/MY FOLLY/PROJ1.DBP", "/MY FOLLY/PROJ2.BAK", "/MY FOLLY/WORK.DBP", "/MY FOLLY/PROJ3.DBP",
                              "/MY FOLLY/PROJ3.BAK"})
            CHECK(a.files[p] == theirs);
        CHECK(a.problems.empty() && !a.files.count("/MY FOLLY/PROJ1.BAK"));
    }
    sd::open(90000);
    sd::format(1);
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    putFile("MY FOLLY", theirs);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot() && !board::card.saveSlot(0, *pj, *lib) && board::card.problem() == Toast::FolderNameTaken);
    CHECK(FatAudit(sd::view()).files["/MY FOLLY"] == theirs);

    // what a Mac leaves: none is a kit, a phrase or a sample, or takes the place of one
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (const char* d : {".Spotlight-V100", ".fseventsd", ".Trashes", "System Volume Information", "MY FOLLY/KITS",
                          "PHRASES", "PHRASES/.hidden", "Sample/.hidden"})
        CHECK(f_mkdir(d) == FR_OK);
    const std::vector<uint8_t> kit = kitBytes("ZED", -200);
    for (int i = 0; i < cap::kKitBank; ++i) {
        char p[40];
        snprintf(p, sizeof p, "MY FOLLY/KITS/._K%02d.KIT", i);
        putFile(p, theirs);
        p[14] = '_';
        putFile(p, kit);
    }
    for (const char* p : {".DS_Store", "MY FOLLY/.DS_Store", "PHRASES/._A.MID", "PHRASES/.hidden/B.MID",
                          "Sample/._Kick", "Sample/.hidden/C.WAV", "Sample/Kick/._A long sample name.wav",
                          "Sample/Kick/.DS_Store", "MY FOLLY/PRESETS/._0100 Preset 0.PRS"})
        putFile(p, theirs);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    static Kit mem[cap::kKitBank];
    KitBank kits;
    kits.init(mem, cap::kKitBank);
    int skipped = -1;
    CHECK(readKits(kits, *lib, &skipped) == cap::kKitBank && skipped == 0);
    static Phrase phrases[cap::kPhraseBank];
    static PhraseChords chords[cap::kPhraseBank];
    PhraseBank bank;
    bank.init(phrases, cap::kPhraseBank, chords);
    skipped = -1;
    CHECK(loadPhrases(bank, *scratch, 0, 0, &skipped) == 0 && skipped == 0);
    static SampleLib found;
    CHECK(board::card.indexSamples(found) == 1);
    CHECK(presetCount() == kCardPresets);
    CHECK(board::card.saveSlot(0, *pj, *lib) && problems(true) == 0);
    printf("  card: other people's files stay as they are, and a Mac's hidden ones are nobody's kit\n");
}

static void testLockedAndSlow() {
    baseCard();
    hsd2.CSD[3] = 1u << 12;
    refuses("locked by the card itself", true, Toast::CardLocked);
    hsd2.CSD[3] = 0;
    // one write may take half a second (SD specification, SDXC): slow, not a fault
    baseCard();
    CHECK(boot());
    sd::faults.programmingPolls = 500;
    project(4);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 4 && board::card.problem() == Toast::None &&
          board::card.restarts() == 0);
    sd::faults = sd::Faults{};
    CHECK(problems(true) == 0);
    printf("  card: half a second busy after every write is only slow\n");
}

// The whole-card check, two reads a pass: whatever wants to write ends it first.
// More folders side by side than the check has room to remember: saved to all the same, and damage in one is seen.
static void testManyFolders() {
    baseCard();
    CHECK(boot());
    int made = 0;
    const auto upTo = [&](int n) {
        char p[24];
        for (; made < n; ++made) {
            snprintf(p, sizeof p, "Many/F%04d", made);
            CHECK(f_mkdir(p) == FR_OK);
        }
    };
    CHECK(f_mkdir("Many") == FR_OK);
    upTo(10);
    for (const char* deep : {"Many/F0003/A", "Many/F0003/A/B", "Many/F0003/A/B/C", "Many/F0003/Z", "Many/F0009/A"})
        CHECK(f_mkdir(deep) == FR_OK);
    putFile("Many/F0003/A/B/C/LAST.BIN", {1, 2, 3});
    const int all = 4096;
    for (const int n : {all - 520, all - 512, all, all + 1, all + 900}) {
        upTo(n);
        CHECK(boot());
        sd::resetCounts();
        project(n % 50);
        CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == n % 50 && board::card.problem() == Toast::None);
        FatAudit a(sd::view());
        CHECK(a.problems.empty());
        if (n >= all) printf("  card: %d folders side by side: saved\n", n);
    }
    // two files on one cluster, one of them in the deepest folder
    {
        FatAudit a(sd::view());
        uint32_t mine = 0, other = 0;
        for (const auto& o : a.owner) {
            if (o.second == "/Many/F0003/A/B/C/LAST.BIN") mine = o.first;
            if (o.second == "/MY FOLLY/PROJ2.DBP") other = o.first;
        }
        CHECK(mine && other);
        uint8_t* const img = sd::image();
        const uint32_t part = FatAudit::r32(img + 446 + 8);
        const uint8_t* const b = img + (size_t)part * 512;
        const uint32_t fat = part + (uint32_t)(b[14] | b[15] << 8);
        for (int i = 0; i < 4; ++i) img[(size_t)fat * 512 + mine * 4 + (size_t)i] = (uint8_t)(other >> (8 * i));
        CHECK(boot() && !board::card.saveSlot(1, *pj, *lib) && !strcmp(board::card.writeProblem(), "FILES OVERLAP"));
    }
}

static void testCheckInPieces() {
    SlotInfo info;
    const auto piece = [] { return board::card.checkSome(); };
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    const sd::Image base = sd::copy();
    CHECK(boot());
    sd::resetCounts();
    long most = 0;
    int pieces = 1;
    for (long was = 0; piece(); ++pieces) {
        most = std::max(most, sd::stats.sectorsRead - was);
        CHECK(pieces % 16 || board::card.slotInfo(0, info));
        was = sd::stats.sectorsRead;
    }
    CHECK(pieces > 10 && most <= 32 && sd::stats.sectorsWritten == 0 && !piece());
    CHECK(board::card.writeProblem() == nullptr);
    sd::resetCounts();
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 2);
    const long after = sd::stats.sectorsRead;

    for (int at = 0; at < pieces; at += 7) {
        sd::restore(base);
        CHECK(boot());
        for (int i = 0; i < at; ++i) piece();
        project(3);
        CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 3 && loaded(0) == 1 && !piece() &&
              problems(true) == 0);
    }

    sd::restore(base);
    CHECK(boot());
    for (int i = 0; i < pieces / 2; ++i) piece();
    pin(false);
    CHECK(loopFor(200) == 0 && !piece());
    pin(true);
    CHECK(loopFor(200) == 1);
    int again = 1;
    while (piece()) ++again;
    CHECK(again == pieces && board::card.writeProblem() == nullptr);
    project(4);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 4 && problems(true) == 0);

    // A song compared with its slot takes the check's memory: the check begins again, and finds nothing wrong.
    for (int at = 1; at < pieces; at += 7) {
        sd::restore(base);
        CHECK(boot());
        for (int i = 0; i < at; ++i) piece();
        project(1);
        CHECK(board::card.slotHas(0, *pj, *lib));
        while (piece()) {}
        CHECK(board::card.writeProblem() == nullptr);
    }

    // The MIDI export writes over the check's memory (app/Workroom.h): its file, opened before, has ended the check.
    for (int at = 1; at < pieces; at += 7) {
        sd::restore(base);
        CHECK(boot());
        for (int i = 0; i < at; ++i) piece();
        CHECK(board::card.exportOpen("Export/ROOM", "Song.mid") && !piece());
        memset(app::workroom(), 0x5A, app::kWorkroom);
        CHECK(board::card.exportWrite("MThd", 4) && board::card.exportClose(true) && !piece());
        CHECK(board::card.writeProblem() == nullptr && problems(true) == 0);
    }

    sd::restore(base);
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    memcpy(img + (size_t)(part + FatAudit::r16(img + (size_t)part * 512 + 14)) * 512 + 96,
           "\x98\x35\0\0\x98\x35\xff\x07", 8);
    CHECK(boot() && board::card.writeProblem() == nullptr);
    while (piece()) {}
    CHECK(board::card.writeProblem() != nullptr && !board::card.saveSlot(0, *pj, *lib));
    printf("  card: checked in %d pieces of %ld sectors at most; the first save then reads %ld\n", pieces, most, after);
}

// Written once the check is done, unasked, and no start after it opens a sound.
static void testIndexItself() {
    constexpr const char* kAt = "MY FOLLY/PRESETS/INDEX.PIX";
    FILINFO fi;
    const auto idle = [] {
        while (board::card.checkSome()) board::card.keepIndex();
        board::card.keepIndex();
    };
    baseCard();
    CHECK(boot() && opened.rebuilt);
    sd::resetCounts();
    board::card.keepIndex();
    CHECK(sd::stats.sectorsWritten == 0);   // the card is not known to be sound yet
    idle();
    CHECK(f_stat(kAt, &fi) == FR_OK && board::card.problem() == Toast::None && problems(true) == 0);
    sd::resetCounts();
    CHECK(boot() && !opened.rebuilt && opened.count == 40 && presetCount() == kCardPresets);
    idle();
    CHECK(sd::stats.sectorsWritten == 0);

    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    uint8_t body[kPresetSize];
    PresetRecord r = preset("One more", 1);
    r.id = 200;
    encodePresetFile(r, body);
    putFile("MY FOLLY/PRESETS/0200 One more.PRS", std::vector<uint8_t>(body, body + sizeof body));
    CHECK(boot() && opened.rebuilt);
    const sd::Image base = sd::copy();
    long unclean = 0, wrong = 0, slow = 0, quick = 0;
    const long runs = sweep(base, idle, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot() || opened.count != 41 || opened.ignored || loaded(4) != 9) ++wrong;
        ++(opened.rebuilt ? slow : quick);
        idle();
        if (!boot() || opened.rebuilt) ++wrong;
    });
    printf(
        "  power cuts, the index by itself: %ld cuts, %ld starts read the files again, %ld did not, %ld wrong, %ld unclean\n",
        runs, slow, quick, wrong, unclean);
    CHECK(slow > 0 && quick > 0 && wrong == 0 && unclean == 0);

    // one try, no message, and again when the card is put back
    sd::restore(base);
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    sd::faults.writeRejected = 1;
    board::card.keepIndex();
    sd::faults = sd::Faults{};
    sd::resetCounts();
    for (int i = 0; i < 50; ++i) idle();
    CHECK(sd::stats.sectorsWritten == 0 && board::card.news() == Toast::None && presetCount() == kCardPresets + 1);
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 3 && problems(true) == 0);
    sd::restore(base);
    CHECK(boot());
    pin(false);
    loopFor(200);
    presetsForget();
    idle();
    pin(true);
    CHECK(loopFor(200) == 1);
    presetsOpen(board::card.presets());
    idle();
    CHECK(boot() && !opened.rebuilt);

    // must not be written, little more room than a song, no sounds
    const auto untouched = [&] {
        CHECK(boot());
        sd::resetCounts();
        idle();
        CHECK(sd::stats.sectorsWritten == 0 && board::card.news() != Toast::CardFull);
    };
    sd::restore(base);
    hsd2.CSD[3] = 1u << 12;
    untouched();
    hsd2.CSD[3] = 0;
    sd::restore(base);
    CHECK(boot());
    uint32_t keep = 1000;
    for (uint32_t c = 2, n = clustersOf(); c < n; ++c) {
        const uint32_t part = FatAudit::r32(sector(0) + 446 + 8);
        if (FatAudit::r32(sector(part + FatAudit::r16(sector(part) + 14)) + (size_t)c * 4) != 0) continue;
        if (keep) --keep;
        else setFat(c, 0x0FFFFFFFu);
    }
    untouched();
    CHECK(board::card.keepWork(*pj, WorkPlace{kNoSlot, true}, *lib));
    sd::open(90000);
    sd::format(1);
    untouched();
}

// The card's time alone, without the CPU's: 0.06 ms a sector and 0.5 ms where a read does not go on from the last,
// fitted to a start on the board.
static void testFullStart() {
    namespace files = std::filesystem;
    sd::openSparse(62333952);   // 32 GB in clusters of 32 KB, as a computer makes them
    sd::format(64);
    sd::faults = sd::Faults{};
    CHECK(boot());
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    const files::path content = files::path(DBOY_ENGINE_PRESETS).parent_path();
    const auto put = [&](const std::string& at, const std::vector<uint8_t>& b) {
        for (size_t k = at.find('/'); k != std::string::npos; k = at.find('/', k + 1)) f_mkdir(at.substr(0, k).c_str());
        putFile(at.c_str(), b);
    };
    const auto bytes = [](const files::path& f) {
        std::ifstream in(f, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    };
    const auto putAll = [&](const files::path& from, const char* ext, const std::string& to) {
        int n = 0;
        for (const auto& e : files::directory_iterator(from))
            if (e.path().extension() == ext) {
                put(to + e.path().filename().string(), bytes(e.path()));
                ++n;
            }
        return n;
    };
    for (const char* d : {"presets", "presets2", "synthwave", "techno", "synthpop", "trance", "ebm", "downtempo",
                          "ambient", "voice", "prism", "engines"})
        putAll(content / d, ".PRS", "FOLLY/PRESETS/");
    putAll(content / "made/phrases", ".PHR", "FOLLY/PHRASES/");
    put("FOLLY/KITS/ALTS.TXT", bytes(DBOY_KIT_ALTS));
    const std::vector<uint8_t> kit = kitBytes("MINE", 1);
    for (int kits = putAll(content / "made/kits", ".KIT", "FOLLY/KITS/"); kits < cap::kKitBank; ++kits)
        put("MY FOLLY/KITS/MY KIT " + std::to_string(kits) + ".KIT", kit);
    int samples = 0;
    for (const auto& e : files::recursive_directory_iterator(content / "packs")) {
        const bool wav = e.path().extension() == ".wav";
        if (wav || e.path().filename() == "TAGS.TXT")
            put("FOLLY/SAMPLES/" + e.path().parent_path().filename().string() + "/" + e.path().filename().string(),
                wav ? std::vector<uint8_t>{1} : bytes(e.path()));
        samples += wav;
    }
    constexpr int kFolder = 80;
    for (int i = 0; samples < kCardSamples; ++samples, ++i) {
        char at[64];
        snprintf(at, sizeof at, "Sample/Folder %02d/Sample name %03d.wav", i / kFolder, i % kFolder);
        put(at, {1});
    }
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    makeDemo(*pj);
    CHECK(board::card.keepWork(*pj, WorkPlace{kDemoRow, false}, *lib));
    presetsWriteIndex();

    sd::powerCycle();
    disk.is_initialized[0] = 0;
    memset(&SDFatFS, 0, sizeof SDFatFS);
    new (&board::card) board::Card();
    const auto ms = [] {
        const double t = 0.06 * (double)sd::stats.sectorsRead + 0.5 * (double)sd::stats.jumps;
        sd::resetCounts();
        return t;
    };
    static Kit mem[cap::kKitBank];
    static KitBank bank;
    bank.init(mem, cap::kKitBank);
    static SampleLib all;
    ms();
    CHECK(board::card.mount());
    CHECK(board::card.indexSamples(all) == kCardSamples);
    const double list = ms();
    board::card.beginKits(bank);
    const double kitList = ms();
    presetsInit(presetMem, kPresetCap);
    CHECK(!presetsOpen(board::card.presets()).rebuilt);
    WorkPlace at{};
    int missing = 0;
    CHECK(board::card.loadWork(*pj, *scratch, all, at, missing) == board::Card::Work::Loaded);
    static Phrase phraseMem[cap::kPhraseBank];
    static PhraseChords chordMem[cap::kPhraseBank];
    static PhraseBank phrases;
    phrases.init(phraseMem, cap::kPhraseBank, chordMem);
    loadPhrases(phrases, *scratch, 0, 0);
    const double rest = ms();
    CHECK(bank.count() == 0);
    int passes = 1;
    double most = 0, kits = 0;
    for (bool more = true; more; ++passes) {
        more = board::card.readKit(bank, *scratch, all);
        const double t = ms();
        most = std::max(most, t);
        kits += t;
        CHECK(bank.count() == passes);
    }
    CHECK(bank.count() == cap::kKitBank && board::card.kitsSkipped() == 0);
    printf(
        "  a start on a full card (%d samples, %d kits, %d presets): %.0f ms of the card before the first sound (samples %.0f, the kits' names %.0f, the rest %.0f); after it the kits, %.0f ms, %.1f at most in a pass\n",
        all.count, bank.count(), presetCount(), list + kitList + rest, list, kitList, rest, kits, most);
    CHECK(list < 320 && kitList < 20 && rest < 80);   // 270, 9 and 40 when written
    CHECK(most < 10);

    board::card.beginKits(bank);
    CHECK(board::card.readKit(bank, *scratch, all) && bank.count() == 1);
    pin(false);
    loopFor(200);
    CHECK(board::card.readKit(bank, *scratch, all) && board::card.readKit(bank, *scratch, all) && bank.count() == 1);
    pin(true);
    CHECK(loopFor(200) == 1);
    while (board::card.readKit(bank, *scratch, all)) {}
    CHECK(bank.count() == cap::kKitBank && board::card.kitsSkipped() == 0);
}

// A song whose samples are not on the card keeps their paths, slices, loop points and locks through SAVE, a copy, the
// kept work and a kit; with the folder back it plays them.
// FILES: the card as it is, and a sample from outside /Sample in a song
static void testFiles() {
    baseCard();
    CHECK(boot());
    for (const char* d : {"MUSIC", "MUSIC/kicks", "MUSIC/Zither", "MUSIC/.Trash", "Sample/Mine"})
        CHECK(f_mkdir(d) == FR_OK);
    wav("MUSIC/kicks/Deep.wav", 1000, 5000);
    wav("MUSIC/kicks/deaf.WAV", 2000, 200000);
    wav("MUSIC/kicks/Third.wav", 3000, 700);
    wav("MUSIC/top.wav", 500, 700);
    wav("MUSIC/._top.wav", 500, 700);
    wav("Sample/Mine/Own.wav", 700, 700);
    f_mkdir("FOLLY");
    f_mkdir("FOLLY/SAMPLES");
    wav("Sample/Twin.wav", 600, 700);
    wav("FOLLY/SAMPLES/Twin.wav", 4000, 700);
    putFile("MUSIC/kicks/broken.wav", {1, 2, 3, 4});
    putFile("MUSIC/Notes.txt", {65, 66, 67});
    const std::string tags = "Deep.wav\tKICK\t-\t-\t-\t-\t-6.0\n";
    putFile("MUSIC/kicks/TAGS.TXT", {tags.begin(), tags.end()});
    const auto start = [] {
        CHECK(boot());
        new (lib) SampleLib;
        static std::vector<int16_t> built(kFactoryFrames);
        buildFactorySamples(*lib, built.data(), built.size());
        board::card.indexSamples(*lib);
    };
    start();
    alignas(8) static uint8_t room[1024];
    app::FileRows rows;
    const auto read = [&](const char* folder, size_t bytes = sizeof room) {
        rows.begin(room, bytes);
        std::string all;
        if (!board::card.openFolder(folder)) return std::string("shut");
        app::FilesRead r;
        while ((r = board::card.readFolder(rows)) == app::FilesRead::More) {}
        if (r == app::FilesRead::Failed) return std::string("failed");
        for (int i = 0; i < rows.count(); ++i)
            all += std::string(i ? " " : "") + "dwo"[(int)rows.kind(i)] + ":" + rows.name(i);
        return all;
    };
    CHECK(read("MUSIC") == "d:kicks d:Zither o:Notes.txt w:top.wav" && !rows.cut());
    CHECK(read("MUSIC/kicks") == "w:broken.wav w:deaf.WAV w:Deep.wav o:TAGS.TXT w:Third.wav");
    CHECK(read("MUSIC/Zither").empty() && read("MUSIC/none") == "shut");
    CHECK(read("MUSIC", 32) == "d:kicks d:Zither" && rows.cut());
    CHECK(read("").find("d:MUSIC") != std::string::npos);

    app::FileLook look;
    CHECK(board::card.fileLook("MUSIC/kicks/Deep.wav", look) && look.frames == 5000 && look.bits == 16 &&
          look.channels == 1);
    CHECK(board::card.fileLook("MUSIC/kicks/broken.wav", look) && !look.frames && look.bytes == 4);
    CHECK(!board::card.fileLook("MUSIC/kicks/none.wav", look));

    // looked at, not listed
    const int listed = lib->count;
    const auto hear = [&](int i) {
        board::Card::Load r;
        do r = board::card.auditionSome(*lib, i);
        while (r == board::Card::Load::More);
        return r == board::Card::Load::Ok ? (int)lib->items[i].data[10] : -1;
    };
    const int deep = lib->fileAt("MUSIC/kicks/Deep.wav", false);
    CHECK(hear(deep) == 1000 && lib->count == listed && lib->plays(deep) && !strcmp(lib->items[deep].name, "Deep"));
    const int16_t* const sounds = lib->items[deep].data;
    // two more before it is read: the newest is heard, and what still sounds is not written over
    const int deaf = lib->fileAt("MUSIC/kicks/deaf.WAV", false);
    CHECK(deaf != deep && board::card.auditionSome(*lib, deaf) == board::Card::Load::More);
    lib->fileAt("MUSIC/kicks/broken.wav", false);
    const int third = lib->fileAt("MUSIC/kicks/Third.wav", false);
    CHECK(third == deaf && hear(third) == 3000 && lib->items[third].length == 700 && sounds[10] == 1000);
    CHECK(hear(lib->fileAt("MUSIC/kicks/broken.wav", false)) == -1);
    CHECK(hear(lib->fileAt("MUSIC/kicks/deaf.WAV", false)) == 2000);
    CHECK(lib->fileAt("sample/mine/own.wav", false) == lib->find("Mine/Own.wav"));

    // the same name in both folders: each is its own file
    const int theirs = lib->fileAt("FOLLY/SAMPLES/Twin.wav", false), mine = lib->fileAt("Sample/Twin.wav", false);
    lib->hide("Sample/Twin.wav", true);
    CHECK(!lib->items[theirs].gone);
    CHECK(theirs != mine && hear(theirs) == 4000 && hear(mine) == 600);
    // on the card, and not in the list: no song lacks it, and a sound finds it
    wav("Sample/Mine/Late.wav", 800, 700);
    CHECK(lib->lacks("Mine/Late.wav") &&
          !lib->leftOut);   // a whole list is not asked about: each question reads a folder
    lib->leftOut = true;
    CHECK(!lib->lacks("Mine/Late.wav") && lib->lacks("Mine/None.wav") && lib->lacks("/MUSIC/none.wav"));
    setSampleLib(lib);
    const int late = listedSample("Mine/Late.wav"), top = listedSample("/MUSIC/top.wav");
    CHECK(late == listed && top == listed + 1 && hear(late) == 800 && hear(top) == 500 && lib->count == listed + 2);
    CHECK(listedSample("/MUSIC/top.wav") == top && listedSample("/MUSIC/none.wav") == -1 &&
          listedSample("*none.wav") == -1);
    setSampleLib(nullptr);
    CHECK(f_unlink("Sample/Mine/Late.wav") == FR_OK);
    start();

    // a folder half read, and the card is written to
    rows.begin(room, sizeof room);
    CHECK(board::card.bytesLeft() == -1 && board::card.openFolder("MUSIC/kicks"));
    makeDefaultProject(*pj);
    pj->sounds[1].engine = core::unit::Sampler;
    const int own = lib->fileAt("MUSIC/kicks/Deep.wav", true);
    CHECK(own == listed && lib->count == listed + 1 && lib->fileAt("MUSIC/kicks/Deep.wav", false) == own);
    CHECK(!lib->items[own].gone && board::card.ensureLoaded(*lib, own) == board::Card::Load::Ok);
    CHECK(lib->items[own].level == -12 && lib->items[own].role == (uint8_t)app::Role::Kick);
    pj->sounds[1].params[0] = (int16_t)own;
    CHECK(board::card.saveSlot(1, *pj, *lib));
    app::FilesRead rest;
    do rest = board::card.readFolder(rows);
    while (rest == app::FilesRead::More);
    CHECK(rest == app::FilesRead::Whole && rows.count() == 5);
    DWORD clusters = 0;
    FATFS* fat = nullptr;
    CHECK(f_getfree("", &clusters, &fat) == FR_OK && board::card.bytesLeft() == (int64_t)clusters * fat->csize * 512);

    int missing = -1;
    start();
    CHECK(board::card.songTells(1, false, *lib).missing == 0);
    CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 0);
    char key[64];
    lib->keyOf(pj->sounds[1].params[0], key, sizeof key);
    CHECK(!strcmp(key, "/MUSIC/kicks/Deep.wav"));
    CHECK(board::card.ensureLoaded(*lib, pj->sounds[1].params[0]) == board::Card::Load::Ok);
    // who names it: both saves of a song, one of them older; damage is said
    app::SongUse use;
    const auto users = [&](const char* of) {
        std::string all;
        for (int at = 0; board::card.songUse(at, of, "/none", use); ++at) {
            if (use.uses) all += std::to_string(use.song) + ":" + use.name + " ";
            if (use.unread) all += std::to_string(use.song) + "? ";
        }
        return all;
    };
    const std::string one = "1:" + std::string(pj->name) + " ";
    CHECK(users("/music/KICKS/deep.wav") == one && users("/MUSIC/top.wav").empty() && users("Deep.wav").empty());
    const int sample = pj->sounds[1].params[0];
    pj->sounds[1].params[0] = 0;
    CHECK(board::card.saveSlot(1, *pj, *lib));
    CHECK(users("/MUSIC/kicks/Deep.wav") == one);   // the save before
    pj->sounds[1].params[0] = (int16_t)sample;
    ++pj->bpm;
    CHECK(board::card.saveSlot(1, *pj, *lib));
    putFile("MY FOLLY/KEPT.DBP", {1, 2, 3});
    CHECK(users("/MUSIC/kicks/Deep.wav").find(one) == 0 && users("/MUSIC/top.wav").find("? ") != std::string::npos);
    CHECK(f_unlink("MY FOLLY/KEPT.DBP") == FR_OK);
    putFile("MY FOLLY/PROJ9.DBP", {'N', 'M', 'P', 'J', 99});   // a newer Folly's
    CHECK(users("/MUSIC/top.wav") == "8? ");
    CHECK(f_unlink("MY FOLLY/PROJ9.DBP") == FR_OK);
    // the kept work, which a start brings back
    CHECK(board::card.keepWork(*pj, WorkPlace{}, *lib));
    CHECK(users("/MUSIC/kicks/Deep.wav").size() > one.size() && users("/MUSIC/top.wav").empty());
    start();
    CHECK(users("/MUSIC/kicks/Deep.wav").size() > one.size());
    // deleted, but never before the card has been checked
    start();
    CHECK(board::card.dropFile("MUSIC/top.wav", false) == app::FilesRead::More);
    FILINFO there;
    CHECK(f_stat("MUSIC/top.wav", &there) == FR_OK);
    while (board::card.checkSome(2)) {}
    CHECK(board::card.dropFile("MUSIC/top.wav", false) == app::FilesRead::Whole);
    CHECK(f_stat("MUSIC/top.wav", &there) == FR_NO_FILE);
    FIL held;
    CHECK(f_open(&held, "MUSIC/kicks/Third.wav", FA_READ) == FR_OK);
    CHECK(board::card.dropFile("MUSIC/kicks/Third.wav", false) == app::FilesRead::More);
    CHECK(board::card.dropFile("MUSIC/kicks/Third.wav", true) == app::FilesRead::Failed);
    f_close(&held);
    CHECK(board::card.dropFile("MUSIC/kicks/Third.wav", true) == app::FilesRead::Whole);
    CHECK(board::card.dropFile("MUSIC/kicks/Deep.wav", true) == app::FilesRead::Whole);
    start();
    CHECK(board::card.songTells(1, false, *lib).missing == 1);
    CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 1);
    lib->keyOf(pj->sounds[1].params[0], key, sizeof key);
    CHECK(!strcmp(key, "/MUSIC/kicks/Deep.wav"));
}

// A file moved: copied, read back, and only then the old one goes. What needs the card meanwhile comes first.
static void testMoveFile() {
    baseCard();
    CHECK(boot());
    for (const char* d : {"MUSIC", "MUSIC/kicks", "Sample/Mine"}) CHECK(f_mkdir(d) == FR_OK);
    wav("MUSIC/kicks/Deep.wav", 1000, 5000);
    wav("MUSIC/kicks/Deeper.wav", 1000, 700);
    wav("MUSIC/top.wav", 500, 9000);
    wav("Sample/Mine/Own.wav", 700, 700);
    const std::string tags = "# Deeper.wav\nNone.wav\tKICK\ndeep.WAV\tKICK\t-\t-\t-\t-\t-6.0\n";
    putFile("MUSIC/kicks/TAGS.TXT", {tags.begin(), tags.end()});
    CHECK(boot());
    int done = 0;
    const auto copy = [&](const char* from, const char* to) {
        app::FilesRead r;
        do {
            board::card.checkSome(50);
            r = board::card.copySome(from, to, done);
        } while (r == app::FilesRead::More);
        return r;
    };
    const auto there = [](const char* path) { return f_stat(path, nullptr) == FR_OK; };
    const auto same = [](const char* a, const char* b) {
        const auto all = [](const char* path) {
            std::vector<uint8_t> v;
            static FIL f;
            CHECK(f_open(&f, path, FA_READ) == FR_OK);
            v.resize((size_t)f_size(&f));
            UINT got = 0;
            CHECK(f_read(&f, v.data(), (UINT)v.size(), &got) == FR_OK && got == v.size());
            f_close(&f);
            return v;
        };
        return all(a) == all(b);
    };
    using app::FilesRead;
    const char *top = "MUSIC/top.wav", *moved = "Sample/Mine/Moved.wav";
    CHECK(board::card.copySome(top, moved, done) == FilesRead::More && !there(moved));   // the check comes first
    while (board::card.checkSome(2)) {}
    CHECK(copy(top, moved) == FilesRead::Whole && same(top, moved));
    CHECK(copy(top, moved) == FilesRead::Failed && board::card.problem() == app::Toast::FileNameTaken);
    CHECK(copy(top, "sample/MINE/own.WAV") == FilesRead::Failed && there("Sample/Mine/Own.wav"));
    CHECK(copy("MUSIC/kicks/Deep.wav", "MUSIC/Deep.wav") == FilesRead::Failed &&
          board::card.problem() == app::Toast::TagsNameIt && !there("MUSIC/Deep.wav"));
    CHECK(copy("MUSIC/kicks/Deeper.wav", "MUSIC/Deeper.wav") == FilesRead::Whole);
    putFile("MUSIC/x.wav", {});   // what a copy cut off leaves
    CHECK(copy(top, "MUSIC/x.wav") == FilesRead::Whole && same(top, "MUSIC/x.wav") && f_unlink("MUSIC/x.wav") == FR_OK);
    CHECK(copy("MUSIC/none.wav", "MUSIC/x.wav") == FilesRead::Failed && !there("MUSIC/x.wav"));
    CHECK(copy(top, "MUSIC/no folder/x.wav") == FilesRead::Failed);
    CHECK(f_unlink(moved) == FR_OK);

    // let go of half way: what was written goes
    CHECK(board::card.copySome(top, moved, done) == FilesRead::More && there(moved));
    CHECK(board::card.copySome(nullptr, moved, done) == FilesRead::Failed && !there(moved));
    // an export takes its place: it begins anew after that
    CHECK(board::card.copySome(top, moved, done) == FilesRead::More);
    CHECK(board::card.exportOpen("MY SONG", "Song.wav"));
    CHECK(board::card.copySome(top, moved, done) == FilesRead::More && !there(moved));
    CHECK(!board::card.exportClose(false));
    CHECK(copy(top, moved) == FilesRead::Whole && same(top, moved) && done > 50);
    CHECK(problems(true) == 0);

    CHECK(f_unlink(moved) == FR_OK);
    const sd::Image base = sd::copy();
    long both = 0, alone = 0, fresh = 0, bad = 0, unclean = 0, stuck = 0;
    const long runs = sweep(
        base,
        [&] {
            if (copy(top, moved) == FilesRead::Whole) board::card.dropFile(top, true);
        },
        [&](long, int kind) {
            if (problems(false) && kind != 1) ++unclean;
            CHECK(boot());
            const bool was = there(top), is = there(moved);
            ++(was ? is ? both : alone : fresh);
            wav("MUSIC/again.wav", 500, 9000);
            if (was ? !same(top, "MUSIC/again.wav") : !is || !same(moved, "MUSIC/again.wav")) ++bad;
            FILINFO fi;
            if (was && is && f_stat(moved, &fi) == FR_OK && !fi.fsize) stuck += copy(top, moved) != FilesRead::Whole;
        });
    printf("  power cuts, a file moved: %ld cuts, %ld the old one, %ld both, %ld the new one, %ld lost, %ld unclean\n",
           runs, alone, both, fresh, bad, unclean);
    CHECK(bad == 0 && unclean == 0 && stuck == 0 && alone && both && fresh);
}

// A song packed beside its samples, by the steps app/SongPack.cpp takes, and opened by its path
static void testPackSong() {
    baseCard();
    CHECK(boot());
    for (const char* d : {"MUSIC", "Sample/Mine", "FOLLY", "FOLLY/SAMPLES", "FOLLY/SAMPLES/PAPER TRAM"}) f_mkdir(d);
    wav("MUSIC/Kick.wav", 900, 5000);
    wav("Sample/Mine/kick.wav", 700, 700);
    CHECK(boot());
    new (lib) SampleLib;
    static std::vector<int16_t> built(kFactoryFrames);
    buildFactorySamples(*lib, built.data(), built.size());
    board::card.indexSamples(*lib);
    while (board::card.checkSome(50)) {}
    makeDefaultProject(*pj);
    strcpy(pj->name, "PAPER TRAM");
    const int two[2] = {lib->fileAt("MUSIC/Kick.wav", true), lib->fileAt("Sample/Mine/kick.wav", true)};
    for (int l = 0; l < 2; ++l) {
        CHECK(two[l] >= 0);
        pj->sounds[l].engine = core::unit::Sampler;
        pj->sounds[l].params[0] = (int16_t)two[l];
        lib->items[two[l]].packed = 1;
    }
    const auto there = [](const char* path) { return f_stat(path, nullptr) == FR_OK; };
    const auto pack = [&](app::Str<48>& folder) {
        lib->leftOut = true;
        while (board::card.checkSome(50)) {}
        if (!board::card.newFolder(folder)) return false;
        for (const int i : two) {
            app::Str<80> to;
            to.add(folder.c_str()).ch('/');
            lib->packedName(i, to);
            int done;
            app::FilesRead r;
            do r = board::card.copySome(i == two[0] ? "MUSIC/Kick.wav" : "Sample/Mine/kick.wav", to.c_str(), done);
            while (r == app::FilesRead::More);
            if (r != app::FilesRead::Whole) return false;
        }
        lib->packs = folder.c_str() + 7;
        const bool ok =
            board::card.writeSong((std::string(folder.c_str()) + "/" + lib->packs + ".DBP").c_str(), *pj, *lib);
        lib->packs = nullptr;
        return ok;
    };
    const sd::Image base = sd::copy();
    app::Str<48> at("Sample/PAPER TRAM");
    // FOLLY/SAMPLES has a folder of that name: a sample there would be taken for the packed one
    CHECK(pack(at) && !strcmp(at.c_str(), "Sample/PAPER TRAM 2"));
    app::Str<48> next("Sample/PAPER TRAM");
    CHECK(board::card.newFolder(next) && !strcmp(next.c_str(), "Sample/PAPER TRAM 3"));
    board::card.dropFolder(next.c_str());
    board::card.dropFolder(at.c_str());
    CHECK(!there(next.c_str()) && there(at.c_str()));   // only an empty one goes
    CHECK(problems(true) == 0);

    static Project in;
    int missing = -1;
    const auto opens = [&](const char* path) {
        if (board::card.openSong(path) == app::SongFile::None) return app::SongRead::Failed;
        app::SongRead r = board::card.readSong(app::kFileRow, app::Which::Saved, in, *lib, missing, true);
        while (r == app::SongRead::More)
            r = board::card.readSong(app::kFileRow, app::Which::Saved, in, *lib, missing, false);
        return r;
    };
    const char* const song = "Sample/PAPER TRAM 2/PAPER TRAM 2.DBP";
    const auto plays = [&](int lane) {
        char key[app::kSamplePathMax];
        lib->keyOf(in.sounds[lane].params[0], key, sizeof key);
        return std::string(key);
    };
    CHECK(opens(song) == app::SongRead::Whole && missing == 0 && !board::card.loadFellBack());
    CHECK(plays(0) == "PAPER TRAM 2/Kick #2.wav" && plays(1) == "PAPER TRAM 2/kick.wav");
    CHECK(board::card.openSong(song) == app::SongFile::Same);
    CHECK(opens("MUSIC/Kick.wav") == app::SongRead::Failed && opens("none/x.DBP") == app::SongRead::Failed);
    CHECK(board::card.openSong(song) == app::SongFile::Same);   // one that can't be opened leaves the last one
    const std::string deep = "Sample/" + std::string(400, 'x') + "/a.DBP";
    CHECK(board::card.openSong(deep.c_str()) == app::SongFile::None);
    CHECK(board::card.openSong(song) == app::SongFile::Same);
    // a sample beside its packed song is that song's
    const auto uses = [&](const char* path) {
        char key[app::kSamplePathMax];
        app::SampleLib::keyOfFile(path, key);
        std::string by;
        app::SongUse u;
        for (int n = 0; board::card.songUse(n, key, ("/" + std::string(path)).c_str(), u); ++n) {
            if (u.uses) by += u.name;
            CHECK(!u.unread);
        }
        return by;
    };
    CHECK(uses("Sample/PAPER TRAM 2/kick.wav") == "PAPER TRAM" && uses("Sample/PAPER TRAM 2/other.wav").empty());
    CHECK(uses("Sample/Mine/kick.wav").empty() && uses("top.wav").empty());
    // a slot's own file opens too, and a byte turned is refused
    CHECK(board::card.saveSlot(3, *pj, *lib));
    std::vector<uint8_t> bytes = fileBytes(song);
    bytes[bytes.size() / 2] ^= 4;
    putFile("MUSIC/bad.DBP", bytes);
    CHECK(opens("MUSIC/bad.DBP") != app::SongRead::Whole);
    // on a card that has the folder from the start
    CHECK(boot());
    new (lib) SampleLib;
    buildFactorySamples(*lib, built.data(), built.size());
    board::card.indexSamples(*lib);
    CHECK(opens(song) == app::SongRead::Whole && missing == 0 && plays(1) == "PAPER TRAM 2/kick.wav");

    long none = 0, whole = 0, bad = 0, unclean = 0;
    for (const int i : two) lib->items[i].packed = 0;
    const long runs = sweep(
        base,
        [&] {
            new (lib) SampleLib;
            buildFactorySamples(*lib, built.data(), built.size());
            board::card.indexSamples(*lib);
            for (int l = 0; l < 2; ++l)
                lib->items[lib->fileAt(l ? "Sample/Mine/kick.wav" : "MUSIC/Kick.wav", true)].packed = 1;
            app::Str<48> folder("Sample/PAPER TRAM");
            pack(folder);
        },
        [&](long, int kind) {
            if (problems(false) && kind != 1) ++unclean;
            CHECK(boot());
            if (!there("MUSIC/Kick.wav") || !there("Sample/Mine/kick.wav")) ++bad;
            const app::SongRead r = opens(song);
            ++(r == app::SongRead::Whole ? whole : none);
        });
    printf("  power cuts, a song packed: %ld cuts, %ld no song, %ld the whole one, %ld lost, %ld unclean\n", runs, none,
           whole, bad, unclean);
    CHECK(bad == 0 && unclean == 0 && none);
}

// A pack put on a card by hand, in a folder of any name anywhere: its song plays what lies beside it, not a card's own
// files of the same names, and one that isn't beside it is looked for in Sample as ever.
static void testPackElsewhere() {
    static Project in;
    static std::vector<int16_t> built(kFactoryFrames);
    const auto starts = [&] {
        CHECK(boot());
        new (lib) SampleLib;
        buildFactorySamples(*lib, built.data(), built.size());
        board::card.indexSamples(*lib);
    };
    baseCard();
    CHECK(boot());
    // on the card it comes from
    f_mkdir("Sample/PAPER TRAM");
    wav("Sample/PAPER TRAM/kick.wav", 1100, 3000);
    wav("Sample/PAPER TRAM/hat #2.wav", 1200, 3000);
    wav("Sample/PAPER TRAM/gone.wav", 1300, 3000);
    f_mkdir("Sample/Mine");
    wav("Sample/Mine/bell.wav", 1400, 3000);
    starts();
    makeDefaultProject(*pj);
    strcpy(pj->name, "PAPER TRAM");
    const char* const keys[] = {"PAPER TRAM/kick.wav", "PAPER TRAM/hat #2.wav", "PAPER TRAM/gone.wav", "Mine/bell.wav"};
    for (int l = 0; l < 4; ++l) {
        pj->sounds[l].engine = core::unit::Sampler;
        pj->sounds[l].params[0] = (int16_t)lib->find(keys[l]);
        CHECK(pj->sounds[l].params[0] >= 0);
    }
    CHECK(board::card.writeSong("Sample/PAPER TRAM/PAPER TRAM.DBP", *pj, *lib));
    const std::vector<uint8_t> song = fileBytes("Sample/PAPER TRAM/PAPER TRAM.DBP");
    const std::vector<uint8_t> kick = fileBytes("Sample/PAPER TRAM/kick.wav"),
                               hat = fileBytes("Sample/PAPER TRAM/hat #2.wav");

    int missing = -1;
    const auto opens = [&](const std::string& path) {
        missing = -1;
        if (board::card.openSong(path.c_str()) == app::SongFile::None) return false;
        app::SongRead r = board::card.readSong(app::kFileRow, app::Which::Saved, in, *lib, missing, true);
        while (r == app::SongRead::More)
            r = board::card.readSong(app::kFileRow, app::Which::Saved, in, *lib, missing, false);
        return r == app::SongRead::Whole;
    };
    // what a lane plays, 0: nothing
    const auto heard = [&](int lane) {
        const int i = in.sounds[lane].params[0];
        if (i < 0 || lib->items[i].gone || board::card.ensureLoaded(*lib, i) != board::Card::Load::Ok) return 0;
        return (int)lib->items[i].data[10];
    };
    const auto puts = [&](const std::string& folder) {   // the folder without gone.wav
        std::string path;
        for (size_t at = 0; at != std::string::npos;) {
            at = folder.find('/', at + 1);
            f_mkdir(folder.substr(0, at).c_str());
        }
        putFile((folder + "/kick.wav").c_str(), kick);
        putFile((folder + "/hat #2.wav").c_str(), hat);
        putFile((folder + "/PAPER TRAM.DBP").c_str(), song);
    };
    const std::string place[] = {"Sample/PAPER TRAM 2", "Sample/From a friend/PAPER TRAM",
                                 "PAPER TRAM",          "MUSIC/new/Tram",
                                 "FOLLY/SAMPLES/Tram",  "Sample/PAPER TRAM"};
    for (const std::string& folder : place)
        for (const bool taken : {true, false}) {
            baseCard();
            CHECK(boot());
            if (taken && folder != "Sample/PAPER TRAM") {   // this card has one of that name
                f_mkdir("Sample/PAPER TRAM");
                for (const char* file : {"kick.wav", "hat #2.wav", "gone.wav"})
                    wav((std::string("Sample/PAPER TRAM/") + file).c_str(), 2000, 3000);
            }
            if (taken) {
                f_mkdir("Sample/Mine");
                wav("Sample/Mine/bell.wav", 2100, 3000);
            }
            puts(folder);
            starts();
            const bool others = taken && folder != "Sample/PAPER TRAM";
            const std::string where =
                folder + (taken ? ", on a card with files of those names" : ", on a card without");
            CHECK(opens(folder + "/PAPER TRAM.DBP"), "%s", where.c_str());
            const int plays[] = {heard(0), heard(1), heard(2), heard(3)};
            CHECK(plays[0] == 1100 && plays[1] == 1200 && plays[2] == (others ? 2000 : 0) &&
                      plays[3] == (taken ? 2100 : 0) && missing == !others + !taken,
                  "%s: %d %d %d %d, %d missing", where.c_str(), plays[0], plays[1], plays[2], plays[3], missing);
            // so FILES says that the song beside it uses it
            app::SongUse u;
            const auto uses = [&](const std::string& path) {
                char key[app::kSamplePathMax];
                app::SampleLib::keyOfFile(path.c_str(), key);
                bool by = false;
                for (int n = 0; board::card.songUse(n, key, ("/" + path).c_str(), u); ++n) by |= u.uses;
                return by;
            };
            CHECK(uses(folder + "/kick.wav") && uses(folder + "/hat #2.wav") && !uses(folder + "/other.wav"));
            // saved to a slot, it names them where they are
            CHECK(board::card.saveSlot(2, in, *lib));
            starts();
            CHECK(board::card.loadSlot(2, in, *scratch, *lib, missing) && heard(0) == 1100 && heard(1) == 1200);
        }

    // cut short or a byte turned: refused, or the song as it was
    baseCard();
    CHECK(boot());
    puts("MUSIC/new");
    starts();
    int refused = 0, whole = 0;
    for (size_t at = 0; at < song.size(); at += at < 600 ? 7 : song.size() / 150) {
        std::vector<uint8_t> bad = song;
        for (const bool shorter : {false, true}) {
            if (shorter) bad.resize(at);
            else bad[at] ^= 0x55;
            putFile("MUSIC/new/PAPER TRAM.DBP", bad);
            const bool is = opens("MUSIC/new/PAPER TRAM.DBP");
            ++(is ? whole : refused);
            if (is) CHECK(heard(0) == 1100 && heard(1) == 1200);
        }
    }
    printf("  a pack's song damaged: %d refused, %d whole\n", refused, whole);
    CHECK(refused > 300 && whole < 10);

    // the longest paths: the song's own is taken up to 255 letters, and each sample's as long as it has room
    for (const int length : {250, 251, 252, 253, 254, 255, 256}) {
        baseCard();
        CHECK(boot());
        const int folder = length - (int)strlen("/PAPER TRAM.DBP");
        const std::string at = "MUSIC/" + std::string((size_t)folder - 6, 'f');
        puts(at);
        starts();
        const bool is = opens(at + "/PAPER TRAM.DBP");
        CHECK(is == (length <= 255));
        if (is) CHECK(heard(0) == 1100 && heard(1) == 1200);
    }
    // more of them than the list has room for: silent, and never another's of that name
    baseCard();
    CHECK(boot());
    f_mkdir("Sample/PAPER TRAM");
    wav("Sample/PAPER TRAM/kick.wav", 2000, 3000);
    puts("MUSIC/new");
    starts();
    while (lib->addMissing(("no/" + std::to_string(lib->count) + ".wav").c_str()) >= 0) {}
    CHECK(opens("MUSIC/new/PAPER TRAM.DBP") && heard(0) != 2000);
}

static void testMissingSamples() {
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Mine") == FR_OK);
    wav("Sample/Mine/Break.wav", 1000, 5000);
    wav("Sample/Mine/Loop.wav", 2000, 6000);
    wav("Sample/Mine/Lock.wav", 3000, 700);
    const std::string tags = "Break.wav\t-\t69\t-\t-\t-\t-6.0\n";
    putFile("Sample/Mine/TAGS.TXT", {tags.begin(), tags.end()});
    const auto start = [] {
        CHECK(boot());
        new (lib) SampleLib;
        static std::vector<int16_t> built(kFactoryFrames);
        buildFactorySamples(*lib, built.data(), built.size());
        board::card.indexSamples(*lib);
    };
    const auto nameOf = [](int i) {
        char key[64];
        lib->keyOf(i, key, sizeof key);
        return std::string(key);
    };
    const char *const kBreak = "Mine/Break.wav", *const kLoop = "Mine/Loop.wav", *const kLock = "Mine/Lock.wav";
    const auto whole = [&](const Project& p, const char* where) {
        const SliceMap& m = p.slices[2];
        const LoopFit& f = p.loops[3];
        const bool good = nameOf(p.sounds[1].params[0]) == kBreak && nameOf(p.sounds[4].params[0]) == kLoop &&
            p.grounds[0].nLocks == 1 && nameOf(p.grounds[0].locks[0].value) == kLock &&
            m.sample == p.sounds[1].params[0] && m.count == 2 && m.s[1].start == 2500 && m.s[1].pitch == 3 &&
            f.sample == p.sounds[4].params[0] && f.start == 100 && f.end == 5000;
        if (!good) printf("  missing samples: %s lost something\n", where);
        return good;
    };
    start();
    makeDefaultProject(*pj);
    for (Ground& g : pj->grounds) g.nLocks = 0;
    for (int l : {1, 4}) pj->sounds[l].engine = core::unit::Sampler;
    pj->sounds[1].params[0] = (int16_t)lib->find(kBreak);
    pj->sounds[4].params[0] = (int16_t)lib->find(kLoop);
    CHECK(app::setLock(pj->grounds[0], (uint16_t)(1 * cap::kMaxSteps + 5), 0, (int16_t)lib->find(kLock)));
    SliceMap& m = pj->slices[2];
    m.sample = pj->sounds[1].params[0];
    m.frames = 5000;
    m.count = 2;
    m.s[0] = {0, 0, 127, 0};
    m.s[1] = {2500, 3, 90, 0};
    LoopFit& f = pj->loops[3];
    f.sample = pj->sounds[4].params[0];
    f.frames = 6000;
    f.start = 100;
    f.end = 5000;
    f.wantE = 127;
    CHECK(whole(*pj, "the song as made"));
    CHECK(board::card.saveSlot(1, *pj, *lib));
    int missing = -1;
    CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 0 && whole(*pj, "a plain load"));

    CHECK(f_rename("Sample/Mine", "Sample/Elsewhere") == FR_OK);
    for (int round = 0; round < 2; ++round) {   // the second: what was saved without the folder, loaded without it
        start();
        const int listed = lib->count;
        CHECK(board::card.songTells(1, false, *lib).missing == 3 && lib->count == listed);
        CHECK(board::card.songTells(1, true, *lib).missing == 0 && board::card.songTells(9, false, *lib).missing == 0);
        CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 3 && lib->count == listed + 3);
        CHECK(whole(*pj, "a load without the folder"));
        const int gone = pj->sounds[1].params[0];
        CHECK(!strcmp(lib->cats[lib->items[gone].cat], "MINE") && !strcmp(lib->items[gone].name, "Break"));
        CHECK(board::card.ensureLoaded(*lib, gone) == board::Card::Load::Bad && !lib->items[gone].data);
        CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 3 && lib->count == listed + 3);
        CHECK(board::card.songTells(1, false, *lib).missing == 3);
        ++pj->bpm;
        CHECK(board::card.saveSlot(1, *pj, *lib));
        CHECK(board::card.loadSlot(1, *scratch, *scratch, *lib, missing) && board::card.saveSlot(2, *scratch, *lib));
        CHECK(board::card.keepWork(*pj, WorkPlace{1, true}, *lib));
        static Kit kit;
        kitOf(*pj, "MISSING", kit);
        CHECK(board::card.saveKit(kit, *lib));
    }
    start();
    // one picked by hand takes the place of the missing one
    CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 3);
    pj->sounds[4].params[0] = (int16_t)lib->find("Elsewhere/Loop.wav");
    pj->loops[3].sample = -1;
    CHECK(board::card.saveSlot(4, *pj, *lib));
    start();
    CHECK(board::card.loadSlot(4, *pj, *scratch, *lib, missing) && missing == 2 &&
          nameOf(pj->sounds[4].params[0]) == "Elsewhere/Loop.wav");

    // the folder comes back while Folly is on, among its own samples or the shipped ones
    for (const char* const back : {"Sample/Mine", "FOLLY/SAMPLES/Mine"}) {
        CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing));
        const int gone = pj->sounds[1].params[0];
        lib->items[gone].bad = 0;   // main.cpp's cardStartedAgain
        for (const char* d : {"FOLLY", "FOLLY/SAMPLES"}) f_mkdir(d);
        CHECK(f_rename("Sample/Elsewhere", back) == FR_OK);
        const int had = lib->count;
        board::card.indexNew(*lib);
        CHECK(lib->count == had);
        CHECK(board::card.ensureLoaded(*lib, gone) == board::Card::Load::Ok && lib->items[gone].data[0] == 1000);
        CHECK(lib->items[gone].root == 69 && lib->items[gone].level == -12);
        lib->items[gone].root = 0;
        board::card.indexNew(*lib);
        CHECK(lib->items[gone].root == 0);   // the tags are read once, not at every return of the card
        CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 2);
        CHECK(f_rename(back, "Sample/Elsewhere") == FR_OK);
        start();
    }
    CHECK(f_rename("Sample/Elsewhere", "Sample/Mine") == FR_OK);
    start();
    for (int slot : {1, 2})
        CHECK(board::card.loadSlot(slot, *pj, *scratch, *lib, missing) && missing == 0 &&
              whole(*pj, slot == 1 ? "SAVE" : "a copy"));
    WorkPlace at{};
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded && missing == 0 &&
          whole(*pj, "the kept work"));
    static Kit mem[cap::kKitBank];
    static KitBank bank;
    bank.init(mem, cap::kKitBank);
    CHECK(readKits(bank, *lib) > 0);
    const int k = bank.find("MISSING");
    CHECK(k >= 0 && nameOf(bank.at(k).sounds[1].params[0]) == kBreak);

    // a take never gets the number of one a song misses
    CHECK(f_mkdir("Sample/REC") == FR_OK);
    wav("Sample/REC/PAPER TAKE 1.wav", 1000, 5000);
    start();
    pj->sounds[1].params[0] = (int16_t)lib->find("REC/PAPER TAKE 1.wav");
    CHECK(board::card.saveSlot(1, *pj, *lib));
    CHECK(f_rename("Sample/REC/PAPER TAKE 1.wav", "Sample/Old take.wav") == FR_OK);
    start();
    CHECK(board::card.loadSlot(1, *pj, *scratch, *lib, missing) && missing == 1);
    CHECK(board::card.ensureLoaded(*lib, pj->sounds[1].params[0]) == board::Card::Load::Bad);
    size_t room = 0;
    int16_t* const to = board::card.lendPool(room);
    for (int i = 0; i < 4000; ++i) to[i] = 7777;
    board::card.endLend();
    pj->sounds[4].params[0] = (int16_t)board::card.keepRecording(*lib, 4000, 44100, "PAPER TRAM");
    CHECK(board::card.keepLateTakes(*lib) == 0);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    CHECK(board::card.loadSlot(2, *pj, *scratch, *lib, missing) && missing == 1);
    const int take = pj->sounds[4].params[0];
    CHECK(nameOf(take) == "REC/PAPER TAKE 2.wav" && board::card.ensureLoaded(*lib, take) == board::Card::Load::Ok &&
          lib->items[take].data[0] == 7777);
    CHECK(nameOf(pj->sounds[1].params[0]) == "REC/PAPER TAKE 1.wav");

    // looking at a damaged song again and again leaves nothing behind
    CHECK(board::card.saveSlot(5, *pj, *lib));
    start();
    CHECK(board::card.loadSlot(5, *pj, *scratch, *lib, missing) && missing == 1);
    start();
    std::vector<uint8_t> song = fileBytes("MY FOLLY/PROJ6.DBP");
    song[song.size() / 2] ^= 0x20;
    putFile("MY FOLLY/PROJ6.DBP", song);
    const int listed = lib->count;
    const char* const top = lib->pathRoom(0);
    CHECK(!board::card.loadSlot(5, *pj, *scratch, *lib, missing));
    CHECK(lib->count == listed && lib->pathRoom(0) == top);
    printf("  missing samples: kept by SAVE, a copy, the kept work and a kit; heard again with the folder back\n");
}

// A song that will land on a bar line is read a part a pass, with the card in use between.
static void testSongInParts() {
    static Project got, first, second, third;
    baseCard(8);
    CHECK(boot());
    int missing = 0, none4 = 0;
    makeDemo(*pj);
    pj->bpm = 61;
    CHECK(board::card.saveSlot(3, *pj, *lib) && board::card.loadSlot(3, first, *scratch, *lib, missing));
    pj->bpm = 62;
    CHECK(board::card.saveSlot(3, *pj, *lib) && board::card.loadSlot(3, second, *scratch, *lib, missing));
    pj->bpm = 99;
    CHECK(board::card.saveSlot(4, *pj, *lib));
    const auto card = sd::copy();
    const auto same = [](const Project& a, const Project& b) {
        return !memcmp((const void*)&a, (const void*)&b, sizeof a);
    };
    enum { Nothing, OtherSlot, OtherRead, Fails, Out, SavedTwice, Deleted, kWays };
    int parts = 1, whole = 0, older = 0, none = 0;
    long most = 0;
    for (int at = 1; at <= parts; ++at)
        for (int way = 0; way < kWays; ++way) {
            sd::faults = sd::Faults{};
            sd::restore(card);
            CHECK(boot());
            SongRead r = SongRead::More;
            int n = 0;
            for (bool begin = true; r == SongRead::More; begin = false) {
                sd::resetCounts();
                sd::faults.directAll = true;
                r = board::card.readSong(3, app::Which::Saved, got, *lib, missing, begin);
                sd::faults = sd::Faults{};
                if (!way) most = std::max(most, (long)sd::stats.sectorsRead);
                if (++n != at) continue;
                if (way == OtherSlot) CHECK(board::card.saveSlot(5, *pj, *lib));
                if (way == OtherRead) CHECK(board::card.loadSlot(4, third, *scratch, *lib, none4) && third.bpm == 99);
                if (way == Fails) {
                    sd::faults.transferFails = 1;
                    sd::faults.transferHangs = 2;
                }
                if (way == Out) pin(false);
                if (way == SavedTwice)
                    for (int bpm : {63, 64}) {
                        pj->bpm = (uint16_t)bpm;
                        CHECK(board::card.saveSlot(3, *pj, *lib));
                    }
                if (way == Deleted) CHECK(board::card.deleteSlot(3));
            }
            pin(true);
            if (!way) parts = n;
            if (r != SongRead::Whole) {
                ++none;
                CHECK(way > Fails);
                continue;
            }
            const bool fell = board::card.loadFellBack();
            CHECK(same(got, second) || same(got, first) || (way == SavedTwice && (got.bpm == 63 || got.bpm == 64)));
            CHECK(fell || !same(got, first));
            CHECK(way > OtherRead || (same(got, second) && !fell));
            ++(fell ? older : whole);
        }
    CHECK(parts > 8 && most < 80);
    printf(
        "  a song read in %d parts, %ld sectors in one at most; disturbed at each: %d whole, %d the older, %d none\n",
        parts, most, whole, older, none);
}

static void makeRoom() {
    lib = new SampleLib;
    pj = new Project;
    scratch = new Project;
    presetMem = new PresetInfo[kPresetCap];
}
// longer than all the others together: a test of its own, so that they run side by side
// Names that only the case of a letter keeps apart, past ASCII too, are one name to the card: each gets its own.
static void testPackedNames() {
    // a letter past ASCII is never one of ASCII to it, which is what SampleLib::packedName goes by
    for (uint32_t c = 0x80; c < 0x10000; ++c) CHECK(ff_wtoupper(c) >= 0x80, "%x", (unsigned)c);
    baseCard();
    CHECK(boot());
    // (in the card's code page, 850: é É, ö Ö, ß)
    const char* const from[] = {"MUSIC/a/\x82.wav",
                                "MUSIC/b/\x90.wav",
                                "MUSIC/c/\x82.WAV",
                                "MUSIC/a/B\x94l.wav",
                                "MUSIC/b/b\x99L.wav",
                                "MUSIC/a/Stra\xe1"
                                "e.wav",
                                "MUSIC/b/stra\xe1"
                                "e.wav",
                                "MUSIC/c/kick.wav",
                                "MUSIC/b/KICK.wav",
                                "MUSIC/a/snare.wav"};
    for (const char* d : {"MUSIC", "MUSIC/a", "MUSIC/b", "MUSIC/c", "Sample/P"}) f_mkdir(d);
    int value = 1000;
    for (const char* path : from) wav(path, (int16_t)(value += 10), 500);
    CHECK(boot());
    new (lib) SampleLib;
    static std::vector<int16_t> built(kFactoryFrames);
    buildFactorySamples(*lib, built.data(), built.size());
    board::card.indexSamples(*lib);
    while (board::card.checkSome(50)) {}
    std::vector<int> all;
    for (const char* path : from) {
        all.push_back(lib->fileAt(path, true));
        CHECK(all.back() >= 0);
        lib->items[all.back()].packed = 1;
    }
    for (size_t i = 0; i < all.size(); ++i) {
        app::Str<96> to;
        to.add("Sample/P/");
        lib->packedName(all[i], to);
        CHECK(f_stat(to.c_str(), nullptr) == FR_NO_FILE, "%s is taken", to.c_str());
        int done;
        app::FilesRead r;
        do r = board::card.copySome(from[i], to.c_str(), done);
        while (r == app::FilesRead::More);
        CHECK(r == app::FilesRead::Whole && fileBytes(to.c_str()) == fileBytes(from[i]), "%s", to.c_str());
    }
    app::Str<96> plain;
    lib->packedName(all.back(), plain);
    CHECK(!strcmp(plain.c_str(), "snare.wav"));
}

void testCardSaveFaults() {
    makeRoom();
    testSaveFaults();
}
void testCard() {
    makeRoom();
    testBootWritesNothing();
    testSaves();
    testSlotUnread();
    testSongRead();
    testDeadSector();
    testSessionLog();
    testSessionNextBuild();
    testSessionLeavesARelease({"T1", "T1B", "PLAY"});
    testSessionLeavesARelease({"T1", "PLAY"});
    testSessionLeavesARelease({"T1B", "PLAY"});
    testSessionLeavesARelease({"K30", "PLAY"});
    testHandsComeAfterTheCables();
    testHandsHaveTheirOwnFolder();
    testDamagedCard();
    testWriteErrors();
    testCardComesBack();
    testCheckInPieces();
    testManyFolders();
    testIndexItself();
    testPackSurvives();
    testSealedHeap();
    testReadsInPieces();
    testWorkSetAside();
    testOldSong();
    testEarlierWork();
    testLeft();
    testReviewCases();
    testAttackCases();
    testFolderGrowth();
    testFolderTail();
    testSoak();
    testFileTimes();
    testTakes();
    testFullCache();
    testMissingSamples();
    testFiles();
    testMoveFile();
    testPackSong();
    testPackElsewhere();
    testPackedNames();
    testSongInParts();
    testStripRoom();
    testPowerCuts();
    testWorkCuts();
    testKeepWhilePlaying();
    testDeleteCuts();
    testDeleteDamaged();
    testExport();
    testBackdrops();
    testKits();
    testKitCuts();
    testShippedFolder();
    testOldFolder();
    testReadsOnePass();
    testFullSampleList();
    testStrangersSamples();
    testFullStart();
    testPhrases();
    testStrangeCards();
    testCardSizes();
    testFullCard();
    testOtherPeoplesFiles();
    testLockedAndSlow();
}
