#include "app/modes/WorldMode.h"

#include <string.h>

#include "app/Fmt.h"
#include "app/Harmony.h"
#include "app/Mover.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace app {

namespace {
// coarse to fine (QGrid's own order is the file's)
constexpr uint8_t kGridStops[] = {QG_4, QG_8, QG_8T, QG_16, QG_16T, QG_32};
constexpr int kFewStops = 16;   // with fewer settings than this a knob goes one a detent
constexpr const char* kGridNames[] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
constexpr int kGridCount = (int)(sizeof(kGridStops) / sizeof(kGridStops[0]));
static_assert(kGridCount == kQGrids && sizeof(kGridNames) / sizeof(kGridNames[0]) == kQGrids,
              "a stop and a name per grid");
int gridStop(uint8_t grid) {
    for (int i = 0; i < kGridCount; ++i)
        if (kGridStops[i] == grid) return i;
    return 0;
}
const worlds::WorldDesc* worldOf(const Ground& g, const LaneHead& l) {
    const worlds::WorldDesc* d = l.over && l.world < cap::kWorldSlots ? worlds::find(g.worlds[l.world].type) : nullptr;
    return d && d->channels ? d : nullptr;
}
// Bars; more than one round of the ridden World's order, or every loop would be the same
constexpr int kRideCycles[] = {0, 4, 8, cap::kGroundBars};
constexpr int kLastRideCycle = (int)(sizeof(kRideCycles) / sizeof(kRideCycles[0])) - 1;
int rideCycle(int bars) {
    int at = kLastRideCycle;
    while (at > 0 && kRideCycles[at] > bars) --at;
    return at;
}
// In Combine's order.
const char* const kMeanwhile[kCombines] = {"REST", "PLAY TOO", "ON HITS", "IN GAPS"};
bool visits(int16_t id) {
    return id == WorldMode::Lane || id == WorldMode::Preset || id == WorldMode::Seed || id == WorldMode::Hears;
}
}   // namespace

void describeChannel(const Ground& g, const LaneHead& l, Cell& c) {
    c.label.add("PART");
    const worlds::WorldDesc* d = worldOf(g, l);
    if (!d) {
        c.value.add("-");
        c.dis = true;
        c.why = Toast::LaneInNoWorld;
        return;
    }
    const int ch = l.channel < d->channels ? l.channel : d->channels - 1;
    c.value.add(d->channelName[ch] ? d->channelName[ch] : "?");
    c.bar = d->channels > 1 ? ch / (float)(d->channels - 1) : 0.0f;
}

bool placeChannel(const Ground& g, const LaneHead& l, int& value, int& hi) {
    const worlds::WorldDesc* d = worldOf(g, l);
    if (!d) return false;
    value = l.channel;
    hi = d->channels - 1;
    return true;
}

void turnChannel(const Ground& g, LaneHead& l, int d) {
    if (const worlds::WorldDesc* w = worldOf(g, l)) l.channel = (uint8_t)clampi(l.channel + d, 0, w->channels - 1);
}

int worldOfLane(const LaneHead& h) { return h.over ? h.world : rideOf(h) ? rideOf(h) - 1 : -1; }

void WorldMode::entered() {
    pick_.end();
    made_ = -1;
    choose_ = false;
    ownPlace_ = 0;
    follow();
}

void WorldMode::follow() {
    const Ground& g = p_.pattern();
    if (const int own = worldOfLane(p_.lane()); own >= 0) slot_ = (int8_t)own;
    else if (!worlds::find(g.worlds[slot_].type))
        for (int s = cap::kWorldSlots - 1; s >= 0; --s)
            if (worlds::find(g.worlds[s].type)) slot_ = (int8_t)s;
    forLane_ = (int8_t)p_.ps.sel;
}

int WorldMode::slot() const {
    const int own = worldOfLane(p_.lane());
    return own < 0 || (forLane_ == p_.ps.sel && worlds::find(p_.pattern().worlds[slot_].type)) ? slot_ : own;
}

void WorldMode::show(int s) {
    if (s < 0 || s >= cap::kWorldSlots || s == slot() || !worlds::find(p_.pattern().worlds[s].type)) return;
    slot_ = (int8_t)s;
    forLane_ = (int8_t)p_.ps.sel;
    looked_ = true;
}

