// CardSlots against an in-memory card: the lazy first read, the listing, one slot read again after a save or delete,
// one slot a pass, and no query that reads the card again.
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/CardSlots.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

// Counts every slotInfo read
struct FakeSv : CardStore {
    bool has[kCardSlots] = {};
    SlotInfo info[kCardSlots] = {};
    int reads = 0;
    bool out = false;   // the card is not there
    bool slotInfo(int slot, SlotInfo& si) override {
        ++reads;
        si.unread = out;
        if (out) return false;
        if (!has[slot]) return false;
        si = info[slot];
        return true;
    }
    void put(int slot, const char* name, int bpm) {
        has[slot] = true;
        info[slot] = {};
        strncpy(info[slot].name, name, sizeof info[slot].name - 1);
        info[slot].bpm = (uint16_t)bpm;
    }
    bool saveSlot(int slot, const Project& pj) override { return false; }
    bool saveSlot(int slot, const char* name, int bpm) {
        put(slot, name, bpm);
        return true;
    }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool left = false;
    bool hasLeft(int, uint32_t) override { return left; }
    int counts = 0, lacks = 2, leftLacks = 1;
    SongTold songTells(int, bool left) override {
        ++counts;
        SongTold t;
        t.missing = (uint8_t)(left ? leftLacks : lacks);
        return t;
    }
    Project& draft() override {
        static Project p;
        return p;
    }
    bool deleteSlot(int slot) override {
        has[slot] = false;
        return true;
    }
};

static void listingTests() {
    FakeSv sv;
    sv.put(0, "TECHNO", 140);
    sv.put(5, "HOUSE", 124);
    CardSlots c(sv);
    ok(sv.reads == 0, "building it reads nothing");
    const CardSlots& drawn = c;
    SlotInfo si;
    ok(!drawn.info(0, si) && sv.reads == 0,
       "a picture before the first read has every slot empty, and does not touch the card");
    ok(c.info(0, si) && std::string(si.name) == "TECHNO" && si.bpm == 140, "slot 0 lists its name and tempo");
    ok(sv.reads == kCardSlots, "the first query reads the whole card, once");
    ok(c.has(0) && c.has(5) && !c.has(1), "has() says which slots hold a project");
    ok(c.info(5, si) && std::string(si.name) == "HOUSE" && si.bpm == 124, "slot 5 lists its name and tempo");
    ok(!c.info(1, si), "an empty slot lists as empty");
    ok(!c.info(kCardSlots - 1, si), "so does the last one");
    for (int i = 0; i < 10; ++i) {
        c.info(0, si);
        c.info(3, si);
    }
    ok(sv.reads == kCardSlots, "later queries do not touch the card");
    si.bpm = 1;
    c.info(0, si);
    ok(si.bpm == 140, "a query hands out the cached copy");
}

static void missingTests() {
    FakeSv sv;
    sv.put(0, "TECHNO", 140);
    CardSlots c(sv);
    SlotInfo si;
    ok(!c.listen(0) && !c.listen(1) && !sv.counts, "a slot not read yet, or empty, has nothing to count");
    ok(c.info(0, si) && !si.told.missing && !sv.counts, "listing the songs counts no sample");
    ok(c.listen(0) && c.info(0, si) && si.told.missing == 2, "asked for, it is there");
    ok(!c.listen(0) && sv.counts == 1, "once");
    sv.lacks = 0;
    c.samplesChanged();
    ok(c.listen(0) && c.info(0, si) && !si.told.missing, "the samples are back");
    sv.lacks = 3;
    c.readAgain();
    c.has(0);
    c.listen(0);
    sv.left = true;
    c.ensureRead();
    ok(c.listen(0) && c.info(0, si) && si.left && si.told.missing == 1,
       "of the changed song, once it is known there is one");
    sv.left = false;
    sv.lacks = 255;
    c.refresh(0);
    ok(c.listen(0) && c.info(0, si) && si.told.missing == 255, "a new save is asked again");
}

static void refreshTests() {
    FakeSv sv;
    sv.put(2, "OLD", 100);
    CardSlots c(sv);
    SlotInfo si;
    c.info(2, si);
    int base = sv.reads;

    // into an empty slot, then a full one
    sv.saveSlot(4, "NEW", 130);
    ok(!c.info(4, si), "a save is not seen until the slot is refreshed (the screen draws from the cache)");
    c.refresh(4);
    ok(sv.reads == base + 1, "refreshing one slot reads one slot");
    ok(c.info(4, si) && std::string(si.name) == "NEW" && si.bpm == 130 && c.has(4),
       "after a save the slot lists what was saved");
    sv.saveSlot(2, "OVER", 90);
    c.refresh(2);
    ok(c.info(2, si) && std::string(si.name) == "OVER" && si.bpm == 90,
       "a save over a full slot lists the new project");
    ok(sv.reads == base + 2, "...and again only that slot was read");

    sv.deleteSlot(2);
    ok(c.has(2), "a delete is not seen until the slot is refreshed");
    c.refresh(2);
    ok(!c.has(2) && !c.info(2, si), "after a delete the slot lists as empty");
    sv.reads = 0;
    sv.put(2, "OLD", 100);   // ...and undoing it writes it back
    c.refresh(2);
    ok(c.info(2, si) && std::string(si.name) == "OLD" && sv.reads == 1, "undo of a delete lists the project again");

    sv.reads = 0;
    ok(c.info(2, si) && sv.reads == 0, "a load changes no slot, so no slot is read again");
}

