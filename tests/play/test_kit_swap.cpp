// A kit swap on the bar (C07b, app/KitSwap.h). Plays the worlds-coupled script twice, once with a kit posted mid-bar and once untouched,
// and holds the swapped run to: the kit lands on the next bar line and not before; every sound and the effects are the kit's from there on,
// with each lane's MIDI and mute kept; the hits are the untouched run's (a kit is sounds, never rhythm); a lane whose engine changed loses its
// engine locks in the playing Ground at the landing and in every other Ground once the main loop settles it, and keeps its COLOUR locks;
// a card's COLOUR offset goes on again over the new sound, and its lift takes back only what it added. Also: a second post while one waits,
// a post while TEMP is held, and a post while stopped (it lands at once).
//   ctest --test-dir tests/build -R kit_swap
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "HostServices.h"
#include "PlayRun.h"
#include "app/FactoryKits.h"
#include "app/HotSet.h"
#include "app/KitSwap.h"
#include "app/ProjectFile.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

namespace colour = engines::colour;
constexpr int kFarGround = 5;              // a Ground that never plays in the script
constexpr uint16_t kUnderwater = 19;       // the deck's FILTER offset on every lane
constexpr int kMuted = 2;                  // a lane muted before the swap: it stays muted

// A kit unlike the project: its own sounds with two lanes on another engine (FM or MODAL) and new COLOUR levels.
app::Kit kitFor(const app::Project& pj, int variant) {
    app::Kit k{};
    app::kitOf(pj, "TEST", k);
    for (int l : {variant, variant + 3}) {
        const core::UnitId e = pj.sounds[l].engine == core::unit::Fm ? core::unit::Modal : core::unit::Fm;
        app::makeSound(k.sounds[l], e, engines::paramsOf);
    }
    for (int l = 0; l < cap::kLanes; ++l) k.sounds[l].colour[colour::LEVEL] = (int16_t)(-100 - 10 * l - variant);
    return k;
}

const char* kScript = "project worlds-coupled\nbars 5\n1.1.0 key Play down\n1.1.0 key Play up\n";

bool soundIs(const app::Sound& got, const app::Sound& want, const app::Sound& before) {
    app::Sound w = want;
    w.midiCh = before.midiCh;
    w.midiNote = before.midiNote;
    w.mute = before.mute;
    return memcmp(&got, &w, sizeof w) == 0;
}

int engineLocks(const app::Ground& g, int lane) {
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) n += g.locks[i].pos / cap::kMaxSteps == lane && g.locks[i].key < app::kLockColour;
    return n;
}
int colourLocks(const app::Ground& g, int lane) {
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) n += g.locks[i].pos / cap::kMaxSteps == lane && g.locks[i].key >= app::kLockColour;
    return n;
}

struct Result {
    std::vector<play::Hit> hits;
    uint32_t landTick = ~0u, postTick = 0;
};

