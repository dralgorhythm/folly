#include "app/modes/ListenMode.h"

#include "app/ListenFrom.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "audio/Listens.h"
#include "core/Id.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace app {

namespace {
constexpr int kTopKnobs = cap::kListenPoints;   // DEPTH over FROM, one column per point
static_assert(2 * cap::kListenPoints <= cap::kPageKnobs, "four DEPTH knobs over four FROM knobs");
const engines::ListenPoint kNone{};
const char* const kModeNames[kListenModes] = {"SMOOTH", "PER HIT", "PER BAR"};
}  // namespace

const char* ListenMode::modeName(int m) { return m >= 0 && m < kListenModes ? kModeNames[m] : "-"; }

const engines::ListenPoint& ListenMode::point(int i) const {
    const engines::EngineDesc* d = engines::find(p_.sound().engine);
    return d && i >= 0 && i < cap::kListenPoints ? d->listen[i] : kNone;
}

void ListenMode::fromName(int f, Text& out) const {
    if (f <= 0) { out.add("OFF"); return; }
    Listen c{};
    setListenFrom(c, f);
    switch (c.source) {
        case LSRC_WORLD: {
            const worlds::WorldDesc* w = worlds::find(p_.pattern().worlds[c.slot].type);
            const char* r = w ? w->readingName[c.index] : nullptr;
            out.ch(c.slot ? 'B' : 'A').ch(' ');
            if (r) out.add(r); else if (w) out.num(c.index + 1); else out.ch('-');
            return;
        }
        case LSRC_ZERO: {
            const worlds::WorldDesc* z = worlds::find(core::unit::Transport);
            const char* r = z ? z->readingName[c.index] : nullptr;
            if (r) out.add(r); else out.num(c.index + 1);
            return;
        }
        case LSRC_VEL: out.add("VEL"); return;
        case LSRC_VALUE: out.add("VALUE"); return;
        default: out.add("OFF"); return;
    }
}

void ListenMode::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    for (int i = 0; i < kTopKnobs; ++i) { setBind(b, i, Depth, i); setBind(b, kTopKnobs + i, From, i); }
}

bool ListenMode::describe(const Bind& bd, int, Cell& c) const {
    if (bd.id != Depth && bd.id != From) return false;
    const int i = bd.arg;
    const engines::ListenPoint& pt = point(i);
    const Listen& l = p_.sound().listens[i];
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
        c.idle = l.source == LSRC_OFF;   // a DEPTH with nothing to scale does nothing
        return true;
    }
    c.label.add("FROM");   // (its sample mode, which SHIFT turns, is drawn under the column)
    fromName(listenFrom(l), c.value);
    c.bar = listenFrom(l) / (float)(kListenFroms - 1);
    return true;   // (never greyed, DEPTH at 0 or not: it is the knob a column starts with)
}

float ListenMode::bar(const Bind& bd) const {
    if (bd.id != Depth && bd.id != From) return -1.0f;
    if (!point(bd.arg).name) return -1.0f;
    const Listen& l = p_.sound().listens[bd.arg];
    return bd.id == Depth ? (l.depth - lim::kDepth.lo) / (float)(lim::kDepth.hi - lim::kDepth.lo) : listenFrom(l) / (float)(kListenFroms - 1);
}

bool ListenMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != Depth && bd.id != From) return false;
    if (!point(bd.arg).name) return false;
    const Listen& l = p_.sound().listens[bd.arg];
    if (bd.id == Depth) { value = l.depth; lo = lim::kDepth.lo; hi = lim::kDepth.hi; }
    else { value = listenFrom(l); lo = 0; hi = kListenFroms - 1; }
    return true;
}

bool ListenMode::apply(const Bind& bd, int d) {
    if (bd.id != Depth && bd.id != From) return false;
    const engines::ListenPoint& pt = point(bd.arg);
    if (!pt.name || !d) return true;
    Listen& l = p_.sound().listens[bd.arg];
    if (bd.id == Depth) {   // a detent is 1% (10 of the stored 1000); a column's DEPTH is one aligned int16 store, safe beside the interrupt
        l.depth = (int16_t)clampi(l.depth + d * 10, lim::kDepth.lo, lim::kDepth.hi);
        return true;
    }
    if (p_.ps.shift) {   // the next mode the point allows, either way round
        int m = audio::listenMode(l.mode, pt.modes);
        for (int k = 0; k < kListenModes; ++k) {
            m = (m + (d > 0 ? 1 : kListenModes - 1)) % kListenModes;
            if (pt.modes & (1u << m)) break;
        }
        l.mode = (uint8_t)m;
        p_.say(Toast::Name, modeName(m));
        return true;
    }
    Listen n = l;   // source, slot and index together: built aside, then stored a byte at a time with the source last, which the interrupt checks first
    setListenFrom(n, listenFrom(l) + d);
    l.source = LSRC_OFF;
    l.slot = n.slot;
    l.index = n.index;
    l.source = n.source;
    return true;
}

}  // namespace app
