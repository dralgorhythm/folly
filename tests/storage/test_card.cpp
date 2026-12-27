// The firmware's own saving (board/Card.cpp, the preset library) on the modelled card: what a start, a save and a power cut leave behind.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <vector>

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
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/MidiPhrase.h"
#include "app/ProjectFile.h"
#include "app/ProjectMark.h"
#include "board/Card.h"
#include "board/CardSoak.h"
#include "board/CrashGuard.h"
#include "board/Session.h"
#include "engines/ColourParams.h"
#include "fatfs.h"
#include "main.h"
#include "memory/SdramHeap.h"
#include "app/Toasts.h"
#include "gfx/Cast.h"

using namespace app;

extern "C" Disk_drvTypeDef disk;
extern int failures;
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace memory {
size_t sdramHeapBytesFree() { return 8u * 1024 * 1024; }
size_t sdramHeapBytesUsed() { return 0; }
}

constexpr int kCardPresets = 40 + 30;   // and the ones built into the firmware: the engines' 30 (count-ok: a test expectation)

static SampleLib* lib;
static Project* pj;
static Project* scratch;
static PresetInfo* presetMem;

static PresetOpen opened;   // what the last start said of the presets
static bool boot() {
    sd::powerCycle();
    static bool linked = false;
    if (!linked) { MX_FATFS_Init(); linked = true; }
    disk.is_initialized[0] = 0;
    memset(&SDFatFS, 0, sizeof SDFatFS);
    new (&board::card) board::Card();
    const bool ok = board::card.mount();
    presetsInit(presetMem, kPresetCap);
    opened = PresetOpen{};
    if (ok) opened = presetsOpen(board::card.presets());
    return ok;
}

static int readKits(KitBank& bank, const SampleLib& from, int* skipped = nullptr) {   // the whole bank, as the main loop fills it: how many
    board::card.beginKits(bank);
    while (board::card.readKit(bank, *scratch, from)) {}
    if (skipped) *skipped = board::card.kitsSkipped();
    return bank.count();
}

static void project(int mark) { makeDefaultProject(*pj); pj->bpm = (uint16_t)(60 + mark); }
static PresetRecord preset(const char* name, int value) {
    PresetRecord r;
    memset(&r, 0, sizeof r);
    r.engine = core::unit::Prism;
    r.role = (uint8_t)Role::Bass;
    r.voices = 2;
    r.bank[0] = r.bank[1] = 255;
    strncpy(r.name, name, kPresetNameMax);
    r.v[2] = (int16_t)value;
    return r;
}
static int loaded(int slot) {   // the mark of what the slot loads, -1 if nothing does
    int missing = 0;
    if (!board::card.loadSlot(slot, *pj, *scratch, *lib, missing)) return -1;
    return pj->bpm - 60;
}
static size_t problems(bool print) {
    FatAudit a(sd::view());
    if (print) for (size_t i = 0; i < a.problems.size() && i < 5; ++i) printf("    %s\n", a.problems[i].c_str());
    size_t bad = a.problems.size();
    for (const auto& p : a.longer) if (p != "/MY FOLLY/PRESETS/INDEX.PIX") { ++bad; if (print) printf("    chain longer than the file: %s\n", p.c_str()); }
    return bad;
}

// A card as a computer leaves it: folders, a library of presets, some samples
static void baseCard(uint32_t cluster = 1) {   // sectors
    sd::open(90000 * cluster);
    sd::format(cluster);
    sd::faults = sd::Faults{};
    sd::powerCycle();
    disk.is_initialized[0] = 0;
    static bool linked = false;
    if (!linked) { MX_FATFS_Init(); linked = true; }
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

// A slot read with one transfer of it failing twice: what it holds, or that nobody knows. Never "empty", nor the older save beside the newest one (#1893)
static void testSlotUnread() {
    baseCard();
    CHECK(boot());
    for (int m = 1; m <= 2; ++m) { project(m); CHECK(board::card.saveSlot(2, *pj, *lib)); }
    CHECK(boot());
    SlotInfo good;
    sd::resetCounts();
    CHECK(board::card.slotInfo(2, good) && !good.unread);
    const long transfers = sd::stats.transfers;
    long unread = 0, wrong = 0;
    for (long n = 0; n < transfers; ++n) {
        CHECK(boot());
        sd::faults.transferFails = n;
        sd::faults.transferHangs = n + 1;   // (and the second try)
        SlotInfo si;
        const bool has = board::card.slotInfo(2, si);
        sd::faults = sd::Faults{};
        if (si.unread) unread += !has;
        else if (!has || si.save != good.save) ++wrong;
    }
    printf("  card: a slot read, each of its %ld transfers failing twice: %ld unread, %ld wrong\n", transfers, unread, wrong);
    CHECK(unread > 0 && wrong == 0);
}

// A song is read 4 KB of the card at a time, however small its values are, and nothing keeps the panel longer (#1661). A transfer that fails gives the song before it or none.
static void testSongRead() {
    static Project want, got;
    baseCard(8);   // (a card's clusters are longer than a sector, and one read goes no further)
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
    sd::faults.directAll = true;   // (as the board's memory is: a read of many sectors is one transfer)
    sd::resetCounts();
    CHECK(board::card.loadSlot(3, got, *scratch, *lib, missing));
    const long transfers = sd::stats.transfers;
    long none = 0, before = 0, whole = 0, wrong = 0, unsaid = 0;
    for (long n = 0; n < transfers; ++n) {
        CHECK(boot());
        sd::faults.directAll = true;
        sd::faults.transferFails = n;
        sd::faults.transferHangs = n + 1;   // (and the second try)
        const bool ok = board::card.loadSlot(3, got, *scratch, *lib, missing);
        sd::faults = sd::Faults{};
        if (!ok) ++none;
        else if (got.bpm == 61) { ++before; unsaid += !board::card.loadFellBack(); }
        else if (!memcmp((const void*)&got, (const void*)&want, sizeof(got))) ++whole;
        else ++wrong;
    }
    printf("  card: a song of %u bytes read in %ld transfers; each failing twice: %ld none, %ld the save before, %ld whole, %ld wrong\n", (unsigned)bytes, transfers, none, before, whole, wrong);
    CHECK(unsaid == 0);
    CHECK(transfers < (long)bytes / 4096 + 24 && wrong == 0 && none + before + whole == transfers);   // count-ok: the looks at the slot's two files
}

// A sector of the card is dead for good. The slot gives its newest save, or the one before it and says so (#2162).
static void testDeadSector() {
    static Project got;
    baseCard(8);
    CHECK(boot());
    int missing = 0;
    for (int m = 1; m <= 2; ++m) { project(m); CHECK(board::card.saveSlot(3, *pj, *lib)); }
    const auto card = sd::copy();
    std::vector<uint32_t> of;   // the sectors with something in them, where a load may read
    for (uint32_t s = 0; s < sd::sectors(); ++s) {
        const uint8_t* b = sd::view() + (size_t)s * 512;
        if (!memcmp(b, "NMPJ", 4)) for (uint32_t k = 0; k < 400 && s + k < sd::sectors(); ++k) of.push_back(s + k);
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
        else if (got.bpm == 61) { ++before; unsaid += !board::card.loadFellBack(); }
        else { ++newest; asTold += board::card.loadFellBack(); }
    }
    printf("  card: one dead sector, each of %u: %ld none, %ld the save before (%ld unsaid), %ld the newest (%ld called older)\n", (unsigned)of.size(), none, before, unsaid, newest, asTold);
    CHECK(before > 0 && newest > 0 && unsaid == 0 && none == 0);
}

// The card fails on a transfer of a save, for once or on one sector for good. Whichever file of the slot the save was to go over, the newest one that was
// there still loads, or the new one does: never the one before it (#2196). A slot's song, the kept work at once and a piece a pass, a song left beside its slot, and
// the kept work over one this device has not loaded, which goes to a slot first.
static void testSaveFaults() {
    using Keep = board::Card::Keep;
    static Project got;
    for (int kind = 0; kind < 5; ++kind) {   // count-ok: the saves
        const auto load = [&] {
            int missing = 0;
            WorkPlace at;
            const bool ok = kind == 1 || kind == 2 || kind == 4 ? board::card.loadWork(got, *scratch, *lib, at, missing) == board::Card::Work::Loaded : board::card.loadSlot(3, got, *scratch, *lib, missing, kind == 3);
            return ok ? got.bpm - 60 : -1;
        };
        const auto rest = [] { Keep k; do k = board::card.keepSome(); while (k == Keep::More); return k; };
        const auto save = [&](int m) {
            project(m);
            if (kind == 0) return board::card.saveSlot(3, *pj, *lib);
            if (kind == 1 || kind == 4) return board::card.keepWork(*pj, WorkPlace{-5, true}, *lib);
            if (kind == 2) return board::card.beginKeep(*pj, WorkPlace{-5, true}, *lib) && rest() == Keep::Done;
            board::card.beginLeft(3, *pj, *lib, false, m == 3);   // (the third as the main loop does it on a bar line: a part a pass, with the look at the card in pieces)
            app::Left how = board::card.leftEnds(m != 3);
            for (int pass = 0; how == app::Left::OnItsWay && pass < 100000; ++pass) {
                board::card.poll();
                board::card.checkSome();
                board::card.keepSome();
                how = board::card.leftEnds(false);
            }
            return how == app::Left::Kept || how == app::Left::Same;   // (Same: it was the reading back that failed)
        };
        const auto on = [] { const bool in = boot(); board::card.checkSome(board::Card::kAllOfIt); return in; };   // as the start does
        baseCard(8);
        CHECK(on());
        if (kind == 3) { project(9); CHECK(board::card.saveSlot(3, *pj, *lib)); }
        for (int m = 1; m <= 2; ++m) CHECK(save(m));
        const auto card = sd::copy();
        const auto start = [&] { sd::restore(card); CHECK(on() && (kind == 4 || load() == 2)); sd::faults.directAll = true; };
        long failed = 0, done = 0, older = 0, lied = 0, stuck = 0;
        const auto look = [&](bool ok) {   // on a card that is well again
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
            for (int again = 0; again < 2; ++again) {   // (and the player tries once more, with the device still on)
                start();
                sd::faults.transferFails = n;
                sd::faults.transferHangs = n + 1;
                bool ok = save(3);
                sd::faults = sd::Faults{};
                sd::faults.directAll = true;
                if (again && !ok) { ok = save(3); stuck += !ok; }
                look(ok);
            }
        }
        std::vector<uint32_t> of;
        for (uint32_t at = 0; at < sd::sectors(); ++at)
            if (!memcmp(&card.bytes[(size_t)at * 512], "NMPJ", 4)) for (uint32_t k = 0; k < 400 && at + k < sd::sectors(); k += k ? 7 : 1 + (uint32_t)kind) of.push_back(at + k);   // (each file's first, and every seventh)
        std::sort(of.begin(), of.end());
        of.erase(std::unique(of.begin(), of.end()), of.end());
        const long f = failed, d = done, o = older;
        printf("  card: save %d, each of %ld transfers failing: %ld failed, %ld done, %ld lost the newest, %ld said done and weren't, %ld failed again\n", kind, transfers, f, d, o, lied, stuck);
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
        printf("  card: save %d, each of %u sectors dead: %ld failed twice, %ld lost the newest, %ld said done and weren't\n", kind, (unsigned)of.size(), shut, older - o, lied);
        CHECK(older == 0 && lied == 0);
        CHECK(kind == 2 || stuck == 0);   // (a keep while playing waits for the next stop, which is kind 1)
        long none = 0;   // a load the card fails once finds a song all the same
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
        CHECK(none <= 2);   // count-ok: the song's own file, opened and not answered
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

    // both files go, and the slot is as good as new
    CHECK(board::card.deleteSlot(2));
    CHECK(!board::card.slotInfo(2, info));
    CHECK(loaded(2) == -1);
    CHECK(problems(true) == 0);
    CHECK(boot());
    CHECK(!board::card.slotInfo(2, info));
    CHECK(board::card.deleteSlot(2));   // nothing there is not an error
    project(7);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    CHECK(loaded(2) == 7);
    CHECK(board::card.deleteSlot(2));   // one save, one file
    CHECK(loaded(2) == -1);
    project(1);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    const sd::Image two = sd::copy();
    for (long n = 0; n < 12; ++n) {     // the n-th write refused: the project or an empty slot, and never the save before it
        sd::restore(two);
        CHECK(boot());
        sd::faults.writeRejected = n;
        const bool said = board::card.deleteSlot(4);
        const bool hit = sd::faults.writeRejected < 0;
        sd::faults = sd::Faults{};
        const int was = loaded(4);
        CHECK(was == 2 || was == -1);
        CHECK(said == (was == -1));     // it says what is so
        if (hit && !said) {                                    // asked for again, it is done: no restart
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

    // an older file that cannot go: the project stays, and so does the undo of its save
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
        for (size_t o = 0; o + 32 <= n; o += 32) if (memcmp(d + o, "PROJ2   BAK", 11) == 0) { d[o + 11] |= 0x01; found = true; }
        CHECK(found);
    }
    CHECK(boot());
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    CHECK(!board::card.deleteSlot(1));
    CHECK(loaded(1) == 3);

    // and the newest that cannot go, once the older has
    project(4);
    CHECK(board::card.saveSlot(2, *pj, *lib));
    project(5);
    CHECK(board::card.saveSlot(2, *pj, *lib));    // PROJ3.BAK, the newest
    {
        uint8_t* d = sd::image();
        const size_t n = (size_t)sd::sectors() * 512;
        bool found = false;
        for (size_t o = 0; o + 32 <= n; o += 32) if (memcmp(d + o, "PROJ3   BAK", 11) == 0) { d[o + 11] |= 0x01; found = true; }
        CHECK(found);
        static FILINFO other;
        CHECK(f_stat("Sample/Kick/A long sample name.wav", &other) == FR_OK);   // (FatFs reads the folder again)
    }
    CHECK(!board::card.deleteSlot(2));
    CHECK(loaded(2) == 5);
    CHECK(loaded(2) == 5);
    printf("  card: a delete empties the slot\n");

    // past nine the slots take two digits, and the first ones keep their names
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

// One sweep: an operation run with the power cut after each of its sectors in turn. judge() looks at what the next start finds. Inside a long run of
// neighbouring sectors (a file's body) one place is like the next, so there it is cut only now and then; at every edge, where a body, the file
// table and a folder follow each other, at each sector.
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
    const uint32_t files = part + FatAudit::r16(b + 14) + 2u * FatAudit::r32(b + 36);   // where the file table ends: a run in it is no body
    const auto inBody = [&](long cut) {
        if (cut < 3 || cut + 3 > sectors) return false;
        for (long i = cut - 2; i < cut + 3; ++i) if (order[(size_t)i - 1] < files || order[(size_t)i] != order[(size_t)i - 1] + 1) return false;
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
    CHECK(sd::same(base));   // the sectors written are the sectors put back
    return runs;
}

// The kept work (design L17): the power cut after each sector of a keep. The next start has the work of this stop or of the one before it, with
// the place that belongs to it, and the slot the song came from is never touched.
static void testWorkCuts() {
    const auto resumed = [](WorkPlace& at) {
        int missing = 0;
        return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1;
    };
    WorkPlace at;
    int missing = 0;
    baseCard();
    CHECK(boot());
    CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::None);   // nothing kept yet
    const sd::Image none = sd::copy();
    long lost = 0, wrong = 0, unclean = 0, slotLost = 0;
    long runs = sweep(none, [] { project(1); board::card.keepWork(*pj, {4, true}, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++lost; return; }
        WorkPlace p;
        const int m = resumed(p);
        if (m != 1 && m != -1) ++wrong;       // the first ever: there or not
        project(2);
        if (!board::card.keepWork(*pj, {4, true}, *lib) || resumed(p) != 2) ++lost;
    });
    printf("  power cuts, first keep: %ld cuts, %ld wrong, %ld refused afterwards, %ld unclean\n", runs, wrong, lost, unclean);
    CHECK(wrong == 0 && lost == 0 && unclean == 0);

    baseCard();
    CHECK(boot());
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    for (int m = 1; m <= 2; ++m) { project(m); CHECK(board::card.keepWork(*pj, {(int16_t)m, m == 1}, *lib)); }
    const sd::Image base = sd::copy();
    long older = 0, newer = 0;
    lost = wrong = unclean = 0;
    runs = sweep(base, [] { project(3); board::card.keepWork(*pj, {3, true}, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++lost; return; }
        WorkPlace p;
        const int m = resumed(p);
        if (m == 3) ++newer; else if (m == 2) ++older; else ++lost;
        if (m > 0 && (p.slot != m || p.edited != (m == 3))) ++wrong;
        if (loaded(4) != 9) ++slotLost;
    });
    printf("  power cuts, a keep: %ld cuts, %ld the last stop, %ld the one before, %ld lost, %ld wrong place, %ld slots touched, %ld unclean\n", runs, newer, older, lost, wrong, slotLost, unclean);
    CHECK(older > 0 && newer > 0 && lost == 0 && wrong == 0 && slotLost == 0 && unclean == 0);

    // both files damaged: said, not guessed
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

    // the check at start-up writes nothing, and the keep after it reads only what it needs
    sd::resetCounts();
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(sd::stats.sectorsWritten == 0);
}

// A cut anywhere in a delete: the project, or an empty slot, and never the save before it. Either of the two files can be the newest.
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
        const long runs = sweep(base, [] { board::card.deleteSlot(0); }, [&](long, int) {
            if (!boot()) { ++broken; return; }
            const int m = loaded(0);
            if (m == saves) ++stayed;
            else if (m == -1) ++gone;
            else ++old;
            if (problems(false)) ++broken;
        });
        CHECK(runs > 0 && stayed > 0 && gone > 0);   // (both ends of the delete were reached)
        CHECK(old == 0);
        CHECK(broken == 0);
        printf("  card: %ld cuts in a delete: %ld kept it, %ld emptied the slot, %ld brought an old save back, %ld left the card damaged\n", runs, stayed, gone, old, broken);
    }
}

// The newest file damaged: the save before it is what loads, so that is the one that stays longest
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
    sweep(base, [] { board::card.deleteSlot(0); }, [&](long, int) {
        SlotInfo si;
        if (!boot()) return;
        const int m = loaded(0);
        if (m == 1) ++kept;
        else if (!board::card.slotInfo(0, si)) ++gone;
        else ++lost;
    });
    CHECK(lost == 0 && kept > 0 && gone > 0);
    printf("  card: cuts in a delete with the newest file damaged: %ld kept the save that loads, %ld emptied the slot, %ld lost it\n", kept, gone, lost);
}

