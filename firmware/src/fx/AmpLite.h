#ifndef __FX_AMP_LITE_H
#define __FX_AMP_LITE_H

#include <math.h>

#include <nemesis/dsp/GampEffect.h>
#include <nemesis/dsp/Svf.h>

#include "fx/FxUtil.h"

// The amp's LITE voicing (perf audit W17): what the governor steps an insert down to before it takes the amp away. The same model, knobs and
// cabinet, read from GampEffect's own rows, through a short chain: one gain stage (coupling high-pass, the drive, an asymmetric soft clip with
// its rest offset taken out, the plate's low-pass), the tone stack as one SVF (bass, mid and treble on its low, band and high taps), a DC
// blocker, then a four-section cabinet (low resonance, presence, and the 24 dB/oct top). No power amp, sag, transformer, crossover or mic: those
// are most of the full model's cost and the smallest part of its sound at a glance. kTrim (measured on the host, tests/fx/fx_amp_lite.cpp) holds
// each model's loudness to the full one's, so the step down is a change of texture, not of level.
namespace fx {

class AmpLite {
   public:
    using Gamp = nemesis::dsp::GampEffect;

    void prepare(float sr) {
        sr_ = sr;
        tone_.prepare(sr);
        lf_.prepare(sr);
        pres_.prepare(sr);
        lp1_.prepare(sr);
        lp2_.prepare(sr);
        reset();
    }
    void reset() {
        tone_.reset(); lf_.reset(); pres_.reset(); lp1_.reset(); lp2_.reset();
        hp_ = hpX_ = plate_ = dc_ = dcX_ = 0.0f;
    }
    // model: 1 clean .. 4 bass (FxAmp's numbering); drive 0..1; the tone knobs in dB about noon; cab: GampEffect::Cabinet. Control rate.
    void set(int model, float drive, float bassDb, float midDb, float trebleDb, int cab, float levelDb) {
        static const Gamp::Model kModel[5] = {Gamp::Model::Clean, Gamp::Model::Clean, Gamp::Model::Crunch, Gamp::Model::Lead, Gamp::Model::Bass};
        const int m = model < 1 ? 1 : model > 4 ? 4 : model;
        const Gamp::Voicing& v = Gamp::voicingFor(kModel[m]);
        const Gamp::Tone& t = Gamp::toneFor(kModel[m]);
        pre_ = dbToLin(drive * 36.0f + (float)v.gainOffsetDb);
        bias_ = (float)v.bias;
        biasOut_ = clip(bias_);
        hpK_ = onePole((float)v.interHpHz);
        plateK_ = onePole((float)v.stageLpHz);
        dcK_ = onePole(kDcHz);
        // the stack: one SVF at the model's mid, its three taps weighted by the knobs (the mid tap also carries the model's noon tilt)
        tone_.setCutoff((float)t.midHz, (float)t.midQ);
        const float k = (float)t.midQ;
        gBass_ = dbToLin(bassDb * (float)t.rangeDb / 12.0f) - 1.0f;
        gMid_ = (dbToLin(midDb * (float)t.rangeDb / 12.0f + (float)t.midOffsetDb) - 1.0f) / k;   // bp peaks at q: 1/q scales it to the bell
        gTreble_ = dbToLin(trebleDb * (float)t.rangeDb / 12.0f) - 1.0f;
        cabOn_ = cab != (int)Gamp::Cabinet::Direct;
        if (cabOn_) {
            const Gamp::Cab& c = Gamp::cabFor((Gamp::Cabinet)cab);
            lf_.setCutoff((float)c.lfHz, (float)c.lfQ);
            pres_.setCutoff((float)c.presHz, (float)c.presQ);
            lp1_.setCutoff((float)c.lpHz, 0.5412f);   // two Butterworth sections: the 24 dB/oct top
            lp2_.setCutoff((float)c.lpHz, 1.3066f);
            gLf_ = (dbToLin((float)c.lfDb) - 1.0f) / (float)c.lfQ;
            gPres_ = (dbToLin((float)c.presDb) - 1.0f) / (float)c.presQ;
        }
        const float d = drive < 0.0f ? 0.0f : drive > 1.0f ? 1.0f : drive;   // the trim at drive 0, 0.5 and 1, a parabola between
        const float* T = kTrim[m];
        out_ = dbToLin(levelDb + T[0] * (1.0f - d) * (1.0f - 2.0f * d) + T[1] * 4.0f * d * (1.0f - d) + T[2] * d * (2.0f * d - 1.0f));
    }
    // mono, in place
    void process(float* x, int n) {
        float hp = hp_, hpX = hpX_, plate = plate_, dc = dc_, dcX = dcX_;
        const float hpK = hpK_, plateK = plateK_, dcK = dcK_, pre = pre_, bias = bias_, biasOut = biasOut_, out = out_;
        for (int i = 0; i < n; ++i) {
            const float in = x[i] * pre;
            hp = (1.0f - hpK) * (hp + in - hpX);            // the coupling cap: a one-pole high-pass
            hpX = in;
            const float y = clip(hp + bias) - biasOut;     // the stage, silent at rest
            plate += plateK * (y - plate);                 // the plate's Miller low-pass
            const nemesis::dsp::TptSvf::Outputs s = tone_.processSample(plate);
            const float t = plate + gBass_ * s.lp + gMid_ * s.bp + gTreble_ * s.hp;
            dc = (1.0f - dcK) * (dc + t - dcX);            // the asymmetric clip's program DC
            dcX = t;
            float w = dc;
            if (cabOn_) {
                w += gLf_ * lf_.processSample(w).bp + gPres_ * pres_.processSample(w).bp;
                w = lp2_.processSample(lp1_.processSample(w).lp).lp;
            }
            x[i] = w * out;
        }
        hp_ = hp; hpX_ = hpX; plate_ = plate; dc_ = dc; dcX_ = dcX;
    }

   private:
    // A soft clip with no libm: x(27 + x^2) / (27 + 9x^2), tanh's Pade fit, flat at +-1 past |x| = 3
    static float clip(float x) {
        if (x > 3.0f) return 1.0f;
        if (x < -3.0f) return -1.0f;
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }
    float onePole(float hz) const { return 1.0f - expf(-6.2831853f * hz / sr_); }

    static constexpr float kDcHz = 10.0f;
    // per model (0 unused, clean, crunch, lead, bass): the output trim in dB against the full model at drive 0, 0.5 and 1 (its power amp
    // and sag hold the level as the drive climbs; one stage does not)
    static constexpr float kTrim[5][3] = {{0.0f, 0.0f, 0.0f}, {-1.62f, -2.19f, -4.77f}, {3.34f, -3.88f, -9.82f}, {6.57f, -3.33f, -9.59f}, {6.52f, -5.04f, -8.88f}};

    float sr_ = 48000.0f;
    nemesis::dsp::TptSvf tone_, lf_, pres_, lp1_, lp2_;
    float pre_ = 1.0f, bias_ = 0.0f, biasOut_ = 0.0f, hpK_ = 0.0f, plateK_ = 1.0f, dcK_ = 0.0f, out_ = 1.0f;
    float gBass_ = 0.0f, gMid_ = 0.0f, gTreble_ = 0.0f, gLf_ = 0.0f, gPres_ = 0.0f;
    bool cabOn_ = true;
    float hp_ = 0.0f, hpX_ = 0.0f, plate_ = 0.0f, dc_ = 0.0f, dcX_ = 0.0f;
};

}  // namespace fx

#endif
