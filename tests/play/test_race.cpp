// The audio interrupt can fall between any two of the main loop's stores into app::Project and app::Transport. Around
// each block where a script's input lands, the stores are replayed one aligned 32-bit word at a time (atomic on a
// Cortex-M7; a struct copy is a run of them), and after each prefix a copy of the sequencer runs the next block on the
// half-written state. Fails when that block's sink calls (HitRecorder::probeLog, all but handles) equal neither those
// from the state before the stores nor those after, when a value is out of range, when a note never ends, or when the
// canary goes uncaught. Limits: words go in address order and in reverse, not the compiler's; a store that a later one
// overwrites is not seen; at most kMaxPrefixes a stretch. Stores under an AudioHold (roles/EngineControl.h) are not
// split: the interrupt waits for them. A missing hold is caught only where the edit lands in the block of a step that
// reads it.
#include <dirent.h>

#include <algorithm>

#include "PlayRun.h"
#include "audio/Resolver.h"

static constexpr size_t kMaxPrefixes = 48;

struct Shared {   // the bytes the audio interrupt reads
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
    while (p < s.size()) {
        const size_t nl = s.find('\n', p);
        o += "      " + s.substr(p, nl - p + 1);
        p = nl + 1;
    }
    return o;
}

struct Totals {
    size_t probes = 0, blocks = 0, checked = 0, torn = 0, resolverChecks = 0;
};

