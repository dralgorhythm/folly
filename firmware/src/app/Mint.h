// Minting a card from what TEMP holds away from home. What no card can make (an engine's own knob, an effect's) is left
// out. A lane's move goes by the lane's role, to mean the same on another Ground, or by the lane. The amount is the
// distance from home. Main loop's, with the audio held when the project is the one playing. Minting writes the project
// only.
#pragma once
#include <stddef.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/Cards.h"
#include "app/Fmt.h"
#include "app/Temp.h"
#include "app/ProjectParts.h"

namespace app {

enum class Minted : uint8_t { Made, Nothing, Full };   // Nothing: no value a card can move. Full: cap::kMintedCards

namespace mint {

inline bool within(uint32_t off, size_t at, size_t size) { return off >= at && off < at + size; }

// The table slot, by its first move.
constexpr CardSlot slotOf(const MintFx& f) {
    const CardDo w = (CardDo)f.what;
    if (w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Swing) return CardSlot::When;
    using namespace engines::colour;
    return w == CardDo::Offset && (f.index == PAN || f.index == REVERB || f.index == DELAY) ? CardSlot::Where
                                                                                            : CardSlot::What;
}

inline void laneTarget(const Project& pj, const Ground& g, const CardCtx& c, int lane, MintFx& f) {
    // those that hold still first
    static constexpr CardTarget kRoles[] = {CardTarget::Lowest, CardTarget::Highest, CardTarget::Busiest,
                                            CardTarget::Quietest};
    for (CardTarget tg : kRoles) {
        if (tg == CardTarget::Busiest && !(c.hits && c.hits[lane])) continue;   // nothing counted
        if (CardTable::roleLane(pj, g, tg, c) == lane) {
            f.target = (uint8_t)tg;
            return;
        }
    }
    f.target = (uint8_t)CardTarget::Lane;
    f.arg = (uint16_t)lane;
}

// False: no card can make it, or it is another Ground's.
inline bool fxOf(const Project& pj, const TempEdit& e, int d, const CardCtx& c, MintFx& f) {
    const Ground& g = pj.grounds[c.ground];
    const size_t gAt = parts::groundAt(c.ground);
    f = MintFx{0, (uint8_t)CardTarget::None, 0, 0, (int16_t)d, 0};
    if (within(e.off, parts::kSounds, sizeof(Project::sounds))) {
        const size_t in = (e.off - parts::kSounds) % sizeof(Sound), lane = parts::laneOf(e.off);
        if (e.wide != 2 || !within((uint32_t)in, offsetof(Sound, colour), sizeof(int16_t) * engines::colour::kParams) ||
            (in - offsetof(Sound, colour)) % 2)
            return false;
        f.what = (uint8_t)CardDo::Offset;
        f.index = (uint8_t)((in - offsetof(Sound, colour)) / 2);
        laneTarget(pj, g, c, (int)lane, f);
        return true;
    }
    if (e.off == parts::kFx + offsetof(FxSettings, comp) + sizeof(int16_t) * kFxDuckDepth && e.wide == 2) {
        f.what = (uint8_t)CardDo::Duck;
        return true;
    }
    if (e.wide != 1) return false;
    // heard only while the Ground follows
    if (e.off == offsetof(Project, swing)) {
        f.what = (uint8_t)CardDo::Swing;
        return g.swing == kFollowSwing;
    }
    if (e.off == gAt + offsetof(Ground, swing)) {
        f.what = (uint8_t)CardDo::Swing;
        return e.home != kFollowSwing && g.swing != kFollowSwing;
    }
    if (e.off == gAt + offsetof(Ground, rest)) {
        f.what = (uint8_t)CardDo::Rest;
        return true;
    }
    if (within(e.off, gAt + offsetof(Ground, lanes), sizeof(Ground::lanes))) {
        const size_t in = (e.off - gAt - offsetof(Ground, lanes)) % sizeof(LaneHead),
                     lane = (e.off - gAt - offsetof(Ground, lanes)) / sizeof(LaneHead);
        if (in != offsetof(LaneHead, root)) return false;
        f.what = (uint8_t)CardDo::Pitch;
        laneTarget(pj, g, c, (int)lane, f);
        return true;
    }
    if (within(e.off, gAt + offsetof(Ground, worlds), sizeof(Ground::worlds))) {
        const size_t in = (e.off - gAt - offsetof(Ground, worlds)) % sizeof(WorldSetup),
                     slot = (e.off - gAt - offsetof(Ground, worlds)) / sizeof(WorldSetup);
        if (g.worlds[slot].type == core::kNoUnit) return false;
        if (within((uint32_t)in, offsetof(WorldSetup, knobs), cap::kWorldKnobs))
            f.index = (uint8_t)(in - offsetof(WorldSetup, knobs));
        else if (in == offsetof(WorldSetup, mischief)) f.index = kKnobMischief;
        else if (in == offsetof(WorldSetup, quantize)) f.index = kKnobQuantize;
        else return false;
        f.what = (uint8_t)CardDo::WorldKnob;
        f.target = (uint8_t)(slot < 2 ? (int)CardTarget::WorldA + (int)slot : (int)CardTarget::WorldC + (int)slot - 2);
        return true;
    }
    return false;
}

inline const char* word(const MintFx& f) {
    switch ((CardTarget)f.target) {
        case CardTarget::Lowest: return "LOWEST";
        case CardTarget::Highest: return "HIGHEST";
        case CardTarget::Busiest: return "BUSIEST";
        case CardTarget::Quietest: return "QUIETEST";
        case CardTarget::WorldA:
        case CardTarget::WorldB:
        case CardTarget::WorldC:
        case CardTarget::WorldD: return "WORLD";
        case CardTarget::Lane: return "LANE";
        default: return "GROUND";
    }
}

inline const char* knobWord(const MintFx& f) {
    switch ((CardDo)f.what) {
        case CardDo::Offset:
            return f.index < engines::colour::kParams ? engines::colour::kParamDefs[f.index].name : "SOUND";
        case CardDo::Duck: return "DUCK";
        case CardDo::Swing: return "SWING";
        case CardDo::Rest: return "ENERGY";
        case CardDo::Pitch: return "PITCH";
        case CardDo::WorldKnob:
            return f.index == kKnobMischief ? "MISCHIEF" : f.index == kKnobQuantize ? "QUANTIZE" : "WORLD";
        default: return "MOVE";
    }
}

}   // namespace mint

// "FILTER UP, DELAY DOWN". A knob that comes twice is said once.
template <class S>
inline void mintSays(const MintedCard& m, S& out) {
    for (int i = 0; i < m.nFx && i < cap::kMintFx; ++i) {
        const char* w = mint::knobWord(m.fx[i]);
        bool said = false;
        for (int k = 0; k < i; ++k) said = said || mint::knobWord(m.fx[k]) == w;
        if (said) continue;
        if (out.size()) out.add(", ");
        out.add(w).add(m.fx[i].by < 0 ? " DOWN" : " UP");
    }
}

inline int mintSpan(const MintFx& f) {
    switch ((CardDo)f.what) {
        case CardDo::Offset: {
            const core::ParamDef& p = engines::colour::kParamDefs[f.index];
            return p.hi - p.lo;
        }
        case CardDo::Pitch: return lim::kRoot.hi - lim::kRoot.lo;
        case CardDo::Rest: return EN_PEAK - EN_BREAK;
        case CardDo::Swing: return lim::kSwing.hi - lim::kSwing.lo;
        case CardDo::Duck: return fxMax(fxDef(FX_COMP, kFxDuckDepth));
        default:
            return f.index == kKnobQuantize ? lim::kQuantize.hi - lim::kQuantize.lo
                                            : lim::kWorldKnob.hi - lim::kWorldKnob.lo;
    }
}

// In TEMP's order. Past cap::kMintFx those that travelled furthest across their range are kept. `c`: the Ground that
// plays and its lanes' hits (the roles). Returns how many.
inline int mintMoves(const Project& pj, const TempLog& log, const CardCtx& c, MintFx* out) {
    MintFx all[cap::kTempEdits];
    int32_t travel[cap::kTempEdits];
    int n = 0;
    if (c.ground < cap::kGrounds && tempAway(log))
        for (int i = 0; i < log.n && n < cap::kTempEdits; ++i) {
            const TempEdit& e = log.e[i];
            if (e.off == kTempVoid) continue;
            const int d = tempGet(pj, e) - e.home;
            if (!d || !mint::fxOf(pj, e, d, c, all[n])) continue;
            const int span = mintSpan(all[n]);
            travel[n++] = (int32_t)((d < 0 ? -d : d) * 4096 / (span > 0 ? span : 1));
        }
    for (int drop = n - cap::kMintFx; drop > 0; --drop) {   // the least travelled, the later of two the same
        int least = 0;
        for (int i = 1; i < n; ++i)
            if (travel[i] <= travel[least]) least = i;
        for (int i = least; i + 1 < n; ++i) {
            all[i] = all[i + 1];
            travel[i] = travel[i + 1];
        }
        --n;
    }
    for (int i = 0; i < n; ++i) out[i] = all[i];
    return n;
}

inline Minted mintCard(Project& pj, const TempLog& log, const CardCtx& c, uint16_t& id) {
    MintedCard m{};
    m.nFx = (uint8_t)mintMoves(pj, log, c, m.fx);
    if (!m.nFx) return Minted::Nothing;
    MintedCard* at = nullptr;
    for (MintedCard& x : pj.minted)
        if (!x.id && !at) at = &x;
    if (!at || pj.mints >= 0xffff - kMintBase) return Minted::Full;
    pj.mints = (uint16_t)(pj.mints + 1);
    m.id = id = (uint16_t)(kMintBase + pj.mints);
    m.slot = (uint8_t)mint::slotOf(m.fx[0]);
    Str<sizeof(MintedCard::name)> name(mint::word(m.fx[0]));
    if ((CardTarget)m.fx[0].target == CardTarget::Lane) name.ch(' ').num(m.fx[0].arg + 1);
    const int number = pj.mints % 100;
    name.ch(' ').ch((char)('0' + number / 10)).ch((char)('0' + number % 10));
    memcpy(m.name, name.c_str(), (size_t)name.size());
    *at = m;
    return Minted::Made;
}

// `from` (any project's) as a card of `pj`'s own, with the next number here at the end of its name.
inline Minted mintCopy(Project& pj, const MintedCard& from, uint16_t& id) {
    if (!from.id || !from.nFx) return Minted::Nothing;
    MintedCard* at = nullptr;
    for (MintedCard& x : pj.minted)
        if (!x.id && !at) at = &x;
    if (!at || pj.mints >= 0xffff - kMintBase) return Minted::Full;
    MintedCard m = from;
    pj.mints = (uint16_t)(pj.mints + 1);
    m.id = id = (uint16_t)(kMintBase + pj.mints);
    const int n = (int)strnlen(m.name, sizeof(m.name) - 1), number = pj.mints % 100;
    // mintCard ends every name in its number
    if (n >= 2) {
        m.name[n - 2] = (char)('0' + number / 10);
        m.name[n - 1] = (char)('0' + number % 10);
    }
    *at = m;
    return Minted::Made;
}

}   // namespace app
