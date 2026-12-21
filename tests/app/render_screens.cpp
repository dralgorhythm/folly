// Draws the firmware's screen on the host, in the same states as the mockup reference shots (scratchpad ref/mockref.py), through the
// same strip rasteriser the board uses. Writes <out>/<state>.ppm.   render_screens <out dir> [state ...]
// (the states are in ScreenStates.h; screens_golden_test holds them against committed reference images)
// A state named splash-<phase>-<lit> draws the start-up picture at that moon phase (0..255) with that many stones lit, for the site's title
// screen (web/tools/make_splash.py).
#include "ScreenStates.h"
#include <cstdlib>

static void write(const char* path, const std::vector<uint16_t>& fb) {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", gfx::kWidth, gfx::kHeight);
    for (uint16_t p : fb) {
        const uint8_t r = (uint8_t)(((p >> 11) & 31) * 255 / 31), g = (uint8_t)(((p >> 5) & 63) * 255 / 63), b = (uint8_t)((p & 31) * 255 / 31);
        fputc(r, f); fputc(g, f); fputc(b, f);
    }
    fclose(f);
}

static bool splashState(const char* name, std::vector<uint16_t>& fb) {
    int phase = 0, lit = 0;
    if (sscanf(name, "splash-%d-%d", &phase, &lit) != 2 || phase < 0 || phase > 255 || lit < 0 || lit > gfx::splash::kStoneCount) return false;
    static uint8_t arena[64 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    gfx::Canvas cv(arena, sizeof(arena));
    if (!splashScenery()) return false;   // the site's picture is the full one
    gfx::setSplashScenery(splashScenery());
    gfx::drawSplash(cv, gfx::SplashState{(uint8_t)phase, (uint8_t)lit});
    fb.assign((size_t)gfx::kWidth * gfx::kHeight, 0);
    for (int y = 0; y < gfx::kHeight; y += 20) {
        const int rows = gfx::kHeight - y < 20 ? gfx::kHeight - y : 20;
        cv.raster(strip, y, rows);
        memcpy(&fb[(size_t)y * gfx::kWidth], strip, sizeof(uint16_t) * gfx::kWidth * rows);
    }
    return !cv.overflowed();
}

int main(int argc, char** argv) {
    shippedPresets();   // the library, as the card would give it
    if (argc < 2) { fprintf(stderr, "usage: render_screens <out dir> [state ...]\n"); return 2; }
    std::vector<uint16_t> fb;
    int done = 0;
    for (int i = 2; i < argc; ++i)
        if (strncmp(argv[i], "splash-", 7) == 0) {
            if (!splashState(argv[i], fb)) { fprintf(stderr, "%s: not a splash state\n", argv[i]); return 1; }
            write((std::string(argv[1]) + "/" + argv[i] + ".ppm").c_str(), fb);
            ++done;
        }
    if (done && done == argc - 2) return 0;
    for (auto& [name, setup] : screenStates()) {
        bool want = argc == 2;
        for (int i = 2; i < argc; ++i) want = want || name == argv[i];
        if (!want) continue;
        const size_t used = renderScreen(name, setup, fb);
        if (used == (size_t)-1) fprintf(stderr, "%s: display list overflowed\n", name.c_str());
        write((std::string(argv[1]) + "/" + name + ".ppm").c_str(), fb);
        printf("%s: %zu bytes of display list\n", name.c_str(), used);
        ++done;
    }
    return done ? 0 : 1;
}
