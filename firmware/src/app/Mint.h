// Minting a card (design 13.3, issue #171): what TEMP holds away from home, kept as a card of the project's own, so the gesture can be played
// again from the hand. A card can make a COLOUR offset, a root, a world knob (with MISCHIEF and QUANTIZE), the resting Energy, the swing and
// the DUCK depth; a value TEMP moved that is none of those (an engine's own knob, an effect's) is left out. A lane's move is addressed by the
// role the lane holds now (lowest, highest, busiest, quietest: so the card means the same on another Ground), or by the lane itself when it
// holds none. The amount is how far TEMP has the value from home, so the card landed on the song at home plays what TEMP was playing.
//
// Pure: the main loop's, with the audio held when the project is the one playing. Minting writes the project only (a save writes the card).
#pragma once
#include <stddef.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/Cards.h"
#include "app/Fmt.h"
#include "app/Temp.h"
#include "app/ProjectParts.h"
#include "app/WorldWord.h"

namespace app {

enum class Minted : uint8_t { Made, Nothing, Full };   // Nothing: TEMP holds no value a card can move. Full: the project has cap::kMintedCards

namespace mint {

inline bool within(uint32_t off, size_t at, size_t size) { return off >= at && off < at + size; }

// The table slot a minted card takes, by its first move: a world's knob, the Energy and the swing are When; PAN and the sends are Where;
// the rest of the sound is What.
constexpr CardSlot slotOf(const MintFx& f) {
    const CardDo w = (CardDo)f.what;
    if (w == CardDo::WorldKnob || w == CardDo::Rest || w == CardDo::Swing) return CardSlot::When;
    using namespace engines::colour;
    return w == CardDo::Offset && (f.index == PAN || f.index == REVERB || f.index == DELAY) ? CardSlot::Where : CardSlot::What;
}

// How a lane's move is addressed: the first role the lane holds now, or the lane itself.
inline void laneTarget(const Project& pj, const Ground& g, const CardCtx& c, int lane, MintFx& f) {
    static constexpr CardTarget kRoles[] = {CardTarget::Lowest, CardTarget::Highest, CardTarget::Busiest, CardTarget::Quietest};   // (the ones that hold still first)
    for (CardTarget tg : kRoles) {
        if (tg == CardTarget::Busiest && !(c.hits && c.hits[lane])) continue;   // (nothing counted: no lane is the busy one)
        if (CardTable::roleLane(pj, g, tg, c) == lane) { f.target = (uint8_t)tg; return; }
    }
    f.target = (uint8_t)CardTarget::Lane;
    f.arg = (uint16_t)lane;
}

// TEMP's edit `e` as a card's move by `d`. False: no card can make it (or it is another Ground's).
inline bool fxOf(const Project& pj, const TempEdit& e, int d, const CardCtx& c, MintFx& f) {
    const Ground& g = pj.grounds[c.ground];
    const size_t gAt = parts::groundAt(c.ground);
    f = MintFx{0, (uint8_t)CardTarget::None, 0, 0, (int16_t)d, 0};
    if (within(e.off, parts::kSounds, sizeof(Project::sounds))) {
        const size_t in = (e.off - parts::kSounds) % sizeof(Sound), lane = parts::laneOf(e.off);
        if (e.wide != 2 || !within((uint32_t)in, offsetof(Sound, colour), sizeof(int16_t) * engines::colour::kParams) || (in - offsetof(Sound, colour)) % 2) return false;
        f.what = (uint8_t)CardDo::Offset;
        f.index = (uint8_t)((in - offsetof(Sound, colour)) / 2);
        laneTarget(pj, g, c, (int)lane, f);
        return true;
    }
    if (e.off == parts::kFx + offsetof(FxSettings, comp) + sizeof(int16_t) * kFxDuckDepth && e.wide == 2) { f.what = (uint8_t)CardDo::Duck; return true; }
    if (e.wide != 1) return false;
    if (e.off == offsetof(Project, swing)) { f.what = (uint8_t)CardDo::Swing; return g.swing == kFollowSwing; }   // (heard only while the Ground follows)
    if (e.off == gAt + offsetof(Ground, swing)) { f.what = (uint8_t)CardDo::Swing; return e.home != kFollowSwing && g.swing != kFollowSwing; }
    if (e.off == gAt + offsetof(Ground, rest)) { f.what = (uint8_t)CardDo::Rest; return true; }
    if (within(e.off, gAt + offsetof(Ground, lanes), sizeof(Ground::lanes))) {
        const size_t in = (e.off - gAt - offsetof(Ground, lanes)) % sizeof(LaneHead), lane = (e.off - gAt - offsetof(Ground, lanes)) / sizeof(LaneHead);
        if (in != offsetof(LaneHead, root)) return false;
        f.what = (uint8_t)CardDo::Pitch;
        laneTarget(pj, g, c, (int)lane, f);
        return true;
    }
    if (within(e.off, gAt + offsetof(Ground, worlds), sizeof(Ground::worlds))) {
        const size_t in = (e.off - gAt - offsetof(Ground, worlds)) % sizeof(WorldSetup), slot = (e.off - gAt - offsetof(Ground, worlds)) / sizeof(WorldSetup);
        if (slot > 1 || g.worlds[slot].type == core::kNoUnit) return false;   // (a card names world A or world B)
        if (within((uint32_t)in, offsetof(WorldSetup, knobs), cap::kWorldKnobs)) f.index = (uint8_t)(in - offsetof(WorldSetup, knobs));
        else if (in == offsetof(WorldSetup, mischief)) f.index = kKnobMischief;
        else if (in == offsetof(WorldSetup, quantize)) f.index = kKnobQuantize;
        else return false;
        f.what = (uint8_t)CardDo::WorldKnob;
        f.target = (uint8_t)(slot ? CardTarget::WorldB : CardTarget::WorldA);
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
        case CardTarget::WorldA: case CardTarget::WorldB: return "WORLD";
        case CardTarget::Lane: return "LANE";
        default: return "GROUND";
    }
}


// What a move changes, as a knob is called on its page.
inline const char* knobWord(const MintFx& f) {
    switch ((CardDo)f.what) {
        case CardDo::Offset: return f.index < engines::colour::kParams ? engines::colour::kParamDefs[f.index].name : "SOUND";
        case CardDo::Duck: return "DUCK";
        case CardDo::Swing: return "SWING";
        case CardDo::Rest: return "ENERGY";
        case CardDo::Pitch: return "PITCH";
        case CardDo::WorldKnob: return f.index == kKnobMischief ? "MISCHIEF" : f.index == kKnobQuantize ? "QUANTIZE" : "WORLD";
        default: return "MOVE";
    }
}

}  // namespace mint

// What a minted card changes, for its page (LS): each move's knob and which way, in the order they were kept ("FILTER UP, DELAY DOWN").
// A knob that comes twice (two lanes' FILTER, three of a world's knobs) is said once, with the first one's way.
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

// How far a move's value can travel: the size of its range.
inline int mintSpan(const MintFx& f) {
    switch ((CardDo)f.what) {
        case CardDo::Offset: { const core::ParamDef& p = engines::colour::kParamDefs[f.index]; return p.hi - p.lo; }
        case CardDo::Pitch: return lim::kRoot.hi - lim::kRoot.lo;
        case CardDo::Rest: return EN_PEAK - EN_BREAK;
        case CardDo::Swing: return lim::kSwing.hi - lim::kSwing.lo;
        case CardDo::Duck: return fxMax(fxDef(FX_COMP, kFxDuckDepth));
        default: return f.index == kKnobQuantize ? lim::kQuantize.hi - lim::kQuantize.lo : lim::kWorldKnob.hi - lim::kWorldKnob.lo;
    }
}

// What TEMP (`log`) holds away from home in `pj`, as the moves of a card, in the order TEMP took them. When it holds more than
// cap::kMintFx a card can make, the ones that travelled furthest across their range are kept (design: and nothing is said). `c`: the Ground
// that plays and its lanes' hits in the last bar (the roles). Returns how many (0: nothing to keep).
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
    for (int drop = n - cap::kMintFx; drop > 0; --drop) {   // the least travelled goes (the later one of two the same)
        int least = 0;
        for (int i = 1; i < n; ++i) if (travel[i] <= travel[least]) least = i;
        for (int i = least; i + 1 < n; ++i) { all[i] = all[i + 1]; travel[i] = travel[i + 1]; }
        --n;
    }
    for (int i = 0; i < n; ++i) out[i] = all[i];
    return n;
}

