// Films a page while it plays, as the board shows it: the firmware's own Ui, sequencer and presenter, redrawn only when Ui asks for it, at most
// every kFrameMs, and each frame up for as long as the panel takes to get it (what the K7 card measured a changed tile to cost). Stills cannot
// show rough motion, and a test that draws 30 frames a second whether or not the board would hides it: watch this instead.
//
//   film <starter, "demo", or "demo2".. for its other Grounds> <lane 1..> <seconds> [skip seconds] [mischief 0..127] [us a tile] [step | excite | body | colour: the lane's sound page, not its world; excite2: the second face] > out.rgb
//   ffmpeg -f rawvideo -pix_fmt rgb565le -s 960x540 -r 60 -i out.rgb out.mp4
//
// Prints to stderr the frames a second shown, the changed tiles and estimated time of a frame, and how alive the picture is: of the quarter
// seconds in which the lane sounded, how many moved nothing between the knobs. (A lane this Ground gives no notes stands still, and should.)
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
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(&fb[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows, cv.openFrom(), cv.openTo());
}

constexpr int kPictureTop = 112, kPictureFoot = 432, kQuarterMs = 250, kStillPx = 100;   // between the knobs and the lane pill; fewer pixels is no movement
int moved(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    int n = 0;
    for (size_t i = (size_t)kPictureTop * gfx::kWidth; i < (size_t)kPictureFoot * gfx::kWidth; ++i) n += a[i] != b[i];
    return n;
}

// About how long the lane's last note sounds: its gate and the engine's RELEASE, or a struck engine's longest DECAY. The board counts the voices themselves.
int noteMs(const Rig& r, int lane) {
    const int n = r.ring.count(lane);
    if (!n) return 0;
    constexpr int kTailMs = 100, kGateParts = 32, kStepsPerMinute = 4 * 60 * kMs;
    int release = -1, decay = kTailMs, defs = 0;
    const app::Sound& so = r.pj->sounds[lane];
    const core::ParamDef* d = engines::paramsOf(so.engine, &defs);
    for (int i = 0; i < defs; ++i) {
        if (!strcmp(d[i].name, "RELEASE")) release = so.params[i];
        else if (strstr(d[i].name, "DECAY") && d[i].show == core::Display::Ms) decay = std::max(decay, (int)so.params[i]);
    }
    if (release < 0) return decay;
    const int bpm = app::tempoHeard(*r.pj, r.tp, r.pj->grounds[r.tp.pat].bpm);
    return r.ring.at(lane, n - 1).gate * (kStepsPerMinute / 16 / std::max(1, bpm)) / kGateParts + release;
}
// What a hand does meanwhile, "ms:what ms:what": 1..10 a lane key down, -1..-10 up, k5+3 and k5-3 knob 5 (1..8), and + - < > s d r p (STEP, nine dots, the small ring, PLAY) pressed
void hands(Rig& r, const char* script, int ms) {
    for (const char* p = script; *p; p += strcspn(p, " "), p += strspn(p, " ")) {
        const char* what = strchr(p, ':');
        if (!what || atoi(p) != ms) continue;
        ++what;
        const int n = atoi(what + (*what == 'k'));
        if (*what == 'k') r.ui->turn(n - 1, atoi(what + 2));
        else if (what[0] == '+') r.key(Key::Up);
        else if (what[0] == '-' && !n) r.key(Key::Down);
        else if (*what == '<' || *what == '>') r.key(*what == '<' ? Key::Left : Key::Right);
        else if (*what == 's') r.key(Key::Sub);
        else if (*what == 'd') r.shiftKey(Key::Sub);
        else if (*what == 'r') r.key(Key::Clear);
        else if (*what == 'p') r.key(Key::Play);
        else if (n > 0) r.ui->layerDown(n - 1);
        else if (n < 0) r.ui->layerUp(-n - 1);
    }
}
}   // namespace

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: film <starter | demo> <lane> <seconds> [skip] [mischief] [us a tile] [excite | body | colour, and a face's number]\n"); return 2; }
    shippedPresets();
    const int lane = atoi(argv[2]) - 1, skip = argc > 4 ? atoi(argv[4]) : 0;
    const int length = (int)(atof(argv[3]) * kMs), from = skip * kMs;
    const int tileUs = argc > 6 ? atoi(argv[6]) : kTileUs;
    Rig r;
    if (!strncmp(argv[1], "demo", 4)) { makeDemo(*r.pj); if (argv[1][4]) r.tp.pat = (uint8_t)(atoi(argv[1] + 4) - 1); r.ui->layerDown(lane); r.ui->layerUp(lane); r.key(Key::Osc1); }
    else r.starter(argv[1], lane, 0);
    if (argc > 5 && atoi(argv[5]) >= 0)
        for (auto& g : r.pj->grounds) for (auto& w : g.worlds) w.mischief = (uint8_t)atoi(argv[5]);
    if (argc > 7 && argv[7][0] == 's') r.key(Key::Sub);   // STEP
    else if (argc > 7) {
        r.key(argv[7][0] == 'b' ? Key::Flt2 : argv[7][0] == 'c' ? Key::Grit : Key::Flt1);
        for (int face = argv[7][strlen(argv[7]) - 1] - '0'; face > 1 && face < 10; --face) r.key(Key::Right);
    }
    r.seq = new app::Sequencer(*r.pj, r.tp, r.sink);
    r.seq->setSampleRate(kRate);
    r.seq->setHitRing(&r.ring);
    r.sv.ring = &r.ring;
    r.sv.seq = r.seq;
    r.key(Key::Play);

    static uint8_t arena[gfx::kFrameArenaBytes];
    board::Lcd lcd;
    lcd.init();
    std::vector<uint16_t> next((size_t)gfx::kWidth * gfx::kHeight), shown = next, was = next;
    uint32_t drawn = r.ui->revision() - 1;
    int last = -kFrameMs, out = 0;       // when the last frame started, and when the one going out is all on the glass
    long frames = 0, tiles = 0, us = 0;
    int maxTiles = 0, late = 0, v = 0, sounded = 0, changed = 0, quarters = 0, still = 0;
    for (int ms = 0; ms < from + length; ++ms) {
        r.seq->process(kRate / kMs, r.sv.now);
        ++r.sv.now;
        r.sv.active[lane] = r.tp.hitAtMs[lane] && r.sv.now - r.tp.hitAtMs[lane] < (uint32_t)noteMs(r, lane);
        r.ui->tick();
        if (argc > 8) hands(r, argv[8], ms - from);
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
            was = next;
            raster(cv, next);
            changed += moved(was, next);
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
        sounded += r.sv.active[lane];
        if (ms % kQuarterMs == kQuarterMs - 1) {
            if (ms >= from && sounded > kQuarterMs / 2) { ++quarters; still += changed < kStillPx; }
            sounded = changed = 0;
        }
        while (ms >= from && (long)v * kMs <= (long)(ms - from) * kVideoFps) { fwrite(shown.data(), sizeof(uint16_t), shown.size(), stdout); ++v; }
    }
    if (frames)
        fprintf(stderr, "%.1f frames a second; changed tiles a frame: mean %.0f, most %d; %.1f ms a frame, %d of %ld over %d ms\n", frames * (double)kMs / length,
                (double)tiles / frames, maxTiles, us / (double)frames / kMs, late, frames, kFrameMs);
    const engines::EngineDesc* e = engines::find(r.pj->sounds[lane].engine);
    fprintf(stderr, "%s: still for %d of the %d quarter seconds it sounded in\n", e ? e->name : "SAMPLER", still, quarters);
    return 0;
}
