#include <initializer_list>

#include "gfx/pages/Stones.h"

namespace gfx::page {

static float apart(float a, float b, float n) { return around(a - b + n * 0.5f, n) - n * 0.5f; }   // from b to a, the short way round

void StonesSeen::follow(const Stone* hits, int n, int len, int onLane, int ofKind, uint32_t now) {
    constexpr uint32_t kAwayMs = 400;   // the page was not on show
    constexpr float kEaseMs = 70.0f, kSinkMs = 160.0f, kFar = 3.0f;   // a hit further off than kFar steps is another hit
    const float pass = (float)(len ? len : 1), ran = (float)(now - ms);
    const bool fresh = lane != onLane || kind != ofKind || steps != len || now - ms > kAwayMs;
    const float part = fresh ? 1.0f : 1.0f - expf(-ran / kEaseMs);
    ms = now; lane = onLane; kind = ofKind; steps = len;
    float close = pass, lo = 127.0f, hi = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float d = n > 1 ? around(hits[(i + 1) % n].at - hits[i].at, pass) : pass;
        close = d < close ? d : close;
        lo = hits[i].pitch < lo ? hits[i].pitch : lo;
        hi = hits[i].pitch > hi ? hits[i].pitch : hi;
    }
    ease(gap, close, part);
    if (n) { ease(low, lo, part); ease(high, hi, part); }
    if (fresh) count = 0;
    for (int i = 0; i < count; ++i) stone[i].here = false;
    bool found[cap::kMaxSteps] = {};
    for (float reach : {0.3f, kFar})   // first the hits that stayed, then those that went somewhere
        for (int i = 0; i < n; ++i) {
            if (found[i]) continue;
            int best = -1;
            float least = reach;
            for (int k = 0; k < count; ++k)
                if (const float d = fabsf(apart(hits[i].at, stone[k].at, pass)); !stone[k].here && d < least) { least = d; best = k; }
            if (best < 0) continue;
            Stone& s = stone[best];
            float way = 0.0f;
            ease(way, apart(hits[i].at, s.at, pass), part);
            s.at = around(s.at + way, pass);
            ease(s.loud, hits[i].loud, part);
            ease(s.pitch, hits[i].pitch, part);
            ease(s.up, 1.0f, part);
            s.holds = hits[i].holds; s.times = hits[i].times;
            s.here = found[i] = true;
        }
    for (int i = 0; i < n; ++i)
        if (!found[i] && count < kMost) { stone[count] = hits[i]; stone[count++].up = fresh ? 1.0f : 0.15f; }
    int kept = 0;
    for (int i = 0; i < count; ++i) {
        Stone s = stone[i];
        if (!s.here && (s.up -= ran / kSinkMs) <= 0.0f) continue;
        int k = kept++;   // in the order they are played
        for (; k > 0 && stone[k - 1].at > s.at; --k) stone[k] = stone[k - 1];
        stone[k] = s;
    }
    count = kept;
}

}  // namespace gfx::page
