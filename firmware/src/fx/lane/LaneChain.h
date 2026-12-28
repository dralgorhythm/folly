#ifndef __FX_LANE_LANE_CHAIN_H
#define __FX_LANE_LANE_CHAIN_H

// Runs the rows of fx/lane/LaneFx.h. Not part of the contract: no effect includes this file.
#include <stdint.h>

#include "core/capacity/LaneFx.h"
#include "fx/FxUtil.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Slots.h"

namespace fx {
class FxAmp;
namespace lane {

// One effect's state and line, shared by the lanes. Audio interrupt only, but for the pool's init.
struct Unit {
    void* line = nullptr;
    FxAmp* amp = nullptr;   // lent, while its effect uses one
    alignas(8) unsigned char state[cap::kFxStateBytes];
    const EffectDesc* d = nullptr;   // nullptr: free
    uint32_t dirty = 0, clean = 0;   // bytes of the line that may hold something, and how many of those are zeros again
    bool ready = false;   // started. On a used line it waits until step() has cleared as much as it uses
};

class LaneFxPool {
   public:
    // `lines`: room for n of them, cap::kFxLineBytes each. None: every lane plays dry.
    void init(float sampleRate, uint32_t* lines, int n);
    Unit* take(const EffectDesc* d);
    void give(Unit* u);
    // Who has each amp: kFreeAmp, kLentAmp, or a number of the owner's own, which is left alone
    void setAmps(FxAmp* amps, int8_t* holder, int n) {
        amps_ = amps;
        holder_ = holder;
        nAmps_ = n;
    }
    static constexpr int8_t kFreeAmp = -1, kLentAmp = -2;
    void step();   // once a block, before the lanes: clears a little of a used line
    void wipe();   // clears every line no effect runs on. Main loop, with the effects held
    bool clearing() const { return clearing_; }   // step() has work, though no lane may
    float sampleRate() const { return sr_; }
    Place place;   // of the block being played: LaneRack::at()
    int inUse() const;

   private:
    Unit units_[cap::kLaneFxRunning];
    int lines_ = 0;
    FxAmp* amps_ = nullptr;
    int8_t* holder_ = nullptr;
    int nAmps_ = 0;
    bool clearing_ = false;
    float sr_ = 44100.0f;
};

class LaneChain {
   public:
    void init(LaneFxPool* pool);
    // Control rate, only when something moved. `want` is copied.
    void set(const Settings& want, const Song& song);
    // Added to a record's WET (k 0) or its effect's point k - 1, -1..1 of the point's reach, after the knob and the
    // locks. Stays until the next move().
    void move(int record, int k, float offset);
    // mask: records whose effect fades out, stops and is cleared (bit i: record i).
    // lite: records in their cheaper way (EffectDesc::lite).
    void shed(uint8_t mask, uint8_t lite) {
        shed_ = mask;
        if (lite != lite_) {
            lite_ = lite;
            for (Slot& s : slot_) s.stale = true;
        }
    }

    uint8_t resting() const { return shed_; }   // main loop: the records it holds off, a block stale at worst

    bool idle() const;   // process() need not be called. Else call it once a block, played or not
    bool ringing() const;   // a tail may still sound
    // n is 32 or 64, in place. `sounding`: the buffers hold something (else they are zeros); `before`: so did the block
    // before.
    void process(float* l, float* r, int n, bool sounding, bool before);
    void clear();   // every tail gone at once
    float level(int record, int k) const;   // main loop, a block stale at worst; 0 if nothing runs or it has no parts
    float sweep(int record) const;   // main loop, a block stale at worst; 0.5 if nothing runs
    float cost() const;   // voice units of what runs now
    float fullCost() const;   // asleep or not
    float asleepCost() const;   // asleep, and will run again at the next sound

   private:
    struct Gains {
        float dry, wet;
    };
    static Gains gains(Mix m, float w);
    struct Slot {
        Unit* u = nullptr;
        Ramp wet;
        Gains gains = {1.0f, 0.0f};   // WET at `gainsAt` in the way of `gainsFor`
        float gainsAt = 0.0f;
        Mix gainsFor = Mix::Blend;
        float loud = 0.0f, held = 1.0f;   // the effect's peak, falling slowly, and what that takes off it
        int32_t quiet = 0;   // samples of silence in and out
        bool asleep = true, stale = true;   // stale: values to hand over
        bool heard = false;
        int32_t fadeIn = 0;
        float offset[1 + cap::kFxPoints] = {};
    };
    float wetTarget(int record) const;
    void handOver(int record);
    void settle();
    // keeps its unit; the pool clears the line
    void rest(Slot& s) {
        s.u->ready = false;
        s.asleep = true;
        s.wet.snap(0.0f);
    }
    LaneFxPool* pool_ = nullptr;
    Settings want_ = {};
    const EffectDesc* d_[cap::kLaneFx] = {};
    uint8_t order_[cap::kLaneFx] = {0, 1, 2};   // the order that plays: want_'s, once every effect has faded out
    Slot slot_[cap::kLaneFx];
    Song song_;
    uint8_t shed_ = 0, lite_ = 0;
    bool still_ = true;   // every effect slept at the end of the last process()
};

}   // namespace lane
}   // namespace fx

#endif
