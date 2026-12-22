#include "app/modes/SoundMode.h"

#include "app/KnobTravel.h"
#include "app/Looper.h"
#include "app/Slicer.h"
#include "app/Panel.h"
#include "app/SampleLib.h"
#include "app/Toasts.h"
#include "audio/Listens.h"
#include "audio/Sounds.h"
#include "app/WaveLib.h"
#include "app/modes/Views.h"
#include "engines/ColourParams.h"
#include "engines/ListenLaw.h"
#include "engines/Prism.h"
#include "engines/Registry.h"

#include <math.h>

namespace app {

namespace {
const char* (*gBankName)(int) = nullptr;
}
void setBankNames(const char* (*name)(int id)) { gBankName = name; }

// The sampler's GRIT, as core::kDown on an engine's knob: fewer bits and a lower rate are more grit, so a turn right goes there.
static bool countsDown(const ParamDef& p) { return p.unit == Unit::Bits || p.unit == Unit::Rate; }
static float pageBar(const ParamDef& p, int v, int lo, int hi) {
    if (hi <= lo) return 0.0f;
    return (float)(countsDown(p) ? hi - v : v - lo) / (float)(hi - lo);
}

void formatDisplay(Text& out, const core::ParamDef& d, int v) {
    using core::Display;
    switch (d.show) {
        case Display::List: out.add(d.list && v >= d.lo && v <= d.hi ? d.list[v - d.lo] : "?"); break;
        case Display::Permille: out.num((v + 5) / 10).ch('%'); break;
        case Display::Bipolar: out.sgn(v / 10).ch('%'); break;
        case Display::Pitch: {   // tenths of a MIDI semitone: the note and its frequency
            static const char* const kNotes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            const int semi = (v + 5) / 10;
            const double hz = 440.0 * exp2f((v / 10.0f - 69.0f) / 12.0f);
            out.add(kNotes[((semi % 12) + 12) % 12]).num(semi / 12 - 1).ch(' ');
            if (hz < 1000.0) out.num((long)(hz + 0.5)); else out.fixed(hz / 1000.0, 1).ch('k');
            out.add("Hz");
            break;
        }
        case Display::Semis: if (v > 0) out.ch('+'); out.fixed(v / 10.0, 1).add(" st"); break;
        case Display::Ms: if (v >= 1000) out.fixed(v / 1000.0, 2).add(" s"); else out.num(v).add(" ms"); break;
        case Display::TenthMs: out.fixed(v / 10.0, 1).add(" ms"); break;
        case Display::TenthDb:
            if (v <= d.lo && d.lo <= -600) out.add("OFF");
            else { if (v > 0) out.ch('+'); out.fixed(v / 10.0, 1).add(" dB"); }
            break;
        case Display::Cycle: out.num((v * 360 + 500) / 1000).add(" deg"); break;
        case Display::Bank: {
            const char* n = v >= 0 && gBankName ? gBankName(v) : nullptr;
            if (v < 0) out.add("BUILT-IN");
            else if (n && *n) out.add(n);
            else out.num(v);
            break;
        }
        case Display::Sample: {
            const SampleLib* lib = sampleLib();
            if (lib && v >= 0 && v < lib->count) out.add(lib->items[v].name);
            else out.num(v);
            break;
        }
        case Display::Hz:
            if (v <= 0) out.add("OFF"); else if (v < 1000) out.num(v).add(" Hz"); else out.fixed(v / 1000.0, 1).add(" kHz");
            break;
        case Display::CentiHz: out.fixed(v / 100.0, 2).add(" Hz"); break;
        case Display::HectoHz: if (v <= d.lo || v >= d.hi) out.add("OFF"); else out.fixed(v / 10.0, 1).add(" kHz"); break;
        case Display::Bits: if (v <= d.lo || v >= d.hi) out.add("OFF"); else out.num(v).add(" bit"); break;
        case Display::Crush: if (v <= 0) out.add("OFF"); else out.fixed(10.0 - v * 0.008, 1).add(" bit"); break;
        default: out.num(v); break;
    }
}

void shownParams(const Ground& g, int pos, const Sound& so, int16_t* out, int n) {
    for (int i = 0; i < n; ++i) out[i] = (int16_t)(pos >= 0 ? lockValue(g, pos, (uint8_t)i, so.params[i]) : so.params[i]);
}

// An engine whose own pages leave COLOUR+ no room under the COLOUR key (PRISM): a free knob on such a page is COLOUR's DRIFT.
static bool noColourPlus(UnitId engine) { return faceOf(Place::Colour, engine, facesOf(Place::Colour, engine) - 1).page != kFaceColourDeep; }

bool SoundMode::descKnob(int page, int arg, DescKnob& k) const {
    if (arg < 0 || arg >= cap::kPageKnobs) return false;
    Sound& so = const_cast<Panel&>(p_).sound();
    if (page == kFaceColour || page == kFaceColourDeep) {
        const uint8_t i = (page == kFaceColour ? engines::colour::kPage : engines::colour::kDeepPage).knob[arg];
        if (i == engines::kNoParam || i >= engines::colour::kParams || i >= cap::kColourParams) return false;
        k = DescKnob{&engines::colour::kParamDefs[i], &so.colour[i], kLockColour + i};
        return true;
    }
    if (page < kFaceEngine) return false;
    int np = 0, nd = 0;
    const engines::PageDef* pages = enginePages(so.engine, &np);
    const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
    if (!pages || !defs || enginePageOf(page) >= np) return false;
    const engines::PageDef& pg = pages[enginePageOf(page)];
    const uint8_t i = pg.knob[arg];
    if (i == engines::kNoParam && pg.group == engines::Group::Colour && noColourPlus(so.engine)) {
        constexpr int d = engines::colour::DRIFT;
        k = DescKnob{&engines::colour::kParamDefs[d], &so.colour[d], kLockColour + d};
        return true;
    }
    if (i == engines::kNoParam || i >= nd || i >= cap::kSoundParams) return false;
    k = DescKnob{&defs[i], &so.params[i], i};
    return true;
}

int SoundMode::descShown(const DescKnob& k) const {
    const int pos = p_.lockPos();
    return pos >= 0 ? lockValue(p_.pattern(), pos, (uint8_t)k.key, *k.value) : *k.value;
}

// A descriptor face's knob (U02): the row says its name, range and how it reads; there is no per-engine rule here. Step locks work as on any
// page (an engine's value under its index, COLOUR's under kLockColour + index); the instrument plays an engine's locks, and COLOUR's sends.
bool SoundMode::describeDesc(int arg, Cell& c) const {
    DescKnob k;
    if (!descKnob(p_.ps.page, arg, k)) { c.dis = true; c.why = Toast::NotUsedByEngine; return true; }
    const int v = descShown(k);
    // COLOUR's two sends feed the send slots (X10b): each is named by the effect its slot holds (DELAY and REVERB by default)
    const engines::colour::Param sendA = engines::colour::DELAY, sendB = engines::colour::REVERB;
    if (k.def == &engines::colour::kParamDefs[sendA] || k.def == &engines::colour::kParamDefs[sendB]) {
        const int s = k.def == &engines::colour::kParamDefs[sendA] ? 0 : 1;
        c.label.add(sendName(p_.project(), s));
    } else {
        // (HIT DRIFT on an engine's own page: its GRIT has a DRIFT too, the pitch wander inside a note)
        c.label.add(k.key == kLockColour + engines::colour::DRIFT && p_.ps.page != kFaceColourDeep ? "HIT DRIFT" : k.def->name);
    }
    if (p_.sound().engine == core::unit::Prism && k.key < engines::prism::kParams) {   // a knob that waits for another is dim; a macro reads as what it does
        int16_t eff[engines::prism::kParams];
        shownParams(p_.pattern(), p_.lockPos(), p_.sound(), eff, engines::prism::kParams);
        c.idle = engines::prism::needs(eff, k.key) != nullptr;
        c.label.clear();
        c.label.add(engines::prism::nameNow(eff, k.key));
    }
    formatDisplay(c.value, *k.def, v);
    c.bar = travelOf(*k.def, descHi(*k.def), v);
    c.lock = p_.lockHas(k.key);
    return true;
}

int SoundMode::descHi(const core::ParamDef& d) const {
    return d.show == core::Display::Sample && p_.samples().count - 1 < d.hi ? p_.samples().count - 1 : d.hi;
}

int SoundMode::descTurn(const core::ParamDef& d, int v, int detents) const {
    if (byRatio(d)) return travelStep(d, descHi(d), v, detents);
    const uint16_t flags = descMul(d) > 1 ? BF_FINE : 0;
    if (d.flags & core::kDown) return stepClamp(v <= d.lo ? d.hi : v, -detents, d.lo + 1, d.hi, flags, descMul(d));
    return stepClamp(v, detents, d.lo, descHi(d), flags, descMul(d));
}

bool SoundMode::applyDesc(int arg, int d) {
    DescKnob k;
    if (!descKnob(p_.ps.page, arg, k) || descHi(*k.def) <= k.def->lo) return true;
    const int pos = p_.lockPos();
    if (pos < 0) {
        *k.value = (int16_t)descTurn(*k.def, *k.value, d);
        return true;
    }
    if (k.key < kLockColour && p_.songsEngine()) { p_.say(Toast::SongHasKit); return true; }
    const int nv = descTurn(*k.def, descShown(k), d);
    bool ok;
    {
        const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
        ok = setLock(p_.pattern(), pos, (uint8_t)k.key, (int16_t)nv);
    }
    if (!ok) p_.say(Panel::lockRefusal(p_.pattern(), pos));
    p_.ps.markLockEdited();
    return true;
}

void SoundMode::bindings(Bind b[8]) const {
    if (p_.ps.page == PG_SLC && edit_ && !p_.ps.lockOn) {
        setBind(b, 0, SliceSel); setBind(b, 1, SliceMove); setBind(b, 2, SlicePitch); setBind(b, 3, SliceLevel);
        setBind(b, 4, SliceRev); setBind(b, 5, SliceOn); setBind(b, 6, SliceSplit); setBind(b, 7, SliceMerge);
        return;
    }
    for (int i = 0; i < 8; ++i) setBind(b, i, B::Param, i);
}


void SoundMode::fixSel(int count) { sel_ = clampi(sel_, 0, count > 0 ? count - 1 : 0); }

bool SoundMode::describe(const Bind& bd, int, Cell& c) const {
    const SampleLib& lib = p_.samples();
    const int arg = bd.arg;
    switch (bd.id) {
        case SliceSel: case SliceMove: case SlicePitch: case SliceLevel: case SliceRev: case SliceOn: case SliceSplit: case SliceMerge: {
            const SliceMap* m = p_.shownSlices();
            const int k = m ? clampi(sel_, 0, m->count - 1) : 0;
            const Slice* s = m ? &m->s[k] : nullptr;
            static const char* const kNames[] = {"SLICE", "START", "PITCH", "LEVEL", "REVERSE", "PLAYS", "SPLIT", "MERGE"};
            c.label.add(kNames[bd.id - SliceSel]);
            if (!s) { c.dis = true; c.why = Toast::NoSampleToSlice; c.value.add("-"); return true; }
            switch (bd.id) {
                case SliceSel: c.value.num(k + 1).ch('/').num(m->count); break;
                case SliceMove: c.value.fixed(lib.seconds(m->sample) * (float)s->start / (float)m->frames, 3).add(" s"); break;
                case SlicePitch: c.value.sgn(s->pitch).add(" st"); c.bar = (s->pitch + 24) / 48.0f; break;
                case SliceLevel: c.value.num(s->level * 100 / 127).ch('%'); c.bar = s->level / 127.0f; break;
                case SliceRev: c.value.add(s->flags & SLICE_REVERSE ? "ON" : "OFF"); break;
                case SliceOn: c.value.add(s->flags & SLICE_MUTED ? "MUTED" : "ON"); break;
                case SliceSplit: c.value.add("TURN RIGHT"); c.dis = m->count >= kSlices; if (c.dis) c.why = Toast::SlicesFull; break;
                default: c.value.add("TURN RIGHT"); c.dis = k == 0; if (c.dis) c.why = Toast::NothingToMerge; break;
            }
            return true;
        }
        case B::Param: {
            if (isDescFace(p_.ps.page)) return describeDesc(arg, c);
            const int page = p_.ps.page;
            const ParamDef& p = pageDef(page).p[arg];
            const int key = p_.lockKeyFor(page, arg);
            const bool locked = p_.lockHas(key);
            const int val = p_.shownValue(page, arg);
            const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
            c.label.add(p.name);
            formatParam(c.value, page, arg, val, &lib);
            c.bar = pageBar(p, val, lo, hi);
            c.dis = p.name[0] == '-' && p.name[1] == 0;
            if (c.dis) c.why = Toast::NotOnThisPage;
            c.lock = locked;
            if (p.unit == Unit::Sample) p_.browser().cell(p_.pickFor(Panel::PickPage), c);
            if (page == PG_MOD && (arg == 0 || arg == 2 || arg == 3) && p_.shownValue(PG_MOD, 1) == 0) c.idle = true;   // the LFO has no depth: its rate, destination and shape do nothing
            if (page == PG_LOOP) {
                const int li = p_.curLaneIndex();
                if (arg == LP_XFADE) {
                    uint32_t ls = 0, le = 0;
                    double fade = 0, lap = 0;
                    const int ss = p_.laneSample(li);
                    c.value.clear();
                    if (val == 0) c.value.add("OFF");
                    else if (p_.soundValue(li, PG_LOOP, LP_UNIT) == LOOP_PCT) c.value.fixed(val / 127.0 * 50.0, 1).ch('%');
                    else if (p_.shownLoop(ls, le, fade, lap, val, ss) && lib.items[ss].rate) c.value.fixed(fade * 1000.0 / lib.items[ss].rate, 1).add(" ms");   // (at most half the loop)
                    else c.value.fixed(kLoopFadeMaxMs * (val / 127.0) * (val / 127.0), 1).add(" ms");
                }
                if (p_.soundValue(li, PG_SMP, 3) != 2 || p_.soundValue(li, PG_SLC, SLC_MODE) == SLICE_SYNC) c.idle = true;   // only a looping sample has a loop
                if ((arg == LP_SFINE || arg == LP_EFINE) && p_.soundValue(li, PG_LOOP, LP_AUTO) != AUTO_OFF) c.idle = true;
                if (arg == LP_SEARCH && p_.soundValue(li, PG_LOOP, LP_AUTO) == AUTO_OFF) c.idle = true;
            }
            if (p.unit == Unit::MidiCh) {   // the lanes have the channels now (PROJECT, view 2); the part's own is kept in the file, unused
                c.value.clear();
                c.value.add("IN PROJECT");
                c.bar = 0.0f;
                c.ro = true;
                return true;
            }
            return true;
        }
        default: return false;
    }
}

bool SoundMode::apply(const Bind& bd, int d) {
    const int sg = signOf(d), arg = bd.arg;
    switch (bd.id) {
        case SliceSel: case SliceMove: case SlicePitch: case SliceLevel: case SliceRev: case SliceOn: case SliceSplit: case SliceMerge: {
            SliceMap* m = p_.shownSlices();
            if (!m) return true;
            sel_ = clampi(sel_, 0, m->count - 1);
            if (bd.id == SliceSel) {
                sel_ = clampi(sel_ + sg, 0, m->count - 1);
                p_.previewer().auditionSlice(m->sample, sel_);
                return true;
            }
            if ((bd.id == SliceSplit || bd.id == SliceMerge) && d < 0) return true;
            SliceMap e = *m;   // edited outside the hold: the audio is held only for the copy
            Slice& s = e.s[sel_];
            switch (bd.id) {
                case SliceMove: {
                    const int64_t lo = sel_ > 0 ? (int64_t)e.s[sel_ - 1].start + 16 : 0;
                    const int64_t hi = (sel_ + 1 < e.count ? (int64_t)e.s[sel_ + 1].start : (int64_t)e.frames) - 16;
                    if (lo > hi) return true;
                    const int64_t want = (int64_t)s.start + (int64_t)d * (int64_t)(e.frames / 4000 + 1);
                    s.start = (uint32_t)(want < lo ? lo : want > hi ? hi : want);
                    break;
                }
                case SlicePitch: s.pitch = (int8_t)clampi(s.pitch + sg, lim::kNote.lo, lim::kNote.hi); break;
                case SliceLevel: s.level = (uint8_t)clampi(s.level + d, 0, 127); break;
                case SliceRev: s.flags = (uint8_t)(d > 0 ? s.flags | SLICE_REVERSE : s.flags & ~SLICE_REVERSE); break;
                case SliceOn: s.flags = (uint8_t)(d < 0 ? s.flags | SLICE_MUTED : s.flags & ~SLICE_MUTED); break;
                case SliceSplit: {
                    const SampleItem* it = e.sample < p_.samples().count ? &p_.samples().items[e.sample] : nullptr;
                    if (!splitSlice(e, sel_, it && it->data && it->length == e.frames ? it->data : nullptr)) { p_.say(e.count >= kSlices ? Toast::SlicesFull : Toast::SliceTooShort); return true; }
                    break;
                }
                default:
                    if (!mergeSlice(e, sel_)) return true;
                    --sel_;
                    break;
            }
            p_.undoing().name("SLICES", true);
            {   // the sequencer and the hits read the table
                const AudioHold hold(p_.engine());
                *m = e;
            }
            if (bd.id != SliceMove) p_.previewer().auditionSlice(m->sample, sel_);
            return true;
        }
        case B::Param: {
            if (isDescFace(p_.ps.page)) return applyDesc(arg, d);
            Project& pj = p_.project();
            const int page = p_.ps.page;
            const ParamDef& p = pageDef(page).p[arg];
            if (p.unit == Unit::Sample) { p_.pickTurn(p_.pickFor(Panel::PickPage), sg); return true; }
            const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
            if (hi == lo || (p.name[0] == '-' && p.name[1] == 0)) return true;
            // fine-vs-coarse as the field table's BF_FINE: a list, a sample or a short range turns one step each way, else a detent each (stepClamp)
            const uint16_t flags = (p.list || p.unit == Unit::Sample || hi - lo <= 24) ? 0 : BF_FINE;
            const int turn = countsDown(p) ? -d : d;
            const int pos = p_.lockPos();
            const bool lk = pos >= 0;
            const int key = p_.lockKeyFor(page, arg);
            if (lk) {
                const bool lockable = !((page == PG_GLOB && p_.isSamplerPart(p_.curSound())) || p.unit == Unit::Wave || (p.name[0] == '-' && p.name[1] == 0) || (page == PG_SLC && arg != SLC_SLICE && arg != SLC_RANDOM && arg != SLC_REVRND) || (page == PG_LOOP && arg != LP_XFADE));
                if (!lockable || key < 0) { p_.say(Toast::NotLockable); return true; }
                if (key < kLockColour && p_.songsEngine()) { p_.say(Toast::SongHasKit); return true; }
                const int val = p_.shownValue(page, arg);
                const int nv = stepClamp(val, turn, lo, hi, flags, 1);
                bool ok;
                {
                    const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
                    ok = setLock(p_.pattern(), pos, (uint8_t)key, Panel::toLock(key, nv));
                }
                if (!ok) p_.say(Panel::lockRefusal(p_.pattern(), pos));
                p_.ps.markLockEdited();
            } else {
                int16_t& v = p_.pageValue(page, arg);
                const int before = v;
                v = (int16_t)stepClamp(v, turn, lo, hi, flags, 1);
                if (page == PG_SMP || page == PG_LOOP) p_.loopKnobAt_ = p_.clock().nowMs();
                if (page == PG_LOOP && arg == LP_AUTO && v != before && v != AUTO_OFF)   // a search measures how alike the ends are: the fade made to use that
                    p_.pageValue(PG_LOOP, LP_CURVE) = CURVE_MATCH;
                if (page == PG_SLC && (arg == SLC_SENS || arg == SLC_GRID)) { p_.sliceCutFor_ = p_.laneSample(p_.curLaneIndex()); p_.sliceCutAt_ = p_.clock().nowMs(); }
                if (page == PG_SLC && arg == SLC_MODE) {
                    const int si = p_.laneSample(p_.curLaneIndex());
                    if (si >= 0 && si < p_.samples().count && v != SLICE_OFF && before == SLICE_OFF) p_.pageValue(PG_SLC, SLC_BEATS) = (int16_t)guessBeats(p_.samples().items[si].length, p_.samples().items[si].rate, pj.bpm);   // turned on: how long is this loop?
                    p_.refreshSlices();
                }
            }
            return true;
        }
        default: return false;
    }
}

// SHIFT + OK saves the sound as a preset; OK on the SLICE face turns the slice knobs on and off (the slices one by one)
bool SoundMode::key(Key k) {
    if (k != Key::Ok) return false;
    if (p_.ps.shift) { p_.openSaveMode(); return true; }
    if (p_.ps.page != PG_SLC || p_.ps.lockOn) return false;
    edit_ = !edit_;
    p_.say(edit_ ? Toast::OneSliceAtATime : Toast::WholeSample);
    return true;
}

bool SoundMode::gap(const Bind& bd, float& g) const {
    if (bd.id != B::Param) return false;
    const int page = p_.ps.page, arg = bd.arg;
    if (isDescFace(page)) {
        DescKnob k;
        if (!descKnob(page, arg, k) || descHi(*k.def) <= k.def->lo) { g = 0.0f; return true; }
        const int v = descShown(k), hi = descHi(*k.def), up = descTurn(*k.def, v, 1), next = up != v ? up : descTurn(*k.def, v, -1);   // (at the end: the stop before it)
        g = fabsf(travelOf(*k.def, hi, next) - travelOf(*k.def, hi, v));
        return true;
    }
    if (pageDef(page).p[arg].unit == Unit::Sample) {
        const int s = p_.samples().catSize(p_.browser().folder(p_.pickFor(Panel::PickPage)));
        g = s > 1 ? 1.0f / (float)(s - 1) : 0.0f;
        return true;
    }
    const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
    g = hi > lo ? 1.0f / (float)(hi - lo) : 0.0f;
    return true;
}

// The bar describe() sets on these knobs, without building the cell (Ui::knobPlace). Must track describe() above.
// An open step lock's knob shows the step's value, which no listen has reached yet: no mark.
float SoundMode::live(const Bind& bd) const {
    DescKnob k;
    if (bd.id != B::Param || p_.ps.page < kFaceEngine || p_.lockPos() >= 0 || !descKnob(p_.ps.page, bd.arg, k)) return -1.0f;
    const Sound& so = p_.sound();
    const engines::EngineDesc* d = engines::find(so.engine);
    if (!d) return -1.0f;
    float v = *k.value;
    bool moved = false;
    for (int i = 0; i < cap::kListenPoints; ++i) {
        const engines::ListenPoint& pt = d->listen[i];
        if (!audio::listenLive(so.listens[i], pt) || (pt.knob[0] != k.key && pt.knob[1] != k.key)) continue;
        v = engines::listenMoves(pt, *k.def, (uint8_t)k.key, v, p_.status().listenOut(p_.curSound(), i));
        moved = true;
    }
    return moved ? travelOf(*k.def, descHi(*k.def), (int)lroundf(v)) : -1.0f;
}

float SoundMode::bar(const Bind& bd) const {
    switch (bd.id) {
        case SlicePitch: case SliceLevel: {
            const SliceMap* m = p_.shownSlices();
            if (!m) return -1.0f;
            const Slice& s = m->s[clampi(sel_, 0, m->count - 1)];
            return bd.id == SlicePitch ? (s.pitch + 24) / 48.0f : s.level / 127.0f;
        }
        case B::Param: {
            const int page = p_.ps.page, arg = bd.arg;
            if (isDescFace(page)) {
                DescKnob k;
                if (!descKnob(page, arg, k)) return -1.0f;
                return travelOf(*k.def, descHi(*k.def), descShown(k));
            }
            const ParamDef& p = pageDef(page).p[arg];
            if (p.unit == Unit::Sample) return p_.browser().bar(p_.pickFor(Panel::PickPage));   // the folder knob's place
            if (p.unit == Unit::MidiCh) return 0.0f;                                           // held in the lanes now (PROJECT), read-only here
            const int val = p_.shownValue(page, arg);
            const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
            return pageBar(p, val, lo, hi);
        }
        default: return -1.0f;
    }
}

}  // namespace app
