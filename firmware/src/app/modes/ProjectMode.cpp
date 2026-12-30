#include "app/modes/ProjectMode.h"

#include "app/Row.h"

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/KnobWords.h"
#include "app/Learned.h"
#include "app/MidiMap.h"
#include "app/Panel.h"
#include "app/ProjectMark.h"
#include "app/SongNames.h"
#include "app/ParamIds.h"
#include "app/Cards.h"
#include "app/Starters.h"
#include "app/Toasts.h"
#include "app/modes/SaveMode.h"
#include "app/modes/SoundMode.h"
#include "audio/Sounds.h"
#include "worlds/Registry.h"

namespace app {

bool ProjectMode::info() const { return p_.ps.mode == Mode::Info; }
bool ProjectMode::exportRow() const { return !info() && p_.slot_ >= kCardSlots; }
int ProjectMode::sub() const { return info() ? 1 : exportRow() ? 2 : 0; }

int ProjectMode::taughtRow() const {
    const int n = p_.taughtCount();
    return n ? clampi(taught_, 0, n - 1) : -1;
}
void ProjectMode::setTaughtRow(int i) {
    taught_ = i;
    taughtAt_ = p_.clock().nowMs();
}
void ProjectMode::taughtMoved(int i) {
    if (p_.clock().nowMs() - taughtAt_ >= kHandStaysMs) taught_ = i;
}
int ProjectMode::starter() const { return p_.slot_ >= kNewRow && p_.slot_ < 0 ? p_.slot_ - kNewRow : -1; }

int ProjectMode::ground() const {
    const int g = p_.transport().pat;
    return g < kGrounds ? g : 0;
}
bool ProjectMode::spot(LearnedSpot& s) const {
    const int i = taughtRow();
    return i >= 0 && knobSpot(p_.project(), ground(), p_.controllers().at(i).knob, s);
}
TempEdit ProjectMode::at(const LearnedSpot& s) const {
    return {(uint32_t)((uint8_t*)s.at - (uint8_t*)&p_.project()), 0, (uint8_t)s.wide, 0};
}

void ProjectMode::bindings(Bind b[8]) const {
    if (info()) {
        if (p_.onCables()) {
            // MIDI over SYNC, in over out
            static constexpr Wire kFront[] = {Wire::ClockIn,  Wire::KeysPlay, Wire::Thru,    Wire::Sends,
                                              Wire::PulsesIn, Wire::RateIn,   Wire::RateOut, Wire::PulsesOut};
            if (!p_.ps.knobKey) {
                for (int i = 0; i < 8; ++i) setBind(b, i, Cable, (int)kFront[i]);
                return;
            }
            setBind(b, 0, Cable, (int)Wire::SongChange);
            setBind(b, 1, Cable, (int)Wire::ChordsOn);
            if (p_.lights().brightness()) {
                setBind(b, 2, ScreenLight);
                setBind(b, 3, KeyLights);
                if (p_.lights().hasPhones()) setBind(b, 4, PhonesLevel);
            }
            return;
        }
        if (p_.onTaught()) {
            setBind(b, 4, TaughtAt);
            if (p_.taughtCount()) setBind(b, 5, TaughtKnob);
            return;
        }
        // out, over in
        setBind(b, 0, BD::SendsTo);
        setBind(b, 1, BD::Plays);
        setBind(b, 2, BD::AsNote);
        setBind(b, 3, BD::Patch);
        setBind(b, 4, BD::MidiCh);
        setBind(b, 5, BD::MidiNote);
        setBind(b, 6, BD::PartVoices, p_.ps.sel);
        setBind(b, 7, BD::PartPrio, p_.ps.sel);
        return;
    }
    if (!exportRow()) {
        setBind(b, 0, NameAt);
        setBind(b, 1, NameChar);
        setBind(b, 2, VersionAt);
        setBind(b, 3, NameMade);
    }
    setBind(b, 4, CardSlot);
    if (exportRow()) {
        setBind(b, 5, ExportSong);
        setBind(b, 6, ExportKindB);
    } else setBind(b, 5, PackAt);
}

// The session's choice; Ground 1 when that is an emptied song.
int ProjectMode::exportSong() const {
    const int s = p_.exportSession().song();
    return s == kRowSong && !p_.project().rowLen ? 0 : s;
}

bool ProjectMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    switch (bd.id) {
        case ExportSong: {
            const int s = exportSong();
            c.label.add("EXPORTS");
            if (s == kRowSong) c.value.add("SONG");
            else c.value.ch('G').num(s + 1);
            return true;
        }
        case ExportKindB: {
            static const char* const kKinds[kExportKinds] = {"WAV", "STEMS", "MIDI FILE"};
            c.label.add("EXPORT");
            c.value.add(kKinds[p_.exportSession().kind()]);
            return true;
        }
        case VersionAt: {
            SlotInfo si;
            c.label.add("VERSION");
            const bool has = p_.slot_ >= 0 && p_.cardSlots().info(p_.slot_, si);
            if (!has) c.value.ch('-');
            else if (!si.before) c.value.add("ONLY SAVE");
            else c.value.add(p_.takesBefore() ? "LAST SAVE" : "NEWEST");
            c.dis = !has || !si.before;
            if (c.dis) c.why = Toast::NoSaveBefore;
            return true;
        }
        case NameAt:
        case NameChar:
        case NameMade:
            c.label.add(bd.id == NameAt ? "CURSOR" : bd.id == NameChar ? "CHARACTER" : "NAME");
            if (!names()) {   // a turn says it in full
                SlotInfo si;
                const bool in = p_.undoing().beside.slot == p_.slot_;
                if (in) c.value.add("SAVE FIRST");
                else if (p_.slot_ >= 0 && p_.cardSlots().info(p_.slot_, si)) c.value.add("LOAD FIRST");
                else c.value.ch('-');
                c.dis = true;
                c.why = Toast::NotTheLoadedSong;
                return true;
            }
            if (bd.id == NameMade) c.value.add(nameAt_ && !strcmp(pj.name, nameLast_) ? "MADE UP" : "ITS OWN");
            else if (bd.id == NameAt) c.value.num(cur_ + 1).ch('/').num(kNameLen);
            else if (pj.name[cur_] > ' ') c.value.ch(pj.name[cur_]);
            else c.value.add("SPACE");
            return true;
        case TaughtAt:
            c.label.add("ROW");
            c.dis = !p_.taughtCount();
            if (c.dis) {
                c.value.ch('-');
                c.why = Toast::NothingTaught;
            } else c.value.num(taughtRow() + 1).ch('/').num(p_.taughtCount());
            return true;
        case TaughtKnob: {
            const KnobRef& r = p_.controllers().at(taughtRow()).knob;
            LearnedSpot s;
            c.label.add(ofAll(r) ? "ALL " : "").add(knobWords(pj, ground(), r).knob.c_str());
            if (!spot(s)) {
                c.value.ch('-');
                c.dis = true;
                c.why = Toast::NotInThisSong;
                return true;
            }
            const int v = tempGet(pj, at(s));
            const int row = r.kind == KnobRef::Value && unitIsFx(r.unit) ? fxLockRow(ParamId{r.unit, r.index}) : -1;
            const worlds::KnobStop stop = s.world ? worlds::stopOf(*s.world, (const uint8_t*)s.at - s.knob, s.knob)
                                                  : worlds::KnobStop{0, (int16_t)v};
            if (s.def) formatDisplay(c.value, *s.def, v);
            else if (row >= 0) formatFxValue(c.value, pj.fx, kFxLocks.view[row], kFxLocks.index[row], v);
            else if (r.kind == KnobRef::Value && r.unit == core::unit::Sampler)
                formatParam(c.value, kLanePageIds[r.index / kParamsPerPage], r.index % kParamsPerPage, v, nullptr);
            else if (stop.word) c.value.add(stop.word);
            else c.value.num(stop.shows);
            if (!ofAll(r) && r.at < kLanes && r.kind != KnobRef::World && r.kind != KnobRef::Master)
                c.col = kPartHex[r.at];
            return true;
        }
        case CardSlot: {
            SlotInfo si;
            if (p_.slot_ >= kCardSlots) {
                c.label.add("ROW");
                c.value.add("EXPORT");
                return true;
            }
            if (p_.slot_ < 0) {
                c.label.add("ROW");
                if (p_.slot_ == kDemoRow) c.value.add("DEMO");
                else if (p_.slot_ == kEmptyRow) c.value.add("EMPTY SONG");
                else c.value.add("NEW ").num(p_.slot_ - kNewRow + 1);
                return true;
            }
            c.label.add("ROW");
            c.value.num(p_.slot_ + 1);
            if (!p_.cardSlots().info(p_.slot_, si)) c.value.add(" EMPTY");
            return true;
        }
        case PackAt:
            c.label.add("PACK");
            if (starter() >= 0) c.value.add(kStarterPacks[packOf(starter()).pack].name);
            else c.value.ch('-');
            return true;
        case Cable: {
            const WireDef& d = kWires[bd.arg];
            const int v = p_.transport().wires.get((Wire)bd.arg);
            c.label.add(d.name);
            if (d.choices) c.value.add(d.choices[v]);
            else if (v) c.value.add("CH ").num(v);
            else c.value.add("OFF");
            return true;
        }
        case ScreenLight:
        case KeyLights:
        case PhonesLevel: {
            const Brightness* l = p_.lights().brightness();
            if (!l) return false;
            if (bd.id == PhonesLevel) {
                c.label.add("PHONES");
                c.value.add(l->phones > 0 ? "+" : "").num(l->phones).add(" dB");
                return true;
            }
            c.label.add(bd.id == ScreenLight ? "SCREEN" : "KEY LIGHTS");
            if (bd.id == KeyLights) c.value.add(l->dimKeys ? "DIM" : "FULL");
            else c.value.num(l->screen * 100 / Brightness::kSteps).ch('%');
            return true;
        }
        default: return false;
    }
}