int WorldMode::here() const {
    int n = 0;
    for (const WorldSetup& w : p_.pattern().worlds) n += worlds::find(w.type) != nullptr;
    return n;
}

bool WorldMode::choosing() const { return choose_ && worlds::find(p_.pattern().worlds[slot()].type); }

bool WorldMode::listing() const {
    return pick_.turning() || (pick_.on() && p_.clock().nowMs() - turnedAt_ < kListMs) ||
        !worlds::find(p_.pattern().worlds[slot()].type);
}

bool WorldMode::rides() const {
    const worlds::WorldDesc* d = worlds::find(p_.pattern().worlds[slot()].type);
    return d && d->ride;
}

// Its sounds are found by listening, so a World that plays it may hear it too
bool WorldMode::finds(int lane) const {
    const engines::EngineDesc* const d = engines::find(p_.project().sounds[lane].engine);
    return d && d->flags & engines::kReadsStrip;
}

// C2's coupling order: a slot never hears a lane that it or a higher slot plays
int WorldMode::hearable(int slot, int from, int dir) const {
    const Ground& g = p_.pattern();
    for (int l = from + dir; l >= 0 && l < cap::kLanes; l += dir)
        if (!(g.lanes[l].over && g.lanes[l].world >= slot) || finds(l)) return l;
    return -1;
}

bool WorldMode::needed(int s, int but) const {
    const Ground& g = p_.pattern();
    for (int l = 0; l < cap::kLanes; ++l)
        if (l != but && worldOfLane(g.lanes[l]) == s) return true;
    for (const Sound& snd : p_.project().sounds)
        for (const Mover& m : snd.movers)
            if (m.source >= MSRC_WORLD && m.source < MSRC_ZERO && (m.source - MSRC_WORLD) / kReadingsRoom == s)
                return true;
    return g.prog.advance == ADV_WORLD && g.prog.world == s;
}

bool WorldMode::room() const {
    for (int s = 0; s < cap::kWorldSlots; ++s)
        if (!worlds::find(p_.pattern().worlds[s].type) || !needed(s, p_.ps.sel)) return true;
    return false;
}

int WorldMode::slotOf(int place) const {
    const worlds::WorldDesc* const d = worlds::atPlace(place);
    for (int s = 0; d && s < cap::kWorldSlots; ++s)
        if (p_.pattern().worlds[s].type == d->id) return s;
    return -1;
}

int WorldMode::placeNow() const {
    const int s = worldOfLane(p_.lane());
    return s < 0 ? 0 : worlds::placeOf(p_.pattern().worlds[s].type);
}

// The first free one: what lane l had there before, the World's lead, then in order
int WorldMode::partFor(int l, int s) const {
    const Ground& g = p_.pattern();
    const LaneHead& h = g.lanes[l];
    const worlds::WorldDesc& d = *worlds::find(g.worlds[s].type);
    const auto free = [&](int c) {
        for (int o = 0; o < cap::kLanes; ++o)
            if (o != l && g.lanes[o].over && g.lanes[o].world == s && g.lanes[o].channel == c) return false;
        return c < d.channels;
    };
    // 0 is also a new lane's: that one is dealt
    if (!h.over && h.world == s && h.channel && free(h.channel)) return h.channel;
    if (free(d.first)) return d.first;
    for (int c = 0; c < d.channels; ++c)
        if (free(c)) return c;
    return d.first;
}

bool WorldMode::give(int l, int s) {
    Ground& g = p_.pattern();
    LaneHead h = g.lanes[l];
    WorldSetup& w = g.worlds[s < 0 ? 0 : s];
    const worlds::WorldDesc* const d = s < 0 ? nullptr : worlds::find(w.type);
    const bool back = d && !h.over && h.world == s;
    const int part = d && !d->ride ? partFor(l, s) : 0;
    h.over = 0;
    setRide(h, 0);
    if (d && d->ride) {
        if (!canRide(h)) {
            p_.say(h.under == SRC_FOLLOW ? Toast::LaneFollows : Toast::NeedsNormalSpeed, h.follow + 1);
            return false;
        }
        setRide(h, s + 1);
    } else if (d) {
        intoWorld(h, s, part, back && h.combine <= lastMeanwhile(h) ? h.combine : (uint8_t)COMB_WORLD);
    }
    const AudioHold hold(p_.engine());   // the sequencer reads the head: all of it, or none
    g.lanes[l] = h;
    if (d && w.hear == l && !finds(l)) w.hear = kHearNone;
    // a World that must hear a lane gets the first one that plays
    for (int k = 0; k < cap::kWorldSlots; ++k)
        if (const worlds::WorldDesc* const e = worlds::find(g.worlds[k].type);
            e && e->ear == worlds::Ear::Needs && g.worlds[k].hear >= cap::kLanes)
            g.worlds[k].hear = heardFirst(k);
    return true;
}

