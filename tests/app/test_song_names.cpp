// The names made for songs (app/SongNames.h): each pair once, short enough for a number, no word twice on a card.
#include <cstdio>
#include <set>
#include <string>

#include "app/CardSlots.h"
#include "app/ProjectMark.h"
#include "app/SongNames.h"
#include "HostServices.h"

using namespace app;

static int checks = 0, failed = 0;
static void ok(bool good, const std::string& what) {
    ++checks;
    if (good) return;
    ++failed;
    printf("FAIL %s\n", what.c_str());
}

int main() {
    std::set<std::string> all;
    std::string last;
    int same = 0;
    for (uint32_t i = 0; i < kNamesMade; ++i) {
        Str<24> n;
        if (!nameAt(i, n)) continue;
        const std::string name = n.c_str(), first = name.substr(0, name.find(' '));
        ok(name.size() <= 13 && all.insert(name).second, name + " is short, and comes once");
        ok(!nameOfFirmware(n.c_str()), name + " is nobody's");
        same += last == first;
        last = first;
    }
    ok(all.size() > 2500 && !same, std::to_string(all.size()) + " names, none like its neighbour");

    HostServices sv;
    static Project pj;
    makeNewProject(pj);
    CardSlots card(sv);
    std::set<std::string> words;
    for (int slot = 0; slot < kCardSlots; ++slot) {
        Str<24> n;
        nextName(card, 77, 1, n);   // the same song thirty times
        const std::string name = n.c_str();
        const size_t gap = name.find(' ');
        ok(words.insert(name.substr(0, gap)).second && words.insert(name.substr(gap + 1)).second,
           name + " shares no word with a song on the card");
        ok(nameIsFree(card, n.c_str()), "free");
        snprintf(pj.name, sizeof(pj.name), "%s 2", n.c_str());
        sv.saveSlot(slot, pj);
        card.refresh(slot);
        ok(!nameIsFree(card, n.c_str()), "and then not");
    }
    Str<24> a, b;
    const uint32_t from = nextName(card, 500, 1, a), to = nextName(card, from + 1, 1, b);
    nextName(card, to - 1, -1, b);
    ok(!strcmp(a.c_str(), b.c_str()), "one on and one back is the same name");
    static Project made,
        again;   // the name's place comes from the song's mark, and the card holds no byte after the name
    memset(made.name, 'X', sizeof(made.name) - 1);
    makeDemo(made);
    makeDemo(again);
    ok(projectMark(made) == projectMark(again), "DEMO is one song, whatever was called something longer before it");
    {
        static SampleLib lib;
        char n[kSampleNameLen];
        const auto has = [&](const char* name) { strcpy(lib.items[lib.count++].name, name); };
        const auto next = [&](const char* song, int above = 0) {
            lib.takeName(song, -1, above, n);
            return std::string(n);
        };
        ok(next("PAPER TRAM") == "PAPER TAKE 1", "a song's first take");
        for (const char* name :
             {"PAPER TAKE 2", "Paper Take 9", "PAPER TAKE 77 B", "PAPER TAKE 20260101", "TIN TAKE 40"})
            has(name);
        ok(next("PAPER KITE") == "PAPER TAKE 10", "past the highest: " + next("PAPER KITE"));
        ok(next("PAPER", 30) == "PAPER TAKE 31" && next("TIN") == "TIN TAKE 41", "each word counts for itself");
        ok(lib.takeName("PAPER", -1, 30, n, 5) == 5 && lib.takeName("PAPER", -1, 30, n, 9) == 31,
           "its own number again");
        has("PAPER TAKE 9999");
        has("PAPER TAKE 1");
        ok(next("PAPER") == "PAPER TAKE 3" && next("PAPER", 3) == "PAPER TAKE 4" && !lib.takeName("PAPER", -1, 9999, n),
           "after 9999, one that is free: " + next("PAPER"));
        ok(next("BLACKBIRDS AT NOON") == "BLACKBIR TAKE 1" && next("A/B*?") == "A-B-- TAKE 1" && next("") == "TAKE 1",
           "any song's name makes a file's name: " + next("A/B*?"));
    }
    printf("song names: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
