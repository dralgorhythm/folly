// A take of a sampler lane's knobs (app/SongMoves.h samplerKept): they are the song's like any other knob, home at STOP, and a loop on AUTO is
// searched for the project's own knobs alone, so a sweep of START searches nothing and the song plays the same every time.
#include <math.h>
#include <algorithm>

#include "TakeRig.h"
#include "app/OldLfo.h"
#include "app/Looper.h"

using namespace takerig;

namespace {

constexpr int kLane = 7;   // lane 8, a sampler's in a new project
constexpr int kStart = 1, kPlay = 3;   // SMP's knobs
constexpr int at(int page, int knob) { return page * kParamsPerPage + knob; }

void looped(Rig& r, std::vector<int16_t>& wave) {   // lane 8 loops a two-second note, its points found by AUTO; Ground 1 is the song, four times
    makeNewProject(*r.pj);
    while (r.pj->rowLen) rowSlotRemove(*r.pj, 0);
    r.pj->grounds[0].bars = 1;
    rowSlotInsert(*r.pj, 0, 0);
    r.pj->row[0].times = 4;
    wave.resize(88200);
    for (size_t i = 0; i < wave.size(); ++i) wave[i] = (int16_t)(9000 * sin(i * 0.031) + 4000 * sin(i * 0.0473));
    r.lib->count = r.lib->sortedEnd = 1;
    SampleItem& it = r.lib->items[0];
    it = SampleItem{};
    snprintf(it.name, sizeof it.name, "Note");
    it.data = wave.data(), it.length = (uint32_t)wave.size(), it.rate = 44100;
    int16_t* v = r.pj->sounds[kLane].params;
    v[0] = 0, v[kStart] = 0, v[kPlay] = 2;
    v[at(lanePageIndex(PG_LOOP), LP_AUTO)] = AUTO_AMP;
    r.rest(600);
    r.ui->undoing().start();
    r.songPage();
}
int value(const Rig& r, int knob = kStart) { return r.pj->sounds[kLane].params[knob]; }
int fits(const Project& pj) { return (int)std::count_if(pj.loops, pj.loops + kLoopFits, [](const LoopFit& f) { return f.sample >= 0; }); }
bool sameLoops(const Project& a, const Project& b) { return !memcmp(a.loops, b.loops, sizeof a.loops); }
void page(Rig& r, int page) { r.ui->ps.sel = kLane; r.ui->ps.mode = Mode::Sound; r.ui->ps.page = page; }
std::vector<int> played(Rig& r, int steps, int knob = kStart) {   // the song from its start: the knob on each step
    r.songPage();
    while (r.ui->rowCursor()) r.key(Key::Up);
    r.key(Key::Play);
    std::vector<int> v;
    for (int s = 1; s <= steps; ++s) { r.to(s); v.push_back(value(r, knob)); }
    r.stop();
    r.rest(600);
    return v;
}

// The same file as the build before wrote it: nothing after the song's moves (ProjectFile.cpp kMovesNow).
void older(std::vector<uint8_t>& f) {
    const auto n = [&](size_t i, int bytes) { uint32_t v = 0; for (int b = 0; b < bytes; ++b) v |= (uint32_t)f[i + b] << 8 * b; return v; };
    for (size_t i = kFileHeaderBytes; i + 12 <= f.size(); i += 12 + n(i + 8, 4)) {
        if (memcmp(&f[i], "AUTO", 4)) continue;
        f.erase(f.begin() + (long)(i + 11 + n(i + 8, 4)));
        --f[i + 8];
        --f[8];
        break;
    }
    const uint32_t crc = crc32(f.data() + kFileHeaderBytes, f.size() - kFileHeaderBytes);
    for (int b = 0; b < 4; ++b) f[12 + b] = (uint8_t)(crc >> 8 * b);
}

}  // namespace