Result run(bool swap) {
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "kit swap", s, err), "%s", err.c_str());
    play::Runner r(s);
    app::Kit staged{};
    app::Kit kit = kitFor(*r.pj, 0);
    r.tp.kit.staged = &staged;
    kit.fx.comp[app::kFxDuckDepth] = (int16_t)(r.pj->fx.comp[app::kFxDuckDepth] == 300 ? 400 : 300);   // (effects the project does not have)
    const uint16_t lanes = app::kitEngineLanes(*r.pj, kit);
    CHECK(lanes != 0, "the kit changes some lane's engine");
    const int changed = lanes ? __builtin_ctz(lanes) : 0;
    // an engine lock and a COLOUR lock on the changed lane, in the playing Ground and in one that never plays
    for (int g : {0, kFarGround}) {
        CHECK(app::setLock(r.pj->grounds[g], app::stepPos(changed, 0), 0, 123), "engine lock set");
        CHECK(app::setLock(r.pj->grounds[g], app::stepPos(changed, 0), (uint8_t)(app::kLockColour + colour::PAN), 200), "COLOUR lock set");
    }
    r.pj->sounds[kMuted].mute = 1;
    app::Sound before[cap::kLanes];
    memcpy(before, r.pj->sounds, sizeof before);

    // in bar 2: a card, then the swap a few blocks later; the card lifts in bar 4
    const uint32_t cardAt = play::blockAt(1 * play::kTicksPerBar + play::kTicksPerBar / 4, 0, 0, r.pj->bpm);
    const uint32_t postAt = play::blockAt(1 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    const uint32_t liftAt = play::blockAt(3 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    int16_t filterWas = 0, cardDid = 0;
    bool landedSeen = false, settledChecked = false;
    Result out;
    uint32_t b = 0;
    auto checkLanded = [&](play::Runner& rr) {
        for (int l = 0; l < cap::kLanes; ++l) {   // (every lane carries the card's FILTER offset: checked below on one)
            app::Sound want = kit.sounds[l];
            want.colour[colour::FILTER] = rr.pj->sounds[l].colour[colour::FILTER];
            CHECK(soundIs(rr.pj->sounds[l], want, before[l]), "lane %d is the kit's sound", l + 1);
        }
        CHECK(memcmp(&rr.pj->fx, &kit.fx, sizeof kit.fx) == 0, "the effects are the kit's");
        CHECK(rr.pj->sounds[kMuted].mute == 1, "a muted lane stays muted");
        const int lo = colour::kParamDefs[colour::FILTER].lo, hi = colour::kParamDefs[colour::FILTER].hi;
        int want = kit.sounds[changed].colour[colour::FILTER] + cardDid;
        want = want < lo ? lo : want > hi ? hi : want;
        CHECK(rr.pj->sounds[changed].colour[colour::FILTER] == want, "the card's offset is on the new sound (%d, want %d)",
              rr.pj->sounds[changed].colour[colour::FILTER], want);
        CHECK(rr.tp.kit.engineLanes == lanes, "the landing names the lanes whose engine changed");
        CHECK(engineLocks(rr.pj->grounds[0], changed) == 0, "the playing Ground's engine locks went at the landing");
        CHECK(engineLocks(rr.pj->grounds[kFarGround], changed) == 1, "another Ground's wait for the main loop");
        CHECK(colourLocks(rr.pj->grounds[0], changed) == 1, "COLOUR locks stay");
        app::settleKitSwap(*rr.pj, rr.tp, rr.sv);
        CHECK(engineLocks(rr.pj->grounds[kFarGround], changed) == 0 && colourLocks(rr.pj->grounds[kFarGround], changed) == 1,
              "settled: every Ground's engine locks of that lane are gone, its COLOUR locks stay");
        CHECK(rr.tp.kit.settled == rr.tp.kit.landed, "settled once");
        settledChecked = true;
    };
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        app::Transport& tp = rr.tp;
        if (swap && !landedSeen && tp.kit.landed == tp.kit.posted && tp.kit.posted) {   // (before this block's main loop: it has not settled yet)
            landedSeen = true;
            checkLanded(rr);
        }
        work();
        if (b == cardAt) {
            filterWas = rr.pj->sounds[changed].colour[colour::FILTER];
            CHECK(tp.cards.land(*rr.pj, kUnderwater, app::CardCtx{0, 0, nullptr}), "Deep Water lands");
            cardDid = (int16_t)(rr.pj->sounds[changed].colour[colour::FILTER] - filterWas);
            CHECK(cardDid < 0, "the card moved FILTER down (%d)", cardDid);
        }
        if (swap && b == postAt) {
            out.postTick = (uint32_t)((tp.gstep + 1) * (int32_t)play::kTicksPerStep);
            CHECK(app::postKitSwap(*rr.pj, tp, rr.sv, kit) == app::KitPost::Posted, "posted while playing");
            CHECK(app::postKitSwap(*rr.pj, tp, rr.sv, kit) == app::KitPost::Waiting, "a second swap waits for the first");
            CHECK(rr.pj->sounds[changed].engine == before[changed].engine && memcmp(&rr.pj->fx, &kit.fx, sizeof kit.fx) != 0, "nothing lands before the line");
        }
        if (b == liftAt) {
            CHECK(tp.cards.lift(*rr.pj, app::CardSlot::What, app::CardCtx{0, 0, nullptr}), "Deep Water lifts");
            const int16_t home = swap ? kit.sounds[changed].colour[colour::FILTER] : filterWas;
            CHECK(rr.pj->sounds[changed].colour[colour::FILTER] == home, "the lift takes back only what the card added (%d, want %d)",
                  rr.pj->sounds[changed].colour[colour::FILTER], home);
        }
        ++b;
    };
    r.run(s);
    if (swap) CHECK(settledChecked, "the swap landed");
    for (const std::string& e : r.errors) CHECK(false, "%s", e.c_str());
    for (const std::string& p : r.rec.problems) CHECK(false, "%s", p.c_str());
    for (const core::ProbeEvent& e : r.rec.lands)
        if (e.a == (uint8_t)core::LandKind::KitSwap) out.landTick = e.tick;
    out.hits = r.rec.hits;
    return out;
}

