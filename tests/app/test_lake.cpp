// The evening lake the effects are shown on (gfx/scenes/Lake.h): its water goes on by whole bars and keeps what it carried, and a wave sends the display
// only its edges.
//
//   ctest --test-dir tests/build -R lake
//   tests/build/lake_test OUT_DIR      also writes the pictures, one a frame, every thing on the lake turned from end to end
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <string>
#include <vector>

#include "gfx/scenes/Lake.h"

namespace gfx { Waves gWaves; Columns gColumns; }

namespace {

using namespace gfx;
using art::kPx;
int gFails = 0;
void ok(bool good, const char* what) { if (!good) { printf("FAIL %s\n", what); ++gFails; } }

constexpr uint32_t kFrameMs = 33, kStart = 100000;
constexpr int kTileW = 32, kTileH = 20, kTx = kWidth / kTileW, kTy = kHeight / kTileH;
alignas(8) uint8_t gArena[kFrameArenaBytes];

// A bass that plays off the beat, and a kick on it: `at` ms, as loud as a lane's meter has them
float struck(uint32_t at, const uint32_t* when, int n, float fall) {
    float most = 0.0f;
    for (int i = 0; i < n; ++i) { const float v = expf(-(float)((at + 2000 - when[i]) % 2000) / fall); if (v > most) most = v; }
    return most;
}
constexpr uint32_t kBass[] = {125, 250, 375, 625, 875, 1125, 1250, 1375, 1625, 1875}, kKick[] = {0, 500, 1000, 1500};
float bass(uint32_t at) { return 0.5f * struck(at, kBass, 10, 130.0f); }   // count-ok: its notes
float kick(uint32_t at) { return 0.8f * struck(at, kKick, 4, 60.0f); }     // count-ok: four to a bar

// One lane as an effects page may show it, its eight values 0..1 (the tones -1..1)
struct Knobs { float v[8]; int turned = -1; uint32_t turnMs = 100000; };
void picture(Canvas& cv, const Backdrop& bd, uint32_t now, const Knobs& k) {
    cv.begin(bd);
    lake::Water w(1, now, true);
    w.bring(w.row(0), lake::kBars, lake::seen(bass(now)));
    w.bring(w.row(1), lake::kBars, lake::seen(kick(now)));
    Moves m;
    m.runMs = now;
    m.heard = 1.0f;
    for (int i = 0; i < Moves::kPast; ++i) {
        const uint32_t cycle = now / 2000 * 2000, at = now % 2000;
        int last = 9;
        while (last >= 0 && kBass[last] > at) --last;
        last -= i;
        m.past[i] = now - (last >= 0 ? cycle + kBass[last] : cycle - 2000 + kBass[last + 10]);
    }
    const auto turn = [&](int i) { return scenes::Turn{k.turned == i ? k.turnMs : 100000, 1}; };
    const lake::Knot tone[] = {{lake::kKnobX[1], k.v[1]}, {lake::kKnobX[2], k.v[2]}, {lake::kKnobX[3], k.v[3]}};
    for (int i = 1; i < 4; ++i) lake::pole(cv, lake::kKnobX[i]);
    lake::lights(cv, tone, 3, k.v[1] != 0.0f || k.v[2] != 0.0f || k.v[3] != 0.0f, turn(k.turned > 0 && k.turned < 4 ? k.turned : 1));
    for (int i = 1; i < 4; ++i) lake::lantern(cv, lake::kKnobX[i], k.v[i], (6 - i) * kPx, turn(i));
    lake::fire(cv, lake::kKnobX[0], lake::kShore - 2, k.v[0], 1, m);
    lake::lighthouse(cv, lake::kKnobX[2], k.v[6]);
    lake::mountains(cv, lake::kKnobX[3], k.v[7], now);

    uint8_t h[lake::kBars], push[lake::kBars], back[lake::kBars];
    const float top = (float)lake::kReach * (1.0f - 0.5f * k.v[4]);
    float room = 0.0f;
    for (int i = lake::kBars; i--;) {
        const float l = powf((float)w.row(0)[i] / 127.0f, 1.0f - 0.45f * k.v[0]) * (1.0f + 0.4f * k.v[1]), p = (float)w.row(1)[i] / 127.0f;
        const float y = fminf(l * (float)lake::kReach * (1.0f + 0.4f * k.v[4]), top - 2.0f) * (1.0f - k.v[5] * p);
        h[i] = (uint8_t)y;
        push[i] = (uint8_t)(k.v[5] > 0.0f ? p * (float)lake::kReach * fminf(1.0f, 4.0f * k.v[5]) : 0.0f);
        room = fmaxf(y * k.v[7], room * (0.86f + 0.12f * k.v[7]));
        const int echo = i + 22;
        back[i] = (uint8_t)fmaxf(room, echo < lake::kBars ? k.v[6] * (float)h[echo] : 0.0f);
    }
    lake::Ink pale{mix(0x668c48, lake::kWater, 120), 0.0f};
    if (k.v[6] > 0.0f || k.v[7] > 0.0f) lake::wave(cv, back, back, pale);
    if (k.v[5] > 0.0f) lake::wave(cv, push, push, {0xd8703c, 0.0f});
    lake::wave(cv, h, h, {0x668c48});
    if (k.v[4] > 0.0f) lake::ropes(cv, top, 0.0f);
}

void write(const std::string& path, const Canvas& cv) {
    static uint16_t fb[kWidth * kHeight];
    for (int y = 0; y < kHeight; y += kTileH) cv.raster(fb + y * kWidth, y, kTileH);
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << kWidth << " " << kHeight << "\n255\n";
    std::vector<char> rgb;
    for (uint16_t p : fb) { rgb.push_back((char)((p >> 11) * 255 / 31)); rgb.push_back((char)((p >> 5 & 63) * 255 / 63)); rgb.push_back((char)((p & 31) * 255 / 31)); }
    f.write(rgb.data(), (std::streamsize)rgb.size());
}

}  // namespace

