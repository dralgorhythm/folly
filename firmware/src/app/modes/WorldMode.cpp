#include "app/modes/WorldMode.h"

#include "app/Panel.h"
#include "worlds/Registry.h"

namespace app {

namespace {
constexpr int kTopKnobs = 4;   // the top knob row; the bottom row is the run controls
int ownSlot(const LaneHead& l) { return l.source == SRC_WORLD && l.world < cap::kWorldSlots ? l.world : 0; }
}  // namespace

void WorldMode::entered() {
    slot_ = (int8_t)ownSlot(p_.lane());
    forLane_ = (int8_t)p_.ps.sel;
}

int WorldMode::slot() const { return forLane_ == p_.ps.sel ? slot_ : ownSlot(p_.lane()); }

bool WorldMode::laneTaps() const { const LaneHead& l = p_.lane(); return l.source == SRC_WORLD && l.world == slot(); }

void WorldMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    for (int i = 0; i < cap::kWorldKnobs && i < kTopKnobs; ++i) setBind(b, i, WorldKnob, i);
    setBind(b, 4, Cycle); setBind(b, 5, Mischief); setBind(b, 6, Quantize); setBind(b, 7, Channel);
}

bool WorldMode::describe(const Bind& bd, int, Cell& c) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    const worlds::WorldDesc* d = worlds::find(w.type);
    switch (bd.id) {
        case WorldKnob: {
            const char* name = d && bd.arg < worlds::kKnobs ? d->knob[bd.arg].name : nullptr;
            c.label.add(name ? name : "-");
            if (!name) { c.dis = true; c.disabledMsg = "THIS SLOT HAS NO WORLD"; return true; }
            c.value.num(w.knobs[bd.arg]);
            c.bar = w.knobs[bd.arg] / 127.0f;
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
        case Channel: {
            c.label.add("CHANNEL");
            const LaneHead& l = p_.lane();
            if (!laneTaps() || !d || !d->channels) {
                c.value.add("-");
                c.dis = true;
                c.disabledMsg = "THIS LANE DOES NOT PLAY THIS WORLD";
                return true;
            }
            const int ch = l.channel < d->channels ? l.channel : d->channels - 1;
            c.value.add(d->channelName[ch] ? d->channelName[ch] : "?");
            c.bar = d->channels > 1 ? ch / (float)(d->channels - 1) : 0.0f;
            return true;
        }
        default: return false;
    }
}

bool WorldMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const WorldSetup& w = p_.pattern().worlds[slot()];
    lo = 0;
    switch (bd.id) {
        case WorldKnob: value = bd.arg < cap::kWorldKnobs ? w.knobs[bd.arg] : 0; hi = lim::kWorldKnob.hi; return true;
        case Cycle: value = w.cycle; hi = cap::kGroundBars; return true;
        case Mischief: value = w.mischief; hi = lim::kWorldKnob.hi; return true;
        case Quantize: value = w.quantize; hi = lim::kQuantize.hi; return true;
        case Channel: {
            const worlds::WorldDesc* d = worlds::find(w.type);
            if (!laneTaps() || !d || !d->channels) return false;
            value = p_.lane().channel; hi = d->channels - 1; return true;
        }
        default: return false;
    }
}

bool WorldMode::apply(const Bind& bd, int d) {
    WorldSetup& w = p_.pattern().worlds[slot()];
    const auto turn = [d](uint8_t& v, int lo, int hi) { v = (uint8_t)clampi(v + d, lo, hi); };
    switch (bd.id) {
        case WorldKnob:
            if (!worlds::find(w.type) || bd.arg >= cap::kWorldKnobs) return true;
            turn(w.knobs[bd.arg], lim::kWorldKnob.lo, lim::kWorldKnob.hi);
            return true;
        case Cycle: turn(w.cycle, 0, cap::kGroundBars); return true;   // (the sequencer takes a new loop on the next bar line)
        case Mischief: turn(w.mischief, lim::kWorldKnob.lo, lim::kWorldKnob.hi); return true;
        case Quantize: turn(w.quantize, lim::kQuantize.lo, lim::kQuantize.hi); return true;
        case Channel: {
            const worlds::WorldDesc* desc = worlds::find(w.type);
            if (!laneTaps() || !desc || !desc->channels) return true;
            turn(p_.lane().channel, 0, desc->channels - 1);
            return true;
        }
        default: return false;
    }
}

// The arrows show the other slot (design 11.3); everything else is the panel's
bool WorldMode::key(Key k) {
    if (k != Key::Left && k != Key::Right) return false;
    slot_ = (int8_t)((slot() + (k == Key::Right ? 1 : cap::kWorldSlots - 1)) % cap::kWorldSlots);
    forLane_ = (int8_t)p_.ps.sel;
    p_.say(slot_ ? "WORLD B" : "WORLD A");
    return true;
}

}  // namespace app
