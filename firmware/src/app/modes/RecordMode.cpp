#include "app/modes/RecordMode.h"

#include <math.h>
#include <string.h>

#include "app/Panel.h"
#include "app/Toasts.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {

void RecordMode::bindings(Bind b[8]) const {
    setBind(b, 0, RecSource); setBind(b, 1, BD::RecGain); setBind(b, 2, BD::RecCapture); setBind(b, 3, BD::RecThreshold);
    setBind(b, 4, BD::RecChannel); setBind(b, 5, BD::RecMonitor); setBind(b, 6, BD::RecStop); setBind(b, 7, BD::RecBars);
}

bool RecordMode::describe(const Bind& bd, int, Cell& c) const {
    const RecSettings& rs = p_.recSession().settings();
    switch (bd.id) {
        case RecSource: c.label.add("HEARS"); c.value.add(rs.source ? "FOLLY" : "LINE IN"); return true;
        default: return false;
    }
}

bool RecordMode::apply(const Bind& bd, int d) {
    RecordSession& rec = p_.recSession();
    const int sg = signOf(d);
    switch (bd.id) {
        case RecSource: if (rec.status().state != REC_TAKING && rec.status().state != REC_ARMED) { rec.settings().source = sg > 0 ? 1 : 0; rec.listen(true); } return true;
        default: return false;
    }
}

bool RecordMode::key(Key k) {
    switch (k) {
        case Key::Rec: pace(); if (const Toast m = p_.recSession().key(p_.samples().count); m != Toast::None) p_.say(m); return true;   // start, stop, or start over
        case Key::Ok: keepTake(true); return true;
        case Key::Add: case Key::Mute: return true;   // they act on the lane: nothing here should change the project by a slip of the finger
        case Key::Clear:
            if (p_.ps.shift) return false;             // (SHIFT + CLEAR says where UNDO is: the same everywhere)
            if (p_.recSession().discard()) p_.say(Toast::TakeDropped);
            return true;
        default: return false;
    }
}

void RecordMode::pace() {
    const int bars = kRecBars[p_.recSession().settings().bars], bpm = tempoHeard(p_.project(), p_.transport(), p_.pattern().bpm);
    p_.recSession().pace(p_.transport().playing && bpm ? (uint32_t)((uint64_t)p_.recSession().status().rate * 60 * bars * cap::kStepsPerBar / cap::kStepsPerBeat / bpm) : 0);
}

// The trim that brings a take back as loud as it was heard: a sampler that is fresh gives a sample at kFreshDb, and MAIN takes its part again.
static constexpr float kFreshDb = -11.4f;
static void asLoudAsHeard(const Project& pj, Sound& s) {
    int16_t& level = s.colour[engines::colour::LEVEL];
    if (level <= -600) return;   // (off is off)
    const int main = pj.master < 1 ? 1 : pj.master;
    const int whole = -(int)(10.0f * (kFreshDb + 20.0f * log10f((float)main / 127.0f * 0.7f)));
    s.trim = (int16_t)clampi(whole - level, lim::kTrim.lo, lim::kTrim.hi);
    if (whole - s.trim > level) level = (int16_t)clampi(whole - s.trim, -600, 60);   // (a lane that was far down)
}

void RecordMode::keepTake(bool toLane) {
    int n;
    p_.recSession().refresh();
    const int bars = p_.recSession().status().bars;
    if (!p_.recSession().keep(n)) return;
    if (n < 0) { p_.say(Toast::TakeNotKept); return; }
    const char* name = p_.samples().items[n].name;
    const int li = p_.curLaneIndex();
    if (toLane) {   // three bars, as the screen says: a lane with a synth on it becomes a sampler (UNDO brings the synth back)
        if (bars || !p_.isSamplerPart(li)) p_.switchEngine(li, core::unit::Sampler);   // (in bars: a start, a pitch or a filter of the sample before would put it out of time)
        const int was = p_.laneSample(li);
        p_.setLaneSample(li, n);
        p_.sampleGivesRole(li, was);
        const AudioHold hold(p_.engine());
        Sound& s = p_.project().sounds[li];
        if (bars) {   // as it went round: the lane is the take's now. The effects, sends and movers of the sound before would change it
            Sound plain;
            makeSound(plain, core::unit::Sampler, engines::paramsOf);
            memcpy(s.colour, plain.colour, sizeof s.colour);
            memcpy(s.movers, plain.movers, sizeof s.movers);
            s.slots = plain.slots;
            for (Ground& g : p_.project().grounds) {   // (... and so would the notes and velocities under it, or a World)
                p_.emptyLane(g, li);
                g.lanes[li].lean = 0;
            }
        }
        asLoudAsHeard(p_.project(), s);
        if (bars) {   // ... on the song's clock
            if (SliceMap* m = sliceMapFor(p_.project(), n)) {   // (cut in a moment: Ui::refreshSlices)
                memset(m, 0, sizeof *m);
                m->sample = (int16_t)n;
                m->s[0].flags = SLICE_SWUNG;
            }
            p_.pageValue(PG_SLC, SLC_MODE) = SLICE_SYNC;
            for (int i = 0; i < kSliceBeatChoices; ++i)
                if (kSliceBeats[i] == bars * cap::kStepsPerBar / cap::kStepsPerBeat) p_.pageValue(PG_SLC, SLC_BEATS) = (int16_t)i;
        }
    }
    if (const ToastMsg why = p_.recSession().saveNote()) p_.say(why);   // (kept in memory, not on the card: that matters more than where)
    else if (toLane) p_.say(Toast::ToLane, name, li + 1);
    else p_.say(Toast::TakeKept, name);
}

void RecordMode::leave() {
    if (p_.recSession().leaving()) keepTake(false);   // a take is never lost by walking off
    p_.recSession().listen(false);
}

}  // namespace app
