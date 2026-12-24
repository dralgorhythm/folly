#include "app/modes/WorldMode.h"

#include <string.h>

#include "app/Panel.h"
#include "app/Roles.h"
#include "app/Toasts.h"
#include "worlds/Registry.h"

namespace app {

namespace {
// GRID's stops, coarse to fine (QGrid's own order is the file's)
constexpr uint8_t kGridStops[] = {QG_4, QG_8, QG_8T, QG_16, QG_16T, QG_32};
constexpr int kFewStops = 16;   // a World knob with fewer settings than this goes one a detent, however fast the turn
constexpr const char* kGridNames[] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
constexpr int kGridCount = (int)(sizeof(kGridStops) / sizeof(kGridStops[0]));
static_assert(kGridCount == kQGrids && sizeof(kGridNames) / sizeof(kGridNames[0]) == kQGrids, "a stop and a name per grid");
int gridStop(uint8_t grid) {
    for (int i = 0; i < kGridCount; ++i) if (kGridStops[i] == grid) return i;
    return 0;
}
constexpr int kTopKnobs = 4;   // the top knob row; the bottom row is the run controls
int ownSlot(const LaneHead& l) {
#if DBOY_RIDE
    if (l.source != SRC_WORLD && rideOf(l) && rideOf(l) <= cap::kWorldSlots) return rideOf(l) - 1;
#endif
    return l.source == SRC_WORLD && l.world < cap::kWorldSlots ? l.world : 0;
}
const worlds::WorldDesc* worldOf(const Ground& g, const LaneHead& l) {   // the world the lane plays, if it has channels to play
    const worlds::WorldDesc* d = l.source == SRC_WORLD && l.world < cap::kWorldSlots ? worlds::find(g.worlds[l.world].type) : nullptr;
    return d && d->channels ? d : nullptr;
}
bool played(const Ground& g, int slot) {
    for (const LaneHead& l : g.lanes) if (l.source == SRC_WORLD && l.world == slot) return true;
    return false;
}
#if DBOY_RIDE
// CYCLE over a world that lanes ride: whole rounds of its order, and more than one, or each loop would have the same
constexpr int kRideCycles[] = {0, 4, 8, cap::kGroundBars};   // count-ok: bars
constexpr int kLastRideCycle = (int)(sizeof(kRideCycles) / sizeof(kRideCycles[0])) - 1;
int rideCycle(int bars) {   // the stop at or below
    int at = kLastRideCycle;
    while (at > 0 && kRideCycles[at] > bars) --at;
    return at;
}
bool drums(const Project& pj, int li) {
    const RoleGroup g = roleDesc(pj.sounds[li].role).group;
    return g == RoleGroup::Floor || g == RoleGroup::Motion;
}
#endif
bool visits(int16_t id) { return id == WorldMode::Type || id == WorldMode::Preset || id == WorldMode::Seed || id == WorldMode::Hears; }   // the knobs that choose
}  // namespace

void describeChannel(const Ground& g, const LaneHead& l, Cell& c) {
    c.label.add("CHANNEL");
    const worlds::WorldDesc* d = worldOf(g, l);
    if (!d) { c.value.add("-"); c.dis = true; c.why = Toast::NotThisLanesWorld; return; }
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

void WorldMode::entered() {
    slot_ = (int8_t)ownSlot(p_.lane());
    forLane_ = (int8_t)p_.ps.sel;
    choose_ = false;
    pick_.end();
}

void WorldMode::show(int slot) {
    slot_ = (int8_t)slot;
    forLane_ = (int8_t)p_.ps.sel;
}

int WorldMode::slot() const {
#if DBOY_RIDE
    const LaneHead& l = p_.lane();
    const worlds::WorldDesc* const d = worlds::find(p_.pattern().worlds[slot_].type);
    if (d && d->ride && l.source != SRC_WORLD && !rideOf(l)) return slot_;   // (a lane that is on neither world is picked to put it on this one)
#endif
    return forLane_ == p_.ps.sel ? slot_ : ownSlot(p_.lane());
}

bool WorldMode::laneTaps() const { const LaneHead& l = p_.lane(); return l.source == SRC_WORLD && l.world == slot(); }

bool WorldMode::choosing() const { return choose_ || !worlds::find(p_.pattern().worlds[slot()].type); }

#if DBOY_RIDE
bool WorldMode::rides() const { const worlds::WorldDesc* d = worlds::find(p_.pattern().worlds[slot()].type); return d && d->ride; }

// The drums, and a lane left without a world by this one, which has no hits to give: it is back on its own steps. With no drums to put on, the selected lane.
uint32_t WorldMode::boarding() const {
    const Ground& g = p_.pattern();
    if (!rides()) return 0;
    uint32_t on = 0;
    for (int li = 0; li < cap::kLanes; ++li) {
        const LaneHead& l = g.lanes[li];
        if (rideOf(l) == slot() + 1) return 0;
        if ((l.source == SRC_WORLD && l.world == slot()) || (canRide(l) && drums(p_.project(), li))) on |= 1u << li;
    }
    return on || !canRide(p_.lane()) ? on : 1u << p_.ps.sel;
}

int WorldMode::boards() const { return __builtin_popcount(boarding()); }
#endif

int WorldMode::gives() const {
    const Ground& g = p_.pattern();
#if DBOY_RIDE
    if (rides()) return -1;
#endif
    return worlds::find(g.worlds[slot()].type) && !played(g, slot()) ? p_.ps.sel : -1;
}

// C2's coupling order: a slot never hears a lane that it or a higher slot plays (a lane turned to it later is still picked, and heard again once it plays by itself), nor the lane about to be given to it
int WorldMode::hearable(int from, int dir) const {
    const Ground& g = p_.pattern();
    const int to = gives();
    for (int l = from + dir; l >= 0 && l < cap::kLanes; l += dir)
        if (l != to && !(g.lanes[l].source == SRC_WORLD && g.lanes[l].world >= slot())) return l;
    return -1;
}

WorldMode::Held WorldMode::heldOf(const WorldSetup& w) {
    Held h;
    memcpy(h.knobs, w.knobs, sizeof(h.knobs));
    h.shyMischief = w.shyMischief;
    return h;
}

void WorldMode::open() {
    if (pick_.on()) return;
    const WorldSetup& w = p_.pattern().worlds[slot()];
    pick_.begin(worlds::placeOf(w.type), heldOf(w));
    pickGround_ = (int8_t)p_.transport().pat;
    pickSlot_ = (int8_t)slot();
    pickType_ = w.type;
    choice_ = Type;
}

void WorldMode::settle() {
    const bool here = p_.ps.mode == Mode::World;
    if (pick_.on()) {
        const core::UnitId type = p_.pattern().worlds[slot()].type;
        if (!here || pickGround_ != p_.transport().pat || pickSlot_ != slot()) pick_.end();
        else if (pickType_ != type) { pick_.end(); p_.uncovers(worlds::placeOf(type) > worlds::placeOf(pickType_) ? 1 : -1); }
        else if (pick_.due(p_.clock().nowMs())) rest();
    }
    p_.transport().worldSoon = here && choosing() ? (uint8_t)(1u << slot()) : (uint8_t)0;
    if (here && choosing()) open();   // (UNDO, or the other slot: choosing goes on, from what is there now. Before the first turn, which is the visit's own)
}

void WorldMode::rest() {
    if (!pick_.turning()) return;
    const WorldSetup& w = p_.pattern().worlds[slot()];
    const int from = worlds::placeOf(w.type), to = pick_.land();
    p_.dirty();
    if (to == from) return;
    pick_.keep(from, heldOf(w));
    choose(to);
    pickType_ = w.type;
    p_.undoing().more();
    p_.uncovers(to > from ? 1 : -1);
}

uint32_t WorldMode::visit(const Bind& b) const { return visits(b.id) ? pick_.visit() : 0; }

const worlds::WorldDesc* WorldMode::coming(Held& h) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    h = heldOf(w);
    if (!pick_.turning()) return worlds::find(w.type);
    const int place = pick_.at(0);
    const worlds::WorldDesc* d = worlds::atPlace(place);
    if (const Held* const k = pick_.kept(place)) h = *k;
    else if (d) for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) h.knobs[k] = d->knob[k].def;
    return d;
}

