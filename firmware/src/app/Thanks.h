// The credits page. The whole list, with every licence, is web/manual/credits.md and THIRD_PARTY_NOTICES.md: what is
// said here has to be true there too.
#pragma once

namespace app {

struct Thank {
    const char* knob;   // as short as the capsule
    const char* name;
    const char* what;
};
inline constexpr Thank kThanks[] = {
    {"RANDOMWAVES", "RANDOMWAVES", "made the Drumboy Pro and its original firmware"},
    {"ULF", "ULF SANDFROST", "wrote Nemesis, the firmware Folly grew from"},
    {"EMILIE", "EMILIE GILLET", "wrote Plaits, which our engines learned from"},
    {"DANIGB", "DANIGB", "wrote tonal.js, which names the chords"},
    {"STARGAZERS", "DAVID NASH AND STELLARIUM", "kept the stars and their stories"},
    {"SOUNDS", "VERSILIAN, KARORYFER AND MORE", "gave their recordings away"},
    {"DRUMMERS", "THE GROOVE MIDI DATASET", "lent the breaks their drummers"},
    {"YOU", "AND YOU", "for playing"},
};
constexpr int kThankCount = (int)(sizeof(kThanks) / sizeof(kThanks[0]));
// before the first boat
inline constexpr Thank kThanksTitle = {"FOLLY", nullptr, "free software, GPL 3 or later, no warranty"};

}   // namespace app
