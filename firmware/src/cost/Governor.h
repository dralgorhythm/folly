#ifndef __COST_GOVERNOR_H
#define __COST_GOVERNOR_H

// Decides when to climb or descend the degrade ladder, from each audio block's load (cycles used / available).
//
//   panic      a block this heavy, or one the caller sees coming, climbs at once, even while settling; then it waits
//   `panicHoldBlocks`.
//              Without a block made ahead, one is late from about 93%: the interrupt can start 50 us late
//   enter      smoothed load at or above this for `enterBlocks` -> climb a step
//   exit       smoothed load at or below this for `exitBlocks` -> descend a step
//   steady     a second reading for enter and exit alone (audio/AheadLoad.h)
//   settle     blocks to ignore after a change, so the smoothed load shows the new level
//   peakExit   a descent must also fit under this at the recent peak plus what the step gives back: onset blocks can
//   peak near panic while the
//              smoothed load sits under exit
//   roomy      under this too, descend after `roomyBlocks` instead, or one heavy bar thins a song for 40 s and more
//   backoff    a panic within exitBlocks of a descent doubles the wait before the next (up to 2^maxBackoff); a descent
//   that holds clears it
// A block is 32 samples = 0.73 ms: climb after ~47 ms, descend after ~1 s (~1/8 s with clear room).
// The thresholds are guesses until measured on the board.
namespace cost {

struct GovernorConfig {
    float panic = 0.90f;
    float enter = 0.85f;
    float exit = 0.60f;
    int enterBlocks = 64;
    int exitBlocks = 1400;
    int settleBlocks = 48;
    int panicHoldBlocks = 8;   // ~6 ms
    int panicMost = 32;
    float smoothing = 1.0f / 16.0f;
    float peakExit = 0.85f;
    float roomy = 0.70f;
    int roomyBlocks = 175;
    float peakDecay = 1.0f / 32768.0f;   // per block: 0.1 in ~2.4 s, so a bar's worst onset is still remembered
    int maxBackoff = 4;   // up to 16 x exitBlocks (~16 s)
};

class Governor {
   public:
    explicit Governor(const GovernorConfig& c = GovernorConfig()) : c_(c) {}

    // Once per audio block. `giveBack`: the load share one descent adds back (0 if unknown). `ahead`: the load the
    // caller sees coming. `panicSteps`: rungs a panic climbs at once, at most panicHoldBlocks of them voice rungs: one
    // lands a block (audio/EngineLanes.h trimOne), so all show in the load before the next panic is judged. panicMost
    // bounds what one outlier block costs: that many descents, a second each.
    int update(float load, int maxLevel, float giveBack = 0.0f, int panicSteps = 1, float ahead = 0.0f,
               float steady = 0.0f) {
        ema_ += ((steady > load ? steady : load) - ema_) * c_.smoothing;
        peak_ = load > peak_ - c_.peakDecay ? load : peak_ - c_.peakDecay;
        if (sinceDescend_ < c_.exitBlocks && ++sinceDescend_ == c_.exitBlocks) backoff_ = 0;   // the last descent held
        if (maxLevel < 0) maxLevel = 0;
        if (level_ > maxLevel) level_ = maxLevel;
        if (panicHold_ > 0) --panicHold_;
        else if (load >= c_.panic || ahead >= c_.panic) {
            // the descent just taken did not fit
            if (sinceDescend_ < c_.exitBlocks && backoff_ < c_.maxBackoff) ++backoff_;
            sinceDescend_ = c_.exitBlocks;
            climb(maxLevel, panicSteps < c_.panicMost ? panicSteps : c_.panicMost);
            return level_;
        }
        if (settle_ > 0) {
            --settle_;
            return level_;
        }
        if (ema_ >= c_.enter) {
            if (++high_ >= c_.enterBlocks) climb(maxLevel);
        } else high_ = 0;
        // stays 0 at level 0, so it can't grow without bound
        const float top = (peak_ > ahead ? peak_ : ahead) + giveBack;
        if (level_ > 0 && ema_ <= c_.exit && top <= c_.peakExit) {
            if (++low_ >= ((top <= c_.roomy ? c_.roomyBlocks : c_.exitBlocks) << backoff_)) {
                --level_;
                low_ = 0;
                settle_ = c_.settleBlocks;
                panicHold_ = 0;
                sinceDescend_ = 0;
            }
        } else low_ = 0;
        return level_;
    }

    int level() const { return level_; }
    const GovernorConfig& config() const { return c_; }
    float smoothedLoad() const { return ema_; }
    float recentPeak() const { return peak_; }
    void reset() {
        level_ = 0;
        ema_ = peak_ = 0.0f;
        high_ = low_ = settle_ = panicHold_ = backoff_ = 0;
        sinceDescend_ = c_.exitBlocks;
    }

   private:
    void climb(int maxLevel, int steps = 1) {
        high_ = low_ = 0;
        if (level_ < maxLevel) {
            level_ += steps;
            if (level_ > maxLevel) level_ = maxLevel;
            settle_ = c_.settleBlocks;
            panicHold_ = c_.panicHoldBlocks;
        }
    }
    GovernorConfig c_;
    int level_ = 0;
    float ema_ = 0.0f, peak_ = 0.0f;
    int high_ = 0, low_ = 0, settle_ = 0, panicHold_ = 0, backoff_ = 0;
    int sinceDescend_ = c_.exitBlocks;   // stops at exitBlocks
};

}   // namespace cost

#endif
