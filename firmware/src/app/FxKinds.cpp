#include "app/FxKinds.h"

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

int delayTimeAt(DelayTime t) {
    for (int i = 0; i < kDelayNotes; ++i) if (kByLength[i] == t.mode) return i;
    return kDelayNotes + t.time;
}

DelayTime delayTimeTurned(DelayTime t, int detents) {
    const int at = delayTimeAt(t), way = detents > 0 ? 1 : -1;
    int to = at < kDelayNotes ? at + way : at + detents;
    if (at >= kDelayNotes && to < kDelayNotes) to = kDelayNotes - 1;   // (the longest note, however fast the turn)
    to = to < 0 ? 0 : to >= kDelayTimes ? kDelayTimes - 1 : to;
    return to < kDelayNotes ? DelayTime{kByLength[to], t.time} : DelayTime{0, (int16_t)(to - kDelayNotes)};
}

float delayTimeBar(DelayTime t) {
    const int at = delayTimeAt(t);
    return at < kDelayNotes ? 0.5f * (float)at / (float)kDelayNotes : 0.5f + 0.5f * (float)(at - kDelayNotes) / (float)(kDelayTimes - 1 - kDelayNotes);
}

}  // namespace app
