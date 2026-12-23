#include "app/modes/HarmonyMode.h"

#include "app/Panel.h"
#include "app/Toasts.h"
#include "worlds/Registry.h"

namespace app {

namespace {
// ADVANCE's stops: 0 the BAR, then every channel of the world in slot A, then of B's (an empty slot has none)
int channelsOf(const Ground& g, int slot) {
    const worlds::WorldDesc* d = worlds::find(g.worlds[slot].type);
    return d ? d->channels : 0;
}
int advanceStops(const Ground& g) {
    int n = 1;
    for (int s = 0; s < cap::kWorldSlots; ++s) n += channelsOf(g, s);
    return n;
}
int advanceStop(const Ground& g) {   // -1: a world or channel the Ground no longer has
    if (g.prog.advance != ADV_WORLD) return 0;
    int n = 1;
    for (int s = 0; s < g.prog.world && s < cap::kWorldSlots; ++s) n += channelsOf(g, s);
    return g.prog.world < cap::kWorldSlots && g.prog.channel < channelsOf(g, g.prog.world) ? n + g.prog.channel : -1;
}
}  // namespace

void HarmonyMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    static constexpr BD kRows[] = {BD::Key, BD::Scale, BD::ProgStack, BD::ProgSpread, BD::ProgRate, BD::ProgLength, BD::ProgWander};
    for (int i = 0; i < (int)(sizeof(kRows) / sizeof(kRows[0])); ++i) setBind(b, i, kRows[i]);
    setBind(b, (int)(sizeof(kRows) / sizeof(kRows[0])), Advance);
}

bool HarmonyMode::describe(const Bind& bd, int, Cell& c) const {
    if (bd.id != Advance) return false;
    const Ground& g = p_.pattern();
    const int at = advanceStop(g), n = advanceStops(g);
    c.label.add("ADVANCE");
    if (n == 1 && at == 0) { c.dis = true; c.why = Toast::NoWorldInSlot; }
    if (at == 0) c.value.add("BAR");
    else if (at < 0) c.value.add("NOTHING");   // (its world has gone: the chords stay where they are)
    else {
        const int slot = g.prog.world, ch = g.prog.channel;   // (read again, and asked again: another song can have landed since `at`)
        const worlds::WorldDesc* d = slot < cap::kWorldSlots ? worlds::find(g.worlds[slot].type) : nullptr;
        const char* name = d && ch < d->channels ? d->channelName[ch] : nullptr;
        c.value.add(slot ? "B " : "A ").add(name ? name : "?");
    }
    c.bar = n > 1 && at > 0 ? at / (float)(n - 1) : 0.0f;
    return true;
}

bool HarmonyMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    if (bd.id != Advance) return false;
    const int at = advanceStop(p_.pattern());
    lo = 0;
    value = at < 0 ? 0 : at;
    hi = advanceStops(p_.pattern()) - 1;
    return true;
}

bool HarmonyMode::apply(const Bind& bd, int d) {
    if (bd.id != Advance) return false;
    Ground& g = p_.pattern();
    const int at = advanceStop(g), n = advanceStops(g);
    int to = clampi((at < 0 ? 0 : at) + (d > 0 ? 1 : -1), 0, n - 1);
    g.prog.advance = to ? ADV_WORLD : ADV_BAR;
    if (!to) return true;
    --to;
    int s = 0;
    while (to >= channelsOf(g, s)) to -= channelsOf(g, s++);
    g.prog.world = (uint8_t)s;
    g.prog.channel = (uint8_t)to;
    return true;
}

int HarmonyMode::slot() const {
    if (ground_ != p_.transport().pat) return 0;   // (its chords are written from the first)
    const int len = clampi(p_.pattern().prog.length, 1, cap::kChordSlots);
    return slot_ < len ? slot_ : len - 1;
}

void HarmonyMode::toSlot(int s) {
    slot_ = (uint8_t)s;
    ground_ = (uint8_t)p_.transport().pat;
}

void HarmonyMode::writeSlot(int degree, bool borrow) {
    Progression& pg = p_.pattern().prog;
    const int len = clampi(pg.length, 1, cap::kChordSlots), s = slot();
    pg.slots[s].degree = (uint8_t)clampi(degree, lim::kChordDegree.lo, lim::kChordDegree.hi);
    pg.slots[s].flags = (uint8_t)(borrow ? pg.slots[s].flags | kSlotBorrow : pg.slots[s].flags & ~kSlotBorrow);
    toSlot((s + 1) % len);
    p_.dirty();
}

void HarmonyMode::setFace(int f) {
    face_ = (uint8_t)(f > HARMONY && f < FACES ? f : HARMONY);
    p_.dirty();
}

bool HarmonyMode::key(Key k) {
    Progression& pg = p_.pattern().prog;
    const int len = clampi(pg.length, 1, cap::kChordSlots);
    switch (k) {
        case Key::Left: case Key::Right:   // SHIFT + an arrow: the slot cursor (the arrows alone are the faces)
            if (!p_.ps.shift) return false;
            toSlot((slot() + (k == Key::Right ? 1 : len - 1)) % len);
            p_.dirty();
            return true;
        case Key::Up: case Key::Down: {   // + and −: the slot's degree, I..VII round
            ChordSlot& s = pg.slots[slot()];
            const int n = lim::kChordDegree.hi + 1;
            s.degree = (uint8_t)mod(s.degree + (k == Key::Up ? 1 : -1), n);
            if (p_.transport().playing && p_.transport().chordSlot == slot()) {   // (its panel shows the chord that sounds until the next one)
                const Project& pj = p_.project();
                const int scale = s.flags & kSlotBorrow ? parallelScale(pj.scale) : pj.scale;
                int iv[kMaxChordNotes];
                Str<12> name;
                const int n = stackedChord(scale, s.degree, pg.stack, iv);
                chordName(name, chordRoot(pj.key, scale, s.degree), iv, n, pj);
                p_.say(Toast::SlotIsNow, name.c_str(), slot() + 1);
            }
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (p_.ps.shift) {
                p_.undoing().name("TURNAROUND");
                pg.turnaround ^= 1;
                p_.say(pg.turnaround ? Toast::TurnaroundOn : Toast::TurnaroundOff);
                return true;
            }
            pg.slots[slot()].flags ^= kSlotBorrow;
            p_.say(pg.slots[slot()].flags & kSlotBorrow ? Toast::Borrowed : Toast::InKey);
            return true;
        default: return false;
    }
}

}  // namespace app
