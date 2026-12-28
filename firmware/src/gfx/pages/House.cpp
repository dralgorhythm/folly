#include "gfx/pages/Page.h"

#include <string.h>

#include "app/ChordSound.h"
#include "app/Slides.h"
#include "app/StepNote.h"
#include "app/Thin.h"
#include "core/PictureId.h"
#include "engines/Registry.h"
#include "gfx/ArtPixel.h"
#include "gfx/Pets.h"
#include "views/WorldView.h"

// STEPS and NOTES as a house at dusk: the picked lane's room is open, its notes hang there as lanterns; the other lanes
// are windows, its bars the dormers. tools/art/house.py shares the measures here.
namespace gfx::page {

namespace {
using art::kPx;
// in art pixels
// the first window, one every so far; the wall; the rooms
constexpr int kCols = cap::kStepsPerBar, kX = 68, kEach = 15, kWall = 63, kWide = 248, kTop = 30, kThin = 5, kOpen = 70;
constexpr int kIn = kWall + 2, kInWide = kWide - 4;   // a room between its walls
constexpr int kDormers = 4, kDormerEach = 60, kDormerY = 21, kDormerW = 50;   // the lane's longest is four bars
// screen pixels: where the names end; the lane keys that are steps
constexpr int kNameX = 182, kKeys = 8;
constexpr uint32_t kRoom = 0x2b1c34, kLowRoom = 0x33213b, kPane = 0x2a1d36, kPaneOff = 0x38273f, kPaneBeat = 0x2c1e36,
                   kJoist = 0x5a4458, kFloor = 0x3a2a3c, kBeat = 0x3d2b48, kCord = 0x3a2844;
constexpr uint32_t kPickedCol = 0x4a2f48, kHeldCol = 0x6a4c62, kName = 0xd0cae6, kSoft = 0xb8a8c0, kHeart = 0xffe6a4,
                   kWarm = 0xf0b89c, kFloorInk = 0xd8c8d8, kFillOnly = 0xd87a98;
constexpr uint32_t kTile = 0x3a2b46, kFrame = 0x4e4260, kFrameOn = 0x7c7086;
// the next bar, and another lane's lanterns, come in from the left: no picture has all of it to draw
constexpr uint32_t kTurnMs = 270, kOpenMs = StepMode::kOpenMs;

void put(Canvas& cv, uint32_t c, int x, int y, int w, int h, int alpha = 255) {
    if (w > 0 && h > 0) cv.fill(x * kPx, y * kPx, w * kPx, h * kPx, c, alpha);
}

struct Paper {
    uint32_t col;
    int size, vel;   // 0..2 and 1..127: how loud
    int chance;   // of 100: the paper is there as far as that, 0 only its two ends
    bool lit, face, marked, faint;
};

int inset(int r, int h, int w) {
    if (r < 0 || r >= h) return 99;
    if (w < 7) return r == 0 || r == h - 1;
    const int u = 2 * r + 1 - h, n = (u < 0 ? -u : u) * 16 / h;   // 0..16 from the middle to an end
    return (n * n * n * (w < 13 ? w : 13) * 3 + 20480) / 40960;
}

void drawPaper(Canvas& cv, int x, int y, int w, int h, const Paper& p) {
    constexpr uint32_t kEnds = 0x7a5a58, kEyes = 0x7a4028, kMark = 0xd8d0e4;
    // a World's hit: lighter, or the wall has its two ends
    const uint32_t ends = p.chance ? p.col : mix(0xffffff, p.col, 60);
    const uint32_t rest = mix(ends, kRoom, p.faint ? 60 : 140 + p.vel * 115 / 127);
    const uint32_t body = p.lit ? mix(0xffffff, rest, 64) : rest,
                   heart = p.lit ? kHeart : mix(0xffffff, rest, p.faint ? 12 : 20 + p.vel * 38 / 127);
    const int wide = p.chance >= 100 || (p.lit && !p.chance) ? w : p.chance * w / 100;
    if (p.marked)
        cv.stroke(x * kPx - kPx, y * kPx - kPx, (w + 2) * kPx, (h + 2) * kPx, kPx, kMark, false, 255,
                  kPx * (w < 7 ? 1 : 3));
    for (int r = 0, n = 1; r < h; r += n) {
        const int in = inset(r, h, w);
        const auto ink = [&](int q) {
            return (q == 0 || q == h - 1) && w > 6 ? kEnds
                : p.lit                            ? body
                : q == 1                           ? mix(0xffffff, body, 56)
                : q == h - 2                       ? mix(kRoom, body, 76)
                                                   : body;
        };
        for (n = 1; r + n < h && inset(r + n, h, w) == in && ink(r + n) == ink(r); ++n) {}
        const bool ends = r == 0 || r + n == h;
        put(cv, ink(r), x + in, y + r, (ends ? w - in : wide < w - in ? wide : w - in) - in, n);
        if (!ends && wide <= in) put(cv, ink(r), x + in, y + r, 1, n, 150);   // the rest is only a line
        if (!ends && wide < w - in) put(cv, ink(r), x + w - in - 1, y + r, 1, n, 150);
    }
    if (h > 5 && wide > 4 && !p.faint) {   // thinner paper in the middle: a louder note more
        const int tall = p.lit ? h - 4
            : h > 10           ? 5
            : h > 8            ? 3
                               : 1,
                  from = w < 7 ? 1 : 2, top = y + (h - tall) / 2, far = wide - 2 * from;
        put(cv, heart, x + from + (tall > 2), top, far - 2 * (tall > 2), tall);
        if (tall > 2) put(cv, heart, x + from, top + 1, far, tall - 2);
    }
    if (p.face && p.lit && w > 8 && h > 6 && p.chance >= 100) {
        const int mid = w > 16 ? x + 7 : x + w / 2, eye = y + h / 2 - 1, apart = w > 11 ? 3 : 2;
        for (int e = mid - apart; e <= mid + apart; e += 2 * apart) {
            put(cv, kEyes, e, eye, 1, 1);
            put(cv, kEyes, e - 1, eye + 1, 1, 1);
            put(cv, kEyes, e + 1, eye + 1, 1, 1);
        }
    }
}

void drawLight(Canvas& cv, int cx, int cy, int half, int r, int top, int foot, uint32_t c) {
    int from = -r, was = -1;
    for (int y = -r; y <= r + 1; ++y) {
        const int w = y > r ? -2 : (int)sqrtf((float)(r * r - y * y));
        if (w == was) continue;
        const int a = cy + from < top ? top : cy + from, b = cy + y > foot ? foot : cy + y, x0 = cx - half - was,
                  x1 = cx + half + was;
        if (was >= 0)
            put(cv, c, x0 < kIn ? kIn : x0, a, (x1 > kIn + kInWide ? kIn + kInWide : x1) - (x0 < kIn ? kIn : x0),
                b - a);
        from = y;
        was = w;
    }
}

struct House {
    Canvas& cv;
    const Ui& ui;
    const UiFrameState& f;
    uint32_t acc;
    const Ground& g = ui.pattern();
    const Project& pj = ui.project();
    const LaneHead& own = ui.lane();
    const int sel = ui.sel();
    const bool smp = samplerOf(pj, sel), steps = ownsSteps(own);
    const ThinCut spared = own.rests && playsOwnSteps(own) ? thinCut(g, sel) : ThinCut();
    bool bare = false;   // the room just opened, before its lanterns are in
    int bar = 0;
    const int16_t* old = nullptr;   // every small room's first step as it was, while the next go over them
    float at = -1.0f;   // where it sounds, in its steps; -1: nothing does in this picture
    int low = 0, rows = 12;   // the open room's lowest note, and its height in semitones
    // A sliced sampler lane: height is which slice; in SYNC the loop plays them by itself.
    const int slicing = smp && steps ? slcMode(pj, sel) : (int)SLICE_OFF;
    const SliceMap* const cut = slicing ? cutOf(sampleOf(pj, sel)) : nullptr;
    const bool synced = cut && slicing == SLICE_SYNC;
    const bool arps = own.arp.mode > 0 && steps && !cut;
    const bool follows = Harmony::followOf(own, pj.sounds[sel].role) != Follow::Free;

