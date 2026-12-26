// World backdrops (gfx/Backdrop.h, issue V01): the stored format, the Canvas drawing live marks over one, and board::Lcd on the fake bus.
//   - the worlds' backdrops (Fireflies, Sandpile, Loom, Traffic), baked by tools/bake_backdrop.py, rasterise bit-identical to the visual package's PNGs: the frame
//     hashes in backdrops/frames.txt come from the PNGs themselves, not from the stored files. Five pictures hold the raster to that; the other files
//     need no row there (the screens' goldens show them). Checked whole, and as the panel receives it
//     (32-px tiles across 3-px art pixels).
//   - A backdrop plus a moving mark sends exactly the tiles whose pixels changed, and only those are rastered; an unchanged frame sends
//     none; a new backdrop is looked at everywhere.
//   - parse() refuses damaged files.
//   - Prints the SDRAM a full shelf takes, for the slice report.
//
//   ctest --test-dir tests/build -R backdrop
#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/capacity/Screen.h"
#include "FakeLcdBus.h"
#include "board/Lcd.h"
#include "gfx/Backdrop.h"
#include "gfx/Canvas.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

static std::vector<uint8_t> readFile(const std::string& path) {
    std::vector<uint8_t> v;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        uint8_t b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
        fclose(f);
    }
    return v;
}

static uint32_t expectedHash(const char* world) {
    const std::vector<uint8_t> t = readFile(std::string(DBOY_BACKDROP_DIR) + "/frames.txt");
    const std::string s(t.begin(), t.end());
    const size_t at = s.find(std::string(world) + " ");
    return at == std::string::npos ? 0 : (uint32_t)strtoul(s.c_str() + at + strlen(world) + 1, nullptr, 16);
}

// FNV-1a over a whole frame's RGB565 pixels, little-endian bytes, row-major (tools/bake_backdrop.py frame_hash)
static uint32_t frameHash(const uint16_t* px) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < gfx::kWidth * gfx::kHeight; ++i) {
        h = (h ^ (px[i] & 255)) * 16777619u;
        h = (h ^ (px[i] >> 8)) * 16777619u;
    }
    return h;
}

static uint8_t gArena[16 * 1024];
static std::vector<uint16_t> gFull(gfx::kWidth * gfx::kHeight), gPanel(gfx::kWidth * gfx::kHeight);

static void rasterFull(const gfx::Canvas& cv, uint16_t* out) {
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(out + y * gfx::kWidth, y, board::Lcd::kStripRows);
}

// what the panel holds after the writes since `from`
static void applyWrites(size_t from) {
    for (size_t i = from; i < gLcdBus.writes.size(); ++i) {
        const LcdWrite& w = gLcdBus.writes[i];
        const int ww = w.x1 - w.x0 + 1;
        for (size_t k = 0; k < w.px.size(); ++k) gPanel[(w.y0 + k / ww) * gfx::kWidth + w.x0 + k % ww] = w.px[k];
    }
}

static std::set<int> tilesWritten(size_t from) {
    std::set<int> t;
    for (size_t i = from; i < gLcdBus.writes.size(); ++i)
        t.insert(gLcdBus.writes[i].y0 / board::Lcd::kStripRows * board::Lcd::kTilesX + gLcdBus.writes[i].x0 / board::Lcd::kTileW);
    return t;
}

static std::set<int> tilesDiffering(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    std::set<int> t;
    for (int y = 0; y < gfx::kHeight; ++y)
        for (int x = 0; x < gfx::kWidth; ++x)
            if (a[y * gfx::kWidth + x] != b[y * gfx::kWidth + x]) t.insert(y / board::Lcd::kStripRows * board::Lcd::kTilesX + x / board::Lcd::kTileW);
    return t;
}

