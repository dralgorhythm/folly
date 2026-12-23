#include "app/Slides.h"

#include <stdlib.h>

#include "app/ChordSound.h"
#include "app/Energy.h"
#include "app/Harmony.h"
#include "app/StepNote.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {

static constexpr uint8_t kSlideKey = (uint8_t)(kLockColour + engines::colour::SLIDE);

int slideOn(const Ground& g, const Project& pj, int lane, int i) { return lockValue(g, stepPos(lane, i), kSlideKey, pj.sounds[lane].colour[engines::colour::SLIDE]); }

float stepMs(const Project& pj, const Ground& g, int lane) {
    const uint8_t rate = ownRate(g.lanes[lane]);
    return (rate == PR_HALF ? 2.0f : rate == PR_DOUBLE ? 0.5f : 1.0f) * 60000.0f / (float)(bpmOf(pj, g) * cap::kStepsPerBeat);
}

static bool lockedOn(const Ground& g, int lane, int i) {
    int at = 0;
    for (int n = findLocks(g, stepPos(lane, i), &at); n > 0; --n) if (g.locks[at + n - 1].key == kSlideKey) return true;
    return false;
}

bool laneSlides(const Project& pj, const Ground& g, int lane) {
    const engines::EngineDesc* d = engines::find(pj.sounds[lane].engine);
    if (!d || !(d->flags & engines::kBends)) return false;
    if (pj.sounds[lane].colour[engines::colour::SLIDE] > 0) return true;
    for (int i = 0; i < g.lanes[lane].len; ++i) if (slideOn(g, pj, lane, i) > 0) return true;
    return false;
}

// The notes a lane plays through its passes as Harmony gives them: on a KEY lane degrees, on a CHORD lane tones of the chord of the step's bar
namespace {
struct Followed {
    const Project& pj;
    const Ground& g;
    const LaneHead& ln;
    const ChordPlace& place;
    int bar = INT32_MIN, root = 0, iv[kMaxChordNotes] = {};   // the bar's chord
    int led[kMaxChordNotes] = {}, nLed = 0, ledBar = INT32_MIN, ledNotch = 0;   // a CHORD lane's last voicing

    void chordOf(int b) {
        if (b == bar) return;
        bar = b;
        const Progression& p = g.prog;
        const int rate = p.rate > 0 ? p.rate : 1, turn = floorDiv(b, rate);
        const ChordSlot& s = p.slots[p.advance == ADV_WORLD ? 0 : mod(turn, clampi(p.length, 1, cap::kChordSlots))];
        const bool heard = place.degree >= 0 && (p.advance == ADV_WORLD || turn == floorDiv(place.bar, rate));
        const bool borrow = heard ? place.flags & kChordBorrow : s.flags & kSlotBorrow;
        const int scale = borrow ? parallelScale(pj.scale) : pj.scale, degree = heard ? place.degree : s.degree;
        root = chordRoot(0, scale, degree);
        diatonicChord(scale, degree, kMaxChordNotes, iv);
    }
    // Harmony::stepNotes, on step `at` of the song
    int notes(Follow f, int at, int note, int chord, int inv, int spread, int* out) {
        const int tonic = laneTonic(ln.root, pj.key), notch = ln.base + note;
        if (f == Follow::Chord) {
            chordOf(floorDiv(at, cap::kStepsPerBar));
            if (!chord) { out[0] = tonic + root + chordTone(iv, kTriad, notch); return 1; }
            const int n = stackNotes(g.prog.stack), oct = 12 * floorDiv(notch, n);   // count-ok: an octave
            if (ledBar != bar || ledNotch != notch) {
                int v[kMaxChordNotes], tones[kMaxChordNotes];
                for (int k = 0; k < kMaxChordNotes; ++k) tones[k] = iv[k];
                if (g.prog.stack == STACK_NINTH) easeNinth(tones);
                nLed = voiceLead(led, nLed, tonic + root + oct, tones, n, tonic + oct, tonic + oct + 19, v);
                for (int k = 0; k < nLed; ++k) led[k] = v[k];
                ledBar = bar;
                ledNotch = notch;
            }
            for (int k = 0; k < nLed; ++k) out[k] = led[k];
            spreadVoicing(out, nLed, g.prog.spread);
            return nLed;
        }
        const int low = degreeNote(tonic, pj.scale, notch), n = kChords[chord].count;
        if (n < kTriad) return chordNotes(low, chord, inv, spread, out);
        int tones[kMaxChordNotes];
        diatonicChord(pj.scale, notch, n, tones);
        if (n == kMaxChordNotes && !g.flatNinths) easeNinth(tones);
        return voiceChord(low, tones, n, inv, spread, out);
    }
};
}  // namespace

