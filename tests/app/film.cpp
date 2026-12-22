// Films a page while it plays, as the board shows it: the firmware's own Ui, sequencer and presenter, redrawn only when Ui asks for it, at most
// every kFrameMs, and each frame up for as long as the panel takes to get it (what the K7 card measured a changed tile to cost). Stills cannot
// show rough motion, and a test that draws 30 frames a second whether or not the board would hides it: watch this instead.
//
//   film <starter, or "demo"> <lane 1..> <seconds> [skip seconds] [mischief 0..127] [us a tile] [excite | body: the lane's sound page, not its world] > out.rgb
//   ffmpeg -f rawvideo -pix_fmt rgb565le -s 960x540 -r 60 -i out.rgb out.mp4
//
// Prints the frames a second shown, and the changed tiles and estimated time of a frame, to stderr.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "../board/FakeLcdBus.h"
#include "ScreenStates.h"
#include "app/Sequencer.h"
#include "board/Lcd.h"

namespace {
constexpr int kRate = 48000, kFrameMs = 33;   // main.cpp's limit
constexpr int kVideoFps = 60, kMs = 1000;
constexpr int kTileUs = 150;                   // K7, demo playing: raster + send, 0.12 ms a changed tile; a fuller mix 0.24
constexpr int kFixedUs = 1000;                // and the signatures

void raster(const gfx::Canvas& cv, std::vector<uint16_t>& fb) {
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(&fb[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
}
}   // namespace

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: film <starter | demo> <lane> <seconds> [skip] [mischief] [us a tile] [excite | body]\n"); return 2; }
    shippedPresets();
    const int lane = atoi(argv[2]) - 1, skip = argc > 4 ? atoi(argv[4]) : 0;
    const int length = (int)(atof(argv[3]) * kMs), from = skip * kMs;
    const int tileUs = argc > 6 ? atoi(argv[6]) : kTileUs;
    Rig r;
    if (!strcmp(argv[1], "demo")) { makeDemo(*r.pj); r.ui->layerDown(lane); r.ui->layerUp(lane); r.key(Key::Osc1); }
    else r.starter(argv[1], lane, 0);
    if (argc > 5 && atoi(argv[5]) >= 0)
        for (auto& g : r.pj->grounds) for (auto& w : g.worlds) w.mischief = (uint8_t)atoi(argv[5]);
    if (argc > 7) r.key(!strcmp(argv[7], "body") ? Key::Flt2 : Key::Flt1);
    r.seq = new app::Sequencer(*r.pj, r.tp, r.sink);
    r.seq->setSampleRate(kRate);
    r.seq->setHitRing(&r.ring);
    r.sv.ring = &r.ring;
    r.sv.seq = r.seq;
    r.key(Key::Play);

    static uint8_t arena[gfx::kFrameArenaBytes];
    board::Lcd lcd;
    lcd.init();
    std::vector<uint16_t> next((size_t)gfx::kWidth * gfx::kHeight), shown = next;
    uint32_t drawn = r.ui->revision() - 1;
    int last = -kFrameMs, out = 0;       // when the last frame started, and when the one going out is all on the glass
    long frames = 0, tiles = 0, us = 0;
    int maxTiles = 0, late = 0, v = 0;
    for (int ms = 0; ms < from + length; ++ms) {
        r.seq->process(kRate / kMs, r.sv.now);
        ++r.sv.now;
        r.ui->tick();
        if (ms == out) shown = next;
        if (ms >= out && r.ui->revision() != drawn && ms - last >= kFrameMs) {
            drawn = r.ui->revision();
            last = ms;
            gfx::Canvas cv(arena, sizeof(arena));
            r.ui->settle();
            gfx::drawScreen(cv, *r.ui);
            if (cv.overflowed()) fprintf(stderr, "the display list overflowed\n");
            lcd.present(cv);
            gLcdBus.writes.clear();
            raster(cv, next);
            const int cost = kFixedUs + tileUs * (int)lcd.tilesRastered;
            out = ms + 1 + cost / kMs;
            if (ms >= from) {
                ++frames;
                tiles += lcd.tilesRastered;
                us += cost;
                late += cost > kFrameMs * kMs;
                maxTiles = std::max(maxTiles, (int)lcd.tilesRastered);
            }
        }
        while (ms >= from && (long)v * kMs <= (long)(ms - from) * kVideoFps) { fwrite(shown.data(), sizeof(uint16_t), shown.size(), stdout); ++v; }
    }
    if (frames)
        fprintf(stderr, "%.1f frames a second; changed tiles a frame: mean %.0f, most %d; %.1f ms a frame, %d of %ld over %d ms\n", frames * (double)kMs / length,
                (double)tiles / frames, maxTiles, us / (double)frames / kMs, late, frames, kFrameMs);
    return 0;
}
