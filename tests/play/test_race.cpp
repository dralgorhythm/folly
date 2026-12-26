// The interrupt-race harness: on the board the audio interrupt can fall between any two of the main loop's stores into the state it shares with the
// sequencer (app::Project, app::Transport). Each script of tests/play/scripts is played (PlayRun.h); around each block's main-loop work that changes
// that state, the stores are replayed one aligned 32-bit word at a time (a Cortex-M7 store of a word is atomic, a struct copy is a run of them), and
// after each prefix a copy of the sequencer runs the next audio block on the half-written state. Every note and effects lock that block hands the
// instrument must be in range (HitRecorder's checks), the sequencer's queue must stay bounded, and the real run must end with every note ended.
//
// Linearisability (#205): what the block hands the instrument on a half-written state must equal what it hands it on the checkpoint before the
// stretch, or on the checkpoint after, and nothing else, each followed by the main loop's remaining stores and a beat (for what the block queued:
// a strum's notes, a gate's end). A torn state that yields a note that is in range but wrong fails. Compared: every sink call with every field but a
// handle (HitRecorder::probeLog): the hits (tick, lane, vel, rank) and their part, pitch, slice and locks, the note ends, the effects lock sets and
// their releases. A canary (two unheld stores that each change the step being played) must be caught, or the run fails.
//
// The resolver's base table (audio/Resolver.h, S12): around every stretch, and each half-written state of it, the interrupt's recompose runs
// on what it could see, the main loop finishes, and the next recompose must leave eff equal to base with a dirty bit on each word that moved.
//
// Limits, said plainly: the words are replayed in address order and in reverse, not in the compiler's store order, and a store that a later store
// in the same call overwrites is not seen. Up to kMaxPrefixes prefixes are probed per stretch (spread evenly). Stores made under an AudioHold
// (roles/EngineControl.h) are not split: the interrupt waits for them. app::Transport's members are volatile, so its stores keep their source order,
// which the harness cannot see: a state with the transport stored in part is held to range only, not to before-or-after. Only the blocks where the
// script's input lands are probed, and a torn state matters only if that block reads it: a script catches a missing hold only where its edit lands
// in the block of a step that reads what it edits. It runs on the host only, under the sanitizers where the compiler has them
// (tests/play/CMakeLists.txt), so a read out of bounds on a torn state stops it.
#include <dirent.h>

#include <algorithm>

#include "PlayRun.h"
#include "audio/Resolver.h"

static constexpr size_t kMaxPrefixes = 48;

struct Shared {   // the bytes the audio interrupt reads: the project and the transport
    std::vector<uint32_t> w;
    static constexpr size_t kPj = sizeof(app::Project) / 4, kTp = sizeof(app::Transport) / 4;
    void take(const play::Runner& r) {
        w.resize(kPj + kTp);
        memcpy(w.data(), (const void*)r.pj, kPj * 4);
        memcpy(w.data() + kPj, (const void*)&r.tp, kTp * 4);
    }
    void put(play::Runner& r) const {
        memcpy((void*)r.pj, w.data(), kPj * 4);
        memcpy((void*)&r.tp, w.data() + kPj, kTp * 4);
    }
};

// a word of Shared as a place a reader can find: the project's or the transport's byte offset
static std::string where(size_t w) {
    char b[64];
    if (w < Shared::kPj) snprintf(b, sizeof b, "app::Project + %zu", w * 4);
    else snprintf(b, sizeof b, "app::Transport + %zu", (w - Shared::kPj) * 4);
    return b;
}
static std::string indent(const std::string& s) {
    if (s.empty()) return "      (nothing)\n";
    std::string o;
    size_t p = 0;
    while (p < s.size()) { const size_t nl = s.find('\n', p); o += "      " + s.substr(p, nl - p + 1); p = nl + 1; }
    return o;
}

struct Totals { size_t probes = 0, blocks = 0, checked = 0, torn = 0, resolverChecks = 0; };

