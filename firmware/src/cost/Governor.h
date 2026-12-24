#ifndef __COST_GOVERNOR_H
#define __COST_GOVERNOR_H

// Decides WHEN to climb or descend the degrade ladder, from the measured load of each audio block (cycles used / cycles available).
// Climbing is quick (a dropout is audible), descending is slow and needs a clear margin (so it never flaps).
//
//   panic      one block this heavy, or one the caller sees coming, climbs at once, even while settling; after a climb it waits `panicHoldBlocks`
//              so the new level can show in the measurement first. Without a block made ahead, one is late from about 93%, not 100: the interrupt can start 50 us late (K9)
//   enter      the smoothed load stays at or above this for `enterBlocks` blocks -> climb a step
//   exit       the smoothed load stays at or below this for `exitBlocks` blocks -> descend a step
//   steady     a second reading for enter and exit alone, where the load of a block does not say what is left over time (audio/AheadLoad.h)
//   settle     blocks to ignore after a change, so the smoothed load reflects the new level before it is judged again
//   peakExit   a descent must also fit under this at the recent PEAK: the slow-decaying block maximum plus the load the step gives back
//              (#408: the smoothed load can sit well under exit while onset blocks peak near panic; giving a 4 u amp back then overran
//              on the next onset, climbed, and repeated about once a second)
//   roomy      ... and well under it, so the next step cannot be what fills a block: descend after `roomyBlocks` instead. Without it one heavy
//              bar thinned a song for as many seconds as it took rungs (40 s and more, at a third of the load)
//   backoff    a panic within exitBlocks of a descent doubles the wait before the next descent (up to 2^maxBackoff), so a step whose
//              cost the caller under-states can still only flap rarely; a descent that holds for exitBlocks clears it
// A block is 32 samples = 0.73 ms at 44.1 kHz, so the defaults are: panic immediately, climb after ~47 ms, descend after ~1 s (~1/8 s with
// clear room).
// All thresholds are guesses until the board is measured; they are plain constants for that reason.
namespace cost {

struct GovernorConfig {
    float panic = 0.90f;
    float enter = 0.85f;
    float exit = 0.60f;
    int enterBlocks = 64;
    int exitBlocks = 1400;
    int settleBlocks = 48;
    int panicHoldBlocks = 8;     // ~6 ms
    int panicMost = 32;          // rungs one panic may climb
    float smoothing = 1.0f / 16.0f;
    float peakExit = 0.85f;
    float roomy = 0.70f;
    int roomyBlocks = 175;
    float peakDecay = 1.0f / 32768.0f;   // per block: a peak fades by 0.1 in ~2.4 s, so a bar's worst onset is still remembered
    int maxBackoff = 4;                  // up to 16 x exitBlocks (~16 s)
};

class Governor {
   public:
    explicit Governor(const GovernorConfig& c = GovernorConfig()) : c_(c) {}

    // Call once per audio block. `maxLevel` = ladder length. `giveBack` = the load share descending one step would add back (the
    // step's saved cost as a share of a block; 0 if unknown). Returns the (possibly new) level.
    // `panicSteps`: how many rungs a panic climbs at once (what the caller reckons the overshoot needs; one at a time costs an overrun each).
    // `ahead`: the load the caller sees coming (the next step line on what sounds now): it panics, and holds a descent back, as a measured block does.
    // The caller counts at most panicHoldBlocks voice rungs among them: one lands a block (audio/EngineLanes.h trimOne), so all of them show in
    // the load before the next panic is judged and none is taken twice (nearly: when the tail rung holds the steal fades a trim slips a block,
    // at most one rung too many). Detail rungs land at once. panicMost bounds what one outlier block costs: that many descents, a second each.
    int update(float load, int maxLevel, float giveBack = 0.0f, int panicSteps = 1, float ahead = 0.0f, float steady = 0.0f) {
        ema_ += ((steady > load ? steady : load) - ema_) * c_.smoothing;
        peak_ = load > peak_ - c_.peakDecay ? load : peak_ - c_.peakDecay;
        if (sinceDescend_ < c_.exitBlocks && ++sinceDescend_ == c_.exitBlocks) backoff_ = 0;   // the last descent held
        if (maxLevel < 0) maxLevel = 0;
        if (level_ > maxLevel) level_ = maxLevel;
        if (panicHold_ > 0) --panicHold_;
        else if (load >= c_.panic || ahead >= c_.panic) {
            if (sinceDescend_ < c_.exitBlocks && backoff_ < c_.maxBackoff) ++backoff_;   // the descent just taken did not fit
            sinceDescend_ = c_.exitBlocks;
            climb(maxLevel, panicSteps < c_.panicMost ? panicSteps : c_.panicMost);
            return level_;
        }
        if (settle_ > 0) { --settle_; return level_; }
        if (ema_ >= c_.enter) { if (++high_ >= c_.enterBlocks) climb(maxLevel); } else high_ = 0;
        // low_ only counts while there is something to give back, so it cannot grow without bound at level 0
        const float top = (peak_ > ahead ? peak_ : ahead) + giveBack;
        if (level_ > 0 && ema_ <= c_.exit && top <= c_.peakExit) {
            if (++low_ >= ((top <= c_.roomy ? c_.roomyBlocks : c_.exitBlocks) << backoff_)) { --level_; low_ = 0; settle_ = c_.settleBlocks; panicHold_ = 0; sinceDescend_ = 0; }
        } else low_ = 0;
        return level_;
    }

    int level() const { return level_; }
    const GovernorConfig& config() const { return c_; }
    float smoothedLoad() const { return ema_; }
    float recentPeak() const { return peak_; }
    void reset() { level_ = 0; ema_ = peak_ = 0.0f; high_ = low_ = settle_ = panicHold_ = backoff_ = 0; sinceDescend_ = c_.exitBlocks; }

   private:
    void climb(int maxLevel, int steps = 1) {
        high_ = low_ = 0;
        if (level_ < maxLevel) { level_ += steps; if (level_ > maxLevel) level_ = maxLevel; settle_ = c_.settleBlocks; panicHold_ = c_.panicHoldBlocks; }
    }
    GovernorConfig c_;
    int level_ = 0;
    float ema_ = 0.0f, peak_ = 0.0f;
    int high_ = 0, low_ = 0, settle_ = 0, panicHold_ = 0, backoff_ = 0;
    int sinceDescend_ = c_.exitBlocks;   // blocks since the last descent, stopping at exitBlocks
};

}  // namespace cost

#endif
