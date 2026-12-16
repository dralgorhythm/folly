// Draws the firmware's screen on the host, in the same states as the mockup reference shots (scratchpad ref/mockref.py), through the
// same strip rasteriser the board uses. Writes <out>/<state>.ppm.   render_screens <out dir> [state ...]
// (the states are in ScreenStates.h; screens_golden_test holds them against committed reference images)
#include "ScreenStates.h"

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

int main(int argc, char** argv) {
    shippedPresets();   // the library, as the card would give it
    if (argc < 2) { fprintf(stderr, "usage: render_screens <out dir> [state ...]\n"); return 2; }
    std::vector<uint16_t> fb;
    int done = 0;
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
