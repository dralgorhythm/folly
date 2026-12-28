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

int slideOn(const Ground& g, const Project& pj, int lane, int i) {
    return lockValue(g, stepPos(lane, i), kSlideKey, pj.sounds[lane].colour[engines::colour::SLIDE]);
}

float stepMs(const Project& pj, const Ground& g, int lane) {
    const uint8_t rate = ownRate(g.lanes[lane]);
    return (rate == PR_HALF         ? 2.0f
                : rate == PR_DOUBLE ? 0.5f
                                    : 1.0f) *
        60000.0f / (float)(bpmOf(pj, g) * cap::kStepsPerBeat);
}

static bool lockedOn(const Ground& g, int lane, int i) {
    int at = 0;
    for (int n = findLocks(g, stepPos(lane, i), &at); n > 0; --n)
        if (g.locks[at + n - 1].key == kSlideKey) return true;
    return false;
}

bool laneSlides(const Project& pj, const Ground& g, int lane) {
    const engines::EngineDesc* d = engines::find(pj.sounds[lane].engine);
    if (!d || !(d->flags & engines::kBends)) return false;
    if (pj.sounds[lane].colour[engines::colour::SLIDE] > 0) return true;
    for (int i = 0; i < g.lanes[lane].len; ++i)
        if (slideOn(g, pj, lane, i) > 0) return true;
    return false;
}

