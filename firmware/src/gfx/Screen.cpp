#include "gfx/Screen.h"

#include <math.h>

#include "app/Cards.h"
#include "app/Fmt.h"
#include "app/KeyMap.h"
#include "app/MidiMap.h"
#include "app/Panel.h"
#include "app/Roles.h"
#include "app/StepNote.h"
#include "app/Theory.h"
#include "app/ListenFrom.h"
#include "app/modes/ListenMode.h"
#include "app/modes/SourceMode.h"
#include "app/PhraseBank.h"
#include "app/modes/SoundMode.h"
#include "audio/Listens.h"
#include "app/modes/Views.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "app/WaveLib.h"
#include "engines/Prism.h"
#include "gfx/ArtPixel.h"
#include "gfx/PrismFace.h"
#include "gfx/TrackerLayout.h"
#include "gfx/fonts/Fonts.h"
#include "views/WorldView.h"

namespace gfx {

using namespace app;
namespace F = fonts;

// ---- a lane's steps as the screens read them (v10: the step core, its locks in the Ground's pool, the Euclid rhythm in the lane head)
namespace {
struct StepView {
    StepCore c;
    bool on, eu, ov;    // it plays (rhythm and tap together), the rhythm has a hit here, the tap flag is set
    int nLocks;         // its parameter locks (the chord's extras are not counted: they show as the chord)
    int chord, inv, spread, strum;
    int smpOwn;         // a sampler step's own sample (-1: the lane's)
    int slice;          // a sampler step's own slice (0: AUTO)
};
StepView stepView(const Ground& g, int lane, int i, bool fill, bool smp) {
    StepView v;
    const LaneHead& h = g.lanes[lane];
    const int pos = stepPos(lane, i);
    v.c = stepAt(g, lane, i);
    v.ov = stepOn(v.c);
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    v.eu = h.source == SRC_EUCLID && h.len && euclidHit(h.len, k, h.euR, i % h.len);
    v.on = v.eu != v.ov;
    int first = 0;
    const int n = findLocks(g, pos, &first);
    v.nLocks = 0;
    for (int j = 0; j < n; ++j) if (g.locks[first + j].key < kLockStep) ++v.nLocks;
    v.chord = clampi(lockValue(g, pos, lockKeyOfStep(LS_CHORD), 0), 0, kChordCount - 1);
    v.inv = lockValue(g, pos, lockKeyOfStep(LS_INV), 0);
    v.spread = lockValue(g, pos, lockKeyOfStep(LS_SPREAD), 0);
    v.strum = lockValue(g, pos, lockKeyOfStep(LS_STRUM), 0);
    v.smpOwn = smp ? lockValue(g, pos, Panel::kSampleKey, -1) : -1;
    v.slice = smp ? lockValue(g, pos, (uint8_t)(lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE), 0) : 0;
    return v;
}
bool samplerOf(const Project& pj, int lane) { return pj.sounds[lane].engine == core::unit::Sampler; }
int sampleOf(const Project& pj, int lane) { return pj.sounds[lane].params[Panel::kSampleKey]; }
int slcMode(const Project& pj, int lane) { return pj.sounds[lane].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE]; }
// the notes a step plays: its chord on the lane's root, in the project's scale (a sampler: semitones), as the sequencer works them out
int stepPitches(const Project& pj, const LaneHead& l, bool smp, const StepView& st, int* out) {
    const int n = chordNotes((smp ? 0 : l.root) + st.c.note, st.chord, st.inv, st.spread, out);
    for (int i = 0; i < n; ++i) out[i] = smp ? clampi(out[i], -48, 48) : clampi(scaleNote(out[i], pj.key, pj.scale), 0, 127);
    return n;
}
}  // namespace

// ---- the mockup's colours (CSS :root and the rules that use them)
constexpr uint32_t kScreenBg = 0x14110e, kInk = 0xf0e8d8, kDim = 0x8a7e6e, kLine = 0x2e2721, kLock = 0xd9cf5a, kWarn = 0xe06650;
constexpr uint32_t kGood = 0x9cc87a, kAmber = 0xe8a640, kDark = 0x0f0b08, kRoVal = 0xb0a593, kMeterBg = 0x1e1915, kStepOff = 0x1c1814;
constexpr uint32_t kStepB4 = 0x231d18, kCellText = 0xddd3c2, kOffText = 0x4f463c, kTabLine = 0x3a3129, kListLine = 0x1a1612, kWhite = 0xfff6e6;
// letter-spacing in 1/16 px: .02em, .04em, .06em, .1em of 16 px; -.02em of 25 px
constexpr int kLs02 = 5, kLs04 = 10, kLs06 = 15, kLs10 = 26, kLsVal = -8;
constexpr int kOpacity28 = 71, kOpacity60 = 153, kOpacity62 = 158, kOpacity70 = 179, kOpacity75 = 191, kOpacity85 = 217;
// card stock and ink: HAND's cards and BROWSE's sleeves
constexpr uint32_t kCardStock = 0xe9dcbf, kCardInk = 0x2a2018, kCardShade = 0xcdbd9c, kCardLine = 0x6b5a46;
constexpr int kMainTop = 87, kMainH = 366;