bool same(const std::vector<play::Hit>& a, const std::vector<play::Hit>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].tick != b[i].tick || a[i].lane != b[i].lane || a[i].vel != b[i].vel || a[i].rank != b[i].rank) return false;
    return true;
}

void refusals() {
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "kit swap refusals", s, err), "%s", err.c_str());
    play::Runner r(s);
    app::Kit staged{};
    app::Kit kit = kitFor(*r.pj, 1);
    r.tp.kit.staged = &staged;
    // stopped: on at once, every Ground's engine locks with it
    const uint16_t lanes = app::kitEngineLanes(*r.pj, kit);
    const int changed = lanes ? __builtin_ctz(lanes) : 0;
    CHECK(app::setLock(r.pj->grounds[kFarGround], app::stepPos(changed, 1), 0, 5), "engine lock set");
    CHECK(app::postKitSwap(*r.pj, r.tp, r.sv, kit) == app::KitPost::Landed, "stopped: it lands at once");
    CHECK(memcmp(&r.pj->fx, &kit.fx, sizeof kit.fx) == 0, "stopped: the effects are the kit's");
    CHECK(!lanes || engineLocks(r.pj->grounds[kFarGround], changed) == 0, "stopped: every Ground's engine locks go");
    CHECK(r.tp.kit.posted == 0 && !app::kitPending(r.tp.kit), "stopped: nothing posted");
    // TEMP held: the kit lands, TEMP lets go of the sounds and the effects, and keeps what else it holds
    r.tp.playing = 1;
    app::TempLog& t = r.tp.temp;
    const uint32_t level = (uint32_t)((const uint8_t*)&r.pj->sounds[1].colour[engines::colour::LEVEL] - (const uint8_t*)r.pj);
    t.e[0] = app::TempEdit{level, -900, 2, 0};
    t.e[1] = app::TempEdit{(uint32_t)offsetof(app::Project, key), 3, 1, 0};
    t.n = 2;
    t.held = 1;
    CHECK(app::postKitSwap(*r.pj, r.tp, r.sv, kit) == app::KitPost::Posted, "a kit is taken while TEMP is held");
    app::landKit(*r.pj, r.tp, *r.tp.kit.staged);
    r.tp.kit.landed = r.tp.kit.posted;
    app::tempHome(*r.pj, t);
    CHECK(r.pj->sounds[1].colour[engines::colour::LEVEL] == kit.sounds[1].colour[engines::colour::LEVEL] && t.voided == 1, "the kit's level stays when TEMP goes home");
    CHECK(r.pj->key == 3, "and the key goes home");
    t.held = 0;
    t.n = 0;
    core::Landing spent;
    while (r.tp.landings.pop(spent)) {}
    // a full queue: refused, the count taken back
    int pushed = 0;
    while (r.tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, 0, 0, 0})) ++pushed;
    CHECK(app::postKitSwap(*r.pj, r.tp, r.sv, kit) == app::KitPost::Full && !app::kitPending(r.tp.kit), "a full queue refuses, nothing half-posted");
}