void slidesOf(const Project& pj, const Ground& g, const SampleLib& lib, int lane, const ChordPlace& chords, bool fill,
              int energy, int first, int n, NoteSlide out[][kMaxChordNotes]) {
    for (int c = 0; c < n; ++c)
        for (int k = 0; k < kMaxChordNotes; ++k) out[c][k] = NoteSlide();
    const LaneHead& ln = g.lanes[lane];
    const Sound& s = pj.sounds[lane];
    if (!ln.len || !laneSlides(pj, g, lane) || !playsOwnSteps(ln) || ln.arp.mode) return;
    struct Held {
        int start, end;
        int midi, seen;   // its pitch, and where that is drawn
        float from;
        int over;   // on its way from this place for so long; 0: it is there
        NoteSlide* shown;   // the note of the pass on show that it is
    } held[cap::kLaneVoices];
    int nHeld = 0;
    const auto drop = [&](int k) {
        for (--nHeld; k < nHeld; ++k) held[k] = held[k + 1];
    };
    const int most = clampi(s.voices, 1, cap::kLaneVoices);
    const float unitsPerMs = (float)kSlideUnits / stepMs(pj, g, lane);
    const auto sounds = [&](int i) {
        const StepCore& st = stepAt(g, lane, i);
        return stepPlays(g, lane, i, fill) && !belowWindow(st, energy) && !aboveWindow(st, energy) &&
            condPlays(st.cond, energy);
    };
    const lens::Lane lensOn = laneLens(pj, ln, lane);
    const Follow f = gridOf(lensOn.lens);
    const uint8_t rate = ownRate(ln);
    LaneNotes tones(pj, g, ln, chords);
    // the lane twice, to be where it is when it comes round, the pass that is shown, and the one its last notes go on
    // into
    constexpr int kShown = 2, kLaps = kShown + 2;
    const auto songStep = [&](int lap, int i) {
        const int own = (lap - kShown) * ln.len + i;
        return chords.first + (rate == PR_HALF ? 2 * own : rate == PR_DOUBLE ? floorDiv(own, 2) : own);
    };
    const auto chordOf = [&](int i) {
        return clampi(lockValue(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), 0), 0, kChordCount - 1);
    };
    // a chord is voiced from the one before it, so from the round of the progression before this one
    if (f == Follow::Chord) {
        constexpr int kFar = 16;   // bars
        const int round = clampi((progSteps(g.prog) + cap::kStepsPerBar - 1) / cap::kStepsPerBar, 1, kFar),
                  from = (floorDiv(floorDiv(chords.first, cap::kStepsPerBar), round) - 1) * round * cap::kStepsPerBar;
        int lap = 0, led[kMaxChordNotes];
        while (songStep(lap, 0) > from) --lap;
        for (; lap < 0; ++lap)
            for (int i = 0; i < ln.len; ++i)
                if (chordOf(i) && songStep(lap, i) >= from && sounds(i))
                    tones.at(lensOn, songStep(lap, i), ownNote(g, lane, stepAt(g, lane, i)).sp, chordOf(i), 0, 0, led);
    }
    for (int lap = 0; lap < kLaps; ++lap)
        for (int i = 0; i < ln.len; ++i) {
            if (!sounds(i)) continue;
            const StepCore& st = stepAt(g, lane, i);
            int locks0 = 0, midi[kMaxChordNotes], seen[kMaxChordNotes], notes, drawn;
            const int pos = stepPos(lane, i), nLocks = findLocks(g, pos, &locks0),
                      inv = lockValue(g, pos, lockKeyOfStep(LS_INV), 0),
                      spread = lockValue(g, pos, lockKeyOfStep(LS_SPREAD), 0);
            int chord = chordOf(i);
            if (rootOnly(s, lib, &g.locks[locks0], nLocks) != RootOnly::No || takesChord(s, &g.locks[locks0], nLocks))
                chord = 0;
            const LaneNote own = ownNote(g, lane, st);
            drawn = drawnNotes(pj, g, lane, own, chord, inv, spread, seen);
            // no chord is asked: it sounds where it is drawn
            if (f == Follow::Free && lensOn.lens != Follow::ToChord) {
                notes = drawn;
                for (int k = 0; k < notes; ++k) midi[k] = seen[k];
            } else notes = tones.at(lensOn, songStep(lap, i), own.sp, chord, inv, spread, midi);
            const int hits = ratchet(st), share = kSlideUnits / hits, gate = gateLen(st.gate) * cap::kTicksPerStep;
            // a step before its line starts while the step before it still holds its locks (Sequencer::play lets go of
            // them at the line)
            const int micro = rate == PR_DOUBLE ? st.micro / 2 * 2 : st.micro;   // whole ticks: Sequencer::speedLane
            const int by = micro < 0 && !lockedOn(g, lane, i) ? (i + ln.len - 1) % ln.len : i;
            const int ms = slideOn(g, pj, lane, by != i && sounds(by) ? by : i);
            for (int h = 0; h < hits; ++h) {
                const int at = (lap * ln.len + i) * kSlideUnits + micro * kGatePerStep + h * share;
                for (int k = nHeld - 1; k >= 0; --k)
                    if (held[k].end < at) drop(k);
                for (int k = 0; k < notes; ++k) {
                    NoteSlide* const shown =
                        lap == kShown && i >= first && i < first + n && h == 0 ? &out[i - first][k] : nullptr;
                    int near = -1, same = -1;
                    for (int j = 0; ms > 0 && j < nHeld; ++j) {
                        if (at - held[j].start < kGatePerStep)
                            continue;   // under a tick: another note of its own chord
                        if (held[j].midi == midi[k]) same = j;
                        if (near < 0 || abs(held[j].midi - midi[k]) < abs(held[near].midi - midi[k])) near = j;
                    }
                    Held to{at,      at + (hits > 1 && gate > share ? share : gate),
                            midi[k], seen[k < drawn ? k : drawn - 1],
                            0.0f,    0,
                            shown};
                    if (same >= 0) {
                        drop(same);
                        near = -1;
                    }
                    if (near >= 0) {
                        const Held& was = held[near];
                        to.from = was.over ? was.from +
                                ((float)was.seen - was.from) * slidePart((float)(at - was.start) / (float)was.over)
                                           : (float)was.seen;
                        to.over = (int)((float)ms * unitsPerMs) + 1;
                        if (was.shown) was.shown->until = at - was.start;
                        if (shown) {
                            shown->on = true;
                            shown->from = to.from;
                        }
                        drop(near);
                    }
                    while (nHeld >= most) drop(0);
                    held[nHeld++] = to;
                }
            }
        }
}

}   // namespace app
