#include "gfx/Ensemble.h"

#include <math.h>

namespace gfx {
namespace {

using cap::kLanes;
constexpr float kFine = 64.0f;   // a dB in Lane's numbers, so that a slow fall goes on
// a spectrum under kLoudDb says nothing; kLowDb: a lane that has not been heard
constexpr float kLoudDb = -48.0f, kLowDb = -60.0f;

struct Lane {
    // how loud its loudest pitch is, and stays between the hits
    int16_t now = (int16_t)(kLowDb * kFine), rest = (int16_t)(kLowDb * kFine);
    // that pitch over the meter; the meter when it was taken
    int16_t over = 0, taken = (int16_t)(2.0f * kLowDb * kFine);
    uint16_t quietMs = 0;
    uint8_t age = 0;   // pictures since it was taken
    bool known = false;
};
struct {
    uint32_t atMs = 0;
    Lane lane[kLanes];
} gKept;
// steps of a spectrum (apart: zeros take no flash, and a Lane doesn't start as zeros)
uint8_t gUnder[kLanes][Ensemble::kSpan];
static_assert(sizeof gKept + sizeof gUnder <= 1024, "ten lanes, a kilobyte");

// of the way, going `part` of it in a thirtieth of a second
float share(float part, float ms) { return 1.0f - powf(1.0f - part, ms * 0.03f); }
int16_t fine(float db) { return (int16_t)(db * kFine); }

}   // namespace

Ensemble::Ensemble(uint32_t nowMs, const float db[kLanes], bool playing) : db_(db) {
    const uint32_t gone = nowMs - gKept.atMs;
    dt_ = (float)(gone < 200u ? gone : 200u);
    gKept.atMs = nowMs;
    const float up = share(0.75f, dt_), down = share(0.16f, dt_), restUp = share(0.10f, dt_),
                restDown = share(0.015f, dt_);
    constexpr float kWaitMs = 3000.0f, kSinks = 0.012f;   // a lane quiet for so long goes, so many dB a ms
    for (int l = 0; l < kLanes; ++l) {
        Lane& a = gKept.lane[l];
        if (a.age < 255) ++a.age;
        const bool sounds = db[l] > kSilentDb;
        const float now = (float)a.now,
                    to = sounds ? fmaxf(db[l] * kFine + (float)a.over, spectrum::kFloorDb * kFine)
                                : spectrum::kFloorDb * kFine;
        a.now = (int16_t)(now + (to - now) * (to > now ? up : down));
        float rest = (float)a.rest;
        if (a.known && sounds && to > kLoudDb * kFine) {
            const float aim = fmaxf(to - 9.0f * kFine, rest - 40.0f * kFine);
            rest += (aim - rest) * (aim > rest ? restUp : restDown);
            a.quietMs = 0;
        } else if (a.known && playing) {
            const float quiet = (float)a.quietMs + dt_;
            a.quietMs = (uint16_t)fminf(quiet, 2.0f * kWaitMs);
            if (quiet > kWaitMs) rest = fmaxf(rest - kSinks * dt_ * kFine, spectrum::kFloorDb * kFine);
        }
        a.rest = (int16_t)rest;
    }
}

int Ensemble::due(int but) const {   // the one that waits longest, but a lane that just got louder by a hit goes first
    if (dt_ <= 0.0f) return -1;   // the same moment again: the same picture
    int best = -1;
    float most = 0.0f;
    for (int l = 0; l < kLanes; ++l) {
        const Lane& a = gKept.lane[l];
        if (l == but || db_[l] <= kSilentDb || a.age == 0) continue;
        const float rose = db_[l] - (float)a.taken / kFine,
                    want = (float)a.age + (rose > 0.0f ? rose : 0.0f) + (a.known ? 0.0f : 100.0f);
        if (want > most) most = want, best = l;
    }
    return best;
}

void Ensemble::take(int lane, const uint8_t in[spectrum::kPitches]) {
    static_assert(kSpan * 2 == spectrum::kPitches, "two pitches a column");
    Lane& a = gKept.lane[lane];
    const float waited = (float)a.age * fmaxf(dt_, 1.0f);
    a.age = 0;
    a.taken = fine(fmaxf(db_[lane], 2.0f * kLowDb));
    int peak = 0;
    for (int i = 0; i < spectrum::kPitches; ++i) peak = in[i] > peak ? in[i] : peak;
    const float loud = spectrum::kFloorDb + 0.5f * (float)peak;
    if (loud < kLoudDb) return;   // the end of a sound: its shape stays
    // what it is made of goes over slowly: its meter has the hits
    const float over = fine(loud - db_[lane]), way = a.known ? fminf(share(0.12f, waited), 0.28f) : 1.0f;
    a.over = (int16_t)((float)a.over + (over - (float)a.over) * way);
    a.known = true;
    for (int i = 0; i < kSpan; ++i) {
        const int to = peak - (in[2 * i] > in[2 * i + 1] ? in[2 * i] : in[2 * i + 1]), from = gUnder[lane][i],
                  by = (int)((float)(to - from) * way);
        gUnder[lane][i] = (uint8_t)(from + (by ? by : to > from ? 1 : to < from ? -1 : 0));
    }
}

float Ensemble::at(int lane, int i) const {
    const Lane& a = gKept.lane[lane];
    if (!a.known) return (float)a.rest * (1.0f / kFine) - 0.05f * (float)i;
    return (float)(a.now > a.rest ? a.now : a.rest) * (1.0f / kFine) - 0.5f * (float)gUnder[lane][i];
}

}   // namespace gfx
