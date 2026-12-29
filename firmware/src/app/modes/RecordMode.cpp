#include "app/modes/RecordMode.h"

#include <math.h>
#include <string.h>

#include "app/Panel.h"
#include "app/Toasts.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {

void RecordMode::bindings(Bind b[8]) const {
    setBind(b, 0, RecSource);
    setBind(b, 1, BD::RecGain);
    setBind(b, 2, BD::RecCapture);
    setBind(b, 3, BD::RecThreshold);
    setBind(b, 4, BD::RecChannel);
    setBind(b, 5, BD::RecMonitor);
    setBind(b, 6, BD::RecStop);
    setBind(b, 7, BD::RecBars);
}

bool RecordMode::describe(const Bind& bd, int, Cell& c) const {
    const RecSettings& rs = p_.recSession().settings();
    switch (bd.id) {
        case RecSource:
            c.label.add("HEARS");
            c.value.add(rs.source ? "FOLLY" : "LINE IN");
            return true;
        default: return false;
    }
}

bool RecordMode::apply(const Bind& bd, int d) {
    RecordSession& rec = p_.recSession();
    const int sg = signOf(d);
    switch (bd.id) {
        case RecSource:
            if (rec.status().state != REC_TAKING && rec.status().state != REC_ARMED) {
                rec.settings().source = sg > 0 ? 1 : 0;
                rec.listen(true);
            }
            return true;
        default: return false;
    }
}

bool RecordMode::key(Key k) {
    switch (k) {
        case Key::Rec: {
            Toast said;
            pace(said);
        }
            if (const Toast m = p_.recSession().key(p_.samples().count); m != Toast::None) p_.say(m);
            return true;
        case Key::Ok: keepTake(true); return true;
        case Key::Add:
            if (p_.ps.shift || !engines::find(core::unit::Live)) return true;
            last();
            return true;
        case Key::Left:
        case Key::Right: return p_.recSession().move(k == Key::Right ? 1 : -1);
        case Key::Mute: return true;   // a slip of the finger must not change the project
        case Key::Clear:
            if (p_.ps.shift) return false;
            if (p_.recSession().discard()) p_.say(Toast::TakeDropped);
            return true;
        default: return false;
    }
}

bool RecordMode::pace(Toast& say) {
    RecordSession& rec = p_.recSession();
    const Transport& tp = p_.transport();
    const int bars = kRecBars[rec.settings().bars], bpm = tempoHeard(p_.project(), tp, p_.pattern().bpm);
    if (rec.status().state != REC_TAKING) {
        if (rec.status().state != REC_DONE) in_ = 0;
    } else if (rec.settings().source)
        for (int l = 0; l < cap::kLanes; ++l)
            if (p_.activeVoices(l) && !laneMuted(p_.project(), tp, l)) in_ = (uint16_t)(in_ | 1u << l);
    if (rec.status().state == REC_ARMED) swing_ = (uint8_t)(tp.clockExt ? 0 : swingOf(p_.project(), p_.pattern()));
    // an outside clock's tempo wavers
    say = rec.pace(tp.playing && bpm ? (uint32_t)((uint64_t)rec.status().rate * 60 * bars * cap::kStepsPerBar /
                                                  cap::kStepsPerBeat / bpm)
                                     : 0,
                   tp.clockExt ? 0.02f : 0.0f);
    return say != Toast::None;
}

void RecordMode::last() {
    if (const Toast m = p_.recSession().last(p_.samples().count); m != Toast::None) {
        p_.say(m);
        return;
    }
    in_ = 0;   // it is of the line alone
    swing_ = (uint8_t)(p_.transport().clockExt ? 0 : swingOf(p_.project(), p_.pattern()));
}

bool RecordMode::undo() {
    if (!p_.recSession().ofLast() || !p_.recSession().discard()) return false;
    p_.say(Toast::TakeDropped);
    return true;
}

// A fresh sampler gives a sample at kFreshDb, and MAIN takes its part again.
static constexpr float kFreshDb = -11.4f;
static void asLoudAsHeard(const Project& pj, Sound& s) {
    int16_t& level = s.colour[engines::colour::LEVEL];
    if (level <= -600) return;
    const int main = pj.master < 1 ? 1 : pj.master;
    const int whole = -(int)(10.0f * (kFreshDb + 20.0f * log10f((float)main / 127.0f * 0.7f)));
    s.trim = (int16_t)clampi(whole - level, lim::kTrim.lo, lim::kTrim.hi);
    if (whole - s.trim > level) level = (int16_t)clampi(whole - s.trim, -600, 60);
}