void clearPass() {   // clearEngineLocks: one pass, only the named lanes' engine-range locks, the tail zeroed, the locked bits exact
    app::Ground g{};
    app::makeGround(g);
    for (int l = 0; l < 4; ++l)
        for (int st = 0; st < 3; ++st) {
            app::setLock(g, app::stepPos(l, st), 1, (int16_t)(l * 10 + st));
            app::setLock(g, app::stepPos(l, st), (uint8_t)(app::kLockColour + colour::LEVEL), -50);
        }
    const int n0 = g.nLocks;
    app::clearEngineLocks(g, (uint16_t)((1u << 1) | (1u << 3)));
    CHECK(g.nLocks == n0 - 6, "six engine locks went (%d of %d left)", g.nLocks, n0);
    CHECK(engineLocks(g, 0) == 3 && engineLocks(g, 2) == 3 && engineLocks(g, 1) == 0 && engineLocks(g, 3) == 0, "only lanes 2 and 4's");
    CHECK(colourLocks(g, 1) == 3 && colourLocks(g, 3) == 3, "their COLOUR locks stay");
    bool zero = true;
    for (int i = g.nLocks; i < cap::kGroundLocks; ++i) zero = zero && g.locks[i].pos == 0 && g.locks[i].key == 0 && g.locks[i].value == 0;
    CHECK(zero, "the tail is zero (a saved Ground is the same bytes every time)");
    CHECK(app::lockValue(g, app::stepPos(2, 1), 1, 0) == 21, "the pool is still sorted: a kept lock is found");
    CHECK(g.locked[1] == 0x7 && g.locked[3] == 0x7, "the locked bits are exact (COLOUR locks still there)");
    app::Ground e{};
    app::makeGround(e);
    app::clearEngineLocks(e, 0x3ff);
    CHECK(e.nLocks == 0, "an empty pool stays empty");
}

