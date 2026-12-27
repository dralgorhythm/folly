// Whom Folly thanks on its own screen: the credits, the page after FINDS (app/modes/CreditsMode.h, gfx::drawThanks). A row is a paper boat. The whole list, with
// every licence, is web/manual/credits.md and THIRD_PARTY_NOTICES.md: what is said here has to be true there too.
#pragma once

namespace app {

struct Thank {
    const char* knob;   // on THANKS, as the capsule has room
    const char* name;
    const char* what;
};
inline constexpr Thank kThanks[] = {
    {"ULF", "ULF SANDFROST", "wrote Nemesis, which Folly is built on"},
    {"RANDOMWAVES", "RANDOMWAVES", "made the Drumboy Pro"},
    {"EMILIE", "EMILIE GILLET", "wrote Plaits, which Nemesis was built on"},
    {"DANIGB", "DANIGB", "wrote tonal.js, which names the chords"},
    {"STARGAZERS", "DAVID NASH AND STELLARIUM", "kept the stars and their stories"},
    {"SOUNDS", "VERSILIAN, KARORYFER AND MORE", "gave their recordings away"},
    {"DRUMMERS", "THE GROOVE MIDI DATASET", "lent the breaks their drummers"},
    {"YOU", "AND YOU", "for playing"},
};
constexpr int kThankCount = (int)(sizeof(kThanks) / sizeof(kThanks[0]));
inline constexpr Thank kThanksTitle = {"FOLLY", nullptr, "free software, GPL 3 or later, no warranty"};   // before the first boat, under the word in stone

}  // namespace app