    const Lift lift = liftOf(f.tp, own);
    const bool still = !ui.stepMode().onMusic();   // a hand has stopped the page: it stays while the music goes on
    bool playing() const { return at >= 0.0f; }
    int first() const { return bar * kCols; }
    int longest() const { return own.len ? own.len : 1; }
    uint32_t colour() const { return kPartHex[sel]; }

    const SliceMap* cutOf(int sample) const {
        const SliceMap* m = findSlices(pj, sample);
        return m && m->count > 1 && m->frames ? m : nullptr;
    }
    int sliceOf(int i, const StepView& st) const {
        const SliceMap* const m = st.smpOwn >= 0 ? cutOf(st.smpOwn) : cut;
        const int k = st.slice ? st.slice : pj.sounds[sel].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_SLICE];
        return m ? (k > 0 ? k - 1 : i) % m->count : 0;
    }
    bool sliceMuted(int i, const StepView& st) const {
        const SliceMap* const m = st.smpOwn >= 0 ? cutOf(st.smpOwn) : cut;
        return m && m->s[sliceOf(i, st)].flags & SLICE_MUTED;
    }
    // On a lane that plays one note at a time, or whose sound is a chord by itself: only its root is heard.
    bool rootAlone(int i, const StepView& st) const {
        if (arps || smp || !st.chord) return false;
        int first = 0;
        const int locks = findLocks(g, stepPos(sel, i), &first);
        const Sound& snd = pj.sounds[sel];
        return !takesChord(snd, &g.locks[first], locks) &&
            rootOnly(snd, ui.samples(), &g.locks[first], locks) != RootOnly::No;
    }
    // RAND: a stand-in for the dice.
    int stairOf(int i, const StepView& st, int* out) const {
        int notes[kMaxChordNotes];
        const int n = notesOf(i, st, notes), count = kArpRates[clampi(own.arp.rate, 0, kArpRateCount - 1)];
        uint32_t k = (uint32_t)i * 8;
        arpSeq(
            notes, n, own.arp.mode, clampi(own.arp.oct, 1, 4), count,
            [&] { return (double)(++k * 2654435761u >> 16) / 65536.0; }, out);
        return count;
    }

