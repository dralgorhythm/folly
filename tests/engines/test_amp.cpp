// The envelope over a struck engine's sound (engines/Amp.h): off at its start values, new on every hit, no click, and
// a note it has ended stays ended under the next.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "EngineHost.h"
#include "Measure.h"
#include "engines/Amp.h"
#include "engines/Registry.h"

using namespace engines;
using namespace enginehost;

namespace {

int knobOf(const EngineDesc& d, const char* name) {
    for (int i = 0; i < d.nParams; ++i)
        if (!std::strcmp(d.params[i].name, name)) return i;
    return -1;
}
struct Event {
    int at;
    int8_t note;   // under 0: the note ends
    uint8_t vel;
};
std::vector<float> played(const EngineDesc& d, const std::vector<int16_t>& v, const std::vector<Event>& events, int n) {
    Lane L(d, v.data());
    std::vector<float> out((size_t)n, 0.0f);
    int at = 0;
    for (const Event& e : events) {
        L.render(out.data() + at, e.at - at);
        at = e.at;
        if (e.note < 0) d.release(L.voice);
        else {
            NoteEvent ev{};
            ev.step = core::kNoStep;
            ev.note = e.note;
            ev.vel = e.vel;
            ev.ratchet = 1;
            ev.gate = 96;
            d.start(L.voice, L.patch, ev, L.ctx);
        }
    }
    L.render(out.data() + at, n - at);
    return out;
}
double db(const std::vector<float>& y, double from, double to) {
    double s = 0;
    for (int i = ms(from); i < ms(to); ++i) s += (double)y[(size_t)i] * (double)y[(size_t)i];
    return 10 * std::log10(s / (ms(to) - ms(from)) + 1e-14);
}
double jump(const std::vector<float>& y, int at) {   // the largest step around a sample
    double m = 0;
    for (int i = at - 4; i < at + 8; ++i) m = std::fmax(m, std::fabs((double)(y[(size_t)i + 1] - y[(size_t)i])));
    return m;
}

}   // namespace

