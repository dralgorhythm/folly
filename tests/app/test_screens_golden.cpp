// The golden-image gate for the panel's screens: every state of ScreenStates.h (all ten modes and their sub-views) drawn through the firmware's own
// code and strip rasteriser, held against the reference images committed in tests/app/golden/.  Any difference fails: a refactor that must not
// change a pixel (the extractions out of app::Ui) keeps this green with NO change in tests/app/golden/.
//
//   ctest --test-dir tests/build -R screens_golden              the gate
//   DBOY_UPDATE_GOLDEN=1 tests/build/screens_golden_test        rewrite the references (.pgm and .hash): for a change that MEANS to change what
//                                                               the screen shows. Look at the changed .pgm files in the review, and say why.
//   tests/build/render_screens <dir> [state ...]                the same states as colour PPM files, to look at
//
// A reference is two things: golden/<state>.pgm, the picture in grey (P5, full size: it opens in any viewer, and a difference is located in it),
// and golden/<state>.hash, the FNV-1a of the exact RGB565 frame (so a change of colour alone, with the same grey, fails too). A file each, not one
// list: two PRs that change different screens never conflict.
// On a failure the picture drawn is written as golden_actual/<state>.pgm (in the working directory) beside the reference's name, with how many
// pixels differ and where.
// The states are the host's: the library of content/presets, HostServices' clock and dice. Floating point is the host's with fused multiply-add
// (tests/CMakeLists.txt turns it on for x86-64, #61): the goldens hold on Apple clang and on CI's g++. A pixel that moves on another compiler is a bug to
// find, not a reason to regenerate.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <map>

#include "core/capacity/Screen.h"
#include "ScreenStates.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

static uint64_t fnv1a(const std::vector<uint16_t>& fb) {
    uint64_t h = 1469598103934665603ull;
    for (uint16_t p : fb) { h ^= p & 0xFF; h *= 1099511628211ull; h ^= p >> 8; h *= 1099511628211ull; }
    return h;
}

// RGB565 to grey (Rec. 601 weights, in integers: the same everywhere)
static std::vector<uint8_t> grey(const std::vector<uint16_t>& fb) {
    std::vector<uint8_t> g(fb.size());
    for (size_t i = 0; i < fb.size(); ++i) {
        const int p = fb[i], r = ((p >> 11) & 31) * 255 / 31, gr = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
        g[i] = (uint8_t)((r * 299 + gr * 587 + b * 114) / 1000);
    }
    return g;
}

static bool writePgm(const std::string& path, const std::vector<uint8_t>& g) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fprintf(f, "P5\n%d %d\n255\n", gfx::kWidth, gfx::kHeight);
    const bool done = fwrite(g.data(), 1, g.size(), f) == g.size();
    return fclose(f) == 0 && done;
}

static bool readPgm(const std::string& path, std::vector<uint8_t>& g) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    int w = 0, h = 0, max = 0;
    bool good = fscanf(f, "P5 %d %d %d", &w, &h, &max) == 3 && w == gfx::kWidth && h == gfx::kHeight && max == 255;
    if (good) {
        fgetc(f);
        g.resize((size_t)w * h);
        good = fread(g.data(), 1, g.size(), f) == g.size();
    }
    fclose(f);
    return good;
}

// tests/app/text_cuts.txt: "<state> <ceiling>" lines, # comments
static std::map<std::string, int> readCuts(const std::string& path) {
    std::map<std::string, int> m;
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return m;
    char line[256], name[128];
    int n = 0;
    while (fgets(line, sizeof line, f))
        if (line[0] != '#' && sscanf(line, "%127s %d", name, &n) == 2) m[name] = n;
    fclose(f);
    return m;
}

static std::map<std::string, uint64_t> readHashes(const std::string& dir) {
    std::map<std::string, uint64_t> m;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".hash") continue;
        FILE* f = fopen(e.path().c_str(), "r");
        unsigned long long h = 0;
        ok(f && fscanf(f, "%llx", &h) == 1, e.path().filename().string() + " holds a hash");
        if (f) fclose(f);
        m[e.path().stem().string()] = h;
    }
    return m;
}