// The per-mode draw entry points (defined below), plus a STEP wrapper that picks the tracker when it is open.
static void drawPlay(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawStepMode(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawSound(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawMixer(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawBrowse(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawProject(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawInfo(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawFx(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawSave(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawRecord(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawWorld(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawListen(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static void drawSource(Canvas&, const Ui&, const UiFrameState&, uint32_t);
static int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c, Align a);

// One table per Mode (order matches enum class Mode): the view's draw entry point, its accent, and its corner name.
struct ModeView {
    void (*draw)(Canvas&, const Ui&, const UiFrameState&, uint32_t);
    uint32_t accent;
    const char* name;
};
static constexpr ModeView kModeViews[] = {
    {drawPlay,     0x5cb8b0, "PLAY"},
    {drawStepMode, 0xe8a640, "STEP"},
    {drawSound,    0x5cb8b0, "SOUND"},   // accent overridden per sound page by accent() below
    {drawMixer,    0x9cc87a, "MIX"},
    {drawBrowse,   0xd08a50, "SOUNDS"},
    {drawProject,  0xd8ccb8, "PROJECTS"},
    {drawPlay,     0xa8c4c8, "SONG"},    // (Mode::Song is unreachable since L11: a placeholder row keeps the table in enum order)
    {drawFx,       0xa894d0, "FX"},
    {drawSave,     0xd08a50, "SAVE"},
    {drawRecord,   0xd4604e, "REC"},
    {drawInfo,     0xd8ccb8, "INFO"},
    {drawWorld,    0xf0c060, "WORLD"},   // the scene itself is views::kWorld's (drawScreen); this row draws what sits on it
    {drawListen,   0x96c8b4, "LISTEN"},
    {drawSource,   0xe8c07a, "SOURCE"},
};
static_assert(sizeof(kModeViews) / sizeof(kModeViews[0]) == (int)Mode::Source + 1, "one row per Mode, in enum order");

static uint32_t modeAccent(Mode m) { return kModeViews[(int)m].accent; }
// A descriptor face (U02) takes its key's colour: EXCITE as the oscillators, BODY as the filters, COLOUR as GRIT (the key it sits on).
static uint32_t placeAccent(Place p) { return p == Place::Excite ? 0xd0688c : p == Place::Body ? 0x9cc87a : 0xe06650; }
static uint32_t accent(const Ui& ui) {
    if (ui.mode() != Mode::Sound) return modeAccent(ui.mode());
    return isDescFace(ui.page()) ? placeAccent(ui.place()) : pageDef(ui.page()).acc;
}

template <int N>
static void upper(Str<N>& s) {
    for (int i = 0; i < s.n; ++i) if (s.s[i] >= 'a' && s.s[i] <= 'z') s.s[i] = (char)(s.s[i] - 32);
}
static int jr(double v) { return (int)floor(v + 0.5); }

// A run of text that wraps at spaces inside `width` (CSS normal wrapping), as segments with their own font and colour.
struct Run {
    const Font* f;
    const char* s;
    uint32_t c;
    int ls;
};
static int drawRuns(Canvas& cv, int x, int y, int width, int lineH, const Run* runs, int n) {
    int px = x, py = y;
    for (int r = 0; r < n; ++r) {
        const char* p = runs[r].s;
        while (*p) {
            // the next word, with the spaces in front of it
            const char* q = p;
            while (*q == ' ') ++q;
            while (*q && *q != ' ') ++q;
            char word[64];
            int len = (int)(q - p) < 63 ? (int)(q - p) : 63;
            while (len > 0 && len < (int)(q - p) && ((uint8_t)p[len] & 0xC0) == 0x80) --len;   // never split a UTF-8 sequence
            q = p + len;
            for (int i = 0; i < len; ++i) word[i] = p[i];
            word[len] = 0;
            int w = Canvas::measure(*runs[r].f, word, runs[r].ls);
            if (px + w > x + width && px > x) {   // wrap: drop the leading spaces on the new line
                py += lineH;
                px = x;
                const char* t = word;
                while (*t == ' ') ++t;
                w = Canvas::measure(*runs[r].f, t, runs[r].ls);
                cv.text(*runs[r].f, px, py, t, runs[r].c, Align::Left, runs[r].ls);
            } else {
                cv.text(*runs[r].f, px, py, word, runs[r].c, Align::Left, runs[r].ls);
            }
            px += w;
            p = q;
        }
    }
    return py + lineH;
}

// ------------------------------------------------------------------------------------------------------------------------------------
// the frame (design 5, the visual package's chrome(), U05 #393): translucent capsules floating over a full-bleed scene. Eight knob
// capsules, each centred over its encoder (control-clarity audit finding 2: the encoders sit at 27 mm pitch, x ~130/363/597/830 px), and
// one row above the bottom capsules: the transport on the left, the pill in the middle (the page, its key, its faces, the ten lanes) and the
// Ground and bar on the right. Nothing else is drawn in a knob capsule's shape, so a row of capsules is a row of knobs.

constexpr int kCapW = 156, kCapH = 50, kCapTopY = 6, kCapBotY = 484, kCapR = 12;
constexpr int kPillY = 448, kPillH = 28;
constexpr int kKnobCx[] = {130, 363, 597, 830};   // the encoders' centres on the glass (audits/control-clarity fig1)
constexpr int kSideW = 84, kSideH = 38, kSideY = kPillY + kPillH / 2 - kSideH / 2, kSideGap = 8;
constexpr uint32_t kCapFill = 0x14100c, kCapEdge = 0xf2ead8, kCapInk = 0xf2ead8, kCapMute = 0xb4a994;
constexpr int kCapAlpha = 200, kCapShadow = 70, kCapEdgeAlpha = 40, kCapLitAlpha = 46;
static int capX(int i) { return kKnobCx[i % 4] - kCapW / 2; }

// A capsule: a soft drop shadow, the translucent body, and a faint edge; `lit` (a colour, 0 none) tints it and draws its edge in that colour.
static void capsule(Canvas& cv, int x, int y, int w, int h, uint32_t lit = 0, int r = kCapR) {
    cv.fill(x + 2, y + 3, w, h, 0x14110e, kCapShadow, r);
    cv.fill(x, y, w, h, kCapFill, kCapAlpha, r);
    if (lit) {
        cv.fill(x, y, w, h, lit, kCapLitAlpha, r);
        cv.stroke(x, y, w, h, 2, lit, false, 255, r);
    } else {
        cv.stroke(x, y, w, h, 1, kCapEdge, false, kCapEdgeAlpha, r);
    }
}

// a side capsule beside the pill: two small lines, a name and a value under it, centred
static void sideCap(Canvas& cv, int x, const char* top, uint32_t topC, const char* val, uint32_t valC) {
    capsule(cv, x, kSideY, kSideW, kSideH, 0, kSideH / 2);
    cv.text(F::kDisplay600_16, x + kSideW / 2, kSideY + 2, top, topC, Align::Center, kLs02, kSideW - 12);
    cv.text(F::kMono400_16, x + kSideW / 2, kSideY + 19, val, valC, Align::Center, 0, kSideW - 12);   // regular 16: "118 BPM" fits the side capsule, semibold 18 does not
}

static bool plainTag(const Cell& c) {   // T1..B4: the knob's own name, which the capsule's place already says
    return !c.ro && !c.lock && !c.costTag && c.tag.n == 2 && (c.tag.s[0] == 'T' || c.tag.s[0] == 'B') && c.tag.s[1] >= '1' && c.tag.s[1] <= '4';
}

static void drawCell(Canvas& cv, const Cell& c, int i, uint32_t acc, bool active) {
    const int x = capX(i), y = i < 4 ? kCapTopY : kCapBotY;
    const uint32_t col = c.col ? c.col : acc;
    capsule(cv, x, y, kCapW, kCapH, active && !c.ro && !c.dis ? col : 0);
    if (c.ro) cv.hatch(x + 6, y + 4, kCapW - 12, kCapH - 8, kWhite, 12);   // #ffffff07 is below one RGB565 step; 12 is the faintest that shows
    const int a = c.dis || c.idle ? kOpacity28 : 255;
    if (c.bar >= 0) {   // the value gauge along the capsule's top
        const float b = c.bar > 1 ? 1 : c.bar;
        constexpr int kGw = kCapW - 28;
        cv.fill(x + 14, y + 4, kGw, 3, kCapEdge, kCapEdgeAlpha, 1);
        const int gw = jr(b * kGw);
        cv.fill(x + 14, y + 4, gw > 2 ? gw : 2, 3, col, a, 1);
    }
    Str<20> lab = c.label;
    upper(lab);
    const uint32_t labC = c.ro ? kDim : c.lock ? kLock : col;
    if (plainTag(c)) {
        cv.text(F::kDisplay600_16, x + kCapW / 2, y + 7, lab.c_str(), labC, Align::Center, kLs04, kCapW - 16, a);
    } else {   // LOCK, INFO, SHIFT, a page counter or a cost badge: the name on the left, the tag on the right
        const uint32_t tagC = c.lock ? kLock : c.costTag ? kAmber : kDim;
        const int tw = Canvas::measure(F::kDisplay600_16, c.tag.c_str(), kLs04);
        cv.text(F::kDisplay600_16, x + kCapW - 10, y + 7, c.tag.c_str(), tagC, Align::Right, kLs04, 0, a);
        const int lw = kCapW - 26 - tw;
        cv.text(F::kDisplay600_16, x + 10, y + 7, lab.c_str(), labC, Align::Left, kLs04, lw > 0 ? lw : 1, a);
    }
    const uint32_t vc = c.warn ? kWarn : c.lock ? kLock : c.pend ? kAmber : c.ro ? kRoVal : kCapInk;
    if (c.dest.empty()) {
        cv.text(F::kMono600_18, x + kCapW / 2, y + 24, c.value.c_str(), vc, Align::Center, kLsVal, kCapW - 12, a);
    } else {   // a step offset and the note it lands on, centred together
        Text sp = c.value;
        sp.ch(' ');
        const int vw = Canvas::measure(F::kMono600_18, sp.c_str(), kLsVal), dw = Canvas::measure(F::kMono600_18, c.dest.c_str(), kLsVal);
        int x0 = x + (kCapW - vw - dw) / 2;
        if (x0 < x + 6) x0 = x + 6;
        cv.text(F::kMono600_18, x0, y + 24, sp.c_str(), vc, Align::Left, kLsVal, kCapW - 12, a);
        const int rest = x + kCapW - 6 - (x0 + vw);
        cv.text(F::kMono600_18, x0 + vw, y + 24, c.dest.c_str(), acc, Align::Left, kLsVal, rest > 0 ? rest : 1, a);
    }
}

static void drawPill(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int& x0, int& x1);

static void drawFrame(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const TransportView& tp = f.tp;
    for (int i = 0; i < (int)(sizeof(f.cells) / sizeof(f.cells[0])); ++i) drawCell(cv, f.cells[i], i, acc, f.active == i);
    int x0 = 0, x1 = 0;
    drawPill(cv, ui, f, acc, x0, x1);
    // left of the pill: the transport and the tempo the Ground on screen plays at (its own, or the project's: A2), and a red D-level badge
    // on its corner while the CPU gives things up
    const Project& pj = ui.project();
    const Ground& g = pj.grounds[tp.pat];
    Str<16> bpm;
    bpm.num(followsProject(g) ? pj.bpm : g.bpm).add(" BPM");
    const int lx = x0 - kSideGap - kSideW;
    sideCap(cv, lx, tp.playing ? GLYPH_PLAY " PLAY" : GLYPH_STOP " STOP", tp.playing ? kGood : kCapMute, bpm.c_str(), kCapMute);
    if (f.degradeLevel > 0) {
        Str<8> d;
        d.ch('D').num(f.degradeLevel);
        const int w = Canvas::measure(F::kDisplay600_16, d.c_str());
        cv.fill(lx - w - 12, kSideY + 6, w + 8, 23, kWarn, 255, 3);
        cv.text(F::kDisplay600_16, lx - 8, kSideY + 7, d.c_str(), 0x220e0a, Align::Right);
    }
    // right of the pill: the Ground and the one queued after it, and where the bar is (bar.beat; stopped: 1.1)
    Str<16> gr, at;
    gr.ch('G').num(tp.pat + 1);
    if (tp.nextPat >= 0) gr.add(" " GLYPH_NEXT).num(tp.nextPat + 1);
    const int st = tp.shownStep > 0 ? tp.shownStep : 0;
    at.num(st / cap::kStepsPerBar + 1).ch('.').num(st % cap::kStepsPerBar / 4 + 1);
    sideCap(cv, x1 + kSideGap, gr.c_str(), tp.nextPat >= 0 ? kAmber : kCapMute, at.c_str(), kCapInk);
}

// ------------------------------------------------------------------------------------------------------------------------------------
// PLAY: the ten lanes

// The key strip (design 11, HOME C), drawn as the frame's lane pill (U05): a capsule floating above the bottom capsules naming the place the lane keys act in, then a mark per
// lane key that says why the lane sounds or is silent. Shape is the source (a square for steps, a disc for Euclid, a bar for a world,
// a post for follow), lit is sounding, hollow is muted: the panel's lane keys have one-colour LEDs, so the screen says it.
constexpr int kRowsH = kPillY - 4 - kMainTop;   // HOME's rows end above the lane pill
constexpr float kRowH = kRowsH / float(kLanes);

static void laneMark(Canvas& cv, int cx, int cy, uint8_t source, uint32_t c, bool lit, bool muted) {
    int w = 12, h = 12, r = 2;
    if (source == SRC_EUCLID) r = 6;
    else if (source == SRC_WORLD) { w = 18; h = 6; r = 2; }
    else if (source == SRC_FOLLOW) { w = 6; h = 14; r = 1; }
    const int x = cx - w / 2, y = cy - h / 2;
    if (muted) cv.stroke(x, y, w, h, 2, mix(c, kScreenBg, 120), false, 255, r);
    else cv.fill(x, y, w, h, lit ? c : mix(c, kScreenBg, 150), 255, r);
}

// The pill, on every page (design 5's permanent line): the page's name (a lock open: where it is), the key's printed cap when the page isn't
// named for it (C1: EXCITE · FLT 1), the faces as dots (the arrows move them: design 11.2), then the ten lanes as marks with the selected one lit
// (shape = source, lit = sounding, hollow = muted). REC writing the lane keys' steps (L9) says REC in place of the name. Returns its ends.
static void drawPill(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, int& x0, int& x1) {
    const Ground& pat = ui.pattern();
    const Project& pj = ui.project();
    const Place pl = ui.place();
    Str<24> name, cap, keys;
    uint32_t nameC = acc;
    if (ui.stepRecording()) { name.add("REC"); nameC = kWarn; }   // the lane keys write steps (L9): the pill says so
    else if (ui.handHeld()) name.add("HAND");                       // the lane keys are the hand's cards
    else if (ui.harmonyHeld()) name.add("CHORDS");                  // the lane keys are chords (H04b)
    else if (ui.lockOpen()) { name.add("LOCK L").num(ui.lockLane() + 1).add(" S").num(ui.lockIdx() + 1); nameC = kLock; }
    else if (pl != Place::Count) {
        name.add(viewOf(pl).name);
        if (const app::keymap::Cap* c = app::keymap::capRow(viewOf(pl).key)) {   // (two keys print the same: which one)
            cap.add(GLYPH_DOT);
            if (c->at) cap.add(c->at).ch(' ');
            cap.add(c->print);
        }
        // STEP: what the lane keys do here (H04c; K5: every control says what it is): a KEY or CHORD lane's notes, a FREE lane's steps, the tracker's lanes
        if (pl == Place::Step) keys.add(GLYPH_DOT "KEYS: ").add(ui.tracker() ? "LANES" : ui.noteLane() ? "NOTES" : "STEPS");
    } else {
        name.add(kModeViews[(int)ui.mode()].name);
    }
    const int faces = ui.faces() > 1 ? ui.faces() : 0;
    constexpr int kPitch = 30, kPad = 14, kDot = 12;
    const int nameW = Canvas::measure(F::kDisplay600_16, name.c_str(), kLs02), capW = cap.n ? Canvas::measure(F::kDisplay600_16, cap.c_str(), kLs02) : 0;
    const int keysW = keys.n ? Canvas::measure(F::kDisplay600_16, keys.c_str(), kLs02) : 0;
    const int headW = kPad + nameW + capW + keysW + faces * kDot + (faces ? 6 : 0) + 8;
    const int w = headW + kLanes * kPitch + 8;
    x0 = (kWidth - w) / 2;
    x1 = x0 + w;
    const int y0 = kPillY;
    capsule(cv, x0, y0, w, kPillH, 0, kPillH / 2);
    int x = x0 + kPad;
    cv.text(F::kDisplay600_16, x, y0 + 5, name.c_str(), nameC, Align::Left, kLs02);
    x += nameW;
    if (cap.n) { cv.text(F::kDisplay600_16, x, y0 + 5, cap.c_str(), kCapMute, Align::Left, kLs02); x += capW; }
    if (keys.n) { cv.text(F::kDisplay600_16, x, y0 + 5, keys.c_str(), kCapInk, Align::Left, kLs02); x += keysW; }
    x += faces ? 6 : 0;
    for (int k = 0; k < faces; ++k) {
        const int cx = x + k * kDot + kDot / 2, cy = y0 + kPillH / 2;
        if (k == ui.face()) cv.fill(cx - 4, cy - 4, 8, 8, kCapInk, 255, 4);
        else cv.stroke(cx - 4, cy - 4, 8, 8, 1, kCapMute, false, 255, 4);
    }
    const int lanes0 = x0 + headW;
    for (int li = 0; li < kLanes; ++li) {
        const int cx = lanes0 + kPitch / 2 + li * kPitch, cy = y0 + kPillH / 2;
        if (li == ui.sel()) cv.fill(cx - kPitch / 2 + 2, y0 + 3, kPitch - 4, kPillH - 6, mix(kPartHex[li], 0x100d0a, 41), 255, 4);
        laneMark(cv, cx, cy, pat.lanes[li].source, kPartHex[li], f.voices[li] > 0, pj.sounds[li].mute);
    }
}

static void drawPlay(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& pat = ui.pattern();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const SampleLib& lib = ui.samples();
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& ln = pat.lanes[li];
        const bool mute = pj.sounds[li].mute;
        const uint32_t lc = kPartHex[li];
        const bool sel = li == ui.sel();
        const int top = jr(kMainTop + kRowH * li), bot = jr(kMainTop + kRowH * (li + 1)) - 1;
        const int h = bot - top;
        uint32_t rowBg = kScreenBg;
        if (sel) {
            rowBg = mix(lc, 0x100d0a, 41);
            const int left = ui.flashLeftMs(li);
            if (left > 0) rowBg = mix(mix(lc, 0x14110e, 179), rowBg, left * 255 / 900);   // the row that just changed part flashes
            cv.fill(0, top, kWidth, h, rowBg);
            cv.fill(0, top, 5, h, lc);
            cv.fill(5, top, kWidth - 5, 1, lc, 179);
            cv.fill(5, bot - 1, kWidth - 5, 1, lc, 179);
        }
        cv.fill(0, bot, kWidth, 1, kLine);
        const int ty = top + 8;
        // lane number (with a small triangle when selected), part badge, M / A, root note or sample
        Str<4> no;
        no.num(li + 1);
        if (sel) {
            const int w = Canvas::measure(F::kMono600_18, no.c_str());
            cv.text(F::kMono600_18, 32, ty, no.c_str(), kWhite, Align::Right);
            cv.text(F::kDisplay600_16, 32 - w - 4, ty - 1, GLYPH_NEXT, lc, Align::Right);
        } else {
            cv.text(F::kMono400_16, 32, ty, no.c_str(), kDim, Align::Right, 0, 0, kOpacity70);
        }
        cv.fill(40, top + 6, 36, 23, lc, 255, 3);   // the lane's colour (a lane owns its sound: no part letter)
        if (mute) cv.text(F::kMono600_18, 95, ty, "M", kWarn, Align::Center);
        else if (ln.arp.mode) cv.text(F::kMono600_18, 95, ty, "A", acc, Align::Center);
        Text nt;
        if (samplerOf(pj, li)) nt.add(lib.count ? lib.items[clampi(sampleOf(pj, li), 0, lib.count - 1)].name : "?");
        else if (pj.sounds[li].preset >= 0 && *presetName(pj.sounds[li].preset)) nt.add(presetName(pj.sounds[li].preset));   // the sound's name, as a sampler lane's
        else noteName(nt, ln.root);   // a sound made by hand: its root (ROOT turns it)
        cv.text(F::kMono400_16, 106, ty, nt.c_str(), sel ? kWhite : kRoVal, Align::Left, 0, 120, sel ? 255 : kOpacity70);
        // the steps
        const int n = ln.len;
        const float cw = (714.0f - 3.0f * (n - 1)) / n;
        const int ph = tp.playing && tp.shownStep >= 0 ? tp.shownStep % n : -1;
        const int ga = sel ? 255 : kOpacity62;   // unselected lanes: the whole step row at .62
        const bool smp = samplerOf(pj, li);
        for (int i = 0; i < n; ++i) {
            const int x = jr(232 + i * (cw + 3.0f)), x2 = jr(232 + i * (cw + 3.0f) + cw), w = x2 - x;
            const int y = top + 8, sh = 20;
            const StepView sv = stepView(pat, li, i, tp.fill, smp);
            const bool b4 = i % 4 == 0, eu = sv.eu, on = sv.on, ov = sv.ov;
            const uint32_t idle = sel ? (b4 ? mix(lc, kStepB4, 71) : mix(lc, kStepOff, 51)) : (b4 ? kStepB4 : kStepOff);
            if (on && ov) {
                cv.fill(x, y, w, sh, mute ? 0x4a4036 : lc, ga, 2);   // a step tapped on over the rhythm: filled, with a white underline (the playhead is an outline)
                cv.fill(x, y + sh - 3, w, 3, kWhite, ga);
            } else if (on) {
                cv.fill(x, y, w, sh, mute ? 0x4a4036 : lc, ga, 2);
            } else if (ov && eu) {
                // a Euclid hit tapped off: crossed
                cv.fill(x, y, w, sh, 0x18140f, ga, 2);
                int16_t ys[128];
                const int m = w < 128 ? w : 128;
                for (int k = 0; k < m; ++k) ys[k] = (int16_t)(y + sh / 2 + (w / 2 - k));
                cv.pushClip(x, y, w, sh);
                cv.curve(x, ys, m, 5, mix(lc, 0x18140f, 140 * ga / 255));
                cv.popClip();
            } else {
                cv.fill(x, y, w, sh, idle, ga, 2);
            }
            if (sv.nLocks) cv.fill(x + w / 4, y + 3, w / 2, 3, kLock, ga, 2);
            if (sv.chord) cv.fill(x, y + sh - 4, w, 4, kWhite, 204 * ga / 255);
            if (smp && sv.smpOwn >= 0) cv.fill(x + w / 2 - 3, y + sh / 2 - 3, 6, 6, kWhite, ga, 3);
            if (i == ph) cv.fill(x, y + sh + 2, w, 2, kWhite, ga);   // the playhead: one tick on the lane's own track (L19: a mark, not a column)
        }
    }
}

// ------------------------------------------------------------------------------------------------------------------------------------
// STEP: one lane, 8 steps per page, five rows

static void drawTabs(Canvas& cv, int right, int y, const char* const* names, int n, int on, uint32_t acc) {
    int w[8], total = 0;
    for (int i = 0; i < n; ++i) { w[i] = Canvas::measure(F::kDisplay600_16, names[i], kLs10) + 22; total += w[i] + (i ? 4 : 0); }
    int x = right - total;
    for (int i = 0; i < n; ++i) {
        if (i == on) cv.fill(x, y, w[i], 29, acc, 255, 4);
        else cv.stroke(x, y, w[i], 29, 1, kTabLine, false, 255, 4);
        cv.text(F::kDisplay600_16, x + 11, y + 4, names[i], i == on ? kDark : kDim, Align::Left, kLs10);
        x += w[i] + 4;
    }
}
static int tabsWidth(const char* const* names, int n) {
    int t = 0;
    for (int i = 0; i < n; ++i) t += Canvas::measure(F::kDisplay600_16, names[i], kLs10) + 22 + (i ? 4 : 0);
    return t;
}

// one cell's contents: a column of items (CSS: flex column, centred, gap 7, line-height 1)
struct Item {
    enum Kind : uint8_t { Big, Small, Note, Badges, Bar } kind;
    Text text;           // Big / Small / Note; Badges: up to three badges separated by '\n'
    float bar = 0;
    bool lockBadge = false;   // the first badge is a lock count
};
static int itemH(const Item& it) {
    switch (it.kind) {
        case Item::Big: return 22;
        case Item::Small: case Item::Note: return 16;
        case Item::Badges: return 21;
        case Item::Bar: return 4;
    }
    return 0;
}

static void drawStep(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const LaneHead& ln = ui.lane();
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const SampleLib& lib = ui.samples();
    const uint32_t lc = kPartHex[li];
    const bool smp = samplerOf(pj, li);
    const int pages = (ln.len + 7) / 8, s0 = ui.stepPage() * 8, ph = tp.playing && tp.shownStep >= 0 ? tp.shownStep % ln.len : -1;
    const StepView cur = stepView(g, li, ui.cursor(), false, smp);
    // header
    Str<16> lane;
    lane.add("LANE ").num(ui.sel() + 1);
    int x = 24 + cv.text(F::kDisplay700_22, 24, 101, lane.c_str(), acc, Align::Left, 13) + 14;
    Str<16> part;
    part.add(smp ? "SAMPLER" : "SYNTH");
    x += cv.text(F::kDisplay600_16, x, 105, part.c_str(), kDim, Align::Left, kLs04) + 14;
    Text t;
    if (smp) { if (ui.stepSub() == 1) t.add("EDITING STEP ").num(ui.cursor() + 1); }
    else if (ln.arp.mode) t.add("ARP ").add(kArpModes[ln.arp.mode]).add(" x").num(kArpRates[ln.arp.rate]).add(" OCT").num(ln.arp.oct);
    else t.add("ARP OFF");
    x += cv.text(F::kDisplay600_16, x, 105, t.c_str(), kDim, Align::Left, kLs04) + 14;
    static const char* const kTabsSynth[] = {"STEPS", "TRACKER", "CHORD + ARP"};   // the faces, in the arrows' order (Views.cpp)
    static const char* const kTabsSmp[] = {"STEPS", "TRACKER", "SAMPLES"};
    const char* const* tabs = smp ? kTabsSmp : kTabsSynth;
    Str<16> pg;
    pg.add("PAGE ").num(ui.stepPage() + 1).ch('/').num(pages);
    const int pageX = 936 - tabsWidth(tabs, 3) - 14;
    if (!smp) {
        const int need = ln.arp.mode ? 1 : kChords[cur.chord].count, have = pj.sounds[li].voices;
        if (need > have) {
            Text w;
            w.add("CHORD ").num(need).add(" NOTES > ").num(have).add(" VOICES");
            x += cv.text(F::kDisplay600_16, x, 105, w.c_str(), kWarn, Align::Left, kLs04) + 14;
        }
        if (pj.scale > 0) {
            Text k;
            k.add("KEY ").add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name);
            if (x + Canvas::measure(F::kDisplay600_16, k.c_str(), kLs04) + 14 <= pageX - Canvas::measure(F::kDisplay600_16, pg.c_str(), kLs04))   // (with a warning there may be no room left: PROJECT has it)
                cv.text(F::kDisplay600_16, x, 105, k.c_str(), kDim, Align::Left, kLs04);
        }
    }
    drawTabs(cv, 936, 101, tabs, 3, ui.face(), acc);
    cv.text(F::kDisplay600_16, pageX, 105, pg.c_str(), kDim, Align::Right, kLs04);

    // the rows
    enum Row : uint8_t { RStep, RNote, RVel, RGate, RProb, RSample, RChord, RInv, RVoicing };
    Row rows[5];
    if (ui.stepSub() == 1 && smp) { Row r[5] = {RStep, RSample, RNote, RVel, RProb}; for (int i = 0; i < 5; ++i) rows[i] = r[i]; }
    else if (ui.stepSub() == 1) { Row r[5] = {RStep, RNote, RChord, RInv, RVoicing}; for (int i = 0; i < 5; ++i) rows[i] = r[i]; }
    else { Row r[5] = {RStep, RNote, RVel, RGate, RProb}; for (int i = 0; i < 5; ++i) rows[i] = r[i]; }
    static const char* const kRowNames[] = {"STEP", "NOTE", "VEL", "GATE", "PROB", "SAMPLE", "CHORD", "INV", "VOICING"};
    int ry = 138;
    for (int r = 0; r < 5; ++r) {
        bool tall = false;
        for (int c = 0; c < 8; ++c) {
            const int i = s0 + c;
            if (i >= ln.len) continue;
            const StepView sv = stepView(g, li, i, tp.fill, smp);
            if (sv.on && !(!sv.chord && (rows[r] == RInv || rows[r] == RVoicing))) tall = true;
        }
        const int rowH = tall ? 56 : 48;
        cv.text(F::kDisplay600_16, 24, ry + (rowH - 21) / 2, rows[r] == RNote && smp ? "PITCH" : kRowNames[rows[r]], kDim, Align::Left, kLs02);
        for (int c = 0; c < 8; ++c) {
            const int i = s0 + c, cx = 110 + c * 104;
            const bool exists = i < ln.len;
            const StepView st = stepView(g, li, exists ? i : 0, tp.fill, smp);
            const bool on0 = exists && st.on, ov0 = exists && st.ov;
            const bool na = exists && !st.chord && (rows[r] == RInv || rows[r] == RVoicing);
            const bool sm = rows[r] == RSample || rows[r] == RChord || rows[r] == RVoicing;
            const int smpOwn = exists ? st.smpOwn : -1;
            const bool own = rows[r] == RSample && smpOwn >= 0;
            const int h = on0 && !na ? 56 : 48, y = ry + (rowH - h) / 2;
            uint32_t bg = na ? 0x18140f : on0 ? lc : kStepOff;
            uint32_t fg = na ? kOffText : !exists ? kOffText : on0 ? kDark : kCellText;
            if (own && !on0) fg = kWhite;
            cv.fill(cx, y, 98, h, bg, 255, 4);
            // one box-shadow paints (CSS: the last matching rule): own sample, else the playhead underline, else tapped-on
            if (own) cv.stroke(cx, y, 98, h, 2, on0 ? kWhite : lc, false, on0 ? 170 : 255, 4);
            else if (exists && i == ph) cv.fill(cx, y + h - 5, 98, 5, kWhite, 255, 4);
            else if (!na && ov0) cv.stroke(cx, y, 98, h, 3, kWhite, false, 119, 4);
            // the items
            Item it[3];
            int ni = 0;
            const Font* big = on0 && !na ? &F::kMono600_18 : &F::kMono400_16;
            const Font* small = on0 && !na ? &F::kMono600_18 : &F::kMono400_16;
            switch (rows[r]) {
                case RStep:
                    it[ni].kind = Item::Big;
                    if (exists) it[ni].text.num(i + 1); else it[ni].text.add(GLYPH_MIDDOT);
                    ++ni;
                    if (exists && (st.nLocks || st.chord || (smp && smpOwn >= 0))) {
                        it[ni].kind = Item::Badges;
                        if (st.nLocks) { it[ni].text.add("LK").num(st.nLocks); it[ni].lockBadge = true; }
                        if (st.chord) { if (!it[ni].text.empty()) it[ni].text.ch('\n'); it[ni].text.add(kChords[st.chord].name); }
                        if (smp && smpOwn >= 0 && smpOwn < lib.count) {
                            if (!it[ni].text.empty()) it[ni].text.ch('\n');
                            Str<24> w;
                            for (const char* p = lib.items[smpOwn].name; *p && *p != ' '; ++p) w.ch(*p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p);
                            it[ni].text.add(w.c_str());
                        }
                        ++ni;
                    }
                    break;
                case RNote:
                    if (!exists) break;
                    it[ni].kind = Item::Big;
                    if (smp || !stepDegree(pj, ln, st.c.note, it[ni].text)) it[ni].text.sgn(st.c.note);   // a KEY or CHORD lane: its degree (H04c)
                    ++ni;
                    if (!smp && stepPitch(pj, ln, st.c.note) >= 0) { it[ni].kind = Item::Note; noteName(it[ni].text, stepPitch(pj, ln, st.c.note)); ++ni; }
                    break;
                case RVel:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.c.vel); ++ni;
                    it[ni].kind = Item::Bar; it[ni].bar = st.c.vel / 127.0f; ++ni;
                    break;
                case RGate:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.fixed(st.c.gate / 32.0, 2); ++ni;
                    it[ni].kind = Item::Bar; it[ni].bar = st.c.gate / 127.0f; ++ni;
                    break;
                case RProb:
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.c.prob); ++ni;
                    break;
                case RSample:
                    if (!exists) break;
                    it[ni].kind = Item::Small;
                    it[ni].text.add(own && smpOwn < lib.count ? lib.items[smpOwn].name : "lane");
                    ++ni;
                    break;
                case RChord:
                    if (!exists) break;
                    it[ni].kind = Item::Small; it[ni].text.add(st.chord ? kChords[st.chord].name : "-"); ++ni;
                    break;
                case RInv:
                    if (na) { it[ni].kind = Item::Big; it[ni].text.add(GLYPH_ENDASH); ++ni; break; }
                    if (!exists) break;
                    it[ni].kind = Item::Big; it[ni].text.num(st.inv); ++ni;
                    break;
                case RVoicing:
                    if (na) { it[ni].kind = Item::Big; it[ni].text.add(GLYPH_ENDASH); ++ni; break; }
                    if (!exists) break;
                    it[ni].kind = Item::Small;
                    it[ni].text.add(st.spread ? "OPEN" : "CLOSE");
                    if (st.strum && !ln.arp.mode) it[ni].text.ch(' ').num(st.strum).add("ms");
                    ++ni;
                    break;
            }
            (void)sm;
            // a small text that does not fit wraps at its space (the sample names): two lines
            int lines[3] = {1, 1, 1};
            for (int k = 0; k < ni; ++k)
                if (it[k].kind == Item::Small && Canvas::measure(*small, it[k].text.c_str()) > 98) lines[k] = 2;
            int total = 0;
            for (int k = 0; k < ni; ++k) total += itemH(it[k]) * lines[k] + (k ? 7 : 0);
            int iy = y + (h - total) / 2;
            for (int k = 0; k < ni; ++k) {
                const Item& m = it[k];
                const int ccx = cx + 49;
                switch (m.kind) {
                    case Item::Big: cv.text(*big, ccx, iy - (big->lineHeight() - 22) / 2, m.text.c_str(), fg, Align::Center); break;
                    case Item::Note:
                        cv.text(F::kMono600_18, ccx, iy - (F::kMono600_18.lineHeight() - 16) / 2, m.text.c_str(), fg, Align::Center, 0, 0, kOpacity75);
                        break;
                    case Item::Small: {
                        const int oy = iy - (small->lineHeight() - 16) / 2;
                        if (lines[k] == 2) {
                            Text a, b;
                            const char* sp = m.text.c_str();
                            while (*sp && *sp != ' ') a.ch(*sp++);
                            if (*sp) ++sp;
                            b.add(sp);
                            cv.text(*small, ccx, oy, a.c_str(), fg, Align::Center);
                            cv.text(*small, ccx, oy + 16, b.c_str(), fg, Align::Center);
                        } else {
                            cv.text(*small, ccx, oy, m.text.c_str(), fg, Align::Center);
                        }
                        break;
                    }
                    case Item::Badges: {
                        // badges side by side, gap 8; a lock count is lime (on a lit step: a lime chip)
                        const char* parts[3];
                        char buf[3][24];
                        int np = 0;
                        const char* p = m.text.c_str();
                        while (*p && np < 3) {
                            int l = 0;
                            while (*p && *p != '\n' && l < 23) buf[np][l++] = *p++;
                            buf[np][l] = 0;
                            parts[np] = buf[np];
                            ++np;
                            if (*p == '\n') ++p;
                        }
                        int bw[3], tw = 0;
                        for (int q = 0; q < np; ++q) { bw[q] = Canvas::measure(F::kDisplay600_16, parts[q]) + (q == 0 && m.lockBadge && on0 ? 6 : 0); tw += bw[q] + (q ? 8 : 0); }
                        int bx = ccx - tw / 2;
                        for (int q = 0; q < np; ++q) {
                            if (q == 0 && m.lockBadge) {
                                if (on0) {
                                    cv.fill(bx, iy, bw[q], 21, kLock, 255, 2);
                                    cv.text(F::kDisplay600_16, bx + 3, iy, parts[q], 0x1e1c0c);
                                } else {
                                    cv.text(F::kDisplay600_16, bx, iy, parts[q], kLock);
                                }
                            } else {
                                cv.text(F::kDisplay600_16, bx, iy, parts[q], fg, Align::Left, 0, 0, kOpacity85);
                            }
                            bx += bw[q] + 8;
                        }
                        break;
                    }
                    case Item::Bar: {
                        cv.fill(cx + 10, iy, 78, 4, 0x14110e, 102, 2);
                        cv.fill(cx + 10, iy, jr(78 * (m.bar > 1 ? 1 : m.bar)), 4, fg, kOpacity75);
                        break;
                    }
                }
                iy += itemH(m) * lines[k] + 7;
            }
            // outlines on top: the cursor (white, solid) and an open lock (lime, dashed)
            if (exists && i == ui.cursor()) cv.stroke(cx - 4, y - 4, 106, h + 8, 3, kWhite, false, 255, 8);
            if (exists && ui.lockOpen() && ui.lockLane() == ui.sel() && ui.lockIdx() == i) cv.stroke(cx - 5, y - 5, 108, h + 10, 3, kLock, true, 255, 9);
        }
        ry += rowH + 6;
    }
    // the whole lane under the grid, the page on screen marked: only when the rows leave room for it (the CSS flex column shrinks
    // it to nothing otherwise)
    const int stripY = ry - 6 + 8 + 4, room = kMainTop + kMainH - 14 - stripY;
    if (room >= 14) {
        const float sw = (912.0f - 2.0f * (ln.len - 1)) / ln.len;
        for (int i = 0; i < ln.len; ++i) {
            const int x = jr(24 + i * (sw + 2)), w = jr(24 + i * (sw + 2) + sw) - x;
            const bool on = stepPlays(g, li, i, tp.fill), pg = i >= s0 && i < s0 + 8;
            cv.fill(x, stripY, w, 14, i == ph ? kWhite : on ? lc : 0x1d1814, on && i != ph ? 204 : 255, 1);
            if (pg) cv.fill(x, stripY - 3, w, 3, acc);
        }
    }
}

// ------------------------------------------------------------------------------------------------------------------------------------
// TRACKER: STEP's third view. A row is a step, a column a lane, and a page 16 rows that stay put: only the playhead moves (docs/TRACKER.md)

struct PopRow {
    Canvas& cv;
    int x, y;
    void line(int k, const char* label, const char* value, uint32_t col, const char* tag) const {
        const int ry = y + 30 + k * 24;
        cv.text(F::kDisplay600_16, x + 12, ry, label, kDim, Align::Left, kLs04);
        cv.text(F::kMono400_16, x + 84, ry, value, col, Align::Left, 0, kPopW - 96 - (tag ? 28 : 0));
        if (tag) cv.text(F::kDisplay600_16, x + kPopW - 12, ry, tag, kDim, Align::Right, kLs04);
    }
};

// What the knobs and the sequencer have: nothing is worked out twice. The notes come from stepPitches().
static void drawPopover(Canvas& cv, const Ui& ui, uint32_t acc, const Box& b) {
    const LaneHead& ln = ui.lane();
    const Project& pj = ui.project();
    const int li = ui.sel();
    const bool smp = samplerOf(pj, li);
    StepView st = stepView(ui.pattern(), li, ui.cursor(), false, smp);
    const bool on = st.on;
    st.c.note = (int8_t)ui.trackerNote();
    cv.fill(b.x, b.y, b.w, b.h, 0x18140f, 255, 6);
    cv.stroke(b.x, b.y, b.w, b.h, 2, acc, false, 255, 6);
    Text head;
    head.add("STEP ").num(ui.cursor() + 1).add(GLYPH_DOT "LANE ").num(ui.sel() + 1);
    cv.text(F::kDisplay600_16, b.x + 12, b.y + 6, head.c_str(), acc, Align::Left, kLs04);
    Text side;
    if (!on) side.add("EMPTY");
    else if (ui.trackerRow() >= ln.len) side.add("REPEAT");
    if (st.nLocks) { if (!side.empty()) side.ch(' '); side.add("LK").num(st.nLocks); }
    cv.text(F::kDisplay600_16, b.x + b.w - 12, b.y + 6, side.c_str(), st.nLocks ? kLock : kDim, Align::Right, kLs04);
    const PopRow pr{cv, b.x, b.y};
    Text foot;
    uint32_t footCol = kDim;
    if (ui.trackerStop()) { foot.add("STOPPED: THE LIMIT IS ").sgn(ui.trackerStop() * 24); footCol = kWarn; }
    Text v;
    if (smp) {
        Text name, folder;
        bool pending = false;
        ui.trackerSample(name, folder, pending);
        const int slice = st.slice;
        pr.line(0, "SAMPLE", name.c_str(), pending ? kAmber : kInk, nullptr);
        pr.line(1, "FOLDER", folder.c_str(), kRoVal, nullptr);
        v.sgn(st.c.note).add(" st");
        pr.line(2, "PITCH", v.c_str(), kInk, nullptr);
        v.clear();
        v.sgn(st.c.note / 12);
        pr.line(3, "OCTAVE", v.c_str(), kInk, nullptr);
        v.clear();
        if (slcMode(pj, li) == SLICE_OFF) v.add("-");
        else if (slice > 0) v.num(slice);
        else v.add("AUTO");
        pr.line(4, "SLICE", v.c_str(), slice > 0 ? kLock : kRoVal, nullptr);
        if (foot.empty()) { if (st.chord) foot.add("PLAYS A CHORD: ").add(kChords[st.chord].name); else foot.add(GLYPH_SHIFT " + STEP SAMPLE: ANOTHER FOLDER"); }
    } else {
        int notes[kMaxChordNotes];
        const int n = stepPitches(pj, ln, smp, st, notes);
        const int played = stepPitch(pj, ln, st.c.note);   // (-1: a CHORD lane, it follows the chord)
        if (played >= 0) trackerNoteName(v, played);
        v.add("  ").sgn(st.c.note);
        pr.line(0, "NOTE", v.c_str(), kInk, nullptr);
        v.clear();
        if (played >= 0) v.num(floorDiv(played, 12) - 1); else v.add("-");
        pr.line(1, "OCTAVE", v.c_str(), kInk, nullptr);
        pr.line(2, "CHORD", kChords[st.chord].name, kInk, nullptr);
        v.clear();
        if (st.chord) v.num(st.inv); else v.add("-");
        pr.line(3, "INVERT", v.c_str(), st.chord ? kInk : kRoVal, nullptr);
        v.clear();
        for (int i = 0; i < n; ++i) { if (i) v.ch(' '); noteName(v, notes[i]); }
        pr.line(4, "NOTES", v.c_str(), acc, nullptr);
        const int need = ln.arp.mode ? 1 : n, have = pj.sounds[li].voices;
        if (foot.empty() && need > have) { foot.add("CHORD ").num(need).add(" NOTES > ").num(have).add(" VOICES"); footCol = kWarn; }
        if (foot.empty() && ln.arp.mode) foot.add("ARP ").add(kArpModes[ln.arp.mode]).add(" x").num(kArpRates[ln.arp.rate]).add(" OCT").num(ln.arp.oct);
        if (foot.empty() && ui.inScale()) foot.add("STAYS IN ").add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name);
    }
    cv.text(F::kDisplay600_16, b.x + 12, b.y + b.h - 28, foot.c_str(), footCol, Align::Left, kLs02, b.w - 24);
}

static void drawTracker(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& pat = ui.pattern();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const SampleLib& lib = ui.samples();
    const int rows = ui.trackerRows(), r0 = ui.trackerRow() / kTrackerRows * kTrackerRows, shown = rows - r0 < kTrackerRows ? rows - r0 : kTrackerRows;
    const int ph = tp.playing && tp.shownStep >= 0 && rows > 0 ? tp.shownStep % rows : -1;
    const int ty = (kTrackRowH - F::kMono400_16.lineHeight()) / 2;
    // the lanes' heads: as on PLAY, number, part, root or sample
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& ln = pat.lanes[li];
        const bool mute = pj.sounds[li].mute;
        const uint32_t lc = kPartHex[li];
        const bool sel = li == ui.sel();
        const int x = kTrackX + li * kTrackColW;
        Str<4> no;
        no.num(li + 1);
        cv.text(sel ? F::kMono600_18 : F::kMono400_16, x + 4, 92, no.c_str(), sel ? kWhite : kDim);
        const int bx = x + (li == 9 ? 26 : 16);
        cv.fill(bx, 93, 20, 20, lc, mute ? 90 : 255, 3);
        Text nt;
        if (mute) nt.ch('M');
        else if (samplerOf(pj, li)) nt.add(lib.count ? lib.items[clampi(sampleOf(pj, li), 0, lib.count - 1)].name : "?");
        else noteName(nt, ln.root);
        cv.text(F::kMono400_16, bx + 24, 92, nt.c_str(), mute ? kWarn : sel ? kWhite : kRoVal, Align::Left, 0, x + kTrackColW - bx - 26);
        if (sel) cv.fill(x + 2, 116, kTrackColW - 4, 2, acc);
    }
    if (rows > kTrackerRows) {
        Str<8> pg;
        pg.num(r0 / kTrackerRows + 1).ch('/').num((rows + kTrackerRows - 1) / kTrackerRows);
        cv.text(F::kMono400_16, kTrackX - 6, 92, pg.c_str(), kDim, Align::Right);
    }
    // the bar's beats, and the playhead: a row on the page, the only thing that moves while it plays
    for (int r = 0; r < shown; r += 4) cv.fill(0, kTrackY + r * kTrackRowH, kWidth, kTrackRowH, kStepB4);
    if (ph >= r0 && ph < r0 + kTrackerRows) cv.fill(0, kTrackY + (ph - r0) * kTrackRowH, kWidth, kTrackRowH, 0x3a3129);
    for (int r = 0; r < shown; ++r) {
        const int row = r0 + r;
        const int y = kTrackY + r * kTrackRowH;
        Str<4> no;
        no.num(row + 1);
        cv.text(F::kMono400_16, kTrackX - 6, y + ty, no.c_str(), row == ph ? kWhite : r % 4 == 0 ? kRoVal : kDim, Align::Right);
        for (int li = 0; li < kLanes; ++li) {
            const LaneHead& ln = pat.lanes[li];
            if (!ln.len) continue;
            const int i = row % ln.len, x = kTrackX + li * kTrackColW;
            const bool rep = row >= ln.len, smp = samplerOf(pj, li);
            const StepView st = stepView(pat, li, i, tp.fill, smp);
            const bool on = st.on;
            const int a = rep ? 100 : pj.sounds[li].mute ? kOpacity60 : 255;
            if (!on) {
                cv.text(F::kMono400_16, x + 6, y + ty, "---  --", kOffText, Align::Left, 0, 0, rep ? 150 : 255);
                continue;
            }
            Str<8> note;
            if (smp) { note.ch(st.c.note < 0 ? '-' : '+'); note.pad(st.c.note < 0 ? -st.c.note : st.c.note, 2); }
            else if (stepPitch(pj, ln, st.c.note) >= 0) trackerNoteName(note, stepPitch(pj, ln, st.c.note));
            else stepDegree(pj, ln, st.c.note, note);   // a CHORD lane: the tone
            cv.text(F::kMono400_16, x + 6, y + ty, note.c_str(), mix(kPartHex[li], kWhite, 200), Align::Left, 0, 0, a);
            Str<4> vel;
            vel.num(st.c.vel);
            cv.text(F::kMono400_16, x + 74, y + ty, vel.c_str(), kCellText, Align::Right, 0, 0, a);
            // the marks: locks in the lock's colour, as PLAY has them; under them a chord, or a sample or slice of the step's own
            if (st.nLocks) cv.fill(x + 78, y + 4, 6, 5, kLock, a, 1);
            const bool own = smp ? st.smpOwn >= 0 || st.slice > 0 : st.chord != 0;
            if (own) cv.fill(x + 78, y + 11, 6, 5, kWhite, a, 1);
        }
    }
    // outlines on top, as in STEP: the cursor (white, solid) and an open lock (lime, dashed)
    const Box cur = trackerCell(ui.sel(), ui.trackerRow() - r0);
    cv.stroke(cur.x, cur.y, cur.w, cur.h, 2, kWhite, false, 255, 3);
    if (ui.lockOpen()) {
        const LaneHead& ln = pat.lanes[ui.lockLane()];
        for (int r = 0; r < shown; ++r)
            if (ln.len && (r0 + r) % ln.len == ui.lockIdx()) { const Box b = trackerCell(ui.lockLane(), r); cv.stroke(b.x + 1, b.y + 1, b.w - 2, b.h - 2, 2, kLock, true, 255, 3); }
    }
    // two pages: which one this is, and where the playhead is when it is on the other
    if (rows > kTrackerRows)
        for (int i = 0; i < rows; ++i) {
            const int x = kTrackX + i * 900 / rows, w = kTrackX + (i + 1) * 900 / rows - x - 1;
            cv.fill(x, 444, w, 5, i == ph ? kWhite : i >= r0 && i < r0 + kTrackerRows ? mix(acc, 0x14110e, 150) : kStepB4);
        }
    if (ui.popover()) drawPopover(cv, ui, acc, popoverBox(cur));
}

// ------------------------------------------------------------------------------------------------------------------------------------
// SOUND: the page's picture (the mockup's drawViz)

static int textTopFromBaseline(const Font& f, int baseline) { return baseline - f.ascent; }

static void caption(Canvas& cv, const char* s) {   // top right: the top left is the PART label
    cv.text(F::kDisplay600_16, kWidth - 24, kMainTop + textTopFromBaseline(F::kDisplay600_16, 28), s, kDim, Align::Right);
}
static void footer(Canvas& cv, const char* s) {
    cv.text(F::kDisplay600_16, 24, kMainTop + textTopFromBaseline(F::kDisplay600_16, kMainH - 12), s, kDim);
}

static double waveAt(int w, double ph, int amt, int shp) {
    double d = 0.5 + (amt / 127.0) * (shp / 127.0 - 0.5);
    d = d < 0.0001 ? 0.0001 : d > 0.9999 ? 0.9999 : d;
    const double wp = w == 0 ? (ph < d ? 0.5 * ph / d : 0.5 + 0.5 * (ph - d) / (1 - d)) : ph;
    if (w == 0) return sinf(2 * M_PI * wp);
    if (w == 1) return 1 - 4 * fabs(ph - 0.5);
    if (w == 2) return 2 * ph - 1;
    return ph < 0.5 ? 1 : -1;
}

// The sample with its START and END, or (`sl`) with the slices it is cut into, the selected one lit when they are being edited.
static void drawSample(Canvas& cv, const Ui& ui, uint32_t acc, const int16_t* pg, const SliceMap* sl = nullptr, bool showLoop = false) {
    const SampleLib& lib = ui.samples();
    if (!lib.count) return;
    const SampleItem& smp = lib.items[clampi(pg[0], 0, lib.count - 1)];
    if (!smp.data || !smp.length) { footer(cv, (Text().add(smp.name).add("   (not loaded)")).c_str()); return; }
    const int W = kWidth, H = kMainH, x0 = 30, w = W - 60, mid = H / 2 + 8;
    const double amp = 125;
    double s0 = pg[1] / 127.0, s1 = (pg[2] / 127.0 > s0 + 0.004 ? pg[2] / 127.0 : s0 + 0.004);
    const int selSlice = sl ? clampi(ui.sliceSel(), 0, sl->count - 1) : 0;
    if (sl) {   // the whole sample, or the one slice
        s0 = 0.0;
        s1 = 1.0;
        if (ui.sliceEdit() && sl->frames) {
            s0 = (double)sl->s[selSlice].start / sl->frames;
            s1 = selSlice + 1 < sl->count ? (double)sl->s[selSlice + 1].start / sl->frames : 1.0;
        }
    }
    uint32_t loopS = 0, loopE = 0;
    double loopX = 0, loopLap = 0;
    const bool haveLoop = showLoop && pg[3] == 2 && ui.shownLoop(loopS, loopE, loopX, loopLap, ui.shownValue(PG_LOOP, LP_XFADE), pg[0]) && loopE > loopS && smp.length;
    if (haveLoop) { s0 = (double)loopS / smp.length; s1 = (double)loopE / smp.length; }
    const bool loop = !sl && pg[3] == 2, rev = !sl && pg[6] == 1;
    const int T = kMainTop;
    if (loop) cv.fill(jr(x0 + s0 * w), T + 20, jr((s1 - s0) * w), H - 40, acc, 0x22);
    const uint32_t n = smp.length;
    static int16_t lo16[kWidth], hi16[kWidth];
    static uint8_t pick[kWidth];
    for (int x = 0; x < w; ++x) {
        const uint32_t a = (uint32_t)((double)x / w * n), b0 = (uint32_t)((double)(x + 1) / w * n), b = b0 > a + 1 ? b0 : a + 1;
        const uint32_t stride = (b - a) / 12 > 1 ? (b - a) / 12 : 1;
        double lo = 0, hi = 0;
        for (uint32_t i = a; i < b && i < n; i += stride) {
            const double v = smp.data[i] / 32767.0;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        const double f = (double)x / w;
        const int hh = (int)((hi - lo) * amp);
        lo16[x] = (int16_t)(T + jr(mid - hi * amp));
        hi16[x] = (int16_t)(lo16[x] + (hh > 1 ? hh : 1));
        pick[x] = f >= s0 && f <= s1 ? 0 : 1;   // dim outside the playing region
    }
    cv.columns(x0, lo16, hi16, pick, w, acc, 0x3a3129);
    if (sl && sl->frames) {
        for (int k = 0; k < sl->count; ++k) {
            const int x = jr(x0 + (double)sl->s[k].start / sl->frames * w);
            const bool on = ui.sliceEdit() && k == selSlice;
            cv.fill(x, T + 22, on ? 2 : 1, H - 44, sl->s[k].flags & SLICE_MUTED ? 0x5a5044 : 0xe2a44c, on ? 255 : 170);
            if (on || sl->count <= 16) {
                Str<8> n;
                n.num(k + 1);
                cv.text(F::kDisplay600_16, x + 3, T + 24, n.c_str(), on ? kWhite : kDim);
            }
        }
        Text t;
        t.add(smp.name).add("   ").num(sl->count).add(" SLICES");
        const int beats = kSliceBeats[clampi(ui.shownValue(PG_SLC, SLC_BEATS), 0, kSliceBeatChoices - 1)];
        const float secs = lib.seconds(clampi(pg[0], 0, lib.count - 1));
        if (secs > 0) t.add("   ").num(beats).add(beats == 1 ? " BEAT = " : " BEATS = ").fixed(beats * 60.0 / secs, 1).add(" BPM");
        footer(cv, t.c_str());
        return;
    }
    if (haveLoop && loopX > 0) {   // where the end melts into the start
        const int fw = jr(loopX / smp.length * w);
        cv.fill(jr(x0 + s1 * w) - fw, T + 20, fw, H - 40, 0x7fb8c8, 0x38);
        cv.fill(jr(x0 + s0 * w), T + 20, fw, H - 40, 0x7fb8c8, 0x38);
    }
    const double marks[2] = {s0, s1};
    const char* names[2] = {"START", "END"};
    for (int k = 0; k < 2; ++k) {
        const int x = jr(x0 + marks[k] * w);
        cv.fill(x - 1, T + 22, 2, H - 44, 0xd8805e);
        cv.text(F::kDisplay600_16, marks[k] > 0.9 ? x - 44 : x + 6, T + textTopFromBaseline(F::kDisplay600_16, 62), names[k], kCellText);
    }
    Text t;
    static const char* const kModes[] = {"ONE-SHOT", "GATED", "LOOP"};
    t.add(smp.name).add("   ").fixed(lib.seconds(clampi(pg[0], 0, lib.count - 1)), 2).add(" s   ").add(kModes[clampi(pg[3], 0, 2)]);
    if (rev) t.add("   REVERSE (plays END to START)");
    if (haveLoop) t.add("   LOOP ").fixed(loopLap / (smp.rate ? smp.rate : 44100), 3).add(" s");
    if (showLoop && pg[3] != 2) t.add("   SET PLAY TO LOOP");
    footer(cv, t.c_str());
}

// the label over the picture: LANE n · the face · preset (or SAMPLER)
static void drawSoundLabel(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    Str<4> lno;
    lno.num(ui.part() + 1);
    int x = 24 + cv.text(F::kDisplay600_16, 24, 95, "LANE ", kDim, Align::Left, kLs06);
    x += cv.text(F::kDisplay600_16, x, 95, lno.c_str(), acc, Align::Left, kLs06);
    Text v;
    v.add(GLYPH_DOT).add(faceOf(ui.place(), pj.sounds[ui.part()].engine, ui.face()).name);
    if (samplerOf(pj, ui.part())) v.add(GLYPH_DOT "SAMPLER");
    else if (pj.sounds[ui.part()].engine == core::unit::Cathode && pj.sounds[ui.part()].preset >= 0) v.add(GLYPH_DOT).add(presetName(pj.sounds[ui.part()].preset));
    upper(v);
    cv.text(F::kDisplay600_16, x, 95, v.c_str(), kDim, Align::Left, kLs06);
}

// A descriptor face (U02 #157). COLOUR draws its one-knob filter as the stage plays it (engines/Colour.cpp compile: left closes a low pass from
// 20 kHz, right opens a high pass from 20 Hz, the centre is off) with the level, pan and sends under it. An engine's own face draws its eight
// knobs as columns until the engine pages get their pictures (U02's next step).
static void drawDescFace(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const Sound& so = pj.sounds[ui.part()];
    const int W = kWidth, H = kMainH, T = kMainTop, page = ui.page(), pos = ui.lockPos();
    if (so.engine == core::unit::Prism && page >= kFaceEngine) {
        int np = 0;
        const engines::PageDef* pages = enginePages(so.engine, &np);
        int16_t v[engines::prism::kParams];
        for (int i = 0; i < engines::prism::kParams; ++i) v[i] = (int16_t)(pos >= 0 ? lockValue(ui.pattern(), pos, (uint8_t)i, so.params[i]) : so.params[i]);
        if (enginePageOf(page) < np) drawPrismFace(cv, pages[enginePageOf(page)], PrismFaceIn{v, f.banks, f.tp.playing != 0, f.hitAgeMs, f.active, acc});
        return;
    }
    constexpr int kGridRows = 6;   // the faint rules behind the picture, as drawSound's
    for (int i = 1; i < kGridRows; ++i) cv.fill(0, T + H * i / kGridRows, W, 1, 0x241e19);
    Text t;
    if (page == kFaceColour || page == kFaceColourDeep) {
        namespace col = engines::colour;
        auto v = [&](int i) { return pos >= 0 ? lockValue(ui.pattern(), pos, (uint8_t)(kLockColour + i), so.colour[i]) : so.colour[i]; };
        const int cut = v(col::FILTER);
        const bool on = cut < -10 || cut > 10, hp = cut > 0;
        const double fc = hp ? 20.0 * powf(2.0, 10.0 * cut * 0.001) : 20000.0 * powf(2.0, 10.0 * cut * 0.001);
        const double q = 0.7071 * powf(2.0, 4.0 * v(col::RESO) * 0.001);
        int16_t ys[kWidth + 1];
        for (int x = 0; x < kWidth; ++x) {
            const double hz = 20 * powf(1000, (double)x / W), r = hp ? fc / hz : hz / fc;   // a high pass is the low pass mirrored
            const double m = on ? 1.0 / sqrt((1 - r * r) * (1 - r * r) + (r / q) * (r / q)) : 1.0;
            const double db = 20 * log10f(m > 1e-4 ? m : 1e-4);
            double y = H - 70 - (db + 40) * 4;
            y = y < 24 ? 24 : y > H - 20 ? H - 20 : y;
            ys[x] = (int16_t)(T + jr(y));
        }
        cv.curve(0, ys, kWidth, 3, on ? acc : kDim, T + H, on ? acc : kDim, 0x26);
        if (on) t.add(hp ? "HP " : "LP ").num(jr(fc)).add(" Hz");
        else t.add("FILTER OFF");
        Text lv;
        formatDisplay(lv, col::kParamDefs[col::LEVEL], v(col::LEVEL));
        t.add("   LEVEL ").add(lv.c_str()).add("   REVERB ").num((v(col::REVERB) + 5) / 10).add("%   DELAY ").num((v(col::DELAY) + 5) / 10).ch('%');
    } else {
        int nd = 0;
        const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
        int np = 0;
        const engines::PageDef* pages = enginePages(so.engine, &np);
        const engines::PageDef* pg = page >= kFaceEngine && enginePageOf(page) < np ? &pages[enginePageOf(page)] : nullptr;
        for (int i = 0; i < cap::kPageKnobs && pg && defs; ++i) {
            const uint8_t idx = pg->knob[i];
            if (idx == engines::kNoParam || idx >= nd) continue;
            const core::ParamDef& d = defs[idx];
            const int val = pos >= 0 ? lockValue(ui.pattern(), pos, idx, so.params[idx]) : so.params[idx];
            const double at = d.hi > d.lo ? (double)(val - d.lo) / (d.hi - d.lo) : 0.0;
            const int cw = W / 8, h = jr((H - 120) * at);
            cv.fill(i * cw + 14, T + H - 40 - h, cw - 28, h > 2 ? h : 2, acc);
        }
        const char* name = so.engine == core::unit::Cathode ? "CATHODE" : engines::find(so.engine) ? engines::find(so.engine)->name : "NO ENGINE";
        t.add(name);
    }
    footer(cv, t.c_str());
}

static void drawSound(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int W = kWidth, H = kMainH, T = kMainTop;
    const int page = ui.page();
    if (isDescFace(page)) { drawDescFace(cv, ui, f, acc); drawSoundLabel(cv, ui, acc); return; }
    int16_t pg[8];
    for (int i = 0; i < 8; ++i) pg[i] = (int16_t)ui.shownValue(page, i);   // an open step lock shows in the picture too
    // grid
    for (int i = 1; i < 6; ++i) cv.fill(0, T + H * i / 6, W, 1, 0x241e19);   // count-ok: the curve view's six grid bands
    const int mid = H / 2 + 10;
    const double amp = 120;
    int16_t ys[kWidth + 1];
    auto path = [&](auto fn, int thickness = 3) {
        for (int x = 0; x <= W; ++x) ys[x] = (int16_t)(T + jr(fn((double)x / W)));
        cv.curve(0, ys, kWidth + 1, thickness, acc);
    };
    Text t;
    if (page == PG_SMP) {
        drawSample(cv, ui, acc, pg);
    } else if (page == PG_LOOP) {
        int16_t sp[8];
        for (int i = 0; i < 8; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        drawSample(cv, ui, acc, sp, nullptr, true);
    } else if (page == PG_SLC) {
        int16_t sp[8];
        for (int i = 0; i < 8; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        const SliceMap* sl = ui.shownSlices();
        if (sl && sl->sample != sp[0]) sl = nullptr;   // a step lock shows another sample, not this one's cuts
        if (sl) drawSample(cv, ui, acc, sp, sl);
        else if (pg[SLC_MODE] == SLICE_OFF) footer(cv, "SLICING IS OFF: TURN MODE TO STEP OR SYNC");
        else footer(cv, "CUTTING THE SAMPLE");
    } else if (page == PG_OSC1 || page == PG_OSC2) {
        const int wv = pg[0], am = pg[2], shp = pg[1];
        const bool bank = waveIsBank(wv);
        const int shape = bank ? waveBankNearest(waveBankOf(wv)) : wv;   // a bank is drawn as the basic wave it is nearest to
        path([&](double tt) { return mid - amp * waveAt(shape, fmod(tt * 3, 1.0), bank ? 0 : am, bank ? 0 : shp); });
        formatWave(t, wv);
        if (bank) t.add("  ").add(waveCategoryName(waveBankCategory(waveBankOf(wv)))).add("  POSITION ").num(jr(shp / 1.27)).ch('%');
        else if (wv == 0) t.add("  PHASE-DISTORTED  ").num(jr(am / 127.0 * 100)).ch('%');
        footer(cv, t.c_str());
    } else if (page == PG_FLT1 || page == PG_FLT2 || page == PG_SFLT) {
        const double q = 0.5 + pg[2] / 127.0 * 16, fc = cutHz(pg[1]);
        const int ty = pg[0];
        auto mag = [&](double hz) {
            const double w0 = 2 * M_PI * fc / 48000, w = 2 * M_PI * hz / 48000, alpha = sinf(w0) / (2 * q), cw = cosf(w0);
            double b0, b1, b2;
            const double a0 = 1 + alpha, a1 = -2 * cw, a2 = 1 - alpha;
            if (ty == 2) { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; }
            else if (ty == 1) { b0 = alpha; b1 = 0; b2 = -alpha; }
            else if (ty == 3 && page != PG_SFLT) { b0 = 1; b1 = -2 * cw; b2 = 1; }
            else { b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; }
            const double cw1 = cosf(w), sw1 = sinf(w), cw2 = cosf(2 * w), sw2 = sinf(2 * w);
            const double nr = b0 + b1 * cw1 + b2 * cw2, ni = -(b1 * sw1 + b2 * sw2), dr = a0 + a1 * cw1 + a2 * cw2, di = -(a1 * sw1 + a2 * sw2);
            return sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
        };
        for (int x = 0; x < kWidth; ++x) {
            const double hz = 20 * powf(1000, (double)x / W), m = mag(hz), db = 20 * log10f(m > 1e-4 ? m : 1e-4);
            double y = H - 70 - (db + 40) * 4;
            y = y < 24 ? 24 : y > H - 20 ? H - 20 : y;
            ys[x] = (int16_t)(T + jr(y));
        }
        const bool f2off = page == PG_FLT2 && pg[5] == 0;   // filter 2 is off: its curve is drawn, but as what it would do
        cv.curve(0, ys, kWidth, 3, f2off ? kDim : acc, T + H, f2off ? kDim : acc, 0x26);
        static const int kHz[3] = {100, 1000, 10000};
        static const char* const kHzNames[3] = {"100", "1k", "10k"};
        for (int k = 0; k < 3; ++k)
            cv.text(F::kDisplay600_16, jr(logf(kHz[k] / 20.0) / logf(1000.0) * W) + 4, T + textTopFromBaseline(F::kDisplay600_16, H - 6), kHzNames[k], kDim);
        t.add(page == PG_SFLT ? (ty == 1 ? "BP" : ty == 2 ? "HP" : "LP") : kModels[ty]).add("  ").num(jr(fc)).add(" Hz");
        if (f2off) t.add("  OFF");
        caption(cv, t.c_str());
    } else if (page == PG_AMP || page == PG_SAMP) {
        const double A = envMs(pg[0]), D = envMs(pg[1]), Su = pg[2] / 127.0, R = envMs(pg[3]), tot = A + D + 400 + R, sc = (W - 60) / tot;
        // a segment is drawn at least 10 px wide (a 2 ms attack on a scale of a second is a vertical jag, not a shape); the sustain plateau gives the room back
        auto seg = [&](double ms) { const double w = ms * sc; return w < 10 ? 10.0 : w; };
        const double wA = seg(A), wD = seg(D), wR = seg(R), wS = (W - 60) - wA - wD - wR > 60 ? (W - 60) - wA - wD - wR : 60;
        const double px[5] = {30, 30 + wA, 30 + wA + wD, 30 + wA + wD + wS, 30 + wA + wD + wS + wR};
        const double py[5] = {(double)H - 40, 50, 50 + (1 - Su) * (H - 90), 50 + (1 - Su) * (H - 90), (double)H - 40};
        const int xa = 30, xb = jr(px[4]);
        int n = 0;
        for (int x = xa; x <= xb && n < kWidth; ++x, ++n) {
            int s = 0;
            while (s < 3 && x > px[s + 1]) ++s;
            const double f = px[s + 1] > px[s] ? (x - px[s]) / (px[s + 1] - px[s]) : 1.0;
            ys[n] = (int16_t)(T + jr(py[s] + (py[s + 1] - py[s]) * (f > 1 ? 1 : f)));
        }
        for (int k = 1; k < 4; ++k) {   // a corner closer than a column to the next one would be skipped: put it on its column
            const int col = jr(px[k]) - xa;
            if (col > 0 && col < n) ys[col] = (int16_t)(T + jr(py[k]));
        }
        cv.curve(xa, ys, n, 3, acc);
        t.add("A ").num(jr(A)).add(" ms   D ").num(jr(D)).add(" ms   S ").num(jr(Su * 100)).add("%   R ").num(jr(R)).add(" ms");
        caption(cv, t.c_str());
    } else if (page == PG_GRIT) {
        const int bits = pg[0];
        const double lv = powf(2, bits - 1);
        path([&](double tt) { const double s = sinf(2 * M_PI * tt * 2); return mid - amp * (floor(s * lv + 0.5) / lv); });
        t.num(bits).add(" BIT  ").add(pg[1] > 0 ? "COMPANDED" : "LINEAR");
        caption(cv, t.c_str());
    } else if (page == PG_MOD) {
        const int sh = pg[3];
        const double d = pg[1] / 127.0;
        path([&](double tt) { return mid - amp * d * waveAt(sh, fmod(tt * (1 + pg[0] / 40.0), 1.0), 0, 0); });
        t.add("LFO ").add(kWaves[sh]).add(" > ").add(pageDef(PG_MOD).p[2].list[pg[2]]).add("   depth ").num(jr(d * 100)).ch('%');
        caption(cv, t.c_str());
    } else if (page == PG_SUB) {
        const int vals[5] = {pg[0], pg[2], pg[3], pg[6], pg[7]};
        static const char* const kNames[5] = {"SUB", "NOISE", "RING", "BLEND", "WIDTH"};
        for (int i = 0; i < 5; ++i) {
            const int x = 90 + i * 170, h = jr(vals[i] / 127.0 * 230);
            cv.fill(x, T + H - 50 - h, 80, h, acc, 0x55);
            cv.text(F::kDisplay600_16, x + 20, T + textTopFromBaseline(F::kDisplay600_16, H - 28), kNames[i], kDim);
        }
        t.add("UNISON ").num(pg[4]).add(pg[4] > 1 ? " VOICES" : " VOICE");
        caption(cv, t.c_str());
    } else {
        static const char* const kLines[] = {"Master level, pitch-bend range, MIDI channel, fine tune,", "clock source and preview volume live here.", "",
                                             "Tempo, swing and pattern are on the PLAY view."};
        for (int i = 0; i < int(sizeof(kLines) / sizeof(kLines[0])); ++i) cv.text(F::kDisplay600_16, 40, T + textTopFromBaseline(F::kDisplay600_16, 80 + i * 34), kLines[i], kDim);
    }
    drawSoundLabel(cv, ui, acc);
}

// ------------------------------------------------------------------------------------------------------------------------------------
// MIXER

static void drawMixer(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const Ladder& lad = ui.ladder();
    const int lvl = f.degradeLevel;
    static const char* const kPrioLow[] = {"low", "mid", "high", "keep"};
    {   // one view since L11: the sounds' levels, voices and cost (the voices, priority and CPU views left the device)
        constexpr int kColW = kWidth / kSounds, kInW = kColW - 20;
        for (int i = 0; i < kSounds; ++i) {
            const Sound& p = pj.sounds[i];
            const bool smp = samplerOf(pj, i);
            const bool idle = (pj.idle >> i) & 1;
            const int level = p.colour[engines::colour::LEVEL];   // COLOUR LEVEL, 0.1 dB (-60 dB is off)
            const uint32_t pc = kPartHex[i];
            const int x0 = i * kColW, x = x0 + 11;
            if (i) cv.fill(x0, kMainTop, 1, kMainH, kLine);
            if (i == ui.part()) cv.fill(x0 + 1, kMainTop, kColW - 1, 4, pc);
            Str<4> no;
            no.num(i + 1);
            const int hw = cv.text(F::kDisplay700_22, x, 135, no.c_str(), pc, Align::Left, 35);
            cv.text(F::kDisplay600_16, x + hw + 6, 140, smp ? "SMP" : "SYN", kDim, Align::Left, kLs04);
            cv.text(F::kMono400_16, x, 173, idle ? "silent" : smp ? "samples" : (p.preset >= 0 ? presetName(p.preset) : ""), kDim, Align::Left, 0, kInW);
            cv.fill(x, 208, 22, 145, kStepOff, 255, 3);
            const int fh = jr((level + 600) / 660.0 * 145);
            cv.fill(x, 353 - fh, 22, fh, pc, 255, 3);
            {   // the level in dB beside the fader, the priority under it
                Str<8> n;
                if (level <= -600) n.add("OFF"); else n.fixed(level / 10.0, 1);
                cv.text(F::kMono600_18, x + 32, 208, n.c_str(), kInk);
                cv.text(F::kMono400_16, x + 32, 232, kPrioLow[p.priority], kDim);
            }
            const int act = f.voices[i];
            const int slots = smp ? 8 : 5, vw = kInW / slots;
            for (int v = 0; v < slots; ++v) {
                const int vx = x + v * vw;
                if (v < p.voices) cv.fill(vx, 365, vw - 3, 16, v < act ? kWhite : pc, 255, 3);
                else cv.fill(vx, 365, vw - 3, 16, kMeterBg, 255, 3);
            }
            // "2 x 1.00 = 2.00 · lanes 1 2 3", and the degraded figures in red when the CPU gives things up
            const float unit = cost::voiceUnit(partDesc(pj, i), kFwCost), pc2 = partCost(pj, i);
            Text a, b;
            a.num(p.voices).add("x").fixed(unit, 2);
            if (pj.fx.amp[i][0] > 0) a.ch('+').fixed(cost::ampCost((uint8_t)pj.fx.amp[i][0]), 2);
            a.add(" =").fixed(pc2, 2);
            if (lvl > 0) {
                const cost::PartDesc e = degradedPart(pj, i, lad, lvl);
                const float ec = cost::partCost(e, kFwCost);
                if (fabsf(ec - pc2) > 0.004f) b.add(" " GLYPH_ARROW).fixed(ec, 2);
            }
            Run runs[2] = {{&F::kMono400_16, a.c_str(), kDim, 0}, {&F::kMono600_18, b.c_str(), kWarn, 0}};   // count-ok: the two text runs of this line
            drawRuns(cv, x, 392, kInW, 19, runs, 2);
        }
    }
}

// ------------------------------------------------------------------------------------------------------------------------------------
// lists: BROWSE, SONG, the PROJECT card

struct ListRow {
    const char* c;        // the left column (category, row number)
    const char* name;
    const char* small;    // after the name, dimmer
    const char* tag;      // right
    bool sel, play;
};
static void drawListRow(Canvas& cv, int y, int h, const ListRow& r, uint32_t acc, const Font& nameF, const Font& nameSel, int nameDy, int smallDy) {
    if (r.sel) cv.fill(0, y, kWidth, h - 1, acc);
    cv.fill(0, y + h - 1, kWidth, 1, kListLine);
    if (r.play) cv.fill(0, y, 4, h - 1, kGood);
    const uint32_t fg = r.sel ? kDark : kInk;
    const int cy = y + (h - 1 - 21) / 2;
    Str<24> c;
    c.add(r.c);
    upper(c);
    cv.text(F::kDisplay600_16, 28, cy, c.c_str(), fg, Align::Left, kLs04, 86, kOpacity70);
    const Font& nf = r.sel ? nameSel : nameF;
    const int w = cv.text(nf, 118, y + nameDy, r.name, fg, Align::Left, 0, 680);
    if (r.small && *r.small) cv.text(r.sel ? F::kMono600_18 : F::kMono400_16, 118 + w + 10, y + smallDy, r.small, fg, Align::Left, 0, 0, kOpacity60);
    if (r.tag && *r.tag) cv.text(F::kDisplay600_16, 932, cy, r.tag, fg, Align::Right, kLs02);
}

// BROWSE: a crate of record sleeves. The one under the cursor stands in the middle, big, its record half out; three each side lean back,
// smaller and dimmer. Under it: its name, what it is, and where it is on now; under that the whole crate as a row of tabs, one per item
// in its role's colour, so the library's shape is seen at a glance and the cursor's place in it.
struct Sleeve {
    const char* name = "";
    Text sub, tag;      // sub: role and engine (or category and length, or where a kit lives); tag: where it is on
    int kind = 0;       // 0 a sound preset, 1 a sample, 2 a kit
    int role = 0;       // app::Role (a sound), the category (a sample)
    uint32_t col = 0;
    uint16_t seed = 0;
    bool on = false;
    const int16_t* data = nullptr;   // a sample's audio, when it is loaded: its picture is its own waveform
    uint32_t len = 0;
};
static uint32_t roleColour(int role) {
    switch (roleDesc((uint8_t)role).group) {
        case RoleGroup::Floor: return 0xd9773f;
        case RoleGroup::Motion: return 0x5cb8b0;
        case RoleGroup::Harmony: return 0xddb24a;
        case RoleGroup::Air: return 0x9a87c8;
        default: return 0x8a7e6e;
    }
}
static uint32_t seedHash(uint32_t s) {
    uint32_t h = 2166136261u ^ s;
    for (int k = 0; k < 3; ++k) h = (h ^ (h >> 13)) * 16777619u;   // count-ok: hash mixing rounds
    return h;
}
// The role's picture, in art pixels of `p`, centred on (cx, cy), about 12 p across.
static void roleGlyph(Canvas& cv, int cx, int cy, int p, int role, uint32_t c, uint32_t bg) {
    namespace A = art;
    switch ((Role)role) {
        case Role::Kick:   // a drum head and its beater
            A::disc(cv, cx, cy, 6 * p, c); A::disc(cv, cx, cy, 4 * p, bg); A::disc(cv, cx, cy, p, c);
            cv.fill(cx + 4 * p, cy - 7 * p, p, 4 * p, c); break;
        case Role::Snare:   // a shell and its wires
            cv.fill(cx - 6 * p, cy - 3 * p, 12 * p, 6 * p, c, 255, p);
            for (int k = 0; k < 3; ++k) cv.fill(cx - 5 * p + k * 4 * p, cy + 4 * p, 2 * p, p, c);   // count-ok: the three wire marks
            cv.fill(cx - 5 * p, cy - 2 * p, 10 * p, p, bg); break;
        case Role::Hat: case Role::Ride: {   // cymbals on a stand (a ride: one, wide)
            const bool ride = (Role)role == Role::Ride;
            cv.fill(cx - p / 2, cy - 4 * p, p, 10 * p, c);
            cv.fill(cx - (ride ? 7 : 5) * p, cy - 3 * p, (ride ? 14 : 10) * p, p, c);
            cv.fill(cx - 2 * p, cy - 4 * p, 4 * p, p, c);
            if (!ride) cv.fill(cx - 5 * p, cy - p, 10 * p, p, c);
            break;
        }
        case Role::Perc: case Role::Tom:   // a stepped triangle (a tom: a small head on top)
            for (int k = 0; k < 6; ++k) cv.fill(cx - k * p, cy - 3 * p + k * p, (2 * k + 1) * p, p, c);   // count-ok: the triangle's six rows
            if ((Role)role == Role::Tom) A::disc(cv, cx, cy - 6 * p, 2 * p, c);
            break;
        case Role::Bass: case Role::Lead: case Role::Arp: {   // a wave: bass slow and thick, lead a saw, arp a stair
            int prev = (Role)role == Role::Bass ? 0 : (Role)role == Role::Lead ? 3 : 2;
            for (int x = -6; x < 6; ++x) {   // count-ok: twelve art pixels across
                int y = 0;
                static constexpr int8_t kSine[12] = {0, -2, -3, -3, -3, -2, 0, 2, 3, 3, 3, 2};   // count-ok: one cycle over twelve art pixels
                if ((Role)role == Role::Bass) y = kSine[x + 6];
                else if ((Role)role == Role::Lead) y = 3 - ((x + 6) % 6);
                else y = 2 - ((x + 6) / 3) % 4;
                const int t = 1, top = (y < prev ? y : prev) - t, bot = (y > prev ? y : prev) + t;   // joined to the last column
                cv.fill(cx + x * p, cy + top * p, p, (bot - top) * p, c);
                prev = y;
            }
            break;
        }
        case Role::Chord:   // three stacked notes
            for (int k = 0; k < 3; ++k) cv.fill(cx - 5 * p + k * p, cy - 4 * p + k * 3 * p, 8 * p, 2 * p, c, 255, p / 2);   // count-ok: a triad
            break;
        case Role::Pad:   // a soft cloud
            A::disc(cv, cx - 3 * p, cy + p, 3 * p, c); A::disc(cv, cx + 2 * p, cy, 4 * p, c); A::disc(cv, cx + 5 * p, cy + 2 * p, 2 * p, c);
            cv.fill(cx - 6 * p, cy + 2 * p, 13 * p, 2 * p, c); break;
        default: A::disc(cv, cx, cy, 2 * p, c); break;
    }
}
// A sample's picture: a waveform from its seed. A kit's: its ten lanes' colours in two rows.
static void sleeveArt(Canvas& cv, const Sleeve& s, int cx, int cy, int p, uint32_t ink, uint32_t bg) {
    if (s.kind == 0) { roleGlyph(cv, cx, cy, p, s.role, ink, bg); return; }
    uint32_t h = seedHash(s.seed);
    if (s.kind == 1 && s.data && s.len) {   // the waveform: each column's peak, from a few dozen frames of its stretch (cheap at any length)
        constexpr int kTaps = 32;
        const int kCols = p >= 6 ? 24 : 12, cw = 12 * p / kCols;   // a big sleeve: finer columns over the same width
        for (int c = 0; c < kCols; ++c) {
            const uint32_t a = (uint32_t)((uint64_t)s.len * c / kCols), b = (uint32_t)((uint64_t)s.len * (c + 1) / kCols);
            const uint32_t step = b > a + kTaps ? (b - a) / kTaps : 1;
            int pk = 0;
            for (uint32_t i = a; i < b; i += step) { const int v = s.data[i] < 0 ? -s.data[i] : s.data[i]; if (v > pk) pk = v; }
            const int amp = 1 + (int)(5.0f * sqrtf((float)pk / 32768.0f) + 0.5f);   // art pixels each way, 1..6, square-root scaled so a tail still shows
            cv.fill(cx + (c - kCols / 2) * cw, cy - amp * p, cw - 1 > 0 ? cw - 1 : 1, 2 * amp * p, ink);
        }
        return;
    }
    if (s.kind == 1) {
        for (int x = -6; x < 6; ++x, h = seedHash(h)) {   // count-ok: twelve art pixels across
            const int a = 1 + (int)(h % 5) * (6 - (x < 0 ? -x : x)) / 6;
            cv.fill(cx + x * p, cy - a * p, p - 1 > 0 ? p - 1 : 1, 2 * a * p, ink);
        }
        return;
    }
    for (int i = 0; i < kSounds; ++i)
        cv.fill(cx - kSounds / 4 * 2 * p - p + (i % (kSounds / 2)) * 2 * p + p / 2, cy - 2 * p + (i / (kSounds / 2)) * 3 * p, 2 * p - 2, 2 * p, kPartHex[i], 255, p / 3);
}
// One sleeve, w x w at (x, y): ink edge, the colour's stock, one of four prints from its seed, its picture in cream. `dim` 0..255 darkens it.
static void drawSleeve(Canvas& cv, int x, int y, int w, const Sleeve& s, int dim) {
    const uint32_t stock = mix(s.col, kScreenBg, dim), deep = mix(mix(s.col, 0x000000, 150), kScreenBg, dim), cream = mix(kCardStock, kScreenBg, dim);
    const uint32_t h = seedHash(s.seed * 7u + 1u);
    cv.fill(x + 4, y + 5, w, w, 0x000000, 110, 3);            // its shadow
    cv.fill(x, y, w, w, mix(kCardInk, kScreenBg, dim), 255, 3);
    cv.fill(x + 2, y + 2, w - 4, w - 4, stock, 255, 2);
    const int u = w / 12;
    cv.pushClip(x + 2, y + 2, w - 4, w - 4);
    switch (h & 3) {
        case 0: for (int k = 0; k < 4; ++k) cv.fill(x + 2, y + 2 + (2 * k + 1) * (w - 4) / 8, w - 4, u, deep); break;   // count-ok: four bands
        case 1: art::disc(cv, x + w * (4 + (int)(h >> 4) % 5) / 12, y + w * (3 + (int)(h >> 8) % 4) / 12, w * 5 / 12, deep); break;
        case 2: for (int r = 1; r < 6; ++r) for (int c = 1; c < 6; ++c) cv.fill(x + c * w / 6 - u / 3, y + r * w / 6 - u / 3, u * 2 / 3, u * 2 / 3, deep); break;   // count-ok: a 5 x 5 halftone
        default: for (int k = 0; k < 5; ++k) cv.fill(x + 2, y + w - 2 - (k + 1) * (w - 4) / 5, (k + 1) * (w - 4) / 5, (w - 4) / 5, deep); break;   // count-ok: five steps
    }
    sleeveArt(cv, s, x + w / 2, y + w / 2, w / 24 > 2 ? w / 24 : 2, cream, stock);
    cv.popClip();
    cv.fill(x + 2, y + w - 2 - u / 2, w - 4, u / 2, mix(deep, 0x000000, 200));   // the worn foot
}
// The record half out of the big sleeve, its label the sleeve's colour; it turns (a mark on the label) while it is on and the transport runs.
static void drawDisc(Canvas& cv, int cx, int cy, int r, uint32_t col, int turn) {
    art::disc(cv, cx, cy, r, 0x0b0907);
    for (int k = 1; k < 4; ++k) {   // count-ok: three grooves
        art::disc(cv, cx, cy, r - k * r / 5, 0x1d1915);
        art::disc(cv, cx, cy, r - k * r / 5 - 3, 0x0b0907);
    }
    art::disc(cv, cx, cy, r / 3, col);
    art::disc(cv, cx, cy, 3, 0x0b0907);
    if (turn >= 0) {
        static constexpr int8_t kDx[8] = {0, 7, 10, 7, 0, -7, -10, -7}, kDy[8] = {-10, -7, 0, 7, 10, 7, 0, -7};
        cv.fill(cx + kDx[turn & 7] * r / 40 - 3, cy + kDy[turn & 7] * r / 40 - 3, 6, 6, kCardInk);
    }
}
static void drawBrowse(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const int n = ui.browseCount(), sel = ui.browseIdx();
    const bool sm = ui.isSamplerPart(ui.part());
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    auto sleeveOf = [&](int idx, Sleeve& s) {
        const int it = ui.browseItem(idx);
        s.seed = (uint16_t)(it * 31 + (ui.browseKits() ? 7 : sm ? 13 : 0));
        if (ui.browseAlts()) {
            const HotSound* h = ui.browseAlt(it);
            if (!h) return false;
            s.role = h->role;
            s.name = presetName(h->id);
            s.seed = (uint16_t)(h->id * 31);
            s.sub.add(roleDesc((uint8_t)h->role).name).add("  ").add(engineName(h->sound.engine));
            if (it == ui.browseAltOn()) s.tag.add(ui.browseKitWaiting() ? "AT THE BAR" : "ON");
            s.on = it == ui.browseAltOn() && !ui.browseKitWaiting();
        } else if (ui.browseKits()) {
            s.kind = 2;
            s.name = ui.browseKitName(it);
            s.sub.add(ui.browseKitOnCard(it) ? "ON THE CARD" : "FACTORY KIT");
            if (it == ui.browseKitOn()) s.tag.add(ui.browseKitWaiting() ? "AT THE BAR" : "ON");
            s.on = it == ui.browseKitOn() && !ui.browseKitWaiting();
            s.col = kPartHex[(it * 3) % kSounds];
            return true;
        } else if (sm) {
            s.kind = 1;
            s.role = lib.items[it].cat;
            s.name = lib.items[it].name;
            s.data = lib.items[it].data;
            s.len = lib.items[it].length;
            s.sub.add(lib.cats[lib.items[it].cat]);
            if (lib.items[it].length) s.sub.add("  ").fixed(lib.seconds(it), 2).add(" s");   // known once the sample has been loaded
            for (int k = 0; k < kLanes; ++k)
                if (samplerOf(pj, k) && sampleOf(pj, k) == it) { s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1); s.on = true; }
            s.col = kPartHex[(s.role * 3 + 1) % kSounds];
            return true;
        } else {
            s.role = presetRole(it);
            s.name = presetName(it);
            s.sub.add(roleDesc((uint8_t)s.role).name);
            if (presetEngine(it) != core::unit::Cathode) s.sub.add("  ").add(engineName(presetEngine(it)));   // (CATHODE's go unmarked)
            for (int k = 0; k < kSounds; ++k)
                if (ui.browseLoaded(k) == it && !samplerOf(pj, k)) { s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1); s.on = true; }
        }
        s.col = roleColour(s.role);
        return true;
    };
    constexpr int kBig = 196, kBigX = 296, kBigY = 92, kSide = 3, kDiscR = 92, kDiscX = kBigX + kBig + 30;
    static constexpr int kW[kSide] = {120, 100, 84}, kGap[kSide] = {18, 12, 10}, kShade[kSide] = {200, 150, 110};
    // the far ones first, so the near ones lie over them
    for (int k = kSide - 1; k >= 0; --k) {
        for (int side = -1; side <= 1; side += 2) {
            const int idx = sel + side * (k + 1);
            if (idx < 0 || idx >= n) continue;
            int x = side < 0 ? kBigX : kDiscX + kDiscR + 26;   // right of the big sleeve: past its record
            for (int j = 0; j <= k; ++j) x += side < 0 ? -(kGap[j] + kW[j]) : (j ? kGap[j] + kW[j - 1] : kGap[0] - 18);
            Sleeve s;
            if (!sleeveOf(idx, s)) continue;
            drawSleeve(cv, x, kBigY + kBig / 2 - kW[k] / 2, kW[k], s, kShade[k]);
            if (s.on) cv.fill(x + kW[k] / 2 - 4, kBigY + kBig / 2 + kW[k] / 2 + 8, 8, 8, kGood, 255, 4);
        }
    }
    Sleeve s;
    if (n > 0 && sleeveOf(sel, s)) {
        drawDisc(cv, kDiscX, kBigY + kBig / 2, kDiscR, s.col, s.on && f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep / 2 : -1);
        drawSleeve(cv, kBigX, kBigY, kBig, s, 255);
        cv.text(F::kDisplay700_22, kWidth / 2, 304, s.name, kInk, Align::Center, kLs02);
        Text sub;
        sub.add(s.sub.c_str());
        upper(sub);
        cv.text(F::kMono400_16, kWidth / 2, 334, sub.c_str(), kDim, Align::Center, kLs04);
        if (!s.tag.empty()) {
            const int tw = Canvas::measure(F::kDisplay600_16, s.tag.c_str(), kLs06) + 20;
            cv.fill(kBigX + kBig - tw + 8, kBigY - 10, tw, 26, s.on ? kGood : acc, 255, 3);
            cv.text(F::kDisplay600_16, kBigX + kBig - tw / 2 + 8, kBigY - 8, s.tag.c_str(), kDark, Align::Center, kLs06);
        }
    }
    // the crate's tabs: every item, in its colour; the cursor's tall
    constexpr int kTabsX = 80, kTabsW = kWidth - 2 * kTabsX, kTabsY = 380, kTabH = 14;
    const int per = n > 0 ? kTabsW / n : 1, shown = n < kTabsW / 2 ? n : kTabsW / 2, tabW = per > 16 ? 14 : per > 3 ? per - 2 : 1;
    for (int i = 0; i < shown; ++i) {
        const int idx = (int)((long)i * n / shown);
        Sleeve t;
        if (!sleeveOf(idx, t)) continue;
        const int x = kTabsX + (int)((long)i * kTabsW / shown);
        cv.fill(x, kTabsY, tabW, kTabH, t.col, t.on ? 255 : 150);
    }
    if (n > 0) {
        const int x = kTabsX + (int)((long)sel * kTabsW / n) + tabW / 2;
        cv.fill(x - 3, kTabsY - 10, 6, kTabH + 20, kInk, 255, 2);
    }
}

// INFO's lanes as a patch bay: each lane's plug (its number, colour and what it plays) cabled to its MIDI channel's socket. A channel one lane
// has sits on that lane's row; a shared one sits between its lanes, so the cables that meet there say "shared". On each cable, by the plug,
// the note it listens for ("all": every note); a cable whose note another lane on its channel also has is red (MIDI in reaches the first).
static void drawMidi(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    const int y0 = 197, rowH = 25, plugX = 352, sockX = 690;
    cv.text(F::kDisplay600_16, 28, 172, "LANE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 120, 172, "PLAYS", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, 384, 172, "NOTE", kDim, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, sockX - 8, 172, "MIDI IN", kDim, Align::Left, kLs04);
    auto rowY = [&](int i) { return y0 + i * rowH + rowH / 2; };
    auto sockY = [&](int ch) {   // the mean of its lanes' rows
        int s = 0, n = 0;
        for (int k = 0; k < kLanes; ++k) if (pj.sounds[k].midiCh == ch) { s += rowY(k); ++n; }
        return n ? s / n : 0;
    };
    const int selLane = ui.infoRow() > 0 ? ui.midiLane() : -1;
    // the cables, under everything: a sag of dots from the plug to the socket
    for (int i = 0; i < kLanes; ++i) {
        const Sound& m = pj.sounds[i];
        if (!m.midiCh) continue;
        int same = -1;
        if (lanesOnChannel(pj, m.midiCh) > 1)
            for (int k = 0; k < kLanes && same < 0; ++k) if (k != i && pj.sounds[k].midiCh == m.midiCh && pj.sounds[k].midiNote == m.midiNote) same = k;
        const uint32_t c = same >= 0 ? kWarn : kPartHex[i];
        Text note;   // the cable leaves from after its note's label
        if (lanesOnChannel(pj, m.midiCh) > 1 || samplerOf(pj, i)) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote); }
        else note.add("all");
        const int ya = rowY(i), yb = sockY(m.midiCh), xa = plugX + 34 + Canvas::measure(i == selLane ? F::kMono600_18 : F::kMono400_16, note.c_str()), xb = sockX - 14;
        const int sag = 10 + (ya > yb ? ya - yb : yb - ya) / 6;
        constexpr int kDots = 28;
        for (int t = 1; t < kDots; ++t) {   // a quadratic: the control point below the middle
            const int u = kDots - t;
            const int x = (u * u * xa + 2 * u * t * ((xa + xb) / 2) + t * t * xb) / (kDots * kDots);
            const int y = (u * u * ya + 2 * u * t * ((ya > yb ? ya : yb) + sag) + t * t * yb) / (kDots * kDots);
            cv.fill(x - 2, y - 2, 4, 4, c, i == selLane ? 255 : 170);
        }
        cv.fill(plugX + 12, ya - 1, 8, 3, c, i == selLane ? 255 : 170);   // the lead from the plug to its label
    }
    for (int i = 0; i < kLanes; ++i) {
        const Sound& m = pj.sounds[i];
        const int y = y0 + i * rowH, cy = rowY(i);
        const bool sel = i == selLane, smp = samplerOf(pj, i);
        if (sel) cv.fill(0, y, plugX - 8, rowH - 1, acc, 255, 3);
        const uint32_t fg = sel ? kDark : kInk;
        const int ty = y + (rowH - 1 - 20) / 2;
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, 46, ty, no.c_str(), fg, Align::Right);
        cv.fill(60, y + 3, 30, rowH - 7, kPartHex[i], 255, 3);
        Text what;
        if (smp) what.add(lib.count ? lib.items[clampi(sampleOf(pj, i), 0, lib.count - 1)].name : "?");
        else { what.add("synth, root "); noteName(what, ui.pattern().lanes[i].root); }
        cv.text(F::kMono400_16, 120, ty, what.c_str(), fg, Align::Left, 0, 220);
        // the plug
        cv.fill(plugX - 6, cy - 6, 18, 12, kCardInk, 255, 3);
        cv.fill(plugX - 4, cy - 4, 14, 8, m.midiCh ? kPartHex[i] : kOffText, 255, 2);
        if (!m.midiCh) { cv.text(F::kMono400_16, plugX + 24, ty, "OFF", kDim); continue; }
        Text note;
        if (lanesOnChannel(pj, m.midiCh) > 1 || smp) { note.num(m.midiNote).ch(' '); noteName(note, m.midiNote); }
        else note.add("all");
        cv.text(sel ? F::kMono600_18 : F::kMono400_16, plugX + 24, ty, note.c_str(), sel ? kInk : kCellText);
    }
    // the sockets: one per channel in use, its number, and what it does
    for (int ch = 1; ch <= lim::kMidiCh.hi; ++ch) {
        const int n = lanesOnChannel(pj, ch);
        if (!n) continue;
        const int y = sockY(ch);
        bool smp = false, mine = false;
        for (int k = 0; k < kLanes; ++k) if (pj.sounds[k].midiCh == ch) { smp |= samplerOf(pj, k); mine |= k == selLane; }
        art::disc(cv, sockX, y, 12, kCardInk);
        art::disc(cv, sockX, y, 6, mine ? kInk : 0x6b5a46);
        art::disc(cv, sockX, y, 2, kCardInk);
        Text t;
        t.add("CH ").num(ch);
        const int w = cv.text(mine ? F::kMono600_18 : F::kMono400_16, sockX + 20, y - 11, t.c_str(), mine ? kInk : kCellText);
        Text h;
        if (n > 1) h.num(n).add(" lanes");
        else h.add(smp ? "transposes" : "every note");
        cv.text(F::kMono400_16, sockX + 30 + w, y - 10, h.c_str(), kDim);
    }
}

// MEMORY's last row: a pattern to files
static void drawExport(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const Ground& g = pj.grounds[ui.exportSongIndex()];
    Text t;
    t.add("PATTERN P").num(ui.exportSongIndex() + 1);
    cv.text(F::kDisplay700_22, 32, 150, t.c_str(), acc);
    t.clear();
    t.num(g.bars).add(g.bars == 1 ? " bar" GLYPH_DOT : " bars" GLYPH_DOT).num(followsProject(g) ? pj.bpm : g.bpm).add(" BPM");
    cv.text(F::kMono400_16, 224, 153, t.c_str(), kInk);
    static const char* const kAbout[kExportKinds] = {"The pattern once through, stereo, 16-bit, 44.1 kHz, effects and all.", "A WAV for each lane that plays. They keep their effects, and line up from the start.",
                                                     "A MIDI file: a track for each lane, with the notes as they play."};
    cv.text(F::kMono400_16, 32, 198, kAbout[ui.exportKind()], kInk);
    cv.text(F::kMono400_16, 32, 226, ui.exportPlace(), kDim);
    if (ui.exporting()) {
        const ExportStatus& e = ui.exportStatus();
        const int w = 896;
        cv.fill(32, 300, w, 22, 0x2c251f, 255, 3);
        cv.fill(32, 300, w * e.percent / 100, 22, acc, 255, 3);
        t.clear();
        if (e.kind == EXPORT_STEMS) t.add("STEM ").num(e.stem).ch('/').num(e.stems).add(GLYPH_DOT);
        t.add(e.kind == EXPORT_MIDI ? "WRITING" : "RENDERING").add(GLYPH_DOT).num(e.percent).add("%");
        cv.text(F::kDisplay700_22, 32, 335, t.c_str(), kInk);
        cv.text(F::kMono400_16, 32, 372, "No sound while it works. STOP gives up.", kDim);
        return;
    }
    cv.text(F::kMono600_18, 32, 300, ui.exportKind() == EXPORT_MIDI ? GLYPH_OK " starts. What plays plays on." : GLYPH_OK " starts. No sound while it works, and " GLYPH_STOP " gives up.", kInk);
    if (ui.exportNote()[0]) cv.text(F::kMono400_16, 32, 340, ui.exportNote(), acc);
}

// A chord of `scale` on `degree`, as HARMONY names it: its numeral ("IIm7") and its name in the key ("Dm7"). STACK sets how many thirds.
static void chordLabels(const Project& pj, int scale, int degree, int stack, Str<12>& roman, Str<12>& name) {
    int iv[kMaxChordNotes];
    const int n = diatonicChord(scale, degree, kTriad + stack, iv), type = chordType(iv, n);
    romanName(roman, degree, type);
    chordName(name, degreeNote(pj.key, scale, degree), type);
}

// HARMONY (H04a, design 14.5): INFO's face one. The scale's seven chords in a row, the one sounding lit and the one dealt for the next bar line
// outlined; under them the Ground's progression, a box per slot: the slot cursor outlined, a BORROW slot tinted, the slot sounding filled.
static void drawHarmony(Canvas& cv, const Ui& ui, uint32_t acc) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1;
    const Project& pj = ui.project();
    const Progression& pg = ui.pattern().prog;
    const Transport& tp = ui.transport();
    const bool live = tp.playing;
    const int len = clampi(pg.length, 1, cap::kChordSlots), cur = ui.harmonySlot();
    Text t;
    t.add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name);
    t.add(GLYPH_DOT).num(len).add(len == 1 ? " CHORD" : " CHORDS");
    if (pg.advance == ADV_WORLD) t.add(GLYPH_DOT "A WORLD MOVES THEM");
    else t.add(GLYPH_DOT "EVERY ").num(pg.rate).add(pg.rate == 1 ? " BAR" : " BARS");
    cv.text(F::kDisplay600_16, 32, 102, "CHORDS", kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, t.c_str(), kInk);
    // the scale's seven chords
    const int tw = 120, tg = 8, ty = 136, th = 92;
    for (int d = 0; d < kDegrees; ++d) {
        Str<12> roman, name;
        chordLabels(pj, pj.scale, d, pg.stack, roman, name);
        const int x = 32 + d * (tw + tg);
        const bool lit = live && !(tp.chordFlags & kChordBorrow) && tp.chordDegree == d;
        const bool next = live && !(tp.queuedFlags & kChordBorrow) && tp.queuedDegree == d && tp.queuedSlot != tp.chordSlot;
        cv.fill(x, ty, tw, th, lit ? acc : 0x1b1713, 255, 6);
        if (next) cv.stroke(x, ty, tw, th, 2, acc, false, 255, 6);
        cv.text(F::kDisplay700_22, x + tw / 2, ty + 18, roman.c_str(), lit ? kDark : kInk, Align::Center);
        cv.text(F::kMono400_16, x + tw / 2, ty + 56, name.c_str(), lit ? kDark : kDim, Align::Center);
    }
    // the progression's slots
    const int sw = 104, sg = 8, sy = 276, sh = 76;
    cv.text(F::kDisplay600_16, 32, sy - 26, "PROGRESSION", kDim, Align::Left, kLs04);
    for (int i = 0; i < len; ++i) {
        const ChordSlot& sl = pg.slots[i];
        const bool borrow = sl.flags & kSlotBorrow, on = live && tp.chordSlot == i;
        Str<12> roman, name;
        chordLabels(pj, borrow ? parallelScale(pj.scale) : pj.scale, sl.degree, pg.stack, roman, name);
        const int x = 32 + i * (sw + sg);
        cv.fill(x, sy, sw, sh, on ? acc : borrow ? 0x2a1f10 : 0x1b1713, 255, 6);
        if (i == cur) cv.stroke(x, sy, sw, sh, 2, on ? kInk : acc, false, 255, 6);
        cv.text(F::kDisplay700_22, x + sw / 2, sy + 12, roman.c_str(), on ? kDark : borrow ? kAmber : kInk, Align::Center);
        cv.text(F::kMono400_16, x + sw / 2, sy + 46, borrow ? "BORROW" : name.c_str(), on ? kDark : kDim, Align::Center);
    }
    t.clear();
    t.add(GLYPH_SHIFT " + ").add(app::keymap::capOf(Key::Left)).ch(' ').add(app::keymap::capOf(Key::Right)).add(" picks a slot" GLYPH_DOT);
    t.add(app::keymap::capOf(Key::Up)).ch(' ').add(app::keymap::capOf(Key::Down)).add(" its chord" GLYPH_DOT).add(app::keymap::capOf(Key::Ok)).add(" borrows");
    cv.text(F::kMono400_16, 32, 380, t.c_str(), kDim);
}

// INFO (design 13): face one is HARMONY; face two, SETUP, one list. Row 0 is the project's (clock, TEMP; the key and scale are HARMONY's), rows
// 1-10 the lanes' MIDI; UP and DOWN pick the row, the knobs are its.
static void drawInfo(Canvas& cv, const Ui& ui, const UiFrameState&, uint32_t acc) {
    if (ui.face() == 0) { drawHarmony(cv, ui, acc); return; }
    const Project& pj = ui.project();
    const bool sel = ui.infoRow() == 0;
    if (sel) cv.fill(0, 93, 5, 66, acc);
    cv.text(F::kDisplay600_16, 32, 102, "PROJECT", sel ? acc : kDim, Align::Left, kLs04);
    cv.text(F::kMono400_16, 224, 101, "CLOCK" GLYPH_DOT "TEMP RELEASE AND LAND", kInk);
    Text t;
    t.add("KEY ").add(kNoteNames[pj.key]).ch(' ').add(kScales[pj.scale].name).add(GLYPH_DOT "SET ON HARMONY, ").add(app::keymap::capOf(Key::Left));
    cv.text(F::kMono400_16, 224, 131, t.c_str(), kDim);
    drawMidi(cv, ui, acc);
}

// MEMORY (design 13): one list, NEW (a song dealt from a Starter), the factory's projects, the card's slots, then EXPORT.
// MEMORY (PROJECT): a shelf of tapes. The one under the cursor is out of the shelf, big: its label carries what it is (NEW, a factory
// song, a card slot), its name and its line; its reels turn while it is the loaded one and the transport runs. Under it the shelf: one spine
// per place (NEW, the factory's, the card's slots), a used slot in its own colour, an empty one an outline, the cursor's pulled up.
static uint32_t tapeColour(int i, const char* name) {
    if (i == kNewSlot) return 0xddb24a;   // a Starter's gold, as its card
    if (i < 0) return kPartHex[((i + kFactoryProjects) * 3 + 1) % kSounds];
    uint32_t h = 2166136261u;
    for (const char* p = name; p && *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
    return kPartHex[h % kSounds];
}
static void drawReel(Canvas& cv, int cx, int cy, int r, int turn) {
    art::disc(cv, cx, cy, r, 0x5a4232);                      // the tape wound on it
    art::disc(cv, cx, cy, r * 11 / 20, kCardStock);          // the hub
    art::disc(cv, cx, cy, r / 4, kCardInk);
    static constexpr int8_t kDx[4] = {0, 6, 0, -6}, kDy[4] = {-6, 0, 6, 0};   // count-ok: a quarter turn a mark
    const int k = turn < 0 ? 0 : turn & 3;
    cv.fill(cx + kDx[k] * r / 18 - 2, cy + kDy[k] * r / 18 - 2, 4, 4, kCardInk);
}
static void drawTape(Canvas& cv, int x, int y, int w, int h, uint32_t col, const char* kind, const char* name, const char* line, uint32_t lineC,
                     bool empty, int turn) {
    cv.fill(x + 5, y + 6, w, h, 0x000000, 110, 12);                       // its shadow
    cv.fill(x, y, w, h, empty ? 0x221c17 : kCardInk, 255, 12);             // the shell
    cv.stroke(x, y, w, h, 2, 0x0b0907, false, 255, 12);
    for (int k = 0; k < 4; ++k) cv.fill(x + (k & 1 ? w - 14 : 8) , y + (k & 2 ? h - 14 : 8), 6, 6, 0x4a3d30, 255, 3);   // count-ok: four screws
    const int lx = x + 18, lw = w - 36, ly = y + 16, lh = h - 84;
    if (empty) {
        cv.stroke(lx, ly, lw, lh, 2, kOffText, true, 255, 4);
        cv.text(F::kDisplay600_16, lx + lw / 2, ly + lh / 2 - 10, name, kOffText, Align::Center, kLs06);
    } else {
        cv.fill(lx, ly, lw, lh, kCardStock, 255, 4);                        // the label
        cv.fill(lx, ly, lw, 26, col, 255, 4);                               // its band
        cv.fill(lx, ly + 22, lw, 4, col);
        cv.text(F::kDisplay600_16, lx + 12, ly + 4, kind, kCardInk, Align::Left, kLs06);
        cv.text(F::kDisplay700_22, lx + lw / 2, ly + 34, name, kCardInk, Align::Center, kLs02);
        if (line && *line) wrapText(cv, F::kMono400_16, lx + 14, ly + 64, lw - 28, 18, 2, line, lineC, Align::Center);
    }
    const int wy = y + h - 58, ww = w / 2, wx = x + (w - ww) / 2;          // the window and its reels
    cv.fill(wx, wy, ww, 44, 0x0b0907, 255, 20);
    if (!empty) cv.fill(wx + 40, wy + 30, ww - 80, 6, 0x3a2a1e);           // the tape between them
    drawReel(cv, wx + 30, wy + 22, 18, turn);
    drawReel(cv, wx + ww - 30, wy + 22, 18, turn < 0 ? turn : turn + 1);
}
static void drawProject(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.projSub() == 2) { drawExport(cv, ui, acc); return; }
    cv.text(F::kDisplay600_16, 32, 102, "PROJECTS", kDim, Align::Left, kLs04);
    const Run runs[] = {{&F::kMono400_16, "ROW picks a project" GLYPH_DOT, kInk, 0}, {&F::kMono600_18, GLYPH_OK, kInk, 0}, {&F::kMono400_16, " loads" GLYPH_DOT, kInk, 0},
                         {&F::kMono600_18, GLYPH_SHIFT " + " GLYPH_OK, kInk, 0}, {&F::kMono400_16, " saves" GLYPH_DOT, kInk, 0},
                         {&F::kMono600_18, GLYPH_RING, kInk, 0}, {&F::kMono400_16, " deletes", kInk, 0}};
    drawRuns(cv, 224, 101, 704, 22, runs, int(sizeof(runs) / sizeof(runs[0])));
    // what a place is: its kind, its name, its line, its colour, and whether it holds anything
    struct Place { Str<16> kind; Str<24> name; Text line; uint32_t col, lineC = kCardLine; bool has = true; };
    auto placeOf = [&](int i, Place& p) {
        if (i == kNewSlot) {   // the Starter it deals next, and that card's plain line
            const CardDef& c = Panel::starterCard(ui.starter());
            p.kind.add("NEW" GLYPH_DOT "STARTER");
            p.name.upper(c.name);
            p.line.add(c.plain);
        } else if (i < 0) {
            p.kind.add("FACTORY ").ch('F').num(i + kFactoryProjects + 1);
            p.name.add(factoryProjectName(i + kFactoryProjects));
            p.line.add("factory");
        } else {
            SlotInfo si;
            p.has = ui.slotInfo(i, si);
            p.kind.add("SLOT ").num(i + 1);
            if (p.has) {
                p.name.add(si.name);
                p.line.num(si.usedPatterns).add(si.usedPatterns == 1 ? " pattern" : " patterns").add(GLYPH_DOT).num(si.bpm).add(" BPM");
            } else {
                p.name.add("EMPTY");
            }
            if (ui.deleteAsked() == i) { p.line.clear(); p.line.add(GLYPH_RING " again deletes this project"); p.lineC = kWarn; }
        }
        p.col = tapeColour(i, p.name.c_str());
    };
    const int sel = ui.slot();
    Place cur;
    placeOf(sel, cur);
    const bool loaded = ui.rowLoaded(sel);
    constexpr int kTapeW = 460, kTapeH = 212, kTapeX = (kWidth - kTapeW) / 2, kTapeY = 132;
    drawTape(cv, kTapeX, kTapeY, kTapeW, kTapeH, cur.col, cur.kind.c_str(), cur.name.c_str(), cur.line.c_str(), cur.lineC, !cur.has,
             loaded && f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep / 2 : -1);
    if (loaded) {
        const int tw = Canvas::measure(F::kDisplay600_16, "LOADED", kLs06) + 20;
        cv.fill(kTapeX + kTapeW - tw + 10, kTapeY - 10, tw, 26, kGood, 255, 3);
        cv.text(F::kDisplay600_16, kTapeX + kTapeW - tw / 2 + 10, kTapeY - 8, "LOADED", kDark, Align::Center, kLs06);
    }
    // the shelf
    const int total = -kNewSlot + kCardSlots;
    constexpr int kShelfX = 40, kShelfW = kWidth - 2 * kShelfX, kSpineY = 366, kSpineH = 56, kGroupGap = 24;
    const int pitch = (kShelfW - 2 * kGroupGap) / total, sw = pitch - 4;
    cv.fill(kShelfX - 8, kSpineY + kSpineH, kShelfW + 16, 4, 0x3a2a1e);   // the shelf's board
    for (int j = 0; j < total; ++j) {
        const int i = j + kNewSlot;
        const int x = kShelfX + j * pitch + (i >= -kFactoryProjects ? kGroupGap : 0) + (i >= 0 ? kGroupGap : 0);
        const bool on = i == sel;
        const int y = on ? kSpineY - 16 : kSpineY;
        bool has = true;
        uint32_t c;
        if (i >= 0) {
            SlotInfo si;
            has = ui.slotInfo(i, si);
            c = tapeColour(i, has ? si.name : nullptr);
        } else {
            c = tapeColour(i, nullptr);
        }
        if (has) {
            cv.fill(x, y, sw, kSpineH, c, on ? 255 : 190, 2);
            cv.fill(x + 3, y + 8, sw - 6, 12, kCardStock, on ? 255 : 170, 1);   // the spine's label
        } else {
            cv.stroke(x, y, sw, kSpineH, 1, kOffText, true, 200, 2);
        }
        if (on) cv.stroke(x - 3, y - 3, sw + 6, kSpineH + 6, 2, kInk, false, 255, 4);
        if (ui.loadedSlot() == i) cv.fill(x + sw / 2 - 3, kSpineY + kSpineH + 8, 6, 6, kGood, 255, 3);
        // the shelf's three parts, each named over its first spine; the one the row is in is lit
        const char* part = i == kNewSlot ? "NEW" : i == -kFactoryProjects ? "FACTORY" : i == 0 ? "YOURS" : nullptr;
        const bool here = i == kNewSlot ? sel == kNewSlot : i < 0 ? sel < 0 && sel != kNewSlot : sel >= 0;
        if (part) cv.text(F::kDisplay600_16, x, kSpineY - 40, part, here ? kInk : kDim, Align::Left, kLs04);
    }
}

// ------------------------------------------------------------------------------------------------------------------------------------

// ------------------------------------------------------------------------------------------------------------------------------------
// FX (design 12.2): DESK draws the two send slots' graphs, every lane's two sends (a thrown lane full) and PUNCH; SLOTS is the row list beside
// the graph of the row picked. One small graph per effect of what its knobs do (the delay's taps, the reverb's decay, the compressor's curve, the
// amp's tone, PUNCH's swing off the centre).

// One effect's graph in the box. `title` (the desk, the setup row): a heading over one line of numbers; otherwise two lines of numbers.
static void drawFxGraph(Canvas& cv, const Project& pj, int view, int part, int gx, int gy, int gw, int gh, uint32_t acc, const char* title) {
    const int16_t* v = fxValues(pj.fx, view, part);
    auto real = [&](int i) { return fxReal(fxDef(view, i), v[i]); };
    cv.fill(gx, gy, gw, gh, 0x18140f, 255, 6);
    cv.stroke(gx, gy, gw, gh, 1, kLine, false, 255, 6);
    Text a, b;
    int16_t ys[kWidth + 1];
    switch (view) {
        case FX_DELAY: {
            const double ms = delayMs(v[0], v[1], pj.bpm), fb = real(2) / 100.0;
            const int base = gy + gh - 28, hmax = gh - 90, sp = (gw - 104) / 8;   // count-ok: eight echoes after the dry tap
            cv.fill(gx + 20, base, gw - 40, 1, kLine);
            for (int k = 0; k <= 8; ++k) {   // count-ok: the same eight
                const double lvl = k == 0 ? 1.0 : powf(fb, k) * 0.9;
                const int hh = jr(hmax * lvl), x = gx + 52 + k * sp;
                if (hh < 2) break;
                const bool right = (k & 1) != 0 && real(4) > 20;   // the spread moves every other tap to the other side
                cv.fill(x - 8, base - hh, 16, hh, k == 0 ? kInk : acc, k == 0 ? 255 : (right ? 150 : 230), 3);
            }
            a.add("TIME ").fixed(ms, 0).add(" ms");
            if (v[0] > 0) a.add("  (").add(fxDef(FX_DELAY, 0).list[clampi(v[0], 0, kDelayModes - 1)]).add(" at ").num(pj.bpm).add(" BPM)");
            b.add("FEEDBACK ").num(jr(real(2))).add("%  TONE ");
            formatFx(b, fxDef(FX_DELAY, 3), v[3]);
            break;
        }
        case FX_REVERB: {
            const double dec = real(1), pd = real(3);
            const double win = dec * 1.25 + pd / 1000.0;
            const int top = gy + 76, bot = gy + gh - 28;
            cv.fill(gx + 20, bot, gw - 40, 1, kLine);
            const int px = gx + 40, pw = gw - 80;
            for (int i = 0; i < pw; ++i) {
                const double t = win * i / pw - pd / 1000.0;
                double db = t <= 0 ? 0.0 : -60.0 * t / dec;   // linear in dB: a reverb's decay
                if (db < -60) db = -60;
                ys[i] = (int16_t)jr(top + (bot - top) * (-db / 60.0));
            }
            cv.curve(px, ys, pw, 4, acc, bot, acc, 0x30);
            const int n = 5 + jr(real(0) / 25);   // the size: the early reflections
            for (int k = 0; k < n; ++k) {
                const int x = px + jr(pw * (pd / 1000.0 + 0.012 + 0.018 * k * (0.4 + real(0) / 100.0)) / win), hh = jr((bot - top) * 0.6 * powf(0.78, k));
                cv.fill(x, bot - hh, 3, hh, kInk, 150);
            }
            a.add("DECAY ").fixed(dec, dec < 10 ? 1 : 0).add(" s  PRE-DELAY ").num(jr(pd)).add(" ms");
            b.add("SIZE ").num(jr(real(0))).add("%  DAMP ");
            formatFx(b, fxDef(FX_REVERB, 2), v[2]);
            break;
        }
        case FX_CHORUS: {
            const double rate = real(0), depth = real(1) / 100.0;
            const int mid = gy + gh / 2 + 18, amp = jr((gh / 2 - 62) * depth);
            cv.fill(gx + 20, mid, gw - 40, 1, kLine);
            const int pw = gw - 40;
            for (int i = 0; i < pw; ++i) ys[i] = (int16_t)jr(mid - amp * sinf(6.283185307 * rate * 4.0 * i / pw));
            cv.curve(gx + 20, ys, pw, 4, acc);
            a.add("RATE ");
            formatFx(a, fxDef(FX_CHORUS, 0), v[0]);
            a.add("  DEPTH ").num(jr(real(1))).add("%  DELAY ").fixed(real(2), 0).add(" ms");
            b.add("FEEDBACK ").num(jr(real(3))).add("%  WIDTH ").num(jr(real(4))).add("%");
            break;
        }
        case FX_COMP: {
            const int sz = gh - 20 < 270 ? gh - 20 : 270, sx = gx + (gw - sz) / 2, sy = gy + 12;
            const double thr = real(1), ratio = compRatio(v[2]), mk = real(5);
            for (int g = 0; g <= 5; ++g) {   // a grid every 12 dB
                cv.fill(sx + g * sz / 5, sy, 1, sz, kLine);
                cv.fill(sx, sy + g * sz / 5, sz, 1, kLine);
            }
            // input -60..0 dB across, output -60..+12 dB up (the diagonal is no compression)
            auto yOf = [&](double db) { return jr(sy + sz - (db + 60.0) / 72.0 * sz); };
            for (int i = 0; i < sz; ++i) {
                const double in = -60.0 + 60.0 * i / (sz - 1);
                const double out = (in < thr ? in : thr + (in - thr) / ratio) + mk;
                const int y = yOf(out);
                ys[i] = (int16_t)(y < sy - 4 ? sy - 4 : y > sy + sz + 4 ? sy + sz + 4 : y);
            }
            for (int i = 0; i < sz; i += 6) cv.fill(sx + i, yOf(-60.0 + 60.0 * i / (sz - 1)), 3, 2, kDim, 120);
            cv.curve(sx, ys, sz, 4, v[0] ? acc : kDim);
            cv.fill(sx + jr((thr + 60.0) / 60.0 * sz), sy, 1, sz, kWarn, 160);
            a.add("THRESH ");
            formatFx(a, fxDef(FX_COMP, 1), v[1]);
            a.add("  RATIO ").add(fxDef(FX_COMP, 2).list[clampi(v[2], 0, 8)]);
            b.add(v[0] ? "ON" : "OFF").add("  MAKEUP ");
            formatFx(b, fxDef(FX_COMP, 5), v[5]);
            break;
        }
        case FX_AMP: {
            const int mid = gy + gh / 2 + 10, pw = gw - 40, model = v[0], cab = v[6];
            const double perDb = (gh / 2 - 26) / 17.0;   // the graph box: +-17 dB around its middle line
            cv.fill(gx + 20, mid, pw, 1, kLine);
            const double gB = real(2), gM = real(3), gT = real(4), pres = real(5) / 100.0 * 6.0;
            const double cabLp = cab == 0 ? 0.0 : cab == 1 ? 6500.0 : cab == 2 ? 5500.0 : 4500.0;
            for (int i = 0; i < pw; ++i) {
                const double f = 40.0 * powf(16000.0 / 40.0, (double)i / (pw - 1));
                const double lo = 1.0 / (1.0 + powf(f / 140.0, 2.0)), hi = 1.0 - 1.0 / (1.0 + powf(f / 2800.0, 2.0));
                const double md = expf(-powf(logf(f / 800.0) / logf(2.0), 2.0) / 2.0);
                double db = gB * lo + gM * md + (gT + pres * 0.5) * hi;
                if (cabLp > 0) db -= 10.0 * log10f(1.0 + powf(f / cabLp, 4.0)) + 10.0 * log10f(1.0 + powf(80.0 / f, 4.0));
                db = db < -17 ? -17 : db > 17 ? 17 : db;
                ys[i] = (int16_t)jr(mid - db * perDb);
            }
            cv.curve(gx + 20, ys, pw, 4, model ? kPartHex[part] : kDim);
            a.add("MODEL ").add(fxDef(FX_AMP, 0).list[clampi(model, 0, 4)]).add("  DRIVE ").num(jr(real(1))).add("%  CAB ").add(fxDef(FX_AMP, 6).list[clampi(cab, 0, 3)]);
            b.add(model ? "an insert on the lane, before the sends" : "OFF: the lane is not changed");
            break;
        }
        case FX_PUNCH: {   // the knob's swing off the centre: left and right are the two ways, the middle does nothing
            const bool wide = gw >= 300, rep = v[kPunchModel] == 1;   // (the desk's box is narrow: no side words)
            const int mid = gx + gw / 2, y = gy + gh - (wide ? 54 : 26), half = gw / 2 - 20, amt = punchAmount(v[kPunchAmount]);
            cv.fill(gx + 20, y, gw - 40, 14, kStepOff, 255, 4);
            cv.fill(mid - 1, y - 8, 2, 30, kInk);
            const int w = jr(half * (amt < 0 ? -amt : amt) / 1000.0);
            if (w > 1) cv.fill(amt < 0 ? mid - w : mid, y, w, 14, acc, 255, 4);
            if (wide) {
                cv.text(F::kMono400_16, gx + 20, y + 22, rep ? "TRIPLETS" : "LOW-PASS", kDim);
                cv.text(F::kMono400_16, gx + gw - 20, y + 22, rep ? "LOOPS 1/4 .. 1/32" : "HIGH-PASS", kDim, Align::Right);
            }
            a.add(fxDef(FX_PUNCH, 0).list[rep ? 1 : 0]);
            if (wide) a.add(amt == 0 ? "  OFF AT THE CENTRE" : amt < 0 ? "  LEFT" : "  RIGHT");
            b.add("PUNCH ").num(jr(real(kPunchAmount))).add("%  RESO ").num(jr(real(kPunchReso))).add("%  on the whole mix, before COMP");
            break;
        }
        default: break;
    }
    if (title) {
        cv.text(F::kDisplay600_16, gx + 20, gy + 12, title, acc, Align::Left, kLs04, gw - 40);
        if (!a.empty()) cv.text(F::kMono400_16, gx + 20, gy + 38, a.c_str(), kInk, Align::Left, 0, gw - 40);
        return;
    }
    if (!a.empty()) cv.text(F::kMono400_16, gx + 20, gy + 14, a.c_str(), kInk, Align::Left, 0, gw - 40);
    if (!b.empty()) cv.text(F::kMono400_16, gx + 20, gy + 40, b.c_str(), kDim, Align::Left, 0, gw - 40);
}

// "A · DELAY · TAPE": a slot, its effect and the effect's model
static void slotTitle(Text& t, const Project& pj, int s, bool named = true) {
    const int e = clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1);
    if (named) t.ch(s ? 'B' : 'A').add(" " GLYPH_DOT " ");
    t.add(fxViewName(e));
    if (e != SLOT_CHORUS) t.add(" " GLYPH_DOT " ").add(fxDef(e, kFxModel).list[clampi(fxValues(pj.fx, e, 0)[kFxModel], 0, fxDef(e, kFxModel).nList - 1)]);
}

static void drawFxDesk(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const int gy = 148, gh = 176, gw = 442;   // the two slots side by side, the lanes and PUNCH under them
    for (int s = 0; s < cap::kSendSlots; ++s) {
        Text t;
        slotTitle(t, pj, s);
        drawFxGraph(cv, pj, clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), 0, 32 + s * (gw + 12), gy, gw, gh, s ? kInk : acc, t.c_str());
    }
    // every lane's two sends (its COLOUR), the lane on screen lit; a thrown lane's bar is full and outlined
    const int ly = gy + gh + 12, lh = 438 - ly, cw = 716 / kLanes;
    for (int p = 0; p < kLanes; ++p) {
        const int x = 32 + p * cw;
        if (p == ui.part()) cv.fill(x + 2, ly, cw - 4, lh, kPartHex[p], 28, 5);
        Str<4> no;
        no.num(p + 1);
        cv.text(F::kDisplay600_16, x + cw / 2, ly + 6, no.c_str(), kPartHex[p], Align::Center);
        for (int s = 0; s < cap::kSendSlots; ++s) {
            const bool th = (ui.thrown(s) >> p) & 1u;
            const int val = th ? 127 : app::sendOf(pj, p, s), bx = x + cw / 2 - 15 + s * 18, bh = lh - 36, by = ly + 30;
            cv.fill(bx, by, 12, bh, kStepOff, 255, 3);
            if (val) cv.fill(bx, by + bh - jr(bh * val / 127.0), 12, jr(bh * val / 127.0), s ? kInk : acc, th ? 255 : 200, 3);
            if (th) cv.stroke(bx - 2, by - 2, 16, bh + 4, 2, kWarn, false, 255, 4);
        }
    }
    drawFxGraph(cv, pj, FX_PUNCH, 0, 760, ly, 168, lh, acc, "PUNCH");
}

