#include "app/modes/RecordMode.h"

#include <math.h>
#include <string.h>

#include "app/Panel.h"
#include "app/Spread.h"
#include "app/Toasts.h"
#include "engines/ColourParams.h"
#include "engines/Live.h"
#include "engines/Registry.h"

namespace app {

static constexpr int kLeastDb = -60, kMostDb = -6;

void RecordMode::bindings(Bind b[8]) const {
    setBind(b, 0, RecSource);
    setBind(b, 1, BD::RecGain);
    setBind(b, 2, RecMakes);
    setBind(b, 3, RecLimit);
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
            if (const int lane = heardLane()) c.value.add("LANE ").num(lane);
            else c.value.add(rs.source == REC_FOLLY ? "FOLLY" : "LINE IN");
            return true;
        case RecMakes:
            c.label.add("MAKES");
            c.value.add(rs.three ? "3 LANES" : "ONE LANE");
            c.idle = p_.recSession().status().state == REC_IDLE ? !rs.need : !barsNow();
            c.dis = barsNow() > Spread::kBarsMost;
            if (c.dis) c.why = Toast::NoRoomForBars;
            return true;
        case RecLimit:
            c.label.add("THRESHOLD");
            if (rs.autoCapture) c.value.num(rs.thresholdDb).add(" dB");
            else c.value.add("BY HAND");
            c.bar = rs.autoCapture ? (float)(rs.thresholdDb - kLeastDb) / (float)(kMostDb - kLeastDb) : 0.0f;
            c.dis = rs.need != 0;
            if (c.dis) c.why = Toast::BarsDoIt;
            return true;
        default: return false;
    }
}

bool RecordMode::apply(const Bind& bd, int d) {
    RecordSession& rec = p_.recSession();
    const int sg = signOf(d);
    switch (bd.id) {
        case RecSource:
            if (rec.status().state == REC_TAKING || rec.status().state == REC_ARMED) return true;
            hearsMore(d);
            rec.listen(true);
            return true;
        case RecMakes: rec.settings().three = sg > 0; return true;
        case RecLimit: {   // BY HAND lies under the lowest one; AUTO STOP has its own again there
            RecSettings& s = rec.settings();
            const int to = clampi((s.autoCapture ? s.thresholdDb : kLeastDb - 1) + d, kLeastDb - 1, kMostDb);
            s.autoCapture = to >= kLeastDb;
            s.thresholdDb = s.autoCapture ? (int8_t)to : RecSettings().thresholdDb;
            return true;
        }
        default: return false;
    }
}

bool hearsLane(const Project& pj, int lane) {
    const auto* const e = engines::find(pj.sounds[lane].engine);
    return !e || !(e->flags & engines::kReadsStrip);
}

int hearsTurned(const Project& pj, int at, int by, int top) {
    const int dir = signOf(by);
    for (int n = by * dir; n > 0; --n) {
        int to = at + dir;
        while (to > 0 && to <= cap::kLanes && !hearsLane(pj, to - 1)) to += dir;
        if (to < 0 || to > top) break;
        at = to;
    }
    return at;
}

// LINE IN, the lanes, and FOLLY last. FOLLY is for one take: Folly goes on listening to what it did before the turn.
void RecordMode::hearsMore(int by) {
    constexpr uint32_t kOneTurnMs = 1500;
    constexpr int kFolly = cap::kLanes + 1;
    RecSettings& s = p_.recSession().settings();
    uint8_t& hears = p_.project().hears;
    const uint32_t now = p_.clock().nowMs();
    if (now - turnedMs_ > kOneTurnMs) before_ = hears;
    turnedMs_ = now;
    const int at = hearsTurned(p_.project(), s.source == REC_FOLLY ? kFolly : hears, by, kFolly);
    s.source = at == kFolly ? REC_FOLLY : at ? REC_LANE : REC_LINE;
    hears = at == kFolly ? before_ : (uint8_t)at;
}

