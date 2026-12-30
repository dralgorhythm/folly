// A scene that misses a turn of its knob, halts, jumps or never comes to rest fails here.
//   ctest --test-dir tests/build -R scenes
#include <stdio.h>
#include <string.h>

#include <functional>

#include "ScreenStates.h"
#include "LaneEd.h"
#include "app/FxParams.h"
#include "engines/Bow.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/String.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "fx/FxModels.h"
#include "fx/FxRepeat.h"
#include "fx/lane/Shortwave.h"
#include "fx/lane/VoiceTune.h"
#include "fx/lane/Singer.h"

namespace {

namespace dr = engines::drum;
namespace cl = engines::colour;
// percent of a knob's clicks; then the scene's screen rows
constexpr int kStillPercent = 10, kFrom = 60, kTo = 440, kMostClicks = 400;

struct Case {
    const char* name;
    core::UnitId engine;
    Key key;
    std::initializer_list<std::pair<int, int>> set;   // over the engine's defaults
};
const Case kCases[] = {
    {"DRUM excite", core::unit::Drum, Key::Flt1, {{dr::B_BEND, 200}, {dr::B_LEVEL, 600}, {dr::B_DECAY, 200}}},
    {"DRUM body", core::unit::Drum, Key::Flt2, {{dr::B_LEVEL, 600}, {dr::B_DECAY, 200}}},
    {"STRING excite", core::unit::String, Key::Flt1, {}},
    {"STRING body", core::unit::String, Key::Flt2, {{engines::string::WOOD, 500}}},
    {"METAL excite", core::unit::Metal, Key::Flt1, {}},
    {"METAL body", core::unit::Metal, Key::Flt2, {}},
    {"MODAL excite", core::unit::Modal, Key::Flt1, {}},
    {"MODAL body", core::unit::Modal, Key::Flt2, {}},
    {"FM excite", core::unit::Fm, Key::Flt1, {}},
    {"FM body", core::unit::Fm, Key::Flt2, {{engines::fm::BEND, 240}}},
    {"GRAIN cloud", core::unit::Grain, Key::Flt1, {}},
    {"GRAIN body", core::unit::Grain, Key::Flt2, {}},
    {"PRISM osc", core::unit::Prism, Key::Flt1, {{px::MORPH, 200}}},
    {"PRISM filter", core::unit::Prism, Key::Flt2, {}},
    {"BOW hand", core::unit::Bow, Key::Flt1, {}},
    {"BOW hand, a reed", core::unit::Bow, Key::Flt1, {{engines::bow::HAND, engines::bow::kReed}}},
    {"BOW body", core::unit::Bow, Key::Flt2, {}},
};

void scene(Rig& r, std::vector<uint16_t>& px) {   // the caller's pixels: a walk makes thousands of these
    static uint8_t arena[192 * 1024];
    gfx::Canvas cv(arena, sizeof arena);
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    px.resize((size_t)(kTo - kFrom) * gfx::kWidth);
    for (int y = kFrom; y < kTo; y += 20) cv.raster(px.data() + (size_t)(y - kFrom) * gfx::kWidth, y, 20);
}

// `lo`: where the bar is empty. `v`: where the knob's value lives.
int climb(Rig& r, const char* name, const char* param, int knob, int16_t& v, int lo, int hi, bool list) {
    v = (int16_t)lo;
    r.sv.readsWork = false;
    std::vector<uint16_t> was, now;
    scene(r, was);
    int clicks = 0, still = 0, firstStill = 0, lastStill = 0;
    while (v != hi && clicks < kMostClicks) {
        const int before = v;
        r.sv.now += 1000;   // one click, one step
        r.ui->turn(r.ui->placeOfKnob(knob), 1);
        r.sv.now += 1500;   // past any toast
        r.ui->tick();
        if (v == before) break;
        ++clicks;
        scene(r, now);
        lastStill = now == was;
        if (lastStill) {
            ++still;
            if (clicks == 1) firstStill = 1;
        }
        was.swap(now);
    }
    const bool whole = v == hi || list,
               ok = whole && clicks > 0 && !firstStill && !lastStill && still * 100 <= clicks * kStillPercent;
    printf("%s %-14s %-10s %3d clicks, %3d leave the scene as it was%s%s%s\n", ok ? "    " : "FAIL", name, param,
           clicks, still, firstStill ? ", the first one" : "", lastStill ? ", the last one" : "",
           whole ? "" : ", never reached the end");
    return ok ? 0 : 1;
}

struct Film {
    static constexpr int kFrameMs = 33, kTickMs = 11, kAcross = gfx::kWidth / 3, kDown = (kTo - kFrom) / 3;
    static constexpr float kDrumMs = 90.0f, kNoteMs = 250.0f;   // how long the lane rings
    Rig& r;
    int lane;
    std::vector<uint16_t> px;
    std::vector<uint8_t> now, was;   // one byte a colour
    float ringsMs = kDrumMs;
    uint32_t songMs = 0, crushMs = 0;
    // Stands in for the audio side. From beat 13.8 walkHeard's last picture comes before 16, where every EVERY has its
    // catch.
    float rate = -1.0f, said = 0.0f, singing = 0.0f;
    uint32_t sung = 0;
    int vowel = 0;
    void song() {
        const fx::lane::Record& e = r.sound(lane).slots.rec[0];
        // SPEED, WEIGHT; FOLD, UNFOLD, TIME (tests/core/ids/lane_fx.ids)
        constexpr int kFirst = 2, kSecond = 3, kThird = 4;
        const auto real = [&](int k) { return fx::lane::find(e.effect)->real(e.v, k).x; };
        if (e.effect == core::unit::LaneLamp && r.sv.laneNow[lane] > 0.01f) {
            const float speed = real(kFirst);
            rate = rate < 0.0f
                ? speed
                : rate + (speed - rate) * std::min(1.0f, (float)kTickMs * 0.001f / (0.3f * real(kSecond)));
            r.sv.sweepNow = fmodf(r.sv.sweepNow + rate * (float)kTickMs * 0.001f, 1.0f);
        }
        if (e.effect == core::unit::LaneCrease) {
            const float ride = expf(-(float)(r.sv.now - r.tp.hitAtMs[lane]) / real(kThird)),
                        way = (float)e.v[kSecond] * 0.001f, much = fabsf(way);
            r.sv.levelNow = (float)e.v[kFirst] * 0.001f * (1.0f - much + much * (way >= 0.0f ? ride : 1.0f - ride));
        }
        if (e.effect == core::unit::LaneShortwave) {
            // a vowel of its own with each note, on C major (tests/core/ids/lane_fx.ids)
            constexpr int kAfterglow = 6;
            constexpr float kSaid[3][fx::lane::kVoiceBands] = {
                {0.2f, 0.9f, 0.7f, 0.3f, 0.4f, 0.6f, 0.5f, 0.2f, 0.1f, 0.1f, 0.05f},
                {0.8f, 0.5f, 0.2f, 0.1f, 0.1f, 0.2f, 0.6f, 0.7f, 0.3f, 0.1f, 0.05f},
                {0.7f, 0.8f, 0.5f, 0.2f, 0.1f, 0.05f, 0.1f, 0.1f, 0.2f, 0.4f, 0.6f},
            };
            const uint32_t hit = r.tp.hitAtMs[lane];
            if (hit != sung) sung = hit, vowel = (vowel + 1) % 3;
            const float left = expf(-(float)kTickMs / real(kAfterglow));
            for (int k = 0; k < fx::lane::kVoiceBands; ++k)
                r.sv.levelsNow[(size_t)k] =
                    std::max(kSaid[vowel][k] * r.sv.laneNow[lane], r.sv.levelsNow[(size_t)k] * left);
            constexpr float kChord[] = {60.0f, 64.0f, 67.0f};
            for (int k = 0; k < 3; ++k) r.sv.levelsNow[(size_t)(fx::lane::kVoiceNotes + k)] = kChord[k] / 128.0f;
        }
        if (e.effect == core::unit::LaneVoiceTune) {
            // a word with each note, a little off C major; what the effect makes of it, in short
            constexpr int kTunes = 2, kSpeed = 3, kHarmony = 5;
            constexpr float kNote = 1.0f / 128.0f;
            constexpr int kWords[] = {61, 64, 62, 66, 65};
            constexpr uint32_t kChord = 0x91, kScale = 0xab5;
            const uint32_t hit = r.tp.hitAtMs[lane], may = e.v[kTunes] == 1 ? kChord : kScale;
            if (hit != sung) sung = hit, vowel = (vowel + 1) % 5;
            r.sv.levelsNow = {};
            if (r.sv.laneNow[lane] > 0.2f) {
                const float in = (float)kWords[vowel] - 0.4f, slow = real(kSpeed),
                            came = slow > 0.0f ? 1.0f - expf(-(float)(r.sv.now - hit) / slow) : 1.0f;
                int to = (int)in;
                while (!(may >> to % 12 & 1)) --to;
                int far[2];
                fx::lane::tuneOthers(e.v[kHarmony], to, kChord, far);
                r.sv.levelsNow[fx::lane::kTuneHeard] = in * kNote;
                r.sv.levelsNow[fx::lane::kTuneLead] = (in + ((float)to - in) * came * (float)e.v[0] * 0.001f) * kNote;
                r.sv.levelsNow[fx::lane::kTuneTo] = (float)to * kNote;
                for (int k = 0; k < 2; ++k)
                    r.sv.levelsNow[(size_t)(fx::lane::kTuneOther + k)] = far[k] ? (float)(to + far[k]) * kNote : 0.0f;
                r.sv.levelsNow[fx::lane::kTuneLoud] = 0.2f;
                r.sv.levelsNow[fx::lane::kTuneMay] = (float)may / 4096.0f;
            }
        }
        if (e.effect == core::unit::LaneSinger) {
            // its values, and what its level() says
            constexpr int kVoices = 2, kVowel = 4, kSay = 5, kHold = 7, kOwnVoice = fx::lane::kSingers + 1;
            const uint32_t hit = r.tp.hitAtMs[lane];
            if (hit != sung) sung = hit, said += (float)e.v[kSay] * 0.0004f;
            singing = std::max(0.5f * r.sv.laneNow[lane], singing * expf(-(float)kTickMs / real(kHold)));
            const float loud = singing, voices = (float)e.v[kVoices] * 0.001f;
            for (int k = 0; k < fx::lane::kSingers; ++k) r.sv.levelsNow[(size_t)k] = loud * voices;
            r.sv.levelsNow[fx::lane::kSingers] = fmodf((float)e.v[kVowel] * 0.0008f + said, 1.0f);
            r.sv.levelsNow[kOwnVoice] = loud * (1.0f - voices);
            r.sv.levelsNow[kOwnVoice + 1] = 60.0f / 128.0f;   // a C
        }
        // DRIFT
        if (e.effect == core::unit::LaneCrush && r.tp.playing)
            r.sv.sweepNow = 0.5f + 0.45f * sinf(1.0f + (float)(crushMs += kTickMs) * 0.0013f);
        if (e.effect != core::unit::LaneStutter || !r.tp.playing) return;
        constexpr int kEvery = 3, kLength = 4;   // its values (tests/core/ids/lane_fx.ids)
        constexpr float kEverys[] = {1, 2, 4, 8, 16}, kLengths[] = {0.5f, 1, 2, 3, 4};
        r.pj->bpm = r.pj->grounds[r.tp.pat].bpm = 120;
        songMs += kTickMs;
        const float beat = 13.8f + (float)songMs / 500.0f, every = kEverys[e.v[kEvery]],
                    length = std::min(kLengths[e.v[kLength]], every);
        r.tp.gstep = (int)(beat * cap::kStepsPerBeat);
        r.tp.shownStep = r.tp.gstep % cap::kStepsPerBar;
        r.sv.sweepNow = std::max(0.0f, (fmodf(beat, every) - (every - length)) / length);
    }
    void pass(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += kTickMs) {
            r.sv.now += kTickMs;
            song();
            // a drum that rings for a quarter of a second
            r.sv.laneNow[lane] = expf(-(float)(r.sv.now - r.tp.hitAtMs[lane]) / ringsMs);
            r.ui->tick();
        }
    }
    void hit() {
        r.tp.playing = 1;
        r.tp.hitAtMs[lane] = r.sv.now;
        r.sv.active[lane] = 1;
        r.ui->tick();
    }
    void look() {
        scene(r, px);
        was.swap(now);
        now.resize((size_t)(3 * kAcross * kDown));
        for (int y = 0; y < kDown; ++y)
            for (int x = 0; x < kAcross; ++x) {
                const uint16_t p = px[(size_t)((3 * y + 1) * gfx::kWidth + 3 * x + 1)];
                uint8_t* o = &now[(size_t)(3 * (y * kAcross + x))];
                o[0] = (uint8_t)(p >> 11 << 3), o[1] = (uint8_t)((p >> 5 & 63) << 2), o[2] = (uint8_t)((p & 31) << 3);
            }
    }
    // Pixels with a colour that was nowhere within four of them a frame ago.
    int jumped() const {
        constexpr int kReach = 4, kSame = 30;
        int n = 0;
        for (int y = kReach; y < kDown - kReach; ++y)
            for (int x = kReach; x < kAcross - kReach; ++x) {
                const uint8_t* c = &now[(size_t)(3 * (y * kAcross + x))];
                if (!memcmp(c, &was[(size_t)(3 * (y * kAcross + x))], 3)) continue;
                int off = 0;
                for (int k = 0; k < 3; ++k) {
                    int lo = 255, hi = 0;
                    for (int j = -kReach; j <= kReach; ++j)
                        for (int i = -kReach; i <= kReach; ++i) {
                            const int q = was[(size_t)(3 * ((y + j) * kAcross + x + i) + k)];
                            lo = q < lo ? q : lo, hi = q > hi ? q : hi;
                        }
                    if (c[k] > hi + kSame || c[k] < lo - kSame) off = 1;
                }
                n += off;
            }
        return n;
    }
};