static void drawFxSlots(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const int row = ui.fxRow(), part = ui.part(), rh = 48, gy = 148;
    for (int r = 0; r < FxMode::ROWS; ++r) {
        const int y = gy + r * rh;
        const bool sel = r == row;
        if (sel) cv.fill(32, y, 272, rh - 4, acc, 255, 5);
        else cv.stroke(32, y, 272, rh - 4, 1, kTabLine, false, 255, 5);
        Text t;
        switch (r) {
            case FxMode::ROW_SETUP: t.add("A ").add(fxViewName(clampi(pj.fx.slots[0], 0, SLOT_EFFECTS - 1))).add("  B ").add(fxViewName(clampi(pj.fx.slots[1], 0, SLOT_EFFECTS - 1))); break;
            case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B: slotTitle(t, pj, r == FxMode::ROW_SEND_B, false); break;   // (the row says which slot)
            case FxMode::ROW_INSERT: t.add("LANE ").num(part + 1).ch(' ').add(fxDef(FX_AMP, 0).list[clampi(pj.fx.amp[part][0], 0, fxDef(FX_AMP, 0).nList - 1)]); break;
            case FxMode::ROW_MIX: t.add("PUNCH ").add(fxDef(FX_PUNCH, 0).list[clampi(pj.fx.punch[kPunchModel], 0, 1)]).add(", DUCK"); break;
            default: t.add(pj.fx.comp[0] ? "ON " : "OFF ").add(fxDef(FX_COMP, 2).list[clampi(pj.fx.comp[2], 0, 8)]); break;
        }
        cv.text(F::kDisplay600_16, 46, y + 5, FxMode::rowName(r), sel ? kDark : kInk, Align::Left, kLs04);
        cv.text(F::kMono400_16, 46, y + 25, t.c_str(), sel ? kDark : kDim, Align::Left, 0, 248);
    }
    const int gx = 316, gw = 612, gh = 290;
    switch (row) {
        case FxMode::ROW_SETUP:   // what each slot holds, one above the other
            for (int s = 0; s < cap::kSendSlots; ++s) {
                Text t;
                slotTitle(t, pj, s);
                drawFxGraph(cv, pj, clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), 0, gx, gy + s * (gh / 2 + 2), gw, gh / 2 - 2, s ? kInk : acc, t.c_str());
            }
            break;
        case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B:
            drawFxGraph(cv, pj, clampi(pj.fx.slots[row == FxMode::ROW_SEND_B], 0, SLOT_EFFECTS - 1), 0, gx, gy, gw, gh, acc, nullptr);
            break;
        case FxMode::ROW_INSERT: drawFxGraph(cv, pj, FX_AMP, part, gx, gy, gw, gh, acc, nullptr); break;
        case FxMode::ROW_MIX: drawFxGraph(cv, pj, FX_PUNCH, 0, gx, gy, gw, gh, acc, nullptr); break;
        default: drawFxGraph(cv, pj, FX_COMP, 0, gx, gy, gw, gh, acc, nullptr); break;
    }
}

