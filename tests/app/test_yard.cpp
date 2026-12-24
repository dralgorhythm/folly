// SWITCHYARD on its page (staged, DBOY_RIDE): the depot over the panel's own sequencer, lanes riding it. Its rules are tests/worlds/test_switchyard.cpp's.
//   ctest --test-dir tests/build -R yard          yard_test DIR writes what it looked at there
#include <stdarg.h>

#include <memory>

#include "ScreenStates.h"
#include "board/Lcd.h"
#include "worlds/Switchyard.h"

namespace {
namespace yard = worlds::switchyard;
int checks = 0, fails = 0;
__attribute__((format(printf, 2, 3))) void ok(bool is, const char* what, ...) {
    ++checks;
    if (is) return;
    ++fails;
    va_list a;
    va_start(a, what);
    printf("FAIL ");
    vprintf(what, a);
    printf("\n");
    va_end(a);
}

const gfx::BackdropShelf& withDepot() {   // the card's pictures and the depot's two (content/art, until the option is on)
    static gfx::BackdropShelf shelf = testBackdrops();
    static std::vector<uint8_t> bytes[2];
    static bool loaded = false;
    if (loaded) return shelf;
    loaded = true;
    const std::string here = __FILE__, dir = here.substr(0, here.rfind('/')) + "/../../content/art/";
    for (int cast = 0; cast < 2; ++cast) {
        std::ifstream f(dir + (cast ? "switchyard_cast.nbd" : "switchyard.nbd"), std::ios::binary);
        bytes[cast].assign(std::istreambuf_iterator<char>(f), {});
        ok(shelf.count < cap::kBackdrops && gfx::Backdrop::parse(bytes[cast].data(), bytes[cast].size(), shelf.bd[shelf.count]), "a stored picture");
        shelf.world[shelf.count++] = (core::UnitId)(core::unit::Switchyard + cast * gfx::kCast);
    }
    return shelf;
}

// The demo with the depot in slot A and its drums aboard, on the WORLD page
std::unique_ptr<Rig> opened(int preset) {
    auto r = std::make_unique<Rig>();
    views::setBackdrops(&withDepot());
    makeDemo(*r->pj);
    Ground& g = r->pj->grounds[0];
    WorldSetup& w = g.worlds[0];
    w = WorldSetup{};
    w.type = core::unit::Switchyard;
    w.quantize = 0;
    memcpy(w.knobs, yard::kPreset[preset].knobs, sizeof w.knobs);
    for (LaneHead& h : g.lanes) if (h.source == SRC_STEPS || h.source == SRC_PHRASE) setRide(h, 1);
    r->key(Key::Osc1);
    return r;
}

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, size_t* used = nullptr) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(&px[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
    ok(!cv.overflowed(), "the page fits its list");
    if (used) *used = cv.used();
    return px;
}
std::string keep;   // a folder to write the shots to (the first argument)
void write(const std::string& name, const Shot& px) {
    if (keep.empty()) return;
    std::ofstream f(keep + "/" + name + ".ppm", std::ios::binary);
    f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
    for (const uint16_t p : px) { f.put((char)((p >> 11) * 255 / 31)); f.put((char)((p >> 5 & 63) * 255 / 63)); f.put((char)((p & 31) * 255 / 31)); }
}
constexpr int kTop = 96, kSceneFoot = 440;   // between the rows of knobs
int differ(const Shot& a, const Shot& b) {   // art pixels of the scene
    int n = 0;
    for (int y = kTop + 1; y < kSceneFoot; y += 3) for (int x = 1; x < gfx::kWidth; x += 3) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n;
}
int tiles(const Shot& a, const Shot& b) {
    constexpr int kW = 32, kH = 20;
    int n = 0;
    for (int ty = 0; ty < gfx::kHeight / kH; ++ty) for (int tx = 0; tx < gfx::kWidth / kW; ++tx) {
        bool is = false;
        for (int y = 0; y < kH && !is; ++y) is = memcmp(&a[(size_t)(ty * kH + y) * gfx::kWidth + tx * kW], &b[(size_t)(ty * kH + y) * gfx::kWidth + tx * kW], kW * 2);
        n += is;
    }
    return n;
}

void stopped() {   // everyone home, whatever STOP left; TURNED and HOME are seen before PLAY
    const auto r = opened(yard::kLastTram);
    size_t used = 0;
    const Shot was = shot(*r, &used);
    write("stopped", was);
    r->play(2200);   // a round and a half
    ok(differ(was, shot(*r)) > 500, "playing, the depot is another picture");
    r->key(Key::Play);
    ok(!r->tp.playing, "stopped");
    r->sv.now += 1000;
    r->ui->tick();
    ok(differ(was, shot(*r)) < 100, "stopped again, everyone is home: %d art pixels are not as they were", differ(was, shot(*r)));
    uint8_t* knobs = r->pj->grounds[0].worlds[0].knobs;
    for (const int knob : {(int)yard::kTurned, (int)yard::kHome}) {
        std::vector<Shot> seen;
        for (int v = 0, stop = -1; v < 128; ++v) {   // count-ok: a knob's travel
            if (yard::stopAt(knob, (uint8_t)v) == stop) continue;
            stop = yard::stopAt(knob, (uint8_t)v);
            knobs[knob] = (uint8_t)v;
            const Shot now = shot(*r);
            for (const Shot& s : seen) ok(differ(s, now) >= 2, "%s, stop %d: %d art pixels", yard::kDesc.knob[knob].name, stop, differ(s, now));
            write(std::string(yard::kDesc.knob[knob].name) + "-" + std::to_string(stop), now);
            seen.push_back(now);
        }
        ok(seen.size() > 2, "%s has its stops", yard::kDesc.knob[knob].name);
    }
    printf("  %zu bytes of display list, stopped\n", used);
}

void playing() {   // two rounds of the busiest preset, a frame every 33 ms: how much of the screen changes, and that it never stands still
    const auto r = opened(yard::kNightLine);
    r->play(400);   // past PLAY's own changes to the page
    Shot was = shot(*r);
    int most = 0, sum = 0, n = 0, still = 0;
    size_t used = 0;
    for (int f = 0; f < 200; ++f) {   // count-ok: frames
        r->play(12);   // 32 ms
        size_t u = 0;
        const Shot now = shot(*r, &u);
        const int t = tiles(was, now);
        if (t > 100) printf("  frame %d: %d tiles\n", f, t);
        most = std::max(most, t);
        sum += t;
        ++n;
        still += !differ(was, now);
        used = std::max(used, u);
        if (f % 25 == 12) write("night-line-" + std::to_string(f / 25), now);
        was = now;
    }
    printf("  NIGHT LINE, %d frames: %d tiles a frame, %d at most, %zu bytes of display list, %d frames with nothing new\n", n, sum / n, most, used, still);
    ok(most <= 130 && sum / n <= 50, "the page stays within what the panel can take");
    ok(still <= n / 4, "it moves");
}
}   // namespace

int main(int argc, char** argv) {
    if (argc > 1) keep = argv[1];
    stopped();
    playing();
    printf("yard: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