uint8_t WorldMode::heardFirst(int s) const {
    // what comes in, before any lane that Folly plays
    for (int l = 0; l < cap::kLanes; ++l)
        if (finds(l) && !laneMuted(p_.project(), p_.transport(), l)) return (uint8_t)l;
    for (int l = hearable(s, -1, 1); l >= 0; l = hearable(s, l, 1))
        if (lanePlaysOn(p_.project(), p_.pattern(), l) && !laneMuted(p_.project(), p_.transport(), l))
            return (uint8_t)l;
    return kHearNone;
}

void WorldMode::open() {
    if (pick_.on()) return;
    pick_.begin(placeNow(), p_.pattern().worlds[slot()]);
    pickGround_ = (int8_t)p_.transport().pat;
    pickLane_ = (int8_t)p_.ps.sel;
    lastPlace_ = (int8_t)placeNow();
    choice_ = Lane;
    made_ = -1;
    had_ = p_.lane();
    memcpy(hadWorlds_, p_.pattern().worlds, sizeof hadWorlds_);
}

void WorldMode::settle() {
    const bool here = p_.ps.mode == Mode::World;
    if (pick_.on()) {
        const bool same = pickLane_ == p_.ps.sel && pickGround_ == p_.transport().pat;
        // a page key let go at once still gets what the knob was turned to
        if (same && pick_.turning() && (!here || pick_.due(p_.clock().nowMs()))) rest();
        if (!here || !same || lastPlace_ != placeNow()) {   // or something else moved this one: UNDO, a load
            if (here && same) p_.uncovers(placeNow() > lastPlace_ ? 1 : -1);
            pick_.end();
        }
    }
    if (!here) return;
    if (const int own = worldOfLane(p_.lane()); forLane_ != p_.ps.sel ||
        !worlds::find(p_.pattern().worlds[slot_].type) || (own >= 0 && own != slot_ && !looked_)) {
        looked_ = false;
        follow();
    }
    if (choosing()) open();
}

// Joins a World already on this Ground; else takes a slot: the one this visit made (what stood there is restored
// first), an empty one, one nothing needs, or the lane's own if it is alone there.
void WorldMode::rest() {
    if (!pick_.turning()) return;
    Ground& g = p_.pattern();
    const int lane = p_.ps.sel, from = placeNow(), to = pick_.land();
    p_.dirty();
    if (to == from) return;
    const worlds::WorldDesc* const d = worlds::atPlace(to);
    const int in = worldOfLane(p_.lane());
    if (in >= 0) pick_.keep(from, g.worlds[in]);
    if (made_ >= 0 && needed(made_, lane)) made_ = -1;   // another lane has joined it: it stays
    int s = d ? slotOf(to) : -1;
    if (s >= 0 && s == made_) s = -1;
    WorldSetup now[cap::kWorldSlots];
    memcpy(now, g.worlds, sizeof now);
    if (made_ >= 0) now[made_] = was_;
    int made = -1;
    if (d && s < 0) {
        // one that must hear a lane goes last (C2's coupling order)
        const auto pickOne = [&](auto fits) {
            for (int i = 0; i < cap::kWorldSlots && s < 0; ++i) {
                const int k = d->ear == worlds::Ear::Needs ? cap::kWorldSlots - 1 - i : i;
                if (fits(k)) s = k;
            }
        };
        pickOne([&](int k) { return !worlds::find(now[k].type) && !needed(k, lane); });
        pickOne([&](int k) { return !needed(k, lane) && k != in; });
        pickOne([&](int k) { return !needed(k, lane); });
        if (s < 0) {
            p_.say(Toast::WorldsBusy);
            return;
        }
        made = s;
        was_ = now[s];
        WorldSetup& w = now[s];
        if (const WorldSetup* const kept = pick_.kept(to)) w = *kept;
        else {
            w.type = d->id;
            w.mischief = w.cycle = 0;
            w.hear = kHearNone;
            for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) w.knobs[k] = d->knob[k].def;
        }
    }
    if (d && d->ride && !canRide([&] {
            LaneHead h = p_.lane();
            h.over = 0;
            return h;
        }())) {
        p_.say(p_.lane().under == SRC_FOLLOW ? Toast::LaneFollows : Toast::NeedsNormalSpeed, p_.lane().follow + 1);
        return;
    }
    {
        const AudioHold hold(p_.engine());
        memcpy(g.worlds, now, sizeof now);
        if (d && d->ride) g.worlds[s].cycle = (uint8_t)kRideCycles[rideCycle(g.worlds[s].cycle)];
        give(lane, s);
        if (to == pick_.cameTo() && s == worldOfLane(had_)) {
            LaneHead& l = g.lanes[lane];
            l.world = had_.world;
            l.channel = had_.channel;
            l.combine = had_.combine;
            // they may have heard this lane
            for (int k = 0; k < cap::kWorldSlots; ++k)
                if (g.worlds[k].type == hadWorlds_[k].type) g.worlds[k].hear = hadWorlds_[k].hear;
        }
    }
    made_ = (int8_t)made;
    if (s >= 0) {
        slot_ = (int8_t)s;
        forLane_ = (int8_t)lane;
        looked_ = false;
    }
    lastPlace_ = (int8_t)placeNow();
    p_.undoing().more();
    p_.uncovers(to > from ? 1 : -1);
    if (!d && p_.lane().under == SRC_STEPS && !laneHits(g, lane)) p_.say(Toast::LaneNoSteps, lane + 1);
    else if (d && d->ride && p_.lane().under == SRC_STEPS && !laneHits(g, lane)) p_.say(Toast::NoStepsToRide, lane + 1);
    else if (d && d->ear == worlds::Ear::Needs && g.worlds[s].hear >= cap::kLanes) p_.say(Toast::WorldHearsNone);
}