// BROWSE KITS while playing (the screen's way in): ENGINE turned left to KITS, the second factory kit, OK. It waits for the bar; meanwhile
// UNDO is refused (it would cross it) and a TEMP hold goes on; it lands on the bar line, with the kit's own values; UNDO then brings every sound and the effects back.
void browseKits() {
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "browse kits", s, err), "%s", err.c_str());
    play::Runner r(s);
    app::Kit staged{}, want{};
    r.tp.kit.staged = &staged;
    CHECK(app::factoryKitInto(app::kFactoryKits[1].id, want), "the second factory kit builds");
    app::Sound before[cap::kLanes];
    app::FxSettings fxBefore{};
    const uint32_t postAt = play::blockAt(1 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    const uint32_t undoAt = play::blockAt(3 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    bool posted = false, landed = false, undone = false;
    uint8_t kitBefore = 0;
    uint32_t b = 0;
    auto key = [](play::Runner& rr, app::Key k) { rr.ui->keyDown(k); rr.ui->keyUp(k); };
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        app::Transport& tp = rr.tp;
        if (b == postAt) {
            kitBefore = rr.pj->kit;
            memcpy(before, rr.pj->sounds, sizeof before);
            fxBefore = rr.pj->fx;
            key(rr, app::Key::PartK);
            for (int i = 0; i < 30; ++i) rr.ui->turn(0, -1);
            CHECK(rr.ui->browseKits(), "ENGINE turned left lists KITS");
            for (int i = 0; i < app::kFactoryKitCount && rr.ui->browse().kitAt(rr.ui->browseIdx()) != 1; ++i) key(rr, app::Key::Right);   // (KITS stand by group)
            key(rr, app::Key::Ok);
            posted = app::kitPending(tp.kit);
            CHECK(posted, "OK while playing posts the swap");
            CHECK(rr.pj->sounds[0].engine == before[0].engine && memcmp(rr.pj->sounds, before, sizeof before) == 0, "nothing changes before the bar");
            CHECK(rr.ui->browse().kitIsOn(rr.ui->browseIdx()) && rr.ui->browseKitWaiting(), "its row says it waits for the bar");
            rr.ui->keyDown(app::Key::StepK);
            CHECK(tp.temp.held, "TEMP may be held while the kit waits");
            rr.ui->temp().edit(*rr.pj, 0, [&] { rr.pj->sounds[1].params[2] = (int16_t)(rr.pj->sounds[1].params[2] + 9); });
            CHECK(tp.temp.n == 1, "and it takes a turn");
            key(rr, app::Key::SongK);
            CHECK(app::kitPending(tp.kit), "UNDO waits for the kit to land");
        }
        if (posted && !landed && !app::kitPending(tp.kit)) {
            landed = true;
            rr.ui->tick();
            CHECK(rr.ui->toast() && !strcmp(rr.ui->toast(), "NEW SOUNDS REPLACED THE KNOBS YOU HELD"), "the panel says the tweak is gone: %s", rr.ui->toast() ? rr.ui->toast() : "");
            rr.ui->keyUp(app::Key::StepK);
            const auto due = [&](int l) -> const app::Sound& { return app::kitHas(want, l) ? want.sounds[l] : before[l]; };   // (it has fewer than ten)
            bool same = memcmp(&rr.pj->fx, &want.fx, sizeof want.fx) == 0;
            for (int l = 0; l < cap::kLanes; ++l) same = same && rr.pj->sounds[l].engine == due(l).engine &&
                                                     memcmp(rr.pj->sounds[l].params, due(l).params, sizeof due(l).params) == 0;
            CHECK(same, "the kit landed: its sounds and the effects are on, and the lanes it has none for keep theirs");
            bool roles = rr.pj->kit == want.kit && want.kit == app::kFactoryKits[1].id;
            for (int l = 0; l < cap::kLanes; ++l) roles = roles && rr.pj->sounds[l].role == due(l).role;
            CHECK(roles && want.sounds[0].role == (uint8_t)app::Role::Kick, "and its id and each sound's role (kit %d, lane 1 role %d)", rr.pj->kit, rr.pj->sounds[0].role);
            CHECK(!rr.ui->browseKitWaiting(), "its row says ON");
        }
        if (b == undoAt) {
            key(rr, app::Key::SongK);
            bool back = memcmp(&rr.pj->fx, &fxBefore, sizeof fxBefore) == 0;
            for (int l = 0; l < cap::kLanes; ++l) back = back && memcmp(&rr.pj->sounds[l], &before[l], sizeof before[l]) == 0;
            undone = back;
            CHECK(back, "UNDO brings every sound and the effects back");
            CHECK(rr.pj->kit == kitBefore, "and the kit id (%d, was %d)", rr.pj->kit, kitBefore);
        }
        ++b;
    };
    r.run(s);
    CHECK(posted && landed && undone, "posted %d, landed %d, undone %d", posted, landed, undone);
    for (const core::ProbeEvent& e : r.rec.lands)
        if (e.a == (uint8_t)core::LandKind::KitSwap) CHECK(e.tick % play::kTicksPerBar == 0, "it landed on a bar line (tick %u)", (unsigned)e.tick);
    for (const std::string& e : r.errors) CHECK(false, "%s", e.c_str());
}