WorldMode::Presets WorldMode::presets() const {
    Held h;
    const worlds::WorldDesc* d = coming(h);
    if (!d) return {0, -1, false};
    const int place = worlds::placeOf(d->id), at = worlds::presetOf(*d, h.knobs);
    const Held* const first = pick_.came(place) ? pick_.first() : nullptr;
    const bool own = first && worlds::presetOf(*d, first->knobs) < 0;
    return {d->presets + own, at >= 0 ? at + own : own && !memcmp(first->knobs, h.knobs, sizeof(h.knobs)) ? 0 : -1, own};
}

Choices WorldMode::choices() const {
    Choices c;
    if (choice_ == Preset) {
        const Presets s = presets();
        Held h;
        const worlds::WorldDesc* d = coming(h);
        c.n = s.n;
        c.on = s.at;
        if (d && pick_.came(worlds::placeOf(d->id))) c.came = s.own ? 0 : worlds::presetOf(*d, pick_.first()->knobs);
        return c;
    }
    c.n = worlds::places() + 1;
    c.on = pick_.at(worlds::placeOf(p_.pattern().worlds[slot()].type));
    for (int i = 0; i < c.n; ++i) if (pick_.came(i)) c.came = i;
    return c;
}

const char* WorldMode::choiceName(int i) const {
    if (choice_ != Preset) return i ? worlds::atPlace(i)->name : "EMPTY";
    Held h;
    const worlds::WorldDesc* d = coming(h);
    const bool own = presets().own;
    return own && !i ? "YOUR OWN" : d && i - own < d->presets ? d->preset[i - own].name : "";
}

