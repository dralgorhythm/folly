// What the shore shows once everything is found (Ui::lastEvening, gfx::drawPorch; it takes DBOY_KNOCK and DBOY_FINDS): it comes by itself after the last find
// is told, once; from then on it is PLACE's last stop.
// Run: ctest --test-dir tests/build -R porch
#include <fstream>

#include "core/PictureId.h"
#include "ScreenStates.h"
#include "app/LedRules.h"
#include "board/Lcd.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {

constexpr uint32_t kTick = 10;   // ms, a pass of the main loop
using Shot = std::vector<uint16_t>;

const gfx::BackdropShelf& withPictures() {
    static gfx::BackdropShelf shelf = testBackdrops();
    static std::vector<uint8_t> bytes[4];
    const std::string here = __FILE__, dir = here.substr(0, here.rfind('/')) + "/../../content/art/";
    const std::pair<const char*, int> files[] = {{"evening", core::unit::Evening}, {"porch", core::unit::Porch}, {"evening_cast", core::unit::Evening + gfx::kCast}, {"porch_cast", core::unit::Porch + gfx::kCast}};
    for (int i = 0; i < 4 && bytes[i].empty(); ++i) {
        std::ifstream f(dir + files[i].first + ".nbd", std::ios::binary);
        bytes[i].assign(std::istreambuf_iterator<char>(f), {});
        const bool read = shelf.count < cap::kBackdrops && gfx::Backdrop::parse(bytes[i].data(), bytes[i].size(), shelf.bd[shelf.count]);
        ok(read, std::string(files[i].first) + " is a picture, and there is room for it");
        if (read) shelf.world[shelf.count++] = (core::UnitId)files[i].second;
    }
    return shelf;
}
Shot shot(Rig& r) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    ok(!cv.overflowed() && cv.used() < sizeof(arena) / 2, "the picture fits its list");
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows) cv.raster(&px[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
    return px;
}
int differ(const Shot& a, const Shot& b) { int n = 0; for (size_t i = 0; i < a.size(); ++i) n += a[i] != b[i]; return n; }
int pass(Rig& r, uint32_t ms) {   // time goes by; how much of what sounds was not played by hand
    int theirs = 0;
    for (uint32_t t = 0; t < ms; t += kTick) {
        r.sv.now += kTick;
        r.ui->tick();
        for (LiveHit h; r.tp.live.pop(h);) {
            theirs += !h.up && h.vel < 100;   // count-ok: Ui::kLiveVel
        }
    }
    return theirs;
}
void tap(Rig& r, int lane) { r.ui->layerDown(lane); r.ui->layerUp(lane); }
std::string all(int but = -1) {
    std::string s;
    for (int i = 0; i < kFinds; ++i) if (i != but) s += std::to_string(kFindRows[i].id) + " NIGHT BUS\n";
    return s;
}
std::unique_ptr<Rig> with(const std::string& found) {
    auto r = std::make_unique<Rig>();
    views::setBackdrops(&withPictures());
    r->sv.finds = found;
    r->ui->readControllers();
    return r;
}
void openFinds(Rig& r) { r.key(Key::Info); for (int i = 0; i < 3 && !r.ui->onFinds(); ++i) r.key(Key::Right); ok(r.ui->onFinds(), "FINDS is on screen"); }
void toTheEnd(Rig& r) { for (int i = 0; i < 9; ++i) r.ui->turn(0, 1); }
const std::string kSeen = std::to_string(Finds::kAcross) + " ";

void comesByItself() {
    int fm = -1;
    for (int i = 0; i < kFinds; ++i) if (std::string(kFindRows[i].name) == "JELLYFISH") fm = i;
    auto r = with(all(fm));
    for (int l = 0; l < kLanes; ++l) { makeSound(r->sound(l), core::unit::Drum, engines::paramsOf); r->lane(l).source = SRC_STEPS; for (int i = 0; i < cap::kMaxSteps; ++i) r->st(l, i).flags = 0; }
    r->st(0, 0).flags = kStepOn;
    r->ui->startedOn({(int16_t)kNoSlot, false});
    makeSound(r->sound(0), core::unit::Fm, engines::paramsOf);
    r->play(6000);
    ok(!r->ui->onFinds(), "not while the song plays");
    r->key(Key::Stop);
    for (int i = 0; i < 1000 && !r->ui->toast(); ++i) pass(*r, kTick);
    ok(r->ui->finds().all() && !r->ui->onFinds(), "the last find is told first");
    for (int i = 0; i < 1000 && !r->ui->onFinds(); ++i) pass(*r, kTick);
    ok(r->ui->lastEvening(), "then the shore comes, wherever the panel was");
    const int theirs = pass(*r, 3000);
    ok(theirs == 3, "and somebody knocks: " + std::to_string(theirs));
    tap(*r, 0);
    pass(*r, 300);
    ok(r->ui->lastEvening() && r->sv.finds.find(kSeen) == std::string::npos, "one knock is not yet an answer");
    tap(*r, 0);
    ok(r->ui->onPorch(), "on the second the evening is seen from the other side");
    ok(pass(*r, 2500) >= 2, "where they answer");
    ok(r->sv.finds.find(kSeen) != std::string::npos, "it is kept on the card");
    ok(r->ui->hushed(), "what is said there is said without the frame round it");
    pass(*r, 9000);
    ok(!r->ui->hushed(), "which comes after it");
    r->key(Key::Play);
    ok(r->tp.playing, "PLAY plays the song there too");
    r->key(Key::Stop);
}

void onlyOnceItIsWhole() {
    auto some = with(all(3)), seen = with(all() + kSeen + "NIGHT BUS\n"), unseen = with(all());
    openFinds(*some);
    toTheEnd(*some);
    ok(!some->ui->onPorch() && !some->ui->lastEvening() && !some->ui->knocking(), "with one thing missing PLACE ends at the last place, and nobody knocks");
    ok(pass(*some, 8000) == 0, "nothing is heard there");
    openFinds(*unseen);
    ok(unseen->ui->lastEvening(), "switched off before it was seen, it waits on the shore");
    ok(pass(*unseen, 3000) == 3, "still knocking");
    openFinds(*seen);
    ok(!seen->ui->lastEvening() && pass(*seen, 6000) == 0, "once seen, the shore is the way in to the places again");
    tap(*seen, 1);
    ok(seen->ui->findsPage().inPlace(), "and its lane keys open them");
    toTheEnd(*seen);
    ok(seen->ui->onPorch(), "the porch is PLACE's last stop");
    ok(!seen->ui->hushed(), "and PLACE says so");
    ok(pass(*seen, 9000) == 0, "where nobody plays until you do");
    const Shot rest = shot(*seen);
    tap(*seen, 2);
    ok(differ(rest, shot(*seen)) > 300, "your light answers your hand");
    ok(pass(*seen, 4000) >= 2, "and so do they");
    ok(leds::laneKeys(leds::ledView(*seen->ui, 0)) != 0xff, "the lane keys are the lanes there");
    seen->ui->turn(0, -1);
    ok(seen->ui->findsPage().inPlace(), "and PLACE leads back");
}

void theCut() {   // the one light both pictures have is the same on both sides of it
    auto r = with(all());
    openFinds(*r);
    pass(*r, 4000);
    tap(*r, 0);
    pass(*r, 400);
    const Shot before = shot(*r);
    tap(*r, 0);
    ok(r->ui->onPorch(), "the cut");
    const Shot after = shot(*r);
    for (int y = 84; y < 86; ++y) for (int x = 149; x < 152; ++x) {
        const size_t at = (size_t)(y * 3 + 1) * gfx::kWidth + x * 3 + 1;
        ok(before[at] == after[at] || (x == 150 && y > 84), "the far light has not moved");
    }
    ok(differ(before, after) > 200000, "and everything else has");
    Shot was = after;   // the wave: it moves, and is over
    bool moves = false;
    for (int i = 0; i < 80; ++i) { pass(*r, 100); const Shot now = shot(*r); for (int y = 110; y < 135; ++y) for (int x = 92; x < 104; ++x) moves |= now[(size_t)y * 3 * gfx::kWidth + x * 3] != was[(size_t)y * 3 * gfx::kWidth + x * 3]; was = now; }
    ok(moves, "they wave");
    int still = 0;
    for (int i = 0; i < 60; ++i) { pass(*r, 40); const Shot now = shot(*r); still += differ(was, now) == 0; was = now; }
    ok(still < 6, "and the evening goes on: " + std::to_string(still) + " of 60 pictures the same");
}

}  // namespace

int main() {
    comesByItself();
    onlyOnceItIsWhole();
    theCut();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