bool RecordMode::key(Key k) {
    if (k != Key::Rec && k != Key::Add && k != Key::Clear) p_.recSession().forget();
    switch (k) {
        case Key::Rec: {
            Toast said;
            pace(said);
        }
            if (const Toast m = p_.recSession().key(p_.samples().count); m != Toast::None) p_.say(m);
            return true;
        case Key::Ok: keepTake(true); return true;
        case Key::Add:
            if (p_.ps.shift) return true;
            last();
            return true;
        case Key::Left:
        case Key::Right: return p_.recSession().move(k == Key::Right ? 1 : -1);
        case Key::Mute: return true;   // a slip of the finger must not change the project
        case Key::Clear:
            if (p_.ps.shift) return false;
            {
                bool dropped;
                const Toast asks = p_.recSession().drop(dropped);
                if (dropped || asks != Toast::None) p_.say(dropped ? Toast::TakeDropped : asks);
            }
            return true;
        default: return false;
    }
}

int RecordMode::heardLane() const { return p_.recSession().settings().source == REC_LANE ? p_.project().hears : 0; }

// A lane that plays what comes in as it comes in
static bool letsHear(const Project& pj, const Transport& tp) {
    for (int l = 0; l < cap::kLanes; ++l)
        if ((tp.staysOpen & ~tp.shut) >> l & 1 && pj.sounds[l].params[engines::live::WHEN] == engines::live::NOW &&
            !laneMuted(pj, tp, l))
            return true;
    return false;
}

bool RecordMode::pace(Toast& say) {
    RecordSession& rec = p_.recSession();
    const Transport& tp = p_.transport();
    const int bars = kRecBars[rec.settings().bars], bpm = tempoHeard(p_.project(), tp, p_.pattern().bpm);
    const uint8_t hears = p_.project().hears, state = rec.status().state;
    if (RecSettings& s = rec.settings(); s.source != REC_FOLLY && state != REC_TAKING && state != REC_ARMED &&
        s.source != (hears ? REC_LANE : REC_LINE)) {   // another song
        s.source = hears ? REC_LANE : REC_LINE;
        if (p_.ps.mode == Mode::Record) rec.listen(true);
    }
    if (const bool open = p_.ps.mode == Mode::Record && !hears && letsHear(p_.project(), tp);
        open != (rec.settings().laneOpen != 0)) {
        rec.settings().laneOpen = open;
        if (p_.ps.mode == Mode::Record) rec.listen(true);
    }
    if (rec.status().state != REC_TAKING) {
        if (rec.status().state != REC_DONE) in_ = 0;
    } else if (rec.settings().source == REC_LANE) in_ = hears ? (uint16_t)(1u << (hears - 1)) : 0;
    else if (rec.settings().source)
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
    const int of = p_.recSession().status().lane;   // HEARS may have been turned since
    in_ = of >= 0 ? (uint16_t)(1u << of) : 0;
    swing_ = (uint8_t)(p_.transport().clockExt ? 0 : swingOf(p_.project(), p_.pattern()));
}

bool RecordMode::undo() {
    if (!p_.recSession().ofLast() || !p_.recSession().discard()) return false;
    p_.say(Toast::TakeDropped);
    return true;
}

// A fresh sampler gives a sample at kFreshDb, and MAIN takes its part again.
static constexpr float kFreshDb = -11.4f;
// `of`: the lane the take is of (-1: none). It was taken before that lane's faders and MAIN.
static int wholeOf(const Project& pj, int of) {
    if (of >= 0) {
        const Sound& s = pj.sounds[of];
        const int level = s.colour[engines::colour::LEVEL];
        const int own = s.engine == core::unit::Sampler ? s.params[PG_GLOB * kParamsPerPage] : 127;   // its MASTER
        return -(int)(10.0f * kFreshDb) + (level > -600 ? level + s.trim : 0) +
            (int)lroundf(200.0f * log10f((float)(own < 1 ? 1 : own) / 127.0f));
    }
    const int main = pj.master < 1 ? 1 : pj.master;
    return -(int)(10.0f * (kFreshDb + 20.0f * log10f((float)main / 127.0f * 0.7f)));
}

static void asLoudAsHeard(int whole, Sound& s) {
    int16_t& level = s.colour[engines::colour::LEVEL];
    if (level <= -600) return;
    s.trim = (int16_t)clampi(whole - level, lim::kTrim.lo, lim::kTrim.hi);
    if (whole - s.trim > level) level = (int16_t)clampi(whole - s.trim, -600, 60);
}