int ProjectMode::firstFree() const {
    int n = kCardSlots;
    SlotInfo si;
    while (n > 0 && !p_.cardSlots().info(n - 1, si)) --n;
    return n;
}

const SlotInfo* ProjectMode::before() const { return p_.takesBefore() ? &before_ : nullptr; }

bool ProjectMode::names() const {
    return !info() && !exportRow() && p_.slot_ >= 0 && p_.undoing().beside.slot == p_.slot_;
}

bool ProjectMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d);
    switch (bd.id) {
        case NameAt:
            if (names()) cur_ = clampi(cur_ + sg, 0, kNameLen - 1);
            return true;
        case NameChar: {
            if (!names()) return true;
            char* s = p_.project().name;
            int n = (int)strnlen(s, kNameLen);
            while (n <= cur_) s[n++] = ' ';
            s[cur_] = nameChar(s[cur_], d);
            while (n > 0 && s[n - 1] == ' ') --n;
            memset(s + n, 0, (size_t)(kNameLen + 1 - n));
            return true;
        }
        case NameMade: {
            if (!names()) return true;
            char* s = p_.project().name;
            if (!nameAt_ || strcmp(s, nameLast_)) {
                memcpy(nameOwn_, s, sizeof(nameOwn_));
                nameFrom_ = projectMark(p_.clean());
                nameAt_ = 0;
            }
            Str<16> made;
            const int to = (int)(nextName(p_.cardSlots(), nameFrom_ + (uint32_t)(nameAt_ + sg), sg, made) - nameFrom_);
            // 0 stands between its two neighbours, whatever is skipped
            nameAt_ = nameAt_ && (nameAt_ < 0) != (to < 0) ? 0 : to;
            memset(s, 0, sizeof(nameOwn_));
            if (nameAt_) memcpy(s, made.c_str(), (size_t)made.size());
            else memcpy(s, nameOwn_, sizeof(nameOwn_));
            memcpy(nameLast_, s, sizeof(nameLast_));
            return true;
        }
        case TaughtAt:
            if (p_.taughtCount()) setTaughtRow(clampi(taughtRow() + sg, 0, p_.taughtCount() - 1));
            return true;
        case TaughtKnob: {
            LearnedSpot s;
            taughtAt_ = p_.clock().nowMs();
            if (!spot(s)) return true;
            // a World's setting covers a run of controller values: start from the one it is sent as
            const int from = tempGet(p_.project(), at(s)), start = ccOf(s, from),
                      was = s.world ? ccValue(s, start) : from;
            int cc = start + (s.down ? -d : d), to = was;
            for (; to == was && cc >= 0 && cc <= kCcTop; cc += s.down ? -sg : sg) to = ccValue(s, cc);
            if (to == was) to = ccValue(s, clampi(cc, 0, kCcTop));
            if (to == was) return true;
            tempPut(p_.project(), at(s), to);
            if (const KnobRef& r = p_.controllers().at(taughtRow()).knob; r.unit == core::unit::Sampler)
                p_.sampleKnobTurned(r.at, kLanePageIds[r.index / kParamsPerPage], r.index % kParamsPerPage);
            return true;
        }
        case CardSlot:
            p_.before_ = -1;
            if (p_.ps.knobKey) {   // from part to part of the shelf
                static constexpr int kShelfStops[] = {kDemoRow, kEmptyRow, 0, kCardSlots};
                int to = p_.slot_;
                for (int at : kShelfStops)
                    if (sg > 0 ? at > p_.slot_ && to == p_.slot_ : at < p_.slot_) to = at;
                p_.slot_ = to;
                return true;
            }
            // The knob skips the empty slots after the first; the arrows go through them.
            if (sg > 0 ? p_.slot_ >= firstFree() : p_.slot_ >= kCardSlots)
                p_.slot_ = sg > 0 ? kCardSlots : clampi(firstFree(), 0, kCardSlots - 1);
            else p_.slot_ = clampi(p_.slot_ + sg, kDemoRow, kCardSlots);
            return true;
        case VersionAt:
            // left: back in time
            p_.before_ = (int8_t)(sg < 0 && p_.slot_ >= 0 && p_.card().slotBefore(p_.slot_, before_) ? p_.slot_ : -1);
            return true;
        case PackAt: {   // from the rows above, the first pack; from below, the last
            const int at = starter() >= 0 ? packOf(starter()).pack : p_.slot_ < kNewRow ? -1 : kStarterPackCount;
            const int to = at + sg;
            if (to >= 0 && to < kStarterPackCount) p_.slot_ = kNewRow + packFirst(to);
            return true;
        }
        case ExportSong:
            p_.exportSession().setSong(clampi(exportSong() + sg, p_.project().rowLen ? kRowSong : 0, kGrounds - 1));
            return true;
        case ExportKindB:
            p_.exportSession().setKind(clampi(p_.exportSession().kind() + sg, 0, kExportKinds - 1));
            return true;
        case Cable: {
            Wires& w = p_.transport().wires;
            w.set((Wire)bd.arg, w.get((Wire)bd.arg) + sg);
            return true;
        }
        case ScreenLight:
        case KeyLights:
        case PhonesLevel: {
            const Brightness* l = p_.lights().brightness();
            if (!l) return true;
            Brightness b = *l;
            if (bd.id == ScreenLight) b.screen = (uint8_t)clampi(b.screen + sg, 1, Brightness::kSteps);
            else if (bd.id == KeyLights) b.dimKeys = sg < 0;
            else b.phones = (int8_t)clampi(b.phones + sg, Brightness::kPhonesLow, Brightness::kPhonesTop);
            p_.lights().setBrightness(b);
            return true;
        }
        default: return false;
    }
}