uint32_t WorldMode::visit(const Bind& b) const { return visits(b.id) ? pick_.visitNow() : 0; }

const worlds::WorldDesc* WorldMode::coming(WorldSetup& w) const {
    w = p_.pattern().worlds[slot()];
    if (!pick_.turning()) return worlds::find(w.type);
    const int place = pick_.at(0);
    const worlds::WorldDesc* const d = worlds::atPlace(place);
    if (const int s = slotOf(place); s >= 0) w = p_.pattern().worlds[s];
    else if (const WorldSetup* const k = pick_.kept(place)) w = *k;
    else if (d)
        for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) w.knobs[k] = d->knob[k].def;
    return d;
}

WorldMode::Presets WorldMode::presets() const {
    WorldSetup w;
    const worlds::WorldDesc* const d = coming(w);
    if (!d) return {0, -1, false};
    const int at = worlds::presetOf(*d, w.knobs);
    const bool own = at < 0 || ownPlace_ == worlds::placeOf(d->id);
    return {d->presets + own, at < 0 ? 0 : at + own, own};
}

Choices WorldMode::choices() const {
    Choices c;
    if (choosing() && choice_ == Preset) {
        const Presets s = presets();
        c.n = s.n;
        c.on = s.at;
        c.came = s.own ? 0 : -1;
        return c;
    }
    c.n = worlds::places() + 1;
    c.on = pick_.at(placeNow());
    if (pick_.on()) c.came = pick_.cameTo();
    return c;
}

const char* WorldMode::choiceName(int i) const {
    if (!choosing() || choice_ != Preset) return i ? worlds::atPlace(i)->name : "NO WORLD";
    WorldSetup w;
    const worlds::WorldDesc* const d = coming(w);
    const bool own = presets().own;
    return own && !i ? "YOUR OWN" : d && i - own < d->presets ? d->preset[i - own].name : "";
}

void WorldMode::level(bool on) {
    rest();
    if (on && !worlds::find(p_.pattern().worlds[slot()].type)) {
        p_.say(Toast::NoWorldInSlot);
        return;
    }
    choose_ = on;
    if (on) {
        open();
        choice_ = Preset;
    }
}