// A long file as it is made: a new one every time, whole or not at all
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
        if (closed) CHECK(!strncmp(board::card.exportedTo(false), folder, strlen(folder)) && strchr(board::card.exportedTo(false), '.'));
        return closed && ok;
    };
    static FILINFO fi;
    CHECK(file("Song 1.wav", 200));
    CHECK(f_stat("Export/MY SONG/Song 1.wav", &fi) == FR_OK && fi.fsize == 44 + 200 * sizeof chunk);
    CHECK(file("Song 1.wav", 3));                         // a second one does not touch the first
    CHECK(f_stat("Export/MY SONG/Song 1 (2).wav", &fi) == FR_OK && fi.fsize == 44 + 3 * sizeof chunk);
    CHECK(f_stat("Export/MY SONG/Song 1.wav", &fi) == FR_OK && fi.fsize == 44 + 200 * sizeof chunk);
    CHECK(file("Song 1.mid", 1));
    CHECK(problems(true) == 0);
    {   // the header is the last thing written, and what the file starts with
        static FIL f;
        uint8_t b[4];
        UINT n;
        CHECK(f_open(&f, "Export/MY SONG/Song 1.wav", FA_READ) == FR_OK && f_read(&f, b, 4, &n) == FR_OK && memcmp(b, "RIFF", 4) == 0);
        f_close(&f);
    }
    // what came back is checked: one byte changed on the card behind the open file, in a WAV and in a MIDI file
    for (const char* const name : {"Damaged.wav", "Damaged.mid"}) {
        CHECK(boot());
        static uint8_t mark[5000];
        memcpy(mark, chunk, sizeof mark);
        memcpy(mark, "BREAKAUDIO", 10);
        CHECK(board::card.exportOpen(folder, name));
        CHECK(board::card.exportWrite(head, sizeof head));
        CHECK(board::card.exportWrite(mark, sizeof mark));
        for (int i = 0; i < 8; ++i) CHECK(board::card.exportWrite(chunk, sizeof chunk));   // (so the marked data has left FatFs's buffer)
        CHECK(board::card.exportRewrite(0, head, sizeof head));
        uint8_t* img = sd::image();
        const size_t all = (size_t)sd::sectors() * 512;
        bool hit = false;
        for (size_t i = 0; i + 10 <= all && !hit; ++i) if (img[i] == 'B' && !memcmp(img + i, "BREAKAUDIO", 10)) { img[i + 40] ^= 0x40; hit = true; }
        CHECK(hit);
        CHECK(!board::card.exportClose(true));
        CHECK(board::card.lastSaveError() == 101);
        project(4);
        CHECK(board::card.writeProblem() != nullptr);
        CHECK(board::card.saveSlot(2, *pj, *lib));        // the card is started again and checked whole, then written
        CHECK(loaded(2) == 4 && problems(true) == 0);
        CHECK(boot());
        char path[64];
        snprintf(path, sizeof path, "Export/MY SONG/%s", name);
        CHECK(f_stat(path, &fi) == FR_NO_FILE);
        CHECK(loaded(1) == 3);
        CHECK(problems(true) == 0);
    }
    CHECK(boot());
    // a card where a file has the name of the folder, or that has no room for one: said in words
    {
        static FIL f;
        CHECK(f_open(&f, "Export/IN THE WAY", FA_CREATE_NEW | FA_WRITE) == FR_OK && f_close(&f) == FR_OK);
        CHECK(!board::card.exportOpen("Export/IN THE WAY", "Song 1.wav") || !board::card.exportClose(false));
    }
    // taken back
    CHECK(board::card.exportOpen(folder, "Gone.wav"));
    CHECK(board::card.exportWrite(chunk, sizeof chunk));
    CHECK(!board::card.exportClose(false));
    CHECK(f_stat("Export/MY SONG/Gone.wav", &fi) == FR_NO_FILE);
    CHECK(problems(true) == 0);
    // a write refused: no half a file, and the project is still there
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
    // a card that fills up says so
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
    CHECK(board::card.saveSlot(2, *pj, *lib));            // and the room came back
    // a power cut anywhere in one: what was there stays
    baseCard();
    CHECK(boot());
    project(3);
    CHECK(board::card.saveSlot(1, *pj, *lib));
    const sd::Image base = sd::copy();
    long lost = 0, broken = 0;
    const long runs = sweep(base, [&] { file("Song 1.wav", 12); }, [&](long, int) {
        if (!boot()) { ++broken; return; }
        if (loaded(1) != 3) ++lost;
        project(5);
        if (!board::card.saveSlot(3, *pj, *lib)) ++broken;
    });
    CHECK(runs > 0 && lost == 0 && broken == 0);
    printf("  card: %ld cuts in an export: %ld lost a project, %ld left the card unusable\n", runs, lost, broken);
}

static void testPowerCuts() {
    // ---- a project saved over a project
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    sd::Image base = sd::copy();
    long lost = 0, unclean = 0, refused = 0, newer = 0, older = 0;
    long runs = sweep(base, [] { project(3); board::card.saveSlot(0, *pj, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++lost; return; }
        const int m = loaded(0);
        if (m == 3) ++newer; else if (m == 2) ++older; else ++lost;
        project(4);                     // and the card goes on working
        if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 4) ++refused;
        if (problems(false)) ++unclean;
    });
    printf("  power cuts, project: %ld cuts, %ld old kept, %ld new, %ld lost, %ld unclean, %ld refused afterwards\n", runs, older, newer, lost, unclean, refused);
    CHECK(lost == 0);
    CHECK(unclean == 0);
    CHECK(refused == 0);
    CHECK(older > 0 && newer > 0);

    // ---- the same, torn inside a word: half a file-table entry may cost a refusal (docs/STORAGE.md), never a save
    long gone = 0, refusals = 0;
    runs = sweep(base, [] { project(3); board::card.saveSlot(0, *pj, *lib); }, [&](long, int) {
        const int m = boot() ? loaded(0) : -1;
        if (m != 3 && m != 2) ++gone;
        project(4);
        if (!board::card.saveSlot(0, *pj, *lib)) ++refusals;
    }, true);
    printf("  power cuts, project, torn inside a word: %ld cuts, %ld lost, %ld refused afterwards\n", runs, gone, refusals);
    CHECK(runs > 0 && gone == 0);

    // ---- the first save into a slot: nothing to lose but the card
    baseCard();
    base = sd::copy();
    unclean = refused = 0;
    runs = sweep(base, [] { project(1); board::card.saveSlot(1, *pj, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++refused; return; }
        project(2);
        if (!board::card.saveSlot(1, *pj, *lib) || loaded(1) != 2) ++refused;
    });
    printf("  power cuts, first save: %ld cuts, %ld unclean, %ld refused afterwards\n", runs, unclean, refused);
    CHECK(unclean == 0);
    CHECK(refused == 0);

    // ---- a preset replaced, and a second cut during the repair at the next start
    baseCard();
    base = sd::copy();
    int id = -1;
    auto replace = [&] {
        PresetRecord r = preset("Replaced", 77);
        presetSave(r, 100, id);
    };
    long badPreset = 0, second = 0;
    long tornInside = 0;   // a tear inside a directory entry: not lost, but a disk check would object. Real flash tears at pages, if at all: reported, not failed.
    auto presetWhole = [&] {
        CHECK(boot());
        static FIL f;
        uint8_t body[kPresetMaxBytes + 1];
        UINT n = 0;
        if (f_open(&f, "MY FOLLY/PRESETS/0100 Preset 0.PRS", FA_READ) != FR_OK) return false;
        const bool read = f_read(&f, body, sizeof body, &n) == FR_OK;
        f_close(&f);
        PresetRecord r;
        return read && presetCount() == kCardPresets && parsePresetFile(body, n, r) == PresetParse::Ok &&
               ((strcmp(r.name, "Replaced") == 0 && n == (UINT)kPresetSize) || (strcmp(r.name, "Preset 0") == 0 && n == (UINT)kPresetSize));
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
    printf("  power cuts, preset replace: %ld cuts, %ld more during the repair, %ld presets lost, %ld unclean, %ld after a tear inside an entry\n", runs, second, badPreset, unclean, tornInside);
    CHECK(badPreset == 0);
    CHECK(unclean == 0);

    // ---- the sweep has to be able to see a save done badly: the project written over itself, the way it used to go when something failed half way
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    base = sd::copy();
    lost = 0;
    sweep(base, [] {
        static FIL f;
        struct : ByteSink { bool write(const void* d, size_t n) override { UINT p; return f_write(&f, d, (UINT)n, &p) == FR_OK; } } sink;
        project(2);
        if (f_open(&f, "MY FOLLY/PROJ1.DBP", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK) { writeProject(*pj, sink, lib); f_close(&f); }
    }, [&](long, int) {
        if (!boot() || loaded(0) < 0) ++lost;
    });
    printf("  power cuts, a save done badly: %ld projects lost (the sweep must see these)\n", lost);
    CHECK(lost > 0);
}

// The card that started all this: one 32-byte line of a preset's name in the first FAT sector, both copies. It reads, and it must not be written.
static void testDamagedCard() {
    baseCard();
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const uint32_t fat1 = part + FatAudit::r16(b + 14), size = FatAudit::r32(b + 36);
    for (uint32_t f = 0; f < 2; ++f) memcpy(img + (size_t)(fat1 + f * size) * 512 + 96, "\xff\xff\xff\x0f\x1a\0\0\0\x98\x35\0\0" "0011 Chorus Arp.PRS", 32);
    std::vector<uint8_t> before(img, img + (size_t)sd::sectors() * 512);
    CHECK(boot());
    const int listed = presetCount();   // (the presets on the damaged clusters are gone from the list; the rest read)
    CHECK(listed > 3);
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    CHECK(board::card.writeProblem() != nullptr);
    PresetRecord r = preset("New one", 1);
    int id = -1;
    CHECK(presetSave(r, -1, id) == PresetSave::WriteFailed);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    CHECK(presetCount() == listed);
    printf("  card: a damaged file table is refused: \"%s\", nothing written, still read\n", board::card.writeProblem());
}

// A card that fails a write part way through a save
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
        if (hit && saved) ++bad;                     // never a success after a failed write
        if (hit && !board::card.writeProblem()) ++bad;
        const int m = loaded(0);
        if (saved ? m != 2 : m != 1) ++bad;          // what the save said is what the card holds, without a restart
        project(3);
        if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 3) ++bad;   // one fault costs one save: the next one works, without a restart (A4)
        if (board::card.writeProblem()) ++bad;
        if (hit && !board::card.poll()) ++bad;       // and the main loop hears that the card was started again, once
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
// the main loop for `ms`: how often the card was said to have started again
static int loopFor(uint32_t ms) {
    int again = 0;
    for (const uint32_t t0 = HAL_GetTick(); HAL_GetTick() - t0 < ms;) again += board::card.poll();
    return again;
}

// Every way a card can be away for a moment, or for good: what still saves, without switching off
static void testCardComesBack() {
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));

    // the detect switch open for one look, and for less than it is given: nothing happened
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

    // pulled: no save; put back: both the list and the saves are there again, and the main loop hears of it once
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

    // no card at the start, one put in later: songs save to it
    pin(false);
    CHECK(!boot());
    CHECK(loopFor(200) == 0 && !board::card.saveSlot(1, *pj, *lib));
    pin(true);
    CHECK(loopFor(200) == 1);
    CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 3);

    // a card that gives a fault every time is tried a few times, then left alone, and says so; taken out and put back it is tried again
    CHECK(boot());
    for (int k = 0; k < 4; ++k) {   // (the first fault, and the three starts after it)
        CHECK(board::card.writeProblem() == nullptr || board::card.canRetry());
        sd::faults.writeRejected = 0;
        CHECK(!board::card.saveSlot(0, *pj, *lib));
        CHECK(sd::faults.writeRejected < 0);
    }
    sd::faults = sd::Faults{};
    CHECK(board::card.writeProblem() != nullptr && !board::card.canRetry());
    long sent = sd::stats.sectorsWritten;
    CHECK(!board::card.saveSlot(0, *pj, *lib) && sd::stats.sectorsWritten == sent);
    CHECK(loaded(0) == 3);              // it still reads
    pin(false);
    loopFor(200);
    pin(true);
    CHECK(loopFor(200) >= 1 && board::card.saveSlot(0, *pj, *lib));

    // a read that failed twice blocks writes as well: the same way back
    sd::faults.transferFails = 0;
    sd::faults.transferHangs = 1;
    loaded(0);
    sd::faults = sd::Faults{};
    CHECK(board::card.writeProblem() != nullptr && board::card.canRetry());
    project(5);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 5);
    CHECK(problems(true) == 0);
    printf("  card: a knock is ignored, a card put back or put in late saves, a fault costs one save, a dead card is left alone\n");
}

// PRISM's bank pack stays open from the start: a card started again takes the file with it, and the reads go on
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
    const auto reads = [&] { std::fill(got.begin(), got.end(), 0); return src->readAt(7001, got.data(), (uint32_t)got.size()) && memcmp(got.data(), pack.data() + 7001, got.size()) == 0; };
    CHECK(reads());
    project(1);
    sd::faults.writeRejected = 2;
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults = sd::Faults{};
    CHECK(reads());                                       // the volume was mounted again to read only
    CHECK(board::card.saveSlot(0, *pj, *lib) && reads()); // and once more to write
    pin(false);
    loopFor(200);
    CHECK(!reads());
    pin(true);
    loopFor(200);
    CHECK(reads());
    // a card with another pack: its banks lie elsewhere, so nothing is read from it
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

// From the review: each of these lost something or refused a healthy card
static void testReviewCases() {
    // a failed save leaves undo with nothing to take back: the newest file is the only copy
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

    // a fresh card: nothing has made the folder, and a preset can still be saved
    sd::open(90000);
    sd::format(1);
    CHECK(boot());
    PresetRecord r = preset("First", 1);
    int id = -1;
    CHECK(presetSave(r, -1, id) == PresetSave::Ok);
    CHECK(boot());
    CHECK(presetCount() == kCardPresets - 40 + 1);   // the built-in ones and the one saved
    CHECK(problems(true) == 0);

    // pulled from a computer that had set its dirty flag in the first boot sector only; and a backup that was never written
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
    // a backup that describes something else is a card to leave alone
    baseCard();
    img = sd::image();
    img[(size_t)(part + 6) * 512 + 13] = 8;
    CHECK(boot());
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));

    // the volume in the third partition entry, where FatFs finds it
    baseCard();
    img = sd::image();
    memcpy(img + 446 + 32, img + 446, 16);
    memset(img + 446, 0, 16);
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));

    // the newest file rots: the load says so, and the save after it overwrites that one, not the good one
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
        CHECK(f_open(&f, "MY FOLLY/PROJ1.BAK", FA_OPEN_EXISTING | FA_WRITE) == FR_OK);   // (save 2 went to the second file)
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

// From the attack on the storage code

// A real card's geometry: clusters of several sectors, and every free cluster full of what was there before. A new file that makes a folder grow, cut at each
// sector: the folder must never run into the old data, and presets must go on saving.
static void testFolderGrowth() {
    sd::open(600000);
    sd::format(8);
    sd::powerCycle();
    CHECK(boot());
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const size_t data = part + FatAudit::r16(b + 14) + 2u * FatAudit::r32(b + 36);
    // old data, looking as much like a folder as old data can: entries of a file that lies on clusters in use
    uint8_t old[32];
    memset(old, 0, sizeof old);
    memcpy(old, "OLDFILE BIN", 11);
    old[11] = 0x20;
    old[26] = 3;
    old[28] = 0xFF;
    for (size_t i = data * 512 + 8 * 512; i + 32 <= (size_t)sd::sectors() * 512; i += 32) memcpy(sd::image() + i, old, 32);
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));   // (the folders, and a project on the same clusters' neighbours)
    int id = -1;
    int made = 0;
    auto add = [&](int n) { char name[24]; snprintf(name, sizeof name, "Preset number %d", n); PresetRecord r = preset(name, n % 100); return presetSave(r, -1, id); };
    while (made < 41) { CHECK(add(made) == PresetSave::Ok); ++made; }   // just short of the folder's first cluster filling up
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
        for (int k = 0; k < 80; ++k) {   // on past the next cluster, and the ones the cut was in are retried
            const PresetSave r = add(made + k);
            if (r != PresetSave::Ok && r != PresetSave::Exists) { ++failed; if (board::card.writeProblem()) ++refused; break; }
        }
        if (problems(false)) ++unclean;
        ++runs;
    }
    printf("  card: a folder growing, %ld cuts: %ld saves failed, %ld refused, %ld unclean\n", runs, failed, refused, unclean);
    CHECK(failed == 0);
    CHECK(unclean == 0);
}