static void drawFx(Canvas& cv, const Ui& ui, const UiFrameState&, uint32_t acc) {
    static const char* const kFaces[] = {"DESK", "SLOTS"};
    const int face = ui.face();
    if (ui.lockOpen()) {   // a step's lock: every knob locks that may (X10b), held for the step
        drawTabs(cv, 944, 97, kFaces, 2, face, kLock);   // count-ok: the two faces
        Str<64> h;
        h.add("STEP ").num(ui.lockIdx() + 1).add(" LOCK" GLYPH_DOT "LANE ").num(ui.part() + 1);
        cv.text(F::kDisplay700_22, 32, 99, h.c_str(), kLock, Align::Left, 35);
    } else {
        drawTabs(cv, 944, 97, kFaces, 2, face, acc);   // count-ok: the two faces
        Str<24> h;
        h.add("LANE ").num(ui.part() + 1);
        cv.text(F::kDisplay700_22, 32, 99, h.c_str(), kPartHex[ui.part()], Align::Left, 35);
    }
    if (face == FxMode::DESK) drawFxDesk(cv, ui, acc);
    else drawFxSlots(cv, ui, acc);
}

// ------------------------------------------------------------------------------------------------------------------------------------
// REC: the input's level with the threshold on it, and the take as it grows

static void drawRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    static const char* const kState[4] = {"READY", "WAITING FOR SOUND", "RECORDING", "TAKE DONE"};
    cv.text(F::kDisplay700_22, 32, 99, kState[r.state > 3 ? 0 : r.state], r.state == REC_TAKING ? kWarn : acc, Align::Left, 35);
    {
        Text t;
        if (r.state == REC_TAKING || r.state == REC_DONE) t.fixed((double)r.frames / r.rate, 2).add(" s");
        cv.text(F::kMono600_18, kWidth - 32, 99, t.c_str(), kInk, Align::Right);
    }
    // the meter: -60 dB to 0 across the screen
    const int mx = 32, mw = kWidth - 64, my = 142;
    auto toX = [&](float db) { return mx + jr((db + 60.0f) / 60.0f * mw); };
    const float level = ui.recLevel(), db = level > 0.001f ? 20.0f * log10f(level) : -60.0f;
    cv.fill(mx, my, mw, 18, kStepOff, 255, 3);
    const int fw = toX(db) - mx;
    if (fw > 0) cv.fill(mx, my, fw, 18, db > -3.0f ? kWarn : kGood, 255, 3);
    if (s.autoCapture || s.stop) {
        const int tx = toX((float)s.thresholdDb);
        cv.fill(tx - 1, my - 6, 3, 30, kWhite);
    }
    // the take
    const int T = 180, H = 250, mid = T + H / 2;
    cv.fill(mx, mid, mw, 1, kLine);
    if ((r.state == REC_TAKING || r.state == REC_DONE) && r.data && r.frames > 1) {
        static int16_t lo[kWidth], hi[kWidth];
        static uint8_t pick[kWidth];
        const uint32_t span = r.frames > r.rate * 4 ? r.frames : r.rate * 4;   // four seconds, then the whole take
        for (int x = 0; x < mw; ++x) {
            const uint32_t a = (uint32_t)((uint64_t)x * span / mw), b = (uint32_t)((uint64_t)(x + 1) * span / mw);
            int mn = 0, mxv = 0;
            const uint32_t stride = (b - a) / 12 > 1 ? (b - a) / 12 : 1;
            for (uint32_t i = a; i < b && i < r.frames; i += stride) { const int v = r.data[i]; if (v < mn) mn = v; if (v > mxv) mxv = v; }
            lo[x] = (int16_t)(mid - mxv * (H / 2) / 32768);
            const int h = (mxv - mn) * (H / 2) / 32768;
            hi[x] = (int16_t)(lo[x] + (h > 1 ? h : 1));
            pick[x] = 0;
        }
        cv.columns(mx, lo, hi, pick, mw, acc, 0x3a3129);
    }
    if (r.state == REC_DONE) footer(cv, r.clipped ? "CLIPPED: LOWER THE GAIN AND GO AGAIN" : GLYPH_OK " KEEPS IT ON THIS LANE, " GLYPH_RING " DROPS IT, " GLYPH_REC " GOES AGAIN");
    else if (r.state == REC_IDLE) footer(cv, s.autoCapture ? GLYPH_REC " ARMS: IT STARTS WHEN THE SOUND PASSES THE LINE" : GLYPH_REC " STARTS");
}

