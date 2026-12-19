// The interrupt-race harness: on the board the audio interrupt can fall between any two of the main loop's stores into the state it shares with the
// sequencer (app::Project, app::Transport). Each script of tests/play/scripts is played (PlayRun.h); around each block's main-loop work that changes
// that state, the stores are replayed one aligned 32-bit word at a time (a Cortex-M7 store of a word is atomic, a struct copy is a run of them), and
// after each prefix a copy of the sequencer runs the next audio block on the half-written state. Every note and effects lock that block hands the
// instrument must be in range (HitRecorder's checks), the sequencer's queue must stay bounded, and the real run must end with every note ended.
//
// Limits, said plainly: the words are replayed in address order and in reverse, not in the compiler's store order, and a store that a later store in the same call
// overwrites is not seen. Up to kMaxPrefixes prefixes are probed per stretch (spread evenly). Stores made under an AudioHold
// (roles/EngineControl.h) are not split: the interrupt waits for them. Only the blocks where the script's input lands are probed. It runs on the host only, under the sanitizers where the
// compiler has them (tests/play/CMakeLists.txt), so a read out of bounds on a torn state stops it.
#include <dirent.h>

#include <algorithm>

#include "PlayRun.h"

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

int main() {
    const std::string dir = DBOY_PLAY_DIR;
    std::vector<std::string> scripts;
    if (DIR* d = opendir((dir + "/scripts").c_str())) {
        while (dirent* e = readdir(d)) { const std::string n = e->d_name; if (n.size() > 5 && n.compare(n.size() - 5, 5, ".play") == 0) scripts.push_back(n); }
        closedir(d);
    }
    std::sort(scripts.begin(), scripts.end());
    int fails = 0;
    size_t probes = 0, blocks = 0;
    for (const std::string& file : scripts) {
        std::string text, err;
        play::Script s;
        if (!play::readFile(dir + "/scripts/" + file, text) || !play::parseScript(text, file, s, err, play::factoryBpm)) { printf("FAIL %s: %s\n", file.c_str(), err.c_str()); ++fails; continue; }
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
        auto probeBetween = [&](play::Runner& run, const Shared& a, const Shared& b) {
            std::vector<size_t> changed;
            for (size_t i = 0; i < b.w.size(); ++i) if (a.w[i] != b.w[i]) changed.push_back(i);
            if (changed.size() < 2) return;   // one store or none: the interrupt sees the state before or after, both real
            const size_t n = changed.size(), tries = n - 1 < kMaxPrefixes ? n - 1 : kMaxPrefixes;   // prefixes 1..n-1
            Shared mid;
            for (size_t t = 0; t < 2 * tries; ++t) {   // the stores in address order, then in the reverse order (the compiler's order is neither)
                const size_t k = 1 + (t % tries) * (n - 1) / tries;
                mid = a;
                for (size_t j = 0; j < k; ++j) { const size_t w = changed[t < tries ? j : n - 1 - j]; mid.w[w] = b.w[w]; }
                mid.put(run);
                app::Sequencer probe(*run.seq);   // the interrupt's next block, on a copy: the real run goes on from the real state
                run.rec.probing = true;
                probe.process(play::kBlock, run.sv.now);
                if (probe.pending() > 256) run.rec.problem("queue past its size");
                run.rec.probing = false;
                ++probes;
            }
        };
        r.around = [&](play::Runner& run, const std::function<void()>& work) {
            if (!run.eventsDue) { work(); return; }   // (only the script's input: ui->tick alone writes a word or two, and a full snapshot every block is minutes)
            cps.assign(1, Shared{});
            cps[0].take(run);
            heldAfter.assign(1, false);
            depth = 0;
            work();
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
        if (!r.rec.problems.empty() || !r.errors.empty()) {
            ++fails;
            printf("FAIL %s:\n", file.c_str());
            for (const auto& p : r.rec.problems) printf("  %s\n", p.c_str());
            for (const auto& e : r.errors) printf("  %s\n", e.c_str());
        }
    }
    printf("%zu scripts, %zu main-loop blocks with shared stores, %zu half-written states probed, %d failed\n", scripts.size(), blocks, probes, fails);
    return fails ? 1 : 0;
}
