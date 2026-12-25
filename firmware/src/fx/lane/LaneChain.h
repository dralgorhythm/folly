#ifndef __FX_LANE_LANE_CHAIN_H
#define __FX_LANE_LANE_CHAIN_H

// The host of a lane's effects: what runs the rows of fx/lane/LaneFx.h (C5). Not part of the contract, and free to change: an effect is handed
// its state and its line and never sees these classes, so no effect includes this file.
#include <stdint.h>

#include "core/capacity/LaneFx.h"
#include "fx/FxUtil.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/Slots.h"

namespace fx {
class FxAmp;
namespace lane {

// One lane's effects. The units (state and line) are shared: LaneFxPool. Audio interrupt only, but for the pool's init.
struct Unit {
    void* line = nullptr;
    FxAmp* amp = nullptr;            // lent, while its effect uses one
    alignas(8) unsigned char state[cap::kFxStateBytes];
    const EffectDesc* d = nullptr;   // nullptr: free
    uint32_t dirty = 0, clean = 0;   // bytes of the line, from its start, that may hold something, and how many of those are zeros again
    bool ready = false;              // it has started: an effect that is handed a used line waits until LaneFxPool::step() has cleared as much as it uses
};

class LaneFxPool {
   public:
    // `lines`: room for n of them, cap::kFxLineBytes each, handed in at start-up as the kit and phrase banks are. None: every lane plays dry.
    void init(float sampleRate, uint32_t* lines, int n);
    Unit* take(const EffectDesc* d);
    void give(Unit* u);
    // Amps to lend, `n` of them, and who has each: kFreeAmp, kLentAmp, or a number of the owner's own, which is left alone.
    void setAmps(FxAmp* amps, int8_t* holder, int n) { amps_ = amps; holder_ = holder; nAmps_ = n; }
    static constexpr int8_t kFreeAmp = -1, kLentAmp = -2;
    void step();   // once a block, before the lanes: clears a little of a line that has been used
    void wipe();   // clears every line that no effect runs on, at once. Main loop, with the effects held: megabytes a second, not a block's work
    bool clearing() const { return clearing_; }   // a line still holds something old: step() has work, though no lane may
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
    // Control rate, only when something of it moved. `want` is read here and kept as a copy.
    void set(const Settings& want, const Song& song);
    // What a mover adds to a record's WET (k 0) or to its effect's point k - 1, -1..1 of the point's reach; laid on after the knob and the locks,
    // once a block. It stays until the next move().
    void move(int record, int k, float offset);
    // The governor's last resort: records whose effect is faded out, stopped and cleared, so nothing old comes back with it (bit i: record i)
    // `lite`: records that sound in their cheaper way (EffectDesc::lite)
    void shed(uint8_t mask, uint8_t lite) { shed_ = mask; if (lite != lite_) { lite_ = lite; for (Slot& s : slot_) s.stale = true; } }

    uint8_t resting() const { return shed_; }   // main loop: the records it holds off, a block stale at worst

    bool idle() const;      // nothing here changes the lane's sound, adds to it or waits to: process() need not be called. Else once a block, played or not
    bool ringing() const;   // an effect is awake: a tail may still sound
    // n samples (a multiple of 4, up to 64) of the lane in place. `sounding`: the buffers hold something (else they are zeros); `before`: so did the block before.
    void process(float* l, float* r, int n, bool sounding, bool before);
    void clear();           // every tail gone at once: the lane is silent
    float level(int record, int k) const;   // as sweep(): EffectDesc::level, 0 if nothing runs or it has no parts
    float sweep(int record) const;   // main loop: EffectDesc::sweep of what runs in it, a block stale at worst; the middle, if nothing does
    float cost() const;     // voice units of what runs now: the meter's. It falls when an effect sleeps
    float fullCost() const; // ... of every effect the lane holds, asleep or not: what the choosing face and the governor's budget count
    float asleepCost() const;   // what is asleep and will run again at the next sound

   private:
    struct Gains { float dry, wet; };
    static Gains gains(Mix m, float w);
    struct Slot {
        Unit* u = nullptr;
        Ramp wet;                   // 0: the lane's sound untouched, and nothing runs
        Gains gains = {1.0f, 0.0f}; // what WET comes to at `gainsAt`, in the way of `gainsFor`: worked out again only when it moves
        float gainsAt = 0.0f;
        Mix gainsFor = Mix::Blend;
        float loud = 0.0f, held = 1.0f;   // the effect's peak, falling slowly, and what that takes off it
        int32_t quiet = 0;          // samples of silence in and out
        bool asleep = true, stale = true;   // stale: values to hand over
        bool heard = false;         // what it was handed the block before held something
        int32_t fadeIn = 0;         // samples left of what it hears coming up
        float offset[1 + cap::kFxPoints] = {};
    };
    float wetTarget(int record) const;
    void handOver(int record);
    void settle();
    void rest(Slot& s) { s.u->ready = false; s.asleep = true; s.wet.snap(0.0f); }   // keeps its unit; the pool clears the line, and it starts again when WET opens
    LaneFxPool* pool_ = nullptr;
    Settings want_ = {};
    const EffectDesc* d_[cap::kLaneFx] = {};   // want_'s effects, looked up once
    uint8_t order_[cap::kLaneFx] = {0, 1, 2};  // count-ok: the order that plays: want_'s, once every effect has faded out for it
    Slot slot_[cap::kLaneFx];
    Song song_;
    uint8_t shed_ = 0, lite_ = 0;
    bool still_ = true;   // every effect slept at the end of the last process(): what a slot was handed is the lane's own sound
};

}  // namespace lane
}  // namespace fx

#endif