void slidesOf(const Project& pj, const Ground& g, const SampleLib& lib, int lane, const ChordPlace& chords, bool fill, int energy, int first, int n, NoteSlide out[][kMaxChordNotes]) {
    for (int c = 0; c < n; ++c) for (int k = 0; k < kMaxChordNotes; ++k) out[c][k] = NoteSlide();
    const LaneHead& ln = g.lanes[lane];
    const Sound& s = pj.sounds[lane];
    if (!ln.len || !laneSlides(pj, g, lane) || !playsOwnSteps(ln) || ln.arp.mode) return;
    struct Held {
        int start, end;             // when it was struck or slid into, and when its GATE lets it go
        int midi, seen;             // its pitch, and where that is drawn
        float from; int over;       // on its way from this place for so long; 0: it is there
        NoteSlide* shown;           // the note of the pass on show that it is
    } held[cap::kLaneVoices];
    int nHeld = 0;
    const auto drop = [&](int k) { for (--nHeld; k < nHeld; ++k) held[k] = held[k + 1]; };
    const int most = clampi(s.voices, 1, cap::kLaneVoices);
    const float unitsPerMs = (float)kSlideUnits / stepMs(pj, g, lane);
    const auto sounds = [&](int i) {
        const StepCore& st = stepAt(g, lane, i);
        return stepPlays(g, lane, i, fill) && !belowWindow(st, energy) && !aboveWindow(st, energy) && condPlays(st.cond, energy);
    };
    const Follow f = Harmony::followOf(ln, s.role);
    const uint8_t rate = ownRate(ln);
    Followed tones{pj, g, ln, chords};
    constexpr int kShown = 2, kLaps = kShown + 2;   // the lane twice, to be where it is when it comes round, the pass that is shown, and the one its last notes go on into
    const auto songStep = [&](int lap, int i) {
        const int own = (lap - kShown) * ln.len + i;
        return chords.first + (rate == PR_HALF ? 2 * own : rate == PR_DOUBLE ? floorDiv(own, 2) : own);
    };
    const auto chordOf = [&](int i) { return clampi(lockValue(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), 0), 0, kChordCount - 1); };
    if (f == Follow::Chord) {   // a chord is voiced from the one before it, so from the round of the progression before this one (or as far back as matters)
        constexpr int kFar = 16;   // count-ok: bars
        const int round = clampi(clampi(g.prog.length, 1, cap::kChordSlots) * (g.prog.rate > 0 ? g.prog.rate : 1), 1, kFar), from = (floorDiv(floorDiv(chords.first, cap::kStepsPerBar), round) - 1) * round * cap::kStepsPerBar;
        int lap = 0, led[kMaxChordNotes];
        while (songStep(lap, 0) > from) --lap;
        for (; lap < 0; ++lap) for (int i = 0; i < ln.len; ++i)
            if (chordOf(i) && songStep(lap, i) >= from && sounds(i)) tones.notes(f, songStep(lap, i), stepAt(g, lane, i).note, chordOf(i), 0, 0, led);
    }
    for (int lap = 0; lap < kLaps; ++lap) for (int i = 0; i < ln.len; ++i) {
        if (!sounds(i)) continue;
        const StepCore& st = stepAt(g, lane, i);
        int locks0 = 0, midi[kMaxChordNotes], seen[kMaxChordNotes], notes = 1, drawn = 1;
        const int pos = stepPos(lane, i), nLocks = findLocks(g, pos, &locks0), inv = lockValue(g, pos, lockKeyOfStep(LS_INV), 0), spread = lockValue(g, pos, lockKeyOfStep(LS_SPREAD), 0);
        int chord = chordOf(i);
        if (rootOnly(s, lib, &g.locks[locks0], nLocks) != RootOnly::No || takesChord(s, &g.locks[locks0], nLocks)) chord = 0;
        seen[0] = drawnPitch(pj, ln, st.note);
        if (chord) {
            drawn = chordNotes(ln.root + st.note, chord, inv, spread, seen);
            for (int k = 0; k < drawn; ++k) seen[k] = clampi(scaleNote(seen[k], pj.key, pj.scale), 0, 127);
        }
        if (f == Follow::Free) { notes = drawn; for (int k = 0; k < notes; ++k) midi[k] = seen[k]; }
        else notes = tones.notes(f, songStep(lap, i), st.note, chord, inv, spread, midi);
        const int hits = ratchet(st), share = kSlideUnits / hits, gate = gateLen(st.gate) * cap::kTicksPerStep;
        // a step before its line starts while the step before it still holds its locks (Sequencer::play lets go of them at the line)
        const int micro = rate == PR_DOUBLE ? st.micro / 2 * 2 : st.micro;   // (whole ticks: Sequencer::speedLane)
        const int by = micro < 0 && !lockedOn(g, lane, i) ? (i + ln.len - 1) % ln.len : i;
        const int ms = slideOn(g, pj, lane, by != i && sounds(by) ? by : i);
        for (int h = 0; h < hits; ++h) {
            const int at = (lap * ln.len + i) * kSlideUnits + micro * kGatePerStep + h * share;
            for (int k = nHeld - 1; k >= 0; --k) if (held[k].end < at) drop(k);   // (one that ends as this starts is still there: Instrument::kTouch)
            for (int k = 0; k < notes; ++k) {
                NoteSlide* const shown = lap == kShown && i >= first && i < first + n && h == 0 ? &out[i - first][k] : nullptr;
                int near = -1, same = -1;
                for (int j = 0; ms > 0 && j < nHeld; ++j) {
                    if (at - held[j].start < kGatePerStep) continue;   // under a tick: another note of its own chord
                    if (held[j].midi == midi[k]) same = j;
                    if (near < 0 || abs(held[j].midi - midi[k]) < abs(held[near].midi - midi[k])) near = j;
                }
                Held to{at, at + (hits > 1 && gate > share ? share : gate), midi[k], seen[k < drawn ? k : drawn - 1], 0.0f, 0, shown};
                if (same >= 0) { drop(same); near = -1; }   // its own pitch again: struck
                if (near >= 0) {
                    const Held& was = held[near];
                    to.from = was.over ? was.from + ((float)was.seen - was.from) * slidePart((float)(at - was.start) / (float)was.over) : (float)was.seen;
                    to.over = (int)((float)ms * unitsPerMs) + 1;
                    if (was.shown) was.shown->until = at - was.start;
                    if (shown) { shown->on = true; shown->from = to.from; }
                    drop(near);
                }
                while (nHeld >= most) drop(0);   // (the oldest first)
                held[nHeld++] = to;
            }
        }
    }
}

}  // namespace app