// `unheld`, if set, makes stores after each probed block's main-loop work with no AudioHold (the canary).
static std::vector<std::string> race(const play::Script& s, Totals& tot,
                                     const std::function<void(play::Runner&)>& unheld = nullptr) {
    size_t& probes = tot.probes;
    size_t& blocks = tot.blocks;
    size_t& checked = tot.checked;
    size_t& torn = tot.torn;
    size_t& resolverChecks = tot.resolverChecks;
    play::Runner r(s);
    // The states the interrupt could see: the start and end of the main-loop work and each AudioHold edge.
    std::vector<Shared> cps;
    std::vector<bool> heldAfter;   // the stretch after checkpoint i is under a hold
    int depth = 0;
    r.sv.onHold = [&](bool h) {
        if (cps.empty()) return;   // a hold outside a probed block
        cps.emplace_back();
        cps.back().take(r);
        depth += h ? 1 : -1;
        heldAfter.push_back(depth > 0);
    };
    // The interrupt's next block on `st`, on a copy of the sequencer, then the main loop's remaining stores (`rest`,
    // words of `b`) and a beat more, for what the torn block queued (a strum's notes, a gate's end). Only the first
    // block sees a torn state.
    auto blockOn = [&](play::Runner& run, const Shared& st, const std::vector<size_t>& rest, const Shared& b) {
        st.put(run);
        app::Sequencer probe(*run.seq);
        run.rec.probing = true;
        run.rec.probeLog.clear();
        run.rec.probeBlock = 0;
        probe.process(play::kBlock, run.sv.now);
        if (probe.pending() > cap::kEventQueue) run.rec.problem("queue past its size");
        Shared now;
        now.take(run);   // the sequencer writes the transport too
        for (size_t w : rest) now.w[w] = b.w[w];
        now.put(run);
        const uint32_t beat = play::kRate * 60 / ((uint32_t)run.pj->bpm * play::kBlock);
        for (uint32_t k = 1; k <= beat; ++k)
            run.rec.probeBlock = k,
            probe.process(play::kBlock, run.sv.now + (uint32_t)(k * play::kBlock * 1000 / play::kRate));
        run.rec.probing = false;
        return run.rec.probeLog;
    };
    // audio/Resolver.h: after the interrupt recomposed on half-written state, the next recompose must leave eff equal
    // to base, with a dirty bit on every word it changed.
    auto resolverHolds = [&](play::Runner& run, const Shared& a, const Shared& mid, const Shared& b) {
        static audio::Resolver res;   // ten sounds: too big to build per probe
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
            if (memcmp(&res.eff(s), &run.pj->sounds[s], 4 * audio::Resolver::kWatched) != 0) {
                run.rec.problem(part + " lost a change made while the interrupt ran");
                continue;
            }
            uint64_t want = 0;
            for (int w = 0; w < audio::Resolver::kWatched; ++w)
                if (memcmp((const char*)&seen[s] + 4 * w, (const char*)&run.pj->sounds[s] + 4 * w, 4) != 0)
                    want |= 1ull << w;
            if (res.dirty(s) != want || (want != 0) != (((moved >> s) & 1) != 0))
                run.rec.problem(part + ": its dirty bits are not the words that moved");
        }
        if (moved) ++resolverChecks;
    };
    auto probeBetween = [&](play::Runner& run, const Shared& a, const Shared& b) {
        std::vector<size_t> changed;
        for (size_t i = 0; i < b.w.size(); ++i)
            if (a.w[i] != b.w[i]) changed.push_back(i);
        if (changed.empty()) return;
        // the interrupt just before the stretch: a knob turn is one store, and this is its race
        resolverHolds(run, a, a, b);
        if (changed.size() < 2) return;   // one store: before or after, both real
        const std::string before = blockOn(run, a, changed, b), after = blockOn(run, b, {}, b);
        const size_t n = changed.size(), tries = n - 1 < kMaxPrefixes ? n - 1 : kMaxPrefixes;   // prefixes 1..n-1
        Shared mid;
        for (size_t t = 0; t < 2 * tries; ++t) {   // in address order, then in reverse
            const size_t k = 1 + (t % tries) * (n - 1) / tries;
            const bool reverse = t >= tries;
            mid = a;
            std::vector<size_t> rest;
            for (size_t j = 0; j < n; ++j) {
                const size_t w = changed[reverse ? n - 1 - j : j];
                if (j < k) mid.w[w] = b.w[w];
                else rest.push_back(w);
            }
            const std::string got = blockOn(run, mid, rest, b);
            ++probes;
            resolverHolds(run, a, mid, b);
            // The transport's members are volatile, so its stores keep their source order (Ui::play stores `playing`
            // last), which the harness cannot see: stored in part, it is checked for range only.
            size_t tpStored = 0, tpChanged = 0;
            for (size_t j = 0; j < n; ++j)
                if (changed[j] >= Shared::kPj) {
                    ++tpChanged;
                    tpStored += mid.w[changed[j]] == b.w[changed[j]];
                }
            if (tpStored != 0 && tpStored != tpChanged) continue;
            ++checked;
            if (got == before || got == after) continue;
            ++torn;
            if (torn > 4) continue;
            std::string m = "block " + std::to_string(run.sv.now) + " ms: " + std::to_string(k) + " of " +
                std::to_string(n) + " words stored (" + (reverse ? "reverse" : "address") +
                " order) hands the instrument what neither the state before nor after does";
            m += "\n    first word not stored: " + where(changed[reverse ? n - 1 - k : k]);
            m += "\n    before:\n" + indent(before) + "    after:\n" + indent(after) + "    torn:\n" + indent(got);
            run.rec.problem(m);
        }
    };
    r.around = [&](play::Runner& run, const std::function<void()>& work) {
        // ui->tick alone writes a word or two, and a snapshot every block takes minutes
        if (!run.eventsDue) {
            work();
            return;
        }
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

// With one of two unheld stores in, the step plays what neither state plays.
static bool canaryCaught() {
    play::Script s;
    std::string err;
    if (!play::parseScript("project boot\nbars 1\n1.1.0 key Play tap\n1.3.0 shot canary\n", "canary", s, err)) {
        printf("FAIL canary: %s\n", err.c_str());
        return false;
    }
    Totals t;
    const auto out = race(s, t, [](play::Runner& run) {
        if (!run.tp.playing) return;
        app::Ground& g = run.pj->grounds[run.tp.pat];
        for (int li = 0; li < 2; ++li) {
            app::LaneHead& h = g.lanes[li];
            if (!h.len) continue;
            const int i = run.tp.pstep % h.len;
            const bool plays = app::stepPlays(g, li, i, false);
            h.under = app::SRC_STEPS;
            app::setStepOn(app::stepAt(g, li, i), !plays);
        }
    });
    if (t.torn == 0) {
        printf(
            "FAIL canary: two unheld stores that each change the next step were not caught (%zu states held to before-or-after)\n",
            t.checked);
        return false;
    }
    return true;
}

int main() {
    const std::string dir = DBOY_PLAY_DIR;
    std::vector<std::string> scripts;
    if (DIR* d = opendir((dir + "/scripts").c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 5 && n.compare(n.size() - 5, 5, ".play") == 0) scripts.push_back(n);
        }
        closedir(d);
    }
    std::sort(scripts.begin(), scripts.end());
    int fails = canaryCaught() ? 0 : 1;
    Totals tot;
    for (const std::string& file : scripts) {
        std::string text, err;
        play::Script s;
        if (!play::readFile(dir + "/scripts/" + file, text) || !play::parseScript(text, file, s, err)) {
            printf("FAIL %s: %s\n", file.c_str(), err.c_str());
            ++fails;
            continue;
        }
        const auto out = race(s, tot);
        if (!out.empty()) {
            ++fails;
            printf("FAIL %s:\n", file.c_str());
            for (const auto& p : out) printf("  %s\n", p.c_str());
        }
    }
    printf(
        "%zu scripts and the canary, %zu main-loop blocks with shared stores, %zu half-written states probed, %zu held to before-or-after, %zu not linearisable, %zu moving a sound's base table, %d failed\n",
        scripts.size(), tot.blocks, tot.probes, tot.checked, tot.torn, tot.resolverChecks, fails);
    return fails ? 1 : 0;
}
