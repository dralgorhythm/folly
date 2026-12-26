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

// What the pages share: their colours, the frame's capsules, a lane's steps, and a few ways to set text. A page is one file beside this one
// with one draw function, declared at the end of this file and given its row in app/PanelState.h's FOLLY_MODES.
namespace gfx::page {

using namespace app;
namespace F = fonts;

// ---- the shared colours: warm ink on a night that is blue, never grey or brown. The panel has 5 bits of red and blue and 6 of green, so a dark brown
// comes out olive on it: a dark colour here has more blue than green (tests/app/test_screens_golden.cpp)
constexpr uint32_t kScreenBg = 0x0c0d1c, kInk = 0xf0e8d8, kDim = 0x9a8d7c, kLine = 0x22223e, kLock = 0xd9cf5a, kWarn = 0xe06650;
constexpr uint32_t kGood = 0x9cc87a, kAmber = 0xe8a640, kDark = 0x0f0b08, kRoVal = 0xb0a593, kStepOff = 0x10122a, kBorrow = 0xd0a0f0;
constexpr uint32_t kStepB4 = 0x1a1c3c, kCellText = 0xddd3c2, kOffText = 0x756959, kTabLine = 0x2e2c4a, kRowNow = 0x2e2c4a, kWhite = 0xfff6e6;
// letter-spacing in 1/16 px: .02em, .04em, .06em, .1em of 16 px; -.02em of 25 px
constexpr int kLs02 = 5, kLs04 = 10, kLs06 = 15, kLs10 = 26, kLsVal = -8;
constexpr uint32_t kShoreLight = 0x201c3a;   // the lightest of the night shore under HOME and the lists: words are read against it
constexpr int kHomeName = 217;               // how much of its ink a lane's name has there, unselected
constexpr int kOpacityOff = 140, kOpacity60 = 153, kOpacity62 = 158, kOpacity75 = 191, kOpacity85 = 217;
// card stock and ink: the hand's cards and BROWSE's sleeves
constexpr uint32_t kCardStock = 0xe9dcbf, kCardInk = 0x2a2018, kCardShade = 0xcdbd9c, kCardLine = 0x6b5a46;
inline uint32_t slotColour(CardSlot s) {   // the band of a card: when, what or where it changes; a Starter gold
    switch (s) {
        case CardSlot::When: return 0x5f86bf;
        case CardSlot::What: return 0xd9773f;
        case CardSlot::Where: return 0x8db45a;
        default: return 0xddb24a;
    }
}
constexpr uint32_t kHeat[cap::kRanks] = {0x5a4232, 0x964a28, 0xd4703a, 0xffdc9a};   // Energy's embers, BREAK to PEAK
constexpr uint32_t kFrost = 0xc8e4f4;   // TEMP's frost, and the embers in it
constexpr int kMainTop = 87, kMainH = 366;
constexpr int kFootBase = kMainH - 19;   // a line of text along the foot: its baseline, clear of the side capsules

// the frame (design 5, the visual package's chrome(), U05 #393): translucent capsules floating over a full-bleed scene. Eight knob
// capsules, each centred over its encoder (control-clarity audit finding 2: the encoders sit at 27 mm pitch, x ~130/363/597/830 px), and
// one row above the bottom capsules: the transport on the left, the pill in the middle (the page, its key, its faces, the ten lanes) and the
// Ground and bar on the right. Nothing else is drawn in a knob capsule's shape, so a row of capsules is a row of knobs.

constexpr int kCapW = 156, kCapH = 50, kCapTopY = 6, kCapBotY = 484, kCapR = 12;
constexpr int kPillY = 448, kPillH = 28;
constexpr int kKnobCx[] = {130, 363, 597, 830};   // the encoders' centres on the glass (audits/control-clarity fig1)
constexpr int kSideW = 92, kSideH = 38, kSideY = kPillY + kPillH / 2 - kSideH / 2, kSideGap = 8;
constexpr uint32_t kCapFill = 0x100c18, kCapEdge = 0xf2ead8, kCapInk = 0xf2ead8, kCapMute = 0xb4a994;
constexpr int kCapAlpha = 200, kCapShadow = 70, kCapEdgeAlpha = 40, kCapLitAlpha = 46;
const Backdrop* mixBackdrop(const Ui& ui);   // the place of the page beside MIX on show, or null
const Backdrop* slotBackdrop(const Ui& ui);   // FX: the place of the effect on show
const Backdrop* byNight(const Backdrop* bd);   // ... with every colour near the dark (gfx/Screen.cpp)
int capX(int i);   // the left edge of knob capsule i (0-3 above, 4-7 below)
void capsule(Canvas& cv, int x, int y, int w, int h, uint32_t lit = 0, int r = kCapR);   // `lit`: a colour, 0 none

void drawMoments(Canvas& cv, const UiFrameState& f, bool scene);   // gfx/Moments.h, over a World's scene, or HOME's rows: there the names and numbers stay readable
enum class FrostOver : uint8_t { Words, Sound, Scene };   // what a page has at its sides: words, a picture with a line of words over and under it (note(), footer()), or a picture
void drawFrost(Canvas& cv, float frost, FrostOver over);   // TEMP held, on every page: far in over a picture and beside the knobs, and only in the margins where there are words

// The one mark of a thing asked for that has not happened yet (a mute, a card, a chord, a Ground): an amber outline round it, pulsing on the beat
// until it lands. Amber means nothing else on a page: it waits, for the bar or for the hand (a sound on trial, TEMP's way home). tests/lint/amber.sh has the list.
inline void waitMark(Canvas& cv, const WaitingView& w, int x, int y, int wd, int h, int r) { cv.stroke(x, y, wd, h, 2, kAmber, false, w.beat ? 255 : 90, r); }

struct StepView {
    StepCore c;
    int notch;          // the position its note sits on, as its lane counts (app/Spelling.h stepNotch): where the page that draws notes filled it (STEP's
                        // stepOf); stepView leaves 0, for HOME and DECK draw every step and none of its notes
    LaneNote note;      // ... and the note itself, as the lens reads it (app/Spelling.h ownNote, or heardNote for a hit that was heard): filled with notch
    bool on, eu, ov;    // it plays (rhythm and tap together), the rhythm has a hit here, the tap flag is set
    int nLocks;         // its parameter locks (the chord's extras are not counted: they show as the chord)
    int chord, inv, spread, strum;
    int smpOwn;         // a sampler step's own sample (-1: the lane's)
    int slice;          // a sampler step's own slice (0: AUTO)
};
StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp);
bool samplerOf(const Project& pj, int lane);
int sampleOf(const Project& pj, int lane);
int slcMode(const Project& pj, int lane);
// LEAN in a picture whose steps are `pitch` px apart: how far right of their lines a lane's hits stand (left: below 0)
inline int leanPx(const Project& pj, const LaneHead& ln, int lane, int pitch) { return leanOf(pj, ln, lane) * pitch / cap::kTicksPerStep; }
// Where the playhead is on a lane's own steps, its RATE, the world it rides and all (-1: stopped)
inline float stepSounding(const TransportView& tp, const LaneHead& ln) {
    if (!tp.playing || tp.shownStep < 0 || !ln.len) return -1.0f;
    return app::stepSounding(ln, riddenPlace(ln, (float)tp.shownStep + (float)tp.stepPart * (1.0f / 256.0f), tp.rideAway, tp.groundSteps), tp.shownPass, tp.groundSteps);
}
// ACCENT (LILT) in a picture: how loud, 1..127, a hit of `vel` on the lane's step `i` shows in the pass being played (stopped: the first from PLAY)
struct Lift {
    int amount;        // LaneHead::accent
    uint32_t first;    // the pass's first step, counted from PLAY
    uint8_t rate;      // the lane's own (PhraseRate): the lift falls on the steps of the song, wherever the lane's fall
    uint32_t line(int i) const { return first + (uint32_t)(rate == PR_HALF ? 2 * i : rate == PR_DOUBLE ? (i + 1) / 2 : i); }
    int of(int i, int vel) const { return amount ? (int)(accented(amount, line(i), (float)vel * (1.0f / 127.0f)) * 127.0f + 0.5f) : vel; }
};
// `rate`: PR_NORMAL for a picture of what the lane played, along the song's steps
inline Lift liftOf(const TransportView& tp, const LaneHead& ln, uint8_t rate) {
    const int n = ln.len ? ln.len : 1;
    if (!tp.playing || tp.gstep < 0 || tp.shownStep < 0) return {ln.accent, 0u, rate};
    const int at = rate == PR_NORMAL ? tp.shownStep % n : (int)stepSounding(tp, ln);
    const int gone = rate == PR_HALF ? 2 * at + ((tp.shownPass * tp.groundSteps + tp.shownStep) & 1) : rate == PR_DOUBLE ? at / 2 : at;
    return {ln.accent, (uint32_t)(tp.gstep + 24 * n - gone), rate};   // (+ 24 n: never under 0, and the threes and the beats fall where they did)
}
inline Lift liftOf(const TransportView& tp, const LaneHead& ln) { return liftOf(tp, ln, ownRate(ln)); }
// Where the lane on show stands in its Ground's progression while it plays (nothing: stopped)
ChordPlace chordPlace(const Ui& ui, const TransportView& tp);
// A chord of `scale` on `degree`, as HARMONY names it: its numeral ("IIm7") and its name in the key ("Dm7"). STACK sets how many thirds.
void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name);
int stepPitches(const Project& pj, const Ground& g, int lane, bool smp, const StepView& st, int* out);