// C4 rule 1 (views/View.h): a view's draw is a pure function of its state's bytes. Take one frame's state, draw it, then draw a byte copy
// at another address with the original scribbled over: the display lists and every tile signature must match.
static void viewIsPureDraw(const std::string& name) {
    alignas(8) static uint8_t arenaA[64 * 1024], arenaB[64 * 1024];
    alignas(8) static uint8_t st[cap::kViewStateBytes], copy[cap::kViewStateBytes];
    constexpr int kTile = 30, kTx = gfx::kWidth / kTile, kTy = gfx::kHeight / kTile;
    static uint32_t sigA[kTx * kTy], sigB[kTx * kTy];
    Rig r;
    for (const auto& [n, setup] : screenStates())
        if (n == name) setup(r);
    r.ui->settle();
    const views::ViewDesc& v = views::kWorld;
    v.frame(*r.ui, st);
    gfx::Canvas a(arenaA, sizeof(arenaA)), b(arenaB, sizeof(arenaB));
    a.begin(0u);
    v.draw(a, st, views::Rect{0, 0, gfx::kWidth, gfx::kHeight});
    memcpy(copy, st, v.stateBytes);
    memset(st, 0xA5, sizeof(st));
    b.begin(0u);
    v.draw(b, copy, views::Rect{0, 0, gfx::kWidth, gfx::kHeight});
    a.signatures(sigA, kTile, kTile, kTx, kTy);
    b.signatures(sigB, kTile, kTile, kTx, kTy);
    ok(a.used() == b.used() && memcmp(arenaA, arenaB, a.used()) == 0, name + ": C4 rule 1, a byte copy of the view's state draws the same display list");
    ok(memcmp(sigA, sigB, sizeof(sigA)) == 0, name + ": C4 rule 1, ... and the same tile signatures");
}

