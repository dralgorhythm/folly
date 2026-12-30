#include "app/modes/SoundMode.h"

#include "app/Hears.h"
#include "app/KnobTravel.h"
#include "app/Looper.h"
#include "app/Slicer.h"
#include "app/Panel.h"
#include "app/SampleLib.h"
#include "app/Toasts.h"
#include "audio/Sounds.h"
#include "app/modes/BrowseMode.h"
#include "app/modes/Views.h"
#include "engines/ColourParams.h"
#include "engines/ListenLaw.h"
#include "engines/Live.h"
#include "engines/Points.h"
#include "engines/Registry.h"

#include <math.h>

namespace app {

namespace {
const char* (*gBankName)(int) = nullptr;
}
void setBankNames(const char* (*name)(int id)) { gBankName = name; }

static float pageBar(const ParamDef& p, int v, int lo, int hi) {
    if (hi <= lo) return 0.0f;
    return (float)(countsDown(p) ? hi - v : v - lo) / (float)(hi - lo);
}

void formatDisplay(Text& out, const core::ParamDef& d, int v) {
    using core::Display;
    switch (d.show) {
        case Display::List: out.add(d.list && v >= d.lo && v <= d.hi ? d.list[v - d.lo] : "?"); break;
        case Display::Permille: out.num((v < 0 ? v - 5 : v + 5) / 10).ch('%'); break;
        case Display::Bipolar: out.sgn(v / 10).ch('%'); break;
        case Display::Pitch: {
            const int semi = (v + 5) / 10;
            const double hz = 440.0 * exp2f((v / 10.0f - 69.0f) / 12.0f);
            out.add(kNoteNames[mod(semi, 12)]).num(semi / 12 - 1).ch(' ');
            if (hz < 1000.0) out.num((long)(hz + 0.5));
            else out.fixed(hz / 1000.0, 1).ch('k');
            out.add("Hz");
            break;
        }
        case Display::Semis:
            if (v > 0) out.ch('+');
            out.fixed(v / 10.0, 1).add(" st");
            break;
        case Display::MsRings:
            if (v >= d.hi) {
                out.add("RINGS");
                break;
            }
            [[fallthrough]];
        case Display::Ms:
            if (v >= 1000) out.fixed(v / 1000.0, 2).add(" s");
            else out.num(v).add(" ms");
            break;
        case Display::TenthMs: out.fixed(v / 10.0, 1).add(" ms"); break;
        case Display::TenthDb:
            if (v <= d.lo && d.lo <= -600) out.add("OFF");
            else {
                if (v > 0) out.ch('+');
                out.fixed(v / 10.0, 1).add(" dB");
            }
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
            if (v <= 0) out.add("OFF");
            else if (v < 1000) out.num(v).add(" Hz");
            else out.fixed(v / 1000.0, 1).add(" kHz");
            break;
        case Display::CentiHz: out.fixed(v / 100.0, 2).add(" Hz"); break;
        case Display::HectoHz:
            if (v <= d.lo || v >= d.hi) out.add("OFF");
            else out.fixed(v / 10.0, 1).add(" kHz");
            break;
        case Display::Bits:
            if (v <= d.lo || v >= d.hi) out.add("OFF");
            else out.num(v).add(" bit");
            break;
        case Display::Crush:
            if (v <= 0) out.add("OFF");
            else out.fixed(10.0 - v * 0.008, 1).add(" bit");
            break;
        default: out.num(v); break;
    }
}

void shownParams(const Ground& g, int pos, const Sound& so, int16_t* out, int n) {
    for (int i = 0; i < n; ++i)
        out[i] = (int16_t)(pos >= 0 ? lockValue(g, pos, (uint8_t)i, so.params[i]) : so.params[i]);
}

bool SoundMode::descKnob(int page, int arg, DescKnob& k) const {
    if (arg < 0 || arg >= cap::kPageKnobs) return false;
    Sound& so = const_cast<Panel&>(p_).sound();
    if (page == kFaceColour) {
        const uint8_t i = engines::colour::kPage.knob[arg];
        if (i == engines::kNoParam || i >= engines::colour::kParams || i >= cap::kColourParams) return false;
        k = DescKnob{&engines::colour::kParamDefs[i], &so.colour[i], kLockColour + i, so.engine};
        return true;
    }
    if (page < kFaceEngine) return false;
    int np = 0, nd = 0;
    const UnitId engine = so.engine;   // read once: a landing may change it
    const engines::PageDef* pages = enginePages(engine, &np);
    const core::ParamDef* defs = engines::paramsOf(engine, &nd);
    if (!pages || !defs || enginePageOf(page) >= np) return false;
    const engines::PageDef& pg = pages[enginePageOf(page)];
    const uint8_t i = pg.knob[arg];
    if (i == engines::kNoParam || i >= nd || i >= cap::kSoundParams) return false;
    k = DescKnob{&defs[i], &so.params[i], i, engine};
    return true;
}

int SoundMode::descShown(const DescKnob& k) const {
    const int pos = p_.lockPos();
    return pos >= 0 ? lockValue(p_.pattern(), pos, (uint8_t)k.key, *k.value) : *k.value;
}

// Lock keys: an engine's value under its index, COLOUR's under kLockColour + index.
bool SoundMode::describeDesc(int arg, Cell& c) const {
    DescKnob k;
    if (!descKnob(p_.ps.page, arg, k)) {
        c.dis = true;
        c.why = Toast::NotUsedByEngine;
        return true;
    }
    const int v = descShown(k);
    c.label.add(k.def->name);
    if (const engines::EngineDesc* d = engines::find(p_.sound().engine);
        d && k.key < d->nParams && (d->needs || d->nameNow)) {
        int16_t eff[cap::kSoundParams];
        shownParams(p_.pattern(), p_.lockPos(), p_.sound(), eff, d->nParams);
        c.idle = d->needs && d->needs(eff, k.key);   // waits for another knob
        if (const char* name = d->nameNow ? d->nameNow(eff, k.key) : nullptr) {
            c.label.clear();
            c.label.add(name);
        }
    }
    formatDisplay(c.value, *k.def, v);
    c.bar = travelOf(*k.def, descHi(*k.def), v);
    c.lock = p_.lockHas(k.key);
    return true;
}

int SoundMode::descHi(const core::ParamDef& d) const {
    return d.show == core::Display::Sample && p_.samples().count - 1 < d.hi ? p_.samples().count - 1 : d.hi;
}

int turnedParam(const core::ParamDef& d, int hi, int v, int detents) {
    if (!travelsEvenly(d)) return travelStep(d, hi, v, detents);
    const int range = d.hi - d.lo, step = (range + 64) / 128;
    const bool each = d.show == core::Display::List || d.show == core::Display::Sample || range <= 24 || step <= 1;
    return stepClamp(v, detents, d.lo, hi, each ? 0 : BF_FINE, each ? 1 : step);
}

bool SoundMode::applyDesc(int arg, int d) {
    DescKnob k;
    if (!descKnob(p_.ps.page, arg, k) || descHi(*k.def) <= k.def->lo) return true;
    const int pos = p_.lockPos();
    if (pos < 0) {
        const int16_t to = (int16_t)descTurn(*k.def, *k.value, d);
        if (k.key >= kLockColour) *k.value = to;   // COLOUR's ranges are every lane's
        else p_.soundValueTo(*k.value, to, k.engine);
        return true;
    }
    if (k.key < kLockColour && p_.songsEngine()) {
        p_.say(Toast::SongHasKit);
        return true;
    }
    p_.lockTo(k.key, (int16_t)descTurn(*k.def, descShown(k), d), k.key >= kLockColour ? p_.sound().engine : k.engine);
    return true;
}

void SoundMode::bindings(Bind b[8]) const {
    if (p_.ps.page == PG_SLC && edit_ && !p_.ps.lockOn) {
        setBind(b, 0, SliceSel);
        setBind(b, 1, SliceMove);
        setBind(b, 2, SlicePitch);
        setBind(b, 3, SliceLevel);
        setBind(b, 4, SliceRev);
        setBind(b, 5, SliceOn);
        setBind(b, 6, SliceSplit);
        setBind(b, 7, SliceMerge);
        return;
    }
    for (int i = 0; i < 8; ++i) setBind(b, i, B::Param, i);
    if (const engines::EngineDesc* const d = engines::find(p_.sound().engine);
        d && d->flags & engines::kReadsStrip && placeOfSoundPage(p_.ps.page, d->id) == Place::Body) {
        setBind(b, 0, Hears);   // as REC has them
        setBind(b, 1, BD::RecGain);
        setBind(b, 2, BD::RecChannel);
        return;
    }
    if (!p_.ps.knobKey || !onExcite(p_)) return;
    setBind(b, 0, Type);
    if (p_.ps.page == PG_SMP) setBind(b, 1, B::Param);   // SAMPLE's folder, beside it
}

bool SoundMode::onExcite(const Panel& p) {
    if (p.ps.mode != Mode::Sound) return false;
    const Place at = placeOfSoundPage(p.ps.page, p.sound().engine);
    return at == Place::Excite || at == Place::Count;
}
bool SoundMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    return b.id == Type && sounds_.place(BrowseMode::type(), value, lo, hi);
}
uint32_t SoundMode::visit(const Bind& b) const { return b.id == Type ? sounds_.visit(BrowseMode::type()) : 0; }
void SoundMode::rest() { sounds_.rest(); }