// ------------------------------------------------------------------------------------------------------------------------------------
// SAVE PRESET: the name with its cursor, and what will be written

// SAVE PRESET: the sleeve it is about to press (its role's colour and picture; the print follows the name as it is typed, so each name its
// own sleeve, as BROWSE will show it) and its label: what it saves as, the name in type, the role, voices, lane and effects.
static void drawSave(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    (void)f;
    const Project& pj = ui.project();
    const int part = ui.part();
    cv.text(F::kDisplay700_22, 32, 99, "SAVE PRESET", acc, Align::Left, 35);
    const char* name = ui.saveName();
    Sleeve s;
    s.role = ui.saveCategory();
    s.col = roleColour(s.role);
    uint32_t h = 2166136261u;
    for (int i = 0; i < 20 && name[i]; ++i) h = (h ^ (uint8_t)name[i]) * 16777619u;   // count-ok: the name's twenty places
    s.seed = (uint16_t)(h ^ (h >> 16));
    constexpr int kSw = 220, kSx = 44, kSy = 146;
    drawDisc(cv, kSx + kSw + 4, kSy + kSw / 2, 100, s.col, -1);
    drawSleeve(cv, kSx, kSy, kSw, s, 255);
    // the label
    const int lx = 404, ly = 146, lw = 524, lh = 214;
    cv.fill(lx + 4, ly + 5, lw, lh, 0x000000, 110, 4);
    cv.fill(lx, ly, lw, lh, kCardInk, 255, 4);
    cv.fill(lx + 3, ly + 3, lw - 6, lh - 6, kCardStock, 255, 2);
    cv.fill(lx + 6, ly + 6, lw - 12, 30, s.col, 255, 1);
    Text a, b, c;
    const int id = ui.saveTargetId();
    if (ui.saveReplaces()) a.add("REPLACES ").add(presetName(ui.saveSource())).add(" ID ").num(ui.saveSource());
    else if (id >= 0) a.add("NEW PRESET" GLYPH_DOT "ID ").num(id);
    else a.add("NO ROOM FOR A NEW PRESET");
    cv.text(F::kDisplay600_16, lx + 18, ly + 12, a.c_str(), kCardInk, Align::Left, kLs06);
    // the name: twenty places in type, the cursor's a block
    const int cw = Canvas::measure(F::kMono600_18, "M", 0) + 6, nx = lx + (lw - 20 * cw) / 2, ny = ly + 62;
    for (int i = 0; i < 20; ++i) {   // count-ok: the name's twenty places
        const int x = nx + i * cw;
        const bool cur = i == ui.saveCursor();
        if (cur) cv.fill(x - 2, ny - 6, cw, 36, acc, 255, 3);
        else cv.fill(x + 2, ny + 27, cw - 8, 2, kCardShade);
        char ch[2] = {name[i] ? name[i] : ' ', 0};
        if (ch[0] != ' ') cv.text(F::kMono600_18, x + 1, ny, ch, cur ? kDark : kCardInk, Align::Left, 0);
    }
    cv.fill(lx + lw / 2 - 30, ly + 116, 60, 2, kCardLine);
    b.add("ROLE ").add(roleDesc((uint8_t)ui.saveCategory()).name).add("   VOICES ").num(pj.sounds[part].voices).add("   LANE ").num(part + 1);
    c.add("EFFECTS");
    bool any = false;
    static const char* const kSendName[3] = {"DELAY", "REVERB", "CHORUS"};
    for (int e = 0; e < 3; ++e)
        if (app::sendOf(pj, part, e) > 0) { c.ch(' ').add(kSendName[e]); any = true; }
    if (pj.fx.amp[part][0] != 0) { c.add(" AMP"); any = true; }
    if (!any) c.add(" NONE");
    cv.text(F::kMono400_16, lx + lw / 2, ly + 134, b.c_str(), kCardLine, Align::Center, 0, lw - 40);
    cv.text(F::kMono400_16, lx + lw / 2, ly + 160, c.c_str(), kCardLine, Align::Center, 0, lw - 40);
    cv.text(F::kMono400_16, 56, 404, "CURSOR AND CHARACTER EDIT THE NAME (KEYS AROUND " GLYPH_OK " TOO)   " GLYPH_OK " SAVES   L CANCELS", kDim, Align::Left, 0, 848);
}