// One script under the harness. `unheld`, if set, makes stores of its own after each probed block's main-loop work, with no AudioHold (the canary).
// Returns what failed, one line each.
static std::vector<std::string> race(const play::Script& s, Totals& tot, const std::function<void(play::Runner&)>& unheld = nullptr) {
    size_t& probes = tot.probes;
    size_t& blocks = tot.blocks;
    size_t& checked = tot.checked;
    size_t& torn = tot.torn;
    size_t& resolverChecks = tot.resolverChecks;
    play::Runner r(s);
    // the states the interrupt could see: checkpoints taken at the start and end of the block's main-loop work and at each AudioHold edge.
    // Between two checkpoints the stores are probed word by word, except inside a hold, where the interrupt waits and sees none of them.
    std::vector<Shared> cps;
    std::vector<bool> heldAfter;   // the stretch after checkpoint i is under a hold
    int depth = 0;
    r.sv.onHold = [&](bool h) {
        if (cps.empty()) return;   // (a hold outside a probed block: nothing to split)
        cps.emplace_back();
        cps.back().take(r);
        depth += h ? 1 : -1;
        heldAfter.push_back(depth > 0);
    };
    // the interrupt's next block on `st`, on a copy of the sequencer (the real run goes on from the real state), then the main loop's stores
    // still to come (`rest`, words of `b`) and the blocks of the next beat: what they hand the instrument. The beat is there for what the torn
    // block queued for later (a strum's notes, a gate's end, the run's step count); only the first block sees a torn state.
    auto blockOn = [&](play::Runner& run, const Shared& st, const std::vector<size_t>& rest, const Shared& b) {
        st.put(run);
        app::Sequencer probe(*run.seq);
        run.rec.probing = true;
        run.rec.probeLog.clear();
        run.rec.probeBlock = 0;
        probe.process(play::kBlock, run.sv.now);
        if (probe.pending() > cap::kEventQueue) run.rec.problem("queue past its size");
        Shared now;
        now.take(run);   // (with what the block itself stored: the sequencer writes the transport)
        for (size_t w : rest) now.w[w] = b.w[w];
        now.put(run);
        const uint32_t beat = play::kRate * 60 / ((uint32_t)run.pj->bpm * play::kBlock);
        for (uint32_t k = 1; k <= beat; ++k) run.rec.probeBlock = k, probe.process(play::kBlock, run.sv.now + (uint32_t)(k * play::kBlock * 1000 / play::kRate));
        run.rec.probing = false;
        return run.rec.probeLog;
    };
    // The resolver's base table (audio/Resolver.h, S12): the interrupt recomposes eff on the half-written state, the main loop finishes its
    // stores, and the next block's recompose must leave eff equal to base, with a dirty bit on every word it still had to change: no change
    // is lost, whatever the interrupt saw. (A sound's base is its project part, so every stretch that moves a part tests it.)
    auto resolverHolds = [&](play::Runner& run, const Shared& a, const Shared& mid, const Shared& b) {
        static audio::Resolver res;   // (ten sounds of eff: kept, not built per probe)
        static app::Sound seen[app::kSounds];
        a.put(run);
        res.bind(*run.pj);
        mid.put(run);
        res.recompose();
        for (int s = 0; s < app::kSounds; ++s) seen[s] = res.eff(s);
        b.put(run);
        const uint32_t moved = res.recompose();
        for (int s = 0; s < app::kSounds; ++s) {
            const std::string part = "resolver: part " + std::to_string(s);
            if (memcmp(&res.eff(s), &run.pj->sounds[s], 4 * audio::Resolver::kWatched) != 0) {   // (the words the resolver watches)
                run.rec.problem(part + " lost a change made while the interrupt ran"); continue; }
            uint64_t want = 0;
            for (int w = 0; w < audio::Resolver::kWatched; ++w)
                if (memcmp((const char*)&seen[s] + 4 * w, (const char*)&run.pj->sounds[s] + 4 * w, 4) != 0) want |= 1ull << w;
            if (res.dirty(s) != want || (want != 0) != (((moved >> s) & 1) != 0)) run.rec.problem(part + ": its dirty bits are not the words that moved");
        }
        if (moved) ++resolverChecks;
    };
    auto probeBetween = [&](play::Runner& run, const Shared& a, const Shared& b) {
        std::vector<size_t> changed;
        for (size_t i = 0; i < b.w.size(); ++i) if (a.w[i] != b.w[i]) changed.push_back(i);
        if (changed.empty()) return;
        resolverHolds(run, a, a, b);   // the interrupt ran just before the stretch (a knob turn is one store, and this is its race)
        if (changed.size() < 2) return;   // one store: the interrupt sees the state before or after, both real
        const std::string before = blockOn(run, a, changed, b), after = blockOn(run, b, {}, b);
        const size_t n = changed.size(), tries = n - 1 < kMaxPrefixes ? n - 1 : kMaxPrefixes;   // prefixes 1..n-1
        Shared mid;
        for (size_t t = 0; t < 2 * tries; ++t) {   // the stores in address order, then in the reverse order (the compiler's order is neither)
            const size_t k = 1 + (t % tries) * (n - 1) / tries;
            const bool reverse = t >= tries;
            mid = a;
            std::vector<size_t> rest;
            for (size_t j = 0; j < n; ++j) {
                const size_t w = changed[reverse ? n - 1 - j : j];
                if (j < k) mid.w[w] = b.w[w]; else rest.push_back(w);
            }
            const std::string got = blockOn(run, mid, rest, b);
            ++probes;
            resolverHolds(run, a, mid, b);
            // The transport's members are volatile, so its stores keep their source order (Ui::play stores `playing` last), which the harness
            // cannot see: a transport stored in part is checked for range only, not held to before-or-after
            size_t tpStored = 0, tpChanged = 0;
            for (size_t j = 0; j < n; ++j) if (changed[j] >= Shared::kPj) { ++tpChanged; tpStored += mid.w[changed[j]] == b.w[changed[j]]; }
            if (tpStored != 0 && tpStored != tpChanged) continue;
            ++checked;
            if (got == before || got == after) continue;
            ++torn;
            if (torn > 4) continue;   // (the first few are enough to read)
            std::string m = "block " + std::to_string(run.sv.now) + " ms: " + std::to_string(k) + " of " + std::to_string(n) + " words stored (" +
                            (reverse ? "reverse" : "address") + " order) hands the instrument what neither the state before nor after does";
            m += "\n    first word not stored: " + where(changed[reverse ? n - 1 - k : k]);
            m += "\n    before:\n" + indent(before) + "    after:\n" + indent(after) + "    torn:\n" + indent(got);
            run.rec.problem(m);
        }
    };
    r.around = [&](play::Runner& run, const std::function<void()>& work) {
        if (!run.eventsDue) { work(); return; }   // (only the script's input: ui->tick alone writes a word or two, and a full snapshot every block is minutes)
        cps.assign(1, Shared{});
        cps[0].take(run);
        heldAfter.assign(1, false);
        depth = 0;
        work();
        if (unheld) unheld(run);
        cps.emplace_back();
        cps.back().take(run);
        ++blocks;
        for (size_t i = 0; i + 1 < cps.size(); ++i)
            if (!heldAfter[i]) probeBetween(run, cps[i], cps[i + 1]);
        if (depth != 0) run.rec.problem("an AudioHold still open after the main loop's work");
        cps.back().put(run);
        cps.clear();
    };
    r.run(s);
    std::vector<std::string> out = r.rec.problems;
    out.insert(out.end(), r.errors.begin(), r.errors.end());
    return out;
}

