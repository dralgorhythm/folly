#ifndef __GFX_PAGES_PAGE_H
#define __GFX_PAGES_PAGE_H

#include <math.h>

#include "app/Accent.h"
#include "app/Fmt.h"
#include "app/Lean.h"
#include "app/Params.h"
#include "app/LaneNotes.h"
#include "app/Ui.h"
#include "gfx/Canvas.h"
#include "gfx/fonts/Fonts.h"

// A page is a file here with one draw function, declared at the end of this file, and a row in app/PanelState.h's
// FOLLY_MODES.
namespace gfx::page {

using namespace app;
namespace F = fonts;

// The shared colours: warm ink on a blue night, never grey. A dark colour here must have more blue than green: the
// panel has 6 bits of green and 5 of the others, so a dark brown comes out olive (tests/app/test_screens_golden.cpp).
constexpr uint32_t kScreenBg = 0x0c0d1c, kInk = 0xf0e8d8, kDim = 0x9a8d7c, kLine = 0x22223e, kLock = 0xd9cf5a,
                   kWarn = 0xe06650;
constexpr uint32_t kGood = 0x9cc87a, kAmber = 0xe8a640, kDark = 0x0f0b08, kRoVal = 0xb0a593, kStepOff = 0x10122a,
                   kBorrow = 0xd0a0f0;
constexpr uint32_t kStepB4 = 0x1a1c3c, kCellText = 0xddd3c2, kOffText = 0x756959, kTabLine = 0x2e2c4a,
                   kRowNow = 0x2e2c4a, kWhite = 0xfff6e6;
constexpr uint32_t kShutter = 0x5a4a78, kSlat = 0x2c2038;   // a lane that only plays another machine (PLAYS, on LANES)
// letter-spacing in 1/16 px: .02em, .04em, .06em, .1em of 16 px; -.02em of 25 px
constexpr int kLs02 = 5, kLs04 = 10, kLs06 = 15, kLsVal = -8;
// the lightest of the night shore: words are read against it
constexpr uint32_t kShoreLight = 0x201c3a;
constexpr int kHomeName = 217;   // how much of its ink a lane's name has there, unselected
constexpr int kOpacityOff = 140, kOpacity62 = 158, kOpacity75 = 191;
constexpr uint32_t kCardStock = 0xe9dcbf, kCardInk = 0x2a2018, kCardShade = 0xcdbd9c, kCardLine = 0x6b5a46;
inline uint32_t slotColour(CardSlot s) {   // by when, what or where the card changes; a Starter gold
    switch (s) {
        case CardSlot::When: return 0x5f86bf;
        case CardSlot::What: return 0xd9773f;
        case CardSlot::Where: return 0x8db45a;
        default: return 0xddb24a;
    }
}
constexpr uint32_t kHeat[cap::kRanks] = {0x5a4232, 0x964a28, 0xd4703a, 0xffdc9a};   // BREAK to PEAK
constexpr uint32_t kFrost = 0xc8e4f4;   // the embers in TEMP's frost
constexpr int kMainTop = 87, kMainH = 366;
constexpr int kFootBase = kMainH - 19;   // a line along the foot: its baseline, clear of the side capsules

// Each knob's capsule is centred over its encoder (27 mm pitch). Draw nothing else in its shape: a row of capsules is a
// row of knobs.

constexpr int kCapW = 156, kCapH = 50, kCapTopY = 6, kCapBotY = 484, kCapR = 12;
constexpr int kPillY = 448, kPillH = 28;
constexpr int kKnobCx[] = {130, 363, 597, 830};   // on the glass
constexpr int kSideW = 92, kSideH = 38, kSideY = kPillY + kPillH / 2 - kSideH / 2, kSideGap = 8;
constexpr uint32_t kCapFill = 0x100c18, kCapEdge = 0xf2ead8, kCapInk = 0xf2ead8, kCapMute = 0xb4a994;
constexpr int kCapAlpha = 200, kCapShadow = 70, kCapEdgeAlpha = 40, kCapLitAlpha = 46;
const Backdrop* mixBackdrop(const Ui& ui);   // of the page beside MIX on show, or null
const Backdrop* slotBackdrop(const Ui& ui);   // FX: of the effect on show
const Backdrop* byNight(const Backdrop* bd);
int capX(int i);   // the left edge of knob capsule i (0-3 above, 4-7 below)
void capsule(Canvas& cv, int x, int y, int w, int h, uint32_t lit = 0, int r = kCapR);   // `lit`: a colour, 0 none

// gfx/Moments.h; `scene`: a World's, else HOME's rows, where names and numbers must stay readable
void drawMoments(Canvas& cv, const UiFrameState& f, bool scene);

// The one mark of what was asked for and has not happened yet. Amber must mean nothing on a page but that it waits, for
// the bar or for the hand: tests/lint/amber.sh has the list.
inline void waitMark(Canvas& cv, const WaitingView& w, int x, int y, int wd, int h, int r) {
    cv.stroke(x, y, wd, h, 2, kAmber, false, w.beat ? 255 : 90, r);
}

struct StepView {
    StepCore c;
    // the position its note sits on, as its lane counts (app/Spelling.h stepNotch). stepView leaves this and `note` 0:
    // a page that draws notes must fill them
    int notch;
    LaneNote note;   // app/Spelling.h ownNote, or heardNote for a hit that was heard
    bool on, wrote;   // wrote: a hand wrote it (else the rhythm dealt it)
    int nLocks;   // without the chord's extras: they show as the chord
    int chord, inv, spread, strum;
    int smpOwn;   // a sampler step's own sample (-1: the lane's)
    int slice;   // a sampler step's own slice (0: AUTO)
};
StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp);
bool samplerOf(const Project& pj, int lane);
int sampleOf(const Project& pj, int lane);
int slcMode(const Project& pj, int lane);
// LEAN, for steps `pitch` px apart: how far right of their lines a lane's hits stand (left: below 0).
inline int leanPx(const Project& pj, const LaneHead& ln, int lane, int pitch) {
    return leanOf(pj, ln, lane) * pitch / cap::kTicksPerStep;
}
// With the lane's RATE and the world it rides (-1: stopped).
inline float stepSounding(const TransportView& tp, const LaneHead& ln) {
    if (!tp.playing || tp.shownStep < 0 || !ln.len) return -1.0f;
    return app::stepSounding(
        ln, riddenPlace(ln, (float)tp.shownStep + (float)tp.stepPart * (1.0f / 256.0f), tp.rideAway, tp.groundSteps),
        tp.shownPass, tp.groundSteps);
}
// ACCENT (LILT): how loud, 1..127, a hit of `vel` on the lane's step `i` shows in the pass being played (stopped: the
// first from PLAY).
struct Lift {
    int amount;   // LaneHead::accent
    uint32_t first;   // the pass's first step, counted from PLAY
    uint8_t rate;   // the lane's own (PhraseRate): the lift falls on the steps of the song, wherever the lane's fall
    uint32_t line(int i) const {
        return first + (uint32_t)(rate == PR_HALF ? 2 * i : rate == PR_DOUBLE ? (i + 1) / 2 : i);
    }
    int of(int i, int vel) const {
        return amount ? (int)(accented(amount, line(i), (float)vel * (1.0f / 127.0f)) * 127.0f + 0.5f) : vel;
    }
};
// `rate`: PR_NORMAL for a picture of what the lane played, along the song's steps.
inline Lift liftOf(const TransportView& tp, const LaneHead& ln, uint8_t rate) {
    const int n = ln.len ? ln.len : 1;
    if (!tp.playing || tp.gstep < 0 || tp.shownStep < 0) return {ln.accent, 0u, rate};
    const int at = rate == PR_NORMAL ? tp.shownStep % n : (int)stepSounding(tp, ln);
    const int gone = rate == PR_HALF ? 2 * at + ((tp.shownPass * tp.groundSteps + tp.shownStep) & 1)
        : rate == PR_DOUBLE          ? at / 2
                                     : at;
    // + 24 n: never under 0, and the threes and the beats fall where they did
    return {ln.accent, (uint32_t)(tp.gstep + 24 * n - gone), rate};
}
inline Lift liftOf(const TransportView& tp, const LaneHead& ln) { return liftOf(tp, ln, ownRate(ln)); }
// In its Ground's progression (stopped: nothing).
ChordPlace chordPlace(const Ui& ui, const TransportView& tp);
// The numeral ("IIm7") and the name in the key ("Dm7"). STACK sets how many thirds.
void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name);
int stepPitches(const Project& pj, const Ground& g, int lane, bool smp, const StepView& st, int* out);