    // What a lane that plays by itself played at step i; 0: nothing.
    int heard(int lane, int i, int* note = nullptr) const {
        const LaneTrack& t = f.track[lane];
        const int n = g.lanes[lane].len ? g.lanes[lane].len : 1;
        const int to = i < n ? (i + 1) * LaneTrack::kPlaces / n : 0;   // a song may land in mid-picture
        for (int k = i * LaneTrack::kPlaces / n; k < to; ++k)
            if (t.at[k]) {
                if (note) *note = t.note[k];
                return t.at[k] & 0x7f;
            }
        return 0;
    }
    // What it is going to play there.
    int planned(int i, int* note) const {
        if (own.under == SRC_PHRASE) {
            const Phrase* const ph = phraseAt(pj, own.phrase);
            const uint8_t rate = phraseRate(own);
            if (!ph || !ph->len || (rate == PR_HALF && i % 2)) return 0;
            const StepCore& s = ph->steps[(own.rotate +
                                           (rate == PR_HALF         ? i / 2
                                                : rate == PR_DOUBLE ? i * 2
                                                                    : i)) %
                                          ph->len];
            *note = phraseNotch(s);
            return stepOn(s) ? s.vel : 0;
        }
        const int t = own.under == SRC_FOLLOW ? echoes(g, sel, [this](int l) { return g.lanes[l].over != 0; }) : -1;
        if (t < 0 || !g.lanes[t].len) return 0;
        const int j = i % g.lanes[t].len;
        return !ownsSteps(g.lanes[t]) || g.lanes[t].over ? heard(t, j, note)
            : stepPlays(g, t, j, f.tp.fill)              ? stepAt(g, t, j).vel
                                                         : 0;
    }
    int notesOf(int i, const StepView& st, int* out) const {   // in semitones over the lane's root, or slices
        if (cut) {
            out[0] = sliceOf(i, st);
            return 1;
        }
        const int n = stepPitches(pj, g, sel, smp, st, out);
        for (int k = 0; !smp && k < n; ++k) out[k] -= own.root;
        return smp || rootAlone(i, st) ? 1 : n;
    }
    StepView stepOf(int i) const {   // the lane's own, or what was heard there
        StepView st = stepView(g, sel, i, f.tp.fill, smp);
        st.notch = stepNotch(pj, g, sel, st.c);
        st.note = ownNote(g, sel, st.c);
        // only a slice of its own is a note here: one hit a step long, on the loop's clock (Sequencer::syncLane)
        if (synced) {
            st.on = st.slice > 0;
            st.smpOwn = -1;
            st.c.gate = gateOf(kGatePerStep);
            st.c.micro = 0;
            st.c.energy = packEnergy(EN_BREAK, EN_PEAK, 1);
            st.c.cond = COND_ALWAYS;
        } else if (cut && st.on) {
            const int most = (gateLen(st.c.gate) + kGatePerStep - 1) / kGatePerStep;
            for (int k = 1; k < most && i + k < own.len; ++k) {
                const StepView next = stepView(g, sel, i + k, f.tp.fill, true);
                if (next.on && !left(next.c, i + k)) {
                    st.c.gate = gateOf(k * kGatePerStep);
                    break;
                }
            }
        }
        if (steps) {
            if (st.on) st.c.vel = (uint8_t)clampi(lift.of(i, st.c.vel), 1, 127);
            return st;
        }   // LILT
        int note = 0;
        int vel = own.under == SRC_PHRASE ? 0 : heard(sel, i, &note);   // a phrase is all there before it has sounded
        if (!vel) vel = planned(i, &note);
        st = StepView{};
        st.smpOwn = -1;
        st.on = vel > 0;
        st.c.vel = (uint8_t)vel;
        st.notch = note;   // the pass keeps positions: app/LaneTrack.h
        st.note = heardNote(pj, g, sel, note);
        st.c.prob = 100;
        st.c.gate = gateOf(kGatePerStep);
        st.c.energy = packEnergy(EN_BREAK, EN_PEAK, 1);
        return st;
    }
    void fit() {
        constexpr int kOctave = 12;
        if (cut) {
            rows = cut->count > 8 ? cut->count - 1 : 7;
            return;
        }
        const int most = (arps ? 4 : 2) * kOctave;
        int lo = 0, hi = 0, notes[kMaxArpNotes];
        bool any = false;
        for (int i = 0; i < own.len; ++i) {
            const StepView st = stepOf(i);
            if (!st.on) continue;
            const int n = arps ? stairOf(i, st, notes) : notesOf(i, st, notes);
            for (int k = 0; k < n; ++k) {
                lo = !any || notes[k] < lo ? notes[k] : lo;
                hi = !any || notes[k] > hi ? notes[k] : hi;
                any = true;
            }
        }
        low = lo >= -5 && hi <= 7 ? -5 : floorDiv(lo, kOctave) * kOctave;
        if (hi - low > most) low = lo;
        rows = clampi(hi - low, kOctave, most);
    }
    // a lantern's
    int middle(int semis, int floor) const { return floor - 7 - (clampi(semis, low, low + rows) - low) * 45 / rows; }

    bool left(const StepCore& s, int i) const {
        return !playsOwnSteps(own) || spared.rests(s, i) || belowWindow(s, f.energy) || aboveWindow(s, f.energy) ||
            !condPlays(s.cond, f.energy);
    }
    bool sounds(int i, const StepCore& s) const {
        if (!playing()) return false;
        const float gone = at - (float)i;
        const int gate = gateLen(s.gate);
        const float held = arps ? 1.0f : !steps || gate < kGatePerStep ? 0.7f : (float)gate / kGatePerStep;
        return gone >= 0.0f && gone < held && (float)f.hitAgeMs < gone * stepMs(pj, g, sel) + 120.0f &&
            !(steps && left(s, i));
    }

    // So that the window under the playhead is the one that sounds; a lane at a pace of its own shows its bar.
    int begins(int lane) const {
        const LaneHead& ln = g.lanes[lane];
        const int now = playing() && ownRate(ln) == ownRate(own) ? (int)stepSounding(f.tp, ln) : -1;
        return mod(now >= 0 ? now - (int)at + first() : first(), ln.len ? ln.len : 1);
    }

    // The light on the wall outlasts the note, so a short one is seen.
    bool glows(int i, const StepCore& s, int far) const {
        constexpr float kWideMs = 120.0f, kNearMs = 250.0f;   // since it was struck
        const float gone = (at - (float)i) * stepMs(pj, g, sel);
        return sounds(i, s) ||
            (gone >= 0.0f && gone < (far == 2 ? kWideMs : kNearMs) && (float)f.hitAgeMs < gone + 120.0f &&
             !(steps && left(s, i)));
    }

    void thin(int lane, int y) const {
        const LaneHead& ln = g.lanes[lane];
        const int n = ln.len ? ln.len : 1;
        const bool mine = playsOwnSteps(ln), sampler = samplerOf(pj, lane), muted = !ui.laneHeard(lane);
        const int now = playing() ? (int)stepSounding(f.tp, ln) : -1;
        const int shift = old ? old[lane] : begins(lane);
        put(cv, 0x3a2742, kWall + 1, y - 1, kWide - 3, 1);
        for (int q = 0; q < kCols; ++q) {
            const int i = mod(shift + q, n), x = kX + q * kEach + 2;
            StepCore c = stepAt(g, lane, i);
            const bool on = mine ? stepView(g, lane, i, f.tp.fill, sampler).on : heard(lane, i) > 0;
            if (!on) {
                put(cv, q % 4 ? kPaneOff : kPaneBeat, x, y + 1, 9, 3);
                continue;
            }
            if (!mine) {
                c.vel = (uint8_t)heard(lane, i);
                c.prob = 0;
            }
            const bool lit = i == now && !muted;
            const uint32_t k = lit ? mix(0xffffff, kPartHex[lane], 115)
                                   : mix(kPartHex[lane], kPane, muted ? 50 : 107 + c.vel * 98 / 127);
            put(cv, k, x, y + 1, 9, 3);
            if (c.prob < 100) put(cv, kPane, x + 1 + 7 * c.prob / 100, y + 2, 7 - 7 * c.prob / 100, 1);
        }
    }

