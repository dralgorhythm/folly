// The two effects behind options (DBOY_BAD_LINE, DBOY_ICE) on their pages, both on: each has its place, every knob of it moves the place while the song plays
// and while it stands still, and what BAD LINE does to a band is seen, whether the sound says it or the page works it out.
// test_effect_scenes.cpp picks at the places themselves. `staged_effects_test DIR` leaves a picture of each there.
#include "ScreenStates.h"

using namespace app;
namespace {
int fails = 0;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); ++fails; } } while (0)

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    for (int i = 0; i < 30; ++i) {   // a second on, and what glides is there
        r.sv.now += 33;
        r.ui->tick();
        gfx::Canvas cv(arena, sizeof(arena));
        r.ui->settle();
        gfx::drawScreen(cv, *r.ui);
        CHECK(!cv.overflowed(), "the page fits its list");
        if (i == 29) for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(&px[(size_t)y * gfx::kWidth], y, 20);
    }
    return px;
}
int differ(const Shot& a, const Shot& b) {   // art pixels of the scene, between the page's line and its capsules
    int n = 0;
    for (int y = 96; y < 444; ++y) for (int x = 0; x < gfx::kWidth; ++x) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n / 9;
}
Shot page(core::UnitId effect, int value, int to, bool playing, float level = 0.0f) {
    Rig r;
    r.holds(0, 0, effect);
    if (value >= 0) r.pj->sounds[0].slots.rec[0].v[value] = (int16_t)to;
    r.sv.levelNow = level;
    r.key(Key::ModK);
    r.tp.playing = playing;
    r.sv.laneNow[0] = playing ? 0.5f : 0.0f;
    return shot(r);
}
void write(const std::string& path, const Shot& px) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
    for (const uint16_t p : px) { f.put((char)((p >> 11) * 255 / 31)); f.put((char)((p >> 5 & 63) * 255 / 63)); f.put((char)((p & 31) * 255 / 31)); }
}
}  // namespace

int main(int argc, char** argv) {
    constexpr int kSeen = 100;   // art pixels
    for (const core::UnitId id : {core::unit::LaneBadLine, core::unit::LaneIce}) {
        const fx::lane::EffectDesc* const d = fx::lane::find(id);
        CHECK(d, "effect %d is in this build", (int)id);
        if (!d) return 1;
        for (const bool playing : {false, true}) {
            for (int k = 0; k < cap::kPageKnobs; ++k) {
                const int at = d->pages[0][k];
                if (at == fx::lane::kNoValue) continue;
                const int moved = differ(page(id, at, d->params[at].lo, playing), page(id, at, d->params[at].hi, playing));
                CHECK(moved > kSeen, "%s %s, %s: from end to end %d art pixels", d->name, d->params[at].name, playing ? "playing" : "standing still", moved);
            }
            if (argc > 1) write(std::string(argv[1]) + "/" + d->name + (playing ? "_playing.ppm" : "_still.ppm"), page(id, -1, 0, playing));
        }
    }
    CHECK(differ(page(core::unit::LaneBadLine, -1, 0, true, 0.0f), page(core::unit::LaneBadLine, -1, 0, true, 1.0f)) > kSeen, "BAD LINE's houses go by what the sound says");
    if (!fails) printf("the staged effects' pages: ok\n");
    return fails != 0;
}