void WorldMode::choose(int place) {
    WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::atPlace(place);
    const Held* const was = pick_.kept(place);
    choose_ = true;
    {
        const AudioHold hold(p_.engine());   // (a world and its settings change together)
        w.type = d ? d->id : core::kNoUnit;
        w.shyMischief = was ? was->shyMischief : (uint8_t)0;
        if (d) for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) w.knobs[k] = was ? was->knobs[k] : d->knob[k].def;
    }
    if (!d) return;
    if (d->ear != worlds::Ear::Needs || w.hear < cap::kLanes) return;
    for (int l = hearable(-1, 1); l >= 0; l = hearable(l, 1))   // silent until it hears something: the first lane that plays
        if (lanePlaysOn(p_.project(), p_.pattern(), l) && !laneMuted(p_.project(), p_.transport(), l)) { w.hear = (uint8_t)l; return; }
}

// Three bars while choosing: back to the world's own knobs. A world no lane plays is silent, so the selected lane takes it, on the channel the
// world leads with. The lane's steps stay in it (SOURCE's COMBINE), and UNDO takes it back.
void WorldMode::done() {
    Ground& g = p_.pattern();
    const int s = slot(), li = gives();
    const worlds::WorldDesc* d = worlds::find(g.worlds[s].type);
    if (!d) { p_.say(Toast::NoWorldInSlot); return; }
    choose_ = false;
    pick_.end();
#if DBOY_RIDE
    if (d->ride) g.worlds[s].cycle = (uint8_t)kRideCycles[rideCycle(g.worlds[s].cycle)];   // (the loop another World left)
    if (const uint32_t on = boarding()) {
        p_.undoing().name("LANES ABOARD");
        for (int l = 0; l < cap::kLanes; ++l) {
            if (!(on >> l & 1)) continue;
            if (g.lanes[l].source == SRC_WORLD) g.lanes[l].source = SRC_STEPS;
            setRide(g.lanes[l], s + 1);
        }
        p_.say(Toast::LanesAboard, nullptr, __builtin_popcount(on));
        return;
    }
#endif
    if (li < 0) return;
    Str<40> lab;
    lab.add("WORLD ON LANE ").num(li + 1);
    p_.undoing().name(lab.c_str());
    if (g.worlds[s].hear == li) g.worlds[s].hear = kHearNone;
    LaneHead& l = g.lanes[li];
    l.source = SRC_WORLD;
    l.world = (uint8_t)s;
    l.combine = 0;
    l.channel = d->first;
    p_.say(Toast::LanePlaysName, d->name, li + 1);
}

void WorldMode::level(bool on) {
    if (on) { choose_ = true; open(); return; }
    rest();   // (the World the knob is at)
    const worlds::WorldDesc* d = worlds::find(p_.pattern().worlds[slot()].type);
    if (!d) return;   // an empty slot goes on choosing
    if (pick_.on() && !pick_.came(worlds::placeOf(d->id))) { done(); return; }   // another World: as three bars
    choose_ = false;
    pick_.end();
}

void WorldMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    if (choosing()) { setBind(b, 0, Type); setBind(b, 1, Preset); setBind(b, 2, Seed); setBind(b, 3, Hears); }
    else for (int i = 0; i < cap::kWorldKnobs && i < kTopKnobs; ++i) setBind(b, i, WorldKnob, i);
    setBind(b, 4, Cycle); setBind(b, 5, Mischief); setBind(b, 6, choosing() ? Grid : Quantize); setBind(b, 7, Channel);
#if DBOY_RIDE
    if (rides()) setBind(b, 7, Aboard);
#endif
}