// `before` each picture; `kept`: them all
int moves(const char* name, Rig& r, int lane, int most, const std::function<void(int)>& before = {},
          std::vector<std::vector<uint8_t>>* kept = nullptr, float ringsMs = Film::kDrumMs) {
    constexpr int kFrames = 150, kFirst = 30, kStillest = 4;   // kStillest: in a hundred
    Film f{r, lane, {}, {}, {}};
    f.ringsMs = ringsMs;
    int still = 0, worst = 0, at = 0, over = 0;
    for (int i = 0; i < kFrames; ++i) {
        const int beat = i % 60;   // two seconds a bar
        if (beat == 0 || beat == 22 || beat == 37) f.hit();
        if (beat == 14 || beat == 52) r.sv.active[lane] = 0;
        if (before) before(i);
        f.pass(Film::kFrameMs);
        f.look();
        if (kept) kept->push_back(f.now);
        if (i < kFirst) continue;
        still += f.now == f.was;
        const int n = f.jumped();
        over += n > most / 2;
        if (n > worst) worst = n, at = i;
    }
    r.sv.active[lane] = 0;
    // its record turns, and its moth flies, for as long as the song goes
    const core::UnitId effect = r.sound(lane).slots.rec[0].effect;
    r.tp.playing = effect != core::unit::LaneStutter && effect != core::unit::LaneVoiceTune;
    if (!r.tp.playing) r.sv.sweepNow = 0.0f;
    if (r.sound(lane).slots.rec[0].effect == core::unit::LaneLamp) r.sound(lane).slots.rec[0].v[2] = 0;
    // a runner on its way to a knob, or a sinking hill, takes many pictures
    for (int i = 0; before && i < 400; ++i) f.pass(Film::kFrameMs), f.look();
    f.pass(20000);
    f.look();
    f.pass(500);
    f.look();
    const bool rests = f.now == f.was, ok = rests && still * 100 <= (kFrames - kFirst) * kStillest && worst <= most;
    printf(
        "%s %-22s %3d of %d frames stand still, at most %4d art pixels jump (frame %d; %d over half of the %d allowed), %s\n",
        ok ? "    " : "FAIL", name, still, kFrames - kFirst, worst, at, over, most,
        rests ? "then rests" : "never rests");
    return ok ? 0 : 1;
}
// of 40,000. Sweep: a filter's envelope, a short sample. Fling: an LFO or LISTEN from end to end; a steep edge counts
// at its whole height
constexpr int kMostJump = 250, kMostSweep = 700, kMostFling = 2400;