void WorldMode::bindings(Bind b[8]) const {
    static constexpr int16_t kLevel[] = {Lane, Preset, Seed, Hears, Cycle, Mischief, Quantize, Grid},
                             kFront[] = {Lane, Channel, Meanwhile, Range};
    if (choosing()) {
        for (int i = 0; i < 8; ++i) setBind(b, i, kLevel[i]);
        return;
    }
    for (int i = 0; i < kOwnKnobs; ++i) {
        setBind(b, i, kFront[i]);
        setBind(b, kOwnKnobs + i, WorldKnob, i);
    }
}

bool WorldMode::describe(const Bind& bd, int, Cell& c) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::find(w.type);
    if (d && d->ride && (bd.id == Quantize || bd.id == Grid)) {
        c.label.add(bd.id == Grid ? "GRID" : "QUANTIZE");
        c.value.add("-");
        c.dis = true;
        c.why = Toast::LanesKeepTiming;
        return true;
    }
    if (!d && (bd.id == Seed || bd.id == Cycle || bd.id == Mischief || bd.id == Grid)) {
        c.dis = true;
        c.why = Toast::NoWorldInSlot;
    }
    const LaneHead& lh = p_.lane();
    const bool lanes = bd.id == Lane || bd.id == Channel || bd.id == Meanwhile || bd.id == Range;
    if (lanes) c.col = kPartHex[p_.ps.sel];
    const int in = worldOfLane(lh);
    if (bd.id == Meanwhile || bd.id == Range) c.label.add(bd.id == Range ? "RANGE" : "STEPS");
    // it reads its own steps in the World's order
    if ((bd.id == Meanwhile || bd.id == Range || bd.id == Channel) && in >= 0 && in == slot() && !lh.over) {
        if (bd.id == Channel) c.label.add("PART");
        c.value.add(bd.id == Meanwhile ? "SHUFFLED" : "-");
        c.dis = true;
        c.why = Toast::LanesKeepTiming;
        return true;
    }
    if ((bd.id == Meanwhile || bd.id == Range) && !lh.over) {
        c.value.add(bd.id == Meanwhile ? "PLAY" : "-");
        c.dis = true;
        c.why = Toast::LaneInNoWorld;
        return true;
    }
    switch (bd.id) {
        case Lane: {
            const int at = pick_.at(placeNow());
            // the lane keys are the World's meanwhile
            if (d && d->lights && p_.transport().playing) c.label.add(GLYPH_SHIFT " ");
            c.label.add("LANE ").num(p_.ps.sel + 1).add(" IN");
            c.value.upper(at ? worlds::atPlace(at)->name : "NO WORLD");
            if (pick_.turning()) countTag(c.tag, at, worlds::places());
            c.pend = pick_.turning() || seatWaits(p_.project(), p_.transport(), p_.ps.sel);
            c.bar = at / (float)worlds::places();
            return true;
        }
        case Meanwhile:
            c.value.add(kMeanwhile[lh.combine < kCombines ? lh.combine : 0]);
            c.bar = lh.combine / (float)(kCombines - 1);
            if (!lastMeanwhile(lh)) {
                c.dis = true;
                c.why = Toast::LaneFollows;
            }
            return true;
        case Range:
            if (Harmony::followOf(lh, p_.sound().role) == Follow::Free) {
                c.value.add("-");
                c.dis = true;
                c.why = Toast::NeedsPitchOnKey;
                return true;
            }
            c.value.num(lh.range);
            c.bar = lh.range / (float)lim::kRange.hi;
            return true;
        case WorldKnob: {
            const char* name = d && bd.arg < worlds::kKnobs ? d->knob[bd.arg].name : nullptr;
            c.label.add(name ? name : "-");
            if (!name) {
                c.dis = true;
                c.why = Toast::NoWorldInSlot;
                return true;
            }
            const worlds::KnobStop at = worlds::stopOf(*d, w.knobs, bd.arg);
            const int last = worlds::lastStop(*d, w.knobs, bd.arg);
            if (at.word) c.value.add(at.word);
            else c.value.num(at.shows);
            c.bar = last ? at.at / (float)last : 0.0f;
            if (!last) {
                c.dis = true;
                c.why = Toast::OnlyOneSetting;
            }
            return true;
        }
        case Cycle:
            c.label.add("CYCLE");
            if (w.cycle) c.value.num(w.cycle).add(w.cycle == 1 ? " BAR" : " BARS");
            else c.value.add("OFF");
            c.bar = w.cycle / (float)cap::kGroundBars;
            return true;
        case Mischief:
            c.label.add("MISCHIEF");
            c.value.num(w.mischief);
            c.bar = w.mischief / 127.0f;
            return true;
        case Quantize:
            c.label.add("QUANTIZE");
            c.value.num(w.quantize).ch('%');
            c.bar = w.quantize / 100.0f;
            return true;
        case Grid:
            c.label.add("GRID");
            c.value.add(kGridNames[gridStop(w.grid)]);
            c.bar = gridStop(w.grid) / (float)(kGridCount - 1);
            return true;
        case Channel: describeChannel(p_.pattern(), lh, c); return true;
        case Preset: {
            WorldSetup next;
            const worlds::WorldDesc* const n = coming(next);
            c.label.add("PRESET");
            if (!n) {
                c.value.add("-");
                c.dis = true;
                c.why = Toast::NoWorldInSlot;
                return true;
            }
            const Presets s = presets();
            c.value.upper(s.at >= s.own ? n->preset[s.at - s.own].name : "YOUR OWN");
            if (s.at >= 0) countTag(c.tag, s.at + 1, s.n);
            c.bar = s.at > 0 && s.n > 1 ? s.at / (float)(s.n - 1) : 0.0f;
            return true;
        }
        case Seed:
            c.label.add("SEED");
            c.value.num((int)(w.seed & 0xFFFF));
            c.bar = (w.seed & 0xFFFF) / 65535.0f;
            return true;
        case Hears:
            c.label.add("HEARS");
            if (!d || d->ear == worlds::Ear::Deaf) {
                c.value.add("-");
                c.dis = true;
                c.why = d ? Toast::WorldHearsNothing : Toast::NoWorldInSlot;
                return true;
            }
            if (w.hear < cap::kLanes) c.value.add("LANE ").num(w.hear + 1);
            else c.value.add("NOTHING");
            c.bar = w.hear < cap::kLanes ? (w.hear + 1) / (float)cap::kLanes : 0.0f;
            return true;
        default: return false;
    }
}