// Old data behind a folder's end mark, on a card the firmware did not write: it must not come back as entries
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
    // the root folder: its first cluster; a dead entry a few places past the end mark
    uint8_t* root = img + data * 512;
    size_t end = 0;
    while (root[end] != 0) end += 32;
    memcpy(root + end + 96, "GHOST   BIN\x20", 12);
    root[end + 96 + 26] = 3;                // cluster 3: in use by something else
    root[end + 96 + 28] = 0xFF;
    CHECK(boot());
    for (int m = 0; m < 12; ++m) {          // new files walk over the end mark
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

// The small ones
static void testAttackCases() {
    int id = -1;
    // a new preset cut before its first byte leaves an empty file: the same save tried again must go through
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

    // a replace refused half way leaves no journal, so the next start has nothing to do
    baseCard();
    CHECK(boot());
    sd::resetCounts();
    CHECK(boot());
    CHECK(sd::stats.sectorsWritten == 0);

    // one bad bit in the older file's count must not bring it back over the newer one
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
        CHECK(f_open(&f, "MY FOLLY/PROJ1.BAK", FA_OPEN_EXISTING | FA_WRITE | FA_READ) == FR_OK);   // (saves 1 and 3 went to .DBP, 2 to .BAK)
        CHECK(f_lseek(&f, f_size(&f) - 16) == FR_OK);
        UINT n;
        const uint8_t highBit = 0x40;
        CHECK(f_lseek(&f, f_size(&f) - 13) == FR_OK);
        CHECK(f_write(&f, &highBit, 1, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(boot());
    CHECK(loaded(0) == 3);

    // undo onto a file that has gone bad is refused: the save being taken back is the last good copy
    baseCard();
    CHECK(boot());
    project(1);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    {
        static FIL f;
        UINT n;
        CHECK(f_open(&f, "MY FOLLY/PROJ1.DBP", FA_OPEN_EXISTING | FA_WRITE) == FR_OK);   // (save 1, the older)
        CHECK(f_lseek(&f, 1000) == FR_OK);
        CHECK(f_write(&f, "x", 1, &n) == FR_OK);
        CHECK(f_close(&f) == FR_OK);
    }
    CHECK(loaded(0) == 2);

    // the index a start could not write goes with a project save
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

// The test the board runs: clean on a healthy stack, and it has to stop when the cache rules are broken
static void testSoak() {
    baseCard();
    CHECK(boot());
    project(1);
    board::soakStart(300);
    while (board::soakStatus.running) board::soakStep(*pj, *scratch, *lib);
    CHECK(board::soakStatus.error == 0);
    CHECK(board::soakStatus.rounds == 300);
    CHECK(board::soakStatus.projectSaves == 37 && board::soakStatus.presetSaves == 18 && board::soakStatus.cardChecks == 4);
    CHECK(problems(true) == 0);
    printf("  soak: %u rounds, %u writes, %u reads, %u MB, clean\n", board::soakStatus.rounds, board::soakStatus.fileWrites, board::soakStatus.fileReads, board::soakStatus.megabytes);

    baseCard();
    CHECK(boot());
    sd::faults.noClean = true;
    sd::faults.noInvalidateBefore = true;
    sd::faults.evictPercent = 20;
    board::soakStart(300);
    while (board::soakStatus.running) board::soakStep(*pj, *scratch, *lib);
    sd::faults = sd::Faults{};
    printf("  soak on a build with no cache rules: stopped in round %u, error %u\n", board::soakStatus.errorRound, board::soakStatus.error);
    CHECK(board::soakStatus.error != 0);
}

// A take: saved whole or not at all, a cut leaves the card as good as it was, and a refused card keeps it in memory
static void testTakes() {
    const uint32_t frames = 30000;
    auto take = [&](int mark) -> int {
        board::card.openPool();
        size_t room = 0;
        int16_t* at = board::card.lendPool(room);
        CHECK(at != nullptr && room >= frames);
        for (uint32_t i = 0; i < frames; ++i) at[i] = (int16_t)(i * 7 + mark);
        return board::card.keepRecording(*lib, frames, 44100);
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
        for (uint32_t i = 0; i < frames; ++i) if (d[i] != (int16_t)(i * 7 + mark)) return false;
        return true;
    };
    baseCard();
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(take(1) >= 0);
    CHECK(strncmp(lib->items[0].name, "UNSAV", 5) != 0);
    bool there = false;
    CHECK(whole("Sample/REC/REC0001.wav", 1, there) && there);
    CHECK(problems(true) == 0);
    const sd::Image base = sd::copy();
    long bad = 0, unclean = 0, kept = 0, none = 0, stuck = 0;
    const long runs = sweep(base, [&] { new (lib) SampleLib; take(2); }, [&](long, int kind) {
        if (kind != 1 && problems(false)) ++unclean;
        if (!boot()) { ++bad; return; }
        bool t2 = false, t1 = false;
        if (!whole("Sample/REC/REC0001.wav", 1, t1) || !t1) ++bad;
        if (!whole("Sample/REC/REC0002.wav", 2, t2)) ++bad;
        ++(t2 ? kept : none);
        new (lib) SampleLib;
        if (take(3) < 0 || !strncmp(lib->items[0].name, "UNSAV", 5)) ++stuck;
    });
    printf("  takes, power cuts: %ld cuts, %ld saved, %ld not, %ld bad, %ld unclean, %ld could not record afterwards\n", runs, kept, none, bad, unclean, stuck);
    CHECK(bad == 0 && unclean == 0 && stuck == 0);

    // a folder with other capitals: the take goes into the card's Sample/Rec, and the key it was kept under finds it after a restart, when the index calls the folder Rec
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Rec") == FR_OK);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 1);
    const int taken = take(5);
    CHECK(taken >= 0 && strncmp(lib->items[taken].name, "UNSAV", 5) != 0);
    char key[48];
    lib->keyOf(taken, key, sizeof key);
    CHECK(strcmp(key, "REC/REC0001.wav") == 0);
    CHECK(boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 2);
    const int found = lib->find(key);
    char real[48];
    if (found >= 0) lib->keyOf(found, real, sizeof real);
    CHECK(found >= 0 && strcmp(real, "Rec/REC0001.wav") == 0);
    CHECK(strcmp(lib->cats[lib->items[found].cat], "REC") == 0);
    printf("  takes: a key with other capitals finds %s\n", real);

    {   // C11: a folder's TAGS.TXT, read a kilobyte at a time (a line cut at the edge waits for the rest); a sample it does not name keeps the folder's role
        baseCard();
        CHECK(boot());
        CHECK(f_mkdir("Sample/Keys") == FR_OK);
        FIL f;
        UINT n = 0;
        auto put = [&](const char* path, const std::string& body) {
            CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK && f_write(&f, body.data(), (UINT)body.size(), &n) == FR_OK && f_close(&f) == FR_OK);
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
        for (int i = 0; i < lib->count; ++i) tagsTxt += lib->items[i].path && strstr(lib->items[i].path, "TAGS") != nullptr;
        CHECK(indexed >= 3 && tagsTxt == 0);   // (TAGS.TXT is no sample)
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

    // a card that is refused: the take stays in memory, and the card is not touched
    baseCard();
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    const uint8_t* b = img + (size_t)part * 512;
    const uint32_t fat1 = part + FatAudit::r16(b + 14), size = FatAudit::r32(b + 36);
    for (uint32_t f = 0; f < 2; ++f) memcpy(img + (size_t)(fat1 + f * size) * 512 + 96, "\xff\xff\xff\x0f\x1a\0\0\0\x98\x35\0\0" "0011 Chorus Arp.PRS", 32);
    std::vector<uint8_t> before(img, img + (size_t)sd::sectors() * 512);
    CHECK(boot());
    new (lib) SampleLib;
    const int kept2 = take(4);
    CHECK(kept2 >= 0 && strncmp(lib->items[kept2].name, "UNSAV", 5) == 0);
    CHECK(board::card.lastSaveError() != 0);
    CHECK(board::card.writeProblem() != nullptr);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    printf("  takes: a refused card keeps the take in memory and is not written\n");

    // switched on with no card, takes made, then a card put in: the takes are written under names of their own, and load from their files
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
    CHECK(builtIn > 0 && sound == builtIn);   // (a song opened with no card in leaves the built-in drums playing)
    const int late = take(5), late2 = take(6);
    board::card.endLend();
    CHECK(late >= 0 && late2 >= 0 && !strncmp(lib->items[late].name, "UNSAV", 5) && !lib->items[late].path);
    const int16_t* audio = lib->items[late].data;
    const std::vector<int16_t> was(audio, audio + lib->items[late].length);
    CHECK(board::card.hasLateTakes(*lib) && !board::card.hasLateTakes(*lib, true));   // (no use trying again: the same slot, still empty)
    CHECK(board::card.keepLateTakes(*lib) == 2 && !strncmp(lib->items[late].name, "UNSAV", 5));
    pin(true);
    CHECK(loopFor(200) == 1 && board::card.hasLateTakes(*lib, true));
    CHECK(board::card.keepLateTakes(*lib) == 0 && !board::card.hasLateTakes(*lib));
    CHECK(!strncmp(lib->items[late].name, "REC", 3) && lib->items[late].path && lib->items[late2].path && strcmp(lib->items[late].path, lib->items[late2].path));
    project(1);
    pj->sounds[0].engine = core::unit::Sampler;
    pj->sounds[0].params[0] = (int16_t)late;
    board::card.loadProjectSamples(*lib, *pj);   // (empties the memory)
    CHECK(lib->items[late].data && lib->items[late].length == was.size() && !memcmp(lib->items[late].data, was.data(), was.size() * 2));
    CHECK(problems(true) == 0);
    printf("  takes: made with no card, on the card once it is back\n");
}

// World backdrops (V01): read at boot from MY FOLLY/BD/bdNNNNN.nbd into memory, in ascending id order, the bad ones skipped, nothing written,
// at most cap::kBackdrops. Blocks of backdrop size taken from the heap are counted (the board's SDRAM never gives one back).
static long gBigBlocks = 0;
static long gFirmwareBytes = -1;   // counted while >= 0: every byte taken, given back or not, as the board's bump heap sees it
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

// A song this build refuses (from before a step stored its pitch: the demo as main 6c324d2 wrote it) is still one of ours: its slot has its name, a load
// says no and leaves the song in memory, the next save there replaces it, and as the kept work it keeps nothing out.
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
    const std::vector<uint8_t> ff = backdropFile("fireflies"), sand = backdropFile("sandpile"), figures = backdropFile("pets_cast");
    CHECK(!ff.empty() && !sand.empty() && figures.size() > gfx::kBackdropHeader && figures.size() < ff.size());   // (stored without its blank rows)
    gfx::Backdrop want;
    CHECK(gfx::Backdrop::parse(ff.data(), ff.size(), want));
    std::vector<uint8_t> bad = sand;
    bad[5] = 15;         // claim 15 colours, whatever the art uses: then index 15 names none,
    bad.back() = 0xFF;   // which only the whole-file check finds
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/BD") == FR_OK);
    putFile("MY FOLLY/BD/bd00011.nbd", ff);
    putFile("MY FOLLY/BD/BD00014.NBD", sand);
    for (int i = 0; i < 5; ++i) {   // five that pass the header check and fail the whole file: one block between them
        char p[32];
        snprintf(p, sizeof p, "MY FOLLY/BD/bd%05d.nbd", 20 + i);
        putFile(p, bad);
    }
    putFile("MY FOLLY/BD/bd00030.nbd", std::vector<uint8_t>(ff.begin(), ff.begin() + 5000));   // cut short
    putFile("MY FOLLY/BD/bd00031.nbd", figures);   // rows left out: only a sheet of figures may
    putFile("MY FOLLY/BD/bd01011.nbd", figures);
    std::vector<uint8_t> small = figures;
    small[5] = 15;
    small.back() = 0xFF;
    putFile("MY FOLLY/BD/bd01012.nbd", bad);
    putFile("MY FOLLY/BD/bd01013.nbd", small);   // damaged, and shorter than the block it reads into: that keeps its size,
    putFile("MY FOLLY/BD/bd01014.nbd", ff);      // so a whole picture still fits it
    putFile("MY FOLLY/BD/bd00000.nbd", ff);   // kNoUnit names no world
    putFile("MY FOLLY/BD/bd70000.nbd", ff);   // past a 16-bit id
    putFile("MY FOLLY/BD/bd011.nbd", ff);     // the old three-digit name
    putFile("MY FOLLY/BD/notes.txt", ff);
    f_mount(nullptr, SDPath, 0);
    std::vector<uint8_t> before(sd::image(), sd::image() + (size_t)sd::sectors() * 512);
    CHECK(boot());
    sd::resetCounts();
    gfx::BackdropShelf shelf;
    gBigBlocks = 0;
    CHECK(board::card.loadBackdrops(shelf) == 4);
    CHECK(shelf.skipped == 9);
    CHECK(gBigBlocks == 4);   // one for each on the shelf: the seven damaged files shared two of theirs
    CHECK(shelf.world[0] == core::unit::Fireflies && shelf.world[1] == core::unit::Aftershock);
    const gfx::Backdrop* a = shelf.find(core::unit::Fireflies);
    CHECK(a && a->hash == want.hash && a->art == 3 && memcmp(a->px, ff.data() + gfx::kBackdropHeader, ff.size() - gfx::kBackdropHeader) == 0);
    CHECK(!shelf.find(20) && !shelf.find(30) && !shelf.find(31) && !shelf.find(core::kNoUnit));
    CHECK(shelf.find(core::unit::Fireflies + gfx::kCast) && shelf.bytes() == 2 * ff.size() + sand.size() + figures.size());
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    // more than the shelf holds, written highest id first: the lowest ids load, whatever the directory's order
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
    printf("  card: backdrops loaded at boot in id order (%zu bytes for 4), damaged and extra ones skipped and counted, nothing written\n",
           2 * ff.size() + sand.size() + figures.size());
}

// Kits (app/Kit.h, C07 #335): /MY FOLLY/KITS/*.KIT read into the bank at boot in name order, whatever the directory's; a damaged file, another
// kind of file and one past the bank are skipped; nothing is written.
static std::vector<uint8_t> kitBytes(const char* name, int pan) {
    struct : ByteSink {
        std::vector<uint8_t> b;
        bool write(const void* d, size_t n) override { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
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
    CHECK(!strcmp(bank.at(0).name, "ZED") && !strcmp(bank.at(1).name, "AMBER"));   // by file name: ZED.KIT sorts before amber.kit
    CHECK(bank.at(0).sounds[2].colour[engines::colour::PAN] == -200 && bank.at(1).sounds[2].colour[engines::colour::PAN] == 300 && bank.find("AMBER") == 1);
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    // more than the bank holds, written last name first: the first names load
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
    printf("  card: a full kit bank (%d) is %ld sectors read at start-up\n", cap::kKitBank, (long)sd::stats.sectorsRead);
    CHECK(sd::stats.sectorsRead < 20L * cap::kKitBank);   // (about 0.3 s at the card's 1.9 MB/s: a bigger bank must not make the start wait)
    // whose each kit is stays right to the end of the bank, whichever one goes
    bank.clear();
    while (Kit* k = bank.next()) {
        snprintf(k->name, sizeof k->name, "K%d", bank.count());
        bank.add(bank.count() % 3 == 0);
    }
    CHECK(bank.count() == cap::kKitBank && !bank.add(true));
    bank.remove(1);
    bank.remove(bank.count() - 1);
    for (int i = 0; i < bank.count(); ++i) CHECK(bank.own(i) == (atoi(bank.at(i).name + 1) % 3 == 0));
    // no folder: an empty bank
    baseCard();
    CHECK(boot());
    CHECK(readKits(bank, *lib, &skipped) == 0 && skipped == 0);
    // kept from the panel (W12): no folder yet, and the kit is on the card under its name, the player's own at the next start
    {
        Kit k;
        kitOf(*scratch, "My Kit 2", k);
        k.sounds[2].colour[engines::colour::PAN] = 150;
        CHECK(board::card.saveKit(k, *lib));
        k.sounds[2].colour[engines::colour::PAN] = -150;
        CHECK(board::card.saveKit(k, *lib));   // over itself
        static FATFS fs2;
        FILINFO fi;
        CHECK(f_stat("MY FOLLY/KITS/My Kit 2.KIT", &fi) == FR_OK && f_stat("MY FOLLY/KITS/KEEP.NEW", &fi) == FR_NO_FILE);
        f_mount(nullptr, SDPath, 0);
        CHECK(f_mount(&fs2, SDPath, 1) == FR_OK);
        putFile("MY FOLLY/KITS/COPIED.KIT", zed);   // (the test's own write: dated as the board dates, but its name is not its kit's)
        f_mount(nullptr, SDPath, 0);
        CHECK(boot());
        CHECK(readKits(bank, *lib, &skipped) == 2 && skipped == 0);
        const int mine = bank.find("My Kit 2"), theirs = bank.find("ZED");
        CHECK(mine >= 0 && theirs >= 0 && bank.own(mine) && !bank.own(theirs));
        CHECK(bank.at(mine).sounds[2].colour[engines::colour::PAN] == -150);
        Kit taken = bank.at(theirs);
        CHECK(bank.put(taken) < 0);            // a kit they did not keep is never replaced
        taken.name[0] = 'Q';
        CHECK(bank.put(taken) == 2 && bank.own(2) && bank.count() == 3);
        bank.remove(mine);
        CHECK(bank.count() == 2 && bank.find("My Kit 2") < 0 && bank.own(bank.find("QED")) && !bank.own(bank.find("ZED")));
        CHECK(board::card.deleteKit("My Kit 2"));
        CHECK(f_stat("MY FOLLY/KITS/My Kit 2.KIT", &fi) == FR_NO_FILE && f_stat("MY FOLLY/KITS/COPIED.KIT", &fi) == FR_OK);
        CHECK(board::card.deleteKit("My Kit 2"));   // gone already: gone
    }
    printf("  card: kits read at boot in name order (%zu bytes each), damaged, foreign and extra files skipped, nothing written\n", zed.size());
}

// A kit kept over the one of its name (issue 1532), the power cut after each of its sectors, and again during the next keep: the next start lists the
// kit, the old one or the new, beside the others, and the card takes another
static void testKitCuts() {
    static Kit mem[cap::kKitBank];
    static Kit kit;
    KitBank bank;
    bank.init(mem, cap::kKitBank);
    constexpr const char* kName = "My Longest Kit";   // (a name of more than one entry in its folder)
    kitOf(*scratch, kName, kit);
    const auto keep = [](int pan) {
        kit.sounds[2].colour[engines::colour::PAN] = (int16_t)pan;
        return board::card.saveKit(kit, *lib);
    };
    const auto pan = [&](int kits) {   // what the next start has under that name: 0, not all of the kits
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
        const long runs = sweep(base, [&] { keep(200); }, [&](long, int kind) {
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
        printf("  power cuts, a kit kept over itself, %d on the card: %ld cuts, %ld more during the next keep, %ld lost, %ld refused afterwards, %ld unclean\n", kits, runs, second, lost, refused, unclean);
        CHECK(lost == 0);
        CHECK(refused == 0);
        CHECK(unclean == 0);
        CHECK(boot() && board::card.deleteKit(kName) && pan(kits - 1) == 0 && problems(true) == 0);
    }
}

// A full sample cache (A13): the sample just picked goes where unused ones lay, and what the project uses stays where it is, untouched
static void testFullCache() {
    baseCard();
    CHECK(boot());
    CHECK(f_mkdir("Sample/Full") == FR_OK);
    constexpr uint32_t kFrames = 600000;
    const auto wav = [](const char* path, int16_t value, uint32_t frames) {
        std::vector<int16_t> b(22 + frames, value);
        uint8_t* h = (uint8_t*)b.data();
        const auto put = [&](int at, uint32_t v, int n) { for (int i = 0; i < n; ++i) h[at + i] = (uint8_t)(v >> (8 * i)); };
        memcpy(h, "RIFF", 4); put(4, 36 + frames * 2, 4); memcpy(h + 8, "WAVEfmt ", 8); put(16, 16, 4); put(20, 1, 2); put(22, 1, 2);
        put(24, 44100, 4); put(28, 88200, 4); put(32, 2, 2); put(34, 16, 2); memcpy(h + 36, "data", 4); put(40, frames * 2, 4);
        FIL f; UINT n = 0;
        CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK && f_write(&f, h, (UINT)(44 + frames * 2), &n) == FR_OK && n == 44 + frames * 2 && f_close(&f) == FR_OK);
    };
    wav("Sample/Full/A.wav", 1000, kFrames);
    wav("Sample/Full/B.wav", 2000, kFrames);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) >= 2);
    const int a = lib->find("Full/A.wav"), b = lib->find("Full/B.wav");
    CHECK(a >= 0 && b >= 0);
    const int first = lib->count;
    for (int i = 0; i < 8; ++i) lib->items[lib->count++] = lib->items[i & 1 ? b : a];   // eight samples, two files
    board::card.openPool();
    int n = 0;
    while (n < 8 && board::card.ensureLoaded(*lib, first + n) == board::Card::Load::Ok) ++n;
    CHECK(n >= 4 && n < 8);   // (as many as go in: the next is refused)
    makeNewProject(*pj);
    core::UnitId was = pj->sounds[0].engine;
    pj->sounds[0].engine = pj->sounds[1].engine = core::unit::Sampler;
    pj->sounds[0].params[0] = (int16_t)first;         // the project uses the first and the third
    pj->sounds[1].params[0] = (int16_t)(first + 2);
    const int16_t *kept0 = lib->items[first].data, *kept2 = lib->items[first + 2].data, *lo = nullptr, *hi = nullptr;
    CHECK(board::card.canEvict(*lib, *pj) && board::card.makeHole(*lib, *pj, lo, hi));
    CHECK(lo == kept0 + kFrames && hi == kept2 && !lib->items[first + 1].data && lib->items[first + 3].data);   // the second makes way, no other
    CHECK(board::card.ensureLoaded(*lib, first + n) == board::Card::Load::Ok && lib->items[first + n].data == lo);
    CHECK(lib->items[first].data == kept0 && lib->items[first + 2].data == kept2);
    const int16_t made = n & 1 ? 2000 : 1000;
    CHECK(kept0[0] == 1000 && kept0[kFrames - 1] == 1000 && kept2[0] == 1000 && lo[0] == made && lo[kFrames - 1] == made);
    {   // every sample the project's, and a gap between them: there is still room to make
        const int16_t* const gone = lib->items[first + 1].data;
        CHECK(!gone);
        for (int i = 0; i <= n; ++i) if (i > 2) lib->items[first + i].data = nullptr;
        CHECK(board::card.canEvict(*lib, *pj));
        for (int i = 3; i < n; ++i) lib->items[first + i].data = kept0 + (size_t)i * kFrames;
        lib->items[first + n].data = kept0 + kFrames;
    }
    {   // the lane still plays the sample it had while the new one is read, in pieces, into its hole: that one is not the hole
        const int next = lib->count++;
        lib->items[next] = lib->items[b];
        lib->items[next].data = nullptr;
        pj->sounds[1].params[0] = (int16_t)next;                   // was: the third
        lib->items[next].standIn = (uint16_t)(first + 2 + 1);
        using Load = board::Card::Load;
        CHECK(board::card.loadSome(*lib, next) == Load::Full && board::card.makeHole(*lib, *pj, lo, hi) && lo != kept2 && lib->items[first + 2].data == kept2);
        int pieces = 0;
        Load r;
        while ((r = board::card.loadSome(*lib, next)) == Load::More) { ++pieces; CHECK(!lib->items[next].data && lib->items[first + 2].data == kept2 && kept2[0] == 1000); }
        CHECK(r == Load::Ok && pieces > 2 && lib->items[next].data == lo && lo[0] == 2000 && lo[kFrames - 1] == 2000 && !lib->items[next].standIn);
        pj->sounds[1].params[0] = (int16_t)(first + 2);
        lib->items[next].data = nullptr;
    }
    // no gap long enough: the cache lifts, packs, and takes it at the end
    wav("Sample/Full/C.wav", 3000, kFrames * 2);
    lib->items[b].data = nullptr;
    const int c = lib->count++;
    lib->items[c] = lib->items[a];
    lib->items[c].data = nullptr;
    lib->items[c].path = "Full/C.wav";
    for (int i = 1; i < n; ++i) if (i % 2 == 0) pj->sounds[i].engine = core::unit::Sampler, pj->sounds[i].params[0] = (int16_t)(first + i);   // every second one is used
    pj->sounds[1].engine = was;
    CHECK(board::card.ensureLoaded(*lib, c) == board::Card::Load::Full && !board::card.makeHole(*lib, *pj, lo, hi));
    board::card.liftCache(*lib, *pj);
    CHECK(!lib->items[first].data && !lib->items[first + 2].data);
    board::card.packCache(*lib);
    CHECK(lib->items[first].data == kept0 && lib->items[first + 2].data == kept0 + kFrames && lib->items[first + 2].data[kFrames - 1] == 1000);
    CHECK(board::card.ensureLoaded(*lib, c) == board::Card::Load::Ok && lib->items[c].data[0] == 3000);
    printf("  full sample cache: a picked sample takes an unused one's place, the project's stay; packed only when no gap is long enough\n");
}

// Phrases (F05 #311): /PHRASES and one folder down, .MID by the folder's role (none: a drum split or a lead) and .PHR (a project file's
// phrases), sorted by path, ids from kCardPhraseId0 in that order; a damaged file and other files skipped; nothing written.
// the card's phrases after what `bank` holds, all at once: how many came
static int loadPhrases(app::PhraseBank& bank, app::Project& scratch, const app::SampleLib& lib, int key, int scale, int* skipped = nullptr) {
    const int was = bank.count();
    board::card.beginPhrases(bank);
    board::card.phrasesFor(bank, key, scale);
    while (board::card.phrasesLeft()) board::card.readPhrases(bank, scratch, lib);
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
    const std::vector<uint8_t> pads = smf::file(kDiv, {{{0, kBar, 57, 90, 0}, {0, kBar, 60, 90, 0}, {0, kBar, 64, 90, 0}, {kBar, kBar, 53, 90, 0}, {kBar, kBar, 57, 90, 0}, {kBar, kBar, 60, 90, 0}}});
    const std::vector<uint8_t> lead = smf::file(kDiv, {{{0, kStep, 69, 100, 0}, {(uint32_t)kStep * 4, kStep, 72, 90, 0}}});
    std::vector<smf::Note> beat;
    for (uint32_t s = 0; s < 16; s += 4) beat.push_back({s * kStep, kStep, 36, 110, 9});
    beat.push_back({(uint32_t)kStep * 2, kStep, 42, 60, 9});
    const std::vector<uint8_t> drums = smf::file(kDiv, {beat});
    struct : ByteSink {
        std::vector<uint8_t> b;
        bool write(const void* d, size_t n) override { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
    } sink;
    makeNewProject(*scratch);
    app::Phrase kept;
    memset(&kept, 0, sizeof kept);
    kept.id = 7;
    kept.kind = (uint8_t)app::Role::Arp;
    kept.len = 8;
    memcpy(kept.name, "KEPT", 5);
    for (int i = 0; i < kept.len; ++i) { app::freshStep(kept.steps[i], 20); app::setStepOn(kept.steps[i], true); app::setPhraseNotch(kept.steps[i], i); }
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
    CHECK(loadPhrases(bank, *scratch, *lib, 9, 2, &skipped) == 5);
    CHECK(skipped == 1);
    CHECK(bank.at(0).id == 1000 && bank.at(0).kind == (uint8_t)app::Role::Lead && !strcmp(bank.at(0).name, "B") && phraseNotch(bank.at(0).steps[4]) == 2);
    CHECK(bank.at(1).id == 1001 && bank.at(1).kind == (uint8_t)app::Role::Bass && !strcmp(bank.at(1).name, "LOW"));
    CHECK(bank.at(2).id == 1002 && bank.at(2).kind == (uint8_t)app::Role::Kick && bank.at(3).kind == (uint8_t)app::Role::Hat);
    CHECK(bank.at(4).id == 7 && bank.at(4).kind == (uint8_t)app::Role::Arp && !strcmp(bank.at(4).name, "KEPT") && phraseNotch(bank.at(4).steps[7]) == 7);
    CHECK(sd::stats.sectorsWritten == 0);
    CHECK(memcmp(before.data(), sd::image(), before.size()) == 0);
    // it runs at every project load, and the board's SDRAM heap gives nothing back: once the first read has its memory, no load takes more
    gFirmwareBytes = 0;
    for (int load = 0; load < 100; ++load) {
        bank.clear();
        CHECK(loadPhrases(bank, *scratch, *lib, load % 12, 2, &skipped) == 5);
    }
    CHECK(gFirmwareBytes == 0);
    gFirmwareBytes = -1;
    // the next song: what its key cannot change is not read again (#1661), and what is read comes a file a call and is what a first read gives, wherever a load cut the last one short
    const auto same = [&] {
        static app::Phrase freshMem[cap::kPhraseBank];
        static app::PhraseChords freshChords[cap::kPhraseBank];
        app::PhraseBank fresh;
        fresh.init(freshMem, cap::kPhraseBank, freshChords);
        CHECK(boot());
        loadPhrases(fresh, *scratch, *lib, 4, 1);
        return fresh.count() == bank.count() && !memcmp((const void*)freshMem, (const void*)mem, sizeof(app::Phrase) * (size_t)bank.count());
    };
    for (int cut = 0; cut <= 4; ++cut) {   // count-ok: its .MID files, one of them damaged, and the .PHR after them
        bank.clear();
        loadPhrases(bank, *scratch, *lib, 9, 2);
        sd::resetCounts();
        board::card.phrasesFor(bank, 9, 2);
        CHECK(!board::card.phrasesLeft() && bank.count() == 5 && sd::stats.sectorsRead == 0);
        board::card.phrasesFor(bank, 7, 2);
        CHECK(sd::stats.sectorsRead == 0 && bank.count() == 0);
        for (int i = 0; i < cut; ++i) board::card.readPhrases(bank, *scratch, *lib);
        board::card.phrasesFor(bank, 4, 1);
        int files = 0;
        while (board::card.phrasesLeft()) { board::card.readPhrases(bank, *scratch, *lib); ++files; }
        CHECK(files == 5 && board::card.phrasesSkipped() == 1 && same());
    }
    // the card started again: all of it is read again, once, after what the bank had before the card's
    bank.clear();
    CHECK(bank.add(kept));
    loadPhrases(bank, *scratch, *lib, 9, 2);
    CHECK(bank.count() == 6 && boot());
    board::card.phrasesFor(bank, 9, 2);
    CHECK(board::card.phrasesLeft() && bank.count() == 1);
    while (board::card.phrasesLeft()) board::card.readPhrases(bank, *scratch, *lib);
    CHECK(bank.count() == 6 && bank.at(5).id == 1004);
    // a .PHR phrase whose id the bank holds already gets a card id
    bank.clear();
    app::Phrase seven = kept;
    seven.kind = (uint8_t)app::Role::Kick;
    CHECK(bank.add(seven));
    CHECK(loadPhrases(bank, *scratch, *lib, 9, 2, &skipped) == 5 && bank.at(5).id == 1004 && bank.at(5).kind == (uint8_t)app::Role::Arp);
    // the controllers that learned a knob: a small text, made, rewritten shorter, read back (app/Learned.h)
    char text[32];
    CHECK(!board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text));
    CHECK(board::card.writeText("MY FOLLY/MIDI.TXT", "74 1 V 0 5 12\n75 1 M 0 0 0\n", 27) && board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text) && strlen(text) == 27);
    CHECK(board::card.writeText("MY FOLLY/MIDI.TXT", "", 0) && board::card.readIfPresent("MY FOLLY/MIDI.TXT", text, sizeof text) && !text[0]);
    // a chord part keeps its chords beside its phrase (M15); a phrase with none says so
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK && f_mkdir("PHRASES") == FR_OK);
    putFile("PHRASES/A.MID", lead);
    putFile("PHRASES/PADS.MID", pads);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    bank.clear();
    CHECK(loadPhrases(bank, *scratch, *lib, 9, 2, &skipped) == 2 && !bank.chordsOf(1000));
    const app::PhraseChords* pc = bank.chordsOf(1001);
    CHECK(pc && pc->length == 2 && pc->rate == 1 && pc->slots[0].degree == 0 && pc->slots[1].degree == 5);
    // no folder: nothing added
    baseCard();
    CHECK(boot());
    bank.clear();
    CHECK(loadPhrases(bank, *scratch, *lib, 0, 0, &skipped) == 0 && skipped == 0);
    printf("  card: phrases read at boot by path (.MID by folder role or drum split, .PHR), damaged and other files skipped, nothing written\n");
}

// The song kept while it plays, a piece a pass (release review A10). The power cut after each sector of it: the next start has it or the keep before
// it, whole. The other work of the card goes on between the pieces, and whoever needs the kept work's files gets them.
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
    board::card.checkSome(board::Card::kAllOfIt);   // as the start does
    CHECK(board::card.keepSome() == Keep::Idle);
    CHECK(keep(1, [] {}) == Keep::Done && resumed(p) == 1 && p.slot == 1);
    CHECK(keep(2, [] {}) == Keep::Done && resumed(p) == 2 && p.slot == 2 && p.edited);
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    CHECK(worst < 20);   // a piece of 8 sectors and what FatFs reads around it: no pass of the main loop waits for more (#1661)
    const long largest = worst;
    const sd::Image base = sd::copy();

    long older = 0, newer = 0, lost = 0, wrong = 0, unclean = 0, slotLost = 0;
    const long runs = sweep(base, [&] { board::card.checkSome(board::Card::kAllOfIt); resumed(p); keep(3, [] {}); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++lost; return; }
        WorkPlace q;
        const int m = resumed(q);
        if (m == 3) ++newer; else if (m == 2) ++older; else ++lost;
        if (m > 0 && q.slot != m) ++wrong;
        if (loaded(4) != 9) ++slotLost;
    });
    printf("  power cuts, a keep while playing: %ld cuts, %ld it, %ld the one before, %ld lost, %ld wrong place, %ld slots touched, %ld unclean; largest piece %ld sectors\n", runs, newer, older, lost, wrong, slotLost, unclean, largest);
    CHECK(older > 0 && newer > 0 && lost == 0 && wrong == 0 && slotLost == 0 && unclean == 0);

    // saves and looks at slots in between; the song edited meanwhile: what is kept is what was handed over
    sd::restore(base);
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    project(5);
    CHECK(board::card.beginKeep(*pj, {5, true}, *lib) && finish([] {}) == Keep::Failed);   // not the song this start loaded: only a stop may give it a slot
    CHECK(resumed(p) == 2);
    int n = 0;
    CHECK(keep(5, [&] {
        SlotInfo info;
        project(8);
        if (++n % 8 == 0) CHECK(board::card.saveSlot(6, *pj, *lib));
        else CHECK(board::card.slotInfo(4, info));
    }) == Keep::Done && n > 16 && resumed(p) == 5 && loaded(6) == 8);

    // let go at every point, by a STOP's own keep and by a load of the work: never a half file, never the older song for the newer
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

    // packed a piece a call as well (#1661): the same bytes on the card, whoever comes in between, and a song dropped half packed leaves the one before it
    const auto work = [] { WorkPlace at; int missing = 0; CHECK(board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded); return at; };
    project(9);
    CHECK(board::card.keepWork(*pj, {4, false}, *lib));
    work();
    const uint32_t crc = board::card.songCrc(*pj, *lib, nullptr);   // (made by hand: as a load gives it)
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
        if (at & 1) { board::card.packRest(); CHECK(!board::card.packing()); project(50); }
        else if (half) { const int p2 = resumed(p); CHECK(p2 == 8); continue; }
        else project(50);
        CHECK(finish([] {}) == Keep::Done);
        const WorkPlace is = work();
        CHECK(is.slot == 4 && !is.edited && board::card.songCrc(*pj, *lib, nullptr) == crc);
    }
    CHECK(halves > cap::kGrounds && wholes > 5);

    // the hands go on, a take is written and the Ground is another while it is packed: that song is another one (Panel::clean's copy is what is kept)
    const auto packs = [&](int m, auto between) {
        project(m);
        *scratch = *pj;
        Keep k = board::card.beginKeep(*scratch, {(int16_t)m, true}, *lib, true) ? Keep::More : Keep::Failed;
        while (k == Keep::More) { between(); k = board::card.keepSome(); }
        return k;
    };
    int hands = 0;
    CHECK(packs(9, [&] {
        ++hands;
        pj->bpm = (uint16_t)(70 + hands);
        Ground& g = pj->grounds[hands % kGrounds];
        g.lanes[hands % kLanes].len = (uint8_t)(1 + hands % 15);
        pj->sounds[hands % kSounds].params[0] += 1;
        g.bars = (uint8_t)(1 + hands % 2);
    }) == Keep::Done && hands > 30);
    CHECK(work().slot == 9 && board::card.songCrc(*pj, *lib, nullptr) == crc);

    // the power goes, in the packing or in the writing: the song before it, or this one
    sd::restore(base);
    long before = 0, after = 0, bad = 0;
    const long cuts = sweep(base, [&] { board::card.checkSome(board::Card::kAllOfIt); resumed(p); packs(3, [&] { ++pj->bpm; }); }, [&](long, int) {
        WorkPlace q;
        const int m = !problems(false) && boot() ? resumed(q) : -1;
        if (m == 3 && q.slot == 3) ++after; else if (m == 2 && q.slot == 2) ++before; else ++bad;
    });
    printf("  power cuts, a keep packed a part a pass: %ld cuts, %ld it, %ld the one before, %ld neither\n", cuts, after, before, bad);
    CHECK(before > 0 && after > 0 && bad == 0);
    sd::restore(base);
    CHECK(boot());
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(resumed(p) == 2);

    // a refused write, and the card pulled: it ends there, what was kept stays, and the next one works
    for (int fault = 0; fault < 2; ++fault) {
        CHECK(keep(1, [] {}) == Keep::Done);
        project(2);
        CHECK(board::card.beginKeep(*pj, {2, true}, *lib));
        for (int i = 0; i < n / 2; ++i) CHECK(board::card.keepSome() == Keep::More);
        if (fault) { pin(false); loopFor(200); } else sd::faults.writeRejected = 1;
        CHECK(finish([] {}) == Keep::Failed);
        sd::faults = sd::Faults{};
        pin(true);
        loopFor(200);
        project(3);
        CHECK(board::card.keepWork(*pj, {3, true}, *lib) && resumed(p) == 3);
    }
    CHECK(problems(false) == 0);
}