    // An arpeggio, a paper a note. Six and eight in a step leave no room for paper: a column each on a bright cord.
    void stair(int i, const StepView& st, int x0, int y0, int fl) const {
        constexpr int kTall = 7;
        int notes[kMaxArpNotes];
        const int n = stairOf(i, st, notes), w = clampi(kEach / n - 1, 1, 12),
                  x = x0 + 1 + (st.c.micro + leanOf(pj, own, sel)) * kEach / cap::kTicksPerStep;
        const int now = playing() && (int)at == i && sounds(i, st.c) ? (int)((at - (float)i) * (float)n) : -1,
                  light = clampi((kTall - 2) * own.arp.gate / 100, 1, kTall - 2);
        const bool paper = w > 3;
        const uint32_t rest = mix(colour(), kRoom,
                                  left(st.c, i) ? 60 : (140 + st.c.vel * 115 / 127) * (100 + st.c.prob) / 200),
                       cord = mix(colour(), kRoom, paper ? 110 : 170);
        const auto high = [&](int k) { return clampi(middle(notes[k], fl), y0 + 4 + kTall / 2, fl - kTall / 2 - 1); };
        put(cv, kCord, x + w / 2, y0 + 3, 1, high(0) - y0 - 3);
        for (int k = 0; k < n; ++k) {
            const int a = x + k * kEach / n, y = high(k);
            if (k) {
                const int was = high(k - 1);
                put(cv, cord, a - 1, y < was ? y : was, 1, (y < was ? was - y : y - was) + 1);
            }
            const bool lit = k == now;
            if (!paper) {
                put(cv, lit ? kHeart : mix(0xffffff, rest, 60), a, y - light / 2, w, light);
                continue;
            }
            const uint32_t body = lit ? mix(0xffffff, rest, 64) : rest;
            put(cv, body, a + 1, y - kTall / 2, w - 2, kTall);
            put(cv, body, a, y - kTall / 2 + 1, w, kTall - 2);
            put(cv, lit ? kHeart : mix(0xffffff, rest, 20 + st.c.vel * 38 / 127), a + 1, y - light / 2, w - 2, light);
        }
    }

    void bends(int from, int last, int fl) const {
        using Into = NoteSlide[kCols][kMaxChordNotes];
        // 1 KB, so not on the stack; bytes, as a NoteSlide doesn't start as zeros and would take as much flash
        alignas(Into) static uint8_t room[sizeof(Into)];
        Into& into = *reinterpret_cast<Into*>(room);
        if (!steps || arps || smp || last <= 0 || !laneSlides(pj, g, sel)) return;
        for (auto& c : into)
            for (NoteSlide& s : c) s = NoteSlide{};
        slidesOf(pj, g, ui.samples(), sel, chordPlace(ui, f.tp), f.tp.fill, f.energy, from, last, into);
        const float stepLong = stepMs(pj, g, sel);
        for (int q = 0; q < last; ++q) {
            const StepView st = stepOf(from + q);
            int notes[kMaxChordNotes];
            const int n = st.on ? notesOf(from + q, st, notes) : 0,
                      x = kX + q * kEach + 1 + (st.c.micro + leanOf(pj, own, sel)) * kEach / cap::kTicksPerStep;
            const int run = clampi(jr((float)slideOn(g, pj, sel, from + q) / stepLong * kEach), 1, 2 * kEach);
            int one = -1;   // into a chord: the way of the note that has the least to go
            const auto far = [&](int k) { return fabsf(into[q][k].from - (float)own.root - (float)notes[k]); };
            for (int k = 0; k < n; ++k)
                if (into[q][k].on && (one < 0 || far(k) < far(one))) one = k;
            if (one >= 0) {
                const float a = into[q][one].from - (float)own.root, b = (float)notes[one];
                int was = middle(jr(a), fl);
                for (int d = 0; d <= run; ++d) {
                    const int y = middle(jr(a + (b - a) * slidePart((float)d / (float)run)), fl);
                    put(cv, mix(colour(), kRoom, 190), x + d, y < was ? y : was, 1, (y < was ? was - y : y - was) + 2);
                    was = y;
                }
            }
        }
    }

    // SYNC: the loop stands by the steps since PLAY, not by the lane's (Sequencer::syncLane).
    void loop(int from, int last, int fl) const {
        const int16_t* const slc = &pj.sounds[sel].params[lanePageIndex(PG_SLC) * kParamsPerPage];
        const int all = kSliceBeats[clampi(slc[SLC_BEATS], 0, kSliceBeatChoices - 1)] * 4;   // a beat's steps
        // the song's steps in one of the lane's
        const float pace = ownRate(own) == PR_HALF ? 2.0f : ownRate(own) == PR_DOUBLE ? 0.5f : 1.0f;
        const int start = playing() ? mod((int)f.tp.gstep - (int)(at * pace), all) : 0;
        const auto place = [&](int k) {
            return k < cut->count ? (float)cut->s[k].start * (float)all / (float)cut->frames : (float)all;
        };
        for (int k = 0; k < cut->count; ++k) {
            const float wide = (place(k + 1) - place(k)) / pace;
            const int plays = slc[SLC_SLICE] > 0 ? (slc[SLC_SLICE] - 1) % cut->count : k;
            float x = (place(k) - (float)start) / pace - (float)from;
            while (x + wide <= 0.02f) x += (float)all / pace;
            for (; x < (float)last; x += (float)all / pace) {
                // a slice cut just before its beat is that beat's
                const int owner = mod(from + (int)floorf(x + 0.05f), longest());
                if (stepView(g, sel, owner, f.tp.fill, true).slice) continue;
                const float gone = at - (float)from - x, end = x + wide < (float)last ? x + wide : (float)last;
                const bool dumb = cut->s[plays].flags & SLICE_MUTED,
                           lit = !dumb && playing() && gone >= 0.0f && gone < wide;
                const int left = kX + 1 + jr(x * kEach), w = jr((end - x) * kEach) - 2;
                put(cv, lit ? kHeart : mix(colour(), kRoom, dumb ? 50 : 150), left, middle(plays, fl) - 1,
                    w > 2 ? w : 2, 3);
            }
        }
    }

    // STRAY: a dim twin beside a lantern, the further and brighter the more often the lane strays.
    void twin(int i, int x, int y, int w, int y0, int fl) const {
        const float far = (float)own.stray / (float)lim::kStray.hi;
        // each a little ahead of the next: every click moves one
        const int by = 3 + (int)(16.0f * far + (float)((i * 7 + i / 4) % 16) / 16.0f),
                  to = clampi(i % 8 < 4 ? y - by : y + by, y0 + 4, fl - 5),
                  dim = 40 + (int)(150.0f * far + (float)(i * 3 % 16) / 3.0f);
        put(cv, mix(colour(), kRoom, dim / 2), x + w / 2, to < y ? to : y, 1, to < y ? y - to : to - y);
        put(cv, mix(colour(), kRoom, dim), x + 1, to - 2, w - 2, 5);
        put(cv, mix(colour(), kRoom, dim), x, to - 1, w, 3);
    }