template <int N>
void upper(Str<N>& s) {
    for (int i = 0; i < s.n; ++i) if (s.s[i] >= 'a' && s.s[i] <= 'z') s.s[i] = (char)(s.s[i] - 32);
}
void sampleName(Text& t, const Ui& ui, int lane);   // adds a sampler lane's sample in capitals, as every other lane's sound reads
inline int jr(double v) { return (int)floor(v + 0.5); }
// A run of text that wraps at spaces inside `width` (CSS normal wrapping), as segments with their own font and colour.
struct Run {
    const Font* f;
    const char* s;
    uint32_t c;
    int ls;
};
int drawRuns(Canvas& cv, int x, int y, int width, int lineH, const Run* runs, int n);   // returns the y under it
int fitText(Canvas& cv, int x, int y, int w, const char* s, uint32_t c, Align a = Align::Left, int alpha = 255);
int wrapLines(const Font& f, int w, const char* s);   // how many lines wrapText would take
int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c, Align a);
// The lighthouse on the sampler's beach by night (tools/art/beach.py) has its lamp lit
void harbour(Canvas& cv);
// A sound over the water line `mid`, `n` columns an art pixel wide: from `lo` down to it and `hi` under it. The louder side stands, its reflection lies there. `picked`: the colour of the
// columns `pick` marks. The upper half of gColumns.a is its own to use.
void reflect(Canvas& cv, int x, int mid, int16_t* lo, int16_t* hi, const uint8_t* pick, int n, uint32_t c, uint32_t picked);
// The lowest and highest (0 at least) of a stretch of a sound, looked at in a dozen places
void stretch(const int16_t* data, uint32_t from, uint32_t to, uint32_t length, int& lo, int& hi);
int textTopFromBaseline(const Font& f, int baseline);
void caption(Canvas& cv, const char* s);
void note(Canvas& cv, const char* s);   // top left: what a page adds to the place the footer names; nothing for ""
void footer(Canvas& cv, const char* s);