static void testPackage(const char* world, gfx::Backdrop& bd, std::vector<uint8_t>& file) {
    file = readFile(std::string(DBOY_BACKDROP_DIR) + "/" + world + ".nbd");
    ok(gfx::Backdrop::parse(file.data(), file.size(), bd), std::string(world) + ": parses");
    ok(bd.art == 3 && file.size() <= gfx::kBackdropFileMax, std::string(world) + ": 3 px art pixel, under 40 KB");
    gfx::Canvas cv(gArena, sizeof gArena);
    cv.begin(bd);
    rasterFull(cv, gFull.data());
    const uint32_t want = expectedHash(world), got = frameHash(gFull.data());
    ok(want != 0 && got == want, std::string(world) + ": the raster is the package's PNG, bit for bit");
    // the same through the presenter: every tile, rastered over its own column range
    board::Lcd lcd;
    lcd.init();
    const size_t at = gLcdBus.writes.size();
    lcd.present(cv);
    applyWrites(at);
    ok(lcd.tilesSent == (uint32_t)(board::Lcd::kTilesX * board::Lcd::kStrips), std::string(world) + ": the first frame sends every tile");
    ok(frameHash(gPanel.data()) == want, std::string(world) + ": the panel holds the package's PNG, bit for bit");
    printf("  %s: %zu bytes stored, frame %08x\n", world, file.size(), got);
}

static void testMovingMark(const gfx::Backdrop& bd, const gfx::Backdrop& other) {
    board::Lcd lcd;
    lcd.init();
    gfx::Canvas cv(gArena, sizeof gArena);
    std::vector<uint16_t> before(gFull.size());
    auto frame = [&](const gfx::Backdrop& b, int markX) {
        cv.begin(b);
        cv.fill(markX, 205, 18, 18, 0xFFE08A, 255, 9);   // a lit firefly
        cv.fill(markX - 6, 199, 30, 30, 0xFFE08A, 60, 15);   // and its glow
    };
    frame(bd, 300);
    lcd.present(cv);
    rasterFull(cv, before.data());
    int worst = 0;
    for (int step = 1; step <= 12; ++step) {
        frame(bd, 300 + 7 * step);
        rasterFull(cv, gFull.data());
        const std::set<int> want = tilesDiffering(before, gFull);
        const size_t at = gLcdBus.writes.size();
        lcd.present(cv);
        const std::set<int> sent = tilesWritten(at);
        ok(sent == want, "moving mark, step " + std::to_string(step) + ": exactly the tiles whose pixels changed are sent");
        // rastered: only the tiles the mark's footprint (its glow, the larger) left or reached; the backdrop's own tiles are skipped
        std::set<int> touched;
        for (int x : {300 + 7 * (step - 1), 300 + 7 * step})
            for (int ty = 199 / board::Lcd::kStripRows; ty <= (199 + 29) / board::Lcd::kStripRows; ++ty)
                for (int tx = (x - 6) / board::Lcd::kTileW; tx <= (x - 6 + 29) / board::Lcd::kTileW; ++tx) touched.insert(ty * board::Lcd::kTilesX + tx);
        ok(lcd.tilesRastered == touched.size(), "moving mark: only the tiles it left or reached are rastered (" + std::to_string(lcd.tilesRastered) + ")");
        worst = lcd.tilesSent > (uint32_t)worst ? (int)lcd.tilesSent : worst;
        before = gFull;
    }
    size_t at = gLcdBus.writes.size();
    lcd.present(cv);
    ok(gLcdBus.writes.size() == at && lcd.tilesRastered == 0, "the same frame again: nothing rastered, nothing sent");
    // a world switch: every tile's signature moves
    frame(other, 384);
    at = gLcdBus.writes.size();
    lcd.present(cv);
    ok(lcd.tilesRastered == (uint32_t)(board::Lcd::kTilesX * board::Lcd::kStrips), "a new backdrop: every tile is looked at");
    printf("  backdrop + moving mark: at most %d tiles a frame; world switch: %u tiles sent\n", worst, lcd.tilesSent);
}