template <int N>
void upper(Str<N>& s) {
    for (int i = 0; i < s.n; ++i)
        if (s.s[i] >= 'a' && s.s[i] <= 'z') s.s[i] = (char)(s.s[i] - 32);
}
void sampleName(Text& t, const Ui& ui, int lane);   // in capitals
inline int jr(double v) { return (int)floor(v + 0.5); }
struct Run {
    const Font* f;
    const char* s;
    uint32_t c;
    int ls;
};
int drawRuns(Canvas& cv, int x, int y, int width, int lineH, const Run* runs, int n);   // returns the y under it
int fitText(Canvas& cv, int x, int y, int w, const char* s, uint32_t c, Align a = Align::Left, int alpha = 255);
int wrapLines(const Font& f, int w, const char* s);
int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c,
             Align a);
// The lighthouse on the sampler's beach (tools/art/beach.py).
void harbour(Canvas& cv);
// A sound over the water line `mid`, `n` columns an art pixel wide, from `lo` down to it and `hi` under it: the louder
// side stands. `picked`: the colour of the columns `pick` marks. It writes the upper half of gColumns.a.
void reflect(Canvas& cv, int x, int mid, int16_t* lo, int16_t* hi, uint8_t* pick, int n, uint32_t c, uint32_t picked);
// The lowest and highest (0 at least) of a stretch of a sound, looked at in a dozen places.
void stretch(const int16_t* data, uint32_t from, uint32_t to, uint32_t length, int& lo, int& hi);
int textTopFromBaseline(const Font& f, int baseline);
void caption(Canvas& cv, const char* s);
void note(Canvas& cv, const char* s);   // top left: what a page adds to the place the footer names; nothing for ""
void footer(Canvas& cv, const char* s);
void drawNeeds(Canvas& cv, const char* what,
               uint32_t acc);   // top right: what the turned knob waits for; null: nothing
