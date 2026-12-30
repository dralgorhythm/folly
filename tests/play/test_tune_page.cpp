// VOICE TUNE's page (gfx/scenes/HillTown.cpp) over the effect itself: a house stands at the note a voice is put on, it
// moves with a voice while PLAY is off, and it comes to rest. TUNE_FILM=file: every picture, 960 x 540 RGB565.
// TUNE_VOICE=file: somebody else sings, 44.1 kHz floats; TUNE_KNOBS="k=v ...": the effect's values, TUNE_BPM.
//   ctest --test-dir tests/build -R tune_page
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <vector>

#include "../app/ScreenStates.h"
#include "engines/Live.h"
#include "fx/lane/VoiceTune.h"

namespace {
constexpr int kRate = 44100, kBlock = 32, kLane = 6, kFrameMs = 33;
int checks = 0, fails = 0;
void ok(bool good, const char* what) {
    ++checks;
    if (!good) ++fails, printf("FAIL %s\n", what);
}

// A saw through two formants' worth of smoothing, with a slow vibrato
struct Singer {
    std::vector<float> own;   // TUNE_VOICE
    size_t at = 0;
    float note = 0, phase = 0, age = 0, soft = 0, loud = 0.6f;
    float next() {
        if (!own.empty()) return at < own.size() ? own[at++] : 0.0f;
        if (note <= 0) return soft *= 0.99f;
        age += 1.0f / kRate;
        const float hz = 440.0f * exp2f((note + 0.3f * sinf(age * 34.0f) - 69.0f) / 12.0f);
        phase += hz / kRate;
        phase -= floorf(phase);
        soft += 0.2f * ((phase - 0.5f) - soft);
        return loud * soft;
    }
};

struct Page {
    Rig r;
    const fx::lane::EffectDesc& d = *fx::lane::find(core::unit::LaneVoiceTune);
    alignas(8) uint8_t state[cap::kFxStateBytes] = {};
    std::vector<uint8_t> line = std::vector<uint8_t>(cap::kFxLineBytes);
    Singer singer;
    std::vector<uint16_t> px, was;
    FILE* film = nullptr;
    long samples = 0;
    int changed = 0;
    bool asked = false;   // the main loop draws only then

