#ifndef __FX_AMP_H
#define __FX_AMP_H

#include <nemesis/dsp/GampEffect.h>

#include "fx/AmpLite.h"
#include "fx/FxUtil.h"

// The amp simulator, one per part: upstream's GampEffect (preamp, tone stack, power amp, speaker) as a MONO insert with no oversampling
// (2x would cost twice this, for 3-8 dB less aliasing on notes up to 1 kHz). The two channels are summed in, the result
// goes out on both. A model change or an on/off is a short fade through the dry signal: the class steps 7x on a model switch.
// Under load the governor steps it to LITE first (AmpLite.h: the same model in a short chain), through the same fade.
// It rests when nothing has come in for kRestMs: an amp costs as much as two voices whether or not it hears anything.
namespace fx {

struct AmpSettings {
    int model = 0;          // 0 off, 1 clean, 2 crunch, 3 lead, 4 bass
    float drive = 0.0f;     // 0..1
    float bassDb = 0, midDb = 0, trebleDb = 0;
    float presence = 0.4f;  // 0..1
    int cab = 2;            // 0 off, 1 1x12, 2 2x12, 3 4x12
    float levelDb = 0;
    bool lite = false;      // the governor's LITE voicing of the same model (AmpLite.h): not the project's, the ladder's (FxSection)
    bool operator==(const AmpSettings& o) const {
        return model == o.model && lite == o.lite && drive == o.drive && bassDb == o.bassDb && midDb == o.midDb && trebleDb == o.trebleDb && presence == o.presence &&
               cab == o.cab && levelDb == o.levelDb;
    }
};

class FxAmp {
   public:
    void prepare(float sampleRate);
    void set(const AmpSettings& s);
    static void setLiteProbe(bool on) { liteProbe_ = on; }   // board K6 only: every amp held at LITE (FxSection::setAmpLiteProbe)
    bool running() const;
    bool resting() const { return quiet_ >= rest_; }
    void process(float* l, float* r, int n);   // in place
    // From l, r to ol, or_ (or in place). True: it is all in, both sides are the same and stand in ol alone. in: the energy of what came in
    bool process(const float* l, const float* r, float* ol, float* or_, int n, float& in);
    void reset();
    void begin(const AmpSettings& s);   // afresh, and all in from its first sample with every knob where it stands: for a caller that fades it in itself (a lane's slot, by its WET)

   private:
    void apply();
    nemesis::dsp::GampEffect amp_;
    AmpLite lite_;
    AmpSettings want_, have_;
    Smooth fade_;
    static inline bool liteProbe_ = false;
    bool primed_ = false;
    int settle_ = 0;             // samples till a model just switched to may fade in
    int quiet_ = 0, rest_ = 1;   // samples with nothing coming in; how many it takes to rest (the tail is long gone by then)
};

}  // namespace fx

#endif