void sleeveTag(Canvas& cv, int right, int y, const char* s, uint32_t c);
void trialTag(Canvas& cv, int right, int y);   // the sound is heard, and not the lane's yet
int trialTagW();
bool hearsLive(Text& t, const Project& pj);   // false, and nothing said: it hears no lane that plays what Folly hears
void nothingFrom(Text& t, const Project& pj);   // what LIVE and REC listen to, when nothing came yet

void drawPlay(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawStepMode(Canvas&, const Ui&, const UiFrameState&, uint32_t);
const Backdrop* houseBackdrop();
void drawSound(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawMixer(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawFiles(Canvas&, const Ui&, uint32_t acc);   // drawBrowse, on FILES
void drawBrowse(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawInfo(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawProject(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawLanes(Canvas&, const Ui&, const UiFrameState&);
void drawCables(Canvas&, const Ui&, const UiFrameState&);
void drawTaught(Canvas&, const Ui&);
void drawFinds(Canvas&, const Ui&, uint32_t);
const Backdrop* findsBackdrop(const Ui&);   // as it is with nothing there
void drawSlots(Canvas&, const Ui&, const UiFrameState&, uint32_t);
const Backdrop* emptyBackdrop();
void drawEmpty(Canvas&, const Ui&, const UiFrameState&);
void drawRecord(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawSave(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawMovers(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawRow(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawDeck(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void coverWithShore(Canvas&, int top, int foot);   // in whole rows of art pixels, over what a page drew there
void drawHand(Canvas&, const Ui&, const UiFrameState&, uint32_t);

}   // namespace gfx::page

#endif