// WORLD (U04): the scene is drawn full-bleed by views::kWorld under the frame (drawScreen); over it, the key strip, as on HOME.
static void drawWorld(Canvas&, const Ui&, const UiFrameState&, uint32_t) {}   // the scene is the view's; the lane pill is the frame's

// LISTEN (U05): one column per listen point, centred under its DEPTH capsule and over its FROM capsule. Each column is a bipolar track: DEPTH's reach drawn dim
// from the middle, what the point gets now drawn solid over it (live while the lane plays), the point's name over it, its source and mode under.
static void drawListen(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const ListenMode& lm = ui.listen();
    const Sound& s = ui.project().sounds[ui.part()];
    const int kColW = capX(1) - capX(0);   // a column is a knob column: it follows the capsules wherever they sit
    constexpr int kTrackW = 28, kTop = 136, kHalf = 118, kMid = kTop + kHalf;
    bool any = false;
    for (int i = 0; i < cap::kListenPoints; ++i) any = any || lm.point(i).name;
    if (!any) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "this sound has no listen points yet", kDim, Align::Center); return; }
    for (int i = 0; i < cap::kListenPoints; ++i) {
        const engines::ListenPoint& pt = lm.point(i);
        const int cx = capX(i) + kCapW / 2;   // under its DEPTH capsule and over its FROM capsule
        if (i) cv.fill(cx - kColW / 2, kMainTop + 8, 1, kMainH - 16, kLine);
        if (!pt.name) { cv.text(F::kDisplay700_22, cx, 100, "-", kDim, Align::Center); continue; }
        const Listen& l = s.listens[i];
        const bool on = l.source != LSRC_OFF && l.depth != 0;
        cv.text(F::kDisplay700_22, cx, 100, pt.name, on ? acc : kDim, Align::Center, kLs04);
        cv.fill(cx - kTrackW / 2, kTop, kTrackW, 2 * kHalf, kStepOff, 255, 3);
        cv.fill(cx - kTrackW / 2 - 6, kMid, kTrackW + 12, 1, kDim);
        const int reach = jr(l.depth / 1000.0 * kHalf);
        if (reach) cv.fill(cx - kTrackW / 2, reach > 0 ? kMid - reach : kMid, kTrackW, reach > 0 ? reach : -reach, acc, 70, 3);
        const int now = jr(f.listen[i] * kHalf);
        if (now) cv.fill(cx - kTrackW / 2 + 5, now > 0 ? kMid - now : kMid, kTrackW - 10, now > 0 ? now : -now, acc, 255, 2);
        Text from;
        lm.fromName(listenFrom(l), from);
        cv.text(F::kMono600_18, cx, kTop + 2 * kHalf + 12, from.c_str(), l.source != LSRC_OFF ? kInk : kDim, Align::Center, 0, kColW - 16);
        cv.text(F::kMono400_16, cx, kTop + 2 * kHalf + 36, ListenMode::modeName(audio::listenMode(l.mode, pt.modes)), kDim, Align::Center);
    }
}

