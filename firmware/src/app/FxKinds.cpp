#include "app/FxKinds.h"

#include <math.h>

#include "app/FxParams.h"
#include "app/Theory.h"
#include "fx/FxModels.h"

namespace app {

namespace {
constexpr int kModels[SLOT_EFFECTS] = {fx::kDelayModelCount, fx::kReverbModelCount, 1};   // count-ok: CHORUS is one
constexpr int16_t kByLength[kDelayNotes] = {7, 5, 6, 4, 3, 2, 1};   // DELAY's MODE: 1/16T 1/16 1/8T 1/16. 1/8 1/8. 1/4
int heldBy(const FxSettings& fx, int slot) { return fx.slots[slot & 1]; }
}  // namespace

int fxKinds(const FxSettings& fx, int slot) {
    int n = 0;
    for (int e = 0; e < SLOT_EFFECTS; ++e) if (e != heldBy(fx, slot ^ 1)) n += kModels[e];
    return n;
}

FxKind fxKindAt(const FxSettings& fx, int slot, int i) {
    for (int e = 0; e < SLOT_EFFECTS; ++e) {
        if (e == heldBy(fx, slot ^ 1)) continue;
        if (i < kModels[e]) return {(uint8_t)e, (uint8_t)(i < 0 ? 0 : i)};
        i -= kModels[e];
    }
    return {(uint8_t)heldBy(fx, slot), 0};
}

int fxKindNow(const FxSettings& fx, int slot) {
    const int now = heldBy(fx, slot);
    int at = now == SLOT_CHORUS ? 0 : fxValues(fx, now, 0)[kFxModel];
    for (int e = 0; e < now; ++e) if (e != heldBy(fx, slot ^ 1)) at += kModels[e];
    return at;
}

const char* fxKindName(FxKind k) { return k.effect == SLOT_CHORUS ? fxViewName(FX_CHORUS) : fxDef(k.effect, kFxModel).list[k.model]; }

void setFxKind(FxSettings& fx, int slot, FxKind k) {
    fx.slots[slot & 1] = k.effect;
    if (k.effect != SLOT_CHORUS && fxValues(fx, k.effect, 0)[kFxModel] != k.model) setFxModel(fx, k.effect, k.model);
}

DelayTime delayTimeTurned(DelayTime t, int detents, int bpm) {
    constexpr int kLast = 127;   // count-ok: free time is a stored 0..127
    const bool up = detents > 0;
    const int way = up ? 1 : -1, first = up ? 0 : kDelayNotes - 1;   // the length this turn comes to first
    const double now = delayMs(t.mode, t.time, bpm);
    const auto past = [up](double a, double b) { return up ? a > b : a < b; };
    const auto length = [&](int i) { return delayMs(kByLength[i], 0, bpm); };
    if (!t.mode && past(length(first), now)) {
        const int to = clampi(t.time + detents, 0, kLast);
        return past(length(first), delayMs(0, to, bpm)) ? DelayTime{0, (int16_t)to} : DelayTime{kByLength[first], t.time};   // (however fast the turn)
    }
    for (int i = first; i >= 0 && i < kDelayNotes; i += way) if (past(length(i), now)) return {kByLength[i], t.time};
    if (!t.mode) return {0, (int16_t)clampi(t.time + detents, 0, kLast)};
    for (int to = up ? 0 : kLast; to >= 0 && to <= kLast; to += way) if (past(delayMs(0, to, bpm), now)) return {0, (int16_t)to};
    return t;
}

float delayTimeBar(DelayTime t, int bpm) {
    const float least = (float)delayMs(0, 0, bpm), most = fmaxf((float)delayMs(0, 127, bpm), (float)delayMs(kByLength[kDelayNotes - 1], 0, bpm));   // count-ok: free time's last
    return logf((float)delayMs(t.mode, t.time, bpm) / least) / logf(most / least);
}

}  // namespace app
