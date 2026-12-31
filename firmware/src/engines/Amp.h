// The envelope over a struck engine's whole sound: DRUM, METAL, MODAL and STRING, whose body falls by itself. Its four
// knobs stand in a row in the engine's Param, in this order, and at their defaults the engine never calls run(), so
// the sound is what it was without them.
#pragma once
#include <stdint.h>

#include "core/ParamDef.h"
#include "engines/EngineDsp.h"

namespace engines {
namespace amp {

enum Knob : uint8_t { kAttack, kDecay, kSustain, kRelease, kKnobs };
constexpr int16_t kRings = 8001;   // RELEASE's top: the note's end changes nothing. Songs store it: it never moves
// `decay`: the unique name where the engine's own is DECAY
constexpr core::ParamDef attackDef() { return {"ATTACK", 0, 1500, 0, core::Display::Ms, 0, nullptr}; }
constexpr core::ParamDef decayDef(const char* decay) { return {decay, 5, 8000, 400, core::Display::Ms, 0, nullptr}; }
constexpr core::ParamDef sustainDef() {
    return {"SUSTAIN", 0, 1000, 1000, core::Display::Permille, core::kLowFine, nullptr};
}
constexpr core::ParamDef releaseDef() { return {"RELEASE", 5, kRings, kRings, core::Display::MsRings, 0, nullptr}; }

struct Patch {
    float attackN, decayX, sus, relX;   // per sample; an X is the exponent, under 0
    float ends;   // seconds after which it is over whatever the body does; 0: the body decides
    uint8_t on, rings, rises;
};
enum Stage : uint8_t { kFalling, kRising, kReleased };
// All-zero bytes are idle.
struct State {
    float env;
    // under a new hit: how loud the envelope left the body that still rings, for its owner to bring down, who then sets
    // it to 1
    float was;
    float last, off, offStep;   // a hit that starts from 0 fades the last sample out
    int16_t offN;
    uint8_t stage, let, oneShot;
};

// v: the four values.
void compile(const int16_t* v, float sampleRate, Patch& P);
// `sounding`: the voice's old note goes on under the new one. false too where the engine fades that note out itself.
void start(State& s, const Patch& P, bool sounding, uint16_t gate);
inline void release(State& s) { s.let = 1; }
// Whether a voice needs run(): also at rest while a note's envelope is on its way back up, or it would jump there.
inline bool runs(const State& s, const Patch& P) { return P.on || s.env < 1.0f; }
// Times m samples of y, 16 at most; call it only while runs(). False: the envelope is over, and with it the voice.
bool run(State& s, const Patch& P, float* y, int m);
// For a voice whose old note goes on under a new one: run() where it is wanted, and at rest too the last sample, which
// the next hit's ATTACK fades out. True: over.
inline bool over(State& s, const Patch& P, float* y, int m) {
    s.last = y[m - 1];
    return runs(s, P) && !run(s, P, y, m);
}
// EngineDesc::tail and cost, with the body's own.
inline float tail(const Patch& P, float body) { return P.on && P.ends > 0.0f && P.ends < body ? P.ends : body; }
inline float cost(const Patch& P) { return P.on ? 0.05f : 0.0f; }

// EngineDesc::needs, `knob` counted from ATTACK.
inline const char* needs(const int16_t* v, int knob) {
    return knob == kDecay ? dsp::decayNeeds(v[kSustain]) : knob == kRelease ? dsp::releaseNeeds(v[kSustain]) : nullptr;
}

}   // namespace amp
}   // namespace engines