bool ProjectMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case NameAt:
            if (!names()) return false;
            value = cur_;
            lo = 0;
            hi = kNameLen - 1;
            return true;
        case ExportSong:
            value = exportSong();
            lo = p_.project().rowLen ? kRowSong : 0;
            hi = kGrounds - 1;
            return true;
        case VersionAt:
            value = p_.takesBefore() ? 0 : 1;
            lo = 0;
            hi = 1;
            return true;
        case PackAt:
            if (starter() < 0) return false;
            value = packOf(starter()).pack;
            lo = 0;
            hi = kStarterPackCount - 1;
            return true;
        case ExportKindB:
            value = p_.exportSession().kind();
            lo = 0;
            hi = kExportKinds - 1;
            return true;
        case TaughtAt:
            if (!p_.taughtCount()) return false;
            value = taughtRow();
            lo = 0;
            hi = p_.taughtCount() - 1;
            return true;
        case TaughtKnob: {
            LearnedSpot s;
            if (!spot(s)) return false;
            value = ccOf(s, tempGet(p_.project(), at(s)));
            lo = 0;
            hi = kCcTop;
            return true;
        }
        case CardSlot:
            value = p_.slot_;
            lo = kDemoRow;
            hi = kCardSlots;
            return true;
        case ScreenLight:
        case KeyLights:
        case PhonesLevel: {
            const Brightness* l = p_.lights().brightness();
            if (!l) return false;
            if (bd.id == PhonesLevel) {
                value = l->phones;
                lo = Brightness::kPhonesLow;
                hi = Brightness::kPhonesTop;
                return true;
            }
            const bool screen = bd.id == ScreenLight;
            value = screen ? l->screen : !l->dimKeys;
            lo = screen ? 1 : 0;
            hi = screen ? Brightness::kSteps : 1;
            return true;
        }
        case Cable:
            value = p_.transport().wires.get((Wire)bd.arg);
            lo = 0;
            hi = kWires[bd.arg].top;
            return true;
        default: return false;
    }
}

bool ProjectMode::key(Key k) {
    switch (k) {
        case Key::Left:
        case Key::Right: {
            if (info()) return false;
            const int to = p_.slot_ + (k == Key::Left ? -1 : 1);
            if (to < kDemoRow || to > kCardSlots) {
                p_.say(to < kDemoRow ? Toast::LineStart : Toast::LineEnd);
                return true;
            }
            p_.slot_ = to;
            p_.before_ = -1;
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (info()) {
                p_.playShow();
                return true;
            }
            if (exportRow()) {
                p_.exportSong();
                return true;
            }
            p_.loadSlot();
            p_.dirty();
            return true;
        case Key::Copy:
        case Key::Paste:
            if (info()) return false;
            if (k == Key::Copy) p_.copySlot();
            else p_.pasteSlot();
            return true;
        case Key::Clear:
            if (p_.onTaught() && p_.taughtCount()) {
                p_.forgetTaught(taughtRow());
                p_.dirty();
                return true;
            }
            if (p_.onCables()) {
                p_.clearCables();
                p_.dirty();
                return true;
            }
            if (info() || exportRow()) p_.say(Toast::NothingToClear);
            else p_.deleteSlot();
            return true;
        default: return false;
    }
}

}   // namespace app
