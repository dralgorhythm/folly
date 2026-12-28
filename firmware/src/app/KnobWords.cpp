#include "app/KnobWords.h"

#include <string.h>

#include "app/FxParams.h"
#include "app/ParamIds.h"
#include "app/SongMoves.h"
#include "app/modes/MoversMode.h"
#include "app/modes/Views.h"
#include "core/Cold.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"
#include "midi/ControlMap.h"
#include "worlds/Registry.h"

namespace app {

DBOY_COLD const char* colourLabel(const Project& pj, int i) {
    using namespace engines::colour;
    if (i == DELAY || i == REVERB) return sendName(pj, i == REVERB);
    return i == DUCK ? "PUMP" : kParamDefs[i].name;
}

namespace {

const char* colourPage(int i) {
    using namespace engines::colour;
    for (const uint8_t k : kPage.knob)
        if (k == i) return kPage.name;
    switch (i) {
        case LEVEL:
        case DELAY: return "HOME";
        case PAN:
        case REVERB:
        case COMP:
        case DUCK: return "MIX";
        default: return "EQ";
    }
}

// Behind its key's name: "BODY · FILTER 2".
void soundPage(core::UnitId engine, int index, Text& out) {
    const bool sampler = engine == core::unit::Sampler;
    if (sampler && index >= kLanePages * kParamsPerPage) return;   // a stray MIDI.TXT line
    // MOD's rest is on FILTER: pageKnob
    const int from = sampler ? kLanePageIds[index / kParamsPerPage] : -1, page = from == PG_MOD ? PG_SFLT : from;
    int n = 0;
    const engines::PageDef* const pages = enginePages(engine, &n);
    const auto say = [&](Place p, const char* face) {
        if (strcmp(viewOf(p).name, face)) out.add(viewOf(p).name).add(GLYPH_DOT);
        out.upper(face);
    };
    for (const Place p : {Place::Excite, Place::Body, Place::Colour})
        for (int f = 0; f < facesOf(p, engine); ++f) {
            const Face at = faceOf(p, engine, f);
            if (sampler) {
                if (at.page == page) {
                    say(p, at.name);
                    return;
                }
                continue;
            }
            if (at.page < kFaceEngine || enginePageOf(at.page) >= n) continue;
            for (const uint8_t k : pages[enginePageOf(at.page)].knob)
                if (k == index) {
                    say(p, at.name);
                    return;
                }
        }
    out.upper(engineName(engine));
}

}   // namespace

DBOY_COLD KnobWords knobWords(const Project& pj, const SongKnob& k) {
    KnobWords w;
    const core::ParamDef* const def = knobDef(k, engines::paramsOf);
    switch (k.kind) {
        case MoveKind::Sound: {
            if (k.unit == core::unit::Sampler) {
                if (k.index < kLanePages * kParamsPerPage)
                    w.knob.upper(pageDef(kLanePageIds[k.index / kParamsPerPage]).p[k.index % kParamsPerPage].name);
            } else {
                const engines::EngineDesc* const d = engines::find(k.unit);
                const bool here = k.at < cap::kLanes && pj.sounds[k.at].engine == k.unit;
                const char* const now =
                    here && def && d && d->nameNow ? d->nameNow(pj.sounds[k.at].params, k.index) : nullptr;
                w.knob.upper(now ? now : def ? def->name : "KNOB");
            }
            soundPage(k.unit, k.index, w.page);
            break;
        }
        case MoveKind::Colour:
            w.knob.upper(def ? colourLabel(pj, k.index) : "KNOB");
            w.page.upper(colourPage(k.index));
            break;
        case MoveKind::Slot: {
            const fx::lane::EffectDesc* const d = fx::lane::find(k.unit);
            w.knob.upper(def ? def->name : "KNOB");
            w.page.upper(d ? d->name : "FX");
            break;
        }
        case MoveKind::Listen:
            if (k.index < cap::kMovers) depthLabel(pj, k.at, k.index, w.knob);
            w.page.upper("MOD");
            break;
        case MoveKind::Fx: {
            const int row = fxLockRow(ParamId{k.unit, k.index});
            if (row < 0) {
                w.knob.upper("KNOB");
                break;
            }
            w.knob.upper(fxLabel(pj.fx, kFxLocks.view[row], kFxLocks.index[row]));
            w.page.upper(fxPage(kFxLocks.view[row], kFxLocks.index[row]));
            break;
        }
        case MoveKind::World: {
            const worlds::WorldDesc* const d = worlds::find(k.unit);
            w.knob.upper(k.index == kKnobMischief            ? "MISCHIEF"
                             : d && k.index < worlds::kKnobs ? d->knob[k.index].name
                                                             : "KNOB");
            w.page.upper(d ? d->name : "NONE");
            break;
        }
        case MoveKind::Energy:
            w.knob.upper("ENERGY");
            w.page.upper("HOME");
            break;
        case MoveKind::Thin:
            w.knob.upper("THIN");
            w.page.upper("HOME");
            break;
        default: w.knob.upper("KNOB"); break;
    }
    return w;
}

DBOY_COLD KnobWords knobWords(const Project& pj, int ground, const KnobRef& r) {
    KnobWords w;
    if (r.kind == KnobRef::Master) w.knob.add("MAIN"), w.page.add("MIX");
    else if (r.kind == KnobRef::Morph) w.knob.add("MORPH"), w.page.add("WHAT TEMP LAST TURNED");
    else if (SongKnob k; songKnob(pj, ground, r, k)) w = knobWords(pj, k);
    return w;
}

DBOY_COLD void untaught(const Project& pj, int cc, int channel, Text& out) {
    midi::Control c;
    out.add("CC ").num(cc).add(", CH ").num(channel + 1);
    if (!midi::ControlMap::map({midi::Type::ControlChange, (uint8_t)channel, (uint8_t)cc, 0}, c)) {
        out.add(" just moved: it has learned no knob");
        return;
    }
    switch (c.what) {
        case midi::Ctl::Ground: out.add(" picks the Ground"); break;
        case midi::Ctl::SlotOn: out.add(" switches ").add(sendName(pj, c.index)); break;
        case midi::Ctl::Punch:
            out.add(" turns ").add(fxLabel(pj.fx, FX_PUNCH, kPunchAmount)).add(" of the whole mix");
            break;
        case midi::Ctl::Morph: out.add(" is MORPH's pedal"); break;
        case midi::Ctl::Throw: out.add(" throws lane ").num(c.index + 1).add(" into ").add(sendName(pj, c.slot)); break;
        case midi::Ctl::InsertOn: out.add(" switches lane ").num(c.index + 1).add("'s AMP"); break;
        default: break;
    }
    out.add(" until you teach it a knob");
}

}   // namespace app
