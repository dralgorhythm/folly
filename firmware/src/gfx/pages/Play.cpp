#include "app/FxParams.h"
#include "app/KeyMap.h"
#include "app/Slides.h"
#include "app/StepNote.h"
#include "app/Thin.h"
#include "gfx/pages/Page.h"
#include "worlds/Registry.h"

namespace gfx::page {

// PLAY: the ten lanes
constexpr int kRowsH = kPillY - 4 - kMainTop;   // HOME's rows end above the lane pill
constexpr float kRowH = kRowsH / float(kLanes);

constexpr int kTrackX = 232, kTrackW = 714;     // a row's steps
constexpr int kMarkX = 92, kNameX = 108;        // before them the middle of a lane's M, S or A, and its sound's name

// HOME stands on our own shore at night (gfx/Screen.cpp): an empty cell is a shade lighter than any of it, a beat's first lighter still
constexpr uint32_t kCell = 0x20234a, kCellB4 = 0x2e3264;
constexpr uint32_t kHush = 0x545070;   // a hit nobody hears

// A sounding hit pales, and keeps its lane's colour
static uint32_t pale(uint32_t c, int glow) { return mix(kWhite, c, glow * 3 / 5); }

// The step whose hit still lights the lane's lamp (-1: none): where the lane was when it last played, so a step that chance or its condition kept
// silent stays dark
static int struckStep(const Ui& ui, const UiFrameState& f, int li, const LaneHead& ln, float at) {
    if (at < 0.0f || !f.glow[li] || !ln.len) return -1;
    constexpr float kEarly = 0.15f;   // of a step: the picture's clock is a block or two behind the sound's
    const uint8_t rate = ownRate(ln);
    const float stepMs = 60000.0f / (float)(cap::kStepsPerBeat * (f.tp.bpm ? f.tp.bpm : 120)) * (rate == PR_HALF ? 2.0f : rate == PR_DOUBLE ? 0.5f : 1.0f);
    const float struck = at - (float)(f.nowMs - ui.transport().hitAtMs[li]) / stepMs + kEarly;
    return struck < -(float)ln.len ? -1 : (int)(struck < 0.0f ? struck + (float)ln.len : struck) % ln.len;
}

constexpr float kMainUsual = 100.0f;   // MAIN as a new song has it: the picture at its usual height
// COLOUR's LEVEL as a share of its fader, -60 dB (off) to +6
static float levelShare(const Sound& s) { return clampi(s.colour[engines::colour::LEVEL] + 600, 0, 660) * (1.0f / 660.0f); }

// Where the steps of a lane stand on its row: SWING makes every other one late, so the whole grid swings as the ear has it
struct Grid {
    int n;
    float pitch, late;
    uint32_t first;   // the pass's first step, counted from PLAY: with an odd length the late ones change places
    __attribute__((noinline)) int at(int i) const { return i >= n ? kTrackX + kTrackW + 3 : kTrackX + jr((float)i * pitch + (((first + (uint32_t)i) & 1u) ? late : 0.0f)); }
};

// How a lane's hits look on its row: as tall as its LEVEL and MAIN, and standing for its sound from the lows at the foot to the highs at the top, so the part
// the lane's FILTER and everything's take away (a low pass the top, a high pass the foot) stays only as a shadow. HOME's knobs, seen on every lane at once.
struct Block {
    int high;            // the tallest a hit is, of kBlockH
    int top, foot;       // the shares FILTER takes, 0..kWhole
    int ring;            // RESO: how bright the edge is that FILTER cuts, 0..255 (nothing cut: nothing rings)
    bool hushed;         // a lane nobody hears
    static constexpr int kBlockH = 20, kWhole = 1000;
    Block(const Sound& s, uint8_t main, int all, int allRing, bool mute) : hushed(mute) {   // `all`, `allRing`: the FILTER everything goes through and its RESO in thousandths, as a lane's own are told
        constexpr int kLeast = 3;
        const int f = s.colour[engines::colour::FILTER];
        high = clampi(kLeast + jr((kBlockH - kLeast) * levelShare(s) * (float)main / kMainUsual), kLeast, kBlockH);
        top = clampi((f < 0 ? -f : 0) + (all < 0 ? -all : 0), 0, kWhole);
        foot = clampi((f > 0 ? f : 0) + (all > 0 ? all : 0), 0, kWhole - top);
        const int own = f ? s.colour[engines::colour::RESO] : 0, whole = all ? allRing : 0;
        ring = clampi(own > whole ? own : whole, 0, kWhole) * 255 / kWhole;
    }
    // a hit of `h` high standing on `y1`
    void draw(Canvas& cv, int x, int y1, int w, int h, uint32_t c, uint32_t shadow, int alpha) const {
        const int t = h * top / kWhole, b = h * foot / kWhole;
        if (t || b) cv.fill(x, y1 - h, w, h, shadow, alpha, 2);
        const int left = h - t - b;
        const int stands = left > 2 ? left : 2, y = y1 - h + t;
        cv.fill(x, y, w, stands, c, alpha, 2);
        if (!ring) return;
        constexpr int kEdge = 2;
        const uint32_t lit = mix(kWhite, c, hushed ? 50 : 150);   // (never the white of a hand's step at the foot)
        if (t) cv.fill(x, y, w, kEdge, lit, ring * alpha / 255, 2);
        if (b) cv.fill(x, y + stands - kEdge, w, kEdge, lit, ring * alpha / 255, 2);
    }
};

// REVERB on the lane picked: what a hit leaves in the room, along the row's foot from where the hit ends and falling away over DECAY. DELAY's echoes stand on it
struct Tail {
    int parts = 0, wide = 0;   // its height at the hit, in kRow parts of a row, so each click shows; px
    uint32_t colour = 0;
    static constexpr int kRow = 256, kFalls = 8, kLine = 3;   // count-ok: the steps it falls in; a hand's white line, which stays whole
    Tail() = default;
    Tail(const Project& pj, int li, uint32_t c) : colour(c) {
        constexpr int kSends = 1000, kHigh = 8, kLeast = 16, kMost = 136, kLong = 4000;   // count-ok: thousandths; px; ms of DECAY that make it as long as it gets
        if (pj.fx.slots[1] == SLOT_REVERB) parts = pj.sounds[li].colour[engines::colour::REVERB] * kHigh * kRow / kSends;
        wide = kLeast + clampi(jr(fxReal(fxDef(FX_REVERB, 1), pj.fx.reverb[1]) * 1000.0), 0, kLong) * (kMost - kLeast) / kLong;
    }
    int high(int past) const { return past < 0 || past >= wide ? 0 : parts * (kFalls - past * kFalls / wide) / kFalls; }
    void draw(Canvas& cv, int x, int end, int foot) const {   // from `x`, as far as the next hit at `end`, whose own takes over
        for (int k = 0; k < kFalls && parts > 0; ++k) {
            const int from = x + k * wide / kFalls, to = x + (k + 1) * wide / kFalls, w = (to < end ? to : end) - from, p = high(from - x), h = p / kRow;
            if (w <= 0) return;
            if (h) cv.fill(from, foot - kLine - h, w, h, colour);
            cv.fill(from, foot - kLine - h - 1, w, 1, colour, p % kRow);   // (the row it grows into)
        }
    }
};

// DELAY on the lane picked: what comes back of each hit, as far after it as the delay has it, and as much of it as the lane sends
struct Echoes {
    float apart = 0.0f;   // px
    int sent = 0, wide = 0, high = 0;
    uint32_t colour = 0;
    static constexpr int kSends = 1000, kWidest = 8, kSeen = 3, kRow = 256;   // count-ok: thousandths; a mark's pixels; how many are seen; a row in parts, so each click shows
    Echoes() = default;
    Echoes(const Project& pj, const Ground& g, int li, const Grid& grid, const Block& look, uint32_t c) : high(look.high), colour(c) {
        if (pj.fx.slots[0] == SLOT_DELAY) sent = pj.sounds[li].colour[engines::colour::DELAY];
        apart = (float)delayMs(pj.fx.delay[0], pj.fx.delay[1], bpmOf(pj, g)) / stepMs(pj, g, li) * grid.pitch;
        wide = clampi(jr(grid.pitch) - 3, 2, kWidest);
    }
    // of a hit at `x`, `w` wide, on the line `foot`: over the white one a hand's step stands on, which stays whole
    void draw(Canvas& cv, int x, int w, int foot, const Tail& tail) const {
        for (int k = 1; k <= kSeen && sent > 0; ++k) {
            const int at = x + jr(apart * (float)k), parts = high * sent * kRow / (kSends * k), h = parts / kRow;
            if (!parts || at + wide > kTrackX + kTrackW) return;
            const int on = foot - Tail::kLine - tail.high(at - x - w) / Tail::kRow;
            if (h) cv.fill(at, on - h, wide, h, colour);
            cv.fill(at, on - h - 1, wide, 1, colour, parts % kRow);   // (the row it grows into)
        }
    }
};

// The row of a lane that plays by itself: a thin track in its colour with what it just played on it, a mark a hit, as tall as it was loud. The
// playhead writes over the pass before, which stays dim ahead of it. Nothing played yet: the track says what will play it. Returns where the words
// start (the track's end when there are none).
static int drawTrack(Canvas& cv, const Ground& g, const Project& pj, int li, const LaneTrack& tr, int top, uint32_t c, uint32_t bg, int alpha, bool muted, Lift lift, const Grid& grid, const Block& look, int glow, const Tail& tail, const Echoes& echoes) {
    const LaneHead& ln = g.lanes[li];
    constexpr int kWide = 8;   // a mark
    const int mid = top + 18;
    cv.fill(kTrackX, mid - 1, kTrackW, 2, mix(c, bg, 90), alpha);
    const int lean = leanPx(pj, ln, li, kTrackW / (ln.len ? ln.len : 1));
    bool any = false;
    int newest = glow ? LaneTrack::kPlaces - 1 : -1;   // the hit that lights the lane's lamp
    while (newest >= 0 && (!tr.at[newest] || tr.at[newest] & LaneTrack::kBefore)) --newest;
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = tr.at[k];
        if (!v) continue;
        any = true;
        const int h = 3 + lift.of(k * ln.len / LaneTrack::kPlaces, v & 0x7f) * (look.high - 3) / 127, step = k * ln.len / LaneTrack::kPlaces, from = grid.at(step), at = from + (k * ln.len % LaneTrack::kPlaces) * (grid.at(step + 1) - from) / LaneTrack::kPlaces + lean, x = at < kTrackX ? kTrackX : at;   // count-ok: a hit is never nothing
        const uint32_t hc = v & LaneTrack::kBefore ? mix(c, bg, 110) : k == newest ? pale(c, glow) : c;
        tail.draw(cv, x + kWide, kTrackX + kTrackW, top + 28);   // (the hits after it lie over it)
        look.draw(cv, x, mid + h / 2, kWide, h, hc, mix(hc, bg, 90), k == newest ? 255 : alpha);
        echoes.draw(cv, x, kWide, top + 28, tail);
    }
    const bool loop = loopRuns(pj, ln, li);
    if (!loop && playsOwnSteps(ln)) for (int i = ln.len / 2; i < ln.len; ++i) any = any || stepOn(stepAt(g, li, i));   // (steps of its own where the words would go)
    if (any) return kTrackX + kTrackW;
    Text t;
    if (loop) {
        t.add("LOOP IN SYNC");
    } else if (heardFrom(ln) == SRC_WORLD) {
        const worlds::WorldDesc* w = ln.world < cap::kWorldSlots ? worlds::find(g.worlds[ln.world].type) : nullptr;
        t.add(w ? w->name : "NO WORLD YET");
        if (w && ln.channel < w->channels && w->channelName[ln.channel]) t.add(GLYPH_DOT).add(w->channelName[ln.channel]);
    } else if (heardFrom(ln) == SRC_FOLLOW) {
        t.add("FOLLOWS LANE ").num(ln.follow + 1);
    } else {
        const Phrase* p = phraseAt(pj, ln.phrase);
        t.add(p ? p->name : "NO PHRASE YET");
    }
    upper(t);
    const int w = Canvas::measure(F::kDisplay600_16, t.c_str(), kLs04);
    const int x = kTrackX + kTrackW - 28 - w;
    cv.fill(x - 8, mid - 2, w + 16, 4, bg);   // the track opens for the words
    cv.text(F::kDisplay600_16, x, mid - 11, t.c_str(), muted ? kDim : c, Align::Left, kLs04, 0, muted ? 255 : alpha);
    return x - 8;
}