// The VOICE TUNE of a lane that plays what comes in: lane `first`'s, or the first one's that is heard. kNoUnit: none
static fx::lane::Record tuneOfLive(const Project& pj, const Transport& tp, int first) {
    for (int k = -1; k < cap::kLanes; ++k) {
        const int l = k < 0 ? first : k;
        if (pj.sounds[l].engine != core::unit::Live || (k >= 0 && laneMuted(pj, tp, l))) continue;
        for (const fx::lane::Record& r : pj.sounds[l].slots.rec)
            if (r.effect == core::unit::LaneVoiceTune) return r;
    }
    return {core::kNoUnit, {}};
}

// The take is the bare voice, so it can be tuned another way later
static void tunedAsHeard(const fx::lane::Record& tune, Project& pj, int lane) {
    if (tune.effect == core::kNoUnit) return;
    fx::lane::Record* to = nullptr;
    for (fx::lane::Record& r : pj.sounds[lane].slots.rec) {
        if (r.effect == tune.effect) return;
        if (r.effect == core::kNoUnit && !to) to = &r;
    }
    if (to && laneEffects(pj) < cap::kLaneFxRunning) *to = tune;
}

// noinline: a whole Sound must not lie on the stack under what keepTake goes on to (tools/stack_check.py).
__attribute__((noinline)) static void plainUnder(Sound& s) {
    Sound plain;
    makeSound(plain, core::unit::Sampler, engines::paramsOf);
    memcpy(s.colour, plain.colour, sizeof s.colour);
    memcpy(s.movers, plain.movers, sizeof s.movers);
    s.slots = plain.slots;
}

// The lane plays the take, sample `n`: all of it under one hold. `mine`: it and the lanes beside it that the take also
// goes to, a bit each. False: a song or a kit landed since `landed` was read, and nothing is written. noinline: as
// plainUnder
__attribute__((noinline)) bool RecordMode::takesLane(int li, int n, int bars, SliceMap* m, uint32_t mine,
                                                     uint32_t landed, int& muted, int& last) {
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
        const uint16_t in = (uint16_t)(in_ & ~mine);   // they would play it a second time
        for (int l = 0; l < cap::kLanes; ++l)
            if ((in >> l & 1) != 0 ? !laneMuted(p_.project(), p_.transport(), l)
                                   : (mine >> l & 1) != 0 && laneMuted(p_.project(), p_.transport(), l)) {
                handFlipsMute(p_.project(), p_.transport(), l);
                if (!(mine >> l & 1)) ++muted, last = l;
            }
    }
    tunedAsHeard(tuned_, p_.project(), li);
    asLoudAsHeard(whole_, s);
    if (bars && mine == 1u << li) {
        p_.pageValue(PG_SLC, SLC_MODE) = SLICE_SYNC;
        for (int i = 0; i < kSliceBeatChoices; ++i)
            if (kSliceBeats[i] == bars * cap::kStepsPerBar / cap::kStepsPerBeat)
                p_.pageValue(PG_SLC, SLC_BEATS) = (int16_t)i;
    }
    return true;
}

// The take's, or what one would have. 0: not in bars
int RecordMode::barsNow() const {
    const RecordSession& rec = p_.recSession();
    const RecStatus& st = rec.status();   // idle, it still has the last take's bars
    return st.state != REC_IDLE ? st.bars : kRecBars[rec.settings().bars];
}

bool RecordMode::lands(int8_t lane[3], bool& taken) const {
    const int bars = barsNow();
    return bars && bars <= Spread::kBarsMost && lanesFor(lane, taken);
}

bool RecordMode::lanesFor(int8_t lane[3], bool& taken) const {
    uint32_t keep = 0;
    for (int l = 0; l < cap::kLanes; ++l) keep |= (uint32_t)(p_.project().sounds[l].engine == core::unit::Live) << l;
    Spread s;
    s.lanes = Spread::kLanesMost;
    const bool there = s.choose(p_.project(), p_.curLaneIndex(), keep);
    memcpy(lane, s.lane, sizeof s.lane);
    taken = s.taken;
    return there;
}

// Null: the take stays in one piece
SpreadRoom* RecordMode::toldApart(int n, int bars) {
    SpreadRoom* const r = p_.recSession().settings().three ? p_.recSession().spreadRoom() : nullptr;
    const SampleItem& it = p_.samples().items[n];
    if (!r || !it.data || bars > Spread::kBarsMost) return nullptr;   // before it listens: that holds the main loop
    Spread& s = r->spread;
    s.listen(it.data, it.length, it.rate, *r);
    if (s.lanes < 2) return nullptr;
    int8_t lane[Spread::kLanesMost];
    if (!lanesFor(lane, s.taken)) return nullptr;
    for (int k = 0; k < Spread::kLanesMost; ++k) s.lane[k] = k < s.lanes ? lane[k] : (int8_t)-1;
    return s.fits(p_.project(), bars) ? r : nullptr;
}

