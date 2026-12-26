// The undo journal (firmware/src/app/UndoJournal.h) against a plain list of whole copies: random gestures, undos and redos, with a ring small
// enough to wrap and to let old gestures go. Run: ctest --test-dir tests/build -R undo_journal
#include <stdio.h>

#include <random>
#include <string>
#include <vector>

#include "app/UndoJournal.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

using Bytes = std::vector<uint8_t>;
struct Tag { int id = 0; };

// `most`: the most bytes one edit changes; `takes`: how often one gesture is looked at while it goes on (a knob turning)
static void against(size_t size, size_t room, size_t most, int takes, uint32_t seed) {
    std::mt19937 rng(seed);
    const auto r = [&](size_t n) { return (size_t)(rng() % n); };
    Bytes block(size), shadow(size), ring(room);
    for (uint8_t& b : block) b = (uint8_t)rng();
    static app::UndoJournal<Tag, 32> j;
    const size_t cut = size / 3;   // two parts, so runs meet a seam
    const app::UndoJournal<Tag, 32>::Part parts[] = {{block.data(), cut}, {block.data() + cut, size - cut}};
    j.init(parts, 2, shadow.data(), ring.data(), room);
    std::vector<Bytes> past{block};   // past[at] is the block now
    std::vector<int> tags;
    size_t at = 0;
    long undone = 0, redone = 0, forgotten = 0;
    const int cells = 7;   // an undo in parts: a stretch of cells in the middle, some at a time (count-ok: fewer than 32)
    const size_t cell = size / 10;
    j.cells(size / 5, cell, cells);
    const auto turn = [&](bool back) {
        if (r(2)) return back ? j.undo() : j.redo();
        if (!j.turn(back)) return false;
        const uint32_t some = (uint32_t)r(1u << cells);
        const auto part = [&](uint32_t which, bool others) {
            for (j.aim(which, others); j.pick();) j.place();
            for (j.aim(which, others); j.pick();) j.keep();
        };
        part(~some, true);
        for (int c = 0; c < cells; ++c) if (some >> c & 1) part(1u << c, false);
        return true;
    };
    bool good = true, named = true;
    for (int step = 0; step < 3000 && good; ++step) {
        const size_t what = r(10);
        if (what < 5) {
            const Bytes before = block;
            const Tag t{step};
            for (int k = 0; k < takes; ++k) {
                const size_t n = 1 + r(most), from = r(size - n + 1);
                for (size_t i = 0; i < n; i += 1 + r(12)) block[from + i] = (uint8_t)rng();
                j.take(0, size, t);
            }
            const bool opened = j.open();
            j.close();
            if (opened) {
                past.resize(at + 1);
                tags.resize(at);
                past.push_back(block);
                tags.push_back(step);
                ++at;
            } else good = good && before == block;
        } else if (what < 8) {
            const bool could = j.undos() > 0;
            if (could) named = named && j.undoTag().id == tags[at - 1];
            const bool did = turn(true);
            good = good && did == could;
            if (did) { --at; ++undone; }
            else forgotten += at > 0;
        } else {
            const bool could = at + 1 < past.size();
            if (j.redos()) named = named && j.redoTag().id == tags[at];
            const bool did = turn(false);
            good = good && did == could;
            if (did) { ++at; ++redone; }
        }
        good = good && block == past[at] && shadow == block && j.used() <= room;
    }
    const std::string name = std::to_string(size) + " bytes, ring " + std::to_string(room) + ", edits to " + std::to_string(most) + ", " + std::to_string(takes) + " takes";
    ok(good, name + ": every undo and redo is byte for byte");
    ok(named, name + ": and names its own gesture");
    ok(undone > 100 && redone > 100, name + ": both happened");
    printf("%s: %ld undone, %ld redone, %ld past what is kept\n", name.c_str(), undone, redone, forgotten);
}