// Energy, as a bed of embers over the rows: low and dark at BREAK, high and hot at PEAK, so FILL's climb and its drop are seen as they are
// heard, and with MAIN. A flare runs over them, once a bar, and they stand on the bar's sixteen steps as SWING has them.
static void drawEmbers(Canvas& cv, const UiFrameState& f, const Grid& grid, uint8_t main) {
    constexpr float kTail = 14.0f;
    constexpr int kEmbers = cap::kStepsPerBar * 4, kFloor = 84;   // count-ok: four embers a step
    static constexpr uint8_t kHigh[cap::kRanks] = {4, 9, 15, 23};
    // (between two levels while it climbs or sinks; frost whitens it)
    const float heat = f.moments.heat < 0.0f ? 0.0f : f.moments.heat > cap::kRanks - 1 ? (float)(cap::kRanks - 1) : f.moments.heat;
    const int e = (int)heat, up = (int)((heat - (float)e) * 255.0f), over = e + 1 < cap::kRanks ? e + 1 : e;
    const int tall = kHigh[e] * 255 + (kHigh[over] - kHigh[e]) * up;
    const uint32_t c = mix(kFrost, mix(kHeat[over], kHeat[e], up), (int)(f.moments.frost * (1.0f - f.moments.melt) * 150.0f));
    const bool runs = f.tp.playing && f.tp.shownStep >= 0;
    const float at = (float)(f.tp.shownStep % cap::kStepsPerBar * 4) + (float)f.tp.stepPart / 64.0f;   // count-ok: in embers
    const float draught = (float)main / (kMainUsual * 2550.0f);   // count-ok: 255 of the climb, ten of the bed
    const float glow = 0.25f + 0.75f * (float)main / kMainUsual;
    for (int k = 0; k < kEmbers; ++k) {
        float behind = at - (float)k;   // a wind over them, at the tempo: they flare as it comes and glow on behind it
        if (behind < -2.0f) behind += (float)kEmbers;
        const float lit = !runs ? 0.0f : behind < 0.0f ? 1.0f + behind * 0.5f : behind < kTail ? 1.0f - behind / kTail : 0.0f;
        const int h = 2 + (int)((float)(tall * (5 + (k * 7 + k / 3 * 5) % 6)) * draught * (1.0f + 0.6f * lit) + (float)(k * 5 % 16) * 0.0625f);   // an uneven bed, the same every time; no two grow a pixel at once
        const int x = grid.at(k / 4), wide = grid.at(k / 4 + 1) - x;
        cv.fill(x + (k & 3) * wide / 4, kFloor - h, wide / 4 - 3, h, c, clampi(jr((130.0f + 125.0f * lit) * glow), 0, 255), 2);   // count-ok: four a step
    }
}