bool WorldMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    lo = 0;
    switch (bd.id) {
        case WorldKnob: {
            const worlds::WorldDesc* d = worlds::find(w.type);
            const bool is = d && bd.arg < cap::kWorldKnobs;
            value = is ? worlds::stopOf(*d, w.knobs, bd.arg).at : 0;
            hi = is ? worlds::lastStop(*d, w.knobs, bd.arg) : 0;
            return true;
        }
        case Cycle:
            if (rides()) {
                value = rideCycle(w.cycle);
                hi = kLastRideCycle;
                return true;
            }
            value = w.cycle;
            hi = cap::kGroundBars;
            return true;
        case Mischief:
            value = w.mischief;
            hi = lim::kWorldKnob.hi;
            return true;
        case Quantize:
            value = w.quantize;
            hi = lim::kQuantize.hi;
            return true;
        case Grid:
            value = gridStop(w.grid);
            hi = kGridCount - 1;
            return true;
        case Channel: return placeChannel(p_.pattern(), p_.lane(), value, hi);
        case Meanwhile:
            value = p_.lane().combine;
            hi = lastMeanwhile(p_.lane());
            return p_.lane().over && hi;
        case Range:
            value = p_.lane().range;
            hi = lim::kRange.hi;
            return p_.lane().over != 0;
        case Lane:
            value = pick_.at(placeNow());
            hi = worlds::places();
            return true;
        case Preset: {
            const Presets s = presets();
            if (!s.n) return false;
            value = s.at;
            hi = s.n - 1;
            return true;
        }
        case Hears: {
            const worlds::WorldDesc* d = worlds::find(w.type);
            if (!d || d->ear == worlds::Ear::Deaf) return false;
            value = w.hear < cap::kLanes ? w.hear + 1 : 0;
            hi = cap::kLanes;
            return true;
        }
        default: return false;
    }
}