// SOURCE (F03): the lane's source in words; on a phrase lane, the phrase as a pixel roll, its neighbours in the scroll dim above and below (what
// the next click either way brings), and the step playing lit. A melodic phrase's hits sit at their notes; a rhythm phrase's on one line, as tall
// as they are loud. A held note runs as long as its gate.
static void drawRoll(Canvas& cv, const Phrase& ph, int x, int y, int w, int h, uint32_t col, int playing, bool melodic) {
    const int n = ph.len ? ph.len : 1;
    const int cw = w / n;
    int lo = 127, hi = -128;
    for (int i = 0; i < n; ++i)
        if (stepOn(ph.steps[i])) { lo = ph.steps[i].note < lo ? ph.steps[i].note : lo; hi = ph.steps[i].note > hi ? ph.steps[i].note : hi; }
    if (!melodic || lo > hi) lo = hi = 0;
    const int rows = hi - lo + 1, rh = rows > 1 ? (h - 8) / rows : h;
    cv.fill(x, y, cw * n, h, kStepOff, 255, 3);
    for (int i = 0; i < n; ++i) {
        const StepCore& s = ph.steps[i];
        if (i && i % cap::kStepsPerBeat == 0) cv.fill(x + i * cw, y, 1, h, kLine);
        if (!stepOn(s)) continue;
        const int len = cw * s.gate / 32 > 3 ? cw * s.gate / 32 : 3;
        const uint32_t c = i == playing ? kInk : col;
        if (melodic && rows > 1) cv.fill(x + i * cw + 1, y + 4 + (hi - s.note) * rh, len - 1, rh > 4 ? rh - 2 : 2, c, 255, 2);
        else {   // a ratchet's hits side by side in its step
            const int th = (h - 8) * s.vel / 127, r = ratchet(s), bw = (cw - 2) / r;
            for (int k = 0; k < r; ++k) cv.fill(x + i * cw + 1 + k * bw, y + h - 4 - th, bw > 3 ? bw - 1 - (r > 1) : 2, th, c, 255, r > 1 ? 1 : 2);
        }
    }
    if (playing >= 0 && playing < n) cv.fill(x + playing * cw, y - 4, cw, 3, kInk);
}

