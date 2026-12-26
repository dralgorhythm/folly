#include "app/Thin.h"

#include <algorithm>

#include "core/Cold.h"

namespace app {

namespace {
// What a phrase plays on lane step `i` (Sequencer::phraseHits); null: nothing
const StepCore* phraseHit(const Phrase& ph, const LaneHead& h, int i, int s) {
    const uint8_t rate = phraseRate(h);
    if (rate == PR_HALF && (i & 1)) return nullptr;
    const StepCore& c = ph.steps[(h.rotate + (rate == PR_HALF ? i / 2 : rate == PR_DOUBLE ? 2 * i + s : i)) % ph.len];
    return stepOn(c) ? &c : nullptr;
}
}  // namespace

DBOY_COLD ThinCut thinCut(const Ground& g, int lane, const Phrase* ph) {
    const LaneHead& h = g.lanes[lane];
    uint16_t score[cap::kMaxSteps * 2];   // (DOUBLE: two on a step)
    int n = 0;
    const auto with = [&](const StepCore& c, int i, int s) {
        if ((c.cond == COND_ALWAYS || c.cond == COND_NOT_FILL) && !belowWindow(c, g.rest) && !aboveWindow(c, g.rest)) score[n++] = (uint16_t)thinScore(c.vel, (uint32_t)i, s != 0);
    };
    const int all = g.bars * cap::kStepsPerBar, len = h.len < all ? h.len : all, twice = ph && phraseRate(h) == PR_DOUBLE ? 2 : 1;   // count-ok: DOUBLE
    for (int i = 0; i < len; ++i) {   // (the steps the Ground gets to)
        if (!ph) { if (stepPlays(g, lane, i, false)) with(stepAt(g, lane, i), i, 0); continue; }
        for (int s = 0; s < twice && ph->len; ++s) if (const StepCore* const c = phraseHit(*ph, h, i, s)) with(*c, i, s);
    }
    ThinCut c;
    c.of = c.left = (uint8_t)n;
    if (!h.rests || n < 2) return c;   // count-ok: the strongest always plays
    const int held = std::min(thinHeld(h.rests, n), n - 1);
    std::nth_element(score, score + held, score + n);
    c.least = score[held];
    c.left = (uint8_t)(n - held);
    return c;
}

DBOY_COLD ThinCut thinCut(const Project& pj, const Ground& g, int lane) {
    const LaneHead& h = g.lanes[lane];
    if (heardFrom(h) != SRC_PHRASE) return thinCut(g, lane);
    const Phrase* const ph = phraseAt(pj, h.phrase);
    return ph ? thinCut(g, lane, ph) : ThinCut();
}

DBOY_COLD const ThinCut& ThinCuts::of(const Ground& g, int ground, int lane, const Phrase* ph) {
    const LaneHead& h = g.lanes[lane];
    uint32_t key = (uint32_t)ground + 1;
    for (const uint32_t v : {(uint32_t)h.rests << 16 | (uint32_t)h.len << 8 | h.source, (uint32_t)h.euK << 16 | (uint32_t)h.euR << 8 | h.rates,
                             (uint32_t)(ph ? ph->id : 0) << 16 | (uint32_t)h.rotate << 8 | (uint32_t)g.rest << 4 | g.bars}) key = (key ^ v) * 0x01000193u;   // (FNV's prime)
    key |= 1u;
    if (key_[lane] != key) { cut_[lane] = thinCut(g, lane, ph); key_[lane] = key; }
    return cut_[lane];
}

DBOY_COLD bool ThinRing::rests(int lane, int share, int vel, uint32_t place, uint32_t who, bool keep) {
    if (who_[lane] != who) {
        who_[lane] = who;
        at_[lane] = 0;
        for (uint16_t& s : score_[lane]) s = 0;
    }
    const int mine = thinScore(vel, place);
    if (keep) score_[lane][at_[lane]++ % kKept] = (uint16_t)mine;
    if (!share) return false;
    int n = 0, less = 0, most = 0;
    for (const uint16_t s : score_[lane]) if (s) { ++n; less += s < mine; most = s > most ? s : most; }
    return mine < most && less < thinHeld(share, n);
}

}  // namespace app