// the pages, a file each
void drawPlay(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawStepMode(Canvas&, const Ui&, const UiFrameState&, uint32_t);
const Backdrop* houseBackdrop();
void drawSound(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawMixer(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawBrowse(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawInfo(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawProject(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawFinds(Canvas&, const Ui&, uint32_t);   // INFO's third face: a place, and what has turned up in it
const Backdrop* findsBackdrop(const Ui&);              // ... as it is with nothing there
void findLamp(Canvas&, const Ui&, int key, int cx, int cy, uint32_t);   // in the pill, over its lane key: lit when it is found
void drawSlots(Canvas&, const Ui&, const UiFrameState&, uint32_t);
const Backdrop* emptyBackdrop();   // a place that holds nothing yet (EmptyPlace.cpp)
void drawEmpty(Canvas&, const Ui&, const UiFrameState&);
void drawRecord(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawSave(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawMovers(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawSource(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawStones(Canvas&, const Ui&, const UiFrameState&, uint32_t, bool heard = false);   // ... on a lane that plays its own steps or a phrase (Stones.cpp)
int strayAlpha(const LaneHead& ln, const Sound& s);
void drawRow(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void drawDeck(Canvas&, const Ui&, const UiFrameState&, uint32_t);
void coverWithShore(Canvas&, int top, int foot);   // our own shore by night in whole rows of art pixels, over what a page drew there
void drawHand(Canvas&, const Ui&, const UiFrameState&, uint32_t);

}  // namespace gfx::page

#endif
