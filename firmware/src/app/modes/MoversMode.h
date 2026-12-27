#ifndef __APP_MODES_MOVERSMODE_H
#define __APP_MODES_MOVERSMODE_H

#include "app/Model.h"
#include "app/modes/ModeController.h"

namespace app {

// MOD (W100): the selected lane's four movers (app/Mover.h). Face ALL has each one's DEPTH over its RATE, or, when it follows a reading, over how it
// follows; face ONE opens the one turned last: TO, DEPTH, RATE, SOURCE over SKEW, PHASE, FADE, START. A mover nobody has set yet stands ready with
// a use of its own (readied()), its DEPTH at 0, so one turn is a sweep, a vibrato, a World that pans or a hand that opens the reverb.
class MoversMode final : public ModeController {
   public:
    enum Tag : int16_t { Depth = B::Mode, Rate, To, Source, Skew, Phase, Fade, Start };
    enum Face : uint8_t { ALL, ONE, FACES };
    static constexpr int kDetent = 10;   // of a thousand: 1%

    explicit MoversMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController::bindings signature
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    float bar(const Bind& b) const override;
    float live(const Bind& b) const override;

    int face() const { return face_; }
    void setFace(int f);
    bool mix() const { return mix_; }            // nine dots and MOD: the song's own four, that move the mix (MixTarget), on the same two faces
    int spot() const { return face_ + (mix_ ? FACES : 0); }
    void open(int spot) { mix_ = spot >= FACES; setFace(spot % FACES); }
    int lane() const;
    int picked() const { return pick_; }         // the mover turned last: ONE opens it, and it flies the flag
    int reaching() const { return reaching_; }   // ... if it was its DEPTH that turned; -1
    Mover mover(int i) const;                    // the selected lane's, or what stands ready in its place
    bool reaches(uint8_t target) const { return reaches(target, mix_); }   // the lane's sound has it, and it can move
    bool reaches(uint8_t target, bool ofMix) const;   // ... for a mover of the whole mix, or of the lane, whichever the page shows
    float cycleMs(int bpm) const;                // how long the picked one takes to come round; one that goes by a hit a beat, by a bar a bar
    float shape(int i) const;                    // what mover i gives out now on its knob's own scale, -1..1: the source at its DEPTH
    // A knob turned with MOD held: a mover reaches `target` by `d` clicks of its DEPTH. The one that does already, else one at rest, that stands ready for
    // it or takes it on: a SINE of a bar, on PITCH a vibrato. It is the one picked now. -1: all four are at work elsewhere.
    int aim(uint8_t target, int d);
    // TEMP held and the DEPTH of a mover not in use turned: it takes on what stands ready in its place first, so the turn moves its DEPTH alone and TEMP
    // takes all of it home. sleep(): TEMP is home; one it woke that came back to 0 is OFF again. keepWoken(): new sounds came, they are not TEMP's.
    void wake(const Bind& b);
    void sleep();
    void keepWoken() { for (uint8_t& w : woken_) w = 0; }
    void depthText(const Mover& m, Text& out) const;
    bool glides(const Mover& m) const;   // a reading it follows smoothly, so GLIDE has something to do
    void targetName(uint8_t target, Text& out) const;
    void targetRest(uint8_t target, Text& out) const;   // the same with where its own knob was left: "FILTER 50%". PITCH has no knob: its name
    void sourceName(uint8_t source, Text& out) const;   // "SINE", "FIRE TENSION" (the only World: "TENSION"; a slot with none: "WORLD"), "VEL"

   private:
    Mover* all(int lane) const;
    uint8_t follows(uint8_t target) const;   // the FOLLOWs it allows (engines::ListenMode bits)
    bool span(const Bind& b, const Mover& m, int& value, int& lo, int& hi) const;   // a knob's place on its travel
    Mover readied(int i) const;

    Panel& p_;
    uint8_t face_ = ALL;
    int8_t pick_ = 0, reaching_ = -1;
    bool mix_ = false;
    uint8_t woken_[cap::kLanes + 1] = {};   // a bit a mover, by lane()
};

// What the DEPTH of lane `lane`'s mover `i` is called beside the other three (kMixLane: the whole mix's): "TO FILTER", "CHORUS WET"
void depthLabel(const Project& pj, int lane, int i, Text& out);

}  // namespace app

#endif
