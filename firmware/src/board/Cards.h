#pragma once
#include "board/Session.h"

// The newest cards' runs (docs/BOARD_TESTING.md); a new card's table replaces the oldest. A card's build links only the
// parts and scenes that a run here names.
namespace board {

// then: the next build on the card, a release if no table has the name
struct SessionCard {
    const char* id;
    const SessionRun* runs;
    int count;
    const char* then = nullptr;
    const char* home = nullptr;   // every run's folder, when its songs hold what a release may not know
};
namespace cards {
constexpr int kWorldsSecs = 124;
// 1.2: nobody needed. The files first: what they cost is 1.3's question (#2546)
inline constexpr SessionRun kK27[] = {
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"files gov", 520, SessionScene::Demo, 1, LoadNone, 900, 4000, FxPlain, SessionParts::Files},
    {"newest gov", 520, SessionScene::Demo, 1, LoadNone, 420, 4000, FxPlain, SessionParts::Newest},
    {"live gov", 520, SessionScene::Demo, 1, LoadNone, 300, 4000, FxPlain, SessionParts::Live},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 400, 4000, FxPlain, SessionParts::Slots},
    {"worlds", 520, SessionScene::Demo, 1, LoadNone, kWorldsSecs, 4000, FxPlain, SessionParts::Worlds},
    {"hands 410 to 419", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 410},
};
// 1.2 before its release: what changed since K27, and the hands, in half an hour
inline constexpr SessionRun kK28[] = {
    {"newest gov", 520, SessionScene::Demo, 1, LoadNone, 490, 4000, FxPlain, SessionParts::Newest},
    {"live gov", 520, SessionScene::Demo, 1, LoadNone, 300, 4000, FxPlain, SessionParts::Live},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"live pages", 520, SessionScene::Song, 1, LoadViews, 600, 4000},
    {"hands 420 to 429", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 420},
};
#ifdef DBOY_TEST_CARDS
// tests/storage/test_card.cpp: two builds that a card compares, the first with cables and a person's run
inline constexpr SessionRun kT1[] = {
    {"cables", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::Cables},
    {"by hand", 520, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"hands 0 to 9", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 0},
};
inline constexpr SessionRun kT1B[] = {
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
};
#endif
}   // namespace cards

#define DBOY_CARD(id, runs, ...) {id, runs, (int)(sizeof(runs) / sizeof(runs[0])), ##__VA_ARGS__}
// a name is matched by its start: T1B before T1
inline constexpr SessionCard kCards[] = {
#ifdef DBOY_TEST_CARDS
    DBOY_CARD("T1B", cards::kT1B, "PLAY"), DBOY_CARD("T1", cards::kT1, "T1B"),
#endif
    DBOY_CARD("K27", cards::kK27, "PLAY", kLiveHome), DBOY_CARD("K28", cards::kK28, "PLAY", kLiveHome)};
#undef DBOY_CARD
inline constexpr int kCardCount = (int)(sizeof(kCards) / sizeof(kCards[0]));

template <class Is>
constexpr bool anyRun(Is is) {
    for (const SessionCard& c : kCards)
        for (int i = 0; i < c.count; ++i)
            if (is(c.runs[i])) return true;
    return false;
}
// Elsewhere, as in the tests, every part is there.
template <SessionParts P>
inline constexpr bool kPlayed = !kBoardSessions || anyRun([](const SessionRun& r) { return r.parts == P; });
template <SessionScene S>
inline constexpr bool kShown = !kBoardSessions || anyRun([](const SessionRun& r) { return r.scene == S; });

}   // namespace board
