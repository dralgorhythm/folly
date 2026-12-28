#include "app/Thin.h"

#include <algorithm>

#include "core/Cold.h"

namespace app {

namespace {
// Keep as Sequencer::phraseHits. null: nothing.
const StepCore* phraseHit(const Phrase& ph, const LaneHead& h, int i, int s) {
    const uint8_t rate = phraseRate(h);
    if (rate == PR_HALF && (i & 1)) return nullptr;
    const StepCore& c = ph.steps[(h.rotate + (rate == PR_HALF ? i / 2 : rate == PR_DOUBLE ? 2 * i + s : i)) % ph.len];
    return stepOn(c) ? &c : nullptr;
}
}   // namespace

DBOY_COLD ThinCut thinCut(const Ground& g, int lane, const Phrase* ph) {
    const LaneHead& h = g.lanes[lane];
    uint16_t score[cap::kMaxSteps * 2];   // DOUBLE: two on a step
    int n = 0;
    const auto with = [&](const StepCore& c, int i, int s) {
        if ((c.cond == COND_ALWAYS || c.cond == COND_NOT_FILL) && !belowWindow(c, g.rest) && !aboveWindow(c, g.rest))
            score[n++] = (uint16_t)phraseScore(c, i, s);
    };
    // DOUBLE
    const int all = g.bars * cap::kStepsPerBar, len = h.len < all ? h.len : all,
              twice = ph && phraseRate(h) == PR_DOUBLE ? 2 : 1;
    for (int i = 0; i < len; ++i) {   // only the steps the Ground gets to
        if (!ph) {
            if (stepPlays(g, lane, i, false)) with(stepAt(g, lane, i), i, 0);
            continue;
        }
        // a phrase rests with the band at BREAK
        for (int s = 0; s < twice && ph->len && !(g.rest == EN_BREAK && (s || metricRank(i % cap::kStepsPerBar) > 1));
             ++s)
            if (const StepCore* const c = phraseHit(*ph, h, i, s)) with(*c, i, s);
    }
    ThinCut c;
    c.of = c.left = (uint8_t)n;
    if (!h.rests || n < 2) return c;   // the strongest always plays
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

const ThinCut ThinCuts::kAll;

DBOY_COLD void ThinCuts::work(const Ground& g, int ground, int lane, const Phrase* ph) {
    due_ &= (uint16_t) ~(1u << lane);
    cut_[lane] = g.lanes[lane].rests ? thinCut(g, lane, ph) : ThinCut();
    key_[lane] = keyOf(g, lane);
    who_[lane] = whoOf(ground, ph);
}

DBOY_COLD bool ThinRing::rests(int lane, int share, int vel, uint32_t place) const {
    const int mine = thinScore(vel, place), n = std::min((int)n_[lane], kKept);
    int less = 0, most = 0;
    for (int i = 0; i < n; ++i) {
        const int s = thinScore(hit_[lane][i] >> 6, hit_[lane][i] & 63u);   // heard()'s two parts
        less += s < mine;
        most = std::max(most, s);
    }
    return mine < most && less < thinHeld(share, n);
}

}   // namespace app
