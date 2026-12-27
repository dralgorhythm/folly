// The knock (app/UiKnock.cpp) is heard: in every Starter its first knock stands close under the loudest drum of the kit, and an answer close
// under the hit it answers, both as they are and on a small speaker (what is left of them over 400 Hz). A page that waits for a knock nobody heard is broken.
// Run: ctest --test-dir tests/build -R knock_level
#include <math.h>

#include <algorithm>
#include <memory>

#include "ScreenStates.h"
#include "app/Starters.h"
#include "audio/Instrument.h"

namespace {

constexpr double kRate = 48000.0, kSilent = -60.0;
constexpr int kBlock = 32, kSettle = 30, kBlocks = 900;   // 0.6 s of a hit
constexpr int kFirm = 100;                                // Ui::kLiveVel: a hit by hand
constexpr double kUnder = 8.0, kOwn = 10.0, kOver = 0.5;  // dB: at most so far under (their own hits are another note, which a sound may have softer), and never over

int fails = 0;
void ok(bool c, const std::string& m) { if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); } }

struct Loud { double peak, small; };   // dB: its highest sample, and its loudest 50 ms over 400 Hz
Loud heard(Project& pj, const SampleLib& lib, const LiveHit& hit) {
    Transport tp;
    auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, pj, tp, lib);
    float l[kBlock], r[kBlock];
    for (int b = 0; b < kSettle; ++b) { inst->beginBlock(); inst->render(l, r, kBlock); }
    tp.live.push(hit);
    const double a = exp(-2.0 * M_PI * 400.0 / kRate), smooth = 1.0 / (0.05 * kRate);
    double peak = 0, most = 0, mean = 0, in1 = 0, out1 = 0, out2 = 0;
    for (int b = 0; b < kBlocks; ++b) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) {
            peak = std::max({peak, (double)fabsf(l[i]), (double)fabsf(r[i])});
            const double in = 0.5 * (l[i] + r[i]), one = a * (out1 + in - in1);
            out2 = a * (out2 + one - out1);
            in1 = in;
            out1 = one;
            mean += (out2 * out2 - mean) * smooth;
            most = std::max(most, mean);
        }
    }
    return {20 * log10(peak + 1e-6), 10 * log10(most + 1e-12)};
}
std::vector<LiveHit> theirs(Rig& r, uint32_t ms, bool first) {   // what the far side plays while time goes by
    std::vector<LiveHit> out;
    for (uint32_t t = 0; t < ms; t += 10) {
        r.sv.now += 10;
        r.ui->tick();
        for (LiveHit h; r.tp.live.pop(h);) if (!h.up && (first || h.vel < kFirm)) out.push_back(h);
    }
    return out;
}
bool drum(Role r) { return r == Role::Kick || r == Role::Snare || r == Role::Hat || r == Role::Perc || r == Role::Tom; }

}  // namespace

int main() {
    shippedPresets();
    for (const StarterDef& s : kStarters) {
        Rig r;
        dealStarter(*r.pj, s.card, 0, true);
        for (int i = 0; i < kFinds; ++i) r.sv.finds += std::to_string(kFindRows[i].id) + " NIGHT BUS\n";   // (everything found: the last evening, where somebody knocks)
        r.ui->readControllers();
        r.shiftKey(Key::Glob);
        const std::vector<LiveHit> first = theirs(r, 3000, true);
        if (first.size() != 3) { ok(false, std::string(s.name) + ": no first knock"); continue; }
        Loud top{-99, -99};
        double least = 99, most = -99;
        for (int l = 0; l < s.nLanes; ++l) {
            const Loud yours = heard(*r.pj, *r.lib, LiveHit{(uint8_t)l, kFirm, 0, 0, 0});
            if (yours.peak < kSilent) continue;   // (a sample that is only on the card)
            if (drum((Role)r.pj->sounds[l].role)) top = {std::max(top.peak, yours.peak), std::max(top.small, yours.small)};
            r.ui->layerDown(l);
            r.ui->layerUp(l);
            for (const LiveHit& h : theirs(r, 4000, false)) {
                const Loud back = heard(*r.pj, *r.lib, h);
                const double under = std::max(yours.peak - back.peak, yours.small - back.small);
                const std::string what = std::string(s.name) + " lane " + std::to_string(l + 1) + (h.notch == kLiveBase ? "" : ", their own hit");
                least = std::min(least, under);
                most = std::max(most, under);
                ok(under <= (h.notch == kLiveBase ? kUnder : kOwn), what + ": the answer is " + std::to_string(under) + " dB under the hit");
            }
        }
        const Loud k = heard(*r.pj, *r.lib, first[0]);
        printf("%-16s first knock on lane %2d: %5.1f dB under the loudest drum, %5.1f on a small speaker; answers %.1f to %.1f under\n", s.name, first[0].lane + 1, top.peak - k.peak, top.small - k.small, least, most);
        ok(top.small - k.small <= kUnder && top.small - k.small >= -kOver, std::string(s.name) + ": its first knock is not where it belongs");
    }
    printf("knock_level: %d failed\n", fails);
    return fails != 0;
}
