// The credits page: whose work it is, what inspired it, who lives in it. The first two are whole in
// web/manual/credits.md, THIRD_PARTY_NOTICES.md and docs/INSPIRATION.md, and must be true there too. Who lives in it
// (docs/PEOPLE.md) is said here only.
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

    {"BANDS", "RADIOHEAD, GORILLAZ, JUSTICE", "made the sound we were after"},
    {"WHIMSY", "GOLD PANDA, DETEKTIVBYRÅN", "and the whimsy in it"},
    {"PICTURES", "TEENAGE ENGINEERING", "gave every sound a picture of its own"},
    {"WOODWORK", "LOVE HULTÉN", "builds instruments you want to look at"},
    {"STEPS", "ELEKTRON AND TORSO", "showed how much one step can hold"},
    {"DRUMS", "XLN AUDIO", "made XO, which gave us Another Drummer"},
    {"IDEAS", "KORG, ASM, SYNTHSTROM AND MORE", "taught us the rest"},

    {"FERN", "FERN", "the dog in the teal harness"},
    {"MILO", "MILO", "the black and white cat"},
    {"TINY", "TINY", "the ginger cat"},
    {"CHARLIE", "CHARLIE", "the leopard gecko in SANDPILE"},
    {"SNAKE", "SNAKE", "the ball python in AMP"},
    {"SMITH", "THE SMITH", "hammers in AMP"},
    {"CELLIST", "THE CELLIST", "plays next door, in BOW"},
    {"KEEPER", "THE KEEPER", "holds up the lantern in DELAY"},
    {"POSTIE", "THE POSTIE", "walks the round in RINGING"},
    {"OWLS", "THE FOUR OWLS", "sit up late in OWLS"},
    {"BIRDS", "THE BIRDS", "come from northern Minnesota"},
    {"ANIMALS", "FOX, HARE, FROG AND TURTLE", "wait to be found in FINDS"},

    {"YOU", "AND YOU", "in the mustard coat, for playing"},
};
constexpr int kThankCount = (int)(sizeof(kThanks) / sizeof(kThanks[0]));
// before the first boat
inline constexpr Thank kThanksTitle = {"FOLLY", nullptr, "free software, GPL 3 or later, no warranty"};

}   // namespace app