    Page() {
        r.lane(kLane) = r.lane(0);
        r.lane(kLane).under = SRC_STEPS;
        for (int s = 0; s < kMaxSteps; ++s) setStepOn(stepAt(r.pj->grounds[0], kLane, s), false);
        r.pj->key = 5, r.pj->scale = 1;   // F major
        const char* const bpm = getenv("TUNE_BPM");
        r.pj->bpm = r.pj->grounds[0].bpm = bpm ? (uint8_t)atoi(bpm) : 120;
        r.ui->layerDown(kLane);
        r.ui->layerUp(kLane);
        makeSound(r.sound(kLane), core::unit::Live, engines::paramsOf);
        r.holds(kLane, 0, core::unit::LaneVoiceTune);
        r.key(Key::ModK);
        d.start(state, line.data(), kRate);
        if (const char* f = getenv("TUNE_FILM")) film = fopen(f, "wb");
        r.sv.now += 3000;
        samples = (long)r.sv.now * kRate / 1000;
    }
    ~Page() {
        if (film) fclose(film);
    }
    int16_t* knobs() { return r.sound(kLane).slots.rec[0].v; }
    void block() {
        const Project& pj = *r.pj;
        d.set(state, knobs(), {(float)pj.bpm, (uint8_t)pj.key, (uint8_t)pj.scale});
        fx::lane::Place at;
        at.playing = r.tp.playing;
        d.place(state, at);
        float in[kBlock], out[2][kBlock];
        for (float& x : in) x = singer.next();
        d.process(state, line.data(), in, in, out[0], out[1], kBlock);
        if (r.seq) r.seq->process(kBlock, r.sv.now);
    }
    void look() {
        static uint8_t arena[gfx::kFrameArenaBytes];
        gfx::Canvas cv(arena, sizeof arena);
        for (int k = 0; k <= fx::lane::kTuneMay; ++k) r.sv.levelsNow[(size_t)k] = d.level(state, k);
        const uint32_t rev = r.ui->revision();
        r.ui->tick();
        asked = r.ui->revision() != rev;
        r.ui->settle();
        gfx::drawScreen(cv, *r.ui);
        ok(!cv.overflowed(), "the page fits its list");
        was.swap(px);
        px.resize((size_t)gfx::kWidth * gfx::kHeight);
        for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(px.data() + (size_t)y * gfx::kWidth, y, 20);
        if (film) fwrite(px.data(), 2, px.size(), film);
        changed = 0;
        for (size_t i = 0; i < px.size() && was.size() == px.size(); ++i) changed += px[i] != was[i];
    }
    void pass(int pictures) {
        for (int i = 0; i < pictures; ++i) {
            r.sv.now += kFrameMs;
            for (; samples < (long)r.sv.now * kRate / 1000; samples += kBlock) block();
            look();
        }
    }
    void sing(float note, int pictures) {
        singer.note = note;
        pass(pictures);
    }
    void play() {
        if (!r.seq) r.seq = new Sequencer(*r.pj, r.tp, r.sink);
        r.seq->setSampleRate(kRate);
        r.seq->setHitRing(&r.ring);
        r.sv.ring = &r.ring;
        r.sv.seq = r.seq;
        r.key(Key::Play);
    }
    // how many columns from x0 to x1 (art pixels) hold a ridge in the lane's colour at an art row
    int ridge(int row, int x0, int x1) const {
        int n = 0;
        const uint16_t c = gfx::rgb565(gfx::mix(gfx::mix(kPartHex[kLane], 0xec9c7c, 219), 0xfcc88c, 97));
        for (int x = x0; x < x1; ++x) n += px[(size_t)(row * 3 + 1) * gfx::kWidth + (size_t)x * 3 + 1] == c;
        return n;
    }
};
}   // namespace

