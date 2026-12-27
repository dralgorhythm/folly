// Every World's knobs by hand (World.h KnobStop): each detent is another setting, reads back as that setting, and at
// most kQuiet detents in a row leave every shipped preset's hits as they were.
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

using namespace worlds;

namespace {
constexpr int kBars = 16, kQuiet = 2, kLongestWord = 10;   // detents; letters (a cell's width: NAKSHATRAS)
int fails = 0;
void fail(const std::string& m) {
    ++fails;
    printf("FAIL %s\n", m.c_str());
}

using Hits = std::vector<uint32_t>;
Hits play(const WorldDesc& d, const uint8_t* knobs) {
    static Slot s;
    s = Slot{};
    start(s, &d, 1, knobs);
    Hits all;
    TimedHit out[cap::kWorldChannels * cap::kHitsPerChannelPerStep];
    const WorldHit kick{0, 110, 64, 0};
    for (Tick t = 0; t < kBars * kTicksPerBar; ++t) {
        const bool hears = d.ear == Ear::Needs && t % (2 * kTicksPerBeat) == 0;
        const int n =
            hears ? tick(s, t, out, sizeof out / sizeof out[0], &kick, 1) : tick(s, t, out, sizeof out / sizeof out[0]);
        // a World that lanes ride has no hits: its order is what is heard
        if (d.ride && t % cap::kTicksPerStep == 0) all.push_back((uint32_t)ride(s, t));
        for (int i = 0; i < n; ++i) {
            all.push_back(out[i].tick);
            all.push_back((uint32_t)out[i].channel << 24 | (uint32_t)out[i].vel << 16 | (uint32_t)out[i].value << 8 |
                          out[i].rank);
        }
    }
    return all;
}
}   // namespace

int main() {
    for (int place = 1; place <= places(); ++place) {
        const WorldDesc& d = *atPlace(place);
        for (int k = 0; k < kKnobs; ++k) {
            const std::string who = std::string(d.name) + " " + d.knob[k].name;
            std::vector<int> heard(256, 0);   // by detent: does some preset play another way after it
            int most = 0;
            for (int p = 0; p < d.presets; ++p) {
                uint8_t knobs[kKnobs];
                memcpy(knobs, d.preset[p].knobs, sizeof knobs);
                const int last = lastStop(d, knobs, k), home = stopOf(d, knobs, k).at;
                if (last > most) most = last;
                knobs[k] = 0;
                if (stopOf(d, knobs, k).at != 0) fail(who + ": value 0 is not its first setting");
                for (int v = 1, seen = 1, before = 0; v <= 127; ++v) {
                    knobs[k] = (uint8_t)v;
                    const int at = stopOf(d, knobs, k).at;
                    if (at != before) ++seen;
                    if (at > last) fail(who + ": value " + std::to_string(v) + " is a setting past the last");
                    if (v == 127 && seen != last + 1)
                        fail(who + ": " + std::to_string(seen) + " runs of values for " + std::to_string(last + 1) +
                             " settings");
                    before = at;
                }
                Hits was;
                for (int at = 0; at <= last; ++at) {
                    knobs[k] = valueAtStop(d, knobs, k, at);
                    const KnobStop s = stopOf(d, knobs, k);
                    if (s.at != at) {
                        fail(who + ": no value is setting " + std::to_string(at) + " of " + std::to_string(last) +
                             " (" + d.preset[p].name + ")");
                        break;
                    }
                    if (s.word && strlen(s.word) > (size_t)kLongestWord)
                        fail(who + ": " + s.word + " is too long for its cell");
                    Hits now = play(d, knobs);
                    if (at && now != was) heard[(size_t)at] = 1;
                    was = std::move(now);
                }
                knobs[k] = valueAtStop(d, knobs, k, home);
                if (presetOf(d, knobs) != p)
                    fail(who + ": turned away and back, " + d.preset[p].name + " is no longer itself");
            }
            int quiet = 0;
            for (int at = 1; at <= most; ++at) {
                quiet = heard[(size_t)at] ? 0 : quiet + 1;
                if (quiet == kQuiet + 1)
                    fail(who + ": detents " + std::to_string(at - kQuiet) + " to " + std::to_string(at) +
                         " change nothing in any preset");
            }
            printf("%-26s %3d settings\n", who.c_str(), most + 1);
        }
    }
    printf("world_knobs: %s\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
