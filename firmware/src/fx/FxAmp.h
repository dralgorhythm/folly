#ifndef __FX_AMP_H
#define __FX_AMP_H

#include <nemesis/dsp/GampEffect.h>

#include "fx/AmpLite.h"
#include "fx/FxUtil.h"

// Upstream's GampEffect as a MONO insert: channels summed in, the result on both. No oversampling: 2x costs twice this
// for 3-8 dB less aliasing. A model change fades through the dry signal, as the class steps on a switch. Rests after
// kRestMs of silence.
namespace fx {

struct AmpSettings {
    int model = 0;   // 0 off, 1 clean, 2 crunch, 3 lead, 4 bass
    float drive = 0.0f;   // 0..1
    float bassDb = 0, midDb = 0, trebleDb = 0;
    float presence = 0.4f;   // 0..1
    int cab = 2;   // 0 off, 1 1x12, 2 2x12, 3 4x12
    float levelDb = 0;
    bool lite = false;   // set by the governor (AmpLite.h), not the project
    bool operator==(const AmpSettings& o) const {
        return model == o.model && lite == o.lite && drive == o.drive && bassDb == o.bassDb && midDb == o.midDb &&
            trebleDb == o.trebleDb && presence == o.presence && cab == o.cab && levelDb == o.levelDb;
    }
};

class FxAmp {
   public:
    // What a lane's AMP has learned of its level (fx/lane/Amp.cpp). Here because its own state is cleared whenever it
    // goes out, and it must come back as loud as it was: only reset() forgets it
    struct Ear {
        float trim = 1.0f, inE = 0.0f, outE = 0.0f;
        bool back = false;   // the energies are the song's again, and the trim goes to them within a block
    } ear;
    // PLAY and STOP. The last hits dying away would teach it another level than the song's
    void run(bool on);
    void prepare(float sampleRate);
    void set(const AmpSettings& s);
    bool running() const;
    bool resting() const { return quiet_ >= rest_; }
    void process(float* l, float* r, int n);
    // In place allowed. True: all in, and both sides stand in ol alone. in: the input's energy
    bool process(const float* l, const float* r, float* ol, float* or_, int n, float& in);
    void reset();
    void quiet();   // reset(), but it knows its level
    // all in from the first sample: for a caller that does its own fade
    void begin(const AmpSettings& s);

   private:
    void apply();
    Ear song_;   // as it was at STOP
    nemesis::dsp::GampEffect amp_;
    AmpLite lite_;
    AmpSettings want_, have_;
    Smooth fade_;
    bool primed_ = false;
    int settle_ = 0;   // samples till a new model may fade in
    int quiet_ = 0, rest_ = 1;   // samples of silence, and how many it takes to rest
};

}   // namespace fx

#endif