int alive(const Case& c) {
    Rig r;
    r.engine(c.engine, c.key, 0);
    for (const auto& [i, v] : c.set) r.sound(3).params[i] = (int16_t)v;
    return moves(c.name, r, 3, c.engine == core::unit::Prism && c.key == Key::Flt2 ? kMostSweep : kMostJump);
}
// The scene crosses over (gfx::Swap): neither at once nor late.
struct ListKnob {
    const char* name;
    core::UnitId engine;
    Key key;
    int right, param, knob;
};
constexpr ListKnob kLists[] = {
    {"METAL SET", core::unit::Metal, Key::Flt1, 0, engines::metal::SET, 0},
    {"MODAL MATERIAL", core::unit::Modal, Key::Flt2, 0, engines::modal::MATERIAL, 4},
    {"BOW HAND", core::unit::Bow, Key::Flt1, 0, engines::bow::HAND, 0},
    {"PRISM TYPE", core::unit::Prism, Key::Flt2, 0, px::FTYPE, 4},
    {"PRISM filter 2 TYPE", core::unit::Prism, Key::Flt2, 2, px::F2_TYPE, 4},
};
int goesOver(const ListKnob& k) {
    constexpr int kPictures = 9;
    Rig r;
    r.engine(k.engine, k.key, k.right);
    int16_t& v = r.sound(3).params[k.param];
    v = 0;
    if (k.engine == core::unit::Prism) r.sound(3).params[px::CUTOFF] = 500;
    Film f{r, 3, {}, {}, {}};
    int fails = 0;
    for (int click = 0;; ++click) {
        f.pass(2000);
        f.look();
        f.look();
        std::vector<uint8_t> film[kPictures], from = f.now;
        const int had = v;
        r.ui->turn(r.ui->placeOfKnob(k.knob), 1);
        if (v == had) {
            fails += !click;
            break;
        }
        int moved = 0;
        for (auto& picture : film) {
            f.pass(Film::kFrameMs);
            f.look();
            moved += f.now != f.was;
            picture = f.now;
        }
        f.pass(2000);
        f.look();
        const auto way = [&](const std::vector<uint8_t>& picture) {   // in a hundred: 0 `from`, 100 where it ends
            int64_t off = 0, left = 0;
            for (size_t i = 0; i < picture.size(); ++i)
                off += abs(picture[i] - from[i]), left += abs(picture[i] - f.now[i]);
            return (int)(100 * off / (off + left + 1));
        };
        const int first = way(film[0]), sixth = way(film[5]);
        const bool ok = film[0] != from && moved >= kPictures - 2 && first < 60 && sixth > 60;
        printf("%s %-20s click %d: %d of %d pictures move, the first is %d%% of the way, the sixth %d%%\n",
               ok ? "    " : "FAIL", k.name, click + 1, moved, kPictures, first, sixth);
        fails += !ok;
    }
    return fails;
}
const char* samplerName(int page) {
    return page == PG_SMP ? "SAMPLER sample"
        : page == PG_SFLT ? "SAMPLER filter"
        : page == PG_SAMP ? "SAMPLER amp"
                          : "SAMPLER grit";
}
constexpr int kSamplerPages[] = {PG_SMP, PG_SFLT, PG_SAMP, PG_GRIT};
void worn(Rig& r) {
    static constexpr int16_t kSome[] = {8, 40, 90, 40, 40, 40, 40, 100};
    memcpy(r.page(7, lanePageIndex(PG_GRIT)), kSome, sizeof kSome);
}
int aliveSampler(int page) {
    Rig r;
    r.ui->layerDown(7);
    r.ui->layerUp(7);
    r.soundPage(page);
    r.sv.now += 1500;
    if (page == PG_GRIT) worn(r);
    return moves(samplerName(page), r, 7, page == PG_SFLT ? kMostJump : kMostSweep);
}
void colourUp(Rig& r, bool open) {
    r.engine(core::unit::Fm, Key::Grit, 0);
    int16_t* c = r.sound(3).colour;
    if (!open) c[cl::FILTER] = -400;
    c[cl::RESO] = 300;
    c[cl::ENV] = 400;
    c[cl::ENV_DECAY] = 400;
    c[cl::DRIVE] = 300;
    c[cl::DELAY] = 500;
    c[cl::REVERB] = 500;
    c[cl::DRIFT] = 300;
    c[cl::DUCK] = 500;
    r.pj->fx.comp[kFxDuckSource] = 0;
}
int aliveColour(bool open) {
    Rig r;
    colourUp(r, open);
    return moves(open ? "COLOUR, FILTER open" : "COLOUR", r, 3, kMostSweep, [&](int i) {
        if (i % 15 == 0) r.tp.hitAtMs[0] = r.sv.now;
    });
}
int walkColour(int knob) {
    const uint8_t p = cl::kPage.knob[knob];
    if (p == engines::kNoParam || p == cl::ENV_DECAY) return 0;   // a pace: seen in time
    Rig r;
    colourUp(r, p == cl::RESO || p == cl::ENV);   // these two show what waits, too
    return climb(r, "COLOUR", cl::kParamDefs[p].name, knob, r.sound(3).colour[p], cl::kParamDefs[p].lo,
                 cl::kParamDefs[p].hi, false);
}
// The last knob is the lane's send.
struct MixPage {
    const char* name;
    int page, effect, model;
};
constexpr MixPage kMixPages[] = {
    {"MIX filter", MixPages::Filter, FX_PUNCH, 0}, {"MIX repeat", MixPages::Filter, FX_PUNCH, 1},
    {"MIX tape", MixPages::Filter, FX_PUNCH, 2},   {"MIX eq", MixPages::Eq, FX_PUNCH, 0},
    {"MIX comp", MixPages::Comp, FX_COMP, 0},      {"MIX pump", MixPages::Pump, FX_COMP, 0},
    {"MIX delay", MixPages::SendA, FX_DELAY, 0},   {"MIX reverb", MixPages::SendB, FX_REVERB, 0},
    {"MIX chorus", MixPages::SendA, FX_CHORUS, 0},
};
void mixUp(Rig& r, const MixPage& m) {
    r.ui->layerDown(3);
    r.ui->layerUp(3);
    if (m.effect == FX_PUNCH) r.pj->fx.punch[kPunchModel] = (int16_t)m.model, r.pj->fx.punch[kPunchAmount] = 20;
    if (m.effect == FX_CHORUS) r.pj->fx.slots[0] = SLOT_CHORUS;
    if (m.effect == FX_DELAY || m.effect == FX_REVERB) setFxModel(r.pj->fx, m.effect, m.model);
    if (m.effect == FX_COMP) {   // every lane pushed by the first, and by any other
        const int16_t comp[] = {1, 20, 3, 20, 40, 0, 100};
        memcpy(r.pj->fx.comp, comp, sizeof(comp));
        for (int l = 0; l < cap::kLanes; ++l) r.sound(l).colour[cl::DUCK] = 800;
    }
    r.mixPage(m.page);
    static uint32_t later = 0;   // COMP and PUMP glide from what they last showed: no two songs at the same time
    r.sv.now += later += 60000;
}
int heardOn(const MixPage& m) { return m.page == MixPages::Pump ? 0 : 3; }   // PUMP's lane pushes
int aliveMix(const MixPage& m) {
    Rig r;
    mixUp(r, m);
    constexpr int kMostLake = 300;   // five echoes at once come up out of the lake
    const bool flung = m.effect == FX_COMP || m.page == MixPages::Eq;
    // a hit throws the apples and flares the sun; a glide goes on picture by picture
    return moves(m.name, r, heardOn(m),
                 flung                      ? kMostFling
                     : m.effect == FX_PUNCH ? kMostSweep
                     : m.effect == FX_DELAY ? kMostLake
                                            : kMostJump,
                 flung ? [](int) {} : std::function<void(int)>{});
}
// The same moment of the same three hits. `stops`: how many must differ where it goes by lengths (0: nearly all).
// `pictures` after the hit
int walkHeard(const char* page, const char* name, int lane, int step, int most, int stops, bool glides,
              const std::function<void(Rig&, int)>& set, float ringsMs = Film::kDrumMs, int pictures = 12) {
    std::vector<uint16_t> was, now;
    int looks = 0, still = 0, first = 0, last = 0;
    for (int v = 0;; v += step) {
        Rig r;
        set(r, std::min(v, most));
        Film f{r, lane, {}, {}, {}};
        f.ringsMs = ringsMs;
        for (int i = 0; i < 2; ++i) f.hit(), f.pass(350);
        f.hit();
        if (glides)
            for (int i = 0; i < pictures; ++i) f.pass(Film::kFrameMs), scene(r, now);
        else f.pass(350);
        scene(r, now);
        if (v) {
            ++looks;
            last = now == was;
            still += last;
            if (looks == 1) first = last;
        }
        was.swap(now);
        if (v >= most) break;
    }
    const bool good =
        stops ? looks - still >= stops : looks > 0 && !first && !last && still * 100 <= looks * kStillPercent;
    printf("%s %-14s %-10s %3d steps, %3d leave the scene as it was%s%s\n", good ? "    " : "FAIL", page, name, looks,
           still, first ? ", the first one" : "", last ? ", the last one" : "");
    return good ? 0 : 1;
}
int walkMix(const MixPage& m, int knob) {
    Rig r;
    mixUp(r, m);
    Bind b[cap::kPageKnobs] = {};
    r.ui->mixPages().bindings(b);
    const bool glides = m.effect == FX_COMP;
    if (b[knob].id == B::Table && b[knob].arg == (int)BD::LanePump)
        return walkHeard(m.name, "PUMP", heardOn(m), 125, 1000, 0, glides, [&](Rig& at, int v) {
            mixUp(at, m);
            at.sound(3).colour[cl::DUCK] = (int16_t)v;
        });
    // TIME goes through two values: mix_pages turns it
    if (b[knob].id != FxMode::FxParam && b[knob].id != MixerMode::MixComp) return 0;
    constexpr int kCompMix = 6;   // app/FxParams.cpp kComp
    const int at = b[knob].id == MixerMode::MixComp ? kCompMix : FxMode::indexOf(b[knob].arg);
    const FxParamDef& d = fxDef(m.effect, at);
    const bool byLength = m.effect == FX_PUNCH && m.model;   // these go by lengths
    const bool quick = m.effect == FX_COMP && at == kFxDuckAttack;   // its first steps are shorter than a picture
    return walkHeard(
        m.name, d.name, heardOn(m), d.list ? 1 : 8, fxMax(d),
        byLength    ? fx::FxRepeat::STOPS - 1
            : quick ? 14
                    : 0,
        glides, [&](Rig& to, int v) {
            mixUp(to, m);
            if (at == kPunchGritMix && m.effect == FX_PUNCH) to.pj->fx.punch[kPunchDrive] = 100;
            if (m.page == MixPages::Eq)
                to.pj->fx.punch[at == kPunchHighFreq ? kPunchHigh : at == kPunchLowFreq ? kPunchLow : at] = 127;
            fxValues(to.pj->fx, m.effect, 3)[at] = (int16_t)v;
        });
}

