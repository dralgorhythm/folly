// board::Lcd on the host, against a fake bus that records what reaches the panel (tests/board/FakeLcdBus.*): the panel must show exactly what it shows
// under the plain presenter (the one before display-list signatures, kept here as RefPresenter: rasterise every strip, hash every tile's
// pixels, send the tiles whose hash moved). From the start-up mark, over every ScreenStates scene in a row, animated sequences, the forced full resend
// (waking from the screen saver), a frame over many passes, and random display lists. Also the Canvas's byte stability that signatures rest on.
//
//   ctest --test-dir tests/build -R lcd        (prints the host time per frame of both presenters)
#include <stdio.h>
#include <string.h>

#include <chrono>
#include <random>
#include <thread>

#include "../app/ScreenStates.h"
#include "FakeLcdBus.h"
#include "board/Lcd.h"
#include "gfx/Screen.h"
#include "gfx/fonts/Fonts.h"
#include "app/Toasts.h"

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
    Pair() { lcd.init(); }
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
    // Each presenter's writes on its own panel: the panels must match after every frame. The Lcd sends one window for each tile the plain
    // presenter sends, inside that tile and cut to the part that changed (W16), so never more pixels.
    std::vector<uint16_t> panel = std::vector<uint16_t>((size_t)gfx::kWidth * gfx::kHeight, 0), refPanel = panel;
    long px = 0, refPx = 0;
    static void put(std::vector<uint16_t>& to, const LcdWrite& w) {
        size_t k = 0;
        for (int y = w.y0; y <= w.y1; ++y)
            for (int x = w.x0; x <= w.x1; ++x) to[(size_t)y * gfx::kWidth + (size_t)x] = w.px[k++];
    }
    void same(size_t at, size_t refAt, const std::string& what) {
        const size_t n = gLcdBus.writes.size() - at, m = ref.writes.size() - refAt;
        bool fit = n == m, sized = true;
        long fpx = 0;
        for (size_t i = 0; i < n; ++i) {
            const LcdWrite& a = gLcdBus.writes[at + i];
            sized = sized && a.x0 <= a.x1 && a.y0 <= a.y1 && a.px.size() == (size_t)((a.x1 - a.x0 + 1) * (a.y1 - a.y0 + 1));
            if (sized) put(panel, a);
            fpx += (long)a.px.size();
            if (fit) {
                const LcdWrite& b = ref.writes[refAt + i];
                fit = a.x0 >= b.x0 && a.x1 <= b.x1 && a.y0 >= b.y0 && a.y1 <= b.y1;
            }
        }
        for (size_t i = 0; i < m; ++i) { put(refPanel, ref.writes[refAt + i]); refPx += (long)ref.writes[refAt + i].px.size(); }
        px += fpx;
        long diff = 0;
        for (size_t i = 0; i < panel.size(); ++i) diff += panel[i] != refPanel[i];
        ok(sized, what + ": every window carries its own pixels");
        ok(fit, what + ": one window inside each tile the plain presenter sends (" + std::to_string(n) + " sent, the plain presenter " + std::to_string(m) + ")");
        ok(diff == 0, what + ": the panel shows the same picture (" + std::to_string(diff) + " pixels differ)");
        ok(lcd.tilesSent == n && lcd.pixelsSent == (uint32_t)fpx, what + ": tilesSent and pixelsSent count them");
    }
};