void SoundMode::fixSel(int count) { sel_ = clampi(sel_, 0, count > 0 ? count - 1 : 0); }

bool SoundMode::describe(const Bind& bd, int, Cell& c) const {
    const SampleLib& lib = p_.samples();
    const int arg = bd.arg;
    // SAMPLE shows its place in the folder instead
    if (arg == 0 && bd.id == B::Param && !p_.ps.knobKey && !p_.ps.lockOn && p_.ps.page != PG_SMP && onExcite(p_)) {
        c.tag.add(GLYPH_KNOB " TYPE");
        c.costTag = true;
    }
    switch (bd.id) {
        case Type:
            sounds_.typeCell(c);
            if (p_.ps.lockOn) {
                c.dis = true;
                c.why = Toast::SetupNotLockable;
            }
            return true;
        case Hears:
            c.label.add("HEARS");
            sayHears(c.value, p_.project());
            c.dis = p_.ps.lockOn;
            if (c.dis) c.why = Toast::SetupNotLockable;
            return true;
        case SliceSel:
        case SliceMove:
        case SlicePitch:
        case SliceLevel:
        case SliceRev:
        case SliceOn:
        case SliceSplit:
        case SliceMerge: {
            const SliceMap* m = p_.shownSlices();
            const int k = m ? clampi(sel_, 0, m->count - 1) : 0;
            const Slice* s = m ? &m->s[k] : nullptr;
            static const char* const kNames[] = {"SLICE",   "START", "PITCH", "LEVEL",
                                                 "REVERSE", "PLAYS", "SPLIT", "MERGE"};
            c.label.add(kNames[bd.id - SliceSel]);
            if (!s) {
                c.dis = true;
                c.why = Toast::NoSampleToSlice;
                c.value.add("-");
                return true;
            }
            switch (bd.id) {
                case SliceSel: c.value.num(k + 1).ch('/').num(m->count); break;
                case SliceMove:
                    c.value.fixed(lib.seconds(m->sample) * (float)s->start / (float)m->frames, 3).add(" s");
                    break;
                case SlicePitch:
                    c.value.sgn(s->pitch).add(" st");
                    c.bar = (s->pitch + 24) / 48.0f;
                    break;
                case SliceLevel:
                    c.value.num(s->level * 100 / 127).ch('%');
                    c.bar = s->level / 127.0f;
                    break;
                case SliceRev: c.value.add(s->flags & SLICE_REVERSE ? "ON" : "OFF"); break;
                case SliceOn: c.value.add(s->flags & SLICE_MUTED ? "MUTED" : "ON"); break;
                case SliceSplit:
                    c.value.add("TURN RIGHT");
                    c.dis = m->count >= kSlices;
                    if (c.dis) c.why = Toast::SlicesFull;
                    break;
                default:
                    c.value.add("TURN RIGHT");
                    c.dis = k == 0;
                    if (c.dis) c.why = Toast::NothingToMerge;
                    break;
            }
            return true;
        }
        case B::Param: {
            if (isDescFace(p_.ps.page)) return describeDesc(arg, c);
            const auto [page, arg] = pageKnob(p_.ps.page, bd.arg);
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
            if (page == PG_SAMP) c.idle = p_.ampWaits(arg);
            if (page == PG_LOOP) {
                const int li = p_.curLaneIndex();
                if (arg == LP_XFADE) {
                    uint32_t ls = 0, le = 0;
                    double fade = 0, lap = 0;
                    const int ss = p_.laneSample(li);
                    c.value.clear();
                    if (val == 0) c.value.add("OFF");
                    else if (p_.soundValue(li, PG_LOOP, LP_UNIT) == LOOP_PCT)
                        c.value.fixed(val / 127.0 * 50.0, 1).ch('%');
                    else if (p_.shownLoop(ls, le, fade, lap, val, ss) && lib.items[ss].rate)
                        c.value.fixed(fade * 1000.0 / lib.items[ss].rate, 1).add(" ms");
                    else c.value.fixed(kLoopFadeMaxMs * (val / 127.0) * (val / 127.0), 1).add(" ms");
                }
                if (p_.soundValue(li, PG_SMP, 3) != 2 || p_.soundValue(li, PG_SLC, SLC_MODE) == SLICE_SYNC)
                    c.idle = true;
                if ((arg == LP_SFINE || arg == LP_EFINE) && p_.soundValue(li, PG_LOOP, LP_AUTO) != AUTO_OFF)
                    c.idle = true;
                if (arg == LP_SEARCH && p_.soundValue(li, PG_LOOP, LP_AUTO) == AUTO_OFF) c.idle = true;
            }
            if (p.unit == Unit::MidiCh) {   // the lanes have the channels; the sound's own is kept in the file, unused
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
        case Type: return sounds_.typeTurn(sg);
        case Hears: {
            Project& pj = p_.project();
            if (!p_.ps.lockOn) pj.hears = (uint8_t)hearsTurned(pj, pj.hears, d, cap::kLanes);
            if (!pj.hears && p_.sound().params[engines::live::PLAYS] == engines::live::ALWAYS) p_.say(Toast::LiveHowls);
            return true;
        }
        case SliceSel:
        case SliceMove:
        case SlicePitch:
        case SliceLevel:
        case SliceRev:
        case SliceOn:
        case SliceSplit:
        case SliceMerge: {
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
                    if (!splitSlice(e, sel_, it && it->data && it->length == e.frames ? it->data : nullptr)) {
                        p_.say(e.count >= kSlices ? Toast::SlicesFull : Toast::SliceTooShort);
                        return true;
                    }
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
            // as the page was drawn for: a landing may change the engine, and each write checks it again
            const UnitId engine = p_.sound().engine;
            const auto [page, arg] = pageKnob(p_.ps.page, bd.arg);
            const ParamDef& p = pageDef(page).p[arg];
            if (p.unit == Unit::Sample) {
                p_.pickTurn(p_.pickFor(Panel::PickPage), sg);
                return true;
            }
            const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
            if (hi == lo || (p.name[0] == '-' && p.name[1] == 0)) return true;
            // 0: a turn is one step; BF_FINE: a detent each (stepClamp)
            const uint16_t flags = (p.list || p.unit == Unit::Sample || hi - lo <= 24) ? 0 : BF_FINE;
            const int turn = countsDown(p) ? -d : d;
            const int pos = p_.lockPos();
            const bool lk = pos >= 0;
            const int key = p_.lockKeyFor(page, arg);
            if (lk) {
                const bool lockable =
                    !((page == PG_GLOB && p_.isSamplerPart(p_.curSound())) || (p.name[0] == '-' && p.name[1] == 0) ||
                      (page == PG_SLC && arg != SLC_SLICE && arg != SLC_RANDOM && arg != SLC_REVRND) ||
                      (page == PG_LOOP && arg != LP_XFADE));
                if (!lockable || key < 0) {
                    p_.say(Toast::NotLockable);
                    return true;
                }
                if (key < kLockColour && p_.songsEngine()) {
                    p_.say(Toast::SongHasKit);
                    return true;
                }
                const int val = p_.shownValue(page, arg);
                p_.lockTo(key, Panel::toLock(key, stepClamp(val, turn, lo, hi, flags, 1)), engine);
            } else {
                int16_t& v = p_.pageValue(page, arg);
                const int before = v;
                if (!p_.soundValueTo(v, (int16_t)stepClamp(v, turn, lo, hi, flags, 1), engine)) return true;
                p_.sampleKnobTurned(p_.curLaneIndex(), page, arg);
                // a search measures how alike the ends are: CURVE MATCH is the fade made to use that
                if (page == PG_LOOP && arg == LP_AUTO && v != before && v != AUTO_OFF)
                    p_.soundValueTo(p_.pageValue(PG_LOOP, LP_CURVE), CURVE_MATCH, engine);
                if (page == PG_SLC && arg == SLC_MODE) {
                    const int si = p_.laneSample(p_.curLaneIndex());
                    if (si >= 0 && si < p_.samples().count && v != SLICE_OFF && before == SLICE_OFF)
                        p_.soundValueTo(
                            p_.pageValue(PG_SLC, SLC_BEATS),
                            (int16_t)guessBeats(p_.samples().items[si].length, p_.samples().items[si].rate, pj.bpm),
                            engine);
                    p_.refreshSlices();
                }
            }
            return true;
        }
        default: return false;
    }
}

bool SoundMode::key(Key k) {
    if (k != Key::Ok) return false;
    if (p_.ps.page != PG_SLC || p_.ps.lockOn) return false;
    edit_ = !edit_;
    p_.say(edit_ ? Toast::OneSliceAtATime : Toast::WholeSample);
    return true;
}

bool SoundMode::gap(const Bind& bd, float& g) const {
    if (bd.id != B::Param) return false;
    const auto [page, arg] = pageKnob(p_.ps.page, bd.arg);
    if (isDescFace(page)) {
        DescKnob k;
        if (!descKnob(page, arg, k) || descHi(*k.def) <= k.def->lo) {
            g = 0.0f;
            return true;
        }
        const int v = descShown(k), hi = descHi(*k.def), up = descTurn(*k.def, v, 1),
                  next = up != v ? up : descTurn(*k.def, v, -1);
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

const void* SoundMode::value(const Bind& bd) const {
    if (bd.id != B::Param) return nullptr;
    const auto [page, arg] = pageKnob(p_.ps.page, bd.arg);
    if (isDescFace(page)) {
        DescKnob k;
        return descKnob(page, arg, k) && descHi(*k.def) > k.def->lo ? k.value : nullptr;
    }
    return pageDef(page).p[arg].unit == Unit::Sample ? nullptr : &p_.pageValue(page, arg);
}

// An open lock shows the step's value, which no listen has reached yet: no mark.
float SoundMode::live(const Bind& bd) const {
    if (bd.id == B::Param && isSamplerCutoff(p_.ps.page, bd.arg)) {
        if (p_.lockPos() >= 0 || !app::moved(p_.sound().movers, cap::kMovers, 0)) return -1.0f;
        return pageBar(pageDef(PG_SFLT).p[bd.arg], samplerCutoffNow(p_.shownValue(PG_SFLT, bd.arg)),
                       p_.paramMin(PG_SFLT, bd.arg), p_.paramMax(PG_SFLT, bd.arg));
    }
    DescKnob k;
    if (bd.id != B::Param || p_.ps.page < kFaceEngine || p_.lockPos() >= 0 || !descKnob(p_.ps.page, bd.arg, k))
        return -1.0f;
    bool moved = false;
    const float v = heard(*k.def, k.key, *k.value, moved);
    return moved ? travelOf(*k.def, descHi(*k.def), (int)lroundf(v)) : -1.0f;
}

int SoundMode::samplerCutoffNow(int v) const {
    return clampi(
        (int)lroundf((float)v + (float)engines::kSamplerPoints[0].by * p_.status().listenOut(p_.curSound(), 0)), 0,
        127);
}

float SoundMode::heard(const core::ParamDef& def, int param, float v, bool& moved) const {
    const Sound& so = p_.sound();
    const engines::EngineDesc* d = engines::find(so.engine);
    for (int i = 0; d && i < cap::kListenPoints; ++i) {
        const engines::ListenPoint& pt = d->listen[i];
        if (!pt.name || !app::moved(so.movers, cap::kMovers, (uint8_t)i) ||
            (pt.knob[0] != param && pt.knob[1] != param))
            continue;
        v = engines::listenMoves(pt, def, (uint8_t)param, v, p_.status().listenOut(p_.curSound(), i));
        moved = true;
    }
    return v;
}

float SoundMode::bar(const Bind& bd) const {
    switch (bd.id) {
        case SlicePitch:
        case SliceLevel: {
            const SliceMap* m = p_.shownSlices();
            if (!m) return -1.0f;
            const Slice& s = m->s[clampi(sel_, 0, m->count - 1)];
            return bd.id == SlicePitch ? (s.pitch + 24) / 48.0f : s.level / 127.0f;
        }
        case B::Param: {
            const auto [page, arg] = pageKnob(p_.ps.page, bd.arg);
            if (isDescFace(page)) {
                DescKnob k;
                if (!descKnob(page, arg, k)) return -1.0f;
                return travelOf(*k.def, descHi(*k.def), descShown(k));
            }
            const ParamDef& p = pageDef(page).p[arg];
            if (p.unit == Unit::Sample) return p_.browser().bar(p_.pickFor(Panel::PickPage));
            // must match describe(), as every bar here
            if (p.unit == Unit::MidiCh) return 0.0f;
            const int val = p_.shownValue(page, arg);
            const int lo = p_.paramMin(page, arg), hi = p_.paramMax(page, arg);
            return pageBar(p, val, lo, hi);
        }
        default: return -1.0f;
    }
}

}   // namespace app
