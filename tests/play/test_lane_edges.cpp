// Each lane effect with a knob set to its neighbour and back a block or two later, as a mover does at the edge of a
// step: not loud, not out of bounds
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <random>
#include <vector>

#include "fx/lane/LaneFx.h"

using namespace fx::lane;

static constexpr int kBlock = 32, kRate = 44100, kMixes = 16, kKeys = 12;
static const EffectDesc* fx_;
static int key_, turned_;
static int16_t v_[64];

static void where() {
    fprintf(stderr, "%s in key %d, knob %d taken to its neighbour and back, at", fx_->name, key_, turned_);
    for (int i = 0; i < fx_->nParams; ++i) fprintf(stderr, " %d", v_[i]);
    fprintf(stderr, "\n");
}
extern "C" void __asan_on_error() { where(); }

int main() {
    std::mt19937 rng(1);
    long turns = 0;
    for (int e = 0; e < count(); ++e) {
        fx_ = at(e);
        if (fx_->usesAmp) continue;   // AMP's sound is the section's own, and tests/fx plays it
        std::vector<uint8_t> state(fx_->stateBytes), line(fx_->lineBytes);
        for (key_ = 0; key_ < kKeys; ++key_)
            for (int mix = 0; mix < kMixes; ++mix) {
                Song song{};
                song.bpm = 120;
                song.scale = 1;
                song.key = (uint8_t)key_;
                for (int i = 0; i < fx_->nParams; ++i) v_[i] = rng() % 4 ? fx_->params[i].hi : fx_->params[i].lo;
                float l[kBlock], r[kBlock];
                const auto play = [&](int blocks) {
                    for (int b = 0; b < blocks; ++b) {
                        for (float& x : l) x = b ? 0.0f : (float)(rng() % 2001) / 1000.0f - 1.0f;
                        for (int i = 0; i < kBlock; ++i) r[i] = l[i];
                        const float peak = fx_->process(state.data(), line.data(), l, r, l, r, kBlock);
                        if (!(peak < 100.0f)) {
                            printf("lane_edges: FAIL: loud as %f: ", peak);
                            fflush(stdout);
                            where();
                            exit(1);
                        }
                    }
                };
                for (turned_ = 0; turned_ < fx_->nParams; ++turned_)
                    for (int gap = 1; gap <= 2; ++gap) {
                        const int16_t was = v_[turned_];
                        std::fill(state.begin(), state.end(),
                                  (uint8_t)0);   // as a slot starts one: at rest when the knob goes
                        std::fill(line.begin(), line.end(), (uint8_t)0);
                        fx_->start(state.data(), line.data(), kRate);
                        fx_->set(state.data(), v_, song);
                        play(3);
                        v_[turned_] = (int16_t)(was == fx_->params[turned_].hi ? was - 1 : was + 1);
                        fx_->set(state.data(), v_, song);
                        play(gap);
                        v_[turned_] = was;
                        fx_->set(state.data(), v_, song);
                        play(6);
                        ++turns;
                    }
            }
    }
    printf("lane_edges: %ld turns taken back, all fine\n", turns);
    return 0;
}