// Every knob of an effect, and of COLOUR, moves its picture (an engine's own pages: test_scenes.cpp): low, middle and high of its travel are three different drawings (the capsules are left
// out of the comparison). What is not drawn is named here, with why.
static void everyKnobIsDrawn() {
    using namespace app;
    std::vector<uint16_t> fb;
    int left = 316;   // right of FX's row list
    const auto pictureOf = [&](const std::function<void(Rig&)>& setup) {
        renderScreen("knob drawn", setup, fb);
        std::vector<uint16_t> in;   // the picture alone: right of `left`, under the page's title, over the pill
        for (int y = 130; y < 440; ++y) in.insert(in.end(), fb.begin() + y * gfx::kWidth + left, fb.begin() + (y + 1) * gfx::kWidth);
        return fnv1a(in);
    };
    const auto differs = [&](const std::string& knob, const std::function<void(Rig&, int)>& set, int lo, int hi) {
        std::set<uint64_t> seen;
        for (int v : {lo, lo + (hi - lo) / 3, hi}) seen.insert(pictureOf([&](Rig& r) { set(r, v); }));
        const size_t want = hi - lo < 2 ? 2 : 3;
        ok(seen.size() >= want, knob + ": turning it changes its picture (" + std::to_string(seen.size()) + " different drawings of " + std::to_string(want) + ")");
    };
    struct Fx { int view, row; uint32_t unseen; };   // unseen: a bit for each knob with no picture
    static const Fx kPictures[] = {
        {FX_DELAY, FxMode::ROW_SEND_A, 1u << 1},                // TIME: MODE is a note length here (FREE is tried on its own below)
        {FX_REVERB, FxMode::ROW_SEND_B, 0},
        {FX_CHORUS, FxMode::ROW_SEND_A, 0},
        {FX_COMP, FxMode::ROW_COMP, 1u << 7},                   // SC HPF: what the detector hears, not what comes out
        {FX_AMP, FxMode::ROW_INSERT, 0},
        {FX_PUNCH, FxMode::ROW_MIX, 1u << kPunchModel | 1u << kPunchLow | 1u << kPunchMid | 1u << kPunchHigh | 1u << kPunchDrive | 1u << kPunchBits | 1u << kPunchRate | 1u << kPunchInto},   // MODEL is on SETUP's row; the mix's tone has its knobs on MIX (#1187), and what comes after the filter gets its own on the pages beside it
    };
    for (const Fx& p : kPictures)
        for (int i = 0; i < fxCount(p.view); ++i) {
            if (p.unseen >> i & 1u) continue;
            const FxParamDef& d = fxDef(p.view, i);
            differs(std::string(fxViewName(p.view)) + " " + d.name, [&](Rig& r, int v) {
                if (p.view == FX_CHORUS) { r.pj->fx.slots[0] = SLOT_CHORUS; r.pj->fx.chorus[3] = 60; }
                if (p.view == FX_COMP) r.pj->fx.comp[0] = 1;
                if (p.view == FX_AMP) r.pj->fx.amp[r.ui->part()][0] = 2;
                if (p.view == FX_PUNCH) r.pj->fx.punch[kPunchAmount] = 30;
                fxValues(r.pj->fx, p.view, r.ui->part())[i] = (int16_t)v;
                r.fxRow(p.row);
            }, 0, fxMax(d));
        }
    differs("DELAY TIME, MODE at FREE", [](Rig& r, int v) { r.pj->fx.delay[0] = 0; r.pj->fx.delay[1] = (int16_t)v; r.fxRow(FxMode::ROW_SEND_A); }, 0, 127);
    // A page you play from, each knob turned from one end of its travel to the other: FX's desk. (MIX draws the sound: test_scenes.cpp turns its sixteen while the lanes play)
    struct Played { const char* page; Key key; int from; };
    left = 0;
    for (const Played& p : {Played{"FX DESK", Key::ModK, 0}})
        for (int e = p.from; e < 8; ++e)
            differs(std::string(p.page) + " knob " + std::to_string(e + 1), [&](Rig& r, int v) {
                r.key(p.key);
                for (int k = 0; k < 40; ++k) r.ui->turn(e, -8);
                for (int k = 0; k < v; ++k) r.ui->turn(e, 8);
            }, 0, 9);
    left = 316;
    namespace col = engines::colour;
    for (int i = 0; i < col::kParams; ++i) {
        if (i == col::ENV_DECAY || i == col::LOUD || i >= col::kOfSound) continue;   // the bead's pace, seen in time; no knob; the lane's own, which MIX draws
        differs(std::string("COLOUR ") + col::kParamDefs[i].name, [&](Rig& r, int v) {
            int16_t* c = r.sound(0).colour;
            c[col::FILTER] = -400;
            r.pj->fx.comp[kFxDuckSource] = 3;   // (another lane: the source never ducks itself)
            c[i] = (int16_t)v;
            r.key(Key::Grit);
        }, col::kParamDefs[i].lo, col::kParamDefs[i].hi);
    }
}

// An outline is the same on its left and right and on its top and bottom, whichever columns are sent.
static void outlinesAreWhole() {
    static uint8_t arena[4096];
    constexpr int kRows = 60;
    static uint16_t whole[gfx::kWidth * kRows], part[gfx::kWidth * kRows];
    struct Box { int w, h, width, radius; };
    for (const Box& b : {Box{155, 49, 1, 14}, Box{84, 38, 1, 19}, Box{60, 40, 2, 0}, Box{61, 41, 3, 2}}) {
        const int x = 100, y = 5;
        const std::string name = "an outline " + std::to_string(b.w) + "x" + std::to_string(b.h) + ", corner " + std::to_string(b.radius);
        gfx::Canvas cv(arena, sizeof(arena));
        cv.begin(0);
        cv.stroke(x, y, b.w, b.h, b.width, 0xffffff, false, 255, b.radius);
        cv.raster(whole, 0, kRows);
        const auto at = [&](int px, int py) { return whole[(y + py) * gfx::kWidth + x + px]; };
        bool mirrored = true;
        for (int py = 0; py < b.h; ++py)
            for (int px = 0; px < b.w; ++px) mirrored = mirrored && at(px, py) == at(b.w - 1 - px, py) && at(px, py) == at(px, b.h - 1 - py);
        ok(mirrored, name + ": both sides and both ends are the same");
        bool same = true;
        for (int from = x - 1; from < x + b.w; from += 7) {   // count-ok: any narrow range of columns
            cv.raster(part, 0, kRows, from, from + 7);
            for (int py = 0; py < kRows; ++py)
                for (int px = from; px < from + 7; ++px) same = same && part[py * gfx::kWidth + px] == whole[py * gfx::kWidth + px];
        }
        ok(same, name + ": a few columns of it are drawn as they are in the whole");
    }
}