    void lantern(int i, int x0, int y0, int fl) const {
        const StepView st = stepOf(i);
        if (!st.on) return;
        if (arps) {
            stair(i, st, x0, y0, fl);
            return;
        }
        const StepCore& s = st.c;
        int notes[kMaxChordNotes];
        // an arpeggio of one slice strikes it again
        const int n = notesOf(i, st, notes), size = (s.vel > 50) + (s.vel > 95),
                  hits = cut && !synced && own.arp.mode > 0 ? kArpRates[clampi(own.arp.rate, 0, kArpRateCount - 1)]
                                                            : ratchet(s),
                  gate = gateLen(s.gate);
        const bool on = sounds(i, s), longer = gate > kGatePerStep, picked = i == ui.cursor() && playing() && steps;
        // under a step: up to four narrower
        const int w = longer ? gate * kEach / kGatePerStep - 3
            : hits > 1       ? 12 + (size == 2)
                             : 8 + size + (4 * gate + kGatePerStep / 2) / kGatePerStep;
        const int h = n > 1 ? 6 + size : hits > 1 ? 9 + size : 7 + 2 * size;
        const int x = x0 + 1 + (s.micro + leanOf(pj, own, sel)) * kEach / cap::kTicksPerStep +
            (longer ? 0 : (12 - w) / 2),
                  hang = longer ? 5 : w / 2;
        const Paper look{colour(),
                         size,
                         s.vel,
                         steps ? s.prob : 0,
                         on,
                         false,
                         picked && n == 1,
                         steps && (left(s, i) || (cut && sliceMuted(i, st)))};
        const int top = middle(notes[n - 1], fl), foot = middle(notes[0], fl);
        // STRUM: each note so much of a step after the one below it, to the same end
        const float late = n > 1 ? (float)st.strum / stepMs(pj, g, sel) : 0.0f;
        if (own.stray && follows && !left(s, i)) twin(i, x, middle(notes[n - 1], fl), longer ? 12 : w, y0, fl);
        put(cv, kCord, x + hang, y0 + 3, 1, foot - y0 - 3);
        if (w > 16) put(cv, kCord, x + w - 6, y0 + 3, 1, foot - y0 - 3);
        for (int k = 0; k < n; ++k) {
            const int y = clampi(middle(notes[k], fl) - h / 2, y0 + 4, fl - h);
            for (int r = 0; r < hits; ++r) {
                const int b = (r + 1) * w / hits - (hits > 1), begins = r * w / hits + jr((float)k * late * kEach),
                          a = begins < b - 3 ? begins : b - 3;
                Paper p = look;
                p.lit = on && at - (float)i >= (float)k * late;
                p.face = k == n - 1 && hits == 1;
                drawPaper(cv, x + a, y, b - a, h, p);
            }
            if (k == n - 1) put(cv, 0xa07848, x + (longer ? w - 6 : hang) - 1, y - 1, 3, 1);
        }
        if (picked && n > 1) {
            const int y = clampi(top - h / 2, y0 + 4, fl - h) - 2;
            cv.stroke((x - 2) * kPx, y * kPx, (w + 4) * kPx, (foot - h / 2 + h + 2 - y) * kPx, kPx, 0xd8d0e4, false,
                      255, 3 * kPx);
        }
        if ((f.tp.fill || (f.active == 3 && !ui.noteKeys() && !ui.stepMode().picked())) && SourceMode::hasFill(own) &&
            !left(s, i))
            answer(i, x, w, foot + h / 2 + 1, fl);
        if (!steps) return;
        const int under = clampi(foot + h / 2 + 2, y0 + 4, fl - 3), mid = x + (longer ? 6 : w / 2);
        constexpr uint32_t kYes = 0xe8d8c0, kNo = 0x5a4870;
        if (s.cond >= kCondAofB) {
            const int of = condB(s.cond), each = of > 4 ? 2 : 3;
            for (int k = 0; k < of; ++k)
                put(cv, k == condA(s.cond) - 1 ? kYes : kNo, mid - of * each / 2 + k * each, under, each - 1, 2);
        } else if (s.cond != COND_ALWAYS) {
            put(cv, s.cond == COND_FIRST ? kYes : s.cond == COND_FILL ? kFillOnly : kNo, mid - 3, under, 6, 2);
        }
        if (energyLo(s) != EN_BREAK || energyHi(s) != EN_PEAK)   // the levels it plays at, the lowest at the left
            for (int e = EN_BREAK; e <= EN_PEAK; ++e)
                put(cv, e >= energyLo(s) && e <= energyHi(s) ? kSoft : kNo, x + hang - 5 + 3 * e, y0 + 4, 2, 2);
        if (cut && st.notch)   // a slice's PITCH: a tick for each octave begun, over it or under it
            // an octave and one
            for (int k = 0; k <= (st.notch < 0 ? -st.notch : st.notch) / 13; ++k)
                put(cv, kSoft, x + w + 1, st.notch > 0 ? top - 1 - 2 * k : top + 1 + 2 * k, 2, 1);
        if (st.nLocks) put(cv, kLock, x + hang + 3, top - h / 2 - 2, 2, 2);
    }

    // FILL's answer: a glow under each hit it strikes harder, three small papers after a bar's last hit for the roll.
    void answer(int i, int x, int w, int foot, int fl) const {
        const int resp = own.energy;
        constexpr uint32_t c = kFillOnly;
        if (resp & ER_ACCENT) put(cv, c, x + 1, foot < fl - 2 ? foot : fl - 2, w - 2, 1);
        if (!(resp & ER_RATCHET)) return;
        for (int k = i + 1; k < own.len && k % kCols; ++k)
            if (stepOf(k).on) return;
        for (int k = 0; k < 3; ++k) put(cv, c, x + w + 2 + 3 * k, foot - 5, 2, 3);
    }

    void visitor(int i, int x0, int y0, int fl) const {
        int note = 0;
        const int vel = heard(sel, i, &note);
        if (!vel) return;
        const bool shared = stepOf(i).on;
        const int size = (vel > 50) + (vel > 95), w = 12 + size, h = 7 + 2 * size,
                  y = clampi(middle(note, fl) - h / 2, y0 + 4, fl - h),
                  x = x0 + 1 + leanOf(pj, own, sel) * kEach / cap::kTicksPerStep - (size + 1) / 2;
        const float gone = at - (float)i;
        const bool on =
            playing() && gone >= 0.0f && gone < 0.7f && (float)f.hitAgeMs < gone * stepMs(pj, g, sel) + 120.0f;
        if (!shared) put(cv, kCord, x + w / 2, y0 + 3, 1, y - y0 - 3);
        drawPaper(cv, x, y, w, h, Paper{colour(), size, vel, 0, on, false, false, false});
    }

