// The credits page: whose work it is, what inspired it, who lives in it. The first two are whole in
// web/manual/credits.md, THIRD_PARTY_NOTICES.md and docs/INSPIRATION.md, and must be true there too. Who lives in it
// (docs/PEOPLE.md) is said here only.
#pragma once

namespace app {

enum class ThankPart : unsigned char { Work, Inspired, Cast, You };
inline constexpr const char* kThankParts[] = {"WHOSE WORK IS IN FOLLY", "DEVICES AND MAKERS THAT INSPIRED US",
                                              "WHO LIVES HERE", ""};
struct Thank {
    ThankPart part;
    const char* knob;   // as short as the capsule
    const char* name;   // this and `what`: as short as a bubble, two of which stand side by side
    const char* what;
};
inline constexpr Thank kThanks[] = {
    {ThankPart::Work, "RANDOMWAVES", "RANDOMWAVES", "the Drumboy Pro and its firmware"},
    {ThankPart::Work, "ULF", "ULF SANDFROST", "Nemesis, which Folly grew from"},
    {ThankPart::Work, "EMILIE", "EMILIE GILLET", "Plaits, which taught our engines"},
    {ThankPart::Work, "DANIGB", "DANIGB", "tonal.js, which names the chords"},
    {ThankPart::Work, "STARGAZERS", "DAVID NASH AND STELLARIUM", "the stars and their stories"},
    {ThankPart::Work, "SOUNDS", "VERSILIAN AND KARORYFER", "and more, who gave recordings"},
    {ThankPart::Work, "DRUMMERS", "THE GROOVE MIDI DATASET", "the drummers in our breaks"},

    {ThankPart::Inspired, "OP-1", "OP-1", "by Teenage Engineering"},
    {ThankPart::Inspired, "EP-133", "EP-133 K.O. II", "by Teenage Engineering"},
    {ThankPart::Inspired, "DIGITAKT", "DIGITAKT II", "by Elektron"},
    {ThankPart::Inspired, "T-1", "T-1", "by Torso Electronics"},
    {ThankPart::Inspired, "HYDRASYNTH", "HYDRASYNTH", "by ASM"},
    {ThankPart::Inspired, "XO", "XO", "by XLN Audio"},
    {ThankPart::Inspired, "DELUGE", "DELUGE", "by Synthstrom Audible"},
    {ThankPart::Inspired, "NTS-1", "NTS-1 MKII", "by Korg"},
    {ThankPart::Inspired, "ANYMA PHI", "ANYMA PHI", "by Aodyo"},
    {ThankPart::Inspired, "O&C", "ORNAMENT & CRIME", "with Phazerville's firmware"},
    {ThankPart::Inspired, "HX STOMP", "HX STOMP", "by Line 6"},
    {ThankPart::Inspired, "MS-70CDR", "MS-70CDR", "by Zoom"},
    {ThankPart::Inspired, "SYNTAX", "SYNTAX ERROR", "by Alexander Pedals"},
    {ThankPart::Inspired, "DOODLE", "DOODLESTATION", "by Love Hultén"},

    {ThankPart::Cast, "FERN", "FERN", "the dog in the teal harness"},
    {ThankPart::Cast, "MILO", "MILO", "the black and white cat"},
    {ThankPart::Cast, "TINY", "TINY", "the ginger cat"},
    {ThankPart::Cast, "CHARLIE", "CHARLIE", "the leopard gecko in SANDPILE"},
    {ThankPart::Cast, "SNAKE", "SNAKE", "the ball python in AMP"},
    {ThankPart::Cast, "SMITH", "THE SMITH", "hammers in AMP"},
    {ThankPart::Cast, "CELLIST", "THE CELLIST", "plays next door, in BOW"},
    {ThankPart::Cast, "KEEPER", "THE KEEPER", "holds the lantern in DELAY"},
    {ThankPart::Cast, "POSTIE", "THE POSTIE", "walks the round in RINGING"},
    {ThankPart::Cast, "SHOPKEEPER", "THE SHOPKEEPER", "buys what you play, in PAWNSHOP"},
#if DBOY_LIVE
    {ThankPart::Cast, "BAKER", "THE BAKER", "up before dawn, in LIVE"},
#endif
    {ThankPart::Cast, "OWLS", "THE FOUR OWLS", "sit up late in OWLS"},
    {ThankPart::Cast, "BIRDS", "THE BIRDS", "come from northern Minnesota"},
    {ThankPart::Cast, "ANIMALS", "FOX, HARE, FROG AND TURTLE", "wait to be found in FINDS"},

    {ThankPart::You, "YOU", "AND YOU", "in the mustard coat, for playing"},
};
constexpr int kThankCount = (int)(sizeof(kThanks) / sizeof(kThanks[0]));
// bubbles up together; the last thank-you has a place of its own
constexpr int kThanksAtOnce = 5, kThankPlaces = kThanksAtOnce + 1;
// before the first bubble
inline constexpr Thank kThanksTitle = {ThankPart::You, "FOLLY", nullptr, "free software, GPL 3 or later, no warranty"};

}   // namespace app
