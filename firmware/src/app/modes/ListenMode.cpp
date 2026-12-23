#include "app/modes/ListenMode.h"

#include "app/ListenFrom.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "core/Id.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace app {

namespace {
constexpr int kTopKnobs = cap::kListenPoints;   // DEPTH over FROM, one column per point
static_assert(2 * cap::kListenPoints <= cap::kPageKnobs, "four DEPTH knobs over four FROM knobs");
const engines::ListenPoint kNone{};
const char* const kModeNames[kMoverFollows] = {"SMOOTH", "PER HIT", "PER BAR"};
}  // namespace

const char* ListenMode::modeName(int m) { return m >= 0 && m < kMoverFollows ? kModeNames[m] : "-"; }

const engines::ListenPoint& ListenMode::point(int i) const {
    const engines::EngineDesc* d = engines::find(p_.sound().engine);
    return d && i >= 0 && i < cap::kListenPoints ? d->listen[i] : kNone;
}

void ListenMode::fromName(int f, Text& out) const {
    if (f <= 0) { out.add("OFF"); return; }
    if (f >= kListenVelFrom) { out.add(f == kListenVelFrom ? "VEL" : "VALUE"); return; }
    const bool zero = f >= kListenZeroFrom;
    const int at = f - (zero ? kListenZeroFrom : kListenWorldFrom), slot = at / cap::kReadings, index = at % cap::kReadings;
    const worlds::WorldDesc* w = worlds::find(zero ? core::unit::Transport : p_.pattern().worlds[slot].type);
    const char* r = w ? w->readingName[index] : nullptr;
    if (!zero) out.ch(slot ? 'B' : 'A').ch(' ');
    if (r) out.add(r); else if (w) out.num(index + 1); else out.ch('-');
}

void ListenMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    for (int i = 0; i < kTopKnobs; ++i) { setBind(b, i, Depth, i); setBind(b, kTopKnobs + i, From, i); }
}

bool ListenMode::describe(const Bind& bd, int, Cell& c) const {
    if (bd.id != Depth && bd.id != From) return false;
    const int i = bd.arg;
    const engines::ListenPoint& pt = point(i);
    const Mover& l = p_.sound().movers[i];
    if (!pt.name) {
        c.label.add(bd.id == Depth ? "DEPTH" : "FROM");
        c.value.add("-");
        c.dis = true;
        c.why = Toast::NoListenHere;
        return true;
    }
    if (bd.id == Depth) {
        c.label.add(pt.name);
        if (l.depth > 0) c.value.ch('+');
        c.value.num(l.depth / 10);   // shown as -100..+100
        c.bar = (l.depth - lim::kDepth.lo) / (float)(lim::kDepth.hi - lim::kDepth.lo);
        c.idle = l.source == MSRC_OFF;   // a DEPTH with nothing to scale does nothing
        return true;
    }
    c.label.add("FROM");   // (its sample mode, which SHIFT turns, is drawn under the column)
    fromName(listenFrom(l.source), c.value);
    c.bar = listenFrom(l.source) / (float)(kListenFroms - 1);
    return true;   // (never greyed, DEPTH at 0 or not: it is the knob a column starts with)
}

float ListenMode::bar(const Bind& bd) const {
    if (bd.id != Depth && bd.id != From) return -1.0f;
    if (!point(bd.arg).name) return -1.0f;
    const Mover& l = p_.sound().movers[bd.arg];
    return bd.id == Depth ? (l.depth - lim::kDepth.lo) / (float)(lim::kDepth.hi - lim::kDepth.lo) : listenFrom(l.source) / (float)(kListenFroms - 1);
}

bool ListenMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != Depth && bd.id != From) return false;
    if (!point(bd.arg).name) return false;
    const Mover& l = p_.sound().movers[bd.arg];
    if (bd.id == Depth) { value = l.depth; lo = lim::kDepth.lo; hi = lim::kDepth.hi; }
    else { value = listenFrom(l.source); lo = 0; hi = kListenFroms - 1; }
    return true;
}

bool ListenMode::apply(const Bind& bd, int d) {
    if (bd.id != Depth && bd.id != From) return false;
    const engines::ListenPoint& pt = point(bd.arg);
    if (!pt.name || !d) return true;
    Mover& l = p_.sound().movers[bd.arg];   // (this page's column i is mover i, on the engine's point i)
    l.target = (uint8_t)bd.arg;
    if (bd.id == Depth) {   // a detent is 1% (10 of the stored 1000); a mover's DEPTH is one aligned int16 store, safe beside the interrupt
        l.depth = (int16_t)clampi(l.depth + d * 10, lim::kDepth.lo, lim::kDepth.hi);
        return true;
    }
    if (p_.ps.shift) {   // the next mode the point allows, either way round
        int m = moverFollow(l.follow, pt.modes);
        for (int k = 0; k < kMoverFollows; ++k) {
            m = (m + (d > 0 ? 1 : kMoverFollows - 1)) % kMoverFollows;
            if (pt.modes & (1u << m)) break;
        }
        l.follow = (uint8_t)m;
        p_.say(Toast::Name, modeName(m));
        return true;
    }
    l.source = listenSource(listenFrom(l.source) + d);
    return true;
}

}  // namespace app
