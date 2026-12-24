// STEP as a house (DBOY_HOUSE, gfx/pages/House.cpp): every knob of the page is seen in the picked lane's room, on a drum, a synth and a sampler lane; a
// turned bar, a short lane and a lane a world plays are drawn whole. `house_test DIR` leaves a picture of each there.
#include "ScreenStates.h"

using namespace app;
namespace {
int fails = 0;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); ++fails; } } while (0)
const char* gOut = nullptr;

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, const char* name = nullptr) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    CHECK(!cv.overflowed(), "%s fits the frame's list", name ? name : "the page");
    for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(&px[(size_t)y * gfx::kWidth], y, 20);
    if (gOut && name) {
        std::ofstream f(std::string(gOut) + "/" + name + ".ppm", std::ios::binary);
        f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
        for (const uint16_t p : px) { f.put((char)((p >> 11) * 255 / 31)); f.put((char)((p >> 5 & 63) * 255 / 63)); f.put((char)((p & 31) * 255 / 31)); }
    }
    return px;
}
int differ(const Shot& a, const Shot& b) {   // screen pixels of the house, between the capsules
    int n = 0;
    for (int y = 90; y < 436; ++y) for (int x = 190; x < gfx::kWidth; ++x) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n;
}
void open(Rig& r, int lane) {
    r.ui->layerDown(lane); r.ui->layerUp(lane);
    r.key(Key::Sub);
    r.rests();
    r.sv.now += 2000;
    r.ui->tick();
}
void rests(Rig& r, int ms) { for (int i = 0; i < ms; i += 33) { r.sv.now += 33; r.ui->tick(); } }

void knobs() {
    static constexpr const char* kNames[] = {"NUDGE", "RATCHET", "ENERGY", "PLAYS", "NOTE", "VELOCITY", "GATE", "PROB"};
    for (const int lane : {0, 3}) {
        for (int k = 0; k < cap::kPageKnobs; ++k) {
            Rig r;
            r.lane(lane).source = SRC_STEPS;
            r.st(lane, 0).flags |= kStepOn;
            open(r, lane);
            const Shot was = shot(r);
            r.ui->turn(k, k == 7 ? -20 : k == 2 ? 20 : k == 5 ? -40 : 4);   // count-ok: PROB, ENERGY and VELOCITY start at an end or near it
            rests(r, 1000);
            const int moved = differ(was, shot(r));
            CHECK(moved >= 9, "lane %d: %s is seen (%d pixels)", lane + 1, kNames[k], moved);
        }
    }
}

void pictures() {
    { Rig r; makeDemo(*r.pj); open(r, 0); shot(r, "stopped"); }
    for (int l = 0; l < kLanes; ++l) { Rig r; makeDemo(*r.pj); { open(r, l); char n[16]; snprintf(n, sizeof n, "lane%d", l + 1); shot(r, n); } }
    { Rig r; makeDemo(*r.pj); open(r, 0); r.play(700); r.sv.now += 30; shot(r, "playing"); }
    for (const char* key : {"S01", "S04", "S12"}) for (const int lane : {0, 4, 6}) {
        Rig r;
        dealStarter(*r.pj, cardId(key), 0, true);
        open(r, lane);
        r.play(900);
        char n[24];
        snprintf(n, sizeof n, "%s-%d", key, lane + 1);
        shot(r, n);
    }
    { Rig r; r.lane(0).source = SRC_STEPS; r.lane(0).len = 12; for (int i = 0; i < 12; i += 3) r.st(0, i).flags |= kStepOn; open(r, 0); shot(r, "short"); }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) gOut = argv[1];
    knobs();
    pictures();
    if (!fails) printf("house: ok\n");
    return fails != 0;
}