// The main loop's way: one slot a pass, so that no pass waits for thirty
static void pieceTests() {
    FakeSv sv;
    sv.put(0, "A", 120);
    sv.put(29, "Z", 90);
    CardSlots c(sv);
    SlotInfo si;
    for (int i = 0; i < kCardSlots; ++i) ok(c.readOne() && sv.reads == i + 1, "a pass reads one slot");
    ok(!c.readOne() && sv.reads == kCardSlots, "and none when all were read");
    ok(c.info(0, si) && c.info(29, si) && c.first() == 0 && sv.reads == kCardSlots,
       "PROJECTS then opens without the card");
    c.readAgain();
    sv.deleteSlot(0);
    for (int i = 0; i < 10; ++i) c.readOne();
    const CardSlots& drawn = c;
    ok(!drawn.info(0, si) && drawn.info(29, si), "half way through another reading, a picture has the rest as it was");
    ok(c.info(29, si) && sv.reads == 2 * kCardSlots, "a query reads the rest, and no slot twice");
    c.readAgain();
    sv.deleteSlot(29);
    ok(!c.has(29) && !c.has(29) && sv.reads == 2 * kCardSlots + 1,
       "one slot asked for before its turn is read then, once, and no other");
    while (c.readOne()) {}
    ok(sv.reads == 3 * kCardSlots, "and not again in its turn");
}

// The card started again after a fault, with a song on its way to an empty slot: the slot is that song's until it is
// known whether it came
static void comingTests() {
    for (int came = 0; came < 2; ++came) {
        FakeSv sv;
        sv.put(0, "A", 120);
        CardSlots c(sv);
        c.ensureRead();
        static Project song;
        makeDefaultProject(song);
        strcpy(song.name, "NEW");
        c.takes(1, song);
        c.readAgain();
        c.ensureRead();
        SlotInfo si;
        ok(c.info(1, si) && std::string(si.name) == "NEW" && c.firstFree() == 2,
           "every slot read again, and the one it goes to is still its own");
        if (came) sv.put(1, "NEW", 120);
        else c.missed(1);
        c.refresh(1);
        ok(c.has(1) == (came != 0), "then as the card has it");
        sv.deleteSlot(1);
        c.readAgain();
        ok(!c.has(1), "and from there on it is read as any other");
    }
}

// The card out before the slots were read again: what they hold stays as it was
static void cardOutTests() {
    FakeSv sv;
    sv.put(3, "A", 120);
    sv.info[3].save = 7;
    CardSlots c(sv);
    c.ensureRead();
    const uint8_t tape = c.tape(3);
    c.readAgain();
    sv.out = true;
    ok(c.has(3) && c.tape(3) == tape && !c.has(4), "a slot asked for while the card is out holds what it held");
    int passes = 0;
    while (c.readOne()) ++passes;
    SlotInfo si;
    ok(passes == kCardSlots && c.info(3, si) && std::string(si.name) == "A" && c.tape(3) == tape,
       "and so after every slot had its turn");
    sv.out = false;
    sv.info[3].save = 8;
    c.readAgain();
    ok(c.has(3) && c.tape(3) != tape,
       "the card back in with another song there: the slot is read, and is another tape");
    sv.out = true;
    c.refresh(3);
    ok(c.has(3),
       "read again after a change, a slot that does not answer holds what it held: the next song that leaves is not promised it (#1940)");
    const uint8_t empty = c.tape(4);
    static app::Project song;
    c.takes(4, song);
    const uint8_t promised = c.tape(4);
    c.missed(4);
    c.refresh(4);
    ok(!c.has(4) && c.tape(4) != promised && c.tape(4) != empty && c.firstFree() == 0,
       "a song that was to come to a slot and did not: it is empty, and not that song's tape");
}

static void refreshAllTests() {
    FakeSv sv;
    sv.put(0, "A", 120);
    CardSlots c(sv);
    SlotInfo si;
    c.ensureRead();
    ok(sv.reads == kCardSlots && c.has(0), "ensureRead() reads every slot");
    c.info(0, si);
    ok(sv.reads == kCardSlots, "...and a query after it does not read the card again");
    sv.put(7, "B", 99);
    sv.has[0] = false;   // outside the UI
    ok(c.has(0) && !c.has(7), "a change outside is not seen by itself");
    c.readAgain();
    ok(c.info(7, si) && std::string(si.name) == "B" && !c.has(0) && c.has(7),
       "after readAgain() a query reads the card afresh");
    ok(sv.reads == 2 * kCardSlots, "...every slot once");
}

int main() {
    listingTests();
    missingTests();
    refreshTests();
    comingTests();
    pieceTests();
    cardOutTests();
    refreshAllTests();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