bool WorldMode::apply(const Bind& bd, int d) {
    WorldSetup& w = p_.pattern().worlds[slot()];
    if (visits(bd.id)) {
        open();
        if (bd.id != Lane) rest();
        if (bd.id == Lane || bd.id == Preset) choice_ = bd.id;
        if (bd.id == Lane) p_.undoing().name("WORLD");
    }
    const auto turn = [d](uint8_t& v, int lo, int hi) { v = (uint8_t)clampi(v + d, lo, hi); };
    switch (bd.id) {
        case WorldKnob: {
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || bd.arg >= cap::kWorldKnobs) return true;
            const int at = worlds::stopOf(*desc, w.knobs, bd.arg).at, last = worlds::lastStop(*desc, w.knobs, bd.arg);
            const int to = clampi(at + (last < kFewStops ? (d > 0 ? 1 : -1) : d), 0, last);
            if (to != at) w.knobs[bd.arg] = worlds::valueAtStop(*desc, w.knobs, bd.arg, to);
            return true;
        }
        case Cycle:
            if (rides()) {
                w.cycle = (uint8_t)kRideCycles[clampi(rideCycle(w.cycle) + (d > 0 ? 1 : -1), 0, kLastRideCycle)];
                return true;
            }
            turn(w.cycle, 0, cap::kGroundBars);
            return true;
        case Mischief: turn(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi); return true;
        case Quantize: turn(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi); return true;
        case Grid: w.grid = kGridStops[clampi(gridStop(w.grid) + (d > 0 ? 1 : -1), 0, kGridCount - 1)]; return true;
        case Channel: turnChannel(p_.pattern(), p_.lane(), d); return true;
        case Meanwhile: {
            LaneHead& l = p_.lane();
            l.combine = (uint8_t)clampi(l.combine + (d > 0 ? 1 : -1), 0, lastMeanwhile(l));
            return true;
        }
        case Range: turn(p_.lane().range, 0, lim::kRange.hi); return true;
        case Lane: {   // the World changes when the hand rests
            const int from = pick_.at(placeNow()), by = d > 0 ? 1 : -1;
            int to = from + by;
            const bool full = !room();
            // every slot is needed: only the Worlds already there can be picked
            while (full && to > 0 && to <= worlds::places() && slotOf(to) < 0) to += by;
            if (full && to > worlds::places()) p_.say(Toast::WorldsBusy);
            if (to < 0 || to > worlds::places()) to = from;
            turnedAt_ = p_.clock().nowMs();
            if (to != from) pick_.turn(to, turnedAt_);
            return true;
        }
        case Preset: {
            const AudioHold hold(p_.engine());   // all four must be this World's: a song can land meanwhile
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || !desc->presets) return true;
            const Presets s = presets();
            if (!s.n) return true;
            const int to = clampi(s.at + (d > 0 ? 1 : -1), 0, s.n - 1);
            // the player's own, to go back to
            if (worlds::presetOf(*desc, w.knobs) < 0) {
                memcpy(own_, w.knobs, sizeof own_);
                ownPlace_ = (int8_t)worlds::placeOf(w.type);
            }
            memcpy(w.knobs, s.own && !to ? own_ : desc->preset[to - s.own].knobs, sizeof(w.knobs));
            return true;
        }
        case Seed: w.seed += (uint32_t)d; return true;   // restarts the world on the bar line
        case Hears: {
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || desc->ear == worlds::Ear::Deaf) return true;
            const int to = hearable(slot(), w.hear < cap::kLanes ? w.hear : -1, d > 0 ? 1 : -1);
            if (to >= 0) w.hear = (uint8_t)to;
            else if (d < 0) w.hear = kHearNone;
            return true;
        }
        default: return false;
    }
}

const void* WorldMode::value(const Bind& b) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    return b.id == WorldKnob && b.arg < cap::kWorldKnobs ? &w.knobs[b.arg] : b.id == Mischief ? &w.mischief : nullptr;
}

bool WorldMode::key(Key k) {
    if (k == Key::Ok) {
        level(!choosing());
        return true;
    }
    if (k != Key::Left && k != Key::Right) return false;
    rest();
    const WorldSetup* const w = p_.pattern().worlds;
    const int dir = k == Key::Right ? 1 : -1;
    int s = slot() + dir;
    while (s >= 0 && s < cap::kWorldSlots && !worlds::find(w[s].type)) s += dir;
    if (s < 0 || s >= cap::kWorldSlots) {
        int n = 0;
        for (const WorldSetup& at : p_.pattern().worlds) n += worlds::find(at.type) != nullptr;
        p_.say(!here()       ? Toast::NoWorldInSlot
                   : n < 2   ? Toast::OneWorldHere
                   : dir < 0 ? Toast::LineStart
                             : Toast::LineEnd);
        return true;
    }
    show(s);
    p_.uncovers(k == Key::Right ? 1 : -1);
    p_.dirty();
    return true;
}

}   // namespace app