void slotUp(Rig& r, const fx::lane::EffectDesc& d, int model) {
    r.ui->layerDown(3);
    r.ui->layerUp(3);
    r.holds(3, 0, d.id);
    int16_t* const v = r.sound(3).slots.rec[0].v;
    v[fx::lane::MODEL] = (int16_t)model;
    v[fx::lane::WET] = 700;
    if (d.id == core::unit::LaneVoiceTune) v[5] = 3;   // HARMONY on: LEVEL and WIDTH are the other voices'
    r.key(Key::ModK);
    r.sv.now += 1500;
}
std::string slotName(const fx::lane::EffectDesc& d, int model) {
    return std::string("FX ") + d.name + " " + d.params[fx::lane::MODEL].list[model];
}
// Pictures that are the lane's sound and glide to it.
bool isTheSound(const fx::lane::EffectDesc& d) {
    return d.id == core::unit::LaneCrush || d.id == core::unit::LaneAmp || d.id == core::unit::LanePhaser ||
        d.id == core::unit::LaneStutter || d.id == core::unit::LaneResonator || d.id == core::unit::LaneShortwave ||
        d.id == core::unit::LaneVoiceTune;
}
// ... and whose knobs glide
bool glidesTo(const fx::lane::EffectDesc& d) {
    return isTheSound(d) || d.id == core::unit::LaneBadLine || d.id == core::unit::LaneIce ||
        d.id == core::unit::LaneLamp || d.id == core::unit::LaneCrease || d.id == core::unit::LaneSinger;
}
// it sings with a tune, not with a drum
float rings(const fx::lane::EffectDesc& d) {
    return isTheSound(d) || d.id == core::unit::LaneSinger ? Film::kNoteMs : Film::kDrumMs;
}
int aliveSlot(const fx::lane::EffectDesc& d, int model) {
    Rig r;
    slotUp(r, d, model);
    return moves(slotName(d, model).c_str(), r, 3, isTheSound(d) ? kMostFling : kMostSweep,
                 glidesTo(d) ? [](int) {} : std::function<void(int)>{}, nullptr, rings(d));
}
int walkSlot(const fx::lane::EffectDesc& d, int model, int knob) {
    const int at = d.pages[model][knob];
    if (at == fx::lane::kNoValue) return 0;
    const core::ParamDef& p = d.params[at];
    const bool list = p.show == core::Display::List;
    const bool sizes = d.id == core::unit::LaneVoiceTune && p.name == std::string("MOUTH");   // Milo's three
    // heard after a short sound, and soon
    const bool holds = d.id == core::unit::LaneSinger && p.name == std::string("HOLD");
    return walkHeard(
        slotName(d, model).c_str(), p.name, 3, list ? 1 : (p.hi - p.lo) / 8, p.hi - p.lo, sizes ? 2 : 0, glidesTo(d),
        [&](Rig& r, int v) {
            slotUp(r, d, model);
            r.sound(3).slots.rec[0].v[at] = (int16_t)(p.lo + v);
            if (d.id == core::unit::LaneResonator && at == fx::lane::kOwn)
                r.sv.sweepNow = (float)v / (float)(p.hi - p.lo);
        },
        holds ? 30.0f : rings(d), holds ? 3 : 12);
}