// Mints it: the card takes a free place among the project's own and the next number, and `id` is what the hand holds for it.
inline Minted mintCard(Project& pj, const TempLog& log, const CardCtx& c, uint16_t& id) {
    MintedCard m{};
    m.nFx = (uint8_t)mintMoves(pj, log, c, m.fx);
    if (!m.nFx) return Minted::Nothing;
    MintedCard* at = nullptr;
    for (MintedCard& x : pj.minted) if (!x.id && !at) at = &x;
    if (!at || pj.mints >= 0xffff - kMintBase) return Minted::Full;
    pj.mints = (uint16_t)(pj.mints + 1);
    m.id = id = (uint16_t)(kMintBase + pj.mints);
    m.slot = (uint8_t)mint::slotOf(m.fx[0]);
    const CardTarget to = (CardTarget)m.fx[0].target;
    const bool world = to == CardTarget::WorldA || to == CardTarget::WorldB;   // (called by the World it was made on)
    Str<sizeof(MintedCard::name)> name(world ? worldWord(pj.grounds[c.ground], to == CardTarget::WorldB).c_str() : mint::word(m.fx[0]));
    if (to == CardTarget::Lane) name.ch(' ').num(m.fx[0].arg + 1);
    const int number = pj.mints % 100;
    name.ch(' ').ch((char)('0' + number / 10)).ch((char)('0' + number % 10));
    memcpy(m.name, name.c_str(), (size_t)name.size());
    *at = m;
    return Minted::Made;
}

// A copy of `from` (a minted card of this project or of another, app/Clipboard.h) as a card of `pj`'s own: its moves and its life, a free
// place, the next number here, and that number at the end of its name, so no two of a project's cards are called the same.
inline Minted mintCopy(Project& pj, const MintedCard& from, uint16_t& id) {
    if (!from.id || !from.nFx) return Minted::Nothing;
    MintedCard* at = nullptr;
    for (MintedCard& x : pj.minted) if (!x.id && !at) at = &x;
    if (!at || pj.mints >= 0xffff - kMintBase) return Minted::Full;
    MintedCard m = from;
    pj.mints = (uint16_t)(pj.mints + 1);
    m.id = id = (uint16_t)(kMintBase + pj.mints);
    const int n = (int)strnlen(m.name, sizeof(m.name) - 1), number = pj.mints % 100;
    if (n >= 2) { m.name[n - 2] = (char)('0' + number / 10); m.name[n - 1] = (char)('0' + number % 10); }   // (mintCard ends every name in its number)
    *at = m;
    return Minted::Made;
}

}  // namespace app
