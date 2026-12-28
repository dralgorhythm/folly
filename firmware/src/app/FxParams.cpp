#include "app/FxParams.h"

#include <math.h>

#include "app/Theory.h"
#include "fx/FxModels.h"

namespace app {

static const char* const kOff[] = {"OFF", "ON"};
static const char* const kDelayMode[] = {"FREE", "1/4", "1/8.", "1/8", "1/16.", "1/16", "1/8T", "1/16T"};
static const char* const kRatio[] = {"1.5:1", "2:1", "3:1", "4:1", "6:1", "8:1", "10:1", "20:1", "INF"};
static const char* const kAmpModel[] = {"OFF", "CLEAN", "CRUNCH", "LEAD", "BASS"};
static const char* const kCab[] = {"OFF", "1X12", "2X12", "4X12"};
static const char* const kPunchModelNames[] = {"FILTER", "REPEAT", "TAPE"};
static const char* const kSlotEffectNames[] = {"DELAY", "REVERB", "CHORUS"};

#define LIN(n, u, a, b, d, ...) {n, FxUnit::u, false, 0, a, b, d, nullptr, ##__VA_ARGS__}
#define EXP(n, u, a, b, d, ...) \
    {n, FxUnit::u, true, 0, a, b, d, nullptr, ##__VA_ARGS__} \
    // 6th: the top stop's word; 7th: how far the stops under it reach; 8th: the foot's word
#define LST(n, l, d) {n, FxUnit::List, false, (int8_t)(sizeof(l) / sizeof(l[0])), 0, 0, d, l}

static const FxParamDef kDelay[kFxParams] = {LST("MODE", kDelayMode, 3),        EXP("TIME", Ms, 20, 1000, 300),
                                             LIN("FEEDBACK", Pct, 0, 95, 40),   EXP("TONE", Hz, 500, 12000, 5000),
                                             LIN("SPREAD", Pct, 0, 100, 50),    LIN("MOD", Pct, 0, 100, 10),
                                             EXP("LOW CUT", Hz, 20, 1000, 150), LIN("RETURN", Pct, 0, 100, 100)};
static const FxParamDef kReverb[kFxParams] = {
    // fx/FxReverb.h kFreezeSec
    LIN("SIZE", Pct, 0, 100, 60),       EXP("DECAY", Sec, 0.2, 12, 2.5, "FREEZE", 30),
    EXP("DAMP", Hz, 1000, 16000, 6000), LIN("PRE-DLY", Ms, 0, 200, 20),
    LIN("WIDTH", Pct, 0, 100, 100),     LIN("MOD", Pct, 0, 100, 30),
    EXP("LOW CUT", Hz, 20, 600, 120),   LIN("RETURN", Pct, 0, 100, 100)};
static const FxParamDef kChorus[kFxParams] = {EXP("RATE", Hz, 0.1, 8, 0.8),      LIN("DEPTH", Pct, 0, 100, 50),
                                              LIN("DELAY", Ms, 5, 30, 12),       LIN("FEEDBACK", Pct, 0, 70, 0),
                                              LIN("WIDTH", Pct, 0, 100, 100),    EXP("TONE", Hz, 1000, 16000, 8000),
                                              EXP("LOW CUT", Hz, 20, 1000, 100), LIN("RETURN", Pct, 0, 100, 100)};
static const FxParamDef kComp[kFxParams] = {
    LST("ACTIVE", kOff, 0),           LIN("THRESH", Db, -60, 0, -18),    LST("RATIO", kRatio, 3),
    EXP("ATTACK", Ms, 0.1, 100, 0.3), EXP("RELEASE", Ms, 10, 1000, 100), LIN("MAKE-UP", Db, 0, 24, 10),
    LIN("MIX", Pct, 0, 100, 100),     EXP("LOW CUT", Hz, 20, 300, 60)};
// DEPTH scales every sound's DUCK, RELEASE is the envelope's fall (fx/Duck.h). SOURCE: the lane that pumps the others.
static const char* const kDuckSources[] = {"LANE 1", "LANE 2", "LANE 3", "LANE 4", "LANE 5",
                                           "LANE 6", "LANE 7", "LANE 8", "LANE 9", "LANE 10"};
static_assert(sizeof(kDuckSources) / sizeof(kDuckSources[0]) == cap::kSounds, "every sound can be DUCK's source");
static const FxParamDef kCompDuck[kCompValues - kFxParams] = {
    LIN("DUCK DEPTH", Pct, 0, 100, 100),    EXP("DUCK REL", Ms, 40, 1000, 160),
    LST("SOURCE", kDuckSources, 0),         LIN("FOLLOW", Pct, 0, 100, 0),
    LIN("MOST", Db, 1, 24, 24, "NO LIMIT"), LIN("DUCK ATTACK", Ms, 4, 100, 4),
    LIN("DUCK HOLD", Ms, 4, 400, 4),        LIN("TAILS", Pct, 0, 100, 0)};
static const FxParamDef kAmp[kFxParams] = {LST("MODEL", kAmpModel, 0),    LIN("DRIVE", Pct, 0, 100, 40),
                                           LIN("BASS", Db, -12, 12, 0),   LIN("MID", Db, -12, 12, 0),
                                           LIN("TREBLE", Db, -12, 12, 0), LIN("PRESENCE", Pct, 0, 100, 40),
                                           LST("CAB", kCab, 2),           LIN("LEVEL", Db, -24, 6, 0)};
// CHARACTER's default is the default model's.
template <int N>
struct ModelNames {
    const char* v[N];
};
template <int N>
constexpr ModelNames<N> namesOf(const fx::ModelDef (&rows)[N]) {
    ModelNames<N> n{};
    for (int i = 0; i < N; ++i) n.v[i] = rows[i].name;
    return n;
}
static constexpr auto kDelayNames = namesOf(fx::kDelayModels);
static constexpr auto kReverbNames = namesOf(fx::kReverbModels);
static constexpr int kReverbDefault = fx::kReverbDefaultModel;   // PLATE
static const FxParamDef kDelayModel[2] = {   // MODEL, CHARACTER
    {"MODEL", FxUnit::List, false, (int8_t)fx::kDelayModelCount, 0, 0, 0, kDelayNames.v},
    LIN("CHARACTER", Pct, 0, 100, 100.0 * fx::kDelayModels[0].characterDef)};
static const FxParamDef kReverbModel[2] = {   // MODEL, CHARACTER
    {"MODEL", FxUnit::List, false, (int8_t)fx::kReverbModelCount, 0, 0, kReverbDefault, kReverbNames.v},
    LIN("CHARACTER", Pct, 0, 100, 100.0 * fx::kReverbModels[kReverbDefault].characterDef)};
static const FxParamDef kPunch[kPunchValues] = {LST("MODEL", kPunchModelNames, 0),
                                                LIN("PUNCH", Pct, -100, 100, 0),
                                                LIN("RESO", Pct, 0, 100, 20),
                                                LIN("WIDTH", Pct, 0, 200, 100),
                                                LIN("LOW", Db, -12, 12, 0),
                                                LIN("MID", Db, -12, 12, 0),
                                                LIN("HIGH", Db, -12, 12, 0),
                                                LIN("DRIVE", Pct, 0, 100, 0),
                                                LIN("BITS", Pct, 0, 100, 0),
                                                LIN("RATE", Pct, 0, 100, 0),
                                                LIN("INTO REVERB", Pct, 0, 100, 0),
                                                EXP("LOW FREQ", Hz, 60, 790, 220),
                                                EXP("HIGH FREQ", Hz, 1200, 8000, 3200),   // as engines/Colour.cpp
                                                EXP("LOW CUT", Hz, 20, 1000, 20, nullptr, 0, "OFF"),
                                                LIN("TILT", Db, -6, 6, 0),
                                                EXP("MONO LOW", Hz, 20, 500, 20, nullptr, 0, "OFF"),
                                                EXP("KEEP LOW", Hz, 20, 500, 20, nullptr, 0, "OFF"),
                                                LIN("GRIT MIX", Pct, 0, 100, 100)};
static const FxParamDef kSlots[kSlotValues] = {LST("SLOT A", kSlotEffectNames, 0), LST("SLOT B", kSlotEffectNames, 1)};
static const FxParamDef kSend[3] = {LIN("DELAY", Pct, 0, 100, 0), LIN("REVERB", Pct, 0, 100, 0),
                                    LIN("CHORUS", Pct, 0, 100, 0)};

const char* fxViewName(int view) {
    static const char* const n[FX_VIEWS] = {"DELAY", "REVERB", "CHORUS", "COMP", "AMP SIM", "SENDS", "PUNCH", "SLOTS"};
    return view >= 0 && view < FX_VIEWS ? n[view] : "";
}
const FxParamDef& fxDef(int view, int i) {
    if (i < 0) i = 0;
    switch (view) {
        case FX_DELAY: return i >= kFxParams && i < kFxValues ? kDelayModel[i - kFxParams] : kDelay[i & 7];
        case FX_REVERB: return i >= kFxParams && i < kFxValues ? kReverbModel[i - kFxParams] : kReverb[i & 7];
        case FX_CHORUS: return kChorus[i & 7];
        case FX_COMP: return i >= kFxParams && i < kCompValues ? kCompDuck[i - kFxParams] : kComp[i & 7];
        case FX_AMP: return kAmp[i & 7];
        case FX_PUNCH: return kPunch[i < kPunchValues ? i : 0];
        case FX_SLOTS: return kSlots[i < kSlotValues ? i : 0];
        default: return kSend[i % 3];
    }
}
int fxCount(int view) {
    return view == FX_SENDS ? kSendsUsed : view == FX_PUNCH ? kPunchValues : view == FX_SLOTS ? kSlotValues : kFxParams;
}
float mixWidth(int stored) {
    const double w = fxReal(kPunch[kPunchWidth], stored);
    return w > 98.5 && w < 101.5 ? 1.0f : (float)(w / 100.0);   // 63 and 64 are 99.2 and 100.8
}
float toneDb(int stored) {
    const float db = (float)fxReal(kPunch[kPunchLow], stored);
    return fabsf(db) < 0.15f ? 0.0f : db;   // 63 and 64 are 0.09 dB off
}
float tiltDb(int stored) {
    const float db = (float)fxReal(kPunch[kPunchTilt], stored);
    return fabsf(db) < 0.07f ? 0.0f : db;   // 63 and 64 are 0.05 dB off
}
float lowHz(int i, int stored) { return stored <= 0 ? 0.0f : (float)fxReal(kPunch[i], stored); }
float compMost(int stored) { return stored >= 127 ? 1e9f : (float)fxReal(kCompDuck[kFxMost - kFxParams], stored); }
float toneHz(int i, int stored) {
    return stored == fxDefault(FX_PUNCH, i) ? kPunch[i].defReal : (float)fxReal(kPunch[i], stored);
}
// 63 and 64 (-8 and +8) are exactly off: an idle PUNCH costs nothing (fx::FxPunch::running)
int punchAmount(int stored) {
    constexpr int kCentre = 10;   // under one stored step (15.7)
    const int v = (int)floor(fxReal(kPunch[kPunchAmount], stored) * 10.0 + 0.5);
    return v > -kCentre && v < kCentre ? 0 : v;
}
int fxValueCount(int view) {
    return view == FX_COMP ? kCompValues : view == FX_DELAY || view == FX_REVERB ? kFxValues : fxCount(view);
}

static double farReal(const FxParamDef& d, int v) {
    const float from = (float)fxReal(d, kFarFrom);
    // the top stop is past `far`: it holds
    return from * powf(d.far / from, (float)(v - kFarFrom) / (float)(126 - kFarFrom));
}

double fxReal(const FxParamDef& d, int v) {
    if (d.list) return v;
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    if (d.far > 0.0f && v > kFarFrom) return farReal(d, v);
    const double t = v / 127.0;
    return d.exp ? (double)d.a * powf(d.b / d.a, (float)t) : d.a + (double)(d.b - d.a) * t;
}

int fxDefault(int view, int i) {
    const FxParamDef& d = fxDef(view, i);
    if (d.list) return (int)d.defReal;
    const double t = d.exp ? logf(d.defReal / d.a) / logf(d.b / d.a) : (d.defReal - d.a) / (d.b - d.a);
    const int v = (int)floor(t * 127.0 + 0.5);
    return v < 0 ? 0 : v > 127 ? 127 : v;
}

void formatReal(Text& out, FxUnit unit, double r) {
    switch (unit) {
        case FxUnit::Pct: out.num((int)floor(r + 0.5)).ch('%'); return;
        case FxUnit::Db: {
            const int x = r < 0 ? -(int)floor(-r + 0.5) : (int)floor(r + 0.5);   // half away from zero
            if (x > 0) out.ch('+');
            out.num(x).add(" dB");
            return;
        }
        case FxUnit::Sec:
            // under 1 two places, or a turn moves nothing on the panel
            if (r < 9.95) out.fixed(r, r < 0.995 ? 2 : 1);
            else out.num((int)floor(r + 0.5));
            out.add(" s");
            return;
        case FxUnit::Ms:
            if (r < 9.95) out.fixed(r, 1);
            else out.num((int)floor(r + 0.5));
            out.add(" ms");
            return;
        case FxUnit::Hz:
            if (r >= 999.5) out.fixed(r / 1000.0, r >= 9950 ? 0 : 1).add(" kHz");
            else if (r < 9.95) out.fixed(r, r < 0.995 ? 2 : 1).add(" Hz");
            else out.num((int)floor(r + 0.5)).add(" Hz");
            return;
        default: out.num((int)r); return;
    }
}

void formatFx(Text& out, const FxParamDef& d, int v) {
    if (d.list) {
        out.add(d.list[v < 0 ? 0 : v >= d.nList ? d.nList - 1 : v]);
        return;
    }
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    if (d.top && v == 127) {
        out.add(d.top);
        return;
    }
    if (d.foot && v <= 0) {
        out.add(d.foot);
        return;
    }
    if (d.unit == FxUnit::Db && d.a == -d.b) {
        out.fixed(toneDb(v), 1).add(" dB");
        return;
    }   // in tenths
    // MOST: no sign
    if (d.unit == FxUnit::Db && d.a > 0) {
        out.num((int)floor(fxReal(d, v) + 0.5)).add(" dB");
        return;
    }
    const double r = fxReal(d, v);
    if (d.unit == FxUnit::List) out.num(v);
    else formatReal(out, d.unit, r);
}

double delayMs(int mode, int timeValue, int bpm) {
    if (mode <= 0 || mode >= kDelayModes) return fxReal(kDelay[1], timeValue);
    // 1/4, dotted 1/8, 1/8, dotted 1/16, 1/16, 1/8 triplet, 1/16 triplet
    static const double kQuarters[kDelayModes] = {0, 1.0, 0.75, 0.5, 0.375, 0.25, 1.0 / 3.0, 1.0 / 6.0};
    const double q = 60000.0 / (bpm < 20 ? 20 : bpm);
    return q * kQuarters[mode];
}

double compRatio(int index) {
    static const double r[] = {1.5, 2, 3, 4, 6, 8, 10, 20, 100};
    return r[index < 0 ? 0 : index > 8 ? 8 : index];
}

int16_t* fxValues(FxSettings& fx, int view, int part) {
    part = part < 0 ? 0 : part >= kFxParts ? kFxParts - 1 : part;
    switch (view) {
        case FX_DELAY: return fx.delay;
        case FX_REVERB: return fx.reverb;
        case FX_CHORUS: return fx.chorus;
        case FX_COMP: return fx.comp;
        case FX_AMP: return fx.amp[part];
        case FX_PUNCH: return fx.punch;
        case FX_SLOTS: return fx.slots;
        default: return fx.send[part];
    }
}
const int16_t* fxValues(const FxSettings& fx, int view, int part) {
    return fxValues(const_cast<FxSettings&>(fx), view, part);
}

void restFx(FxSettings& fx, uint8_t off) {
    for (int s = 0; s < kSlotValues; ++s)
        if (off >> fx.slots[s] & 1)
            for (int p = 0; p < kFxParts; ++p) fx.send[p][s] = 0;
    if (off >> OFF_REVERB & 1) fx.punch[kPunchInto] = 0;
    if (off >> OFF_DUCK & 1) fx.comp[kFxDuckDepth] = 0;
    if (off >> OFF_PUNCH & 1) fx.punch[kPunchAmount] = (int16_t)fxDefault(FX_PUNCH, kPunchAmount);
    if (off >> OFF_COMP & 1) fx.comp[0] = 0;   // ACTIVE
    static constexpr uint8_t kEq[] = {kPunchLow, kPunchMid, kPunchHigh, kPunchLowCut, kPunchTilt, kPunchMonoLow};
    if (off >> OFF_EQ & 1)
        for (const int i : kEq) fx.punch[i] = (int16_t)fxDefault(FX_PUNCH, i);
}

void defaultFx(FxSettings& fx) {
    for (int v = 0; v < FX_VIEWS; ++v) {
        if (v == FX_SENDS) continue;
        for (int p = 0; p < (v == FX_AMP ? kFxParts : 1); ++p) {
            int16_t* a = fxValues(fx, v, p);
            for (int i = 0; i < fxValueCount(v); ++i) a[i] = (int16_t)fxDefault(v, i);
        }
    }
    for (int p = 0; p < kFxParts; ++p)
        for (int i = 0; i < kSends; ++i) fx.send[p][i] = 0;
}

void sanitizeFx(FxSettings& fx) {
    for (int v = 0; v < FX_VIEWS; ++v) {
        if (v == FX_SENDS) continue;
        for (int p = 0; p < (v == FX_AMP ? kFxParts : 1); ++p) {
            int16_t* a = fxValues(fx, v, p);
            for (int i = 0; i < fxValueCount(v); ++i) {
                const int hi = fxMax(fxDef(v, i));
                a[i] = (int16_t)(a[i] < 0 ? 0 : a[i] > hi ? hi : a[i]);
            }
        }
    }
    for (int p = 0; p < kFxParts; ++p) {
        // Sends are the sound's COLOUR (app::sendOf).
        for (int i = 0; i < kSends; ++i) fx.send[p][i] = 0;
    }
    // one instance per effect
    if (fx.slots[0] == fx.slots[1]) fx.slots[1] = (int16_t)(fx.slots[0] == SLOT_REVERB ? SLOT_DELAY : SLOT_REVERB);
}

static const fx::ModelDef* modelRows(int view, int& n) {
    if (view == FX_DELAY) {
        n = fx::kDelayModelCount;
        return fx::kDelayModels;
    }
    if (view == FX_REVERB) {
        n = fx::kReverbModelCount;
        return fx::kReverbModels;
    }
    n = 0;
    return nullptr;
}
static const fx::ModelDef* modelOf(const FxSettings& fx, int view) {
    int n;
    const fx::ModelDef* rows = modelRows(view, n);
    if (!rows) return nullptr;
    const int m = fxValues(fx, view, 0)[kFxModel];
    return &rows[m < 0 ? 0 : m >= n ? n - 1 : m];
}
static int stopOf(const fx::ModelDef& m, int v) {
    return (int)floor((v < 0 ? 0 : v > 127 ? 127 : v) * (m.nStops - 1) / 127.0 + 0.5);
}

int fxCharacterDefault(int view, int model) {
    int n;
    const fx::ModelDef* rows = modelRows(view, n);
    if (!rows || model < 0 || model >= n) return 0;
    return (int)floor(rows[model].characterDef * 127.0 + 0.5);
}

float fxCharacter01(int view, int model, int v) {
    int n;
    const fx::ModelDef* rows = modelRows(view, n);
    if (!rows || model < 0 || model >= n) return 0.0f;
    const fx::ModelDef& m = rows[model];
    // the row's exactly: the default sound is the engine's default
    if (v == fxCharacterDefault(view, model)) return m.characterDef;
    if (m.nStops > 1) return (float)stopOf(m, v) / (float)(m.nStops - 1);
    return (float)(v < 0 ? 0 : v > 127 ? 127 : v) / 127.0f;
}

void setFxModel(FxSettings& fx, int view, int model) {
    int n;
    if (!modelRows(view, n)) return;
    model = model < 0 ? 0 : model >= n ? n - 1 : model;
    int16_t* a = fxValues(fx, view, 0);
    a[kFxModel] = (int16_t)model;
    a[kFxCharacter] = (int16_t)fxCharacterDefault(view, model);
}

void setPunchModel(FxSettings& fx, int model) {
    if (fx.punch[kPunchModel] == model) return;
    fx.punch[kPunchModel] = (int16_t)model;
    fx.punch[kPunchAmount] = (int16_t)fxDefault(FX_PUNCH, kPunchAmount);
}

const char* fxLabel(const FxSettings& fx, int view, int i) {
    const fx::ModelDef* m = modelOf(fx, view);
    if (m && i == kFxCharacter) return m->character;
    if (view == FX_PUNCH && i == kPunchAmount)
        return kPunchModelNames[clampi(fx.punch[kPunchModel], 0, kPunchModels - 1)];
    if (view == FX_COMP && i == kCompMix) return "COMP";
    if (view == FX_COMP && i >= kFxParams && i < kCompValues) {
        static const char* const kOnPump[kCompValues - kFxParams] = {"DEPTH", "LENGTH", "PUSHED BY", nullptr,
                                                                     nullptr, "ATTACK", "HOLD",      nullptr};
        if (const char* const own = kOnPump[i - kFxParams]) return own;
    }
    return fxDef(view, i).name;
}

const char* fxPage(int view, int i) {
    if (view == FX_COMP) return i >= kFxParams && i != kFxMost ? "PUMP" : "COMP";
    if (view != FX_PUNCH) return fxViewName(view);
    switch (i) {
        case kPunchLow:
        case kPunchMid:
        case kPunchHigh:
        case kPunchTilt:
        case kPunchLowFreq:
        case kPunchHighFreq:
        case kPunchLowCut:
        case kPunchMonoLow: return "EQ";
        case kPunchWidth:
        case kPunchInto: return "MIX";
        default: return "FILTER";
    }
}

// The last value the running model hears.
static int topOf(const FxSettings& fx, int view, int i) {
    constexpr int kDamp = 2, kSpring = 3;   // the reverb's DAMP knob; the model's row
    return view == FX_REVERB && i == kDamp && fx.reverb[kFxModel] == kSpring ? kSpringDampTop : fxMax(fxDef(view, i));
}

int fxStops(const FxSettings& fx, int view, int i) {
    const fx::ModelDef* m = i == kFxCharacter ? modelOf(fx, view) : nullptr;
    return m ? m->nStops : fxDef(view, i).list ? fxDef(view, i).nList : 0;
}

void formatFxValue(Text& out, const FxSettings& fx, int view, int i, int v) {
    const fx::ModelDef* m = modelOf(fx, view);
    if (view == FX_PUNCH && i == kPunchAmount && punchAmount(v) == 0) {
        out.add("OFF");
        return;
    }   // 63 and 64 read 0
    if (view == FX_PUNCH && i == kPunchWidth && mixWidth(v) == 1.0f) {
        out.add("100%");
        return;
    }
    if (m && i == kFxCharacter && m->nStops > 1) {
        out.add(m->stops[stopOf(*m, v)]);
        return;
    }
    const int top = topOf(fx, view, i);
    formatFx(out, fxDef(view, i), v < top ? v : top);
}

int fxTurned(const FxSettings& fx, int view, int i, int v, int detents) {
    const int top = topOf(fx, view, i), stops = fxStops(fx, view, i), way = detents > 0 ? 1 : detents < 0 ? -1 : 0;
    if (!stops) v = (v < top ? v : top) + detents;
    else if (top < 127) v += way;
    else {
        const int at = stopOf(*modelOf(fx, view), v) + way, last = stops - 1;
        v = ((at < 0 ? 0 : at > last ? last : at) * 127 + last / 2) / last;
    }
    return v < 0 ? 0 : v > top ? top : v;
}

float fxPlace(const FxSettings& fx, int view, int i, int v) {
    const int top = topOf(fx, view, i);
    return top > 0 ? (float)(v < top ? v : top) / (float)top : 0.0f;
}

bool fxIgnored(const FxSettings& fx, int view, int i) {
    if (view == FX_PUNCH) return i == kPunchReso && fx.punch[kPunchModel] != 0;   // RESO is FILTER's
    const fx::ModelDef* m = modelOf(fx, view);
    return m && i >= 0 && i < kFxParams && (m->ignores >> i & 1u);
}

}   // namespace app