static void drawScene(gfx::Canvas& cv, const std::string& name, Rig& r) {
    if (name.rfind("picker", 0) != 0) r.sv.now += 1500;   // as renderScreen (ScreenStates.h)
    if (name == "toast") r.ui->say(app::Toast::LaneMuted, 1);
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
    for (const char* name : {"play", "step_play"}) {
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
    struct C { int kind, x, y, w, h, a, b, col; std::string s; int bump = 0; };   // bump: where a curve is dented, eight columns wide
    std::vector<C> cs;
    std::mt19937 rng{1234};
    int rnd(int n) { return (int)(rng() % (unsigned)n); }
    C make() {
        static const char* kWords[] = {"KICK", "SN", "hat 808", "TEMPO 120", "\xE2\x80\xA6", "Wq", "ABCDEFGHIJKLMNOPQRSTUVWXYZ"};
        C c{rnd(11), rnd(1000) - 20, rnd(580) - 20, 1 + rnd(300), 1 + rnd(120), rnd(6), rnd(256), (int)rng() & 0xFFFFFF, kWords[rnd(7)]};
        return c;
    }
    void fresh() { cs.clear(); const int n = 10 + rnd(40); for (int i = 0; i < n; ++i) cs.push_back(make()); }
    void edit() {
        if (cs.empty() || rnd(20) == 0) { fresh(); return; }
        C& c = cs[rnd((int)cs.size())];
        switch (rnd(7)) {
            case 0: c.x += rnd(9) - 4; break;
            case 1: c.y += rnd(9) - 4; break;
            case 2: c.col ^= 1 << rnd(24); break;
            case 3: cs.erase(cs.begin() + rnd((int)cs.size())); break;
            case 4: cs.insert(cs.begin() + rnd((int)cs.size() + 1), make()); break;
            case 5: c.a = rnd(6); break;
            default: c.bump = rnd(300); break;
        }
    }
    static int dent(const C& c, int i) { return i >= c.bump && i < c.bump + 8 ? 17 : 0; }
    void draw(gfx::Canvas& cv) {
        cv.begin(rnd(30) == 0 ? 0x102030 : 0x0B0D10);
        static const gfx::Font* kFonts[] = {&gfx::fonts::kDisplay600_16, &gfx::fonts::kDisplay700_22, &gfx::fonts::kMono400_16};
        int depth = 0;
        for (const C& c : cs) {
            switch (c.kind) {
                case 0: cv.fill(c.x, c.y, c.w, c.h, c.col, c.b < 128 ? 255 : c.b, c.a * 4); break;
                case 1: cv.stroke(c.x, c.y, c.w, c.h, 1 + c.a, c.col, c.b & 1, 255, c.a * 3); break;
                case 2: cv.text(*kFonts[c.a % 3], c.x, c.y, c.s.c_str(), c.col, (gfx::Align)(c.b % 3), (c.b % 5) * 8 - 8, c.b & 8 ? c.w : 0); break;
                case 3: {
                    std::vector<int16_t> ys((size_t)c.w);
                    for (int i = 0; i < c.w; ++i) ys[(size_t)i] = (int16_t)(c.y + (int)(c.h * sin((i + c.b) * 0.05)) + dent(c, i));
                    cv.curve(c.x, ys.data(), c.w, 1 + c.a, c.col, c.b & 1 ? c.y + c.h : -1, c.col ^ 0x404040, 120);
                    break;
                }
                case 4: {
                    std::vector<int16_t> lo((size_t)c.w), hi((size_t)c.w);
                    std::vector<uint8_t> pick((size_t)c.w);
                    for (int i = 0; i < c.w; ++i) { lo[(size_t)i] = (int16_t)(c.y + (i * 7 + c.b) % 30 + dent(c, i)); hi[(size_t)i] = (int16_t)(lo[(size_t)i] + (i * 13) % 40); pick[(size_t)i] = (uint8_t)(i % 3 == 0); }
                    if (c.b & 1) for (int i = 0; i < c.w; ++i) { lo[(size_t)i] = (int16_t)(c.y + dent(c, i)); hi[(size_t)i] = (int16_t)(i % 3 == c.a % 4 ? lo[(size_t)i] : c.y + c.h); pick[(size_t)i] = c.a & 1; }   // bars of one colour with gaps between, the most of a tile inside them
                    if (c.a & 2) for (int i = 0; i < c.w; ++i) if (i % 11) pick[(size_t)i] |= gfx::Canvas::kLeads;
                    if (c.a & 4) cv.columns(c.x, lo.data(), hi.data(), pick.data(), c.w / 3, c.col, c.col ^ 0xFFFFFF, 3);
                    else cv.columns(c.x, lo.data(), hi.data(), pick.data(), c.w, c.col, c.col ^ 0xFFFFFF);
                    break;
                }
                case 5: cv.hatch(c.x, c.y, c.w, c.h, c.col, 60 + c.b / 2); break;
                case 6: if (depth < 3) { cv.pushClip(c.x, c.y, c.w * 2, c.h * 3); ++depth; } break;
                case 7: if (depth > 0) { cv.popClip(); --depth; } break;
                case 10: {   // a live line, between the pixels
                    std::vector<int16_t> ys((size_t)c.w);
                    for (int i = 0; i < c.w; ++i) ys[(size_t)i] = (int16_t)(gfx::Canvas::kFine * (c.y + c.h * sin((i + c.b) * 0.05) + dent(c, i)));
                    cv.line(c.x, ys.data(), c.w, 2 + c.a, c.col, c.b & 1 ? c.y + c.h : -1, c.col ^ 0x404040, 120);
                    break;
                }
                case 9: {   // a scene at a third, over its picture (the empty WORLD page)
                    cv.pushClip(c.x, c.y, c.w, c.h);
                    if (const gfx::Backdrop* bd = views::backdropOf(core::unit::Loom)) cv.picture(c.x - 9, c.y - 9, bd->w, bd->h, *bd, 0, 0);
                    else ok(false, "no Loom backdrop to draw");
                    cv.beginSmall(c.x, c.y, 1);
                    int16_t ys[200];
                    for (int i = 0; i < 200; ++i) ys[i] = (int16_t)((i * 3 + c.b) % 150);
                    for (int i = 0; i < 12; ++i) cv.fill(i * 60 - 30 + dent(c, i), i * 31 - 20, 3 + 9 * c.a, 30, c.col + i, i & 1 ? 255 : c.b, i == 5 ? 9 : 0);
                    cv.stroke(30, 30, 200, 90, 3, c.col);
                    cv.curve(c.b, ys, 200, 3, c.col, 200, c.col ^ 0x404040, 120);
                    cv.endSmall();
                    cv.popClip();
                    break;
                }
                default: cv.fill(c.x, c.y, 3, c.h, c.col); break;   // a playhead
            }
        }
        while (depth-- > 0) cv.popClip();
    }
};

// Two sheets cut straight from column to column (Canvas::kLeads), one behind the other: no seam between them and nothing of one over the other, and
// where a single column moves, or goes under, the panel follows, also in the tile beside it.
static void cutSheets() {
    constexpr int kCols = gfx::kWidth / 3, kLow = 400;
    static uint8_t arena[64 * 1024];
    gfx::Canvas cv(arena, sizeof arena);
    Pair p;
    int16_t front[kCols], back[kCols], foot[kCols];
    uint8_t pick[kCols];
    std::fill_n(foot, kCols, (int16_t)kLow);
    std::fill_n(pick, kCols, gfx::Canvas::kLeads);
    std::vector<uint16_t> px((size_t)gfx::kWidth * gfx::kHeight);
    int seams = 0, over = 0;
    for (int f = 0; f < 96; ++f) {
        for (int i = 0; i < kCols; ++i) front[i] = (int16_t)(260 + (i * 5) % 40), back[i] = (int16_t)(200 + (i / 20 % 2 ? 120 : 0) + (i * 7) % 30);   // (every other piece of it lies hidden)
        front[f % 48 + 20] -= 90;
        back[f % 48 + 40] = (int16_t)(f & 1 ? 390 : 150);
        cv.begin(0u);
        cv.columns(0, front, foot, pick, kCols, 0xff0000, 0xff0000, 3);
        cv.columns(0, back, front, pick, kCols, 0x00ff00, 0x00ff00, 3);
        p.present(cv, "cut sheets, one column moved, " + std::to_string(f));
        for (int y = 0; y < gfx::kHeight; y += 27) cv.raster(&px[(size_t)y * gfx::kWidth], y, 27);
        for (int x = 0; x < 3 * (kCols - 1); ++x) {
            const int i = x / 3, o = x % 3, y0 = front[i] + (front[i + 1] - front[i]) * o / 3;
            const auto at = [&](int y) { return px[(size_t)y * gfx::kWidth + (size_t)x]; };
            over += at(y0) != gfx::rgb565(0xff0000);
            seams += back[i] < front[i] && back[i + 1] < front[i + 1] && at(y0 - 1) != gfx::rgb565(0x00ff00);
        }
    }
    ok(!seams && !over, "cut sheets meet: " + std::to_string(seams) + " seams, " + std::to_string(over) + " px of the front one covered");
}

// The signatures hash every byte of a command: what the arena held before must not show through (payload padding), on any target.
static void byteStability() {
    static uint8_t a[64 * 1024], b[64 * 1024];
    memset(a, 0xA5, sizeof(a));
    memset(b, 0x5A, sizeof(b));
    gfx::Canvas ca(a, sizeof(a)), cb(b, sizeof(b));
    for (gfx::Canvas* cv : {&ca, &cb}) {
        Rig r;
        for (const auto& [n, setup] : screenStates()) if (n == "step1") setup(r);
        drawScene(*cv, "step1", r);
    }
    ok(ca.used() == cb.used() && ca.used() > 0, "the same frame takes the same arena bytes");
    ok(memcmp(a, b, ca.used()) == 0, "the same frame is the same bytes, whatever the arena held");
}

// The message of a slow card operation goes over the last frame (gfx::drawToast, main's showBusy): on every screen it is the picture a whole new frame
// would have been, whatever message was there before.
static void toastOver() {
    using board::Lcd;
    static uint8_t arena2[sizeof(gArena)];
    static uint32_t a[Lcd::kTilesX * Lcd::kStrips], b[Lcd::kTilesX * Lcd::kStrips];
    for (const auto& [name, setup] : screenStates()) {
        Rig r;
        setup(r);
        gfx::Canvas over(gArena, sizeof(gArena)), whole(arena2, sizeof(arena2));
        drawScene(over, name, r);
        for (const app::Toast t : {app::Toast::LoadingSamples, app::Toast::Saving}) {
            r.ui->say(t);
            gfx::drawToast(over, *r.ui);
            gfx::drawScreen(whole, *r.ui);
            over.signatures(a, Lcd::kTileW, Lcd::kStripRows, Lcd::kTilesX, Lcd::kStrips);
            whole.signatures(b, Lcd::kTileW, Lcd::kStripRows, Lcd::kTilesX, Lcd::kStrips);
            ok(!memcmp(a, b, sizeof a), name + ": a message over the last frame is the whole frame with it");
        }
    }
}

// Another World's backdrop: with pictureUs set, the frame ends early and the next ones send the rest. The top of each picture is always the newest,
// the panel ends as the plain presenter's, and a World changed again before it is all out leaves nothing of the one between.
static void anotherWorld() {
    using board::Lcd;
    constexpr int kTop = Lcd::kFirstStrips * Lcd::kStripRows;
    Pair p;
    gfx::Canvas cv(gArena, sizeof(gArena));
    const auto draw = [&](core::UnitId world, int mark) {
        const gfx::Backdrop* bd = testBackdrops().find(world);
        ok(bd != nullptr, "a World's backdrop to draw");
        if (!bd) return;
        cv.begin(*bd);
        cv.fill(20 + mark * 40, 20, 30, 30, 0xf0c060);      // a knob's mark
        cv.fill(20 + mark * 40, 400, 30, 30, 0xf0c060);     // and something of the scene
    };
    const auto go = [&] {   // a frame as main sends it, and whether it left some of itself owed
        const size_t at = gLcdBus.writes.size();
        p.lcd.start(cv);
        while (!p.lcd.resume(1)) {}
        for (size_t i = at; i < gLcdBus.writes.size(); ++i) Pair::put(p.panel, gLcdBus.writes[i]);
        ok(p.lcd.tilesSent == gLcdBus.writes.size() - at, "another World: tilesSent counts this picture's");
        return p.lcd.owed();
    };
    const auto differ = [&](int rows) {   // pixels of the panel's first rows that are not the picture drawn last
        p.ref.wake();
        const size_t from = p.ref.writes.size();
        p.ref.present(cv);
        for (size_t i = from; i < p.ref.writes.size(); ++i) Pair::put(p.refPanel, p.ref.writes[i]);
        long n = 0;
        for (size_t i = 0; i < (size_t)rows * gfx::kWidth; ++i) n += p.panel[i] != p.refPanel[i];
        return n;
    };
    draw(core::unit::Loom, 0);
    ok(!go() && differ(gfx::kHeight) == 0, "the first picture goes whole");
    p.lcd.pictureUs = 1;   // a strip is longer than this: every picture ends as early as it may
    draw(core::unit::Loom, 1);
    ok(go() && differ(kTop) == 0, "over the same backdrop a picture that takes too long ends early too, its top the newest");
    draw(core::unit::Loom, 1);
    go();
    ok(!p.lcd.owed() && differ(gfx::kHeight) == 0, "and the next one, with nothing new, sends the rest of it");
    draw(core::unit::Loom, 1);
    ok(!go(), "with nothing to send, nothing is owed");
    draw(core::unit::Tombola, 1);
    ok(go() && differ(gfx::kHeight) > 0, "another World's is not all there after one picture");
    int pictures = 1;
    for (; p.lcd.owed() && pictures < 100; ++pictures) {   // the knob goes on turning for a while
        draw(core::unit::Tombola, pictures < 30 ? 2 + pictures % 9 : 2);
        go();
        ok(differ(kTop) == 0, "the top is the newest in every picture");
    }
    ok(!p.lcd.owed() && differ(gfx::kHeight) == 0, "another World is all there in the end (" + std::to_string(pictures) + " pictures)");
    draw(core::unit::Tombola, 3);
    go(); go();
    ok(!p.lcd.owed() && differ(gfx::kHeight) == 0, "and a mark that moved is there after its two pictures");
    // working a picture out is part of its time: one that used it all up sends the least a picture may
    p.lcd.pictureUs = 200000;   // (far more than a frame takes here)
    draw(core::unit::Loom, 3);
    ok(!go(), "a picture within its time goes whole");
    p.lcd.drawing();
    draw(core::unit::Tombola, 3);
    std::this_thread::sleep_for(std::chrono::milliseconds(210));   // (a page that took this long to work out)
    ok(go() && p.lcd.lastPresentUs >= 200000 && differ(kTop) == 0, "and one that took its time to work out ends early, its top the newest");
    draw(core::unit::Tombola, 3);
    ok(!go() && differ(gfx::kHeight) == 0, "the next has its own time, and sends the rest");
    // so is what the main loop does between its passes (the card being read, a pedal over a whole song)
    draw(core::unit::Loom, 3);
    const size_t before = gLcdBus.writes.size();
    p.lcd.start(cv);
    ok(!p.lcd.resume(1), "a picture of many passes");
    std::this_thread::sleep_for(std::chrono::milliseconds(210));
    while (!p.lcd.resume(1)) {}
    for (size_t i = before; i < gLcdBus.writes.size(); ++i) Pair::put(p.panel, gLcdBus.writes[i]);
    ok(p.lcd.owed() && p.lcd.lastPresentUs < 200000 && differ(kTop) == 0, "a slow pass between two of its own ends it early, its top the newest");
    draw(core::unit::Loom, 3);
    ok(!go() && differ(gfx::kHeight) == 0, "and the next sends the rest");
    p.lcd.pictureUs = 1;
    // a scene that changes everywhere in every picture (a knob that recolours it): no part of it waits longer than the pictures one whole one takes
    std::vector<int> waited((size_t)Lcd::kStrips), worst((size_t)Lcd::kStrips);
    for (int i = 0; i < 200; ++i) {
        draw(core::unit::Tombola, 3);
        for (int s = 0; s < Lcd::kStrips; ++s) cv.fill(600, s * Lcd::kStripRows, 32, Lcd::kStripRows, 0x101010u * (uint32_t)(i % 13 + 1));
        go();
        p.ref.wake();
        const size_t from = p.ref.writes.size();
        p.ref.present(cv);
        for (size_t k = from; k < p.ref.writes.size(); ++k) Pair::put(p.refPanel, p.ref.writes[k]);
        for (int s = 0; s < Lcd::kStrips; ++s) {
            const size_t at = (size_t)s * Lcd::kStripRows * gfx::kWidth + 610;
            waited[(size_t)s] = p.panel[at] == p.refPanel[at] ? 0 : waited[(size_t)s] + 1;
            worst[(size_t)s] = std::max(worst[(size_t)s], waited[(size_t)s]);
        }
    }
    const int longest = *std::max_element(worst.begin(), worst.end());
    ok(longest <= Lcd::kStrips - Lcd::kFirstStrips, "every strip has its turn (the longest wait: " + std::to_string(longest) + " pictures of one strip each)");
    draw(core::unit::Tombola, 3);
    for (int i = 0; i < 100 && (go() || i == 0);) ++i;
    ok(!p.lcd.owed() && differ(gfx::kHeight) == 0, "and when it rests it is all there");
    // changed again half way, to a third and back to the first
    for (const core::UnitId world : {core::unit::Loom, core::unit::Tombola, core::unit::Loom, core::unit::Tombola}) {
        draw(world, 4);
        for (int i = 0; i < 9; ++i) go();
    }
    int more = 0;
    while (p.lcd.owed() && more++ < 100) go();
    ok(differ(gfx::kHeight) == 0, "Worlds changed half way: only the last is there");
    draw(core::unit::Loom, 5);
    go();
    p.lcd.present(cv);   // a message before a slow card operation goes at once, whatever is owed
    ok(!p.lcd.owed(), "present() leaves nothing owed");
}

// A new place uncovered a few tiles at a time (gfx::Canvas::open): beside what is open the panel keeps the old picture, and it ends as the new one, also
// when the place changes again half way, from the other side.
static void uncovered() {
    using board::Lcd;
    Pair p;
    gfx::Canvas cv(gArena, sizeof(gArena));
    std::vector<uint16_t> want((size_t)gfx::kWidth * gfx::kHeight);
    const auto show = [&](core::UnitId world, int mark, int x0, int x1, const std::string& what) {
        const gfx::Backdrop* bd = testBackdrops().find(world);
        if (!bd) { ok(false, "a World's backdrop to draw"); return; }
        cv.begin(*bd);
        cv.fill(20 + mark * 90, 200, 60, 60, 0xf0c060);   // something that moves while it opens
        cv.open(x0, x1);
        const size_t at = gLcdBus.writes.size();
        p.lcd.present(cv);
        for (size_t i = at; i < gLcdBus.writes.size(); ++i) Pair::put(p.panel, gLcdBus.writes[i]);
        for (int y = 0; y < gfx::kHeight; y += Lcd::kStripRows) cv.raster(&want[(size_t)y * gfx::kWidth], y, Lcd::kStripRows, x0, x1);
        ok(p.panel == want, what);
        ok((int)p.lcd.tilesRastered <= (x1 - x0) / Lcd::kTileW * Lcd::kStrips, what + ": only what is open is drawn");
    };
    constexpr int kW = gfx::kWidth, kStep = 5 * gfx::Canvas::kOpenBy;
    show(core::unit::Loom, 0, 0, kW, "the first place, whole");
    for (int w = kStep; w <= kW; w += kStep) show(core::unit::Tombola, w / kStep, kW - w, kW, "uncovered from the right, " + std::to_string(w));
    show(core::unit::Tombola, 2, 0, kW, "and it goes on");
    for (int w = kStep; w <= kW / 2; w += kStep) show(core::unit::Loom, w / kStep, 0, w, "from the left, " + std::to_string(w));
    for (int w = kStep; w <= kW; w += kStep) show(core::unit::Fireflies, w / kStep, kW - w, kW, "another half way, " + std::to_string(w));
    show(core::unit::Fireflies, 1, 0, kW, "and it is all there");
    // one recording, held, opened further each time: only the strip the edge has crossed goes out
    const gfx::Backdrop* bd = testBackdrops().find(core::unit::Loom);
    if (!bd) return;
    cv.begin(*bd);
    cv.fill(200, 200, 60, 60, 0xf0c060);
    for (int x = kW - 64; x >= 0; x -= 64) {
        if (x == kW - 64) { cv.open(x, kW); cv.edge(4, 0xffffff); cv.hold(7); }
        else { ok(cv.heldFor(7) && !cv.heldFor(8), "the recording is held, by its number"); cv.openHeld(x, kW); }
        const size_t at = gLcdBus.writes.size();
        p.lcd.present(cv);
        for (size_t i = at; i < gLcdBus.writes.size(); ++i) Pair::put(p.panel, gLcdBus.writes[i]);
        ok((int)p.lcd.tilesSent <= 3 * Lcd::kStrips, "opened further, two tiles and the one the edge has left: " + std::to_string(p.lcd.tilesSent));
    }
    cv.begin(*bd);
    ok(!cv.heldFor(7), "a new recording lets go of it");
    cv.fill(200, 200, 60, 60, 0xf0c060);
    for (int y = 0; y < gfx::kHeight; y += Lcd::kStripRows) cv.raster(&want[(size_t)y * gfx::kWidth], y, Lcd::kStripRows);
    ok(p.panel == want, "and open it is the picture itself, with no edge left on it");
}

int main() {
    shippedPresets();
    anotherWorld();
    uncovered();
    byteStability();
    cutSheets();
    toastOver();

    Pair p;
    {   // power-on: the mark is the panel's first frame, and all of it goes
        gfx::Canvas cv(gArena, sizeof(gArena));
        gfx::drawSplash(cv, gfx::SplashState{});
        p.present(cv, "the start-up mark");
        ok(p.lcd.tilesSent == board::Lcd::kStrips * board::Lcd::kTilesX, "the start-up mark: every tile");
    }

    // one pass a frame (the firmware's default)
    scenes(p, 0, "");
    const long f1 = p.frames;
    printf("scenes + animation, %ld frames: Lcd %.0f us/frame, plain presenter %.0f us/frame; %.1f tiles sent, %.1f rasterised a frame (of %d)\n",
           f1, p.lcdUs / f1, p.refUs / f1, (double)p.sentTotal / f1, (double)p.rasteredTotal / f1, board::Lcd::kStrips * board::Lcd::kTilesX);

    // the forced full resend: waking from the screen saver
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

        // a frame given up half way (a new start() over it): the next is sent whole
        Rig r2;
        r2.stepNext();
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
    printf("pixels sent: %ld, the plain presenter %ld (%.0f%%)\n", p.px, p.refPx, 100.0 * (double)p.px / (double)p.refPx);

    printf("%ld frames, %d of %d checks failed\n", p.frames, fails, checks);
    return fails ? 1 : 0;
}