// The knobs stand still while an envelope, LISTEN, a take, a card or a pedal moves the sound.
struct Moving {
    const char* name;
    core::UnitId engine;
    Key key;
    std::initializer_list<std::pair<int, int>> set;   // over the engine's defaults
    int off;   // 0 when nothing moves it (-1: `listen` or `take`)
    int listen = -1;   // the point that goes by the hit
    int take = -1, from = 0, to = 0;   // there and back in 16ths
};
const Moving kMovers[] = {
    {"PRISM ENV>TIMBRE",
     core::unit::Prism,
     Key::Flt1,
     {{px::ENV_TIMB, 600}, {px::TIMBRE, 100}, {px::FDECAY, 600}},
     px::ENV_TIMB},
    {"PRISM LISTEN", core::unit::Prism, Key::Flt2, {{px::CUTOFF, 400}}, -1, 2},
    {"FM LISTEN", core::unit::Fm, Key::Flt1, {}, -1, 0},
    {"DRUM LISTEN", core::unit::Drum, Key::Flt1, {}, -1, 0},
    {"STRING LISTEN", core::unit::String, Key::Flt1, {}, -1, 1},
    {"METAL LISTEN", core::unit::Metal, Key::Flt2, {}, -1, 1},
    {"MODAL LISTEN", core::unit::Modal, Key::Flt1, {}, -1, 1},
    {"GRAIN LISTEN", core::unit::Grain, Key::Flt1, {}, -1, 0},
    {"PRISM take", core::unit::Prism, Key::Flt2, {}, -1, -1, px::CUTOFF, 200, 800},
    {"FM take", core::unit::Fm, Key::Flt1, {}, -1, -1, engines::fm::INDEX, 100, 900},
};
int moved(const Moving& m) {
    std::vector<std::vector<uint8_t>> films[2];
    int fails = 0;
    for (int on = 0; on < 2; ++on) {
        Rig r;
        r.engine(m.engine, m.key, 0);
        Sound& s = r.sound(3);
        for (const auto& [i, v] : m.set) s.params[i] = (int16_t)(!on && i == m.off ? 0 : v);
        if (m.listen >= 0) s.movers[m.listen] = moverOn(MSRC_VEL, (uint8_t)m.listen, on ? 1000 : 0, MFOL_PER_HIT);
        if (m.take >= 0) s.params[m.take] = (int16_t)m.from;
        const auto drive = [&](int i) {
            if (!on) return;
            if (m.listen >= 0) r.sv.listenNow[m.listen] = i / 60 & 1 ? 0.45f : 0.1f;
            if (m.take >= 0 && i % 4 == 0) {
                const int at = i % 80 < 40 ? i % 40 : 40 - i % 40;
                s.params[m.take] = (int16_t)(m.from + (m.to - m.from) * at / 40);
            }
        };
        if (on)
            fails = moves(m.name, r, 3,
                          m.engine == core::unit::Prism || m.engine == core::unit::Grain ? kMostFling : kMostSweep,
                          drive, &films[on]);
        else {
            Film f{r, 3, {}, {}, {}};
            for (int i = 0; i < 150; ++i) {   // the same hits as moves()
                const int beat = i % 60;
                if (beat == 0 || beat == 22 || beat == 37) f.hit();
                if (beat == 14 || beat == 52) r.sv.active[3] = 0;
                f.pass(Film::kFrameMs);
                f.look();
                films[on].push_back(f.now);
            }
        }
    }
    int other = 0;
    for (size_t i = 0; i < films[0].size(); ++i) other += films[0][i] != films[1][i];
    const bool shows = other * 3 > (int)films[0].size();
    if (!shows) printf("FAIL %s: only %d of %zu pictures show it\n", m.name, other, films[0].size());
    return fails + !shows;
}

int walk(const Case& c, int knob) {
    Rig r;
    r.engine(c.engine, c.key, 0);
    int n = 0, at = 0;
    const core::ParamDef* defs = engines::paramsOf(c.engine, &n);
    const engines::PageDef* pages = enginePages(c.engine, &n);
    while (at < n && pages[at].group != (c.key == Key::Flt1 ? engines::Group::Excite : engines::Group::Body)) ++at;
    const uint8_t p = pages[at].knob[knob];
    // a bank's wave is on the card
    if (p == engines::kNoParam || (c.engine == core::unit::Prism && p == px::BANK)) return 0;
    Sound& s = r.sound(3);
    for (const auto& [i, v] : c.set) s.params[i] = (int16_t)v;
    return climb(r, c.name, defs[p].name, knob, s.params[p], defs[p].lo, defs[p].hi,
                 defs[p].show == core::Display::Sample);
}