bool WorldMode::describe(const Bind& bd, int, Cell& c) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::find(w.type);
#if DBOY_RIDE
    if (d && d->ride && (bd.id == Quantize || bd.id == Grid)) {
        c.label.add(bd.id == Grid ? "GRID" : "QUANTIZE");
        c.value.add("-");
        c.dis = true;
        c.why = Toast::LanesKeepTiming;
        return true;
    }
    if (bd.id == Aboard) {
        const LaneHead& l = p_.lane();
        const bool on = rideOf(l) == slot() + 1;
        c.label.add(d && d->lights && p_.transport().playing ? GLYPH_SHIFT " ABOARD" : "ABOARD");   // (the lane keys are the World's meanwhile, and nine dots with one picks the lane)
        c.value.add(on ? "ON" : "OFF");
        c.bar = on ? 1.0f : 0.0f;
        if (!canRide(l)) { c.dis = true; c.why = l.source <= SRC_EUCLID || l.source == SRC_PHRASE ? Toast::NeedsNormalSpeed : Toast::SourceMakesHits; }
        return true;
    }
#endif
    if (!d && (bd.id == Seed || bd.id == Cycle || bd.id == Mischief || bd.id == Grid)) { c.dis = true; c.why = Toast::NoWorldInSlot; }   // (they keep what they are set to)
    switch (bd.id) {
        case WorldKnob: {
            const char* name = d && bd.arg < worlds::kKnobs ? d->knob[bd.arg].name : nullptr;
            c.label.add(name ? name : "-");
            if (!name) { c.dis = true; c.why = Toast::NoWorldInSlot; return true; }
            const worlds::KnobStop at = worlds::stopOf(*d, w.knobs, bd.arg);
            const int last = worlds::lastStop(*d, w.knobs, bd.arg);
            if (at.word) c.value.add(at.word);
            else c.value.num(at.shows);
            c.bar = last ? at.at / (float)last : 0.0f;
            if (!last) { c.dis = true; c.why = Toast::OnlyOneSetting; }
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
        case Channel: describeChannel(p_.pattern(), laneTaps() ? p_.lane() : LaneHead{}, c); return true;
        case Type: {   // (the names go ahead of the world: coming)
            Held h;
            const worlds::WorldDesc* n = coming(h);
            const int at = n ? worlds::placeOf(n->id) : 0;
            c.label.add("WORLD");
            c.value.upper(n ? n->name : "EMPTY");
            if (at) countTag(c.tag, at, worlds::places());
            c.bar = at / (float)worlds::places();
            return true;
        }
        case Preset: {
            Held h;
            const worlds::WorldDesc* n = coming(h);
            c.label.add("PRESET");
            if (!n) { c.value.add("-"); c.dis = true; c.why = Toast::NoWorldInSlot; return true; }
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
            if (!d || d->ear == worlds::Ear::Deaf) { c.value.add("-"); c.dis = true; c.why = d ? Toast::WorldHearsNothing : Toast::NoWorldInSlot; return true; }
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
#if DBOY_RIDE
            if (rides()) { value = rideCycle(w.cycle); hi = kLastRideCycle; return true; }
#endif
            value = w.cycle; hi = cap::kGroundBars; return true;
        case Mischief: value = w.mischief; hi = lim::kWorldKnob.hi; return true;
        case Quantize: value = w.quantize; hi = lim::kQuantize.hi; return true;
        case Grid: value = gridStop(w.grid); hi = kGridCount - 1; return true;
#if DBOY_RIDE
        case Aboard: value = rideOf(p_.lane()) == slot() + 1; hi = 1; return canRide(p_.lane());
#endif
        case Channel: return laneTaps() && placeChannel(p_.pattern(), p_.lane(), value, hi);
        case Type: value = pick_.at(worlds::placeOf(w.type)); hi = worlds::places(); return true;
        case Preset: {
            const Presets s = presets();
            if (!s.n) return false;
            value = s.at < 0 ? 0 : s.at; hi = s.n - 1; return true;
        }
        case Hears: {
            const worlds::WorldDesc* d = worlds::find(w.type);
            if (!d || d->ear == worlds::Ear::Deaf) return false;
            value = w.hear < cap::kLanes ? w.hear + 1 : 0; hi = cap::kLanes; return true;
        }
        default: return false;
    }
}

bool WorldMode::apply(const Bind& bd, int d) {
    WorldSetup& w = p_.pattern().worlds[slot()];
    if (choosing() && visits(bd.id)) {
        open();
        if (bd.id != Type) rest();   // (its knobs are those of the world that is there)
        if (!pick_.came(worlds::placeOf(w.type))) p_.undoing().name("WORLD");   // (UNDO takes back the visit, and with it the World)
        if (bd.id == Type || bd.id == Preset) choice_ = bd.id;
    }
    const auto turn = [d](uint8_t& v, int lo, int hi) { v = (uint8_t)clampi(v + d, lo, hi); };
    switch (bd.id) {
        case WorldKnob: {   // from one setting to the next (World.h KnobStop): one a detent where they are few
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || bd.arg >= cap::kWorldKnobs) return true;
            const int at = worlds::stopOf(*desc, w.knobs, bd.arg).at, last = worlds::lastStop(*desc, w.knobs, bd.arg);
            const int to = clampi(at + (last < kFewStops ? (d > 0 ? 1 : -1) : d), 0, last);
            if (to != at) w.knobs[bd.arg] = worlds::valueAtStop(*desc, w.knobs, bd.arg, to);
            return true;
        }
#if DBOY_RIDE
        case Aboard: {
            LaneHead& l = p_.lane();
            const bool on = rideOf(l) == slot() + 1;
            if (canRide(l) && on != (d > 0)) setRide(l, d > 0 ? slot() + 1 : 0);
            return true;
        }
#endif
        case Cycle:
#if DBOY_RIDE
            if (rides()) { w.cycle = (uint8_t)kRideCycles[clampi(rideCycle(w.cycle) + (d > 0 ? 1 : -1), 0, kLastRideCycle)]; return true; }
#endif
            turn(w.cycle, 0, cap::kGroundBars);
            return true;   // (the sequencer takes a new loop on the next bar line)
        case Mischief:
            if (!w.mischief) w.shyMischief = 0;
            turn(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi);   // (an older song's World: from 0 up it is today's)
            return true;
        case Quantize: turn(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi); return true;
        case Grid: w.grid = kGridStops[clampi(gridStop(w.grid) + (d > 0 ? 1 : -1), 0, kGridCount - 1)]; return true;
        case Channel: if (laneTaps()) turnChannel(p_.pattern(), p_.lane(), d); return true;
        case Type: {   // (the sequencer starts another world on the bar line; the page shows it as soon as it is there)
            const int from = pick_.at(worlds::placeOf(w.type)), to = clampi(from + (d > 0 ? 1 : -1), 0, worlds::places());
            if (to == from) return true;
            pick_.turn(to, p_.clock().nowMs());
            choose_ = true;   // (an empty slot goes on choosing once it holds something)
            return true;
        }
        case Preset: {
            const AudioHold hold(p_.engine());   // (all four change together, and are this World's: a song can land)
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || !desc->presets) return true;
            const Presets s = presets();
            if (!s.n) return true;
            const int to = s.at < 0 ? (d > 0 ? 0 : s.n - 1) : clampi(s.at + (d > 0 ? 1 : -1), 0, s.n - 1);
            memcpy(w.knobs, s.own && !to ? pick_.first()->knobs : desc->preset[to - s.own].knobs, sizeof(w.knobs));
            return true;
        }
        case Seed: w.seed += (uint32_t)d; return true;   // (a new seed restarts the world on the bar line)
        case Hears: {
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || desc->ear == worlds::Ear::Deaf) return true;
            const int to = hearable(w.hear < cap::kLanes ? w.hear : -1, d > 0 ? 1 : -1);
            if (to >= 0) w.hear = (uint8_t)to;
            else if (d < 0) w.hear = kHearNone;   // below the first lane: nothing
            return true;
        }
        default: return false;
    }
}

const void* WorldMode::value(const Bind& b) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    return b.id == WorldKnob && b.arg < cap::kWorldKnobs ? &w.knobs[b.arg] : b.id == Mischief ? &w.mischief : nullptr;
}

// The arrows show the other slot (design 11.3), three bars chooses; everything else is the panel's
bool WorldMode::key(Key k) {
    if (k == Key::Ok) {
        if (choosing()) done();
        else { choose_ = true; open(); }
        return true;
    }
    if (k != Key::Left && k != Key::Right) return false;
    const WorldSetup* const w = p_.pattern().worlds;
    const core::UnitId was = w[slot()].type;
    slot_ = (int8_t)((slot() + (k == Key::Right ? 1 : cap::kWorldSlots - 1)) % cap::kWorldSlots);
    if (w[slot_].type != was) p_.uncovers(k == Key::Right ? 1 : -1);
    forLane_ = (int8_t)p_.ps.sel;
    p_.dirty();
    return true;
}

}  // namespace app