    // the knobs are this step's
    bool mine(int i) const { return ui.stepMode().isDown(i) || (ui.stepMode().picked() && ui.cursor() == i); }

    void open(int y0) const {
        // where the lane ends, when that is in this bar
        const int fl = y0 + kOpen - 9, from = first(), last = own.len - from < kCols ? own.len - from : kCols;
        const int now = playing() ? (int)at : -1, half = ui.stepPage() % 2 * kKeys, cur = ui.cursor() - from;
        put(cv, kRoom, kIn, y0, kInWide, fl - y0 - 20);
        put(cv, kLowRoom, kIn, fl - 20, kInWide, 20);
        put(cv, kJoist, kIn, y0, kInWide, 2);
        put(cv, 0x171230, kIn, y0 + 2, kInWide, 1);
        for (int q = 0; still && q < last; ++q) {
            const bool down = mine(from + q);
            if (down || q == cur) put(cv, down ? kHeldCol : kPickedCol, kX + q * kEach, y0 + 3, kEach - 1, fl - y0 - 3);
        }
        for (int q = 0; q < last; ++q) put(cv, q % 4 ? 0x46344c : 0x6a5268, kX + q * kEach + 6, y0 + 3, 3, 1);
        for (int q = 4; q < kCols; q += 4) put(cv, kBeat, kX + q * kEach - 1, y0 + 3, 1, fl - y0 - 3);
        // A rail at each root, or every four slices. On NOTES it is the song's key note with its name.
        const bool named = !cut && !smp && ui.noteKeys();
        const int root = !named ? 0 : follows ? laneTonic(own.root, pj.key) : own.root;
        for (int k = low; k <= low + rows; ++k) {
            if (mod(named ? k + root - pj.key : k, cut ? 4 : 12)) continue;
            put(cv, 0x3a2540, kIn, middle(k, fl), kInWide, 1);
            if (!named) continue;
            Text t;
            noteName(t, k + root, pj);
            cv.text(F::kDisplay600_16, gfx::kWidth - 2, middle(k, fl) * kPx - 7, t.c_str(), kSoft, Align::Right);
        }
        cv.pushClip(kIn * kPx, (y0 + 3) * kPx, kInWide * kPx, (fl - y0 - 3) * kPx);
        const int back = from >= kCols ? from - kCols : 0;
        for (int far = 2; playing() && !arps && !bare && far > 0; --far)
            for (int i = back; i <= now && i < own.len; ++i) {
                const StepView st = stepOf(i);
                if (!st.on || !glows(i, st.c, far) || (cut && sliceMuted(i, st))) continue;
                int notes[kMaxChordNotes];
                const int n = notesOf(i, st, notes), gate = gateLen(st.c.gate),
                          more = gate > kGatePerStep ? (gate - kGatePerStep) * kEach / kGatePerStep / 2 : 0;
                drawLight(cv, kX + (i - from) * kEach + 7 + more, (middle(notes[0], fl) + middle(notes[n - 1], fl)) / 2,
                          more, far * (4 + 5 * st.c.vel / 127) + 3, y0 + 3, fl, far == 2 ? 0x4e2e3a : 0x7a443a);
            }
        if (synced && !bare) loop(from, last, fl);
        if (!bare) bends(from, last, fl);
        for (int i = back; !bare && i < from + kCols && i < own.len; ++i) {
            if (i < from && i * kGatePerStep + gateLen(stepOf(i).c.gate) <= from * kGatePerStep) continue;
            lantern(i, kX + (i - from) * kEach, y0, fl);
        }
        for (int i = from; steps && own.over && !bare && i < from + kCols && i < own.len; ++i)
            visitor(i, kX + (i - from) * kEach, y0, fl);
        cv.popClip();
        if (last < kCols) {
            put(cv, kRoom, kX + last * kEach, y0 + 3, kIn + kInWide - kX - last * kEach, fl - y0 - 3, 166);
            put(cv, 0x7a6078, kX + last * kEach - 1, y0 + 2, 2, fl - y0 - 2);
        }
        // the floor: a mark a step, and the eight the keys are
        put(cv, kFloor, kIn, fl, kInWide, 8);
        put(cv, kJoist, kIn, fl, kInWide, 1);
        for (int q = 0; q < last; ++q) put(cv, q % 4 ? 0x4a3652 : 0x8a7088, kX + q * kEach + 5, fl - 1, 4, 1);
        if (now >= from && now < from + kCols) {
            const uint32_t c = ui.stepRecording() ? 0xff7a6a : kWarm;
            const int x = kX * kPx + jr((at - (float)from) * kEach * kPx);
            cv.fill(x, (y0 + 3) * kPx, kPx, (fl - y0 - 3) * kPx, mix(c, kRoom, 115));
            cv.fill(x - 3 * kPx, fl * kPx, 7 * kPx, 2 * kPx, c);
        }
        const auto say = [&](int q, const char* t) {
            cv.text(F::kDisplay600_16, (kX + q * kEach) * kPx, fl * kPx + 4, t, kFloorInk, Align::Center);
        };
        if (!steps) return;
        if (ui.stepSub()) {
            const bool notes = ui.keysAre() == app::KeysAre::Notes;
            say(kCols / 2,
                ui.stepMode().picked() ? (notes ? "A KEY GIVES THIS STEP ITS NOTE. " GLYPH_FORK " THE WHOLE LANE"
                                                : "HOLD " GLYPH_FORK ": A KEY GIVES THIS STEP ITS NOTE")
                    : !notes ? "HOLD " GLYPH_FORK ": KEYS ARE NOTES. " GLYPH_LEFT " " GLYPH_RIGHT " PICK A HIT"
                    : own.rests && playsOwnSteps(own) ? "HOME'S THIN DIMS SOME"
                                                      : GLYPH_LEFT " " GLYPH_RIGHT
                                                                   " PICK A HIT. KEYS PLAY, REC WRITES");
            return;
        }
        const bool keys = ui.keysAre() == app::KeysAre::Steps;
        for (int q = half; q < half + kKeys && q < last; ++q) {
            const bool down = mine(from + q);
            put(cv, down ? kWarm : keys ? 0x54405a : 0x3f3048, kX + q * kEach + 1, fl + 2, kEach - 3, 6);
            Str<4> t;
            t.num(q - half + 1);
            if (keys)
                cv.text(F::kDisplay600_16, (kX + q * kEach + 7) * kPx, fl * kPx + 4, t.c_str(),
                        down ? 0x241a10u : kFloorInk, Align::Center);
        }
        const int there = kKeys - half;
        if (last > there)
            cv.text(F::kDisplay600_16, (kX + (half ? 0 : kCols - 1) * kEach + 7) * kPx, fl * kPx + 4,
                    half ? GLYPH_LEFT : GLYPH_RIGHT, kFloorInk, Align::Center);
        say(there + kKeys / 2,
            ui.stepMode().picked()                ? GLYPH_STEP " THE WHOLE LANE"
                : own.rests && playsOwnSteps(own) ? "HOME'S THIN DIMS SOME"
                : keys                            ? "HOLD ONE: ITS KNOBS"
                                                  : "HOLD " GLYPH_STEP ": KEYS ARE STEPS");
    }