int main(int argc, char** argv) {
    const std::string here = __FILE__;
    std::ifstream file(here.substr(0, here.rfind('/')) + "/../board/backdrops/eveninglake.nbd", std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
    Backdrop bd;
    ok(Backdrop::parse(bytes.data(), bytes.size(), bd), "the lake's picture");

    {   // the water
        lake::Water first(7, kStart, true);
        ok(first.opened() && first.came() == 0, "new water is empty");
        lake::Water next(7, kStart + 100, true);
        ok(!next.opened() && next.came() == 6, "it goes on by 60 bars a second");
        next.bring(next.row(0), lake::kBars, 1.0f);
        ok(next.row(0)[0] == 127 && next.row(0)[2] == 0, "a hit has a hard edge");
        int8_t was[lake::kBars];
        memcpy(was, next.row(0), sizeof was);
        lake::Water later(7, kStart + 150, true);
        later.bring(later.row(0), lake::kBars, 0.0f);
        ok(later.came() == 3 && !memcmp(later.row(0) + 3, was, lake::kBars - 3), "what it carries moves by whole bars, as it was");
        ok(later.row(0)[2] > later.row(0)[1] && later.row(0)[0] == 0, "a sound that ends falls in a slope");
        lake::Water rests(7, kStart + 900, false);
        ok(!rests.came() && !rests.opened(), "stopped, it stands");
        lake::Water after(7, kStart + 920, true);
        ok(after.came() < 3, "and goes on from there");
        after.stream(lake::kStreams - 1)[lake::kStreamBars - 1] = 1;
        ok(after.stream(0) >= after.row(0) + lake::kBars, "a stream is not a row");
        ok(lake::Water(8, kStart + 950, true).opened(), "another page's water is empty");
    }

    // the page: what each picture sends, over a bar of music
    Canvas cv(gArena, sizeof gArena);
    static uint32_t sig[kTx * kTy], old[kTx * kTy];
    Knobs k{{0.25f, 0, 0, 0, 0, 0, 0, 0}};
    int sent = 0, most = 0, frames = 0, outside = 0;
    size_t list = 0;
    const auto show = [&](uint32_t now) {
        picture(cv, bd, now, k);
        list = cv.used() > list ? cv.used() : list;
        cv.signatures(sig, kTileW, kTileH, kTx, kTy);
    };
    uint32_t now = kStart;
    for (int f = 0; f < 180; ++f, now += kFrameMs) {   // (two seconds to fill, four to count)
        show(now);
        int n = 0;
        for (int i = 0; i < kTx * kTy; ++i) if (sig[i] != old[i]) { ++n; const int row = i / kTx; outside += f > 60 && row > 13 && (row < 14 || row > 19); }
        if (f > 60) { sent += n; most = n > most ? n : most; ++frames; }
        memcpy(old, sig, sizeof sig);
    }
    printf("lake: %d tiles a picture, %d at most, of %d; display list %zu bytes\n", sent / frames, most, kTx * kTy, list);
    ok(sent / frames <= 155, "a wave sends its edges only");
    ok(!outside, "the wave stays within six rows of tiles");

    if (argc > 1) {
        for (int i = 0, f = 0; i < 8; ++i)   // count-ok: the eight values
            for (int step = 0; step < 60; ++step, ++f, now += kFrameMs) {
                const float was = k.v[i], u = step < 40 ? (float)step / 40.0f : 1.0f - (float)(step - 40) / 20.0f;
                k.v[i] = i > 0 && i < 4 ? sinf(u * 6.2832f) : i ? u : fmaxf(u, 0.25f);
                if (k.v[i] != was) { k.turned = i; k.turnMs = 0; } else k.turnMs += kFrameMs;
                if (step == 59) k.v[i] = i ? 0.0f : 0.25f;
                picture(cv, bd, now, k);
                char name[24];
                snprintf(name, sizeof name, "/%04d.ppm", f);
                write(argv[1] + std::string(name), cv);
            }
    }
    if (gFails) { printf("lake: %d failed\n", gFails); return 1; }
    printf("lake: ok\n");
    return 0;
}