Rig& cutting(Rig& r, int page) {
    r.ui->layerDown(7);
    r.ui->layerUp(7);
    int16_t* const smp = r.page(7, lanePageIndex(PG_SMP));
    if (page == PG_LOOP) {
        smp[1] = 20;
        smp[2] = 100;
        smp[3] = 2;
        r.page(7, lanePageIndex(PG_LOOP))[LP_XFADE] = 30;
    } else {
        r.page(7, lanePageIndex(PG_SLC))[SLC_MODE] = SLICE_STEP;
        r.page(7, lanePageIndex(PG_SLC))[SLC_GRID] = 2;
    }
    r.soundPage(page);
    for (int i = 0; i < 300; ++i) {
        r.sv.now += 11;
        r.ui->tick();
    }   // it cuts when the hand has rested
    return r;
}
int aliveCut(int page) {
    Rig r;
    cutting(r, page);
    return moves(page == PG_LOOP ? "SAMPLER loop" : "SAMPLER slice", r, 7, kMostFling,
                 [&](int i) { r.tp.hitSlice[7] = (uint8_t)(i / 60 * 3 + (i % 60 >= 22) + (i % 60 >= 37 ? 0x82 : 0)); });
}
int walkSlice(int knob) {
    const ParamDef& d = pageDef(PG_SLC).p[knob];
    Rig r;
    cutting(r, PG_SLC);
    r.tp.playing = 1;
    if (knob == SLC_SENS) r.page(7, lanePageIndex(PG_SLC))[SLC_GRID] = 0;
    if (knob == SLC_FIT || knob == SLC_BEATS) r.page(7, lanePageIndex(PG_SLC))[SLC_BEATS] = 0;
    return climb(r, "SAMPLER slice", d.name, knob, r.page(7, lanePageIndex(PG_SLC))[knob], d.min, d.max,
                 d.list || knob == SLC_SLICE);
}

int walkSampler(int page, int knob) {
    const PageKnob at = pageKnob(page, knob);
    const ParamDef& d = pageDef(at.page).p[at.param];
    Rig r;
    r.ui->layerDown(7);
    r.ui->layerUp(7);
    r.soundPage(page);
    r.sv.now += 1500;
    if (page == PG_GRIT) worn(r);
    if (page == PG_SFLT) r.page(7, lanePageIndex(PG_SFLT))[1] = 70;   // CUTOFF where ENV AMT can throw it up
    const bool down = d.unit == Unit::Bits || d.unit == Unit::Rate;   // up is grittier: fewer bits, a lower rate
    return climb(r, samplerName(page), d.name, knob, r.page(7, lanePageIndex(at.page))[at.param], down ? d.max : d.min,
                 // SAMPLE stays in its folder
                 down                         ? d.min
                     : d.unit == Unit::Sample ? r.ui->samples().count - 1
                                              : d.max,
                 d.unit == Unit::Sample || d.list);
}

// Low, a third and high of a knob are three pictures. Words, from kWords down, don't count.
constexpr int kWords = 420;
struct Set {
    int param, value;
};
struct Page {
    const char* name;
    core::UnitId engine;
    Key key;
    int face;
    std::initializer_list<Set> set;
};
const Page kBehind[] = {
    {"DRUM more",
     core::unit::Drum,
     Key::Flt1,
     1,
     {{dr::A_BEND, 200},
      {dr::B_SRC, dr::kSine},
      {dr::B_TUNE, 500},
      {dr::B_BEND, 200},
      {dr::B_LEVEL, 600},
      {dr::B_DECAY, 200}}},
    {"PRISM osc 2", core::unit::Prism, Key::Flt1, 1, {{px::O2_LEVEL, 700}, {px::SUB, 500}}},
    {"PRISM voice",
     core::unit::Prism,
     Key::Flt1,
     2,
     {{px::MODEL, px::kWavetable}, {px::STACK, 3}, {px::STACK_DET, 300}, {px::STACK_MIX, 500}, {px::SUB, 500}}},
    {"PRISM amp", core::unit::Prism, Key::Flt2, 1, {{px::ATTACK, 300}}},
    {"DRUM amp", core::unit::Drum, Key::Flt2, 1, {{dr::ATTACK, 60}, {dr::SUSTAIN, 500}, {dr::RELEASE, 300}}},
    {"METAL amp",
     core::unit::Metal,
     Key::Flt2,
     1,
     {{engines::metal::ATTACK, 60}, {engines::metal::SUSTAIN, 500}, {engines::metal::RELEASE, 300}}},
    {"MODAL amp",
     core::unit::Modal,
     Key::Flt2,
     1,
     {{engines::modal::ATTACK, 60}, {engines::modal::SUSTAIN, 500}, {engines::modal::RELEASE, 300}}},
    {"STRING amp",
     core::unit::String,
     Key::Flt2,
     1,
     {{engines::string::ATTACK, 60}, {engines::string::SUSTAIN, 500}, {engines::string::RELEASE, 300}}},
    {"PRISM filter 2", core::unit::Prism, Key::Flt2, 2, {{px::F2_TYPE, 1}, {px::F2_ROUTE, 1}, {px::CUTOFF, 500}}},
    {"PRISM grit", core::unit::Prism, Key::Grit, 1, {{px::BITS, 5}}},
};
// a knob whose cause would hide another's, or whose 0 is only "off"
struct Alone {
    core::UnitId engine;
    int param;
    std::initializer_list<Set> set;
    int from = -1;
};
const Alone kAlone[] = {
    {core::unit::Prism, px::GATE, {{px::SUSTAIN, 0}}},
    {core::unit::Prism, px::STACK, {}, 1},
    {core::unit::Prism, px::BITS, {}, 1},
    {core::unit::Prism, px::RATE, {}, 1},
    {core::unit::Drum, dr::A_RES, {{dr::A_SRC, dr::kNoiseBp}}},
    {core::unit::Drum, dr::B_RES, {{dr::B_SRC, dr::kNoiseBp}}},
    {core::unit::Drum, dr::A_SPACE, {{dr::A_SHAPE, dr::kMulti}}},
    {core::unit::Drum, dr::B_SPACE, {{dr::B_SHAPE, dr::kMulti}}},
};

int aliveBehind(const Page& p) {
    Rig r;
    r.engine(p.engine, p.key, p.face);
    for (const Set& c : p.set) r.sound(3).params[c.param] = (int16_t)c.value;
    return moves(p.name, r, 3, kMostSweep);
}
int behind(const Page& p, int knob) {
    int n = 0, np = 0;
    const core::ParamDef* defs = engines::paramsOf(p.engine, &n);
    const engines::PageDef* pages = enginePages(p.engine, &np);
    std::vector<uint16_t> seen[3];
    int kinds = 0, want = 3;
    const char* param = "";
    for (int i = 0; i < 3; ++i) {
        Rig r;
        r.engine(p.engine, p.key, p.face);
        const uint8_t at = pages[enginePageOf(r.ui->page())].knob[knob];
        // a bank's wave is on the card
        if (at == engines::kNoParam || (p.engine == core::unit::Prism && at == px::O2_BANK)) return 0;
        int lo = defs[at].lo;
        const int hi = defs[at].hi;
        param = defs[at].name;
        if (hi - lo < 2) want = 2;
        Sound& s = r.sound(3);
        for (const Set& c : p.set) s.params[c.param] = (int16_t)c.value;
        for (const Alone& a : kAlone)
            if (a.engine == p.engine && a.param == at) {
                for (const Set& c : a.set) s.params[c.param] = (int16_t)c.value;
                if (a.from >= 0) lo = a.from;
            }
        s.params[at] = (int16_t)(i == 0 ? lo : i == 1 ? lo + (hi - lo + 2) / 3 : hi);
        scene(r, seen[i]);
        seen[i].resize((size_t)(kWords - kFrom) * gfx::kWidth);
        bool fresh = true;
        for (int j = 0; j < i; ++j) fresh = fresh && seen[i] != seen[j];
        kinds += fresh;
    }
    printf("%s %-14s %-10s %d pictures of %d\n", kinds >= want ? "    " : "FAIL", p.name, param, kinds, want);
    return kinds >= want ? 0 : 1;
}