int main() {
    Page p;
    ok(views::backdropOf(core::unit::HillTown) && views::backdropOf(core::unit::HillTown + gfx::kCast),
       "the town and who is in it");
    if (const char* const f = getenv("TUNE_VOICE")) {
        std::ifstream in(f, std::ios::binary);
        const std::vector<char> b(std::istreambuf_iterator<char>(in), {});
        p.singer.own.resize(b.size() / sizeof(float));
        memcpy(p.singer.own.data(), b.data(), p.singer.own.size() * sizeof(float));
        if (const char* k = getenv("TUNE_KNOBS"))
            for (int at, v, n; sscanf(k, "%d=%d%n", &at, &v, &n) == 2; k += n) p.knobs()[at] = (int16_t)v;
        p.look();
        p.play();
        p.pass((int)(p.singer.own.size() * 1000 / kRate / kFrameMs));
        p.r.key(Key::Stop);
        p.pass(90);
        return 0;
    }
    p.pass(60);
    p.pass(1);
    ok(p.changed == 0 && !p.asked, "nobody sings: it stands still, and is not drawn");
    const std::vector<uint16_t> empty = p.px;

    // PLAY is off, and somebody sings: a B, which F major hasn't, goes to the C or the A# next to it
    p.sing(58.4f, 20);
    int moved = 0;
    for (int i = 0; i < 10; ++i) p.pass(1), moved += p.changed > 0 && p.asked;
    ok(moved >= 9, "PLAY is off and it moves with the voice");
    // the hill goes to the first note, and that is its seventh semitone
    ok(p.ridge(120 - 7 * 5, 46, 286) > 20, "a house stands at the note the voice is put on");
    p.sing(0, 80);
    p.pass(1);
    ok(p.changed == 0 && !p.asked, "nobody sings any more: it comes to rest");

    // every knob shows on what was sung, though nothing sounds
    constexpr int kTunes = 2, kHarmony = 5, kEachSide = 3;   // LEVEL and WIDTH are the other voices'
    p.knobs()[kHarmony] = kEachSide;
    for (int k : {kTunes, 3, 4, kHarmony, 6, 7, 0}) {
        const core::ParamDef& def = p.d.params[k];
        const int knob = (int)(std::find(p.d.pages[0], p.d.pages[0] + cap::kPageKnobs, (uint8_t)k) - p.d.pages[0]);
        const int16_t own = p.knobs()[k];
        std::vector<uint16_t> at;
        for (const bool up : {false, true}) {
            // this lane has no steps, so THIS LANE is as SCALE: from CHORD to SCALE
            const int to = k == kTunes ? def.lo + !up : up ? def.hi : def.lo, by = to == def.hi ? 1 : -1;
            p.knobs()[k] = (int16_t)(to - by);
            p.r.ui->turn(knob, by);
            if (up) at = p.px;
            p.pass(30);
        }
        p.knobs()[k] = own;
        int n = 0;
        for (size_t i = 96 * gfx::kWidth; i < 444 * gfx::kWidth; ++i) n += p.px[i] != at[i];
        char what[60];
        snprintf(what, sizeof what, "%s shows with nothing playing (%d art pixels)", def.name, n / 9);
        ok(n / 9 >= 60, what);
    }
    p.pass(80);

    // four bars of a tune: the last bar's houses go before the voice comes to them
    p.play();
    static constexpr float kTune[] = {57.2f, 60.3f, 62.1f, 0, 64.8f, 62.2f, 0, 57.1f};
    int most = 0;
    for (int n = 0; n < 32; ++n) {
        p.singer.note = kTune[n % 8];
        for (int i = 0; i < 8; ++i) p.pass(1), most = std::max(most, p.changed / 9);
    }
    ok(most < 24000, "no picture changes a great part of the page");
    p.singer.note = 0;
    p.r.key(Key::Stop);
    p.pass(120);
    p.pass(1);
    ok(p.changed == 0, "after STOP it comes to rest");

    // a voice that hardly comes in, far under it and then well over it
    const auto asks = [&] {   // the word in the lane's colour, top right
        int n = 0;
        for (size_t y = 95; y < 115; ++y)
            for (size_t x = 780; x < 936; ++x) n += p.px[y * gfx::kWidth + x] == gfx::rgb565(kPartHex[kLane]);
        return n > 100;
    };
    ok(!asks(), "a voice that is loud enough is asked for nothing");
    p.singer.loud = 0.012f;
    p.sing(60.2f, 300);
    ok(asks(), "one that hardly comes in: NEEDS GAIN");
    p.sing(0, 60);
    ok(asks(), "and it stays while the singer reaches for the knob");
    p.r.pj->hears = 1;
    p.sing(60.2f, 5);
    ok(!asks(), "GAIN is the line input's: a lane that is heard has none");
    p.r.pj->hears = 0;
    p.singer.loud = 0.6f;
    p.sing(60.2f, 5);
    ok(!asks(), "loud enough again, the word goes");
    p.sing(0, 200);
    ok(!asks(), "and a rest does not bring it back");

    // a bar on another part of the hill, and STOP just after its bar line
    p.play();
    p.sing(71.0f, 2050 / kFrameMs);   // a bar is 2 s
    p.r.key(Key::Stop);
    p.sing(0, 60);
    int stands = 0;   // art pixels, dimmed as they are at rest
    for (size_t y = 120; y < 420; y += 3)
        for (size_t x = 138; x < 858; x += 3) stands += p.px[y * gfx::kWidth + x] != empty[y * gfx::kWidth + x];
    ok(stands > 3000, "STOP at a bar line: the last bar's houses stay");
    printf("tune page: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