// Who plays the picked lane, and the key that changes that or keeps what it played: one line left of the embers, over the first row.
// (The fork key is nowhere else on HOME, and a lane's source was the thing a newcomer could not find.)
static void drawWhoPlays(Canvas& cv, const Ground& g, const Project& pj, int li) {
    const LaneHead& ln = g.lanes[li];
    Text t;
    bool noWorld = false;   // the lane waits for a World its slot has not got: nothing to keep, and the key that chooses one
    if (loopRuns(pj, ln, li)) {
        t.add("A LOOP IN SYNC");
    } else {
        switch (heardFrom(ln)) {
            case SRC_WORLD: {
                const worlds::WorldDesc* w = ln.world < cap::kWorldSlots ? worlds::find(g.worlds[ln.world].type) : nullptr;
                t.add(w ? w->name : "NO WORLD YET");
                noWorld = !w;
                upper(t);
                break;
            }
            case SRC_FOLLOW: t.add("FOLLOWS LANE ").num(ln.follow + 1); break;
            case SRC_PHRASE: {
                const Phrase* ph = phraseAt(pj, ln.phrase);
                t.add(ph ? ph->name : "NO PHRASE YET");
                break;
            }
            case SRC_EUCLID: t.add("A RHYTHM"); break;
            default: t.add("YOUR STEPS"); break;
        }
        // the key after it, said as long as there is room for: a long name keeps its own letters first
        const int room = kTrackX - 22 - Canvas::measure(F::kDisplay600_16, t.c_str());
        const char* const keys[] = {playsByItself(ln) ? GLYPH_DOT GLYPH_KEEP " KEEPS IT" : GLYPH_DOT GLYPH_STEP " CHANGES", playsByItself(ln) ? GLYPH_DOT GLYPH_KEEP " KEEPS" : ""};
        Text choose;
        choose.add(GLYPH_DOT).add(keymap::capOf(Key::Osc1)).add(" CHOOSES ONE");
        if (noWorld) { if (Canvas::measure(F::kDisplay600_16, choose.c_str()) <= room) t.add(choose.c_str()); }
        else for (const char* const k : keys)
            if (Canvas::measure(F::kDisplay600_16, k) <= room) { t.add(k); break; }
    }
    cv.text(F::kDisplay600_16, 12, kMainTop - 21, t.c_str(), kRoVal);
}

