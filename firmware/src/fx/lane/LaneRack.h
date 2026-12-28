#pragma once
#include "core/capacity/Voices.h"
#include "fx/lane/LaneChain.h"
#include "fx/lane/LaneStrip.h"

// Every lane's three slots and the pool of units they share. A lane with empty slots costs one bit in a mask.
namespace fx {
namespace lane {

// A lane's PAN over one block, a straight line from l, r to toL, toR
struct Pan {
    float l, r, toL, toR;
};

class LaneRack {
   public:
    // On the board the first one made sits in DTCM (memory/FirstFast.h): in SDRAM the effects' state would be a third
    // of what they wait for.
    static void* operator new(size_t bytes);
    static void operator delete(void* p);
    void init(float sampleRate, uint32_t* lines, int n);   // LaneFxPool::init's memory; boot only
    void setAmps(FxAmp* amps, int8_t* holder, int n) { pool_.setAmps(amps, holder, n); }   // before init
    void set(int lane, const Settings& s);   // control rate; the same settings again cost a compare
    void setSong(const Song& song);   // for DELAY's note lengths and what an effect tunes itself to
    const Song& song() const { return song_; }
    void move(int lane, int record, int k, float offset) {
        chain_[lane].move(record, k, offset);
        look(lane);
    }
    void shed(int lane, uint8_t records, uint8_t lite) {
        chain_[lane].shed(records, lite);
        look(lane);
    }
    const Settings& settings(int lane) const { return set_[lane]; }
    float level(int lane, int record, int k) const { return chain_[lane].level(record, k); }
    uint8_t resting(int lane) const { return chain_[lane].resting(); }
    float sweep(int lane, int record) const { return chain_[lane].sweep(record); }

    bool active() const { return busy_ != 0 || pool_.clearing(); }
    uint32_t busy() const { return busy_; }
    bool busy(int lane) const { return (busy_ >> lane) & 1u; }   // has to run, whether or not the lane plays
    bool ringing() const;   // a tail may still sound
    bool ringing(int lane) const { return chain_[lane].ringing(); }
    // at every block's end, whether the section ran or not: the lanes that had sound of their own
    void hear(uint32_t sounding) { before_ = sounding; }
    // The start of this call of the section, and how many samples it has
    void setPlace(float beat, bool playing, int frames) {
        place_.beat = beat;
        place_.playing = playing;
        place_.now = clock_;
        clock_ += (uint32_t)frames;
    }
    void struck(uint32_t lanes) { struck_ = lanes; }
    uint32_t struck() const { return struck_; }
    // One more of the last chord (`with`), or the first of the next. midi 0: no pitch
    void sound(int lane, int midi, bool with);
    void forget(int lane) {
        for (uint8_t& n : notes_[lane]) n = 0;
    }
    const uint8_t* notes(int lane) const { return notes_[lane]; }
    bool timed() const { return timed_; }
    // `in`: samples of this call already played
    void at(int in) {
        hits_ = in ? 0 : struck_;
        pool_.place = place_;
        pool_.place.now += (uint32_t)in;
        pool_.place.beat += (float)in * song_.bpm / (60.0f * pool_.sampleRate());
        if (pool_.place.beat >= kPlaceBeats) pool_.place.beat -= kPlaceBeats;
    }
    void step() { pool_.step(); }   // once a block that runs, before the lanes
    void process(int lane, float* l, float* r, int n, bool sounding);
    void clear();   // main loop, with the effects held
    // what the lanes' next hits wake
    float asleepCost() const {
        float c = 0.0f;
        for (uint32_t m = busy_; m; m &= m - 1) c += chain_[__builtin_ctz(m)].asleepCost();
        return c;
    }
    float cost(int lane) const { return chain_[lane].cost(); }
    float fullCost(int lane) const { return chain_[lane].fullCost(); }

    LaneStrip strip[cap::kLanes];   // here for this fast memory; the section runs them
    Pan pan[cap::kLanes];
    uint32_t panned = 0;   // the lanes whose `pan` applies in this block

   private:
    void look(int lane) {
        const uint32_t bit = 1u << lane;
        busy_ = chain_[lane].idle() ? busy_ & ~bit : busy_ | bit;
    }
    LaneFxPool pool_;
    LaneChain chain_[cap::kLanes];
    Settings set_[cap::kLanes] = {};
    Song song_;
    Place place_;
    bool timed_ = false;
    uint8_t notes_[cap::kLanes][Place::kNotes] = {};
    uint32_t busy_ = 0, before_ = 0, struck_ = 0, hits_ = 0, clock_ = 0;
};

}   // namespace lane
}   // namespace fx
