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
        Str<16> n;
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
        Str<16> n;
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
    Str<16> a, b;
    const uint32_t from = nextName(card, 500, 1, a), to = nextName(card, from + 1, 1, b);
    nextName(card, to - 1, -1, b);
    ok(!strcmp(a.c_str(), b.c_str()), "one on and one back is the same name");
    static Project made,
        again;   // the name's place comes from the song's mark, and the card holds no byte after the name
    memset(made.name, 'X', sizeof(made.name) - 1);
    makeDemo(made);
    makeDemo(again);
    ok(projectMark(made) == projectMark(again), "DEMO is one song, whatever was called something longer before it");
    printf("song names: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