// Two crashes in a row: the kept song is copied where the next keep does not reach it (release review A9), whatever the power does meanwhile
// The card holds a song that was never saved, and the device is on another one: the card came in after the start, SHIFT was held, or it is another card.
static void testEarlierWork() {
    const auto works = [](int mark, bool edited = true) { project(mark); return board::card.keepWork(*pj, {(int16_t)(edited ? -1 : 0), edited}, *lib); };
    const auto resumes = [] { WorkPlace at; int missing = 0; return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1; };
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
    CHECK(loaded(0) == 9 && loaded(1) == 2 && loaded(2) == -1);   // in the first free slot, once
    CHECK(boot() && resumes() == 5);
    CHECK(works(6) && works(7) && loaded(2) == -1);   // loaded: it goes on from there
    pin(false);
    loopFor(200);
    pin(true);
    loopFor(200);
    CHECK(works(8) && works(9) && loaded(2) == -1);   // the same card back
    CHECK(works(10, false));
    CHECK(boot() && works(11) && works(12) && loaded(2) == -1);   // what a slot has as well needs no other
    for (int s = 2; s < kCardSlots; ++s) { project(s); CHECK(board::card.saveSlot(s, *pj, *lib)); }
    CHECK(boot() && works(13) && works(14) && board::card.news() == Toast::WorkNoSlot);   // every slot taken: it says so, and the song is in a file beside them
    FILINFO fi;
    CHECK(f_stat("MY FOLLY/KEPT.DBP", &fi) == FR_OK && fi.fsize > 0 && loaded(kCardSlots - 1) == kCardSlots - 1 && resumes() == 14);
    CHECK(problems(true) == 0);

    // the same line as a load draws (app::SongLoads::goes): a tape of the firmware's own that was only played with is let go, and a song of a slot stays beside that
    const auto keeps = [](int mark, WorkPlace at) { project(mark); return board::card.keepWork(*pj, at, *lib); };
    const auto left = [](int slot) { int missing = 0; return board::card.loadSlot(slot, *pj, *scratch, *lib, missing, true) ? pj->bpm - 60 : -1; };
    baseCard();
    CHECK(boot());
    for (int s : {0, 3}) { project(9 + s); CHECK(board::card.saveSlot(s, *pj, *lib)); }
    CHECK(keeps(1, {-5, true, false, true}) && boot() && keeps(2, {-5, true}) && loaded(1) == -1 && board::card.news() == Toast::None);
    CHECK(boot() && keeps(3, {3, true}) && loaded(1) == 2 && board::card.news() == Toast::WorkSetAside);
    CHECK(boot() && keeps(4, {3, false}) && loaded(2) == -1 && left(3) == 3 && loaded(3) == 12 && board::card.news() == Toast::WorkSetAside);
    // one that came of the saved song does not go over the changes that are there: a slot, or let go
    CHECK(keeps(7, {3, true, true, true}) && boot() && keeps(4, {3, false}) && loaded(2) == -1 && left(3) == 3 && board::card.news() == Toast::None);
    CHECK(keeps(7, {3, true, true}) && boot() && keeps(4, {3, false}) && loaded(2) == 7 && left(3) == 3 && board::card.news() == Toast::WorkSetAside);
    CHECK(board::card.deleteSlot(2));
    CHECK(keeps(5, {3, true}));
    strcpy(pj->name, "ANOTHER");   // (that row of this card has another song meanwhile)
    pj->bpm = 80;
    CHECK(board::card.saveSlot(3, *pj, *lib) && boot() && keeps(6, {0, false}) && loaded(2) == 5 && left(3) == -1);
    CHECK(problems(true) == 0);

    // whenever the power goes, the song is the kept one or in the slot
    baseCard();
    CHECK(boot() && works(1) && works(2) && boot());
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0;
    const long runs = sweep(base, [&] { works(3); works(4); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot() || (loaded(0) != 2 && resumes() != 2)) ++lost;
    });
    printf("  power cuts, an earlier song given a slot: %ld cuts, %ld lost, %ld unclean\n", runs, lost, unclean);
    CHECK(runs > 0 && lost == 0 && unclean == 0);
}

