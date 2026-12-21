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
    j.init(block.data(), shadow.data(), size, ring.data(), room);
    std::vector<Bytes> past{block};   // past[at] is the block now
    std::vector<int> tags;
    size_t at = 0;
    long undone = 0, redone = 0, forgotten = 0;
    bool good = true, named = true;
    for (int step = 0; step < 3000 && good; ++step) {
        const size_t what = r(10);
        if (what < 5) {
            const Bytes before = block;
            const Tag t{step};
            for (int k = 0; k < takes; ++k) {
                const size_t n = 1 + r(most), from = r(size - n + 1);
                for (size_t i = 0; i < n; i += 1 + r(12)) block[from + i] = (uint8_t)rng();
                j.take(block.data(), 0, size, t);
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
            const bool did = j.undo(block.data());
            good = good && did == could;
            if (did) { --at; ++undone; }
            else forgotten += at > 0;
        } else {
            const bool could = at + 1 < past.size();
            if (j.redos()) named = named && j.redoTag().id == tags[at];
            const bool did = j.redo(block.data());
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
    j.init(b, s, sizeof b, ring, sizeof ring);
    b[40] = 9;
    ok(!j.take(b, 0, 32, Tag{1}) && !j.open(), "nothing in the range");
    ok(j.take(b, 32, 64, Tag{2}) && j.undos() == 1, "found where it is");
    j.close();
    j.undo(b);
    ok(b[40] == 0 && j.redos() == 1, "undone");
    b[3] = 1;
    j.take(b, 0, 64, Tag{3});
    ok(j.redos() == 0 && j.undos() == 1, "a new gesture drops the redo");
    {   // a knob turned for a long time is one gesture and one run
        uint8_t v[64] = {}, sh[64], rg[64];
        static app::UndoJournal<Tag, 4> k;
        k.init(v, sh, sizeof v, rg, sizeof rg);
        for (int i = 1; i <= 200; ++i) { v[8] = (uint8_t)i; k.take(v, 0, 64, Tag{1}); }
        ok(k.undos() == 1 && k.used() < 16, "a long turn does not fill the ring");
        k.undo(v);
        ok(v[8] == 0, "and goes back to where it began");
        k.redo(v);
        ok(v[8] == 200, "and forward to where it ended");
        for (int i = 0; i < 64; ++i) if (i != 50) v[i] = (uint8_t)(v[i] + 1);   // (two runs or one: neither may come back alone)
        for (int i = 20; i < 40; ++i) v[i] = 0;
        k.close();
        uint8_t tiny[20], at0[64];
        memset(at0, 0, sizeof at0);
        k.init(at0, sh, sizeof at0, tiny, sizeof tiny);
        k.take(v, 0, 64, Tag{2});
        ok(k.undos() == 0 && !k.undo(v) && v[8] == 201 && !memcmp(sh, v, 64), "a gesture longer than the ring is not undone, and says so");
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