    // `y`: where the open one starts.
    void rooms() const {
        int y = kTop;
        for (int l = 0; l < kLanes; ++l) {
            if (l == sel) open(y);
            else thin(l, y);
            y += l == sel ? kOpen : kThin;
        }
    }

    void roof() const {
        const int bars = (longest() + kCols - 1) / kCols, now = playing() ? (int)at : -1;
        for (int b = 0; b < kDormers; ++b) {
            const int x = kX + 8 + b * kDormerEach, y = kDormerY;
            if (b >= bars) {
                put(cv, kTile, x, y - 1, kDormerW, 6, 140);
                continue;
            }
            const uint32_t c = b == bar ? kFrameOn : kFrame;
            const int here = longest() - b * kCols, wide = here < kCols ? here * 3 + 2 : kDormerW;
            for (int q = 0; q < 3; ++q)
                put(cv, c, x + (5 + q * 7) * wide / kDormerW, y - 1 - q, (kDormerW - 10 - q * 14) * wide / kDormerW, 1);
            put(cv, c, x, y, wide, 5);
            put(cv, b == bar ? 0x3a2c44 : 0x1a1432, x + 1, y + 1, wide - 2, 3);
            for (int q = 0; q < kCols && b * kCols + q < own.len; ++q) {
                const int i = b * kCols + q;
                if (stepOf(i).on)
                    put(cv, i == now ? 0xffe2a0 : mix(colour(), kRoom, b == bar ? 204 : 115), x + 1 + q * 3, y + 1, 2,
                        3);
            }
            // the eight the keys are
            if (b == bar && !ui.stepSub()) put(cv, kWarm, x + 1 + ui.stepPage() % 2 * 24, y + 5, 24, 2);
            Str<4> t;
            t.num(b + 1);
            cv.text(b == bar ? F::kMono600_18 : F::kMono400_16, (x - 5) * kPx, y * kPx - (b == bar ? 4 : 2), t.c_str(),
                    b == bar ? kWarm : kName, Align::Center);
        }
    }

