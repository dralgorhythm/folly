// The song must end as it began. Cards on the table and a held TEMP change what plays by writing into the song in memory; none of that may reach
// a saved song, the work file, the next song loaded or the one UNDO brings back (release review 2026-12-21, X4: 20 of 30 table cards did).
// Every table card once through each of those, then random sets of cards, TEMP, saves and loads, from fixed seeds.
// Run: ctest --test-dir tests/build -R performers
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "ScreenStates.h"
#include "app/Performers.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; if (fails < 40) printf("FAIL %s\n", m.c_str()); }
}

namespace {

void key(Rig& r, Key k) { r.key(k); r.sv.now += 500; r.ui->tick(); }
void run(Rig& r, int blocks) {   // the sequencer, whether or not it plays
    if (!r.seq) { r.seq = new Sequencer(*r.pj, r.tp, r.sink); r.seq->setSampleRate(48000); r.sv.seq = r.seq; }
    for (int b = 0; b < blocks; ++b) { r.seq->process(128, r.sv.now); if (b % 8 == 7) { r.sv.now += 21; r.ui->tick(); } }
}
void hand(Rig& r, int slot) { r.ui->keyDown(Key::Spare); r.ui->layerDown(slot); r.ui->layerUp(slot); r.ui->keyUp(Key::Spare); }
void projects(Rig& r, int row) {
    if (r.ui->mode() != Mode::ProjectM) key(r, Key::File);
    for (int i = 0; i < 80 && r.ui->slot() != row; ++i) r.ui->turn(4, r.ui->slot() < row ? 1 : -1);
}
void save(Rig& r) {   // to the row shown; the second press answers "replaces"
    r.ui->keyDown(Key::Shift);
    r.key(Key::Ok);
    if (r.ui->asking()) { r.sv.now += 500; r.key(Key::Ok); }
    r.ui->keyUp(Key::Shift);
    key(r, Key::Lane);
}
void load(Rig& r) {
    r.key(Key::Ok);
    if (r.ui->asking()) { r.sv.now += 500; r.key(Key::Ok); }
}
void undo(Rig& r) {
    r.key(Key::SongK);
    if (r.ui->asking()) { r.sv.now += 500; r.key(Key::SongK); }
}
// What of the song performers can reach, compared
std::string differs(const Project& a, const Project& b) {
    std::string w;
    if (memcmp(a.sounds, b.sounds, sizeof(a.sounds))) w += " sounds";
    if (memcmp((const void*)a.grounds, (const void*)b.grounds, sizeof(a.grounds))) w += " grounds";
    if (memcmp(&a.fx, &b.fx, sizeof(a.fx))) w += " effects";
    if (a.master != b.master || a.key != b.key) w += " master";
    return w;
}
std::unique_ptr<Project> copyOf(const Project& p) { return std::unique_ptr<Project>(new Project(p)); }
std::unique_ptr<Project> inSlot(Rig& r, int slot) {
    std::unique_ptr<Project> p(new Project);
    int missing = 0;
    ok(r.sv.loadSlot(slot, *p, missing), "the slot reads back");
    return p;
}
std::vector<const CardDef*> tableCards() {
    std::vector<const CardDef*> v;
    for (int k = 0; k < kDeckCards; ++k) if (kDeck[k].slot != CardSlot::None) v.push_back(&kDeck[k]);
    return v;
}
void deal(Rig& r, int factory) {
    makeFactoryProject(factory, *r.pj);
    projects(r, 0);
    save(r);
}

// One slot's cards never move a value another slot's do, but for the resting Energy: that is what lets CardTable::home take them off in any order.
void slotsAreApart() {
    for (const CardDef* a : tableCards()) for (const CardDef* b : tableCards()) {
        if (a->slot >= b->slot) continue;
        for (int i = 0; i < a->nFx; ++i) for (int j = 0; j < b->nFx; ++j) {
            const CardFx &x = a->fx(i), &y = b->fx(j);
            const bool world = (x.what == CardDo::Swap) != (y.what == CardDo::Swap) && (x.what == CardDo::WorldKnob || x.what == CardDo::Cycle || x.what == CardDo::Reseed || y.what == CardDo::WorldKnob || y.what == CardDo::Cycle || y.what == CardDo::Reseed);
            ok(!world && (x.what == CardDo::Rest || !(x.what == y.what && x.index == y.index)), std::string(a->name) + " and " + b->name + " move the same value from two slots");
        }
    }
}

void twoOnTheRest() {
    for (int rest = EN_BREAK; rest <= EN_PEAK; ++rest) for (int turn = 0; turn < 2; ++turn) {
        Project pj;
        makeFactoryProject(0, pj);
        pj.grounds[0].rest = (uint8_t)rest;
        const auto song = copyOf(pj);
        CardTable t;
        const char* const keys[] = {"M07", "M17"};
        for (int i = 0; i < 2; ++i) {
            t.land(pj, cardId(keys[i ^ turn]), CardCtx{0, 0, nullptr});
            for (uint32_t s = 1; s < 70; ++s) t.step(pj, s, CardCtx{0, 0, nullptr});
        }
        t.home(pj);
        ok(differs(pj, *song).empty(), "Lift and Music Box on a resting Energy of " + std::to_string(rest) + differs(pj, *song));
    }
}

void everyCard() {
    int refused = 0;
    for (const CardDef* d : tableCards()) {
        const std::string n = d->name;
        Rig r;
        makeFactoryProject(1, *r.pj);
        projects(r, 1);
        save(r);
        const auto other = copyOf(*r.pj);
        r.pj->hand[0] = d->id;
        deal(r, 0);
        r.pj->hand[0] = d->id;
        projects(r, 0);
        save(r);
        const auto song = inSlot(r, 0);
        const auto before = copyOf(*r.pj);
        hand(r, 0);
        if (!r.tp.cards.any()) {   // nothing for it to change in this song (B9): it says so, stays in the hand and moves nothing
            ok(!memcmp(before.get(), r.pj, sizeof(Project)) && !r.ui->edited() && r.pj->hand[0] == d->id, n + ": refused here, nothing moved and it is still in the hand");
            ++refused;
            continue;
        }
        for (uint32_t s = 1; s < (d->life ? d->life * 16u : 60u); ++s) r.tp.cards.step(*r.pj, s, CardCtx{0, 0, nullptr});   // ramps under way
        const bool down = r.tp.cards.any();
        ok(down && !r.ui->edited(), n + ": a card on the table is not an edit");
        const auto playing = copyOf(*r.pj);

        r.sv.now += 2000; r.ui->tick(); r.sv.now += 2000; r.ui->tick();
        projects(r, 0);
        save(r);
        ok(differs(*inSlot(r, 0), *song).empty(), n + ": saved with it down," + differs(*inSlot(r, 0), *song) + " changed in the slot");
        ok(differs(*playing, *r.pj).empty() && r.tp.cards.any(), n + ": the save moves nothing that plays, and the card stays");
        ++r.pj->bpm;
        const int kept = r.sv.keeps;
        r.ui->keyDown(Key::Shift); r.ui->keyUp(Key::Shift);
        for (int i = 0; i < 4; ++i) { r.sv.now += 600; r.ui->tick(); }
        {
            std::unique_ptr<Project> w(new Project), scratch(new Project);
            MemSource src(r.sv.work);
            int missing = 0;
            ok(r.sv.keeps > kept && readProject(src, *scratch, *w, r.sv.lib, &missing), n + ": the work is kept");
            ok(differs(*w, *song).empty(), n + ": kept with it down," + differs(*w, *song) + " changed in the work file");
        }
        projects(r, 1);
        load(r);
        const auto next = copyOf(*r.pj);
        ok(!r.tp.cards.any() && differs(*next, *other).empty(), n + ": the next song starts with an empty table," + differs(*next, *other));
        undo(r);
        ok(!r.tp.cards.any() && differs(*r.pj, *song).empty(), n + ": UNDO of the load brings the song back without it," + differs(*r.pj, *song));
    }
    printf("  %d card(s) had nothing to change in the demo\n", refused);
}

// What waits for a bar line when another song loads does not land in it.
void nothingWaitsForTheNextSong() {
    Rig r;
    deal(r, 0);
    r.pj->hand[0] = cardId("D07");
    run(r, 1);
    key(r, Key::Lane);
    key(r, Key::Play);
    run(r, 20);
    hand(r, 0);
    run(r, 1);   // (the sequencer has it now, and waits for the bar)
    ok(!r.tp.cards.any() && r.seq->landingsWaiting() == 1, "a card waits for its bar");
    projects(r, -1);
    load(r);
    const auto next = copyOf(*r.pj);
    run(r, 4);
    ok(!r.tp.cards.any() && r.seq->landingsWaiting() == 0 && differs(*next, *r.pj).empty(), "and is not in the next song," + differs(*next, *r.pj));
}

// Once a GLIDE has landed its values are on their way for a beat: a copy taken then has them home, and a load does not take them along.
void savedMidGlide() {
    Rig r;
    deal(r, 0);
    Listen& column = r.pj->sounds[0].listens[0];
    const int16_t home = column.depth;
    const auto song = copyOf(*r.pj);
    run(r, 1);
    key(r, Key::Lane);
    key(r, Key::Play);
    run(r, 20);
    TempLog& t = r.tp.temp;
    t.e[0] = TempEdit{(uint32_t)((const uint8_t*)&column.depth - (const uint8_t*)r.pj), home, 2, 1};
    t.n = 1;
    column.depth = (int16_t)(home + 500);
    t.posted = (uint8_t)(t.posted + 1);
    r.tp.landings.push(core::Landing{core::LandKind::TempRelease, core::LandGrid::Step, 1, 0, t.posted});
    for (int b = 0; b < 400 && (tempPending(t) || column.depth > home + 400); ++b) run(r, 1);
    ok(!tempPending(t) && t.gliding && column.depth > home, "a GLIDE is on its way");
    Project out;
    copyClean(*r.pj, r.tp, r.sv, out);
    ok(differs(out, *song).empty(), "a copy mid-glide has it home," + differs(out, *song));
    ok(column.depth > home, "and what plays glides on");
    projects(r, 0);
    load(r);
    run(r, 4);
    ok(!t.gliding && differs(*r.pj, *song).empty(), "a load mid-glide lets it go," + differs(*r.pj, *song));
}

// Random sets. Cards and TEMP each with saves and loads; together only once one owner keeps both (X4, second part).
void randomSets() {
    const auto cards = tableCards();
    for (int kind = 0; kind < 2; ++kind) for (uint32_t n = 0; n < 40; ++n) {
        uint32_t x = n * 7919u + (uint32_t)kind * 104729u + 1;
        auto rnd = [&](int m) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (int)(x % (uint32_t)m); };
        const bool temps = kind == 1;
        const std::string who = std::string(temps ? "TEMP" : "cards") + ", seed " + std::to_string(n);
        Rig r;
        makeFactoryProject(1, *r.pj);
        projects(r, 1);
        save(r);
        deal(r, 0);
        for (int i = 0; i < 10; ++i) r.pj->hand[i] = cards[(size_t)rnd((int)cards.size())]->id;
        r.pj->tempRelease = (uint8_t)rnd(2);
        projects(r, 0);
        save(r);
        const auto song = inSlot(r, 0);
        run(r, 1);
        key(r, Key::Play);
        bool held = false;
        for (int s = 0; s < 50; ++s) {
            const int what = rnd(8);
            if (what == 0) {
                projects(r, 0);
                save(r);
                const std::string d = differs(*inSlot(r, 0), *song);
                ok(d.empty(), who + ": saved after " + std::to_string(s) + " moves:" + d);
            } else if (what == 1) {   // away to the other song and back
                projects(r, 1);
                load(r);
                held = false;
                r.ui->keyUp(Key::StepK);
                run(r, rnd(8));
                undo(r);
                ok(differs(*r.pj, *song).empty(), who + ": back after " + std::to_string(s) + " moves:" + differs(*r.pj, *song));
                key(r, Key::Lane);
                key(r, Key::Play);
            } else if (!temps) hand(r, rnd(10));
            else if (what < 4) { if (held) r.ui->keyUp(Key::StepK); else r.ui->keyDown(Key::StepK); held = !held; }
            else if (held) {   // only turns TEMP keeps: a setup move stays by design
                const auto was = copyOf(*r.pj);
                const int edits = r.tp.temp.n;
                r.ui->turn(rnd(8), rnd(2) ? 3 : -3);
                if (r.tp.temp.n == edits && !differs(*was, *r.pj).empty()) {
                    TempLog log = r.tp.temp;
                    log.held = 1;
                    const auto a = copyOf(*was), b = copyOf(*r.pj);
                    tempHome(*a, log);
                    tempHome(*b, log);
                    if (!differs(*a, *b).empty()) *r.pj = *was;
                }
            } else { r.ui->layerDown(rnd(10)); key(r, viewOf(rnd(2) ? Place::Colour : Place::World).key); }
            run(r, rnd(120));
        }
        if (held) r.ui->keyUp(Key::StepK);
        projects(r, 0);
        save(r);
        ok(differs(*inSlot(r, 0), *song).empty(), who + ": the song ends as it began:" + differs(*inSlot(r, 0), *song));
    }
}

}  // namespace

int main() {
    slotsAreApart();
    twoOnTheRest();
    everyCard();
    nothingWaitsForTheNextSong();
    savedMidGlide();
    randomSets();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