// A sheet of figures is stored without its blank last rows (tools/bake_backdrop.py). Any window of any sheet draws as it does on the whole one, also where
// it reaches below what is stored: so no scene has to know how much of its sheet there is.
static void testFigures() {
    int sheets = 0, left = 0;
    for (const char* dir : {DBOY_BACKDROP_DIR, DBOY_BACKDROP_DIR "/../../../content/art"})
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            const std::string name = e.path().filename().string();
            if (e.path().extension() != ".nbd") continue;
            const std::vector<uint8_t> file = readFile(e.path().string());
            if (name.size() < 9 || name.compare(name.size() - 9, 9, "_cast.nbd") != 0) {
                ok(file.size() > 7 && !file[6] && !file[7], name + ": a place has all its rows (some pages read its pixels themselves)");
                continue;
            }
            gfx::Backdrop cut, whole;
            if (!gfx::Backdrop::parse(file.data(), file.size(), cut)) { ok(false, name + ": parses"); continue; }
            const size_t half = (size_t)cut.w / 2;
            std::vector<uint8_t> full = file;
            full[6] = full[7] = 0;
            for (int y = cut.h - cut.left; y < cut.h; ++y) full.insert(full.end(), file.end() - (long)half, file.end());
            ok(gfx::Backdrop::parse(full.data(), full.size(), whole) && whole.left == 0, name + ": its whole sheet parses");
            bool blank = cut.left == 0;
            if (!blank) {
                blank = true;
                for (size_t i = 0; i < half; ++i) blank = blank && file[file.size() - half + i] == (cut.px[0] & 15) * 17;
            }
            ok(blank, name + ": what is left out is see-through");
            for (const int sx : {0, cut.w / 2}) {
                const auto draw = [&](const gfx::Backdrop& sheet) {   // half the sheet, all its rows, every way round, still and swinging
                    gfx::Canvas cv(gArena, sizeof gArena);
                    cv.begin(0x203040);
                    for (int i = 0; i < 8; ++i)
                        cv.figure(i % 4 * gfx::kWidth / 4, i / 4 * gfx::kHeight / 2, cut.w / 2, cut.h, sheet, sx, 0, 0xFFE08A, 0xFFFFFF, i % 4, 255, i / 4 * 4, i, 128);
                    std::vector<uint16_t> out(gFull.size());
                    rasterFull(cv, out.data());
                    return out;
                };
                ok(draw(cut) == draw(whole), name + ": every figure as on the whole sheet, from column " + std::to_string(sx));
            }
            ++sheets;
            left += cut.left;
        }
    ok(sheets > 30 && left > 0, "the sheets are there, and some are cut");
    printf("  figures: %d sheets, %d blank rows left out\n", sheets, left);
}

static void testRefusals(const std::vector<uint8_t>& good) {
    gfx::Backdrop bd;
    auto refused = [&](std::vector<uint8_t> f, const char* what) {
        ok(!gfx::Backdrop::parse(f.data(), f.size(), bd) && bd.px == nullptr, std::string("refused: ") + what);
    };
    std::vector<uint8_t> f = good;
    f[0] = 'X'; refused(f, "magic");
    f = good; f.pop_back(); refused(f, "short");
    f = good; f.push_back(0); refused(f, "long");
    f = good; f[4] = 0; refused(f, "art pixel 0");
    f = good; f[4] = 2; refused(f, "size does not fill the screen");
    f = good; f[5] = 17; refused(f, "17 colours");
    f = good; f[6] = 1; refused(f, "a row left out, by its header alone");
    f = good; f[6] = 180; f.resize(gfx::kBackdropHeader); refused(f, "every row left out");
    f = good; f[5] = 2; refused(f, "an index past the colours used");
    ok(!gfx::Backdrop::parse(nullptr, 0, bd), "refused: nothing");
}

int main() {
    gfx::Backdrop fireflies, sandpile;
    std::vector<uint8_t> fFile, sFile;
    testPackage("fireflies", fireflies, fFile);
    testPackage("sandpile", sandpile, sFile);
    ok(fireflies.hash != sandpile.hash, "two pictures, two hashes");
    gfx::Backdrop loom;
    std::vector<uint8_t> lFile;
    testPackage("loom", loom, lFile);
    gfx::Backdrop tombola;
    std::vector<uint8_t> tFile;
    testPackage("tombola", tombola, tFile);   // W07: the browser embeds every file here, as the board loads bd00022.nbd
    ok(tombola.hash != fireflies.hash && tombola.hash != sandpile.hash && tombola.hash != loom.hash, "Tombola's picture is its own");
    gfx::Backdrop traffic;
    std::vector<uint8_t> trFile;
    testPackage("traffic", traffic, trFile);
    ok(traffic.hash != sandpile.hash && traffic.hash != fireflies.hash && traffic.hash != loom.hash && traffic.hash != tombola.hash, "every picture its own hash");
    testMovingMark(fireflies, sandpile);
    testFigures();
    testRefusals(fFile);
    const size_t each = gfx::kBackdropHeader + (size_t)(gfx::kWidth / 3) * (gfx::kHeight / 3) / 2;
    printf("sdram backdrops: %zu bytes for cap::kBackdrops = %d at a 3 px art pixel (%zu each)\n", each * cap::kBackdrops, cap::kBackdrops, each);
    printf("backdrop: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
