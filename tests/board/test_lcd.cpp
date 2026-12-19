// board::Lcd on the host, against a fake bus that records what reaches the panel (tests/board/FakeLcdBus.*): the tiles it sends must be exactly the
// ones the plain presenter sends (the one before display-list signatures, kept here as RefPresenter: rasterise every strip, hash every tile's
// pixels, send the tiles whose hash moved). Over every ScreenStates scene in a row, animated sequences, the two forced full resends (waking from the
// screen saver, the boot picture), a frame over many passes, and random display lists. Also the Canvas's byte stability that signatures rest on.
//
//   ctest --test-dir tests/build -R lcd        (prints the host time per frame of both presenters)
#include <stdio.h>
#include <string.h>

#include <chrono>
#include <random>

#include "../app/ScreenStates.h"
#include "FakeLcdBus.h"
#include "board/Lcd.h"
#include "gfx/BootImage.h"
#include "gfx/fonts/Fonts.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

using HostClock = std::chrono::steady_clock;
static double usSince(HostClock::time_point t0) { return std::chrono::duration<double, std::micro>(HostClock::now() - t0).count(); }

// the presenter as it was before signatures (board/Lcd.cpp up to #108), on its own recorder
struct RefPresenter {
    static constexpr int kRows = board::Lcd::kStripRows, kTileW = board::Lcd::kTileW, kTilesX = board::Lcd::kTilesX, kStrips = board::Lcd::kStrips;
    std::vector<LcdWrite> writes;
    uint32_t hash[kStrips][kTilesX] = {};
    bool first = true;
    uint16_t strip[gfx::kWidth * kRows];
    void send(int s, int tx) {
        LcdWrite w{tx * kTileW, s * kRows, tx * kTileW + kTileW - 1, s * kRows + kRows - 1, {}};
        for (int r = 0; r < kRows; ++r) w.px.insert(w.px.end(), strip + r * gfx::kWidth + tx * kTileW, strip + r * gfx::kWidth + tx * kTileW + kTileW);
        writes.push_back(std::move(w));
    }
    void boot() {
        gfx::BootImage img;
        for (int s = 0; s < kStrips; ++s) { img.rows(strip, kRows); for (int tx = 0; tx < kTilesX; ++tx) send(s, tx); }
        first = true;
    }
    void wake() { first = true; }
    void present(const gfx::Canvas& frame) {
        for (int s = 0; s < kStrips; ++s) {
            frame.raster(strip, s * kRows, kRows);
            for (int tx = 0; tx < kTilesX; ++tx) {
                uint32_t h = 2166136261u;
                for (int r = 0; r < kRows; ++r) {
                    const uint16_t* px = strip + r * gfx::kWidth + tx * kTileW;
                    for (int i = 0; i < kTileW; i += 2) { uint32_t w; memcpy(&w, px + i, 4); h = (h ^ w) * 16777619u; }
                }
                if (!first && h == hash[s][tx]) continue;
                hash[s][tx] = h;
                send(s, tx);
            }
        }
        first = false;
    }
};

static uint8_t gArena[192 * 1024];

