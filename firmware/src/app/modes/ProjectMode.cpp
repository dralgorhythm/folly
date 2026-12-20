#include "app/modes/ProjectMode.h"

#include "app/Fmt.h"
#include "app/MidiMap.h"
#include "app/Panel.h"
#include "audio/Sounds.h"

namespace app {

void ProjectMode::bindings(Bind b[8]) const {
    if (sub_ == 1) { setBind(b, 0, MidiLane); setBind(b, 1, BD::MidiCh); setBind(b, 2, BD::MidiNote); setBind(b, 3, MidiShared); return; }
    if (sub_ == 2) { setBind(b, 4, ExportSong); setBind(b, 5, ExportKindB); return; }
    setBind(b, 0, BD::Key); setBind(b, 1, BD::Scale); setBind(b, 2, BD::Tempo); setBind(b, 3, BD::Swing); setBind(b, 4, CardSlot); setBind(b, 5, ClockSrc);
}

bool ProjectMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    switch (bd.id) {
        case ExportSong: c.label.add("PATTERN"); c.value.ch('P').num(p_.exportSession().song() + 1); return true;   // (songs left the model: a Ground plays once)
        case ExportKindB: { static const char* const kKinds[kExportKinds] = {"WAV", "STEMS", "MIDI FILE"}; c.label.add("EXPORT"); c.value.add(kKinds[p_.exportSession().kind()]); return true; }
        case CardSlot: {
            SlotInfo si;
            if (p_.slot_ < 0) {
                c.label.add("FACTORY");
                c.value.ch('F').num(p_.slot_ + kFactoryProjects + 1);
                return true;
            }
            c.label.add("CARD SLOT");
            c.value.num(p_.slot_ + 1);
            if (!p_.cardSlots().info(p_.slot_, si)) c.value.add(" EMPTY");
            return true;
        }
        case ClockSrc:   // the project's clock (the GLOBAL page's CLOCK until the L11 cut; every sound holds the same value, sound 0's is read)
            c.label.add(pageDef(PG_GLOB).p[kGlobClock].name);
            formatParam(c.value, PG_GLOB, kGlobClock, audio::sounds::clockSource(pj), nullptr);
            return true;
        case MidiLane:
            c.label.add("LANE"); c.value.add("LANE ").num(midiLane_ + 1); c.col = kPartHex[midiLane_];
            return true;
        case MidiShared: {
            const int ch = pj.sounds[midiLane_].midiCh, n = ch ? lanesOnChannel(pj, ch) : 0;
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
        case CardSlot: p_.slot_ = clampi(p_.slot_ + sg, -kFactoryProjects, kCardSlots - 1); return true;
        case ExportSong: p_.exportSession().setSong(clampi(p_.exportSession().song() + sg, 0, kGrounds - 1)); return true;
        case ExportKindB: p_.exportSession().setKind(clampi(p_.exportSession().kind() + sg, 0, kExportKinds - 1)); return true;
        case MidiLane: midiLane_ = clampi(midiLane_ + sg, 0, kLanes - 1); return true;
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
        case CardSlot: value = p_.slot_; lo = -kFactoryProjects; hi = kCardSlots - 1; return true;
        case MidiLane: value = midiLane_; lo = 0; hi = kLanes - 1; return true;
        case ClockSrc: value = audio::sounds::clockSource(p_.project()); lo = pageDef(PG_GLOB).p[kGlobClock].min; hi = pageDef(PG_GLOB).p[kGlobClock].max; return true;
        default: return false;
    }
}

bool ProjectMode::key(Key k) {
    switch (k) {
        case Key::Info: cycleView(); return true;
        case Key::Up: case Key::Down: {   // the list: the lane in the MIDI view, else the card's slots
            const int dir = k == Key::Up ? -1 : 1;
            if (sub_ == 1) midiLane_ = clampi(midiLane_ + dir, 0, kLanes - 1);
            else p_.slot_ = clampi(p_.slot_ + dir, -kFactoryProjects, kCardSlots - 1);
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (sub_ == 2) { p_.exportSong(); return true; }
            if (sub_ == 1) { p_.say("LOAD AND SAVE ARE IN PROJECT 1/3: PRESS INFO"); return true; }   // the MIDI view
            if (p_.ps.shift) p_.saveSlot(); else p_.loadSlot();
            p_.dirty();
            return true;
        case Key::Clear: if (p_.ps.shift) return false; p_.deleteSlot(); return true;   // (SHIFT + CLEAR is the undo: the same everywhere)
        default: return false;
    }
}

void ProjectMode::cycleView() {
    static const char* const kViews[3] = {"PROJECT 1/3: KEY AND CARD", "PROJECT 2/3: MIDI", "PROJECT 3/3: EXPORT"};
    sub_ = (sub_ + 1) % 3;
    p_.say(kViews[sub_]);
}

}  // namespace app
