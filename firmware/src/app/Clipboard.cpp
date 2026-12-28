#include "app/Clipboard.h"

#include "app/Fmt.h"
#include "app/Kit.h"

namespace app {

uint16_t bringPhrase(Project& pj, const Phrase& ph, const uint16_t* spare, int nSpare) {
    const Phrase* here = phraseAt(pj, ph.id);
    if (here && !isOwnPhrase(ph.id)) return ph.id;
    if (isOwnPhrase(ph.id))   // by what it plays: an own phrase's number is only its song's
        for (const Phrase& own : pj.phrases)
            if (isOwnPhrase(own.id) && own.len == ph.len && !memcmp(own.steps, ph.steps, sizeof(ph.steps)))
                return own.id;
    Phrase in = ph;
    if (here) {
        in.id = nextOwnPhrase(pj);
        if (!in.id) return 0;
        Str<kPhraseName> name;
        name.add("MINE ").num(in.id - kOwnPhraseId0 + 1);
        memset(in.name, 0, sizeof(in.name));
        memcpy(in.name, name.c_str(), (size_t)name.n + 1);
    }
    return keepPhrase(pj, in, spare, nSpare) < 0 ? 0 : in.id;
}

Pasted pasteGround(Project& pj, int to, const GroundClip& c, const uint16_t* spare, int nSpare) {
    Pasted r;
    Ground& g = pj.grounds[to];
    g = c.ground;   // first, so phrases it plays that are here already keep their places
    LockLoss lost = 0;
    for (int l = 0; l < cap::kLanes; ++l) {
        Sound& s = pj.sounds[l];
        const Sound& was = c.sounds[l];
        if (s.engine == core::kNoUnit && was.engine != core::kNoUnit) {
            putKitSound(s, was);
            r.effects = !dropLaneEffects(pj, l) && r.effects;
            r.took |= (uint16_t)(1u << l);
        }
        lost |= lockLoss(l, was, s);
        const Phrase& ph = c.phrases[l];
        if (heardFrom(g.lanes[l]) != SRC_PHRASE || !ph.id) continue;
        int twin = 0;
        while (c.phrases[twin].id != ph.id) ++twin;   // two lanes on one phrase stay on one
        const uint16_t id = twin < l ? g.lanes[twin].phrase : bringPhrase(pj, ph, spare, nSpare);
        if (id) g.lanes[l].phrase = id;
        else r.phrases = false;
    }
    clearEngineLocks(g, lost);   // a lock names a value of the engine or effect it was made on
    for (int l = 0; l < cap::kLanes; ++l)
        r.other = r.other ||
            (lanePlaysOn(pj, g, l) &&
             (pj.sounds[l].engine != c.sounds[l].engine || pj.sounds[l].preset != c.sounds[l].preset));
    return r;
}

}   // namespace app
