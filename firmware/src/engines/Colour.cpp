// COLOUR, the shared per-lane stage (engines/Colour.h).
#include "engines/Colour.h"

#include <math.h>
#include <string.h>

namespace engines {
namespace colour {

using lean::kCtl;

const ParamDef kParamDefs[kParams] = {
    {"FILTER", -1000, 1000, 0}, {"RESO", 0, 1000, 0}, {"ENV", -1000, 1000, 0}, {"DRIVE", 0, 1000, 0},
    {"LEVEL", -600, 60, 0}, {"PAN", -1000, 1000, 0}, {"REVERB", 0, 1000, 0}, {"DELAY", 0, 1000, 0},
    {"ENV DECAY", 10, 2000, 200},
};
const PageDef kPage = {"COLOUR", {FILTER, RESO, ENV, DRIVE, LEVEL, PAN, REVERB, DELAY}};

namespace {
constexpr int16_t kDeadZone = 10;   // FILTER within +-10 of the centre is off: an endless encoder needs somewhere to rest
inline float flush(float x) { return fabsf(x) < 1e-20f ? 0.0f : x; }
}  // namespace

void compile(const int16_t* v, float sr, Patch& p) {
    memset(&p, 0, sizeof p);
    const int f = v[FILTER];
    p.filterOn = f < -kDeadZone || f > kDeadZone;
    p.mode = f < 0 ? 0 : 2;
    p.cutoffHz = f < 0 ? 20000.0f * powf(2.0f, 10.0f * (float)f * 0.001f) : 20.0f * powf(2.0f, 10.0f * (float)f * 0.001f);
    p.q = 0.7071f * powf(2.0f, 4.0f * (float)v[RESO] * 0.001f);
    p.envOct = p.filterOn ? 5.0f * (float)v[ENV] * 0.001f : 0.0f;
    p.envK = expf(-6.9f * (float)kCtl / ((float)v[ENV_DECAY] * 0.001f * sr));   // per control block, -60 dB over ENV DECAY
    const float d = (float)v[DRIVE] * 0.001f;
    p.driveOn = d > 0.0f;
    p.driveG = 1.0f + 9.0f * d;
    p.driveMix = d * 4.0f > 1.0f ? 1.0f : d * 4.0f;   // fades the clipper in over the first quarter of the knob: no jump off zero
    p.dsp = p.filterOn || p.driveOn;
    const float g = v[LEVEL] <= -600 ? 0.0f : powf(10.0f, (float)v[LEVEL] * 0.005f);
    const float pan = (float)v[PAN] * 0.001f;
    p.gainL = g * (pan > 0.0f ? 1.0f - pan : 1.0f);
    p.gainR = g * (pan < 0.0f ? 1.0f + pan : 1.0f);
    p.sendReverb = (float)v[REVERB] * 0.001f;
    p.sendDelay = (float)v[DELAY] * 0.001f;
}

float cost(const Patch& p) { return (p.filterOn ? 0.35f : 0.0f) + (p.driveOn ? 0.15f : 0.0f); }

void shed(Patch& p, uint16_t mask) {
    if (!(mask & 1u)) return;
    p.filterOn = p.driveOn = p.dsp = 0;
}

void reset(State& s) { s = State{}; }

void hit(State& s, const Patch& p, float vel) {
    if (p.envOct == 0.0f) return;
    s.env = vel;
    s.ctl = 0;   // new coefficients on the next sample
}

namespace {
inline float drive(float x, const Patch& p) {
    return x + p.driveMix * (1.5f * lean::softClip(p.driveG * x) - x);   // 1.5 softClip(g x): full scale stays full scale, quiet parts come up
}
}  // namespace

void process(State& s, const Patch& p, float sr, const float* inL, const float* inR, float* outL, float* outR, int n) {
    if (!p.dsp) {   // neutral but for gain and pan
        if (inR) for (int i = 0; i < n; ++i) { outL[i] += inL[i] * p.gainL; outR[i] += inR[i] * p.gainR; }
        else for (int i = 0; i < n; ++i) { const float x = inL[i]; outL[i] += x * p.gainL; outR[i] += x * p.gainR; }
        return;
    }
    int i = 0;
    while (i < n) {
        if (s.ctl <= 0) {
            if (p.filterOn) {
                const float hz = p.envOct != 0.0f ? p.cutoffHz * lean::fastExp2(p.envOct * s.env) : p.cutoffHz;
                s.c = lean::svfCoef(hz, p.q, sr);
                s.env *= p.envK;
                if (s.env < 1e-4f) s.env = 0.0f;
            }
            s.fl.ic1 = flush(s.fl.ic1); s.fl.ic2 = flush(s.fl.ic2);
            s.fr.ic1 = flush(s.fr.ic1); s.fr.ic2 = flush(s.fr.ic2);
            s.ctl = kCtl;
        }
        const int m = n - i < s.ctl ? n - i : s.ctl;
        for (int j = i; j < i + m; ++j) {
            float x = inL[j];
            if (p.filterOn) x = s.fl.tick(x, s.c, p.mode);
            if (p.driveOn) x = drive(x, p);
            if (inR) {
                float y = inR[j];
                if (p.filterOn) y = s.fr.tick(y, s.c, p.mode);
                if (p.driveOn) y = drive(y, p);
                outL[j] += x * p.gainL; outR[j] += y * p.gainR;
            } else {
                outL[j] += x * p.gainL; outR[j] += x * p.gainR;
            }
        }
        s.ctl -= m;
        i += m;
    }
}

}  // namespace colour
}  // namespace engines