// noinline: a whole Sound must not lie on the stack under what keepTake goes on to (tools/stack_check.py).
__attribute__((noinline)) static void plainUnder(Sound& s) {
    Sound plain;
    makeSound(plain, core::unit::Sampler, engines::paramsOf);
    memcpy(s.colour, plain.colour, sizeof s.colour);
    memcpy(s.movers, plain.movers, sizeof s.movers);
    s.slots = plain.slots;
}

// The lane plays the take, sample `n`: all of it under one hold. False: a song or a kit landed since `landed` was read,
// and nothing is written. noinline: as plainUnder
__attribute__((noinline)) bool RecordMode::takesLane(int li, int n, int bars, SliceMap* m, uint32_t landed, int& muted,
                                                     int& last) {
    Sound to = p_.project().sounds[li];
    // in bars, the old sample's start, pitch or filter would put it out of time
    const bool fresh = bars || !p_.isSamplerPart(li);
    if (fresh) {
        p_.startOf(to, core::unit::Sampler);
        p_.soundTurns(li, core::unit::Sampler);
    }
    const AudioHold hold(p_.engine());
    if (p_.transport().soundsLanded() != landed) return false;
    if (fresh) p_.soundComes(li, to);
    const int was = p_.laneSample(li);
    p_.setLaneSample(li, n);
    p_.sampleGivesRole(li, was);
    if (m) {
        memset(m, 0, sizeof *m);
        m->sample = (int16_t)n;
        m->s[0].flags = (uint8_t)(swing_ << kSliceSwing);
    }
    Sound& s = p_.project().sounds[li];
    if (bars) {   // the old effects, sends and movers would change the take
        plainUnder(s);
        p_.transport().cards.leaveLane(li);
        for (Ground& g : p_.project().grounds) {   // and so would the notes under it, or a World
            p_.emptyLane(g, li);
            g.lanes[li].lean = 0;
            g.lanes[li].accent = 0;
            setRide(g.lanes[li], 0);
        }
        const uint16_t in = (uint16_t)(in_ & ~(1u << li));   // they would play it a second time
        for (int l = 0; l < cap::kLanes; ++l)
            if ((in >> l & 1) != 0 ? !laneMuted(p_.project(), p_.transport(), l)
                                   : l == li && laneMuted(p_.project(), p_.transport(), l)) {
                handFlipsMute(p_.project(), p_.transport(), l);
                if (l != li) ++muted, last = l;
            }
    }
    asLoudAsHeard(p_.project(), s);
    if (bars) {
        p_.pageValue(PG_SLC, SLC_MODE) = SLICE_SYNC;
        for (int i = 0; i < kSliceBeatChoices; ++i)
            if (kSliceBeats[i] == bars * cap::kStepsPerBar / cap::kStepsPerBeat)
                p_.pageValue(PG_SLC, SLC_BEATS) = (int16_t)i;
    }
    return true;
}

void RecordMode::keepTake(bool toLane) {
    int n;
    p_.recSession().refresh();
    int bars = p_.recSession().status().bars;
    if (!p_.recSession().keep(n)) return;
    if (n < 0) {
        p_.say(Toast::TakeNotKept);
        return;
    }
    const char* name = p_.samples().items[n].name;
    const int li = p_.curLaneIndex();
    int muted = 0, last = 0;
    const uint32_t landed = p_.transport().soundsLanded();
    SliceMap* const m = bars && toLane && n >= 0 ? sliceMapFor(p_.project(), n) : nullptr;
    const bool full = toLane && bars && !m;
    if (full) bars = 0;   // every slice map is in use: it can't follow the song
    if (toLane) toLane = takesLane(li, n, bars, m, landed, muted, last);
    // before the song is kept: a map with no slices is written without its swing
    if (bars && toLane) p_.refreshSlices();
    if (const ToastMsg why = p_.recSession().saveNote()) p_.say(why);
    else if (full) p_.say(Toast::MostSamplesCut, kSliceMaps);
    else if (toLane) {
        p_.say(Toast::ToLane, name, li + 1);
        if (muted)
            p_.toasts().then(muted > 1 ? ToastMsg{Toast::LanesMuted, muted} : ToastMsg{Toast::LaneMuted, last + 1});
    } else p_.say(Toast::TakeKept, name);
}

void RecordMode::leave() {
    const bool waited = p_.recSession().status().state == REC_ARMED;
    if (p_.recSession().leaving()) keepTake(false);   // never lost by walking off
    else if (waited) p_.say(Toast::RecDisarmed);
    p_.recSession().listen(false);
}

}   // namespace app