// A slot's song that a load left with changes (#1864): a piece a pass into two files of its own, taken in turn, beside the slot's, and good for as long as
// the slot holds the save it was made from. Whenever the power goes, each of the songs is the old one or the new one.
static void testLeft() {
    using Keep = board::Card::Keep;
    const auto start = [] { const bool up = boot(); board::card.checkSome(board::Card::kAllOfIt); return up; };
    const auto resumes = [] { WorkPlace at; int missing = 0; return board::card.loadWork(*pj, *scratch, *lib, at, missing) == board::Card::Work::Loaded ? pj->bpm - 60 : -1; };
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
    const auto leaves = [&](int slot, int m) { project(m); board::card.beginLeft(slot, *pj, *lib); project(50); rest(); return board::card.leftEnds(false); };
    const auto left = [](int slot) {
        int missing = 0;
        const bool there = board::card.hasLeft(slot), read = board::card.loadSlot(slot, *pj, *scratch, *lib, missing, true);
        CHECK(there == read);
        return read ? pj->bpm - 60 : -1;
    };
    baseCard();
    CHECK(start() && left(0) == -1);
    CHECK(leaves(0, 2) == Left::Failed && left(0) == -1);   // of an empty slot there is none
    for (int m : {8, 9}) { project(m); CHECK(board::card.saveSlot(0, *pj, *lib)); }
    CHECK(leaves(0, 2) == Left::Kept && left(0) == 2 && loaded(0) == 9);
    CHECK(worst < 20);   // (as a keep's: no pass of the main loop waits for more)
    long wrote = sd::stats.sectorsWritten;
    CHECK(leaves(0, 2) == Left::Same && sd::stats.sectorsWritten == wrote);
    CHECK(leaves(0, 3) == Left::Kept && leaves(0, 4) == Left::Kept && left(0) == 4 && loaded(0) == 9);
    CHECK(start() && left(0) == 4 && loaded(0) == 9);
    // copied a part a call from where it lies: the same file, whoever cuts the copying short
    int half = 0;
    for (int cut = 0; cut < 24; ++cut) {   // count-ok: past its last part
        project(cut % 2 ? 4 : 3);
        const std::unique_ptr<Project> stays(new Project(*pj));
        board::card.beginLeft(0, *stays, *lib, false, true);
        CHECK(board::card.packing() && board::card.leftEnds(false) == Left::OnItsWay);
        for (int i = 0; i < cut; ++i) board::card.keepSome();
        half += board::card.packing();
        if (cut % 3) { board::card.packRest(); makeNewProject(*stays); }
        CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == (cut % 2 ? 4 : 3) && loaded(0) == 9);
    }
    CHECK(half > 10 && half < 24);
    // the work wants the card meanwhile: playing it comes back later, at a stop what is left of the other is done first
    project(5);
    board::card.beginLeft(0, *pj, *lib);
    CHECK(board::card.keepSome() == Keep::More && board::card.leftGoes() && board::card.leftEnds(false) == Left::OnItsWay);
    project(6);
    CHECK(!board::card.beginKeep(*pj, {0, true}, *lib) && board::card.leftGoes());
    CHECK(board::card.keepWork(*pj, {0, true}, *lib) && !board::card.leftGoes() && board::card.leftEnds(false) == Left::Kept);
    CHECK(left(0) == 5 && resumes() == 6);
    // which of a tape's two songs the work came of is kept with it
    for (const app::WorkPlace at : {app::WorkPlace{0, false, true}, app::WorkPlace{0, true, true}, app::WorkPlace{0, true, false}}) {
        CHECK(board::card.keepWork(*pj, at, *lib));
        app::WorkPlace back;
        int missing = 0;
        CHECK(board::card.loadWork(*pj, *scratch, *lib, back, missing) == board::Card::Work::Loaded && pj->bpm - 60 == 6 && back.slot == 0 && back.edited == at.edited && back.apart == at.apart);
    }
    // at a card not looked at yet it waits for that, and nothing holds the panel; whoever can't wait has the check first
    for (int now = 0; now < 2; ++now) {
        CHECK(boot());
        project(5 + now);
        board::card.beginLeft(0, *pj, *lib);
        const long read = sd::stats.sectorsRead;
        for (int i = 0; i < 5; ++i) CHECK(board::card.keepSome() == Keep::Idle);   // count-ok: a few passes
        CHECK(sd::stats.sectorsRead == read && board::card.leftGoes());
        if (now) { CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == 6); continue; }
        while (board::card.checkSome()) {}
        CHECK(rest() != Keep::Failed && board::card.leftEnds(false) == Left::Same);
    }
    CHECK(boot());   // (its copying does not wait for the check)
    project(7);
    board::card.beginLeft(0, *pj, *lib, false, true);
    board::card.packRest();
    CHECK(!board::card.packing() && board::card.keepSome() == Keep::Idle && board::card.leftGoes());
    project(50);
    CHECK(board::card.leftEnds(true) == Left::Kept && left(0) == 7);
    CHECK(leaves(0, 5) == Left::Kept);
    // a refused write leaves the one before it
    project(7);
    board::card.beginLeft(0, *pj, *lib);
    while (board::card.leftGoes() && sd::stats.sectorsWritten == wrote) board::card.keepSome(), wrote = sd::stats.sectorsWritten;
    sd::faults.writeRejected = 1;
    CHECK(rest() == Keep::Failed && board::card.leftEnds(false) == Left::Failed);
    sd::faults = sd::Faults{};
    CHECK(start() && left(0) == 5);
    // a delete takes both, and UNDO of it (the same song into the empty slot) brings both back; another song there has neither
    CHECK(board::card.deleteSlot(0) && left(0) == -1 && loaded(0) == -1);
    project(9);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == 5 && loaded(0) == 9);
    CHECK(board::card.deleteSlot(0));
    project(10);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == -1 && loaded(0) == 10);
    // and a save makes one of the two, the very same song too
    CHECK(leaves(0, 11) == Left::Kept && left(0) == 11);
    project(10);
    CHECK(board::card.saveSlot(0, *pj, *lib) && left(0) == -1);
    CHECK(problems(true) == 0);

    // a song of no slot yet goes to an empty one, a piece a pass as well, and to no other
    const auto takes = [&](int slot, int m) { project(m); board::card.beginLeft(slot, *pj, *lib, true); project(50); rest(); return board::card.leftEnds(false); };
    CHECK(takes(1, 20) == Left::Kept && loaded(1) == 20 && left(1) == -1);
    CHECK(takes(1, 21) == Left::Failed && loaded(1) == 20);
    CHECK(worst < 25);   // (19, and up to 24 where a song's tag or its mark lies across a sector line, 32 file lengths in 512: both files of the slot are read again for it)
    project(20);
    CHECK(board::card.slotHas(1, *pj, *lib) && !board::card.slotHas(0, *pj, *lib) && !board::card.slotHas(2, *pj, *lib));
    CHECK(leaves(1, 22) == Left::Kept && left(1) == 22 && loaded(1) == 20);
    project(23);   // a save, a delete meanwhile: that song is in first
    board::card.beginLeft(2, *pj, *lib, true);
    CHECK(board::card.deleteSlot(2) && loaded(2) == -1 && !board::card.leftGoes());
    project(23);
    board::card.beginLeft(2, *pj, *lib, true);
    project(24);
    CHECK(board::card.saveSlot(2, *pj, *lib) && loaded(2) == 24 && !board::card.leftGoes());
    CHECK(problems(true) == 0);

    // what it costs: nothing before somebody asks, and one look at the folder where there is none
    baseCard();
    CHECK(start());
    for (int s = 0; s < kCardSlots; ++s) { project(s); CHECK(board::card.saveSlot(s, *pj, *lib)); }
    const auto reads = [&](auto&& what) { CHECK(start()); const long was = sd::stats.sectorsRead; what(); return sd::stats.sectorsRead - was; };
    const auto slots = [] { SlotInfo si; for (int s = 0; s < kCardSlots; ++s) CHECK(board::card.slotInfo(s, si)); };
    const auto both = [&] { SlotInfo si; for (int s = 0; s < kCardSlots; ++s) if (board::card.slotInfo(s, si)) board::card.hasLeft(s, si.save); };
    const auto bothOf = [&](long& a, long& b) { a = reads(slots); b = reads(both); };
    long slotsOnly, none, slotsOnly30, all;
    bothOf(slotsOnly, none);
    for (int s = 0; s < kCardSlots; ++s) CHECK(leaves(s, s + 1) == Left::Kept);
    bothOf(slotsOnly30, all);
    for (int s = 0; s < kCardSlots; ++s) CHECK(left(s) == s + 1 && loaded(s) == s);
    printf("  PROJECTS' thirty slots: %ld sectors read, %ld with a look for songs as they were left, %ld and %ld with thirty of those\n", slotsOnly, none, slotsOnly30, all);
    CHECK(none - slotsOnly < 20);

    // whenever the power goes: the load over a changed song, whose tape has an older change
    baseCard();
    CHECK(start());
    for (int m : {8, 9}) { project(m); CHECK(board::card.saveSlot(0, *pj, *lib)); }
    CHECK(leaves(0, 1) == Left::Kept);
    project(2);
    CHECK(board::card.keepWork(*pj, {0, true}, *lib));
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0, slot = 0, before = 0, after = 0;
    long runs = sweep(base, [&] { start(); resumes(); leaves(0, 2); project(3); board::card.keepWork(*pj, {4, false}, *lib); project(4); board::card.keepWork(*pj, {4, true}, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!boot()) { ++lost; return; }
        const int l = left(0), w = resumes();
        if (l == 1) ++before; else if (l == 2) ++after; else ++lost;
        if (l != 2 && w != 2) ++lost;
        if (loaded(0) != 9) ++slot;
    });
    printf("  power cuts, a load over a changed song: %ld cuts, %ld the older change, %ld the last one, %ld lost, %ld slots touched, %ld unclean\n", runs, before, after, lost, slot, unclean);
    CHECK(before > 0 && after > 0 && lost == 0 && slot == 0 && unclean == 0);

    // ... and a load over a song the player wrote and never saved: it is the kept work, or in its slot, whole
    long wrong = 0, only = 0;
    before = after = unclean = 0;
    baseCard();
    CHECK(start());
    project(9);
    CHECK(board::card.saveSlot(0, *pj, *lib));
    project(2);
    CHECK(board::card.keepWork(*pj, {-5, true}, *lib));
    const sd::Image fresh = sd::copy();
    runs = sweep(fresh, [&] { start(); resumes(); takes(1, 2); project(3); board::card.keepWork(*pj, {0, false}, *lib); project(4); board::card.keepWork(*pj, {0, true}, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        if (!start()) { ++wrong; return; }
        const int s = loaded(1), w = resumes();
        if (s == -1) ++before; else if (s == 2) ++after; else ++wrong;
        if (s != 2 && w != 2) ++wrong;
        if (s == 2 && w == 2) ++only;
        if (loaded(0) != 9) ++wrong;
        SlotInfo si;
        if (s == -1 && (board::card.slotInfo(1, si) || si.other || takes(1, 2) != Left::Kept)) ++wrong;   // (and the slot is as empty as it was)
    });
    printf("  power cuts, a load over a song of no slot: %ld cuts, %ld the kept work alone, %ld in its slot (%ld in both), %ld wrong, %ld unclean\n", runs, before, after, only, wrong, unclean);
    CHECK(before > 0 && after > 0 && wrong == 0 && unclean == 0);

    // ... and a save over a song with one: the save before with its change, or the new one alone
    wrong = before = after = unclean = 0;
    runs = sweep(base, [&] { start(); project(12); board::card.saveSlot(0, *pj, *lib); }, [&](long, int) {
        if (problems(false)) ++unclean;
        const bool up = boot();
        const int l = up ? left(0) : -2, s = up ? loaded(0) : -2;
        if (s == 9 && l == 1) ++before; else if (s == 12 && l == -1) ++after; else ++wrong;
    });
    printf("  power cuts, a save over it: %ld cuts, %ld as before, %ld saved, %ld wrong, %ld unclean\n", runs, before, after, wrong, unclean);
    CHECK(before > 0 && after > 0 && wrong == 0 && unclean == 0);
}