enum class Walk { Mix, Gold, Home, Notes };   // the knob key held
int walkPage(Walk page, int knob) {
    const bool home = page == Walk::Home;
    const int kLeast = home && (knob == 4 || knob == 6) ? 90 : 150;
    // ROOT: two octaves on, only the rail's name is another
    const int kQuarters = page == Walk::Notes && knob == 1 ? 3 : 4;
    Rig r;
    makeDemo(*r.pj);
    const int me = page == Walk::Mix && knob == 2 ? 0 : 6;
    r.ui->layerDown(me);
    r.ui->layerUp(me);
    const bool mix = page == Walk::Mix || page == Walk::Gold;
    if (mix && page != Walk::Gold) r.key(Key::Mixer);
    // the demo keeps PUMP's DEPTH down until its third Ground
    if (mix) r.pj->fx.comp[kFxDuckDepth] = fxMax(fxDef(FX_COMP, kFxDuckDepth));
    if (page == Walk::Gold) r.shiftKey(Key::Mixer);
    if (page == Walk::Notes) {
        LaneHead& h = r.pj->grounds[0].lanes[6];
        setSource(h, SRC_STEPS);
        h.root = 60;
        h.len = 16;
        h.pitch = (uint8_t)(knob == 1 ? Follow::Free : Follow::Key);
        r.key(Key::Osc2);
    }
    r.tp.playing = 1;
    for (int i = 0; i < kSounds; ++i) r.sv.laneNow[i] = 0.1f + 0.03f * (float)i;
    if (mix) r.sv.laneNow[me] = 0.5f;   // peaks at half of full scale
    r.sv.now += 1500;
    Cell c[8];
    const auto bar = [&] {   // some have none
        const Ground& g = r.pj->grounds[0];
        r.ui->cells(c);
        if (c[knob].bar >= 0.0f || mix) return c[knob].bar;
        return page == Walk::Notes ? (float)g.lanes[6].root / 128.0f
            : knob == 1            ? (float)swingOf(*r.pj, g) / (float)lim::kSwing.hi
            : knob == 2            ? (float)g.rest / (float)EN_PEAK
                                   : (float)g.lanes[6].root / 128.0f;
    };
    bar();
    const std::string name = c[knob].label.c_str();
    if (c[knob].dis) {
        printf("FAIL %s does nothing\n", name.c_str());
        return 1;
    }
    for (int i = 0; i < kMostClicks; ++i) r.ui->turn(knob, -1);
    Film f{r, 6, {}, {}, {}};
    r.tp.energy = r.pj->grounds[0].rest;   // the sequencer's to say
    r.sv.now += 2500;
    r.ui->tick();
    f.look();
    std::vector<uint8_t> quarter = f.now;
    std::vector<uint16_t> was = f.px;
    int clicks = 0, still = 0, least = kLeast * 100, next = 1;
    const float from = bar();
    float at = from;
    for (; clicks < kMostClicks; ++clicks) {
        r.ui->turn(knob, 1);
        r.tp.energy = r.pj->grounds[0].rest;
        // 0.1 dB: what comes out follows its fader
        if (!mix) r.sv.laneNow[6] = 0.3f * powf(10.0f, (float)r.sound(6).colour[engines::colour::LEVEL] / 200.0f);
        for (int i = 0; i < 2; ++i) {
            r.sv.now += 1250;
            r.ui->tick();
            r.ui->settle();
        }
        if (bar() == at) break;
        at = bar();
        if (mix && name.compare(0, 4, "PUMP") == 0) {
            r.tp.hitAtMs[r.pj->fx.comp[kFxDuckSource]] = r.sv.now;
            r.sv.now += 120;
            r.ui->tick();
        }
        if (name == "PUMP LENGTH") {   // its turn sends the sun up once: how low it is later is how long it takes
            r.ui->turn(knob, 1);
            f.look();
            r.ui->turn(knob, -1);
            r.sv.now += 33;
            f.look();
            r.sv.now += 250;
            r.ui->tick();
        }
        f.look();
        still += f.px == was;
        was = f.px;
        if ((at - from) * kQuarters < (float)next - 0.001f) continue;
        ++next;
        int n = 0;
        for (size_t i = 0; i < f.now.size(); i += 3)
            n += abs(f.now[i] - quarter[i]) + abs(f.now[i + 1] - quarter[i + 1]) + abs(f.now[i + 2] - quarter[i + 2]) >
                24;
        least = n < least ? n : least;
        quarter = f.now;
    }
    const int quarters = (int)((at - from) * kQuarters + 0.001f);
    const bool ok = clicks > 0 && quarters && next - 1 == (clicks < quarters ? clicks : quarters) &&
        still * 100 <= clicks * kStillPercent && least >= kLeast;
    printf("%s %s %-10s %3d clicks, %3d leave the picture as it was; the least a quarter changes: %d art pixels\n",
           ok ? "    " : "FAIL",
           home                     ? "HOME"
               : page == Walk::Mix  ? "MIX "
               : page == Walk::Gold ? "MIX, gold"
                                    : "NOTES",
           name.c_str(), clicks, still, least);
    return ok ? 0 : 1;
}

int homeRuns() {
    int moved[2] = {};
    for (const int fast : {0, 1}) {
        Rig r;
        makeDemo(*r.pj);
        const auto ember = [&] {   // the middle of the brightest embers
            constexpr int kBed = 84, kNear = 2;   // their floor, and how much less red still counts
            static std::vector<uint16_t> px;
            scene(r, px);
            int top = 0, n = 0, sum = 0;
            const size_t bed = (size_t)(kBed - kFrom) * gfx::kWidth;
            constexpr size_t kEmbersX = 232;
            for (size_t i = 0; i < bed; ++i)
                if (i % gfx::kWidth >= kEmbersX) top = std::max(top, px[i] >> 11);
            for (size_t i = 0; i < bed; ++i)
                if (i % gfx::kWidth >= kEmbersX && (px[i] >> 11) >= top - kNear) ++n, sum += (int)(i % gfx::kWidth);
            return sum / n;
        };
        r.pj->bpm = r.pj->grounds[0].bpm = fast ? 160 : 60;
        r.tp.playing = 1;
        r.tp.shownStep = 4;
        r.ui->tick();
        const int from = ember();
        r.sv.now += 90;   // less than a step of either
        r.ui->tick();
        moved[fast] = ember() - from;
    }
    const bool ok = moved[0] > 0 && moved[1] > moved[0];
    printf("%s HOME TEMPO: in 90 ms the flare goes %d pixels at 60 BPM, %d at 160\n", ok ? "    " : "FAIL", moved[0],
           moved[1]);
    return ok ? 0 : 1;
}