    void names() const {
        int y = kTop;
        for (int l = 0; l < kLanes; ++l) {
            const Sound& so = pj.sounds[l];
            Text t;
            if (samplerOf(pj, l)) sampleName(t, ui, l);
            else t.add(soundName(so.engine, so.preset, so.role));
            upper(t);
            if (l != sel) {
                cv.text(F::kDisplay600_16, kNameX, y * kPx - 3, t.c_str(), ui.laneHeard(l) ? kName : 0x8a80aa,
                        Align::Right, 0, kNameX - 12);
                y += kThin;
                continue;
            }
            const bool big = Canvas::measure(F::kDisplay700_22, t.c_str()) < 118;
            cv.text(big ? F::kDisplay700_22 : F::kDisplay600_16, kNameX, y * kPx + (big ? 2 : 6), t.c_str(),
                    ui.laneHeard(l) ? kInk : kDim, Align::Right, 0, kNameX - 12);
            const Follow follow = smp || pj.scale <= 0 ? Follow::Free : Harmony::followOf(own, so.role);
            const bool key = follow != Follow::Free || (cut && steps);
            if (key) {
                t.clear();
                if (cut) {
                    t.num(cut->count).add(" SLICES");
                } else if (follow == Follow::Key) {
                    t.add(spelt(pj.key, pj)).ch(' ').add(kScales[pj.scale].name);
                } else {
                    // the chord it plays now; stopped, or at another bar than the music's, the one the bar in the room
                    // starts under
                    const Progression& pg = g.prog;
                    const bool now = playing() && !still;
                    const ChordSlot& sl =
                        pg.slots[pg.advance == ADV_WORLD ? 0 : chordSpot(pg, (uint32_t)(bar * cap::kStepsPerBar)).slot];
                    const bool borrow = now ? (f.tp.chordFlags & kChordBorrow) != 0 : (sl.flags & kSlotBorrow) != 0;
                    Str<12> roman, name;
                    chordLabels(pj, borrow ? parallelScale(pj.scale) : pj.scale, now ? f.tp.chordDegree : sl.degree,
                                pg.stack, roman, name);
                    t.add("CHORD ").add(name.c_str());
                }
                cv.text(F::kDisplay600_16, kNameX, y * kPx + 32, t.c_str(), kSoft, Align::Right, 0, kNameX - 12);
            }
            t.clear();
            t.add("BAR ").num(bar + 1).add(" OF ").num((longest() + kCols - 1) / kCols);
            cv.text(F::kDisplay600_16, kNameX, y * kPx + (key ? 56 : 34), t.c_str(), kWarm, Align::Right);
            if (still && playing()) {
                t.clear();
                t.add("MUSIC: BAR ").num((int)at / kCols + 1);
                cv.text(F::kDisplay600_16, kNameX, y * kPx + (key ? 78 : 56), t.c_str(), kSoft, Align::Right);
            }
            if (const int i = ui.cursor(); still && steps && !bare && i / kCols == bar && stepOf(i).on)
                pickedNote(i, y + kOpen - 9, y);
            if (!steps) {
                const char* const who =
                    own.under == SRC_FOLLOW ? "THIS LANE FOLLOWS ANOTHER" : "A PHRASE PLAYS THIS LANE";
                t.clear();
                t.add(who).add(". " GLYPH_KEEP " KEEPS IT AS STEPS");
                cv.text(F::kDisplay600_16, (kWall + kWide / 2) * kPx, (y + kOpen - 9) * kPx + 4, t.c_str(), kSoft,
                        Align::Center);
            } else if (own.over && !bare) {
                static const char* const kMeanwhile[kCombines] = {"YOUR STEPS REST", "PLAYS TOO", "ON YOUR HITS",
                                                                  "IN YOUR GAPS"};
                const worlds::WorldDesc* const w = worlds::find(g.worlds[own.world].type);
                const int under = y * kPx + (key ? 104 : 82);
                t.clear();
                t.add(w ? w->name : "A WORLD");
                upper(t);
                cv.text(F::kDisplay600_16, kNameX, under, t.c_str(), kName, Align::Right, 0, kNameX - 12);
                cv.text(F::kDisplay600_16, kNameX, under + 20, kMeanwhile[own.combine < kCombines ? own.combine : 0],
                        kSoft, Align::Right, 0, kNameX - 12);
            } else if (int any = 0; !bare) {
                for (int i = 0; i < own.len && !any; ++i) any = stepOf(i).on;
                if (!any)
                    cv.text(F::kDisplay600_16, (kWall + kWide / 2) * kPx, (y + kOpen / 2) * kPx - 8,
                            ui.stepSub() ? "AN EMPTY ROOM. " GLYPH_STEP " WRITES STEPS"
                                         : "AN EMPTY ROOM. HOLD " GLYPH_STEP " AND PRESS A KEY",
                            kSoft, Align::Center);
            }
            y += kOpen;
        }
    }
    void pickedNote(int i, int fl, int y0) const {
        const StepView st = stepOf(i);
        int notes[kMaxArpNotes], stairs[kMaxArpNotes];
        const int n = notesOf(i, st, notes);
        int hi = notes[n - 1], lo = notes[0];
        for (int k = arps ? stairOf(i, st, stairs) - 1 : -1; k >= 0; --k) {
            hi = stairs[k] > hi ? stairs[k] : hi;
            lo = stairs[k] < lo ? stairs[k] : lo;
        }
        Text t;
        if (cut) t.add(st.slice ? "SLICE " : "AUTO ").num(notes[0] + 1);
        else if (smp) t.sgn(st.notch);
        else if (const int m = stepPitch(pj, g, sel, st.note); m >= 0) noteName(t, m, pj);
        else stepDegree(pj, g, sel, st.note, t);
        if (rootAlone(i, st)) t.add(" ROOT ONLY");
        else if (st.chord && !smp) {
            Str<16> c;
            stepChordName(pj, g, sel, st.note, st.chord, c);
            t.ch(' ').add(c.c_str());
        }
        const int top = middle(hi, fl), under = middle(lo, fl) * kPx + 18,
                  y = top - y0 >= 18 ? top * kPx - 44
            : under < fl * kPx - 24  ? under
                                     : fl * kPx - 24;
        const int half = Canvas::measure(F::kMono600_18, t.c_str()) / 2, x = (kX + i % kCols * kEach + 7) * kPx,
                  most = (kIn + kInWide) * kPx - half - 4, least = kIn * kPx + half + 4;
        if (n > 1 && !arps) {
            const int to = (kX + i % kCols * kEach) * kPx, end = (kIn + kInWide) * kPx - 2 * half - 4;
            cv.text(F::kMono600_18, to < end ? to : end, y, t.c_str(), acc, Align::Left);
            return;
        }
        cv.text(F::kMono600_18, x > most ? most : x < least ? least : x, y, t.c_str(), acc, Align::Center);
    }
};

// The picked lane's bar, and the first step in every other room; and what they showed before.
struct Shown {
    int lane = -1, bar = 0, before = 0;
    int16_t begins[kLanes] = {}, begun[kLanes] = {};
    uint32_t since = 0;
};
}   // namespace

const Backdrop* houseBackdrop() { return views::backdropOf(core::unit::House); }

void drawStepMode(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    static Shown shown;
    House h{cv, ui, f, acc};
    h.at = stepSounding(f.tp, h.own);
    h.bar = ui.stepPage() / 2;
    h.fit();
    int16_t begins[kLanes];
    for (int l = 0; l < kLanes; ++l) begins[l] = (int16_t)(l == h.sel ? 0 : h.begins(l));
    const bool turned = shown.bar != h.bar || memcmp(begins, shown.begins, sizeof begins);
    if (shown.lane != h.sel || !h.playing() || !ui.stepMode().onMusic())
        shown.before = h.bar, shown.since = f.nowMs - kTurnMs;
    else if (turned) shown.before = shown.bar, memcpy(shown.begun, shown.begins, sizeof begins), shown.since = f.nowMs;
    shown.lane = h.sel;
    shown.bar = h.bar;
    memcpy(shown.begins, begins, sizeof begins);
    const uint32_t gone = f.nowMs - shown.since, open = f.nowMs - ui.stepMode().openedAt();
    const int top = kTop * kPx - kPx, tall = (kLanes * kThin + kOpen) * kPx;
    h.roof();
    if (open < kOpenMs) {   // another lane: names, frame and knobs at once, its lanterns from the left
        const int edge = (kIn + (int)(open * kInWide / kOpenMs)) * kPx;
        cv.pushClip(0, top, edge, tall);
        h.rooms();
        cv.popClip();
        h.bare = true;
        cv.pushClip(edge, top, kWidth - edge, tall);
        h.rooms();
        cv.popClip();
    } else if (gone >= kTurnMs) {
        h.rooms();
    } else {
        const int edge = (kIn + (int)(gone * kInWide / kTurnMs)) * kPx;
        cv.pushClip(0, top, edge, tall);
        h.rooms();
        cv.popClip();
        cv.pushClip(edge, top, kWidth - edge, tall);
        House was = h;
        was.bar = shown.before;
        was.old = shown.begun;
        was.at = -1.0f;
        was.rooms();
        cv.popClip();
    }
    h.names();
    if (const Backdrop* const sheet = views::backdropOf(kPetsSheet))
        Pets{sheet, f.moves}.draw(cv, pets::kTinyNaps, f.tp.playing, 4 * kPx, (131 + 13) * kPx);
}

}   // namespace gfx::page