static void testWorkSetAside() {
    baseCard();
    CHECK(boot());
    CHECK(!board::card.copyWorkAside());   // nothing kept yet
    for (int m = 1; m <= 2; ++m) { project(m); CHECK(board::card.keepWork(*pj, {0, true}, *lib)); }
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
    for (int m = 3; m <= 4; ++m) { project(m); CHECK(board::card.keepWork(*pj, {0, true}, *lib)); }
    CHECK(bpmOf("MY FOLLY/CRASH.DBP") == 2);
    CHECK(board::card.copyWorkAside() && bpmOf("MY FOLLY/CRASH.DBP") == 4);   // over the one from before
    const sd::Image base = sd::copy();
    long lost = 0, unclean = 0;
    const long runs = sweep(base, [] { board::card.copyWorkAside(); }, [&](long, int) {
        if (problems(false)) ++unclean;
        WorkPlace at;
        int missing = 0;
        if (!boot() || board::card.loadWork(*pj, *scratch, *lib, at, missing) != board::Card::Work::Loaded || pj->bpm != 64) ++lost;
    });
    printf("  power cuts, the song set aside: %ld cuts, %ld lost, %ld unclean\n", runs, lost, unclean);
    CHECK(runs > 0 && lost == 0 && unclean == 0);
}

// A sample read while someone plays comes in pieces, a few ms a call, and the keys are polled between them (release review A8). It is the same audio as one
// read whole, whatever else the main loop does with the card meanwhile, and nothing is half published when the read is let go.
static void testReadsInPieces() {
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    constexpr uint32_t kFrames = 240000;   // 5 s, stereo, 16 bit: 960 KB
    const auto wav = [](uint32_t frames, int mark) {
        std::vector<uint8_t> v(44 + (size_t)frames * 4);
        const auto w32 = [&](size_t at, uint32_t x) { for (int k = 0; k < 4; ++k) v[at + k] = (uint8_t)(x >> (8 * k)); };
        memcpy(&v[0], "RIFF", 4); w32(4, (uint32_t)v.size() - 8); memcpy(&v[8], "WAVEfmt ", 8); w32(16, 16);
        v[20] = 1; v[22] = 2; w32(24, 48000); w32(28, 192000); v[32] = 4; v[34] = 16; memcpy(&v[36], "data", 4); w32(40, frames * 4);
        for (uint32_t i = 0; i < frames * 2; ++i) { const int16_t x = (int16_t)(i * 7 + mark); memcpy(&v[44 + i * 2], &x, 2); }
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
    const auto item = [&](const char* name) { for (int i = 0; i < own.count; ++i) if (!strcmp(own.items[i].name, name)) return i; return -1; };
    const int big = item("Long"), other = item("Other");
    CHECK(big >= 0 && other >= 0);
    if (big < 0 || other < 0) return;
    const auto good = [&](int i, int mark) {
        const SampleItem& it = own.items[i];
        if (!it.data) return false;
        for (uint32_t f = 0; f < it.length; ++f) if (it.data[f] != (int16_t)(((int16_t)(f * 14 + mark) + (int16_t)(f * 14 + 7 + mark)) / 2)) return false;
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
            if (r == Load::More) CHECK((!own.items[i].data || own.items[i].partial) && board::card.reading());   // (a preview plays until the whole is there)
            between();
        } while (r == Load::More);
        return r;
    };
    sd::resetCounts();
    CHECK(whole(false, big, [] {}) == Load::Ok && good(big, 1) && own.items[big].length == kFrames);
    CHECK(!board::card.reading());
    CHECK(calls > 20 && worst * 10 < sd::stats.sectorsRead);
    printf("  card: a 960 KB sample read in %ld pieces, the largest %ld of %ld sectors\n", calls, worst, sd::stats.sectorsRead);

    // with saves, looks at slots and the main loop's own poll in between, and the open bank pack and an export beside it
    board::card.loadProjectSamples(own, *pj);
    CHECK(!own.items[big].data);
    int k = 0;
    project(1);
    CHECK(whole(false, big, [&] {
        SlotInfo info;
        if (++k % 16 == 0) CHECK(board::card.saveSlot(0, *pj, *lib));
        else if (k % 4 == 0) CHECK(k < 16 || board::card.slotInfo(0, info));
        board::card.poll();
    }) == Load::Ok && good(big, 1));

    // let go for another sample, for a preview, for a recording: what is asked for next is right
    board::card.loadProjectSamples(own, *pj);
    CHECK(board::card.loadSome(own, big) == Load::More);
    CHECK(whole(false, other, [] {}) == Load::Ok && good(other, 99) && !own.items[big].data);
    CHECK(board::card.loadSome(own, big) == Load::More);
    CHECK(whole(true, big, [] {}) == Load::Ok && good(big, 1) && own.items[big].partial && own.items[big].length == 144000);
    CHECK(whole(false, big, [] {}) == Load::Ok && good(big, 1) && good(other, 99) && !own.items[big].partial);
    board::card.loadProjectSamples(own, *pj);
    CHECK(board::card.loadSome(own, big) == Load::More);
    size_t room = 0;
    CHECK(board::card.lendPool(room) != nullptr && !board::card.reading());
    CHECK(board::card.loadSome(own, big) == Load::Full);
    board::card.endLend();
    CHECK(board::card.ensureLoaded(own, big) == Load::Ok && good(big, 1));

    // the card pulled half way: not a bad file, and read from the top when it is back; the same after a fault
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
    if (r == Load::NoCard) r = board::card.ensureLoaded(own, big);   // (the volume it was opened on is gone: asked again)
    else if (r == Load::More) r = board::card.ensureLoaded(own, big);
    CHECK(r == Load::Ok && good(big, 1) && good(other, 99) == (own.items[other].data != nullptr));
    printf("  card: a read in pieces survives saves, a preview, a recording, a pull and a fault\n");
}

// Everything the main loop asks of a card after start-up takes no memory: the board's heap is sealed by then (memory/SdramHeap.h). The start is main()'s,
// with the card out, so what a card needs has to be there before the card is.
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
    loadPhrases(bank, *scratch, *lib, 0, 0);
    CHECK(presetSave(rec, -1, id) == PresetSave::Ok);
    sd::faults.writeRejected = 2;
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    sd::faults.writeRejected = -1;
    CHECK(board::card.saveSlot(0, *pj, *lib) && board::card.deleteSlot(0));
    CHECK(board::card.exportOpen("Export/A", "B.wav") && board::card.exportWrite(mem, 100) && board::card.exportRewrite(0, mem, 44) && board::card.exportClose(true));
    CHECK(gFirmwareBytes == 0);
    gFirmwareBytes = -1;
    printf("  card: a session with a late card, a fault, saves, loads and an export takes no memory\n");
}

// A board session's log (PR 701: K7's card soak ended, the ordinary diagnostics rewrote NEMDIAG.TXT, and nine runs were gone). The real board/Session.cpp
// plays K7's table, a restart after each run, with a diagnostics write in every run as a soak's end makes one.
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
    CHECK(f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK && f_write(&f, text, (UINT)strlen(text), &n) == FR_OK && f_close(&f) == FR_OK);
}
static std::string diagText() {
    static char t[4096];
    return board::card.readIfPresent("NEMDIAG.TXT", t, sizeof t) ? t : "(no file)";
}
static void testSessionLog() {
    constexpr int kHung = 4;   // this run never finishes: the power goes, and the next start skips it
    baseCard();
    CHECK(boot());
    putText("NEMRUN.TXT", "K21");
    std::string want;
    int index = 0, count = 0, starts = 0;
    bool done = false;
    while (starts < 60) {   // (more starts than runs: a session that never ends is a failure below)
        CHECK(boot());
        const board::SessionRun* run = board::sessionBegin(index, count, done);
        ++starts;
        if (index == kHung + 1) want += "\r\n=== K21 run 5/" + std::to_string(count) + " did not finish (hang or power cut): skipped\r\n";
        CHECK(board::sessionActive());
        const std::string mid = "status " + std::to_string(starts) + "\r\n", block = "block " + std::to_string(index) + "\r\n";
        CHECK(board::writeDiag(mid.data(), mid.size()));
        want += mid;
        if (!run) break;
        if (index == kHung) continue;
        want += block;
        bool restarted = false;
        try { board::sessionFinish(index, block.data(), block.size()); } catch (const Restart&) { restarted = true; }
        CHECK(restarted);
    }
    CHECK(done && count > kHung + 1 && starts == count + 1);   // the start after the last run too: it says K21 DONE, and keeps the log
    CHECK(diagText() == want);
    // without a session the ordinary diagnostics replace the file, and never make one
    CHECK(f_unlink("NEMRUN.TXT") == FR_OK);
    CHECK(boot());
    CHECK(!board::sessionBegin(index, count, done) && !done && !board::sessionActive());
    CHECK(board::writeDiag("now\r\n", 5) && diagText() == "now\r\n");
    CHECK(f_unlink("NEMDIAG.TXT") == FR_OK);
    CHECK(!board::writeDiag("now\r\n", 5) && diagText() == "(no file)");
    printf("  session log: %d starts, every run's block kept\n", starts);
}

// Each build of a card that compares several hands over to the next one there, once: the bin goes to the root, and NEMRUN.TXT names its runs.
// The card's next build: K21 is followed by K21B, and that by a release. What waits in _next is installed, what was left off the card is passed over
static void testSessionNextBuild() {
    for (const bool waits : {true, false}) {
        baseCard();
        CHECK(boot());
        CHECK(f_mkdir("_next") == FR_OK);
        if (waits) putText("_next/Drumboy_Pro_Fw_K21B.bin", "second");
        putText("NEMRUN.TXT", "K21");
        int index = 0, count = 0;
        bool done = false;
        CHECK(board::sessionBegin(index, count, done) && std::string(board::sessionId()) == "K21");
        try { board::sessionFinish(count - 1, "end\r\n", 5); } catch (const Restart&) {}
        char t[48] = "";
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) && std::string(t).rfind(waits ? "K21B\r\n" : "K21 done", 0) == 0);
        CHECK(board::card.readIfPresent("Drumboy_Pro_Fw_K21B.bin", t, sizeof t) == waits);
        CHECK(!board::card.readIfPresent("_next/Drumboy_Pro_Fw_K21B.bin", t, sizeof t));
        const board::SessionRun* r = board::sessionBegin(index, count, done);
        CHECK(waits ? r && !(r->load & board::LoadByHand) && std::string(board::sessionId()) == "K21B" : !r && done);
        if (!waits) continue;
        try { board::sessionFinish(count - 1, "end\r\n", 5); } catch (const Restart&) {}   // no release on this card: it ends there
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) && std::string(t).rfind("K21B done", 0) == 0);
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
// A run of hands at random (K16) plays, saves and deletes in a folder of its own: what the player has is byte for byte as it was. Any other run has the player's.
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
    const auto homeAt = [&](const char* run) { putText("NEMRUN.TXT", run); CHECK(boot()); board::sessionHome(); return std::string(board::ownPath("")); };
    CHECK(homeAt("K16 next=0") == "MY FOLLY/");
    CHECK(homeAt("K21 next=1") == "MY FOLLY/");
    CHECK(homeAt("K21 next=0") == "MY FOLLY/");
    CHECK(homeAt("K21 next=18") == std::string(board::kHandsHome) + "/");
    CHECK(homeAt("K21 next=3") == std::string(board::kHandsHome) + "/");   // (it saves songs)
    CHECK(homeAt("K16 next=12") == std::string(board::kHandsHome) + "/");
    app::SlotInfo si;
    CHECK(!board::card.slotInfo(1, si));   // the player's songs are not on offer
    pj->bpm = 77;
    CHECK(board::card.saveSlot(1, *pj, *lib) && board::card.saveSlot(1, *pj, *lib) && board::card.slotInfo(1, si) && board::card.deleteSlot(1));
    CHECK(boot() && std::string(board::ownPath("")) == std::string(board::kHandsHome) + "/");   // the card started again in the middle of a run
    CHECK(fileBytes(path) == mine);
    board::playIn(nullptr);
    CHECK(boot() && board::card.slotInfo(1, si) && f_unlink("NEMRUN.TXT") == FR_OK);
    delete lib;
    delete pj;
}

// A few builds, and last a release to play on. That one writes NEMDIAG.TXT over at every STOP, so the session's log goes by another name first.
static void testSessionLeavesARelease(const std::vector<std::string>& builds) {   // as the card holds them: the first from the root, the rest from _next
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
        try { board::sessionFinish(count - 1, "end\r\n", 5); } catch (const Restart&) {}
        log += "end\r\n";
        CHECK(board::card.readIfPresent("NEMRUN.TXT", t, sizeof t) && std::string(t) == builds[b] + "\r\n");
    }
    CHECK(board::card.readIfPresent("Drumboy_Pro_Fw_PLAY.bin", t, sizeof t));
    CHECK(board::card.readIfPresent("NEMDIAG_CARD.TXT", t, sizeof t) && std::string(t).rfind(log, 0) == 0);
    CHECK(!board::sessionBegin(index, count, done) && !done && !board::sessionActive());   // PLAY is no session
    CHECK(board::writeDiag("now\r\n", 5) && diagText() == "now\r\n");
    for (const char* f : {"NEMRUN.TXT", "NEMDIAG.TXT", "NEMDIAG_CARD.TXT"}) CHECK(f_unlink(f) == FR_OK);
}

// K21 begins with the cables, which nobody presses anything for, then a person's run: a power cut brings that one back as often as it comes, and the next starts only when they end it.
static void testHandsComeAfterTheCables() {
    baseCard();
    CHECK(boot());
    putText("NEMRUN.TXT", "K21");
    putText("NEMDIAG.TXT", "");
    int index = -1, count = 0;
    bool done = false;
    const board::SessionRun* r = board::sessionBegin(index, count, done);
    CHECK(r && index == 0 && r->parts == board::SessionParts::Cables && !(r->load & board::LoadByHand));
    try { board::sessionFinish(index, "", 0); } catch (const Restart&) {}
    for (int start = 0; start < 3; ++start) {   // count-ok: the first, and two after a power cut
        r = board::sessionBegin(index, count, done);
        CHECK(r && index == 1 && (r->load & board::LoadByHand) && r->secs > 0);
    }
    CHECK(diagText().empty());   // nothing was skipped
    try { board::sessionFinish(index, "end\r\n", 5); } catch (const Restart&) {}
    while ((r = board::sessionBegin(index, count, done))) {
        CHECK(index > 1 && !(r->load & board::LoadByHand));   // the rest needs nobody
        try { board::sessionFinish(index, "end\r\n", 5); } catch (const Restart&) {}
    }
    CHECK(done);
    for (const char* f : {"NEMRUN.TXT", "NEMDIAG.TXT"}) CHECK(f_unlink(f) == FR_OK);
}

// A card with three samples more than the list holds: every place is filled, the list is sorted and each sample is found by its name, and the three
// are counted for the player (main.cpp says so at start-up).
static void testFullSampleList() {
    baseCard();
    CHECK(boot());
    SampleLib* lib = new SampleLib;
    const int had = board::card.indexSamples(*lib);   // (baseCard's own)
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
    CHECK(board::card.indexSamples(*lib) == kMaxSamples && lib->count == kMaxSamples);
    CHECK(board::card.samplesIgnored() == had + kFiles - kMaxSamples);
    int lost = 0, unsorted = 0;
    for (int i = 0; i < lib->count; ++i) {
        lost += lib->find(lib->items[i].path) != i;
        unsorted += i > 0 && strcmp(lib->items[i - 1].path, lib->items[i].path) >= 0;
    }
    CHECK(lost == 0 && unsorted == 0);
    printf("  a full list: %d samples, %d told as ignored, %ld sectors read\n", lib->count, board::card.samplesIgnored(), (long)sd::stats.sectorsRead);
    delete lib;
}

