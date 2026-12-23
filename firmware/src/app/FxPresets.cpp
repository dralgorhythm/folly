#include "app/FxPresets.h"
#include "app/FxParams.h"

namespace app {

namespace {
constexpr int kReturn = kFxParams - 1, kModes = 0, kTime = 1;   // count-ok: DELAY's MODE and TIME
// A new row goes where it belongs between mild and wild: a song stores the values and no preset's place.
// MODE TIME FEEDBACK TONE SPREAD MOD HPF - MODEL CHARACTER
constexpr FxPreset kDelays[] = {
    {"SHADOW", {3, 88, 33, 64, 51, 13, 75, 127, 0, 51}},
    {"SEESAW", {2, 88, 60, 92, 127, 6, 82, 127, 1, 127}},
    {"REEL", {1, 88, 74, 72, 64, 32, 65, 127, 2, 83}},
    {"REWIND", {1, 88, 40, 96, 102, 13, 75, 127, 4, 89}},
    {"TIN", {4, 88, 80, 99, 76, 0, 104, 127, 3, 95}},
    {"STAIRS", {3, 88, 87, 102, 102, 6, 88, 127, 5, 127}},
};
// SIZE DECAY DAMP PRE-DLY WIDTH MOD LOW-CUT - MODEL CHARACTER
constexpr FxPreset kReverbs[] = {
    {"NOOK", {38, 28, 89, 0, 89, 13, 75, 127, 2, 76}},
    {"COILS", {76, 77, 64, 6, 102, 0, 67, 127, 3, 76}},
    {"STAGE", {76, 80, 95, 19, 127, 32, 82, 127, 1, 89}},
    {"CHURCH", {114, 103, 69, 29, 127, 44, 75, 127, 0, 95}},
    {"AURORA", {108, 114, 101, 19, 127, 64, 94, 127, 4, 89}},
};
// RATE DEPTH DELAY FEEDBACK WIDTH TONE HPF
constexpr FxPreset kChoruses[] = {
    {"VELVET", {47, 38, 36, 0, 102, 89, 58, 127}},
    {"WIDE", {32, 83, 66, 18, 127, 105, 75, 127}},
    {"DIZZY", {100, 108, 20, 82, 127, 101, 65, 127}},
};

const FxPreset* rows(int view, int& n) {
    switch (view) {
        case FX_DELAY: n = sizeof(kDelays) / sizeof(kDelays[0]); return kDelays;
        case FX_REVERB: n = sizeof(kReverbs) / sizeof(kReverbs[0]); return kReverbs;
        case FX_CHORUS: n = sizeof(kChoruses) / sizeof(kChoruses[0]); return kChoruses;
        default: n = 0; return nullptr;
    }
}
// Whether the preset says anything about this value: RETURN is the song's, and a DELAY on a note length has no use for its free TIME
bool sets(int view, const FxPreset& p, int i) { return i != kReturn && !(view == FX_DELAY && i == kTime && p.v[kModes]); }
}  // namespace

int fxPresets(int view) {
    int n;
    rows(view, n);
    return n;
}

const char* fxPresetName(int view, int i) {
    int n;
    const FxPreset* const r = rows(view, n);
    return i >= 0 && i < n ? r[i].name : "";
}

int fxPresetNow(const FxSettings& fx, int view) {
    int n;
    const FxPreset* const r = rows(view, n);
    if (!r) return -1;
    const int16_t* const now = fxValues(fx, view, 0);
    for (int p = 0; p < n; ++p) {
        bool same = true;
        for (int i = 0; i < fxValueCount(view); ++i) same = same && (!sets(view, r[p], i) || now[i] == r[p].v[i]);
        if (same) return p;
    }
    return -1;
}

void setFxPreset(FxSettings& fx, int view, int i) {
    int n;
    const FxPreset* const r = rows(view, n);
    if (i < 0 || i >= n) return;
    int16_t* const now = fxValues(fx, view, 0);
    for (int k = 0; k < fxValueCount(view); ++k) if (sets(view, r[i], k)) now[k] = r[i].v[k];
}

}  // namespace app