// Role scroll (BROWSE's ALTERNATES, app/HotSet.h): an alternate posted mid-bar lands on the next bar line on its lane alone: the lane takes the
// sound and keeps its MIDI, mute and PAN; every other lane and the effects stay; UNDO brings the lane's sound back.
void browseAlts() {
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "browse alternates", s, err), "%s", err.c_str());
    play::Runner r(s);
    app::Kit staged{};
    r.tp.kit.staged = &staged;
    static app::HotSound slots[2], altBuf;
    app::HotSet hot;
    hot.init(slots, 2);
    r.sv.hot = &hot;
    app::Project& pj = *r.pj;
    pj.sounds[0].role = (uint8_t)app::Role::Kick;
    pj.kit = 1;
    // one alternate for KICK, on another engine than the lane's, built by hand (the hot set's own test builds them from presets)
    app::HotSound& alt = altBuf;
    alt.id = 722;
    alt.role = (uint8_t)app::Role::Kick;
    const core::UnitId e = pj.sounds[0].engine == core::unit::Fm ? core::unit::Modal : core::unit::Fm;
    app::makeSound(alt.sound, e, engines::paramsOf);
    alt.sound.role = alt.role;
    alt.sound.colour[colour::LEVEL] = -77;
    alt.sound.colour[colour::PAN] = 0;
    pj.sounds[0].colour[colour::PAN] = -250;
    app::HotSound one = alt;
    CHECK(hot.add(one) && hot.count((int)app::Role::Kick) == 1, "held");
    app::Sound before[cap::kLanes];
    app::FxSettings fxBefore{};
    const uint32_t postAt = play::blockAt(1 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    const uint32_t undoAt = play::blockAt(3 * play::kTicksPerBar + play::kTicksPerBar / 2, 0, 0, r.pj->bpm);
    bool posted = false, landed = false, undone = false;
    uint32_t b = 0;
    auto key = [](play::Runner& rr, app::Key k) { rr.ui->keyDown(k); rr.ui->keyUp(k); };
    r.around = [&](play::Runner& rr, const std::function<void()>& work) {
        work();
        app::Transport& tp = rr.tp;
        if (b == postAt) {
            memcpy(before, rr.pj->sounds, sizeof before);
            fxBefore = rr.pj->fx;
            key(rr, app::Key::PartK);
            for (int i = 0; i < 30 && !rr.ui->browseAlts(); ++i) rr.ui->turn(0, -1);
            CHECK(rr.ui->browseAlts() && rr.ui->browseCount() == 1 && rr.ui->browseAltRole() == (int)app::Role::Kick, "ENGINE turned left of ALL lists the lane's KICK alternates (%d)", rr.ui->browseCount());
            key(rr, app::Key::Ok);
            posted = app::kitPending(tp.kit);
            CHECK(posted, "OK while playing posts it");
            CHECK(memcmp(rr.pj->sounds, before, sizeof before) == 0, "nothing changes before the bar");
            CHECK(rr.ui->browseAltOn() == 0 && rr.ui->browseKitWaiting(), "its row says it waits for the bar");
            // while it waits the hand turns another lane's LEVEL and a reverb knob: they are the hand's, and stay turned when it lands
            rr.pj->sounds[5].colour[colour::LEVEL] = (int16_t)(before[5].colour[colour::LEVEL] - 60);
            rr.pj->fx.reverb[0] = (int16_t)(fxBefore.reverb[0] + 1);
            before[5] = rr.pj->sounds[5];
            fxBefore = rr.pj->fx;
        }
        if (posted && !landed && !app::kitPending(tp.kit)) {
            landed = true;
            const app::Sound& got = rr.pj->sounds[0];
            CHECK(got.engine == alt.sound.engine && !memcmp(got.params, alt.sound.params, sizeof got.params) && got.colour[colour::LEVEL] == -77 && got.role == alt.role,
                  "the lane plays the alternate");
            CHECK(got.colour[colour::PAN] == -250 && got.midiCh == before[0].midiCh && got.midiNote == before[0].midiNote && got.mute == before[0].mute,
                  "and keeps its PAN, MIDI and mute");
            bool others = memcmp(&rr.pj->fx, &fxBefore, sizeof fxBefore) == 0;
            for (int l = 1; l < cap::kLanes; ++l) others = others && memcmp(&rr.pj->sounds[l], &before[l], sizeof before[l]) == 0;
            CHECK(others && rr.pj->kit == 1, "every other lane, the effects and the kit id stay, as turned meanwhile");
        }
        if (b == undoAt) {
            key(rr, app::Key::SongK);
            undone = memcmp(&rr.pj->sounds[0], &before[0], sizeof before[0]) == 0;
            CHECK(undone, "UNDO brings the lane's sound back");
        }
        ++b;
    };
    r.run(s);
    CHECK(posted && landed && undone, "posted %d, landed %d, undone %d", posted, landed, undone);
    for (const core::ProbeEvent& ev : r.rec.lands)
        if (ev.a == (uint8_t)core::LandKind::KitSwap) CHECK(ev.tick % play::kTicksPerBar == 0, "it landed on a bar line (tick %u)", (unsigned)ev.tick);
    for (const std::string& er : r.errors) CHECK(false, "%s", er.c_str());
}