void RecordMode::keepTake(bool toLane) {
    int n;
    p_.recSession().refresh();
    int bars = p_.recSession().status().bars;
    if (const float gain = p_.recSession().status().gain; gain > 0.0f)
        whole_ = (int16_t)(wholeOf(p_.project(), -1) + (int)lroundf(200.0f * log10f(gain)));
    else whole_ = (int16_t)wholeOf(p_.project(), p_.recSession().status().lane);
    const bool ofLine = p_.recSession().status().lane < 0 && !in_;
    const uint32_t landed = p_.transport().soundsLanded();   // before its name is asked
    Str<24> song;
    p_.songsName(song);
    if (!p_.recSession().keep(n, song.c_str())) return;
    if (n >= 0) p_.nameSong(song.c_str(), landed);
    whole_ = (int16_t)(whole_ + (int)lroundf(200.0f * log10f(p_.recSession().status().whole)));
    if (RecSettings& s = p_.recSession().settings(); s.source == REC_FOLLY) {
        s.source = REC_LINE;   // or the lane: pace()
        if (toLane) p_.recSession().listen(true);
    }
    if (n < 0) {
        p_.say(Toast::TakeNotKept);
        return;
    }
    const char* name = p_.samples().items[n].name;
    const int li = p_.curLaneIndex();
    int muted = 0, last = 0;
    SliceMap* const m = bars && toLane && n >= 0 ? sliceMapFor(p_.project(), n) : nullptr;
    const bool full = toLane && bars && !m;
    if (full) bars = 0;   // every slice map is in use: it can't follow the song
    const uint32_t frames = p_.samples().items[n].length;
    SpreadRoom* const apart = m ? toldApart(n, bars) : nullptr;
    tuned_ = ofLine && !apart ? tuneOfLive(p_.project(), p_.transport(), li) : fx::lane::Record{core::kNoUnit, {}};
    if (apart) {
        const Spread& s = apart->spread;
        uint32_t mine = 0;
        for (int k = 0; k < s.lanes; ++k) mine |= 1u << s.lane[k];
        for (int k = 0; k < s.lanes && toLane; ++k)
            toLane = takesLane(s.lane[k], n, bars, m, mine, landed, muted, last);
        const AudioHold hold(p_.engine());
        toLane = toLane && p_.transport().soundsLanded() == landed && s.write(p_.project(), *m, frames, bars, swing_);
        Str<40> t;
        p_.undoing().name(t.add("TAKE ON ").num(s.lanes).add(" LANES").c_str());
    } else if (toLane) toLane = takesLane(li, n, bars, m, 1u << li, landed, muted, last);
    // before the song is kept: a map with no slices is written without its swing
    if (bars && toLane) p_.refreshSlices();
    if (const ToastMsg why = p_.recSession().saveNote()) p_.say(why);
    else if (full) p_.say(Toast::MostSamplesCut, kSliceMaps);
    else if (toLane) {
        if (apart) p_.say(Toast::OnLanes, apart->spread.lanes);
        else p_.say(Toast::ToLane, name, li + 1);
        if (muted)
            p_.toasts().then(muted > 1 ? ToastMsg{Toast::LanesMuted, muted} : ToastMsg{Toast::LaneMuted, last + 1});
        bool dry = tuned_.effect != core::kNoUnit;
        for (const fx::lane::Record& r : p_.project().sounds[li].slots.rec) dry = dry && r.effect != tuned_.effect;
        if (dry) p_.toasts().then({Toast::TakeUntuned});
    } else p_.say(Toast::TakeKept, name);
}

void RecordMode::leave() {
    const bool waited = p_.recSession().status().state == REC_ARMED;
    if (p_.recSession().leaving()) keepTake(false);   // never lost by walking off
    else if (waited) p_.say(Toast::RecDisarmed);
    if (p_.recSession().settings().source == REC_FOLLY) p_.recSession().settings().source = REC_LINE;
    p_.recSession().listen(false);
}

}   // namespace app
