#include "app/modes/WorldMode.h"

#include <string.h>

#include "app/Panel.h"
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
int ownSlot(const LaneHead& l) { return l.source == SRC_WORLD && l.world < cap::kWorldSlots ? l.world : 0; }
const worlds::WorldDesc* worldOf(const Ground& g, const LaneHead& l) {   // the world the lane plays, if it has channels to play
    const worlds::WorldDesc* d = l.source == SRC_WORLD && l.world < cap::kWorldSlots ? worlds::find(g.worlds[l.world].type) : nullptr;
    return d && d->channels ? d : nullptr;
}
bool played(const Ground& g, int slot) {
    for (const LaneHead& l : g.lanes) if (l.source == SRC_WORLD && l.world == slot) return true;
    return false;
}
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
}

int WorldMode::slot() const { return forLane_ == p_.ps.sel ? slot_ : ownSlot(p_.lane()); }

bool WorldMode::laneTaps() const { const LaneHead& l = p_.lane(); return l.source == SRC_WORLD && l.world == slot(); }

bool WorldMode::choosing() const { return choose_ || !worlds::find(p_.pattern().worlds[slot()].type); }

int WorldMode::gives() const {
    const Ground& g = p_.pattern();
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

void WorldMode::choose(int place) {
    WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::atPlace(place);
    choose_ = true;
    w.type = d ? d->id : core::kNoUnit;
    w.shyMischief = 0;
    if (!d) return;
    for (int k = 0; k < cap::kWorldKnobs && k < worlds::kKnobs; ++k) w.knobs[k] = d->knob[k].def;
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

void WorldMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    if (choosing()) { setBind(b, 0, Type); setBind(b, 1, Preset); setBind(b, 2, Seed); setBind(b, 3, Hears); }
    else for (int i = 0; i < cap::kWorldKnobs && i < kTopKnobs; ++i) setBind(b, i, WorldKnob, i);
    setBind(b, 4, Cycle); setBind(b, 5, Mischief); setBind(b, 6, choosing() ? Grid : Quantize); setBind(b, 7, Channel);
}

bool WorldMode::describe(const Bind& bd, int, Cell& c) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::find(w.type);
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
        case Type:
            c.label.add("WORLD");
            c.value.add(d ? d->name : "NONE");
            c.bar = worlds::placeOf(w.type) / (float)worlds::places();
            return true;
        case Preset: {
            c.label.add("PRESET");
            if (!d) { c.value.add("-"); c.dis = true; c.why = Toast::NoWorldInSlot; return true; }
            const int at = worlds::presetOf(*d, w.knobs);
            c.value.add(at >= 0 ? d->preset[at].name : "YOUR OWN");
            c.bar = at > 0 && d->presets > 1 ? at / (float)(d->presets - 1) : 0.0f;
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
        case Cycle: value = w.cycle; hi = cap::kGroundBars; return true;
        case Mischief: value = w.mischief; hi = lim::kWorldKnob.hi; return true;
        case Quantize: value = w.quantize; hi = lim::kQuantize.hi; return true;
        case Grid: value = gridStop(w.grid); hi = kGridCount - 1; return true;
        case Channel: return laneTaps() && placeChannel(p_.pattern(), p_.lane(), value, hi);
        case Type: value = worlds::placeOf(w.type); hi = worlds::places(); return true;
        case Preset: {
            const worlds::WorldDesc* d = worlds::find(w.type);
            if (!d || !d->presets) return false;
            const int at = worlds::presetOf(*d, w.knobs);
            value = at < 0 ? 0 : at; hi = d->presets - 1; return true;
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
        case Cycle: turn(w.cycle, 0, cap::kGroundBars); return true;   // (the sequencer takes a new loop on the next bar line)
        case Mischief:
            if (!w.mischief) w.shyMischief = 0;
            turn(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi);   // (an older song's World: from 0 up it is today's)
            return true;
        case Quantize: turn(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi); return true;
        case Grid: w.grid = kGridStops[clampi(gridStop(w.grid) + (d > 0 ? 1 : -1), 0, kGridCount - 1)]; return true;
        case Channel: if (laneTaps()) turnChannel(p_.pattern(), p_.lane(), d); return true;
        case Type: {   // (the sequencer starts another world on the bar line; the page shows it at once)
            const int from = worlds::placeOf(w.type), to = clampi(from + (d > 0 ? 1 : -1), 0, worlds::places());
            if (to != from) choose(to);
            return true;
        }
        case Preset: {
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!desc || !desc->presets) return true;
            const int at = worlds::presetOf(*desc, w.knobs), last = desc->presets - 1;
            const int to = at < 0 ? (d > 0 ? 0 : last) : clampi(at + (d > 0 ? 1 : -1), 0, last);
            memcpy(w.knobs, desc->preset[to].knobs, sizeof(w.knobs));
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

// The arrows show the other slot (design 11.3), three bars chooses; everything else is the panel's
bool WorldMode::key(Key k) {
    if (k == Key::Ok) {
        if (choosing()) done();
        else choose_ = true;
        return true;
    }
    if (k != Key::Left && k != Key::Right) return false;
    slot_ = (int8_t)((slot() + (k == Key::Right ? 1 : cap::kWorldSlots - 1)) % cap::kWorldSlots);
    forLane_ = (int8_t)p_.ps.sel;
    p_.say(slot_ ? Toast::WorldB : Toast::WorldA);
    return true;
}

}  // namespace app
