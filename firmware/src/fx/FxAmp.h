#ifndef __FX_AMP_H
#define __FX_AMP_H

#include <nemesis/dsp/GampEffect.h>

#include "fx/AmpLite.h"
#include "fx/FxUtil.h"

// Upstream's GampEffect as a MONO insert: channels summed in, the result on both. No oversampling: 2x costs twice this for 3-8 dB less aliasing.
// A model change fades through the dry signal, as the class steps 7x on a switch. The governor steps it to LITE first. It rests after kRestMs of
// silence: an amp costs as much as two voices, heard or not.
namespace fx {

struct AmpSettings {
    int model = 0;          // 0 off, 1 clean, 2 crunch, 3 lead, 4 bass
    float drive = 0.0f;     // 0..1
    float bassDb = 0, midDb = 0, trebleDb = 0;
    float presence = 0.4f;  // 0..1
    int cab = 2;            // 0 off, 1 1x12, 2 2x12, 3 4x12
    float levelDb = 0;
    bool lite = false;      // the governor's LITE voicing (AmpLite.h), not the project's
    bool operator==(const AmpSettings& o) const {
        return model == o.model && lite == o.lite && drive == o.drive && bassDb == o.bassDb && midDb == o.midDb && trebleDb == o.trebleDb && presence == o.presence &&
               cab == o.cab && levelDb == o.levelDb;
    }
};

class FxAmp {
   public:
    void prepare(float sampleRate);
    void set(const AmpSettings& s);
    bool running() const;
    bool resting() const { return quiet_ >= rest_; }
    void process(float* l, float* r, int n);   // in place
    // In place allowed. True: all in, and both sides stand in ol alone. in: the input's energy
    bool process(const float* l, const float* r, float* ol, float* or_, int n, float& in);
    void reset();
    void begin(const AmpSettings& s);   // all in from the first sample, every knob landed: for a caller that does its own fade

   private:
    void apply();
    nemesis::dsp::GampEffect amp_;
    AmpLite lite_;
    AmpSettings want_, have_;
    Smooth fade_;
    bool primed_ = false;
    int settle_ = 0;             // samples till a new model may fade in
    int quiet_ = 0, rest_ = 1;   // samples of silence; how many it takes to rest
};

}  // namespace fx

#endif