// ---- every kit on the shelf has ten sounds; one with fewer (a player's, or an older card's) leaves the other lanes their own
// Every kit on the shelf, the ones in flash and the card's (content/made/kits).
std::vector<app::Kit> shelf() {
    std::vector<app::Kit> all;
    for (const app::FactoryKitDef& d : app::kFactoryKits) {
        all.emplace_back();
        CHECK(app::factoryKitInto(d.id, all.back()), "%s builds", d.name);
    }
    const std::string dir = std::string(DBOY_PLAY_DIR) + "/../../content/made/kits/";
    const auto scratch = std::make_unique<app::Project>();
    size_t files = 0;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            if (!strstr(e->d_name, ".KIT")) continue;
            ++files;
            std::ifstream f(dir + e->d_name, std::ios::binary);
            const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(f), {});
            MemSource src(bytes);
            all.emplace_back();
            CHECK(app::readKit(src, *scratch, all.back()), "%s reads", e->d_name);
        }
        closedir(d);
    }
    CHECK(files > 0, "no kits in %s", dir.c_str());
    return all;
}

// A song on all ten lanes takes each of them, stopped and at a landing: every lane still has a sound, the kit's or its own.
void everyKit() {
    std::vector<app::Kit> kits = shelf();
    const app::Kit ten = kits[0];
    const size_t shelved = kits.size();
    for (size_t i = 0; i < shelved; ++i) {
        for (int l = 0; l < cap::kLanes; ++l) CHECK(app::kitHas(kits[i], l), "%s has a sound for lane %d", kits[i].name, l + 1);
        app::Kit few = kits[i];
        for (int l = 1 + (int)(i % (cap::kLanes - 1)); l < cap::kLanes; ++l) few.sounds[l] = {};
        kits.push_back(few);
    }
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "every kit", s, err), "%s", err.c_str());
    int shorts = 0;
    for (const app::Kit& k : kits)
        for (const bool stopped : {true, false}) {
            play::Runner r(s);
            app::Kit staged{};
            r.tp.kit.staged = &staged;
            app::applyKit(*r.pj, ten);
            app::Sound own[cap::kLanes];
            memcpy(own, r.pj->sounds, sizeof own);
            r.tp.playing = !stopped;
            CHECK(app::postKitSwap(*r.pj, r.tp, r.sv, k) == (stopped ? app::KitPost::Landed : app::KitPost::Posted), "%s is taken", k.name);
            if (!stopped) app::landKit(*r.pj, r.tp, staged);
            int kept = 0;
            for (int l = 0; l < cap::kLanes; ++l) {
                const app::Sound& now = r.pj->sounds[l];
                const app::Sound& want = app::kitHas(k, l) ? k.sounds[l] : own[l];
                kept += !app::kitHas(k, l);
                CHECK(now.engine != core::kNoUnit && now.engine == want.engine && memcmp(now.params, want.params, sizeof now.params) == 0, "%s: lane %d has %s sound", k.name, l + 1,
                      app::kitHas(k, l) ? "the kit's" : "its own");
            }
            CHECK(app::laneEffects(*r.pj) <= cap::kLaneFxRunning, "%s: no more lane effects than run (%d)", k.name, app::laneEffects(*r.pj));
            shorts += stopped && kept;
        }
    CHECK(shorts == (int)shelved, "each kit was tried short of some sounds too (%d of %zu)", shorts, shelved);
    printf("  %zu kits, each whole and with fewer than ten sounds\n", shelved);
}