int main() {
    int engines = 0;
    for (int e = 0; e < count(); ++e) {
        const EngineDesc& d = *at(e);
        const int release = knobOf(d, "RELEASE"), attack = knobOf(d, "ATTACK");
        if (release < 0 || d.params[release].def != amp::kRings) continue;
        ++engines;
        for (int p = 0; p < d.presets.count; ++p) {   // every sound the engine had leaves it off
            const int16_t* v = d.presets.values(p) + attack;
            CHECK(v[amp::kAttack] == 0 && v[amp::kSustain] == 1000 && v[amp::kRelease] == amp::kRings);
        }
        std::vector<int16_t> v;
        for (int i = 0; i < d.nParams; ++i) v.push_back(d.params[i].def);
        for (const char* longer : {"DECAY A", "DECAY B", "LO DECAY", "HI DECAY", "DECAY"})
            if (const int k = knobOf(d, longer); k >= 0 && k < attack) v[(size_t)k] = d.params[k].hi;
        const auto with = [&](std::initializer_list<std::pair<int, int>> set) {
            std::vector<int16_t> w = v;
            for (const auto& s : set) w[(size_t)(attack + s.first)] = (int16_t)s.second;
            return w;
        };
        // RELEASE ends it, SUSTAIN and DECAY bring it down
        const std::vector<float> plain = played(d, v, {{0, 60, 110}, {ms(300), -1, 0}}, ms(1200));
        const std::vector<float> let =
            played(d, with({{amp::kRelease, 60}}), {{0, 60, 110}, {ms(300), -1, 0}}, ms(1200));
        CHECK(std::equal(let.begin(), let.begin() + ms(299), plain.begin()));
        CHECK(db(let, 370, 420) < db(plain, 370, 420) - 45);
        const std::vector<float> low =
            played(d, with({{amp::kSustain, 250}, {amp::kDecay, 100}}), {{0, 60, 110}}, ms(600));
        CHECK_IN(db(low, 300, 400) - db(plain, 200, 300), -30, -8, "SUSTAIN 25%, dB");
        // ATTACK on the first hit and on one over a sounding note, and neither starts with a click
        const std::vector<float> twice =
            played(d, with({{amp::kAttack, 200}}), {{0, 60, 110}, {ms(500), 60, 110}}, ms(1000));
        CHECK(db(twice, 0, 20) < db(twice, 180, 220) - 10);
        CHECK(db(twice, 505, 520) < db(twice, 680, 720) - 10);
        double usual = 0;
        for (int i = ms(150); i < ms(490); ++i)
            usual = std::fmax(usual, std::fabs((double)(twice[(size_t)i + 1] - twice[(size_t)i])));
        CHECK(jump(twice, ms(500)) < 1.2 * usual);
        // an ended note stays ended under a softer one: the soft one alone, within 1 dB
        const std::vector<int16_t> shorter = with({{amp::kRelease, 80}});
        const std::vector<float> under =
            played(d, shorter, {{0, 60, 127}, {ms(200), -1, 0}, {ms(270), 67, 40}}, ms(600));
        const std::vector<float> alone = played(d, shorter, {{0, 67, 40}}, ms(330));
        CHECK_IN(db(under, 300, 380) - db(alone, 30, 110), -1, 1, "a soft hit after an ended one, dB");
        const std::vector<float> two =
            played(d, shorter, {{0, 60, 127}, {ms(200), -1, 0}, {ms(270), 67, 40}, {ms(270), 67, 40}}, ms(600));
        CHECK_IN(db(two, 300, 380) - db(alone, 30, 110), -1, 1, "two soft hits at one sample after it, dB");
        // ATTACK locked on one step, over a note that rang with the envelope at rest: that note fades, it is not cut
        {
            Lane L(d, v.data());
            std::vector<float> y((size_t)ms(800), 0.0f);
            NoteEvent ev{};
            ev.step = core::kNoStep;
            ev.note = 60;
            ev.vel = 110;
            ev.ratchet = 1;
            ev.gate = 96;
            const auto hit = [&](std::initializer_list<std::pair<int, int>> set, int from, int to) {
                d.compile(with(set).data(), L.ctx, L.patch);
                d.start(L.voice, L.patch, ev, L.ctx);
                L.render(y.data() + ms(from), ms(to) - ms(from));
            };
            // the first one leaves the envelope a last sample of its own, which is not the second's
            hit({{amp::kDecay, 1000}, {amp::kSustain, 900}}, 0, 100);
            hit({}, 100, 400);
            double before = 0;
            for (int i = ms(300); i < ms(400) - 5; ++i)
                before = std::fmax(before, std::fabs((double)(y[(size_t)i + 1] - y[(size_t)i])));
            hit({{amp::kAttack, 300}}, 400, 800);
            std::printf("%s: largest step %.4f before a hit with ATTACK locked, %.4f at it\n", d.name, before,
                        jump(y, ms(400)));
            CHECK(jump(y, ms(400)) < 1.2 * before);
            CHECK(db(y, 405, 420) < db(y, 680, 720) - 10);
        }
        // turned back to rest while it rings, it comes up without a jump
        for (const auto& used : {with({{amp::kSustain, 100}, {amp::kDecay, 100}}), with({{amp::kRelease, 1000}})}) {
            Lane L(d, used.data());
            std::vector<float> y((size_t)ms(600), 0.0f);
            NoteEvent ev{};
            ev.step = core::kNoStep;
            ev.note = 60;
            ev.vel = 110;
            ev.ratchet = 1;
            ev.gate = 96;
            d.start(L.voice, L.patch, ev, L.ctx);
            L.render(y.data(), ms(100));
            d.release(L.voice);
            L.render(y.data() + ms(100), ms(400));
            d.compile(v.data(), L.ctx, L.patch);
            L.render(y.data() + ms(500), ms(100));
            CHECK_IN(db(y, 500, 510) - db(y, 485, 495), -7, 7, "back to rest while it rings, dB");
        }
    }
    CHECK(engines == 4);
    return done();
}