// The canary: a stretch with two stores that each change the next step, made with no hold, must be caught. Lanes 1 and 2 of the step about to
// play are toggled (Step::ov) in the block of a step: stored one, that step plays one lane changed, which neither state plays.
static bool canaryCaught() {
    play::Script s;
    std::string err;
    if (!play::parseScript("project boot\nbars 1\n1.1.0 key Play tap\n1.3.0 shot canary\n", "canary", s, err)) { printf("FAIL canary: %s\n", err.c_str()); return false; }
    Totals t;
    const auto out = race(s, t, [](play::Runner& run) {
        if (!run.tp.playing) return;
        app::Ground& g = run.pj->grounds[run.tp.pat];
        for (int li = 0; li < 2; ++li) {
            app::LaneHead& h = g.lanes[li];
            if (!h.len) continue;
            const int i = run.tp.pstep % h.len;
            const bool plays = app::stepPlays(g, li, i, false);
            h.source = app::SRC_STEPS;
            app::setStepOn(app::stepAt(g, li, i), !plays);
        }
    });
    if (t.torn == 0) { printf("FAIL canary: two unheld stores that each change the next step were not caught (%zu states held to before-or-after)\n", t.checked); return false; }
    return true;
}

int main() {
    const std::string dir = DBOY_PLAY_DIR;
    std::vector<std::string> scripts;
    if (DIR* d = opendir((dir + "/scripts").c_str())) {
        while (dirent* e = readdir(d)) { const std::string n = e->d_name; if (n.size() > 5 && n.compare(n.size() - 5, 5, ".play") == 0) scripts.push_back(n); }
        closedir(d);
    }
    std::sort(scripts.begin(), scripts.end());
    int fails = canaryCaught() ? 0 : 1;
    Totals tot;
    for (const std::string& file : scripts) {
        std::string text, err;
        play::Script s;
        if (!play::readFile(dir + "/scripts/" + file, text) || !play::parseScript(text, file, s, err)) { printf("FAIL %s: %s\n", file.c_str(), err.c_str()); ++fails; continue; }
        const auto out = race(s, tot);
        if (!out.empty()) {
            ++fails;
            printf("FAIL %s:\n", file.c_str());
            for (const auto& p : out) printf("  %s\n", p.c_str());
        }
    }
    printf("%zu scripts and the canary, %zu main-loop blocks with shared stores, %zu half-written states probed, %zu held to before-or-after, %zu not linearisable, %zu moving a sound's base table, %d failed\n",
           scripts.size(), tot.blocks, tot.probes, tot.checked, tot.torn, tot.resolverChecks, fails);
    return fails ? 1 : 0;
}