// What a hand and a card held on a lane that keeps its sound goes home as if no kit had come; the song's own kits leave it as it was too.
void keptLane() {
    constexpr int kOwn = cap::kLanes - 1;
    std::string err;
    play::Script s;
    CHECK(play::parseScript(kScript, "kept lane", s, err), "%s", err.c_str());
    for (const bool stopped : {true, false}) {
        play::Runner r(s);
        app::Kit staged{};
        r.tp.kit.staged = &staged;
        app::Kit kit = kitFor(*r.pj, 0);
        kit.sounds[kOwn] = {};
        const app::Sound own = r.pj->sounds[kOwn];
        CHECK(app::setLock(r.pj->grounds[kFarGround], app::stepPos(kOwn, 0), 0, 123), "engine lock set");
        CHECK(r.tp.cards.land(*r.pj, kUnderwater, app::CardCtx{0, 0, nullptr}), "Deep Water lands");
        CHECK(memcmp(&r.pj->sounds[kOwn], &own, sizeof own) != 0, "and moves the lane");
        app::TempLog& t = r.tp.temp;
        int16_t& param = r.pj->sounds[kOwn].params[2];
        t.e[0] = app::TempEdit{(uint32_t)((const uint8_t*)&param - (const uint8_t*)r.pj), param, 2, 0};
        t.n = 1;
        t.held = 1;
        param = (int16_t)(param + 9);
        r.tp.playing = !stopped;
        app::postKitSwap(*r.pj, r.tp, r.sv, kit);
        if (!stopped) {
            app::landKit(*r.pj, r.tp, staged);
            r.tp.kit.landed = r.tp.kit.posted;
        }
        app::tempHome(*r.pj, t);
        CHECK(r.tp.cards.lift(*r.pj, app::CardSlot::What, app::CardCtx{0, 0, nullptr}), "Deep Water lifts");
        CHECK(memcmp(&r.pj->sounds[kOwn], &own, sizeof own) == 0, "the lane's own sound, with nothing of TEMP or the card left in it (%s)", stopped ? "stopped" : "playing");
        CHECK(engineLocks(r.pj->grounds[kFarGround], kOwn) == 1, "and its locks");
    }
    play::Runner r(s);
    app::Kit staged{}, home{};
    r.tp.kit.staged = &staged;
    r.tp.songKit.home = &home;
    app::Sound own[cap::kLanes];
    memcpy(own, r.pj->sounds, sizeof own);
    staged = kitFor(*r.pj, 0);   // (one with all ten, then a short one: what the lane plays there is the player's, not the first kit's)
    app::songKitLand(*r.pj, r.tp, 1);
    CHECK(memcmp(&r.pj->sounds[kOwn], &own[kOwn], sizeof own[kOwn]) != 0, "a slot's kit is on");
    staged.sounds[kOwn] = {};
    app::songKitLand(*r.pj, r.tp, 2);
    CHECK(memcmp(&r.pj->sounds[kOwn], &own[kOwn], sizeof own[kOwn]) == 0, "a slot whose kit has no sound for the lane plays the player's own");
    app::songKitHome(*r.pj, r.tp);
    CHECK(memcmp(r.pj->sounds, own, sizeof own) == 0, "and the player's ten come home");
}

}  // namespace

int main() {
    everyKit();
    keptLane();
    clearPass();
    refusals();
    browseKits();
    browseAlts();
    const Result a = run(true), u = run(false);
    CHECK(a.landTick != ~0u, "the swap landed");
    CHECK(a.landTick % play::kTicksPerBar == 0 && a.landTick > a.postTick && a.landTick - a.postTick <= play::kTicksPerBar,
          "it landed on the next bar line (tick %u, posted for %u)", a.landTick, a.postTick);
    CHECK(same(a.hits, u.hits), "the hits are the untouched run's: a kit is sounds, never rhythm (%zu vs %zu)", a.hits.size(), u.hits.size());
    printf("kit swap %s\n", fails ? "fail" : "pass");
    return fails ? 1 : 0;
}