// the two presenters side by side: the same frames in, the same writes out
struct Pair {
    board::Lcd lcd;
    RefPresenter ref;
    double lcdUs = 0, refUs = 0;
    long frames = 0, sentTotal = 0, rasteredTotal = 0, passesTotal = 0;
    Pair() { lcd.init(); lcd.showBootImage(); ref.boot(); }
    void present(const gfx::Canvas& cv, const std::string& what, uint32_t budgetUs = 0) {
        const size_t at = gLcdBus.writes.size(), refAt = ref.writes.size();
        auto t0 = HostClock::now();
        lcd.start(cv);
        int passes = 1;
        while (!lcd.resume(budgetUs)) ++passes;
        lcdUs += usSince(t0);
        t0 = HostClock::now();
        ref.present(cv);
        refUs += usSince(t0);
        ++frames;
        sentTotal += lcd.tilesSent;
        rasteredTotal += lcd.tilesRastered;
        ok(!lcd.busy() && gLcdBus.windowOpen == 0, what + ": the frame is all out");
        passesTotal += passes;
        same(at, refAt, what);
    }
    void same(size_t at, size_t refAt, const std::string& what) {
        const size_t n = gLcdBus.writes.size() - at, m = ref.writes.size() - refAt;
        bool eq = n == m;
        for (size_t i = 0; eq && i < n; ++i) {
            eq = gLcdBus.writes[at + i] == ref.writes[refAt + i];
            if (!eq) {
                const LcdWrite &a = gLcdBus.writes[at + i], &b = ref.writes[refAt + i];
                int px = -1;
                for (size_t k = 0; k < a.px.size() && k < b.px.size(); ++k) if (a.px[k] != b.px[k]) { px = (int)k; break; }
                printf("  write %zu: window %d,%d against %d,%d; first pixel that differs %d (%04x against %04x)\n", i, a.x0, a.y0, b.x0, b.y0, px,
                       px >= 0 ? a.px[(size_t)px] : 0, px >= 0 ? b.px[(size_t)px] : 0);
            }
        }
        ok(eq, what + ": the panel gets the same tiles (" + std::to_string(n) + " sent, the plain presenter " + std::to_string(m) + ")");
        ok(lcd.tilesSent == n, what + ": tilesSent counts them");
    }
};

static void drawScene(gfx::Canvas& cv, const std::string& name, Rig& r) {
    if (name.rfind("picker", 0) != 0 && name != "tracker_toast") r.sv.now += 1500;   // as renderScreen (ScreenStates.h)
    if (name == "toast") r.ui->say("LANE 1 MUTED");
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
}

// every scene, one after the other (a mode change each time), then the playhead walking in two of them
static void scenes(Pair& p, uint32_t budgetUs, const char* tag) {
    gfx::Canvas cv(gArena, sizeof(gArena));
    for (const auto& [name, setup] : screenStates()) {
        Rig r;
        setup(r);
        drawScene(cv, name, r);
        ok(!cv.overflowed(), name + ": the display list fits");
        p.present(cv, std::string(tag) + name, budgetUs);
    }
    for (const char* name : {"play", "tracker_play"}) {
        const long f0 = p.frames, s0 = p.sentTotal, r0 = p.rasteredTotal;
        const double l0 = p.lcdUs, p0 = p.refUs;
        Rig r;
        for (const auto& [n, setup] : screenStates()) if (n == name) setup(r);
        r.sv.now += 1500;
        r.tp.playing = 1;
        for (int step = 0; step < 18; ++step) {
            r.tp.shownStep = step % 16;
            r.ui->tick();
            r.ui->settle();
            gfx::drawScreen(cv, *r.ui);
            p.present(cv, std::string(tag) + name + " step " + std::to_string(step), budgetUs);
            if (step == 0) p.present(cv, std::string(tag) + name + " again: nothing moved", budgetUs);
        }
        const long f = p.frames - f0;
        printf("%s%s, the playhead walking, %ld frames: Lcd %.0f us/frame, plain presenter %.0f; %.1f tiles sent, %.1f rasterised a frame\n", tag, name, f,
               (p.lcdUs - l0) / f, (p.refUs - p0) / f, (double)(p.sentTotal - s0) / f, (double)(p.rasteredTotal - r0) / f);
    }
}