// A stranger's own samples (#2029): folders in folders, files in no folder, long names, names that read alike when cut, any capitals. Each is in the list
// under its own folder's name, opens, and is found by the name a song keeps; what has no place is counted.
static void testStrangersSamples() {
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    std::vector<uint8_t> wav = {'R', 'I', 'F', 'F', 236, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0,
                                0x80, 0xBB, 0, 0, 0, 0x77, 1, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 200, 0, 0, 0};
    wav.resize(44 + 200, 7);
    const std::string longName(100, 'x');
    const struct { const char* folder; const char* file; const char* cat; int role; } kFiles[] = {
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
    putFile("Sample/Drum Machine 909/TAGS.TXT", {'B', 'o', 'o', 'm', '.', 'w', 'a', 'v', '\t', 'K', 'I', 'C', 'K', '\n'});
    // a way of more than 255 letters: the file too far down, then the folder below it
    CHECK(f_mkdir(("Sample/" + longName + "/" + longName).c_str()) == FR_OK);
    putFile(("Sample/" + longName + "/" + longName + "/" + longName + ".wav").c_str(), wav);
    CHECK(f_mkdir(("Sample/" + longName + "/" + longName + "/" + longName).c_str()) == FR_OK);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    new (lib) SampleLib;
    int listed = 0;
    CHECK(board::card.indexSamples(*lib) == 12);   // (and baseCard's own)
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1 && lib->foldersInMore() == 0);
    board::card.openPool();
    for (const auto& k : kFiles) {
        const std::string key = std::string(k.folder) + (*k.folder ? "/" : "") + k.file;
        const int i = lib->find(key.c_str());
        CHECK((i >= 0) == (k.cat != nullptr));
        if (i < 0 || !k.cat) continue;
        ++listed;
        if (strcmp(lib->cats[lib->items[i].cat], k.cat)) printf("  %s is in %s\n", key.c_str(), lib->cats[lib->items[i].cat]);
        CHECK(!strcmp(lib->cats[lib->items[i].cat], k.cat));
        CHECK(lib->items[i].role == (strstr(k.folder, "Machine 909") ? (int)Role::Kick : k.role));   // (its TAGS.TXT)
        CHECK(board::card.ensureLoaded(*lib, i) == board::Card::Load::Ok && lib->items[i].length == 100);
    }
    CHECK(listed == 11);
    for (int c = 2; c < lib->catCount; ++c) CHECK(strcmp(lib->cats[c - 1], lib->cats[c]) < 0);
    for (int c = 1; c < lib->catCount; ++c) CHECK(strcmp(lib->cats[c], "PACK") && strcmp(lib->cats[c], "PAPERS"));   // (nothing of their own in them)

    // the card comes back with more on it: that goes to the end, so every number stays, and what the list has is not in it twice
    const int had = lib->count;
    std::vector<std::string> paths;
    for (int i = 0; i < had; ++i) paths.push_back(lib->items[i].path);
    const std::string take = "Field recording at the lake take ";
    for (const char* d : {"Sample/Rec", "Sample/Lake", "Sample/Lake/Night"}) CHECK(f_mkdir(d) == FR_OK);
    putFile("Sample/Rec/REC0001.wav", wav);
    strcpy(lib->items[had].name, "REC0001");   // (a take kept since the start: REC/ whatever the card calls the folder)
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
    const int one = lib->find(("Lake/" + take + "1.wav").c_str()), two = lib->find(("Lake/Night/" + take + "2.wav").c_str()), late = lib->find("Pack/Drums/Snares/Late.wav");
    CHECK(one > had && two > had && late > had);
    if (one > had && two > had && late > had) {
        CHECK(!strcmp(lib->items[one].name, "Field re~e take 1") && !strcmp(lib->items[two].name, "Field re~e take 2"));
        CHECK(!strcmp(lib->cats[lib->items[late].cat], "SNARES") && lib->items[late].role == (int)Role::Snare && !strcmp(lib->cats[lib->items[two].cat], "NIGHT"));
        for (const int i : {one, two, late}) CHECK(board::card.ensureLoaded(*lib, i) == board::Card::Load::Ok);
    }
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1);   // (counted afresh)
    CHECK(board::card.indexNew(*lib) == 0);
    CHECK(board::card.samplesIgnored() == 1 && board::card.foldersIgnored() == 1);

    // switched on with no card, then one put in: its samples are listed, sorted as at a start
    pin(false);
    CHECK(!boot());
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 0 && board::card.indexNew(*lib) == 0);
    pin(true);
    CHECK(loopFor(3000) == 1);
    CHECK(board::card.indexNew(*lib) == 16 && lib->sortedEnd == 16);

    // more folders than places: the last share MORE, and a take still has REC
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
    CHECK(!strcmp(lib->cats[more], "MORE") && lib->foldersInMore() == lib->catSize(more) && lib->catSize(more) == kFolders + 1 - (more - 1));
    int wrong = 0;
    for (int i = 0; i < lib->count; ++i) {
        const char* cat = lib->cats[lib->items[i].cat];
        wrong += strcmp(cat, "MORE") && strcmp(cat, "KICK") && strncmp(cat + 4, lib->items[i].path + 4, 3);
    }
    CHECK(wrong == 0);
    CHECK(!strcmp(lib->cats[lib->addCategory("REC")], "REC"));
    new (lib) SampleLib;
}

// What the main loop reads in one pass, on a card with as many presets as one is sold with: the engines' own files, which the kits' alternates name, and
// others up to 440. In sectors, because time is the card's own (the board read some 12 sectors a millisecond).
static void testReadsOnePass() {
    constexpr int kShipped = 440;
    constexpr long kOnePass = 115;   // sectors: one search of a folder of that size, on this card of one-sector clusters. A sold card (64) needs half: some 5 ms
    baseCard();
    static FATFS fs;
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    CHECK(f_mkdir("MY FOLLY/KITS") == FR_OK);
    const auto file = [](const std::filesystem::path& p) { std::ifstream in(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {}); };
    putFile("MY FOLLY/KITS/ALTS.TXT", file(DBOY_KIT_ALTS));
    std::vector<std::filesystem::path> own;
    for (const auto& e : std::filesystem::directory_iterator(DBOY_ENGINE_PRESETS)) if (e.path().extension() == ".PRS") own.push_back(e.path());
    std::sort(own.begin(), own.end());
    int files = 40;   // (baseCard's; count-ok: its loop)
    for (const auto& p : own) { putFile(("MY FOLLY/PRESETS/" + p.filename().string()).c_str(), file(p)); ++files; }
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

    // the library: a start reads every file, a keep at STOP leaves the index, and the next start reads that
    const auto reads = [] { return (long)sd::stats.sectorsRead; };
    sd::resetCounts();
    CHECK(boot());
    const long without = reads();
    CHECK(presetCount() >= kShipped);
    CHECK(sd::stats.sectorsWritten == 0);
    finishedSong(*pj);
    board::card.checkSome(board::Card::kAllOfIt);
    CHECK(board::card.keepWork(*pj, WorkPlace{kNoSlot, true}, *lib));
    presetsWriteIndex();   // (what the board does after a keep: board/BoardServices.cpp keepWork)
    CHECK(boot());
    sd::resetCounts();
    presetsForget();
    presetsOpen(board::card.presets());
    const long with = reads();
    CHECK(with < without / 8);

    // a kit lands while the song plays: a file a pass, and the same sounds in the end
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
        for (int i = 0; i < held.size() && i < whole.size(); ++i) CHECK(heldMem[i].id == wholeMem[i].id && heldMem[i].role == wholeMem[i].role);
        CHECK(!held.step(*pj, alts) && held.size() == whole.size());   // nothing more to do, and it stays
    }
    CHECK(worst <= kOnePass);
    CHECK(most > 5 * worst);   // (that much used to be one pass)

    // the card out as a kit lands, and back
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
    // ... and one that has it all is not read again for a card pulled and put back
    held.cardBack();
    CHECK(!held.stale(*pj));
    printf("  a card of %d presets: the list %ld sectors from the files, %ld from the index a keep leaves; a kit's alternates %ld at most in a pass of %ld\n", files, without, with, worst, most);
}

// An update (docs/INSTALL.txt): the player's card, with what an older release laid out among their files, gets a /FOLLY. Everything of the release's
// comes from /FOLLY, once, what is the player's is all still there, and nothing is ever written into /FOLLY.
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
            bool write(const void* d, size_t n) override { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
        } sink;
        makeNewProject(*scratch);
        app::Phrase ph;
        memset(&ph, 0, sizeof ph);
        ph.id = (uint16_t)id;
        ph.kind = (uint8_t)app::Role::Lead;
        ph.len = 8;
        strcpy(ph.name, name);
        for (int i = 0; i < ph.len; ++i) { app::freshStep(ph.steps[i], 20); app::setStepOn(ph.steps[i], true); }
        CHECK(app::keepPhrase(*scratch, ph) == 0 && writeProject(*scratch, sink));
        return sink.b;
    };
    const auto tone = [](uint8_t v) {   // a mono 16-bit WAV, every byte of its audio `v`
        constexpr uint8_t kHead[] = {'R','I','F','F', 0,0,0,0, 'W','A','V','E','f','m','t',' ', 16,0,0,0, 1,0, 1,0, 0x44,0xAC,0,0, 0x88,0x58,1,0, 2,0, 16,0, 'd','a','t','a', 0xD0,7,0,0};
        std::vector<uint8_t> b(sizeof kHead + 2000, v);   // (0x7D0: the 2,000 bytes)
        memcpy(b.data(), kHead, sizeof kHead);
        return b;
    };
    const std::vector<uint8_t> wav = tone(0x33), ff = backdropFile("fireflies"), sand = backdropFile("sandpile");
    const auto fromComputer = [&](const char* at) {   // a computer dates its files; every file the board writes has FatFs's one date
        static FIL f;
        CHECK(f_open(&f, at, FA_READ) == FR_OK);
        const size_t entry = (size_t)(f.dir_ptr - fs.win);
        for (uint8_t* sec : {sd::image() + (size_t)f.dir_sect * 512, fs.winsect == f.dir_sect ? (uint8_t*)fs.win : nullptr})
            if (sec) { sec[entry + 22] = 0x40; sec[entry + 23] = 0x51; }   // the time of day it was written: 10:10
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
    // the older release's files (baseCard's presets 100-139 among them) and the player's own, in the same folders
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (int i = 0; i < 40; ++i) fromComputer(("MY FOLLY/PRESETS/" + prs(100 + i, ("Preset " + std::to_string(i)).c_str()).first).c_str());   // count-ok: baseCard's presets
    const auto over = prs(105, "Preset 5"), kick = prs(1500, "Copied Kick");
    put("MY FOLLY/PRESETS/" + over.first, prs(105, "Mine Over 5").second, true);   // an older build let the player save over a library sound
    put("MY FOLLY/PRESETS/808 Kick.PRS", kick.second);                             // one they copied on, whose name starts with a number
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
    CHECK(presetCount() == kCardPresets + 2);   // without a /FOLLY the card is as it was
    project(3);
    CHECK(board::card.saveSlot(4, *pj, *lib));

    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    const auto same = prs(100, "Preset 0"), added = prs(150, "Added");
    std::vector<uint8_t> newer = prs(100, "Preset 0 B").second;
    put("FOLLY/PRESETS/" + same.first, newer);   // the same file name as the old one's, another sound
    put("FOLLY/PRESETS/" + added.first, added.second);
    put("FOLLY/PRESETS/" + over.first, over.second);
    const auto more = prs(32001, "Second Range");   // the factory's numbers past the player's
    put("FOLLY/PRESETS/" + more.first, more.second);
    put("MY FOLLY/PRESETS/" + more.first, prs(32001, "Old Copy").second);
    put("FOLLY/KITS/BELFRY.KIT", kitBytes("BELFRY", 3));
    put("FOLLY/BD/bd00011.nbd", ff);
    put("FOLLY/PHRASES/FACTORY1.PHR", phr(300, "NEW"));
    put("FOLLY/SAMPLES/Kick/Shared.wav", tone(0x44));
    put("FOLLY/SAMPLES/ATTIC/Ours.wav", wav);
    std::vector<uint8_t> pack(20000, 7);
    put("FOLLY/PACKS/PRISM/BANKS.NPK", pack);
    for (const char* mac : {"FOLLY/PRESETS/._0150 Added.PRS", "FOLLY/KITS/._BELFRY.KIT", "FOLLY/BD/._bd00011.nbd", "FOLLY/PHRASES/._FACTORY1.PHR", "FOLLY/SAMPLES/ATTIC/._Ours.wav", "FOLLY/SAMPLES/._ATTIC"})
        put(mac, wav);   // what Finder leaves beside every file it copies
    f_mount(nullptr, SDPath, 0);
    sd::powerCycle();
    disk.is_initialized[0] = 0;
    CHECK(boot());
    CHECK(loaded(4) == 3);
    // 100, 105, 150 and 32001 are in /FOLLY; the older release's others are still there, under numbers nothing else has
    const int listed = presetCount();
    CHECK(listed == kCardPresets + 4);
    CHECK(!strcmp(presetName(32001), "Second Range") && presetLoad(32001));
    CHECK(!strcmp(presetName(100), "Preset 0 B") && !strcmp(presetName(150), "Added") && !strcmp(presetName(101), "Preset 1"));
    CHECK(!strcmp(presetName(1000), "My Bass") && !strcmp(presetName(1500), "Copied Kick"));
    CHECK(!strcmp(presetName(105), "Mine Over 5") && presetLoad(105) && presetLoad(1500));   // (its file is read from where it was listed)
    CHECK(presetLoad(100) && presetLoad(1000));
    static Kit kits[cap::kKitBank];
    KitBank bank;
    bank.init(kits, cap::kKitBank);
    int skipped = -1;
    CHECK(readKits(bank, *lib, &skipped) == 2 && skipped == 0 && bank.find("BELFRY") >= 0 && bank.find("MINE") >= 0 && bank.find("OLD BELFRY") < 0);
    gfx::BackdropShelf shelf;
    CHECK(board::card.loadBackdrops(shelf) == 1 && shelf.bytes() == ff.size());
    static app::Phrase phrases[cap::kPhraseBank];
    static app::PhraseChords chords[cap::kPhraseBank];
    app::PhraseBank pb;
    pb.init(phrases, cap::kPhraseBank, chords);
    CHECK(loadPhrases(pb, *scratch, *lib, 0, 0, &skipped) == 2 && skipped == 0 && !strcmp(pb.at(0).name, "NEW") && !strcmp(pb.at(1).name, "MINE"));
    new (lib) SampleLib;
    lib->count = kMaxSamples - 4;   // room for these four and no more: a file in both folders takes one place
    CHECK(board::card.indexSamples(*lib) == 4);
    new (lib) SampleLib;
    CHECK(board::card.indexSamples(*lib) == 4);
    CHECK(lib->find("Kick/Shared.wav") >= 0 && lib->find("Kick/Mine.wav") >= 0 && lib->find("Kick/A long sample name.wav") >= 0 && lib->find("ATTIC/Ours.wav") >= 0);
    const int shared = lib->find("Kick/Shared.wav"), mine = lib->find("Kick/Mine.wav");
    board::card.openPool();
    CHECK(board::card.ensureLoaded(*lib, shared) == board::Card::Load::Ok && lib->items[shared].data[0] == 0x4444);
    CHECK(board::card.ensureLoaded(*lib, mine) == board::Card::Load::Ok && lib->items[mine].data[0] == 0x3333);
    storage::NpkSource* src = board::card.openBanks();
    CHECK(src && src->size() == pack.size());

    // the player's saves go beside theirs: a new sound, one of theirs saved over, and never one of the release's
    PresetRecord r = preset("Another", 5);
    int id = -1;
    CHECK(presetSave(r, 100, id) == PresetSave::Missing);
    CHECK(presetSave(r, 105, id) == PresetSave::Missing);
    CHECK(presetSave(r, 32001, id) == PresetSave::Missing);
    CHECK(presetSave(r, -1, id) == PresetSave::Ok && id == 1501);
    CHECK(presetSave(r, 1000, id) == PresetSave::Ok);
    FILINFO fi;
    CHECK(f_stat("MY FOLLY/PRESETS/1501 Another.PRS", &fi) == FR_OK && f_stat("FOLLY/PRESETS/1501 Another.PRS", &fi) == FR_NO_FILE);
    CHECK(boot());   // ... and the index knows both folders
    CHECK(presetCount() == listed + 1 && !strcmp(presetName(100), "Preset 0 B") && !strcmp(presetName(1000), "Another"));
    CHECK(problems(true) == 0);
    printf("  an update: ours from /FOLLY once each, the player's songs, sounds, kits, phrases and samples all there\n");
}

// ---- the card as strangers bring it (O16, docs/STORAGE.md): whatever is in the slot the board starts, says what is wrong, and writes over nothing it didn't make

static uint8_t* sector(uint32_t lba) { return sd::image() + (size_t)lba * 512; }
static void le(uint8_t* p, uint32_t v, int n) { for (int i = 0; i < n; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static void partition(uint8_t type, uint32_t start, uint32_t size) {
    uint8_t* e = sector(0) + 446;
    e[4] = type;
    le(e + 8, start, 4);
    le(e + 12, size, 4);
    le(sector(0) + 510, 0xAA55, 2);
}
static uint32_t sum() { return crc32(sd::view(), (size_t)sd::sectors() * 512); }
// Not one byte of the card changes, whatever is asked of it, and each time the reason is `why`
static void refuses(const char* what, bool mounts, Toast why) {
    const uint32_t before = sum();
    CHECK(boot() == mounts);
    CHECK(board::card.news() == Toast::None);   // what is wrong by now, the start says
    const bool said = board::card.problem() == why;
    if (mounts) while (board::card.checkSome()) {}   // (the main loop, while someone plays)
    CHECK(board::card.problem() == why);
    CHECK(board::card.news() == (said ? Toast::None : why) && board::card.news() == Toast::None);
    project(1);
    CHECK(!board::card.saveSlot(0, *pj, *lib));
    CHECK(board::card.problem() == why);
    CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib));
    CHECK(!board::card.exportOpen("Export/X", "x.wav"));
    CHECK(sum() == before);
    if (!mounts) CHECK(board::card.news() == Toast::None);   // the start said it
    printf("  card: %s: \"%s\", nothing written\n", what, kToastText[(int)why]);
}

