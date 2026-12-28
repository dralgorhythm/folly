#ifndef __APP_MODES_MOVERSMODE_H
#define __APP_MODES_MOVERSMODE_H

#include "app/Model.h"
#include "app/modes/ModeController.h"

namespace app {

// MOD: the selected lane's four movers (app/Mover.h). Face ALL has each one's DEPTH over its RATE (following a reading:
// how it follows); ONE opens the one turned last. An unset mover stands ready with a use of its own (readied()) at
// DEPTH 0, so one turn is heard.
class MoversMode final : public ModeController {
   public:
    enum Tag : int16_t { Depth = B::Mode, Rate, To, Source, Skew, Phase, Fade, Start };
    enum Face : uint8_t { ALL, ONE, FACES };
    static constexpr int kDetent = 10;   // 1%, in thousandths

    explicit MoversMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    const void* value(const Bind& b) const override;
    float bar(const Bind& b) const override;
    float live(const Bind& b) const override;

    int face() const { return face_; }
    void setFace(int f);
    // The song's own four, that move the mix (MixTarget)
    bool mix() const { return mix_; }
    int spot() const { return face_ + (mix_ ? FACES : 0); }
    void open(int spot) {
        mix_ = spot >= FACES;
        setFace(spot % FACES);
    }
    int lane() const;
    int picked() const { return pick_; }   // the one turned last
    int reaching() const { return reaching_; }   // the same, if it was its DEPTH; else -1
    Mover mover(int i) const;   // or what stands ready there
    bool reaches(uint8_t target) const { return reaches(target, mix_); }
    bool reaches(uint8_t target, bool ofMix) const;
    // How long the picked one takes to come round; by a hit: a beat, by a bar: a bar
    float cycleMs(int bpm) const;
    float shape(int i) const;   // what mover i gives now on its knob's scale, -1..1
    // MOD held: `target` is moved by `d` clicks of DEPTH more. Takes the mover that reaches it already, else one at
    // rest that stands ready for it, or a SINE of a bar (PITCH: a vibrato), and picks it. -1: all four are busy
    // elsewhere.
    int aim(uint8_t target, int d);
    // TEMP held and an unused mover's DEPTH turned: wake() gives it what stands ready first, so TEMP takes all of it
    // home. sleep(): TEMP is home; a woken one back at 0 is OFF again. keepWoken(): new sounds came, so they are not
    // TEMP's.
    void wake(const Bind& b);
    void sleep();
    void keepWoken() {
        for (uint8_t& w : woken_) w = 0;
    }
    void depthText(const Mover& m, Text& out) const;
    bool glides(const Mover& m) const;   // it moves smoothly, so GLIDE has an effect
    void targetName(uint8_t target, Text& out) const;
    // With where its own knob stands: "FILTER 50%". PITCH has no knob: its name
    void targetRest(uint8_t target, Text& out) const;
    // "SINE", "FIRE TENSION" (the only World: "TENSION"; a slot with none: "WORLD"), "VEL"
    void sourceName(uint8_t source, Text& out) const;

   private:
    Mover* all(int lane) const;
    uint8_t follows(uint8_t target) const;   // engines::ListenMode bits
    bool span(const Bind& b, const Mover& m, int& value, int& lo, int& hi) const;
    Mover readied(int i) const;

    Panel& p_;
    uint8_t face_ = ALL;
    int8_t pick_ = 0, reaching_ = -1;
    bool mix_ = false;
    uint8_t woken_[cap::kLanes + 1] = {};   // a bit a mover, by lane()
};

// kMixLane: the whole mix's. "TO FILTER", "CHORUS WET"
void depthLabel(const Project& pj, int lane, int i, Text& out);

}   // namespace app

#endif