int main() {
    against(4096, 1 << 20, 64, 1, 1);        // room for all of it
    against(4096, 6000, 64, 1, 2);           // the ring wraps
    against(4096, 5200, 4096, 1, 3);         // one gesture nearly fills it
    against(4099, 7001, 200, 5, 4);          // a gesture that goes over itself, odd sizes
    against(153800, 327680, 153800, 1, 5);   // a project and its ring (count-ok: today's sizes)

    // a range that was not looked at stays the caller's to find
    uint8_t b[64] = {}, s[64], ring[256];
    static app::UndoJournal<Tag, 4> j;
    using P = app::UndoJournal<Tag, 4>::Part;
    const P whole{b, sizeof b};
    j.init(&whole, 1, s, ring, sizeof ring);
    b[40] = 9;
    ok(!j.take(0, 32, Tag{1}) && !j.open(), "nothing in the range");
    ok(j.take(32, 64, Tag{2}) && j.undos() == 1, "found where it is");
    j.close();
    j.undo();
    ok(b[40] == 0 && j.redos() == 1, "undone");
    b[3] = 1;
    j.take(0, 64, Tag{3});
    ok(j.redos() == 0 && j.undos() == 1, "a new gesture drops the redo");
    j.close();
    b[50] = 7;
    ok(j.reopen() && j.take(0, 64, Tag{4}) && j.undos() == 1 && j.undoTag().id == 3, "what follows by itself joins the last gesture");
    j.close();
    b[60] = 5;
    j.absorb(0, 64);
    j.undo();
    ok(b[3] == 0 && b[50] == 0 && b[60] == 5, "and goes back with it; what was absorbed stays");
    j.mark(Tag{5});
    j.close();
    ok(j.undos() == 1 && j.undoTag().id == 5 && j.undo() && b[60] == 5, "a gesture with no bytes is there to undo");
    {   // a gesture that ended where it began is none, however its runs lie over each other
        uint8_t v[64] = {}, sh[64], rg[40];   // (a ring that wraps)
        static app::UndoJournal<Tag, 4> k;
        const P vp{v, sizeof v};
        k.init(&vp, 1, sh, rg, sizeof rg);
        for (int turn = 0; turn < 9; ++turn) {
            v[8] = 1; k.take(0, 64, Tag{1});
            v[8] = 2; v[10] = 3; k.take(0, 64, Tag{1});
            k.dropIdle();
            ok(k.undos() == 1 && k.open(), "one that changed something stays");
            v[8] = v[10] = 0; k.take(0, 64, Tag{1});
            k.dropIdle();
            ok(k.undos() == 0 && !k.open() && k.used() == 0, "and one that is back where it began goes");
            k.close();
        }
        k.mark(Tag{2});
        k.dropIdle();
        ok(k.undos() == 1, "one with no bytes was asked for: it stays");
    }
    {   // a gesture longer than the ring (#1990): nothing to undo, and no record that anyone could write to; the next one is kept again
        static uint8_t v[600], sh[600], rg[256];
        static app::UndoJournal<Tag, 8> k;
        const app::UndoJournal<Tag, 8>::Part vp{v, sizeof v};
        k.init(&vp, 1, sh, rg, sizeof rg);
        v[599] = 1; k.take(0, sizeof v, Tag{1}); k.close();
        for (int i = 0; i < 500; i += 20) { v[i] = 1; k.take(0, sizeof v, Tag{2}); }
        for (int i = 0; i < 40; ++i) { v[(i % 25) * 20 + 3] ^= 1; k.take(0, sizeof v, Tag{2}); }
        ok(!k.undos() && !k.open(), "longer than the ring: nothing to undo, and it does not say it is open");
        k.goesOn();
        k.dropIdle();
        k.cover(0, 8);
        ok(!k.undos() && k.used() == 0, "what else is asked of it meanwhile does nothing");
        k.close();
        v[7] = 5;
        ok(k.take(0, sizeof v, Tag{3}) && k.open() && k.undoTag().id == 3 && k.undo() && v[7] == 0, "the next gesture is kept");
    }
    {   // a take that goes on and on over the same hundred places is as long as the places are
        static uint8_t v[600], sh[600], rg[2048];
        static app::UndoJournal<Tag, 8> k;
        const app::UndoJournal<Tag, 8>::Part vp{v, sizeof v};
        k.init(&vp, 1, sh, rg, sizeof rg);
        size_t used = 0;
        for (int i = 0; i < 5000; ++i) {
            v[(i * 7 % 30) * 20] = (uint8_t)(i % 250 + 1);
            v[(i * 11 % 100) * 6] = (uint8_t)(i % 250 + 1);
            k.goesOn();
            k.take(0, sizeof v, Tag{1});
            if (i == 499) used = k.used();
        }
        ok(k.undos() == 1 && k.used() == used, "a take of 5000 changes takes the room of its places: " + std::to_string(k.used()) + " for " + std::to_string(used));
        k.undo();
        bool all = true;
        for (const uint8_t b : v) all = all && !b;
        ok(all, "and one UNDO has all of it as it was");
    }
    {   // a knob turned for a long time is one gesture and one run
        uint8_t v[64] = {}, sh[64], rg[64];
        static app::UndoJournal<Tag, 4> k;
        const P vp{v, sizeof v};
        k.init(&vp, 1, sh, rg, sizeof rg);
        for (int i = 1; i <= 200; ++i) { v[8] = (uint8_t)i; k.take(0, 64, Tag{1}); }
        ok(k.undos() == 1 && k.used() < 16, "a long turn does not fill the ring");
        k.undo();
        ok(v[8] == 0, "and goes back to where it began");
        k.redo();
        ok(v[8] == 200, "and forward to where it ended");
        for (int i = 0; i < 64; ++i) if (i != 50) v[i] = (uint8_t)(v[i] + 1);   // (two runs or one: neither may come back alone)
        for (int i = 20; i < 40; ++i) v[i] = 0;
        k.close();
        uint8_t tiny[20];
        const Bytes now(v, v + 64);
        memset(v, 0, sizeof v);
        k.init(&vp, 1, sh, tiny, sizeof tiny);
        memcpy(v, now.data(), 40);
        k.take(0, 64, Tag{2});
        memcpy(v, now.data(), 64);
        k.take(0, 64, Tag{2});   // (the same gesture goes on)
        ok(k.undos() == 0 && !k.undo() && v[8] == 201 && !memcmp(sh, v, 64), "a gesture longer than the ring is not undone, and says so");
    }
    for (const bool first : {false, true}) for (const bool same : {false, true}) {   // covered: what is absorbed on one side of a gesture stays on that side, whichever of its bytes the gesture changed
        uint8_t v[64], sh[64], rg[400];
        memcpy(v, "DEMO 1\0\0", 8); memset(v + 8, 0, 56);
        static app::UndoJournal<Tag, 4> k;
        const app::UndoJournal<Tag, 4>::Part vp{v, sizeof v};
        k.init(&vp, 1, sh, rg, sizeof rg);
        if (!same) v[5] = '7';
        v[30] = 1;
        if (first) k.take(20, 64, Tag{1}), k.cover(0, 8), k.take(0, 20, Tag{1});
        else k.take(0, 64, Tag{1}), k.cover(0, 8);
        k.close();
        Bytes there(v, v + 64), here(64);
        k.undo();
        ok(!memcmp(v, "DEMO 1", 7) && !v[30], "a covered gesture goes back");
        memcpy(v, "LAMP 22", 8);
        k.absorb(0, 8);
        here.assign(v, v + 64);
        for (int i = 0; i < 3; ++i) {
            k.redo();
            ok(Bytes(v, v + 64) == there, "the other side has its own name");
            if (i == 1) { v[3] = 'X'; k.absorb(0, 8); there.assign(v, v + 64); }
            k.undo();
            ok(Bytes(v, v + 64) == here, "and this one the name it got meanwhile");
        }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