int homeLoop() {
    const auto page = [](bool sync, bool step) {
        Rig r;
        makeNewProject(*r.pj);
        r.pj->sounds[3].engine = core::unit::Sampler;
        r.pj->sounds[3].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = sync ? SLICE_SYNC : SLICE_OFF;
        laneed::laneEd(*r.pj, 0, 3).st[4].ov = step;
        std::vector<uint16_t> px;
        r.ui->tick();
        scene(r, px);
        return px;
    };
    const auto inks = [](const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
        int n = 0;
        for (size_t i = 0; i < a.size(); ++i) n += a[i] != b[i];
        return n;
    };
    const int shows = inks(page(true, false), page(false, false)), hollow = inks(page(true, true), page(true, false)),
              filled = inks(page(false, true), page(false, false));
    const bool ok = shows && hollow && hollow < filled;
    printf("%s HOME draws a loop in SYNC: %d pixels say so; a step under it %d, one that sounds %d\n",
           ok ? "    " : "FAIL", shows, hollow, filled);
    return ok ? 0 : 1;
}

}   // namespace

// One click, a fast run, a run the other way, at 30 pictures a second. 1.0 is all of the lean.
int leansWithoutAJump() {
    gfx::TurnWay way;
    uint32_t at = 0;
    float was = 0.0f, most = 0.0f, one = 0.0f, up = 0.0f, down = 0.0f;
    for (uint32_t now = 1000; now < 4000; ++now) {
        const bool click = now == 1000 || (now >= 2000 && now < 3000 && now % 16 == 0);
        if (click) {
            way = {now < 2500 ? 1 : -1, gfx::tiltOf(now - at, way)};
            at = now;
        }
        if (now % 33) continue;
        const float lean = gfx::tiltOf(now - at, way), step = fabsf(lean - was);
        was = lean;
        if (now < 2000 && step > one) one = step;
        if (step > most) most = step;
        if (lean > up) up = lean;
        if (lean < down) down = lean;
    }
    // A late picture may never show more than the whole lean.
    bool within = true;
    for (const float from : {-1.0f, 0.0f, 1.0f})
        for (uint32_t ms = 0; ms < 1000; ++ms)
            within = within && fabsf(gfx::tiltOf(ms, {1, from})) <= 1.0f &&
                (ms || fabsf(gfx::tiltOf(0, {1, from}) - from) < 1e-5f);
    const bool good =
        within && one > 0.1f && one < 0.4f && most < 0.9f && up > 0.75f && down < -0.75f && fabsf(was) < 0.01f;
    if (!good)
        printf("FAIL a turn's lean: one click %.2f a picture, the most %.2f, up to %.2f and %.2f, %.2f at rest\n",
               (double)one, (double)most, (double)up, (double)down, (double)was);
    return !good;
}

// MOD's streamer never goes: wherever its mover rests, and with the picked mover at rest it hangs from one that flies.
int hangs() {
    constexpr int kAbove = 350, kWide = 15, kFar = 90;   // a row between the baskets and the ice; pixels; of 3 x 255
    const auto row = [](int flies, int pick, float out) {
        Rig r;
        for (Mover& m : r.pj->sounds[0].movers) m = {moverWave(audio::Wave::Sine), MTGT_FILTER, 0, 0, 0, 96, 0, 0, 0};
        r.key(Key::Amp);
        if (flies >= 0) r.pj->sounds[0].movers[flies].depth = 1000;
        r.ui->turn(4 + pick, 1);
        r.key(Key::Play);
        for (int f = 0; f < 90; ++f) {
            for (app::MoverNow& n : r.sv.moverNows) n.out = out;
            r.tp.shownStep = (int16_t)(f / 4 % cap::kStepsPerBar);
            r.sv.now += 33;
            r.ui->tick();
        }
        std::vector<uint16_t> px;
        scene(r, px);
        const auto from = px.begin() + (kAbove - kFrom) * gfx::kWidth;
        return std::vector<uint16_t>(from, from + gfx::kWidth);
    };
    const std::vector<uint16_t> bare = row(-1, 0, 0.0f);
    int bad = 0;
    for (int flies = 0; flies < cap::kMovers; ++flies)
        for (int pick = 0; pick < cap::kMovers; ++pick)
            for (const float out : {-1.0f, 0.0f, 1.0f}) {
                const std::vector<uint16_t> now = row(flies, pick, out);
                int wide = 0;
                for (int x = 0; x < gfx::kWidth; ++x) {
                    const int a = now[x], b = bare[x];
                    wide += 8 * abs((a >> 11) - (b >> 11)) + 4 * abs((a >> 5 & 63) - (b >> 5 & 63)) +
                            8 * abs((a & 31) - (b & 31)) >=
                        kFar;
                }
                if (wide >= kWide) continue;
                printf("FAIL MOD: mover %d flies at %.0f, %d picked: its streamer is %d px wide\n", flies + 1, out,
                       pick + 1, wide);
                ++bad;
            }
    return bad;
}

int main() {
    int fails = leansWithoutAJump();
    for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkPage(Walk::Mix, k) + walkPage(Walk::Gold, k);
    for (int k = 1; k < cap::kPageKnobs; ++k) fails += walkPage(Walk::Home, k);   // no still picture shows TEMPO
    for (const int k : {1, 2, 3}) fails += walkPage(Walk::Notes, k);   // ROOT, BASE, STRAY
    fails += homeRuns();
    fails += homeLoop();
    for (const Page& p : kBehind)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += behind(p, k);
    // those two are still pictures
    for (const Page& p : kBehind)
        if (!strstr(p.name, "mod") && !strstr(p.name, "filter 2")) fails += aliveBehind(p);
    for (const int page : {PG_LOOP, PG_SLC}) fails += aliveCut(page);
    for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkSlice(k);
    for (const Case& c : kCases) fails += alive(c);
    for (const ListKnob& k : kLists) fails += goesOver(k);
    for (const bool open : {false, true}) fails += aliveColour(open);
    for (const Moving& m : kMovers) fails += moved(m);
    fails += hangs();
    for (const int page : kSamplerPages) fails += aliveSampler(page);
    for (int m = 1; m < fx::kDelayModelCount; ++m) fails += aliveMix({"MIX delays", MixPages::SendA, FX_DELAY, m});
    for (int m = 1; m < fx::kReverbModelCount; ++m) fails += aliveMix({"MIX reverbs", MixPages::SendB, FX_REVERB, m});
    for (int i = 0; i < fx::lane::count(); ++i) {
        const fx::lane::EffectDesc& d = *fx::lane::at(i);
        for (int m = 0; m < d.nModels; ++m) {
            fails += aliveSlot(d, m);
            for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkSlot(d, m, k);
        }
    }
    for (const MixPage& m : kMixPages) {
        fails += aliveMix(m);
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkMix(m, k);
    }
    for (const Case& c : kCases)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walk(c, k);
    for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkColour(k);
    for (const int page : kSamplerPages)
        for (int k = 0; k < cap::kPageKnobs; ++k) fails += walkSampler(page, k);
    printf(
        fails
            ? "scenes: %d knob(s) the picture doesn't show (an effect's picture is a row of kPlaces in gfx/pages/SlotPage.cpp; an engine's, of gfx/scenes/Scenes.cpp)\n"
            : "scenes: every knob shows\n",
        fails);
    return fails ? 1 : 0;
}
