#pragma once
#include <stdint.h>

#include "gfx/Shelf.h"
#include "gfx/Tuner.h"

namespace audio {
class Strip;
}

namespace gfx {

// The last bar of what Folly hears (audio/Strip.h), kept for a page that shows it: a bar from left to right, how loud
// it was all along, and a thing where each sound began. A new sound takes the place of what a bar left there; the last
// low, middle and high one wait however long nothing comes. Main loop only.
class Bench {
   public:
    static constexpr int kPlaces = 16, kMost = 32, kBands = 3;
    struct Thing {
        float at;   // steps, 0 to kPlaces: where in the bar
        float ago;   // steps since it began
        float passed;   // and how many of those the bar went on
        float loud;   // its peak
        float lasts;   // steps it went on sounding, for a held one
        uint8_t number, band;   // audio::Strip::Mark's
    };

    // With the audio held; look() after it, once a picture. null: nobody listens
    void hear(const audio::Strip* strip);
    // `step`: in the bar, while it plays. Stopped, the bar goes on by itself for as long as something comes in
    void look(const audio::Strip* strip, uint32_t ms, float stepMs, bool playing, float step);

    // A bar of a take in place of what comes in, `step` of it sounding; below 0: it lies there
    void replay(const Icing& bar, uint32_t ms, float step);

    int count() const { return n_; }
    const Thing& operator[](int i) const { return thing_[i]; }   // the newest last
    float step() const { return step_; }
    bool goes() const { return goes_; }
    bool replays() const { return replays_; }
    float level() const { return level_; }   // of the input: up at once, down in a third of a second
    const Icing& icing(int ago) const { return bar_[(now_ + ago) & 1]; }   // this bar as far as step(), the one before
    float sinceLine() const { return lineMs_; }   // ms since the bar began anew, long ago at first
    float sinceHit() const { return hitMs_; }   // ms since a sound began, by its rise
    bool heard() const { return n_ || level_ > 0.0f; }
    bool cancels() const { return cancels_; }   // audio::Strip's
    const Tuner& tuner() const { return tuner_; }
    // The `ago`th last sound of a band (-1: of all), as LIVE counts them; -1: none
    int last(int band, int ago) const;

   private:
    void add(float ago, float loud, int number, int band, float at);
    float pipe(const audio::Strip* strip, uint32_t n, float before, float stepMs);   // its peak
    Thing thing_[kMost] = {};
    struct Fresh {
        uint32_t back;   // samples
        float loud;
        uint8_t number, band;
    } fresh_[kMost] = {};
    int n_ = 0, nFresh_ = 0;
    Icing bar_[2] = {};
    Held held_;
    Tuner tuner_;
    int now_ = 0;
    float step_ = 0.0f, level_ = 0.0f, newestLoud_ = 0.0f, quietMs_ = 1e6f, lineMs_ = 1e6f, hitMs_ = 1e6f;
    uint32_t was_ = 0, seen_ = 0, end_ = 0;
    uint8_t told_ = 0;
    bool replays_ = false, begun_ = false, goes_ = false, rings_ = false, cancels_ = false;
};

// The lane that plays it, for LIVE's page.
struct LiveIn {
    const Bench* bench = nullptr;
    uint32_t nowMs = 0, hitAtMs = 0;
    float stepMs = 125.0f, gateMs = 0.0f;   // of the lane's last hit: how long it is held; 0: not known
    uint16_t steps = 0;   // of this bar, that the lane plays
    int active = -1;   // the knob turned now, or -1
    bool shut = false;   // the lane is muted
    const Shelf* shelf = nullptr;   // REC's
    int place = -1;   // the one of its places that sounds
};

}   // namespace gfx
