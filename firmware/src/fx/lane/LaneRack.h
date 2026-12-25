#pragma once
#include "core/capacity/Voices.h"
#include "fx/lane/LaneFx.h"
#include "fx/lane/LaneStrip.h"

// Every lane's three slots, and the pool of units they share: the effects section holds one (fx/FxSection.h) and runs a lane's chain where its
// amp stands, before the fader, PUMP and the sends. A lane with nothing in its slots costs one bit in a mask.
namespace fx {
namespace lane {

// A lane's PAN over one block, a straight line from l, r to toL, toR
struct Pan { float l, r, toL, toR; };

class LaneRack {
   public:
    // On the board the first one made (the instrument's) sits in DTCM (memory/FirstFast.h): what an effect remembers between blocks is a
    // third of what a lane's effects would wait for in SDRAM. Their lines are there, and stay.
    static void* operator new(size_t bytes);
    static void operator delete(void* p);
    void init(float sampleRate, uint32_t* lines, int n);   // LaneFxPool::init's memory; boot only
    void setAmps(FxAmp* amps, int8_t* holder, int n) { pool_.setAmps(amps, holder, n); }   // LaneFxPool's; before init
    void set(int lane, const Settings& s);   // control rate; the same settings again cost a compare
    void setSong(const Song& song);          // DELAY's note lengths, and what an effect tunes itself to
    const Song& song() const { return song_; }
    void move(int lane, int record, int k, float offset) { chain_[lane].move(record, k, offset); look(lane); }   // LaneChain::move
    void shed(int lane, uint8_t records, uint8_t lite) { chain_[lane].shed(records, lite); look(lane); }   // the governor's: LaneChain::shed
    const Settings& settings(int lane) const { return set_[lane]; }
    float level(int lane, int record, int k) const { return chain_[lane].level(record, k); }   // LaneChain::level
    uint8_t resting(int lane) const { return chain_[lane].resting(); }   // LaneChain::resting
    float sweep(int lane, int record) const { return chain_[lane].sweep(record); }   // LaneChain::sweep

    bool active() const { return busy_ != 0 || pool_.clearing(); }
    uint32_t busy() const { return busy_; }
    bool busy(int lane) const { return (busy_ >> lane) & 1u; }   // has to run, whether or not the lane plays
    bool ringing() const;                    // a tail may still sound
    bool ringing(int lane) const { return chain_[lane].ringing(); }
    void hear(uint32_t sounding) { before_ = sounding; }   // at every block's end, whether the section ran or not: a bit per lane that had sound of its own
    // Where the song is as this call of the section starts, beats since PLAY round in kPlaceBeats, and `in`, how many samples of it are played
    void setPlace(float beat, bool playing, int frames) { place_.beat = beat; place_.playing = playing; place_.now = clock_; clock_ += (uint32_t)frames; }
    void struck(uint32_t lanes) { struck_ = lanes; }   // a bit per lane that struck a note in this call
    uint32_t struck() const { return struck_; }
    // A note of the lane's has started: one more of the chord that came last (`with`), or the first of the next. 0: it has no pitch
    void sound(int lane, int midi, bool with);
    void forget(int lane) { for (uint8_t& n : notes_[kLaneNotes ? lane : 0]) n = 0; }   // what it struck is of another run or sound
    const uint8_t* notes(int lane) const { return notes_[kLaneNotes ? lane : 0]; }
    bool timed() const { return timed_; }   // some lane holds an effect that asks for it
    void at(int in) { hits_ = in ? 0 : struck_; pool_.place = place_; pool_.place.now += (uint32_t)in; pool_.place.beat += (float)in * song_.bpm / (60.0f * pool_.sampleRate()); if (pool_.place.beat >= kPlaceBeats) pool_.place.beat -= kPlaceBeats; }
    void step() { pool_.step(); }            // once a block that runs, before the lanes
    void process(int lane, float* l, float* r, int n, bool sounding);
    void clear();   // main loop, with the effects held
    float asleepCost() const { float c = 0.0f; for (uint32_t m = busy_; m; m &= m - 1) c += chain_[__builtin_ctz(m)].asleepCost(); return c; }   // what the lanes' next hits wake
    float cost(int lane) const { return chain_[lane].cost(); }           // LaneChain's: what runs now
    float fullCost(int lane) const { return chain_[lane].fullCost(); }   // ... and all that the lane holds

    LaneStrip strip[cap::kLanes];   // LOW, MID, HIGH and COMP, after the slots: they stand here for this memory, and the section runs them
    Pan pan[cap::kLanes];
    uint32_t panned = 0;            // a bit per lane whose `pan` is to be laid on its sound in this block, after its effects

   private:
    void look(int lane) { const uint32_t bit = 1u << lane; busy_ = chain_[lane].idle() ? busy_ & ~bit : busy_ | bit; }
    LaneFxPool pool_;
    LaneChain chain_[cap::kLanes];
    Settings set_[cap::kLanes] = {};
    Song song_;
    Place place_;
    bool timed_ = false;
    uint8_t notes_[kLaneNotes ? cap::kLanes : 1][Place::kNotes] = {};
    uint32_t busy_ = 0, before_ = 0, struck_ = 0, hits_ = 0, clock_ = 0;
};

}  // namespace lane
}  // namespace fx
