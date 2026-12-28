#include "gfx/Heard.h"

#include <math.h>
#include <string.h>

#include "gfx/WaveScratch.h"

namespace gfx {
namespace {

using spectrum::kPitches;

// In 1/256 of a spectrum's steps, so that a slow fall goes on.
struct Levels {
    uint16_t now[kPitches], rest[kPitches];
};
// gWaves.a, b, c
static_assert(sizeof(Levels) <= 3 * sizeof(Wave) && alignof(Levels) <= 4, "it fits the waves' scratch");
static_assert(sizeof gPictureVoice >= (size_t)Heard::kSpan * Heard::kKept && Heard::kSpan * 2 == kPitches,
              "so does the past");

Levels& levels() { return *reinterpret_cast<Levels*>(&gWaves.a); }
uint8_t* rowAt(uint32_t no) {
    return reinterpret_cast<uint8_t*>(&gPictureVoice) + (size_t)(no % Heard::kKept) * Heard::kSpan;
}

uint32_t gAtMs, gRow;   // when it last heard, and the row of the past being written
uint32_t gLoudMs;   // when it was last loud

float dbOf(float steps) { return steps * 0.5f + spectrum::kFloorDb; }
constexpr float stepsOf(float db) { return (db - spectrum::kFloorDb) * 2.0f; }
// How much of the way it goes in `ms`, when it goes `part` of it in a thirtieth of a second.
float share(float part, float ms) { return 1.0f - powf(1.0f - part, ms * 0.03f); }

}   // namespace

Since since(uint32_t key, uint32_t nowMs, bool arrives) {
    const bool opened = gWaves.key != key;
    gWaves.key = key;
    float dt = opened ? 33.0f : (float)(nowMs - gAtMs < 200u ? nowMs - gAtMs : 200u);
    if (arrives && dt > 33.0f) dt = 33.0f;   // it goes on from the shape it stood in
    gAtMs = nowMs;
    return {opened, dt};
}

Heard::Heard(uint32_t key, uint32_t nowMs, const uint8_t* now, const float* was, bool playing, bool arrives) {
    const Since s = since(key, nowMs, arrives);
    opened_ = s.opened;
    dt_ = s.dtMs;
    Levels& l = levels();
    const uint32_t row = nowMs / kEveryMs;
    if (opened_) {
        for (int i = 0; i < kPitches; ++i) {   // nothing heard yet: a low range, higher at the left as most sounds are
            const float u = (float)i / (float)kPitches,
                        db = was ? was[i / 2]
                                 : -55.0f - 5.0f * u + 2.5f * sinf(9.0f * u) + 1.2f * sinf(23.0f * u + 1.0f);
            l.rest[i] = l.now[i] = (uint16_t)(fmaxf(stepsOf(db), 0.0f) * 256.0f);
        }
        gLoudMs = nowMs;
        memset(&gPictureVoice, 0, sizeof gPictureVoice);
        gRow = row;
    }
    if (now && dt_ > 0.0f) {
        constexpr int kLoud = (int)stepsOf(-48.0f);
        int most = 0;
        for (int i = 0; i < kPitches; ++i) most = now[i] > most ? now[i] : most;
        loud_ = most > kLoud;
        if (loud_) gLoudMs = nowMs;
        constexpr uint32_t kWaitMs = 3000;
        const float sinks = playing && nowMs - gLoudMs > kWaitMs ? 0.024f * dt_ * 256.0f : 0.0f;   // 12 dB a second
        const float up = share(arrives ? 0.35f : 0.75f, dt_), down = share(0.16f, dt_), restUp = share(0.10f, dt_),
                    restDown = share(0.015f, dt_);
        for (int i = 0; i < kPitches; ++i) {
            const float in = 256.0f * (float)now[i], at = (float)l.now[i];
            l.now[i] = (uint16_t)(at + (in - at) * (in > at ? up : down));
            const float rest = (float)l.rest[i];
            // between the hits the rest stays
            if (!loud_) {
                l.rest[i] = (uint16_t)fmaxf(rest - sinks, 0.0f);
                continue;
            }
            const float under = in - 256.0f * 18.0f, low = rest - 256.0f * 80.0f,
                        to = fmaxf(under > low ? under : low, 0.0f);
            l.rest[i] = (uint16_t)(rest + (to - rest) * (to > rest ? restUp : restDown));
        }
    }
    // the past goes on also in silence: what is still on its way arrives
    if (row - gRow > (uint32_t)kKept) gRow = row - kKept;
    do {
        if (gRow != row) ++gRow;
        uint8_t* const to = rowAt(gRow);
        for (int i = 0; i < kSpan; ++i) to[i] = (uint8_t)((l.now[2 * i] + l.now[2 * i + 1]) >> 9);
    } while (gRow != row);
}

float Heard::now(int i) const { return dbOf((float)levels().now[i] * (1.0f / 256.0f)); }
float Heard::rest(int i) const { return dbOf((float)levels().rest[i] * (1.0f / 256.0f)); }

void Heard::past(uint32_t agoMs, float out[kSpan]) const {
    const uint32_t ago = agoMs < kReachMs ? agoMs : kReachMs, at = gAtMs - ago, row = at / kEveryMs;
    const float u = (float)(at % kEveryMs) * (1.0f / (float)kEveryMs);
    const uint8_t *const a = rowAt(row - 1), *const b = rowAt(row);   // a row is whole when the next begins
    for (int i = 0; i < kSpan; ++i) out[i] = dbOf((float)a[i] + ((float)b[i] - (float)a[i]) * u);
}

}   // namespace gfx
