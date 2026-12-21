#include "app/modes/ProjectMode.h"

#include "app/Fmt.h"
#include "app/MidiMap.h"
#include "app/Panel.h"
#include "app/Cards.h"
#include "audio/Sounds.h"

namespace app {

// (Panel's, declared there: here, with the one mode that asks, so a build without MEMORY links neither table for it)
int Panel::starterCount() {
    int n = 0;
    for (const CardDef& c : kDeck) n += c.suit == CardSuit::Starter;
    return n;
}
const CardDef& Panel::starterCard(int i) {
    for (const CardDef& c : kDeck)
        if (c.suit == CardSuit::Starter && i-- == 0) return c;
    return kDeck[0];   // (out of range: never, the callers clamp)
}


bool ProjectMode::info() const { return p_.ps.mode == Mode::Info; }
bool ProjectMode::exportRow() const { return !info() && p_.slot_ >= kCardSlots; }
bool ProjectMode::newRow() const { return !info() && p_.slot_ == kNewSlot; }
int ProjectMode::sub() const { return info() ? 1 : exportRow() ? 2 : 0; }

void ProjectMode::bindings(Bind b[8]) const {
    if (info()) {
        if (row_ == 0) {
            setBind(b, 0, ClockSrc);   // (KEY and SCALE are HARMONY's, INFO's face one: H04)
            setBind(b, 4, BD::TempRelease); setBind(b, 5, BD::TempLand);   // TEMP's, per project (design L12)
            return;
        }
        setBind(b, 0, BD::MidiCh); setBind(b, 1, BD::MidiNote); setBind(b, 2, MidiShared);
        setBind(b, 4, BD::PartVoices, row_ - 1); setBind(b, 5, BD::PartPrio, row_ - 1);   // the lane's sound's setup, off MIX since design 5 (C4)
        return;
    }
    setBind(b, 4, CardSlot);
    if (exportRow()) { setBind(b, 5, ExportSong); setBind(b, 6, ExportKindB); }
    if (newRow()) setBind(b, 5, StarterPick);
}

bool ProjectMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    switch (bd.id) {
        case ExportSong: c.label.add("GROUND"); c.value.ch('G').num(p_.exportSession().song() + 1); return true;   // (songs left the model: a Ground plays once)
        case ExportKindB: { static const char* const kKinds[kExportKinds] = {"WAV", "STEMS", "MIDI FILE"}; c.label.add("EXPORT"); c.value.add(kKinds[p_.exportSession().kind()]); return true; }
        case CardSlot: {
            SlotInfo si;
            if (p_.slot_ >= kCardSlots) { c.label.add("ROW"); c.value.add("EXPORT"); return true; }
            if (p_.slot_ == kNewSlot) { c.label.add("ROW"); c.value.add("NEW"); return true; }
            if (p_.slot_ < 0) {
                c.label.add("ROW");
                c.value.ch('F').num(p_.slot_ + kFactoryProjects + 1);
                return true;
            }
            c.label.add("ROW");
            c.value.num(p_.slot_ + 1);
            if (!p_.cardSlots().info(p_.slot_, si)) c.value.add(" EMPTY");
            return true;
        }
        case ClockSrc:   // the project's clock (the GLOBAL page's CLOCK until the L11 cut; every sound holds the same value, sound 0's is read)
            c.label.add(pageDef(PG_GLOB).p[kGlobClock].name);
            formatParam(c.value, PG_GLOB, kGlobClock, audio::sounds::clockSource(pj), nullptr);
            return true;
        case StarterPick:   // the Starter the NEW row deals: its card's name
            c.label.add("STARTER");
            c.value.upper(Panel::starterCard(p_.starter_).name);
            return true;
        case MidiShared: {
            const int ch = pj.sounds[midiLane()].midiCh, n = ch ? lanesOnChannel(pj, ch) : 0;
            c.label.add("ON CHANNEL");
            if (!ch) c.value.add(GLYPH_ENDASH);
            else if (n == 1) c.value.add("ALONE");
            else c.value.num(n).add(" LANES");
            c.ro = true;
            return true;
        }
        default: return false;
    }
}

bool ProjectMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case CardSlot: p_.slot_ = clampi(p_.slot_ + sg, kNewSlot, kCardSlots); return true;   // (kCardSlots: the EXPORT row)
        case StarterPick: p_.starter_ = clampi(p_.starter_ + sg, 0, Panel::starterCount() - 1); return true;
        case ExportSong: p_.exportSession().setSong(clampi(p_.exportSession().song() + sg, 0, kGrounds - 1)); return true;
        case ExportKindB: p_.exportSession().setKind(clampi(p_.exportSession().kind() + sg, 0, kExportKinds - 1)); return true;
        case ClockSrc: {
            const ParamDef& def = pageDef(PG_GLOB).p[kGlobClock];
            const int16_t v = (int16_t)clampi(audio::sounds::clockSource(p_.project()) + sg, def.min, def.max);
            for (Sound& q : p_.project().sounds) audio::sounds::pagesOf(q)[PG_GLOB][kGlobClock] = v;
            return true;
        }
        default: return false;
    }
}

bool ProjectMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case ExportSong: value = p_.exportSession().song(); lo = 0; hi = kGrounds - 1; return true;
        case ExportKindB: value = p_.exportSession().kind(); lo = 0; hi = kExportKinds - 1; return true;
        case CardSlot: value = p_.slot_; lo = kNewSlot; hi = kCardSlots; return true;
        case StarterPick: value = p_.starter_; lo = 0; hi = Panel::starterCount() - 1; return true;
        case ClockSrc: value = audio::sounds::clockSource(p_.project()); lo = pageDef(PG_GLOB).p[kGlobClock].min; hi = pageDef(PG_GLOB).p[kGlobClock].max; return true;
        default: return false;
    }
}

bool ProjectMode::key(Key k) {
    switch (k) {
        case Key::Up: case Key::Down: {   // the list's row
            const int dir = k == Key::Up ? -1 : 1;
            if (info()) row_ = clampi(row_ + dir, 0, kLanes);
            else p_.slot_ = clampi(p_.slot_ + dir, kNewSlot, kCardSlots);
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (info()) return true;
            if (exportRow()) { p_.exportSong(); return true; }
            if (p_.ps.shift) p_.saveSlot(); else p_.loadSlot();
            p_.dirty();
            return true;
        case Key::Clear:
            if (p_.ps.shift) return false;   // (SHIFT + CLEAR is the undo: the same everywhere)
            if (!info() && !exportRow()) p_.deleteSlot();
            return true;
        default: return false;
    }
}

}  // namespace app
