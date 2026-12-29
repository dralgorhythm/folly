#pragma once
#include <stdint.h>

namespace audio {
class Strip;
}

namespace gfx {

// The one steady note at the strip's end, for the baker's scale: 440 Hz is A, from B0 to C6. Main loop only, and not
// under a hold: the strip may move while it is read.
class Tuner {
   public:
    // Once a picture; null: nobody listens. Reads what came in last at most once in kEachMs, in gColumns
    void look(const audio::Strip* strip, uint32_t ms);
    bool steady() const { return shows_; }
    int note() const { return note_; }   // MIDI's
    int cents() const { return cents_; }   // -50 to 50: under it, over it
    bool inTune() const { return cents_ >= -kInTune && cents_ <= kInTune; }
    float needle() const { return needle_; }   // on its way to cents(), or to kRests

    static constexpr int kInTune = 2, kRests = -62;

   private:
    static constexpr uint32_t kEachMs = 30, kLetsGoMs = 350;
    void listen(const audio::Strip* strip, uint32_t ms);
    float at_ = 0.0f, needle_ = kRests;   // at_: semitones, MIDI's
    uint32_t was_ = 0, listened_ = 0, heardAt_ = 0;
    uint8_t agreed_ = 0;   // readings in a row
    int8_t cents_ = 0;
    uint8_t note_ = 0;
    bool shows_ = false;
};

}   // namespace gfx