// SOURCE on a step lane (EUCLID or STEPS): the lane's bar as a ring, step 1 at the top and clockwise, each hit a dot in the lane's colour
// (what the sequencer plays: a Euclid rhythm with its tapped steps flipped, doubled under FILL), rests dim, every beat's rest a little
// brighter, the step playing now ringed. The source's name sits in the middle; HITS, ROTATE and LENGTH turn the ring.
static void drawStepRing(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& g = ui.pattern();
    const int li = ui.sel();
    const LaneHead& ln = g.lanes[li];
    const int n = ln.len;
    constexpr int kCx = kWidth / 2, kCy = kMainTop + kMainH / 2, kR = 140;
    cv.text(F::kDisplay700_22, kCx, kCy - 14, SourceMode::sourceName(SourceMode::sourcePlace(ln)), acc, Align::Center, kLs04);
    if (n <= 0) return;
    const bool smp = samplerOf(ui.project(), li);
    const int playing = f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep % n : -1;
    int hits = 0;
    const int step = (int)(2 * 3.14159265f * kR / n);                       // px between neighbours on the ring
    const int dot = step * 7 / 10 < 22 ? (step * 7 / 10 > 6 ? step * 7 / 10 : 6) : 22;
    for (int i = 0; i < n; ++i) {
        const float a = 2 * 3.14159265f * i / n;
        const int x = kCx + (int)lroundf(kR * sinf(a)), y = kCy - (int)lroundf(kR * cosf(a));
        const bool on = stepView(g, li, i, f.tp.fill, smp).on;
        hits += on;
        const int d = on ? dot : dot / 2 > 4 ? dot / 2 : 4;
        const uint32_t c = on ? kPartHex[li] : i % cap::kStepsPerBeat == 0 ? kOffText : kTabLine;
        cv.fill(x - d / 2, y - d / 2, d, d, c, 255, d / 2);
        if (i == playing) cv.stroke(x - dot / 2 - 5, y - dot / 2 - 5, dot + 10, dot + 10, 2, kInk, false, 255, dot / 2 + 5);
    }
    Str<16> line;
    line.num(hits).add(" IN ").num(n);
    cv.text(F::kMono400_16, kCx, kCy + 14, line.c_str(), kDim, Align::Center);
}

static void drawSource(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const LaneHead& ln = ui.pattern().lanes[ui.sel()];
    const int place = SourceMode::sourcePlace(ln);
    if (ln.source == SRC_EUCLID || ln.source == SRC_STEPS) { drawStepRing(cv, ui, f, acc); return; }
    if (ln.source != SRC_PHRASE) {
        cv.text(F::kDisplay700_22, kWidth / 2, kMainTop + kMainH / 2 - 12, SourceMode::sourceName(place), acc, Align::Center, kLs04);
        return;
    }
    const Phrase* ph = phraseAt(pj, ln.phrase);
    if (!ph) { cv.text(F::kMono400_16, kWidth / 2, kMainTop + kMainH / 2, "no phrase: turn PHRASE", kDim, Align::Center); return; }
    const bool melodic = isPhraseKind(ph->kind) && kRoles[ph->kind].group != RoleGroup::Floor && kRoles[ph->kind].group != RoleGroup::Motion;
    constexpr int kX = 48, kW = kWidth - 2 * kX, kSideH = 52, kMainRollH = 150;
    // the step of the phrase playing now (the sequencer's rule, F02): lane step i plays ROTATE + i, HALF every other, DOUBLE two at once
    int playing = -1;
    if (f.tp.playing && f.tp.shownStep >= 0 && ln.len) {
        const int i = f.tp.shownStep % ln.len;
        const int k = ln.rate == PR_HALF ? i / 2 : ln.rate == PR_DOUBLE ? 2 * i : i;
        playing = (ln.rotate + k) % ph->len;
    }
    const SourceMode& sm = ui.source();
    const PhraseBank& bank = ui.phrases();
    const int prev = sm.bankNeighbour(-1, ph->kind), next = sm.bankNeighbour(+1, ph->kind);
    if (prev >= 0) {
        drawRoll(cv, bank.at(prev), kX, kMainTop + 22, kW, kSideH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + 6, bank.at(prev).name, kDim, Align::Left);
    }
    drawRoll(cv, *ph, kX, kMainTop + 108, kW, kMainRollH, acc, playing, melodic);
    cv.text(F::kDisplay700_22, kX, kMainTop + 78, ph->name, acc, Align::Left, kLs04);
    if (next >= 0) {
        drawRoll(cv, bank.at(next), kX, kMainTop + kMainH - kSideH - 8, kW, kSideH, kDim, -1, melodic);
        cv.text(F::kMono400_16, kX, kMainTop + kMainH - kSideH - 26, bank.at(next).name, kDim, Align::Left);
    }
}

static void drawStepMode(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.tracker()) drawTracker(cv, ui, f, acc); else drawStep(cv, ui, f, acc);
}

// SHIFT held alone (C2, control clarity; Jordan's pick 2026-12-21: the screen names the keys, no sticker, L10): the panel's two key blocks as they sit,
// each key with what is printed on it, what it is now (its page, or app/KeyMap.h nameOf) and, in amber, what SHIFT + it does on this page (KeyMap.h's SHIFT
// rows). The order inside a block is the board's (docs/UI_CONCEPT.md section 1: a trio, a 3x3, a trio, then the block's odd key, at the outer corner).
static void drawShiftMap(Canvas& cv, const Ui& ui, uint32_t acc) {
    using namespace app::keymap;
    static constexpr Key kLeft[] = {Key::Stop, Key::Play, Key::Rec, Key::Add, Key::Up, Key::Clear, Key::Left, Key::Ok, Key::Right,
                                    Key::Copy, Key::Down, Key::Paste, Key::Mute, Key::Fill, Key::StepK, Key::Spare};
    static constexpr Key kRight[] = {Key::File, Key::PartK, Key::Mixer, Key::Osc1, Key::Osc2, Key::Sub, Key::Flt1, Key::Flt2, Key::Grit,
                                     Key::Amp, Key::ModK, Key::Glob, Key::Lane, Key::Info, Key::SongK, Key::Shift};
    static_assert(sizeof(kLeft) == sizeof(kRight), "two blocks of the same shape");
    constexpr int kCols = 3, kCellW = 124, kCellH = 56, kPitchX = 132, kPitchY = 62, kTop = 64;
    const Place pl = ui.place();
    const Where here = pl == Place::Home ? Where::Home : pl == Place::Step ? Where::Step : pl == Place::Info && ui.face() == 0 ? Where::Harmony : Where::Any;
    cv.fill(0, kTop - 4, kWidth, kPillY - kTop, kScreenBg, 235);
    const Key* const blocks[] = {kLeft, kRight};
    const int x0s[] = {48, kWidth - 48 - (kCols - 1) * kPitchX - kCellW};
    const int perBlock = int(sizeof(kLeft) / sizeof(kLeft[0]));
    constexpr int kBlocks = int(sizeof(blocks) / sizeof(blocks[0]));
    for (int b = 0; b < kBlocks; ++b)
        for (int i = 0; i < perBlock; ++i) {
            const Key k = blocks[b][i];
            const int col = i < perBlock - 1 ? i % kCols : b == 0 ? 0 : kCols - 1, row = i / kCols;   // the odd key: the outer corner
            const int x = x0s[b] + col * kPitchX, y = kTop + row * kPitchY;
            const ViewRow* v = viewOfKey(k);
            const bool here_ = (v && v->place == pl) || k == Key::Shift;
            capsule(cv, x, y, kCellW, kCellH, here_ ? acc : 0);
            cv.text(F::kDisplay600_16, x + kCellW / 2, y + 2, capOf(k), kCapMute, Align::Center, kLs02, kCellW - 8);
            const char* name = v ? v->name : nameOf(k);
            const bool built = v ? v->built : true;
            cv.text(F::kDisplay600_16, x + kCellW / 2, y + 19, name ? name : "", built ? kCapInk : kDim, Align::Center, kLs02, kCellW - 8);
            if (const Gesture* g = shiftRow(k, here)) cv.text(F::kDisplay600_16, x + kCellW / 2, y + 36, g->brief, kAmber, Align::Center, kLs02, kCellW - 8);
        }
}

// ---- cards, drawn as cards (Jordan 2026-12-21: "why aren't they cards?"): cream stock with an inked border, a band in the slot's colour
// (WHEN / WHAT / WHERE; a Starter is gold), the suit's pip in the band's corner (a Dare a burst, a Move an arrow, a Starter a sun), the
// name in ink, and LIFE (bars before it lifts itself) as pips along the foot. The table's cards are big and also carry the card's line.
static uint32_t slotColour(CardSlot s) {
    switch (s) {
        case CardSlot::When: return 0x5f86bf;
        case CardSlot::What: return 0xd9773f;
        case CardSlot::Where: return 0x8db45a;
        default: return 0xddb24a;   // a Starter
    }
}
// The suit's pip, in art pixels (3 px), centred on (x, y): a Dare an exclamation, a Move an arrow to the right, a Starter a sun.
static void suitPip(Canvas& cv, int x, int y, CardSuit s, uint32_t c) {
    constexpr int P = 3;
    if (s == CardSuit::Dare) {
        cv.fill(x - P, y - 4 * P, 2 * P, 5 * P, c);
        cv.fill(x - P, y + 2 * P, 2 * P, 2 * P, c);
    } else if (s == CardSuit::Move) {
        cv.fill(x - 4 * P, y - P / 2 - P / 2, 6 * P, 2 * P, c);
        for (int k = 0; k < 4; ++k) cv.fill(x + P - k * P, y - k * P - P, P, (2 * k + 2) * P - P + P, c);   // count-ok: the arrow head's four steps
    } else {
        cv.fill(x - 2 * P, y - 2 * P, 4 * P, 4 * P, c, 255, 3);
        cv.fill(x - P / 2, y - 4 * P, P, P, c); cv.fill(x - P / 2, y + 3 * P, P, P, c);
        cv.fill(x - 4 * P, y - P / 2, P, P, c); cv.fill(x + 3 * P, y - P / 2, P, P, c);
    }
}
// The card's sigil: a 7 x 5 pattern mirrored left to right, from its id (each card its own picture), in pixels of `px`, centred on x.
static void sigil(Canvas& cv, int x, int y, int px, uint16_t id, uint32_t c, uint32_t frame) {
    uint32_t h = 2166136261u ^ id;
    for (int k = 0; k < 4; ++k) h = (h ^ (h >> 13)) * 16777619u;   // count-ok: hash mixing rounds
    const int w = 7 * px, x0 = x - w / 2;
    cv.fill(x0 - px, y - px, w + 2 * px, 5 * px + 2 * px, frame, 255, 2);
    int bit = 0;
    for (int r = 0; r < 5; ++r)   // count-ok: the sigil's five rows
        for (int col = 0; col < 4; ++col, ++bit)   // count-ok: half of the seven columns, mirrored
            if ((h >> bit) & 1 || (col == 3 && r == 2)) {   // the middle always has a heart
                cv.fill(x0 + col * px, y + r * px, px, px, c);
                if (col < 3) cv.fill(x0 + (6 - col) * px, y + r * px, px, px, c);
            }
}
// Words of `s` laid into lines no wider than w, at most `maxLines` (the last one cut with an ellipsis if the words run on). Returns lines drawn.
static int wrapText(Canvas& cv, const Font& f, int x, int y, int w, int lineH, int maxLines, const char* s, uint32_t c, Align a) {
    int lines = 0;
    while (s && *s && lines < maxLines) {
        while (*s == ' ') ++s;
        Str<64> line, tryLine;
        const char* p = s;
        const char* cut = s;
        while (*p) {
            const char* e = p;
            while (*e && *e != ' ') ++e;
            tryLine = line;
            if (!tryLine.empty()) tryLine.ch(' ');
            for (const char* q = p; q < e; ++q) tryLine.ch(*q);
            if (!line.empty() && Canvas::measure(f, tryLine.c_str()) > w) break;
            line = tryLine;
            cut = e;
            p = *e ? e + 1 : e;
        }
        if (line.empty()) break;
        const bool last = lines == maxLines - 1 && *cut;
        const int ax = a == Align::Center ? x + w / 2 : x;
        cv.text(f, ax, y + lines * lineH, last ? s : line.c_str(), c, a, 0, last ? w : 0);
        ++lines;
        s = cut;
    }
    return lines;
}
// One card at (x, y), w x h. `big`: the table's size, with the card's line. `lit`: on the table (from the hand: raised and ringed).
static void drawCard(Canvas& cv, int x, int y, int w, int h, const CardDef& d, bool big, bool lit, uint32_t acc) {
    const uint32_t band = slotColour(d.slot);
    const int bandH = big ? 30 : 22;
    cv.fill(x + 3, y + 4, w, h, 0x000000, 90, 4);                       // its shadow on the table
    cv.fill(x, y, w, h, kCardInk, 255, 4);                              // the inked edge
    cv.fill(x + 3, y + 3, w - 6, h - 6, kCardStock, 255, 2);            // the stock
    cv.fill(x + 3, y + h - 9, w - 6, 6, kCardShade);                    // a worn foot
    cv.fill(x + 6, y + 6, w - 12, bandH, band, 255, 1);                 // the slot's band
    suitPip(cv, x + 6 + 14, y + 6 + bandH / 2, d.suit, kCardStock);
    const char* slot = d.slot == CardSlot::When ? "WHEN" : d.slot == CardSlot::What ? "WHAT" : d.slot == CardSlot::Where ? "WHERE" : "START";
    if (big) cv.text(F::kDisplay600_16, x + w - 12, y + 6 + (bandH - 18) / 2, slot, kCardStock, Align::Right, kLs06);
    if (big) sigil(cv, x + w / 2, y + 6 + bandH + 12, 5, d.id, band, kCardShade);
    const int ty = y + 6 + bandH + (big ? 50 : 6);
    const int nl = wrapText(cv, big ? F::kDisplay700_22 : F::kDisplay600_16, x + 8, ty, w - 16, big ? 24 : 18, big ? 2 : 3, d.name, kCardInk, Align::Center);
    if (big && d.line) {
        cv.fill(x + w / 2 - 20, ty + nl * 24 + 6, 40, 2, kCardLine);                         // a rule under the name
        wrapText(cv, F::kMono400_16, x + 12, ty + nl * 24 + 16, w - 24, 18, 2, d.line, kCardLine, Align::Center);
    }
    const int lives = d.life > 8 ? 8 : d.life;                                                // LIFE as pips on the foot (none: it stays)
    for (int k = 0; k < lives; ++k) cv.fill(x + w / 2 - lives * 5 + k * 10 + 2, y + h - 17, 6, 6, kCardInk, 255, 1);
    if (lit) cv.stroke(x - 4, y - 4, w + 8, h + 8, 3, acc, false, 255, 7);
}
// An empty place: a dashed outline (and its slot's name, on the table).
static void cardPlace(Canvas& cv, int x, int y, int w, int h, const char* name, uint32_t c) {
    cv.stroke(x, y, w, h, 2, c, true, 150, 4);
    if (name) cv.text(F::kDisplay600_16, x + w / 2, y + h / 2 - 9, name, c, Align::Center, kLs06);
}

// HAND held (design L15, section 11 rule 5: a hold is a peek): the table's three cards big on top, the hand fanned below, one card per lane
// key (its number under it); a card on the table is raised and ringed in the hand (its key lifts it).
static void drawHand(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const CardTable& table = ui.transport().cards;
    constexpr int kTop = 92, kBigW = 216, kBigH = 196, kBigGap = 24;
    constexpr int kHandTop = 304, kCardW = 84, kCardH = 116, kPitch = 92;
    static constexpr const char* kSlotName[] = {"WHEN", "WHAT", "WHERE"};
    static_assert(sizeof(kSlotName) / sizeof(kSlotName[0]) == kTableSlots, "a name per table slot");
    cv.fill(0, kTop - 6, kWidth, kPillY - kTop, kScreenBg, 235);
    const int sx0 = (kWidth - kTableSlots * kBigW - (kTableSlots - 1) * kBigGap) / 2;
    for (int s = 0; s < kTableSlots; ++s) {
        const CardDef* d = cardById(table.idAt((CardSlot)s));
        const int x = sx0 + s * (kBigW + kBigGap);
        if (d) drawCard(cv, x, kTop, kBigW, kBigH, *d, true, false, acc);
        else cardPlace(cv, x, kTop, kBigW, kBigH, kSlotName[s], kDim);
    }
    const int hx0 = (kWidth - (cap::kHandSlots - 1) * kPitch - kCardW) / 2;
    for (int i = 0; i < cap::kHandSlots; ++i) {
        const uint16_t id = pj.hand[i];
        const CardDef* d = cardById(id);
        const int centre2 = 2 * i - (cap::kHandSlots - 1);                    // the fan: cards drop toward the ends
        const int x = hx0 + i * kPitch, y = kHandTop + centre2 * centre2 / 8;
        const bool down = d && d->slot != CardSlot::None && table.idAt(d->slot) == id;
        if (d) drawCard(cv, x, down ? y - 12 : y, kCardW, kCardH, *d, false, down, acc);
        else cardPlace(cv, x, y, kCardW, kCardH, nullptr, kOffText);
        Str<4> no;
        no.num(i + 1);
        cv.text(F::kMono600_18, x + kCardW / 2, kPillY - 22, no.c_str(), d ? kCapInk : kDim, Align::Center);
    }
}

void drawScreen(Canvas& cv, const Ui& ui) {
    UiFrameState f;   // what the interrupt moves, copied once: every part of this frame agrees
    ui.frame(f);
    const uint32_t acc = accent(ui);
    if (ui.mode() == Mode::World) {   // a C4 view (views/View.h): its copy, then its backdrop and scene full-bleed
        alignas(8) uint8_t st[cap::kViewStateBytes];
        const views::ViewDesc& v = views::kWorld;
        v.frame(ui, st);
        const Backdrop* bd = v.backdrop(st);
        if (bd) cv.begin(*bd);
        else cv.begin(kScreenBg);
        v.draw(cv, st, views::Rect{0, 0, kWidth, kHeight});   // edge to edge: the frame's capsules float over it
    } else {
        cv.begin(kScreenBg);
    }
    cv.pushClip(0, kMainTop, kWidth, kMainH);
    kModeViews[(int)ui.mode()].draw(cv, ui, f, acc);
    cv.popClip();
    if (f.hand) drawHand(cv, ui, acc);
    else if (f.shiftMap) drawShiftMap(cv, ui, acc);
    drawFrame(cv, ui, f, acc);
    // the toast: centred, 100 px above the bottom
    if (const char* msg = ui.toast()) {
        Str<96> m;
        m.add(msg);
        upper(m);
        const int w = Canvas::measure(F::kDisplay600_16, m.c_str(), kLs10), bw = w + 32;
        int bx = 480 - bw / 2 > 4 ? 480 - bw / 2 : 4;
        // 100 px above the bottom, except where that sits on what is being worked on: STEP and the sound pages put it under the top bar (their data starts lower
        // or is a picture), PLAY on the half of the grid the selected lane is not in
        const Mode md = ui.mode();
        const bool mixTop = md == Mode::Mixer && bw <= 520;   // MIXER: top left, clear of its view tabs (its text runs to the bottom)
        const bool lowRow = ui.tracker() && ui.trackerRow() % kTrackerRows >= 8;   // the tracker: as PLAY, on the half the cursor is not in
        const int ty = ((md == Mode::Step && !ui.tracker()) || lowRow || md == Mode::Sound || md == Mode::World || mixTop || (md == Mode::Play && ui.sel() >= 5)) ? 96 : 403;
        if (mixTop) bx = 16;
        cv.fill(bx, ty, bw < kWidth - 8 ? bw : kWidth - 8, 37, acc, 255, 4);
        cv.text(F::kDisplay600_16, bx + 16, ty + 8, m.c_str(), kDark, Align::Left, kLs10, kWidth - 8 - 32);
    }
}

}  // namespace gfx
