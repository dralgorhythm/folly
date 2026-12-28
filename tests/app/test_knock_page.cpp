// The evening shore (app/UiKnock.cpp), on the first start with a new card, which knocks and answers the lane keys.
//   ctest --test-dir tests/build -R knock_page
#include <fstream>
#include <iterator>
#include <set>

#include "ScreenStates.h"
#include "board/Lcd.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {

constexpr uint32_t kTick = 10;   // ms, a pass of the main loop
constexpr int kYours = 100;   // Ui::kLiveVel: softer than this is theirs

struct Heard {
    uint32_t at;
    LiveHit hit;
};

// content/KNOCK.TXT, the one a release carries
std::string shippedKnock() {
    std::ifstream in(DBOY_KNOCK_FILE, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void openPage(Rig& r) {
    r.sv.knock.clear();
    r.sv.newKnock = shippedKnock();
    r.ui->readControllers();
}
std::vector<Heard> listen(Rig& r, uint32_t ms) {
    std::vector<Heard> out;
    for (uint32_t t = 0; t < ms; t += kTick) {
        r.sv.now += kTick;
        r.ui->tick();
        for (LiveHit h; r.tp.live.pop(h);)
            if (!h.up) out.push_back({r.sv.now, h});
    }
    return out;
}
void add(std::vector<Heard>& to, const std::vector<Heard>& more) { to.insert(to.end(), more.begin(), more.end()); }
void tap(Rig& r, int lane) {
    r.ui->layerDown(lane);
    r.ui->layerUp(lane);
}
std::vector<Heard> knock(Rig& r, std::initializer_list<std::pair<uint32_t, int>> taps, uint32_t after = 6000) {
    std::vector<Heard> out;
    uint32_t t = 0;
    for (const auto& [at, lane] : taps) {
        if (at > t) add(out, listen(r, at - t));
        t = at;
        tap(r, lane);
    }
    add(out, listen(r, after));
    return out;
}
std::vector<Heard> theirs(const std::vector<Heard>& all) {
    std::vector<Heard> out;
    for (const Heard& h : all)
        if (h.hit.vel < kYours) out.push_back(h);
    return out;
}

void knocksAndWaits() {
    Rig r;
    openPage(r);
    ok(r.ui->onKnock(), "the first start opens on the shore");
    const auto h = listen(r, 60000);
    ok(h.size() == 9, "it knocks three hits, three times, and then waits: " + std::to_string(h.size()));
    for (const Heard& k : h) ok(k.hit.vel < kYours && !k.hit.rec, "its knock is softer than yours, and never recorded");
    if (h.size() > 2)
        ok((h[2].at - h[1].at) - (h[1].at - h[0].at) + kTick <= 2 * kTick, "three knocks as far apart as each other");
}

void answers() {
    Rig r;
    openPage(r);
    listen(r, 6000);
    const auto all = knock(r, {{0, 0}, {300, 0}, {700, 2}});
    const auto far = theirs(all);
    ok(all.size() - far.size() == 3, "every key sounds its lane at once");
    ok(far.size() == 4 || far.size() == 5,
       "your three hits come back with one or two more: " + std::to_string(far.size()));
    if (far.size() >= 4) {
        const uint32_t last = all[2].at, wait = far[0].at - last;
        ok(wait >= 440 && wait <= 1210, "it answers 0.45 to 1.2 s after your last hit: " + std::to_string(wait));
        int same = 0;
        for (const Heard& f : far)
            for (const int lane : {0, 2})
                if (f.hit.lane == lane) {
                    ++same;
                    break;
                }
        ok(same >= 3, "on the lanes you played");
    }
    ok(theirs(listen(r, 30000)).empty(), "it says it once");
    ok(r.ui->hour() == 0, "three lights leave the evening as it was");
    knock(r, {{0, 0}, {200, 1}, {400, 2}, {600, 3}}, 0);
    tap(r, 4);
    ok(r.ui->hour() == 0, "and it never moves on a hit");
    listen(r, 8000);
    ok(r.ui->hour() == 1, "eight lights on our shore, and it is a step darker once the answer is over");
}

void differentRhythms() {
    std::set<std::vector<uint32_t>> said;
    for (const uint32_t second : {250u, 500u, 750u}) {
        Rig r;
        openPage(r);
        listen(r, 6000);
        std::vector<uint32_t> gaps;
        const auto far = theirs(knock(r, {{0, 0}, {250, 0}, {250 + second, 0}}));
        for (size_t i = 1; i < far.size(); ++i) gaps.push_back(far[i].at - far[i - 1].at);
        said.insert(gaps);
    }
    ok(said.size() == 3, "three rhythms, three answers");
}

void stopsWhenYouPlay() {
    Rig r;
    openPage(r);
    listen(r, 6000);
    knock(r, {{0, 0}, {300, 0}, {600, 0}}, 0);
    while (theirs(listen(r, kTick)).empty()) {}   // its first hit ...
    tap(r, 1);   // ... and you come in
    const auto next = listen(r, 400);
    ok(theirs(next).empty(), "it stops as soon as you play");
}

void onlyHere() {
    for (const Key k : {Key::Play, Key::Osc1, Key::Mixer}) {
        Rig r;
        openPage(r);
        listen(r, 6000);
        knock(r, {{0, 0}, {300, 0}}, 100);   // an answer is due
        r.key(k);
        ok(theirs(listen(r, 20000)).empty(), "nothing is heard from it once the page or the silence is left");
        if (k == Key::Play) {
            ok(r.tp.playing && !r.ui->onKnock(), "PLAY plays the song, and the shore is left");
            ok(theirs(knock(r, {{0, 0}, {300, 0}})).empty(), "and it does not answer over a song");
        }
    }
    Rig r;
    r.key(Key::Info);
    ok(theirs(knock(r, {{0, 0}, {300, 0}}, 20000)).empty(), "HARMONY does not answer");
}

void leavesTheSongAlone() {
    Rig r;
    r.key(Key::Rec);   // armed: still nothing is written
    if (r.tp.playing) r.key(Key::Stop);
    openPage(r);
    std::vector<uint8_t> was((const uint8_t*)r.pj, (const uint8_t*)r.pj + sizeof(Project));
    for (int i = 0; i < 12; ++i)
        for (const Heard& h : knock(r, {{0, i % kLanes}, {200, 3}, {600, (i + 4) % kLanes}}))
            ok(!h.hit.rec, "nothing from this page is recorded");
    ok(!memcmp(was.data(), r.pj, sizeof(Project)), "the song is as it was");
    ok(r.ui->hour() == gfx::kEveningSteps,
       "the evening stops at its last step: " + std::to_string(r.ui->hour()) + (r.tp.playing ? " playing" : "") +
           (r.ui->onKnock() ? "" : " elsewhere"));
}

// A new card's own knock is heard at the first start with it, once, and holds nobody up; the player's folder then says
// so, and no key opens that shore again
void theFirstStart() {
    const std::string knock = "NEXT\n0 2 100\n200 2 100\n600 5 100\n";
    const auto start = [&](const std::string& own, const std::string& shipped) {
        auto r = std::make_unique<Rig>();
        r->sv.knock = own;
        r->sv.newKnock = shipped;
        r->ui->readControllers();
        return r;
    };
    {
        auto r = start("", knock);
        ok(r->ui->onKnock(), "the first start opens on it");
        const auto h = listen(*r, 2500);
        ok(h.size() == 3 && h.back().hit.lane == 4 && h.back().at - h.front().at == 600,
           "it is heard, as it was played");
        for (const Heard& k : h) ok(k.hit.vel < kYours, "softer than yours");
        ok(r->sv.knock.empty(), "it still waits");
        r->key(Key::Play);
        ok(r->tp.playing && r->ui->mode() == Mode::Play, "the first key does its work, on HOME");
        r->key(Key::Stop);
        listen(*r, 100);
        ok(r->sv.knock == "HEARD\n" && r->sv.knockWrites == 1, "and it has been heard: " + r->sv.knock);
        ok(!start(r->sv.knock, knock)->ui->onKnock(), "so the start after that is as ever");
        // more than the most faces a key has
        for (int p = 0; p < (int)Place::Count; ++p)
            for (int f = 0; f < 4; ++f) {
                r->openRow(viewOf((Place)p));
                for (int i = 0; i < f; ++i) r->key(Key::Right);
                ok(!r->ui->onKnock(), std::string("no key opens it: ") + viewOf((Place)p).name);
                if (r->ui->mode() != Mode::Play) r->key(Key::Lane);
            }
    }
    {
        auto r = start("", knock);
        listen(*r, 500);
        r->ui->turn(0, 1);
        ok(r->ui->mode() == Mode::Play, "a knob ends it too");
    }
    {
        auto r = start("", knock);
        listen(*r, 2500);
        const auto back = theirs(::knock(*r, {{0, 3}}));
        ok(r->ui->onKnock() && !back.empty() && back[0].hit.lane == 3, "a lane key knocks back, and is answered");
        ok(r->sv.knock == "HEARD\n", "a new card has been started once");
        r->key(Key::Flt1);
        ok(!r->ui->onKnock(), "and the next key leaves");
    }
    {
        auto r = start("", shippedKnock());
        ok(r->ui->onKnock() && listen(*r, 2500).size() == 3, "the release's own is heard: three hits");
        ok(!start("", "")->ui->onKnock(), "with none in the release, HOME");
    }
    for (const char* damaged :
         {"NEXT", "NEXT\n", "HELLO\n0 1 100\n", "HEARD\n0 1 100\n", "NEXT\n0 11 100\n", "NEXT\n0 0 100\n",
          "NEXT\n0 1 128\n", "NEXT\n5 1 100\n", "NEXT\n0 1 100\n300 1 100\n200 1 100\n", "NEXT\n0 1 100\n70000 1 100\n",
          "NEXT\n0 1\n", "NEXT\n0 1 100 \n", "NEXT\n99999999999999 1 100\n"}) {
        auto r = start("", damaged);
        ok(!r->ui->onKnock() && listen(*r, 3000).empty(),
           std::string("a damaged one is passed over in silence: ") + damaged);
    }
    std::string many = "NEXT\n", full = many;
    for (int i = 0; i < 17; ++i) {
        const std::string l = std::to_string(i * 4000) + " 10 127\n";
        many += l;
        if (i < 16) full += l;
    }
    ok(!start("", many)->ui->onKnock(), "nor is one that is too long");
    ok(start("", full)->ui->onKnock(), "the longest there is");
    ok(start("", "NEXT\r\n0 1 100\r\n300 1 100")->ui->onKnock(), "a computer's line ends are read");
}

void draws() {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Rig r;
    openPage(r);
    int pictures = 0;
    bool fits = true;
    const auto look = [&](uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 40) {
            r.sv.now += 40;
            r.ui->tick();
            for (LiveHit h; r.tp.live.pop(h);) {}
            gfx::Canvas cv(arena, sizeof(arena));
            r.ui->settle();
            gfx::drawScreen(cv, *r.ui);
            fits = fits && !cv.overflowed();
            ++pictures;
        }
    };
    look(3000);
    // every ring on the water at once, and every light on our shore
    for (int i = 0; i < 40; ++i) {
        tap(r, i % kLanes);
        look(120);
    }
    look(4000);
    ok(fits, "every picture fits its arena (" + std::to_string(pictures) + ")");
}

std::vector<uint16_t> picture(Rig& r) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    std::vector<uint16_t> px((size_t)gfx::kWidth * gfx::kHeight);
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    for (int y = 0; y < gfx::kHeight; y += board::Lcd::kStripRows)
        cv.raster(&px[(size_t)y * gfx::kWidth], y, board::Lcd::kStripRows);
    return px;
}
std::vector<uint32_t> lampOver(Rig& r, uint32_t ms) {   // when it began to brighten, from now
    std::vector<uint32_t> out;
    const uint32_t from = r.sv.now;
    for (int was = r.ui->farLamp(); r.sv.now - from < ms;) {
        const uint32_t rev = r.ui->revision();
        listen(r, kTick);
        const int lit = r.ui->farLamp();
        if (lit != was) ok(r.ui->revision() != rev, "the page is drawn again when the lamp changes");
        if (lit && !was) out.push_back(r.sv.now - from);
        was = lit;
    }
    return out;
}
void farLamp() {
    constexpr uint32_t kLong = 20000;
    const auto sounds = [](Rig& r) {
        r.tp.playing = true;
        listen(r, 100);
        r.tp.playing = false;
        listen(r, kTick);
    };
    for (const char* place : {"world_fireflies", "prism_filter"}) {
        Rig r;
        for (const auto& [name, setup] : screenStates())
            if (name == place) setup(r);
        r.tp.playing = false;
        listen(r, 3000);
        const std::string on = std::string(place) + ": ";
        sounds(r);
        ok(lampOver(r, 3000).empty(), on + "nothing while the place comes to rest");
        const std::vector<uint16_t> before = picture(r);
        ok(lampOver(r, 8000).empty(), on + "nothing for a good while");
        const std::vector<uint32_t> at = lampOver(r, 5000);
        ok(at.size() == 3, on + "it knocks three times, not " + std::to_string(at.size()));
        if (at.size() == 3) {
            const int dotted = 45000 / (int)app::bpmOf(*r.pj, r.ui->pattern().bpm);
            for (int i = 0; i < 2; ++i)
                ok(abs((int)(at[i + 1] - at[i]) - dotted) <= (int)kTick, on + "a dotted eighth apart");
        }
        ok(picture(r) == before, on + "then the picture is as it was");
        ok(lampOver(r, kLong).empty(), on + "and it was the only time");
        sounds(r);
        lampOver(r, 12050);
        ok(r.ui->farLamp() > 0, on + "after another sound, again");
        int changed = 0;
        const std::vector<uint16_t> lit = picture(r);
        for (size_t i = 0; i < lit.size(); ++i) changed += lit[i] != before[i];
        ok(changed > 20 && changed < 2500, on + "only round its window: " + std::to_string(changed) + " pixels");
        r.ui->turn(0, 1);
        listen(r, kTick);
        ok(r.ui->farLamp() == 0, on + "a knob ends it at once");
        ok(lampOver(r, 11000).empty(), on + "and the quiet begins anew");
    }
    Rig r;
    ok(lampOver(r, kLong).empty(), "after a start it waits for a first sound");
}

}   // namespace

int main() {
    shippedPresets();
    knocksAndWaits();
    answers();
    differentRhythms();
    stopsWhenYouPlay();
    onlyHere();
    leavesTheSongAlone();
    theFirstStart();
    draws();
    farLamp();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