// A name too long for its place loses its middle, as the lists cut it (SampleLib::nameOf): what tells two takes apart is at the end
static void drawName(Canvas& cv, int y, const char* name, uint32_t c, int alpha) {
    constexpr int kWide = kTrackX - 8 - kNameX;
    Text t;
    t.add(name);
    const int n = t.size();
    int head = 0;
    while (head < n && name[head] != '~') ++head;
    int tail = head < n ? n - head - 1 : n - n / 2;   // (letters after the mark)
    if (head == n) head = n / 2;
    while (Canvas::measure(F::kDisplay600_16, t.c_str()) > kWide && Canvas::measure(F::kMono400_16, t.c_str()) > kWide && head > 1 && tail > 1) {
        if (head > tail) --head; else --tail;
        t.clear();
        for (int k = 0; k < head; ++k) t.ch(name[k]);
        t.ch('~').add(name + n - tail);
    }
    fitText(cv, kNameX, y, kWide, t.c_str(), c, Align::Left, alpha);
}

void drawPlay(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Ground& pat = ui.pattern();
    const Project& pj = ui.project();
    const TransportView& tp = f.tp;
    const float swing = (float)swingOf(pj, pat) * 0.01f;
    const auto gridOf = [&](int n, uint32_t first) { const float pitch = (float)(kTrackW + 3) / (float)n; return Grid{n, pitch, swing * pitch, first}; };
    const int allFilter = pj.fx.punch[kPunchModel] ? 0 : punchAmount(pj.fx.punch[kPunchAmount]);   // (REPEAT and TAPE take nothing from the top or the foot)
    const int allReso = jr(fxReal(fxDef(FX_PUNCH, kPunchReso), pj.fx.punch[kPunchReso]) * 10.0);
    drawEmbers(cv, f, gridOf(cap::kStepsPerBar, 0), pj.master);
    drawWhoPlays(cv, pat, pj, ui.sel());
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& ln = pat.lanes[li];
        const bool mute = !ui.laneHeard(li);   // (or a solo leaves it out)
        const uint32_t lc = kPartHex[li];
        const bool sel = li == ui.sel();
        const int top = jr(kMainTop + kRowH * li), bot = jr(kMainTop + kRowH * (li + 1)) - 1;
        const int h = bot - top;
        const Block look(pj.sounds[li], pj.master, allFilter, allReso, mute);
        uint32_t rowBg = kScreenBg;
        if (sel) rowBg = mix(lc, kScreenBg, jr(10.0f + 105.0f * levelShare(pj.sounds[li])));   // (LEVEL lights the row)
        const int left = ui.flashLeftMs(li);
        if (left > 0) rowBg = mix(mix(lc, kScreenBg, 179), rowBg, left * 255 / 900);   // the lane UNDO just changed flashes
        if (sel || left > 0) cv.fill(0, top, kWidth, h, rowBg);
        if (sel) {
            const int cut = (look.top + look.foot) * h, rows = cut / Block::kWhole;   // FILTER takes that light from the top or the foot, as it does on the hits
            for (int soft = 0; soft < 2; ++soft)   // count-ok: whole rows, then the part of one
                cv.fill(0, look.top ? top + soft * rows : bot - rows - soft, kWidth, soft ? 1 : rows, mix(kScreenBg, rowBg, 200), soft ? cut % Block::kWhole / 4 : 255);
            cv.fill(0, top, 5, h, lc);
            cv.fill(5, top, kWidth - 5, 1, lc, 179);
            cv.fill(5, bot - 1, jr((float)(kWidth - 5) * levelShare(pj.sounds[li])), 1, lc, 179);
        }
        cv.fill(0, bot, kWidth, 1, kLine);
        const int ty = top + 6;   // (the words, the lamp and the steps on one centre line)
        // lane number, part badge, M / A, root note or sample
        Str<4> no;
        no.num(li + 1);
        if (sel) cv.text(F::kMono600_18, 32, ty, no.c_str(), kWhite, Align::Right);
        else cv.text(F::kMono400_16, 32, ty, no.c_str(), kDim, Align::Right, 0, 0, kOpacity75);
        // the lane's colour, a lamp: at rest a shade down, and lit when the lane sounds, whatever played it (a step, a key, a world, a phrase)
        const int glow = mute ? 0 : f.glow[li];
        cv.fill(40, top + 6, 36, 23, glow ? mix(kWhite, lc, glow * 3 / 4) : mix(lc, kScreenBg, 175), 255, 3);
        if (glow) cv.stroke(37, top + 3, 42, 29, 2, mix(lc, rowBg, glow), false, 255, 5);
        if (pj.sounds[li].out.plays == PLAYS_OUT) {   // its shutters are closed, as on LANES: the other machine has it
            constexpr int kLampX = 40, kLampW = 36, kLampH = 23, kLeaf = 15;
            for (const int x : {kLampX, kLampX + kLampW - kLeaf}) {
                cv.fill(x, top + 6, kLeaf, kLampH, kShutter);
                for (int y = top + 9; y < top + kLampH + 4; y += 5) cv.fill(x + 2, y, kLeaf - 4, 2, kSlat);
            }
        } else if (!samplerOf(pj, li) && ln.root < 128) {   // ROOT, a needle on the lamp: the note from left to right, longer the higher its octave
            constexpr int kNotes = 12, kNoteW = 3, kLowC = 43, kAcross = 30, kOctH = 2, kLampH = 23;
            const int tall = (ln.root / kNotes + 1) * kOctH;
            cv.fill(kLowC + ln.root % kNotes * kAcross / kNotes, top + 6 + kLampH - tall, kNoteW, tall, kDark, 200);
        }
        const bool flips = f.wait.mutes >> li & 1;
        if (flips || (f.wait.into | f.wait.outOf) >> li & 1) waitMark(cv, f.wait, kMarkX - 10, top + 5, 20, 25, 4);
        if (ui.soloed(li)) cv.text(F::kMono600_18, kMarkX, ty, "S", kGood, Align::Center);
        else if (mute || flips) {
            const bool card = !flips && ui.transport().cards.mutes(li) && !laneMuteSet(pj, ui.transport(), li);   // the M on a card: a card did it, and lifting it brings the lane back
            if (card) cv.fill(kMarkX - 10, top + 6, 20, 23, kCardStock, 255, 4);
            cv.text(F::kMono600_18, kMarkX, ty, "M", flips ? kAmber : card ? kCardInk : kWarn, Align::Center);
        }
        else if ((f.wait.into | f.wait.outOf) >> li & 1) cv.text(F::kMono600_18, kMarkX, ty, "W", kAmber, Align::Center);   // (into its World or out of it, on the bar line)
        else if (ln.arp.mode) cv.text(F::kMono600_18, kMarkX, ty, "A", acc, Align::Center);
        else if (const uint8_t rate = heardFrom(ln) == SRC_PHRASE ? phraseRate(ln) : ownRate(ln); rate != PR_NORMAL && !loopRuns(pj, ln, li))
            cv.text(F::kMono600_18, kMarkX, ty, rate == PR_HALF ? "/2" : "x2", acc, Align::Center);   // (its steps do not line up with the other lanes')
        Text nt;
        if (samplerOf(pj, li)) sampleName(nt, ui, li);
        else {   // the sound's name, as a sampler lane's; a sound with neither preset nor role is its engine and its root (ROOT turns it)
            const Sound& snd = pj.sounds[li];
            nt.add(soundName(snd.engine, snd.preset, snd.role));
            if (snd.engine != core::kNoUnit && !*presetName(snd.preset) && snd.role == (uint8_t)Role::None) { nt.ch(' '); noteName(nt, ln.root, pj); }
        }
        drawName(cv, ty, nt.c_str(), sel ? kWhite : kRoVal, sel ? 255 : kHomeName);
        // the steps
        const int n = ln.len;
        const float phAt = stepSounding(tp, ln);
        const int ph = (int)phAt, struck = mute ? -1 : struckStep(ui, f, li, ln, phAt);
        const int rowA = sel ? 255 : kOpacity62;   // unselected lanes: the whole step row at .62, but for the hit that sounds
        const bool smp = samplerOf(pj, li), loop = loopRuns(pj, ln, li), itself = loop || playsByItself(ln), heard = !loop && playsOwnSteps(ln);
        const Lift lift = liftOf(f.tp, ln);   // LILT: a hit is as tall as it sounds
        Grid grid = gridOf(n, lift.first);
        if (lift.rate != PR_NORMAL) grid.late = 0.0f;   // (its steps no longer fall on every other line)
        const int lean = leanPx(pj, ln, li, (int)grid.pitch);   // (its hits stand off their cells, which stay)
        const Tail tail = sel ? Tail(pj, li, mix(mute ? kHush : lc, rowBg, 90)) : Tail();
        const Echoes echoes = sel ? Echoes(pj, pat, li, grid, look, mix(mute ? kHush : lc, rowBg, 150)) : Echoes();
        const int words = !itself ? kTrackX + kTrackW : drawTrack(cv, pat, pj, li, f.track[li], top, mute ? kHush : lc, rowBg, rowA, ui.muted(li), lift, grid, look, mute ? 0 : f.glow[li], tail, echoes);
        const ThinCut cut = ln.rests ? thinCut(pat, li) : ThinCut();
        for (int k = 0; k < n; ++k) {
            const int i = lean > 0 ? n - 1 - k : k;   // (a late hit lies over the cell after it)
            const int x = grid.at(i), next = grid.at(i + 1) - 3, w = next - x > 2 ? next - x : 2;
            const int y = top + 8, sh = 20;
            const StepView sv = stepView(pat, li, i, tp.fill, smp);
            const bool b4 = i % 4 == 0, on = sv.on;
            const uint32_t idle = sel ? mix(kScreenBg, rowBg, b4 ? 80 : 140) : (b4 ? kCellB4 : kCell);
            const bool out = on && (belowWindow(sv.c, f.energy) || aboveWindow(sv.c, f.energy) || cut.rests(sv.c, i));   // ENERGY or THIN leaves it out now: dim, until it plays again
            const bool lit = i == struck && on && heard && !out;
            const uint32_t hc = mute ? kHush : out ? mix(lc, idle, 90) : lit ? pale(lc, f.glow[li]) : lc;
            const int ga = lit ? 255 : rowA;
            if (on && !heard) {   // a step of its own on a lane that plays something else: hollow, it will not sound
                if (x + w <= words) cv.stroke(x, y + 4, w, sh - 8, 2, mix(hc, rowBg, 130), false, ga, 2);
                continue;
            }
            const int hx = i || lean > 0 ? x + lean : x;   // (the first, early: on the edge)
            const int own = sv.c.vel ? sv.c.vel : 1, full = lift.amount ? clampi(look.high * lift.of(i, own) / own, 3, Block::kBlockH) : look.high, high = out ? (full + 1) / 2 : full;   // (one that rests sits low)
            if (on && !itself) cv.fill(x, y, w, sh, idle, ga, 2);   // (a quiet or filtered hit leaves its cell showing)
            if (on) {
                look.draw(cv, hx, y + sh, w, high, hc, mix(hc, idle, 90), ga);
                if (sv.wrote && !out) cv.fill(hx, y + sh - 3, w, 3, kWhite, ga);   // a white underline: a hand wrote it (the playhead is an outline)
            } else if (!itself) {
                cv.fill(x, y, w, sh, idle, ga, 2);
            }
            if (sv.nLocks && x + w <= words) cv.fill(x + w / 4, y + 3, w / 2, 3, kLock, ga, 2);
            if (sv.chord) cv.fill(x, y + sh - 4, w, 4, kWhite, 204 * ga / 255);
            if (smp && sv.smpOwn >= 0) cv.fill(x + w / 2 - 3, y + sh / 2 - 3, 6, 6, kWhite, ga, 3);
            if (i == ph) cv.fill(x, y + sh + 2, w, 2, kWhite, ga);   // the playhead: one tick on the lane's own track (L19: a mark, not a column)
        }
        for (int i = n - 1, end = kTrackX + kTrackW; (echoes.sent > 0 || tail.parts > 0) && heard && i >= 0; --i) {
            const StepView sv = stepView(pat, li, i, tp.fill, smp);
            if (!sv.on || belowWindow(sv.c, f.energy) || aboveWindow(sv.c, f.energy) || cut.rests(sv.c, i)) continue;
            const int x = grid.at(i), wide = grid.at(i + 1) - 3 - x, w = wide > 2 ? wide : 2;
            tail.draw(cv, x + w, end, top + 28);
            echoes.draw(cv, x, w, top + 28, tail);
            end = x;
        }
    }
}

}  // namespace gfx::page