// Random display lists: a few dozen commands of every kind, each frame a small edit of the last (a command moved, recoloured, dropped, a clip
// changed), as the screens do, and now and then a new list.
struct RandomList {
    struct C { int kind, x, y, w, h, a, b, col; std::string s; };
    std::vector<C> cs;
    std::mt19937 rng{1234};
    int rnd(int n) { return (int)(rng() % (unsigned)n); }
    C make() {
        static const char* kWords[] = {"KICK", "SN", "hat 808", "TEMPO 120", "\xE2\x80\xA6", "Wq", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"};
        C c{rnd(9), rnd(1000) - 20, rnd(580) - 20, 1 + rnd(300), 1 + rnd(120), rnd(6), rnd(256), (int)rng() & 0xFFFFFF, kWords[rnd(7)]};
        return c;
    }
    void fresh() { cs.clear(); const int n = 10 + rnd(40); for (int i = 0; i < n; ++i) cs.push_back(make()); }
    void edit() {
        if (cs.empty() || rnd(20) == 0) { fresh(); return; }
        C& c = cs[rnd((int)cs.size())];
        switch (rnd(6)) {
            case 0: c.x += rnd(9) - 4; break;
            case 1: c.y += rnd(9) - 4; break;
            case 2: c.col ^= 1 << rnd(24); break;
            case 3: cs.erase(cs.begin() + rnd((int)cs.size())); break;
            case 4: cs.insert(cs.begin() + rnd((int)cs.size() + 1), make()); break;
            default: c.a = rnd(6); break;
        }
    }
    void draw(gfx::Canvas& cv) {
        cv.begin(rnd(30) == 0 ? 0x102030 : 0x0B0D10);
        static const gfx::Font* kFonts[] = {&gfx::fonts::kDisplay600_16, &gfx::fonts::kDisplay700_22, &gfx::fonts::kMono400_17};
        int depth = 0;
        for (const C& c : cs) {
            switch (c.kind) {
                case 0: cv.fill(c.x, c.y, c.w, c.h, c.col, c.b < 128 ? 255 : c.b, c.a * 4); break;
                case 1: cv.stroke(c.x, c.y, c.w, c.h, 1 + c.a, c.col, c.b & 1, 255, c.a * 3); break;
                case 2: cv.text(*kFonts[c.a % 3], c.x, c.y, c.s.c_str(), c.col, (gfx::Align)(c.b % 3), (c.b % 5) * 8 - 8, c.b & 8 ? c.w : 0); break;
                case 3: {
                    std::vector<int16_t> ys((size_t)c.w);
                    for (int i = 0; i < c.w; ++i) ys[(size_t)i] = (int16_t)(c.y + (int)(c.h * sin((i + c.b) * 0.05)));
                    cv.curve(c.x, ys.data(), c.w, 1 + c.a, c.col, c.b & 1 ? c.y + c.h : -1, c.col ^ 0x404040, 120);
                    break;
                }
                case 4: {
                    std::vector<int16_t> lo((size_t)c.w), hi((size_t)c.w);
                    std::vector<uint8_t> pick((size_t)c.w);
                    for (int i = 0; i < c.w; ++i) { lo[(size_t)i] = (int16_t)(c.y + (i * 7 + c.b) % 30); hi[(size_t)i] = (int16_t)(lo[(size_t)i] + (i * 13) % 40); pick[(size_t)i] = (uint8_t)(i % 3 == 0); }
                    cv.columns(c.x, lo.data(), hi.data(), pick.data(), c.w, c.col, c.col ^ 0xFFFFFF);
                    break;
                }
                case 5: cv.hatch(c.x, c.y, c.w, c.h, c.col, 60 + c.b / 2); break;
                case 6: if (depth < 3) { cv.pushClip(c.x, c.y, c.w * 2, c.h * 3); ++depth; } break;
                case 7: if (depth > 0) { cv.popClip(); --depth; } break;
                default: cv.fill(c.x, c.y, 3, c.h, c.col); break;   // a playhead
            }
        }
        while (depth-- > 0) cv.popClip();
    }
};

// The signatures hash every byte of a command: what the arena held before must not show through (payload padding), on any target.
static void byteStability() {
    static uint8_t a[64 * 1024], b[64 * 1024];
    memset(a, 0xA5, sizeof(a));
    memset(b, 0x5A, sizeof(b));
    gfx::Canvas ca(a, sizeof(a)), cb(b, sizeof(b));
    for (gfx::Canvas* cv : {&ca, &cb}) {
        Rig r;
        for (const auto& [n, setup] : screenStates()) if (n == "tracker") setup(r);
        drawScene(*cv, "tracker", r);
    }
    ok(ca.used() == cb.used() && ca.used() > 0, "the same frame takes the same arena bytes");
    ok(memcmp(a, b, ca.used()) == 0, "the same frame is the same bytes, whatever the arena held");
}

int main() {
    shippedPresets();
    byteStability();

    Pair p;
    ok(gLcdBus.writes.size() == (size_t)board::Lcd::kStrips * board::Lcd::kTilesX && gLcdBus.writes == p.ref.writes, "the boot picture: every tile");

    // one pass a frame (the firmware's default)
    scenes(p, 0, "");
    const long f1 = p.frames;
    printf("scenes + animation, %ld frames: Lcd %.0f us/frame, plain presenter %.0f us/frame; %.1f tiles sent, %.1f rasterised a frame (of %d)\n",
           f1, p.lcdUs / f1, p.refUs / f1, (double)p.sentTotal / f1, (double)p.rasteredTotal / f1, board::Lcd::kStrips * board::Lcd::kTilesX);

    // the forced full resends: waking from the screen saver, and the boot picture
    {
        gfx::Canvas cv(gArena, sizeof(gArena));
        Rig r;
        drawScene(cv, "play", r);
        p.present(cv, "play");
        p.present(cv, "play, unchanged");
        ok(p.lcd.tilesSent == 0, "an unchanged frame sends nothing");
        p.lcd.sleep(true);
        p.lcd.sleep(false);
        p.ref.wake();
        p.present(cv, "play after waking");
        ok(p.lcd.tilesSent == 810, "waking sends every tile");
        const size_t at = gLcdBus.writes.size(), refAt = p.ref.writes.size();
        p.lcd.showBootImage();
        p.ref.boot();
        p.same(at, refAt, "the boot picture again");
        p.present(cv, "play after the boot picture");
        ok(p.lcd.tilesSent == 810, "after the boot picture every tile is sent");

        // a frame given up half way (a new start() over it): the next is sent whole
        Rig r2;
        r2.key(Key::StepK);
        gfx::Canvas cv2(gArena, sizeof(gArena));
        drawScene(cv2, "step", r2);
        p.lcd.start(cv2);
        p.lcd.resume(1);
        ok(p.lcd.busy(), "a 1 us pass leaves the frame in progress");
        p.ref.wake();
        p.present(cv2, "a frame over one given up");
        ok(p.lcd.tilesSent == 810, "a frame over one given up sends every tile");
    }

    // the same over many passes (1 us: about a strip a pass): what reaches the panel is the same as in one pass
    const long framesBefore = p.frames, passesBefore = p.passesTotal;
    scenes(p, 1, "passes: ");
    ok(p.passesTotal - passesBefore > 3 * (p.frames - framesBefore), "1 us passes split the frames (" + std::to_string(p.passesTotal - passesBefore) + " passes for " + std::to_string(p.frames - framesBefore) + " frames)");

    // random display lists
    {
        gfx::Canvas cv(gArena, sizeof(gArena));
        RandomList rl;
        rl.fresh();
        const long f0 = p.frames, s0 = p.sentTotal, r0 = p.rasteredTotal;
        for (int i = 0; i < 1500; ++i) {
            rl.edit();
            rl.draw(cv);
            p.present(cv, "random frame " + std::to_string(i), i % 7 == 0 ? 1 : 0);
        }
        printf("random lists, %ld frames: %.1f tiles sent, %.1f rasterised a frame\n", p.frames - f0, (double)(p.sentTotal - s0) / (p.frames - f0), (double)(p.rasteredTotal - r0) / (p.frames - f0));
    }

    printf("%ld frames, %d of %d checks failed\n", p.frames, fails, checks);
    return fails ? 1 : 0;
}