// The theme read at arm's length: each text colour against the page behind it, as WCAG measures contrast. What a page dims on top of this is judged by eye.
static double luminance(uint32_t c) {
    const auto lin = [](uint32_t v) { const double x = (v & 255) / 255.0; return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c >> 16) + 0.7152 * lin(c >> 8) + 0.0722 * lin(c);
}

static void themeIsReadable() {
    using namespace gfx::page;
    const struct { const char* name; uint32_t ink, paper; double least; } pairs[] = {
        {"kInk", kInk, kScreenBg, 7}, {"kRoVal", kRoVal, kScreenBg, 7}, {"kDim", kDim, kScreenBg, 4.5}, {"kWarn", kWarn, kScreenBg, 4.5},
        {"kOffText", kOffText, kScreenBg, 3}, {"a knob that is off", gfx::mix(kCapInk, kCapFill, kOpacityOff), kCapFill, 4.5},
        {"a card's name", kCardInk, kCardStock, 7}, {"a card's line", kCardLine, kCardStock, 4.5},
        {"a WHEN band", kCardInk, slotColour(app::CardSlot::When), 3}, {"a WHAT band", kCardInk, slotColour(app::CardSlot::What), 3},
        {"a WHERE band", kCardInk, slotColour(app::CardSlot::Where), 3},
    };
    for (const auto& p : pairs) {
        const double a = luminance(p.ink), b = luminance(p.paper), c = (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
        ok(c >= p.least, std::string(p.name) + ": contrast " + std::to_string(c) + " to 1, at least " + std::to_string(p.least) + " is wanted");
    }
}

int main() {
    themeIsReadable();
    const std::string dir = DBOY_GOLDEN_DIR;
    const bool update = getenv("DBOY_UPDATE_GOLDEN") && *getenv("DBOY_UPDATE_GOLDEN") && *getenv("DBOY_UPDATE_GOLDEN") != '0';
    shippedPresets();   // the library, as the card would give it

    for (const char* s : {"world_fireflies", "world_sandpile", "world_ringing", "world_loom", "world_constellation", "world_tombola", "world_traffic", "world_empty"}) viewIsPureDraw(s);
    everyKnobIsDrawn();
    outlinesAreWhole();

    const std::map<std::string, uint64_t> want = readHashes(dir);
    std::map<std::string, uint64_t> have;
    std::map<std::string, int> cutsHave;
    const std::map<std::string, int> cutsMax = readCuts(dir + "/../text_cuts.txt");
    std::vector<uint16_t> fb;
    size_t mostUsed = 0;
    std::string mostName;
    for (const auto& [name, setup] : screenStates()) {
        ok(!have.count(name), name + ": the state's name is used once");
        int cuts = 0;
        const size_t used = renderScreen(name, setup, fb, &cuts);
        ok(used != (size_t)-1, name + ": the display list fits");
        cutsHave[name] = cuts;
        if (!update || want.count(name)) {   // shrink-only, also when rewriting the references (a new state starts at its own count): a text cut with an ellipsis is a label that doesn't say what it is (AGENTS.md "Every control says what it is")
            const auto c = cutsMax.find(name);
            const int most = c == cutsMax.end() ? 0 : c->second;
            ok(cuts <= most, name + ": " + std::to_string(cuts) + " texts cut with an ellipsis, the ceiling in tests/app/text_cuts.txt is " + std::to_string(most) + ": shorten the words");
            if (cuts < most) printf("%s: %d texts cut, below its ceiling of %d: lower it in tests/app/text_cuts.txt (DBOY_UPDATE_GOLDEN=1)\n", name.c_str(), cuts, most);
        }
        ok(used <= gfx::kFrameArenaBytes, name + ": the display list fits the board's frame arena (gfx::kFrameArenaBytes, " + std::to_string(gfx::kFrameArenaBytes) + " B): " + std::to_string(used));
        if (used != (size_t)-1 && used > mostUsed) { mostUsed = used; mostName = name; }
        const std::vector<uint8_t> g = grey(fb);
        have[name] = fnv1a(fb);
        if (update) { ok(writePgm(dir + "/" + name + ".pgm", g), name + ": reference written"); continue; }

        std::vector<uint8_t> ref;
        if (!readPgm(dir + "/" + name + ".pgm", ref)) { ok(false, name + ".pgm is not in tests/app/golden (or is not a " + std::to_string(gfx::kWidth) + "x" + std::to_string(gfx::kHeight) + " P5): DBOY_UPDATE_GOLDEN=1 writes it"); continue; }
        size_t wrong = 0;
        int x0 = gfx::kWidth, y0 = gfx::kHeight, x1 = -1, y1 = -1;
        for (int y = 0; y < gfx::kHeight; ++y)
            for (int x = 0; x < gfx::kWidth; ++x)
                if (g[(size_t)y * gfx::kWidth + x] != ref[(size_t)y * gfx::kWidth + x]) {
                    ++wrong;
                    if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
                }
        const auto it = want.find(name);
        if (wrong) {
            ok(false, name + ": " + std::to_string(wrong) + " pixels differ from its reference, in x " + std::to_string(x0) + ".." + std::to_string(x1) + ", y " + std::to_string(y0) + ".." + std::to_string(y1));
            mkdir("golden_actual", 0755);
            writePgm("golden_actual/" + name + ".pgm", g);
        } else {
            ok(it != want.end() && it->second == have[name], name + ": the picture is the same in grey, but a colour differs (hash)");
        }
    }

    if (update) {
        for (const auto& [name, h] : have) {
            FILE* f = fopen((dir + "/" + name + ".hash").c_str(), "w");
            ok(f != nullptr, name + ".hash written");
            if (f) { fprintf(f, "%016llx\n", (unsigned long long)h); fclose(f); }
        }
        for (const auto& [name, h] : want)   // a state that is gone takes its reference along
            if (!have.count(name)) for (const char* ext : {".hash", ".pgm"}) std::filesystem::remove(dir + "/" + name + ext);
        printf("references of %zu screens written to %s\n", have.size(), dir.c_str());
        FILE* cf = fopen((dir + "/../text_cuts.txt").c_str(), "w");
        ok(cf != nullptr, "text_cuts.txt written");
        if (cf) {
            fprintf(cf, "# texts cut with an ellipsis per screen state: a ceiling that only goes down (test_screens_golden.cpp). States not listed: 0.\n");
            for (const auto& [name, n] : cutsHave) {
                const auto c = cutsMax.find(name);
                const int keep = want.count(name) && c != cutsMax.end() && c->second < n ? c->second : n;   // never raised by a rewrite
                if (keep) fprintf(cf, "%s %d\n", name.c_str(), keep);
            }
            fclose(cf);
        }
    } else {
        // no reference without a state (a renamed or removed state would leave its picture behind)
        for (const auto& [name, h] : want) ok(have.count(name), "golden/" + name + ".hash is no state of ScreenStates.h: DBOY_UPDATE_GOLDEN=1 removes it");
        for (const auto& [name, h] : have) ok(want.count(name), name + ".hash is not in tests/app/golden: DBOY_UPDATE_GOLDEN=1");
    }
    printf("largest display list: %zu B (%s) of the %zu B frame arena\n", mostUsed, mostName.c_str(), gfx::kFrameArenaBytes);
    printf("%zu screens, %d of %d checks failed\n", have.size(), fails, checks);
    return fails ? 1 : 0;
}