// The player's folder was called CATHODE (Card::settleHome). A card that has one gets the new name at the first start, whole; one that will not take it goes on
// under the old one; and a cut at any sector leaves a card that starts, has the song and is sound once it has.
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
    // the power cut after each sector a start writes (sweep()'s own first start would be the one that renames)
    const auto startCuts = [&](const sd::Image& base, auto judge) {
        sd::restore(base);
        sd::faults = sd::Faults{};
        sd::resetCounts();
        CHECK(boot());
        const long sectors = sd::stats.sectorsWritten;
        long runs = 0;
        for (long cut = 0; cut <= sectors; ++cut) {
            if (cut >= 40 && cut <= sectors - 40 && cut % 41) continue;   // (inside a song's copy one sector is as another)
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
    // `more`: files in the root, so that the new name lands in another sector than the old one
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
        CHECK(boot());   // once
        CHECK(sd::stats.sectorsWritten == 0);
        long lost = 0, unclean = 0, refused = 0, both = 0;
        const long runs = startCuts(base, [&] {
            FatAudit cut(sd::view());
            both += !cut.problems.empty();   // (two names on one folder)
            if (!boot() || loaded(0) != 2 || presetCount() != kCardPresets) { ++lost; return; }
            if (problems(false)) ++unclean;
            project(4);
            if (!board::card.saveSlot(0, *pj, *lib) || loaded(0) != 4) ++refused;
            if (there("CATHODE")) ++refused;
            if (problems(false)) ++unclean;
        });
        printf("  the old folder, %d files beside it: %ld cuts, %ld left with both names, %ld lost, %ld unclean, %ld refused afterwards\n", more, runs, both, lost, unclean, refused);
        CHECK(lost == 0 && unclean == 0 && refused == 0);
        CHECK(more == 0 || both > 0);   // (the sweep has to meet the case)
    }
    // a card that cannot take it: the name is a file's. Everything goes on under the old one
    oldCard(0);
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    putFile("MY FOLLY", {1, 2, 3});
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    CHECK(loaded(0) == 2 && !strncmp(board::ownPath(""), "CATHODE/", 8));
    project(5);
    CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 5 && problems(true) == 0);
    // an older build was on the card since: its songs come over, to their own row or the first free one, and are there once
    oldCard(0);
    CHECK(boot());
    project(7);
    CHECK(board::card.saveSlot(3, *pj, *lib));
    rename("MY FOLLY", "ASIDE");
    CHECK(boot());
    project(8);
    CHECK(board::card.saveSlot(0, *pj, *lib));   // (row 1 is taken by the song that was there)
    project(9);
    CHECK(board::card.saveSlot(4, *pj, *lib));
    rename("MY FOLLY", "CATHODE");
    rename("ASIDE", "MY FOLLY");
    sd::Image two = sd::copy();
    const auto songs = [&] {
        std::vector<int> all;
        SlotInfo info;
        for (int s = 0; s < kCardSlots; ++s) if (board::card.slotInfo(s, info)) all.push_back(loaded(s));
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
        if (!boot()) { ++lost; return; }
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
    // taken out while the song plays: said once. Put back: the next time is news again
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
    memcpy(sector(kStart), "\xEB\x76\x90" "EXFAT   ", 11);
    le(sector(kStart) + 510, 0xAA55, 2);
    refuses("exFAT", false, Toast::CardFormat);

    sd::open(kSmall);
    partition(0x07, kStart, kSmall - kStart);
    memcpy(sector(kStart), "\xEB\x52\x90" "NTFS    ", 11);
    le(sector(kStart) + 510, 0xAA55, 2);
    refuses("NTFS", false, Toast::CardFormat);

    sd::open(kSmall);
    sd::format(1);   // a good FAT32 volume behind a GUID partition table, which a Mac offers first
    partition(0xEE, 1, kSmall - 1);
    memcpy(sector(1), "EFI PART", 8);
    refuses("FAT32 with a GUID partition table", false, Toast::CardFormat);

    // FAT16, as a card of 2 GB comes: it mounts and plays, and is not written to
    sd::open(kSmall);
    partition(0x06, kStart, kSmall - kStart);
    uint8_t* b = sector(kStart);
    memcpy(b, "\xEB\x3C\x90" "MSDOS5.0", 11);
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

    // half way in: tried again for a few seconds, then said, and taken out and put back it works
    baseCard();
    pin(false);
    CHECK(!boot() && board::card.news() == Toast::None);
    sd::faults.noAnswer = true;
    pin(true);
    loopFor(500);
    CHECK(board::card.news() == Toast::None);   // (it may still start)
    loopFor(6000);
    CHECK(board::card.news() == Toast::CardNoAnswer && board::card.news() == Toast::None);
    sd::faults.noAnswer = false;
    pin(false);
    loopFor(200);
    pin(true);
    CHECK(loopFor(200) == 1);
    CHECK(board::card.saveSlot(0, *pj, *lib) && problems(true) == 0);
}

// The FAT of the card in the slot, both copies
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

// Every size a shop sells, formatted FAT32 the way a computer does it: empty, and with only the end of it free
static void testCardSizes() {
    const struct { uint32_t gb, sectorsPerCluster; } kCards[] = {{4, 8}, {8, 8}, {16, 16}, {32, 32}, {64, 64}, {128, 64}, {256, 128}, {512, 128}};
    for (const auto& k : kCards) {
        for (const bool nearlyFull : {false, true}) {
            sd::openSparse(k.gb * (1000000000u / 512u));
            sd::format(k.sectorsPerCluster);
            const uint32_t n = clustersOf(), room = 400;
            if (nearlyFull) for (uint32_t c = 3; c < n - room; ++c) setFat(c, 0x0FFFFFFFu);
            CHECK(boot());
            board::card.checkSome(board::Card::kAllOfIt);
            CHECK(board::card.problem() == Toast::None);
            sd::resetCounts();
            project(7);
            CHECK(board::card.saveSlot(0, *pj, *lib));
            const long looked = sd::stats.sectorsRead;
            CHECK(looked < 2000);   // the check knows where the free ones are: nothing looks through the FAT for them
            project(8);
            CHECK(board::card.saveSlot(0, *pj, *lib) && board::card.keepWork(*pj, WorkPlace{}, *lib));
            CHECK(boot() && loaded(0) == 8);
            CHECK(board::card.checkAgain() == nullptr);
            CHECK(problems(true) == 0);
            if (!nearlyFull) continue;
            // two files on one cluster, at the far end: the last pass of the check has to see it
            FatAudit a(sd::view());
            uint32_t mine = 0, other = 0;
            for (const auto& o : a.owner) {
                if (o.second == "/MY FOLLY/PROJ1.DBP") mine = o.first;   // (its last: the file itself stays whole)
                if (o.second == "/MY FOLLY/PROJ1.BAK") other = o.first;
            }
            CHECK(mine > n - room - 1 && other > n - room - 1);
            setFat(mine, other);
            CHECK(boot() && !board::card.saveSlot(1, *pj, *lib) && board::card.problem() == Toast::CardError);
            CHECK(!strcmp(board::card.writeProblem(), "FILES OVERLAP"));
            printf("  card: %u GB FAT32, %u clusters: saves, also with only the end free (%ld sectors read by a first save), and damage there is seen\n", k.gb, n, looked);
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
    for (const uint32_t left : {0u, 3u}) {   // (no room at all, and room that runs out in the middle)
        std::vector<uint32_t> filled;
        const uint32_t part = FatAudit::r32(sector(0) + 446 + 8);
        const uint8_t* fat = sector(part + FatAudit::r16(sector(part) + 14));
        uint32_t keep = left;
        for (uint32_t c = 2; c < n; ++c) if (FatAudit::r32(fat + (size_t)c * 4) == 0) { if (keep) --keep; else filled.push_back(c); }
        for (const uint32_t c : filled) setFat(c, 0x0FFFFFFFu);
        CHECK(boot());
        CHECK(board::card.problem() == Toast::None);
        project(2);
        CHECK(!board::card.saveSlot(1, *pj, *lib) && board::card.problem() == Toast::CardFull);
        CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib) && board::card.problem() == Toast::CardFull);
        CHECK(loaded(0) == 1 && problems(true) == 0);
        SlotInfo info;
        CHECK(!board::card.slotInfo(1, info));
        // a song deleted makes room: no restart, no computer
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
    // songs of another firmware under the names ours have, for a slot, the kept work, or both of a slot's files
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (const char* p : {"MY FOLLY/PROJ1.DBP", "MY FOLLY/PROJ2.BAK", "MY FOLLY/WORK.DBP", "MY FOLLY/PROJ3.DBP", "MY FOLLY/PROJ3.BAK"}) putFile(p, theirs);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot());
    project(3);
    for (int s = 0; s < 3; ++s) CHECK(!board::card.saveSlot(s, *pj, *lib) && board::card.problem() == Toast::SlotNotOurs);
    CHECK(!board::card.keepWork(*pj, WorkPlace{}, *lib) && board::card.problem() == Toast::SlotNotOurs);
    CHECK(board::card.saveSlot(3, *pj, *lib) && loaded(3) == 3 && board::card.problem() == Toast::None);
    {
        FatAudit a(sd::view());
        for (const char* p : {"/MY FOLLY/PROJ1.DBP", "/MY FOLLY/PROJ2.BAK", "/MY FOLLY/WORK.DBP", "/MY FOLLY/PROJ3.DBP", "/MY FOLLY/PROJ3.BAK"}) CHECK(a.files[p] == theirs);
        CHECK(a.problems.empty() && !a.files.count("/MY FOLLY/PROJ1.BAK"));
    }
    // a file where our folder goes
    sd::open(90000);
    sd::format(1);
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    putFile("MY FOLLY", theirs);
    f_mount(nullptr, SDPath, 0);
    CHECK(boot() && !board::card.saveSlot(0, *pj, *lib) && board::card.problem() == Toast::FolderNameTaken);
    CHECK(FatAudit(sd::view()).files["/MY FOLLY"] == theirs);

    // what a Mac leaves: a "._" file beside every file, and folders of its own. None is a kit, a phrase or a sample, and none takes the place of one
    baseCard();
    CHECK(f_mount(&fs, SDPath, 1) == FR_OK);
    for (const char* d : {".Spotlight-V100", ".fseventsd", ".Trashes", "System Volume Information", "MY FOLLY/KITS", "PHRASES", "PHRASES/.hidden", "Sample/.hidden"}) CHECK(f_mkdir(d) == FR_OK);
    const std::vector<uint8_t> kit = kitBytes("ZED", -200);
    for (int i = 0; i < cap::kKitBank; ++i) {
        char p[40];
        snprintf(p, sizeof p, "MY FOLLY/KITS/._K%02d.KIT", i);
        putFile(p, theirs);
        p[14] = '_';   // (the kit itself, its name after the other's)
        putFile(p, kit);
    }
    for (const char* p : {".DS_Store", "MY FOLLY/.DS_Store", "PHRASES/._A.MID", "PHRASES/.hidden/B.MID", "Sample/._Kick", "Sample/.hidden/C.WAV", "Sample/Kick/._A long sample name.wav", "Sample/Kick/.DS_Store",
                          "MY FOLLY/PRESETS/._0100 Preset 0.PRS"}) putFile(p, theirs);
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
    CHECK(loadPhrases(bank, *scratch, *lib, 0, 0, &skipped) == 0 && skipped == 0);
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
    // the longest a card may take for one write is half a second (SD specification, SDXC): that is slow, not a fault
    baseCard();
    CHECK(boot());
    sd::faults.programmingPolls = 500;
    project(4);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 4 && board::card.problem() == Toast::None && board::card.restarts() == 0);
    sd::faults = sd::Faults{};
    CHECK(problems(true) == 0);
    printf("  card: half a second busy after every write is only slow\n");
}

// The whole-card check as the main loop runs it: two reads a pass while the panel reads the same card, and whatever wants to write meanwhile ends it first.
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
        CHECK(pieces % 16 || board::card.slotInfo(0, info));   // (it lends the buffer, and gets it back with something else in it)
        was = sd::stats.sectorsRead;
    }
    CHECK(pieces > 10 && most <= 32 && sd::stats.sectorsWritten == 0 && !piece());
    CHECK(board::card.writeProblem() == nullptr);
    sd::resetCounts();
    project(2);
    CHECK(board::card.saveSlot(0, *pj, *lib) && loaded(0) == 2);
    const long after = sd::stats.sectorsRead;

    // a save at any moment of it is a save, and leaves nothing to check
    for (int at = 0; at < pieces; at += 7) {
        sd::restore(base);
        CHECK(boot());
        for (int i = 0; i < at; ++i) piece();
        project(3);
        CHECK(board::card.saveSlot(1, *pj, *lib) && loaded(1) == 3 && loaded(0) == 1 && !piece() && problems(true) == 0);
    }

    // pulled in the middle of it, and put back: from the top, on the card that is there now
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

    // a damaged table: found by the pieces, and said before anybody saves
    sd::restore(base);
    uint8_t* img = sd::image();
    const uint32_t part = FatAudit::r32(img + 446 + 8);
    memcpy(img + (size_t)(part + FatAudit::r16(img + (size_t)part * 512 + 14)) * 512 + 96, "\x98\x35\0\0\x98\x35\xff\x07", 8);
    CHECK(boot() && board::card.writeProblem() == nullptr);
    while (piece()) {}
    CHECK(board::card.writeProblem() != nullptr && !board::card.saveSlot(0, *pj, *lib));
    printf("  card: checked in %d pieces of %ld sectors at most; the first save then reads %ld\n", pieces, most, after);
}

// New sounds on the card: the start that reads them all is followed by the index, once the check is done and with nobody asking, and no start after it opens one.
static void testIndexItself() {
    constexpr const char* kAt = "MY FOLLY/PRESETS/INDEX.PIX";
    FILINFO fi;
    const auto idle = [] { while (board::card.checkSome()) board::card.keepIndex(); board::card.keepIndex(); };   // the main loop with nobody at it
    baseCard();
    CHECK(boot() && opened.rebuilt);
    sd::resetCounts();
    board::card.keepIndex();
    CHECK(sd::stats.sectorsWritten == 0);   // (not before the card is known to be sound)
    idle();
    CHECK(f_stat(kAt, &fi) == FR_OK && board::card.problem() == Toast::None && problems(true) == 0);
    sd::resetCounts();
    CHECK(boot() && !opened.rebuilt && opened.count == 40 && presetCount() == kCardPresets);
    idle();
    CHECK(sd::stats.sectorsWritten == 0);

    // more new sounds, over an index that no longer fits, with the power cut after every sector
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
    printf("  power cuts, the index by itself: %ld cuts, %ld starts read the files again, %ld did not, %ld wrong, %ld unclean\n", runs, slow, quick, wrong, unclean);
    CHECK(slow > 0 && quick > 0 && wrong == 0 && unclean == 0);

    // the card turns the write down: one try, no message, and the next save works. Put back, it is tried again.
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

    // a card that must not be written, one with room for a song and little more, and one with no sounds on it: left as they are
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
    uint32_t keep = 1000;   // clusters of a sector: 500 KB
    for (uint32_t c = 2, n = clustersOf(); c < n; ++c) {
        const uint32_t part = FatAudit::r32(sector(0) + 446 + 8);
        if (FatAudit::r32(sector(part + FatAudit::r16(sector(part) + 14)) + (size_t)c * 4) != 0) continue;
        if (keep) --keep; else setFat(c, 0x0FFFFFFFu);
    }
    untouched();
    CHECK(board::card.keepWork(*pj, WorkPlace{kNoSlot, true}, *lib));
    sd::open(90000);
    sd::format(1);
    untouched();
}

// A start on the fullest card there can be: what main.cpp asks of the card up to the first sound, step by step, and what it leaves for after it. The
// time is the card's: K9's start (377 samples of ours and the stock card's 2,500, 6 kits) fits 0.06 ms a sector and 0.5 ms wherever a read does not go on
// from the last one. The CPU's share is not in it.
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
    const auto bytes = [](const files::path& f) { std::ifstream in(f, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {}); };
    const auto putAll = [&](const files::path& from, const char* ext, const std::string& to) {
        int n = 0;
        for (const auto& e : files::directory_iterator(from)) if (e.path().extension() == ext) { put(to + e.path().filename().string(), bytes(e.path())); ++n; }
        return n;
    };
    for (const char* d : {"presets", "presets2", "synthwave", "techno", "synthpop", "trance", "ebm", "downtempo", "ambient", "voice", "prism", "engines"}) putAll(content / d, ".PRS", "FOLLY/PRESETS/");
    putAll(content / "made/phrases", ".PHR", "FOLLY/PHRASES/");
    put("FOLLY/KITS/ALTS.TXT", bytes(DBOY_KIT_ALTS));
    const std::vector<uint8_t> kit = kitBytes("MINE", 1);
    for (int kits = putAll(content / "made/kits", ".KIT", "FOLLY/KITS/"); kits < cap::kKitBank; ++kits) put("MY FOLLY/KITS/MY KIT " + std::to_string(kits) + ".KIT", kit);
    int samples = 0;
    for (const auto& e : files::recursive_directory_iterator(content / "packs")) {
        const bool wav = e.path().extension() == ".wav";
        if (wav || e.path().filename() == "TAGS.TXT") put("FOLLY/SAMPLES/" + e.path().parent_path().filename().string() + "/" + e.path().filename().string(), wav ? std::vector<uint8_t>{1} : bytes(e.path()));
        samples += wav;
    }
    constexpr int kFolder = 80;
    for (int i = 0; samples < kMaxSamples; ++samples, ++i) {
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
    const auto ms = [] {   // since it was last asked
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
    CHECK(board::card.indexSamples(all) == kMaxSamples);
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
    loadPhrases(phrases, *scratch, all, 0, 0);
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
    printf("  a start on a full card (%d samples, %d kits, %d presets): %.0f ms of the card before the first sound (samples %.0f, the kits' names %.0f, the rest %.0f); after it the kits, %.0f ms, %.1f at most in a pass\n",
           all.count, bank.count(), presetCount(), list + kitList + rest, list, kitList, rest, kits, most);
    CHECK(list < 320 && kitList < 20 && rest < 80);   // (270, 9 and 40 when written; the samples were 400 with every folder read twice)
    CHECK(most < 10);

    // the card goes while they come in, and is back: the rest is read then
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

void testCard() {
    lib = new SampleLib;
    pj = new Project;
    scratch = new Project;
    presetMem = new PresetInfo[kPresetCap];
    testBootWritesNothing();
    testSaves();
    testSlotUnread();
    testSongRead();
    testDeadSector();
    testSaveFaults();
    testSessionLog();
    testSessionNextBuild();
    testSessionLeavesARelease({"K21", "K21B", "PLAY"});
    testSessionLeavesARelease({"K21", "PLAY"});   // a build left off the card
    testSessionLeavesARelease({"K21B", "PLAY"});
    testHandsComeAfterTheCables();
    testHandsHaveTheirOwnFolder();
    testDamagedCard();
    testWriteErrors();
    testCardComesBack();
    testCheckInPieces();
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
    testTakes();
    testFullCache();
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