void takerig::testSamplerKnobs() {
    std::vector<int16_t> wave, other;
    {   // START swept for a whole take, a rest in the middle
        Rig r; looped(r, wave);
        ok(fits(*r.pj) == 1, "AUTO finds the loop of the player's own START");
        const std::unique_ptr<Project> own(new Project(*r.pj));
        r.rec(); page(r, PG_SMP);
        std::vector<int> live;
        bool quiet = true;
        for (int s = 1; s <= 60; ++s) {
            if (s < 20 || s > 40) r.ui->turn(kStart, 1);
            live.push_back(value(r));
            r.to(s);
            quiet = quiet && sameLoops(*r.pj, *own);
        }
        r.stop(); r.rest(600);
        ok(quiet && sameLoops(*r.pj, *own), "nothing is searched while the take is made, moving or at rest: " + std::to_string(fits(*r.pj)));
        ok(value(r) == 0 && r.pj->moves.n >= 3 && live.back() > live.front() + 20, "STOP: START is home, and the song has it: " + std::to_string(r.pj->moves.n) + " moves");
        const std::vector<int> first = played(r, 60), second = played(r, 60);
        int most = 0;
        for (size_t i = 0; i < live.size(); ++i) most = std::max(most, std::abs(first[i] - live[i]));
        ok(most <= 1, "it plays as it was turned, a stop out at most: " + std::to_string(most));
        ok(first == second && sameLoops(*r.pj, *own), "and the same again, with the loops it had: " + std::to_string(fits(*r.pj)));

        MemSink file;
        writeProject(*r.pj, file, r.lib.get());
        Rig q; looped(q, other);
        const std::unique_ptr<Project> scratch(new Project);
        MemSource src(file.bytes);
        int missing = 0;
        ok(readProject(src, *scratch, *q.pj, q.lib.get(), &missing) && !missing, "saved and loaded");
        q.ui->undoing().start();
        ok(played(q, 60) == first && sameLoops(*q.pj, *own), "it plays the same there");

        older(file.bytes);
        MemSource before(file.bytes);
        ok(readProject(before, *scratch, *q.pj, q.lib.get(), &missing) && !q.pj->moves.n && q.pj->rowLen == 1, "a take from the build before, whose sampler moves played nothing, stays as it was heard: " + std::to_string(q.pj->moves.n));
        r.key(Key::SongK);
        ok(!r.pj->moves.n && value(r) == 0, "one UNDO takes the take out: " + r.toast());
    }
    {   // the pedal over START
        Rig r; looped(r, wave);
        r.ui->keyDown(Key::StepK); page(r, PG_SMP); r.ui->turn(kStart, 30); r.ui->keyUp(Key::StepK);
        r.rest(600); r.songPage();
        const std::unique_ptr<Project> own(new Project(*r.pj));
        int most = 0;
        for (int v = 4; v < 124; v += 4) { r.pedal(v); most = std::max(most, value(r)); }
        r.rest(1000);
        ok(most > 20 && sameLoops(*r.pj, *own), "MORPH sweeps START and nothing is searched, moving or at rest: " + std::to_string(most));
        r.pedal(0); r.rest(600);
        ok(value(r) == 0 && sameLoops(*r.pj, *own), "and home it has the loop it had");
    }
    {   // what a search follows is the project's, in a take too, and what comes with it
        Rig r; looped(r, wave);
        const int page6 = lanePageIndex(PG_LOOP), curve = value(r, at(page6, LP_CURVE));
        r.rec(); page(r, PG_LOOP); r.to(4);
        r.ui->turn(LP_AUTO, 1);
        ok(has(r.toast(), "KEPT") || has(r.toast(), "SONG"), "AUTO in a take says it is not the song's: " + r.toast());
        r.to(20); r.rest(600); r.stop();
        ok(value(r, at(page6, LP_AUTO)) == AUTO_POWER && value(r, at(page6, LP_CURVE)) == CURVE_MATCH && curve != CURVE_MATCH && !r.pj->moves.n, "it stays after STOP, and its CURVE: " + std::to_string(r.pj->moves.n));
        ok(fits(*r.pj) == 2, "and its loop was searched once: " + std::to_string(fits(*r.pj)));
    }
    {   // every other knob of its pages: a turn in a take is a move in the song
        int kept = 0;
        std::string bad;
        for (int i = 0; i < kLanePages * kParamsPerPage; ++i) {
            const KnobRange range = samplerRange(i);
            if (!range.known) continue;
            int face = kLanePageIds[i / kParamsPerPage], knob = i % kParamsPerPage;
            if (face == PG_MOD) {   // (two of the old MOD page's are on FILTER, the others on none)
                if (isOldLfo(core::unit::Sampler, i)) continue;
                face = PG_SFLT; ++knob;
            }
            Rig r; looped(r, wave);
            r.rec(); page(r, face); r.to(4);
            const int was = value(r, i);
            knob = r.ui->placeOfKnob(knob);
            r.ui->turn(knob, 1);
            if (value(r, i) == was) r.ui->turn(knob, -1);
            const int now = value(r, i);
            r.to(20); r.stop(); r.rest(600);
            const std::string name = pageDef(kLanePageIds[i / kParamsPerPage]).p[i % kParamsPerPage].name;
            if (!samplerKept(i)) { if (r.pj->moves.n) bad += " " + name + " is in the song;"; continue; }
            const int back = played(r, 12, i).back();
            if (now == was || value(r, i) != was || back != now) bad += " " + name + " " + std::to_string(was) + ">" + std::to_string(now) + ", played " + std::to_string(back) + ", home " + std::to_string(value(r, i)) + ";";
            else ++kept;
        }
        ok(kept == 42 && bad.empty(), "a sampler's knobs in a take: " + std::to_string(kept) + bad);
    }
}
