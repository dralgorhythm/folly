// CardSlots on the host, against a fake Services with an in-memory card: the lazy first read, the slot listing (empty slots, names, tempo), reading
// one slot again after a save, an undo of it, a delete, and a load (which reads nothing), the card read afresh after a change outside the UI, and that
// a query never reads the card again. Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/CardSlots.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// A card of kCardSlots slots, each empty or holding (name, bpm); a save keeps what was there for undoSave. Counts every slotInfo read.
struct FakeSv : Services {
    bool has[kCardSlots] = {}, hadBackup[kCardSlots] = {}, backupHas[kCardSlots] = {};
    SlotInfo info[kCardSlots] = {}, backup[kCardSlots] = {};
    int reads = 0;
    uint32_t nowMs() override { return 0; }
    uint32_t random() override { return 0; }
    bool slotInfo(int slot, SlotInfo& out) override {
        ++reads;
        if (!has[slot]) return false;
        out = info[slot];
        return true;
    }
    void put(int slot, const char* name, int bpm) {
        has[slot] = true;
        memset(&info[slot], 0, sizeof info[slot]);
        strncpy(info[slot].name, name, sizeof info[slot].name - 1);
        info[slot].bpm = (uint16_t)bpm;
    }
    bool saveSlot(int slot, const Project& pj) override { return false; }
    bool saveSlot(int slot, const char* name, int bpm) {   // what a save does to the card
        backup[slot] = info[slot]; backupHas[slot] = has[slot]; hadBackup[slot] = true;
        put(slot, name, bpm);
        return true;
    }
    bool undoSave(int slot) override {
        if (!hadBackup[slot]) return false;
        info[slot] = backup[slot]; has[slot] = backupHas[slot]; hadBackup[slot] = false;
        return true;
    }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool deleteSlot(int slot) override { has[slot] = false; return true; }
};

static void listingTests() {
    FakeSv sv;
    sv.put(0, "TECHNO", 140);
    sv.put(5, "HOUSE", 124);
    CardSlots c(sv);
    ok(sv.reads == 0, "building it reads nothing");
    ok(!c.has(0), "before the first read no slot is known to hold anything");
    SlotInfo si;
    ok(c.info(0, si) && std::string(si.name) == "TECHNO" && si.bpm == 140, "slot 0 lists its name and tempo");
    ok(sv.reads == kCardSlots, "the first query reads the whole card, once");
    ok(c.has(0) && c.has(5) && !c.has(1), "has() says which slots hold a project");
    ok(c.info(5, si) && std::string(si.name) == "HOUSE" && si.bpm == 124, "slot 5 lists its name and tempo");
    ok(!c.info(1, si), "an empty slot lists as empty");
    ok(!c.info(kCardSlots - 1, si), "so does the last one");
    for (int i = 0; i < 10; ++i) { c.info(0, si); c.info(3, si); }
    ok(sv.reads == kCardSlots, "later queries do not touch the card");
    si.bpm = 1;
    c.info(0, si);
    ok(si.bpm == 140, "a query hands out the cached copy");
}

static void refreshTests() {
    FakeSv sv;
    sv.put(2, "OLD", 100);
    CardSlots c(sv);
    SlotInfo si;
    c.info(2, si);
    int base = sv.reads;

    // save into an empty slot, then into a full one: only that slot is read again
    sv.saveSlot(4, "NEW", 130);
    ok(!c.info(4, si), "a save is not seen until the slot is refreshed (the screen draws from the cache)");
    c.refresh(4);
    ok(sv.reads == base + 1, "refreshing one slot reads one slot");
    ok(c.info(4, si) && std::string(si.name) == "NEW" && si.bpm == 130 && c.has(4), "after a save the slot lists what was saved");
    sv.saveSlot(2, "OVER", 90);
    c.refresh(2);
    ok(c.info(2, si) && std::string(si.name) == "OVER" && si.bpm == 90, "a save over a full slot lists the new project");
    ok(sv.reads == base + 2, "...and again only that slot was read");

    // undo of the save: the old file is back, and of the save into the empty slot, the slot is empty again
    sv.undoSave(2);
    c.refresh(2);
    ok(c.info(2, si) && std::string(si.name) == "OLD" && si.bpm == 100, "undo puts the old project back in the list");
    sv.undoSave(4);
    c.refresh(4);
    ok(!c.info(4, si) && !c.has(4), "undo of a save into an empty slot empties it");

    // delete
    sv.deleteSlot(2);
    ok(c.has(2), "a delete is not seen until the slot is refreshed");
    c.refresh(2);
    ok(!c.has(2) && !c.info(2, si), "after a delete the slot lists as empty");
    sv.reads = 0;
    sv.put(2, "OLD", 100);   // ...and undoing the delete writes it back
    c.refresh(2);
    ok(c.info(2, si) && std::string(si.name) == "OLD" && sv.reads == 1, "undo of a delete lists the project again");

    // a load only reads the card: nothing in the list changes, and nothing is read
    sv.reads = 0;
    ok(c.info(2, si) && sv.reads == 0, "a load changes no slot, so no slot is read again");
}

static void refreshAllTests() {
    FakeSv sv;
    sv.put(0, "A", 120);
    CardSlots c(sv);
    SlotInfo si;
    c.refresh();   // an explicit refresh before any query counts as the first read
    ok(sv.reads == kCardSlots && c.has(0), "refresh() reads every slot");
    c.info(0, si);
    ok(sv.reads == kCardSlots, "...and a query after it does not read the card again");
    sv.put(7, "B", 99);
    sv.has[0] = false;   // the card changed outside the UI
    ok(c.has(0) && !c.has(7), "a change outside is not seen by itself");
    c.refresh();
    ok(!c.has(0) && c.has(7) && c.info(7, si) && std::string(si.name) == "B", "refresh() reads the card afresh");
    ok(sv.reads == 2 * kCardSlots, "...every slot once");
}

int main() {
    listingTests();
    refreshTests();
    refreshAllTests();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
