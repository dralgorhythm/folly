// What a page reads of the sound itself (fx/lane/LaneScope.h): each lane's own, before its fader and PUMP, and the mix's; a tone stands at its pitch in
// the spectrum of its lane alone; nobody asking, nothing runs; and asking changes nothing in what is heard.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "app/FxSettings.h"
#include "fx/FxSection.h"
#include "gfx/Spectrum.h"
#include "gfx/WaveScratch.h"

namespace gfx { Columns gColumns; }   // Spectrum's workspace, PrismFace's in the firmware

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, P = fx::FxSection::kSounds;
using Scope = fx::lane::LaneScope;
int fails = 0;
void ok(bool good, const char* what) {
    printf("%s %s\n", good ? "  " : "FAIL", what);
    fails += !good;
}

float pitchOf(int lane) { return 110.0f * std::pow(2.0f, 0.55f * (float)lane); }   // 110 Hz to 3.4 kHz

struct Rig {
    std::vector<uint32_t> lines = std::vector<uint32_t>(cap::kFxLineBytes / sizeof(uint32_t));
    std::unique_ptr<fx::FxSection> s = std::make_unique<fx::FxSection>();
    app::FxSettings f;
    float l[P][kBlock], r[P][kBlock], gain[P];
    int at = 0;
    bool looks = false;
    Rig() {
        app::defaultFx(f);
        s->setLaneLines(lines.data(), 1);
        s->init(kSr);
        for (float& g : gain) g = 1.0f;
        s->apply(f, 120);
    }
    std::vector<float> play(uint32_t mask, float seconds, float amp = 0.25f) {
        std::vector<float> out;
        for (int b = (int)(seconds * kSr) / kBlock; b-- > 0; at += kBlock) {
            float *pl[P], *pr[P], ol[kBlock] = {}, orr[kBlock] = {};
            for (int p = 0; p < P; ++p) {
                pl[p] = l[p];
                pr[p] = r[p];
                for (int i = 0; i < kBlock; ++i) l[p][i] = r[p][i] = (mask >> p) & 1u ? amp * (float)std::sin(6.283185307 * pitchOf(p) * (double)(at + i) / kSr) : 0.0f;
            }
            if (looks && b % 23 == 0) s->scope()->ask();   // (a page every 17 ms or so)
            s->look(kBlock);
            s->process(pl, pr, gain, mask, ol, orr, kBlock);
            out.insert(out.end(), ol, ol + kBlock);
        }
        return out;
    }
    float top(int ring) {   // the pitch its spectrum is highest at, Hz; 0: silence
        int head = 0, best = 0;
        const int16_t* const v = s->scope()->ring(ring, head);
        uint8_t out[gfx::spectrum::kPitches];
        gfx::spectrum::of(v, head, out);
        for (int i = 1; i < gfx::spectrum::kPitches; ++i) if (out[i] > out[best]) best = i;
        return out[best] ? gfx::spectrum::pitchAt((float)best) : 0.0f;
    }
    float loud(int ring) const { return s->scope() ? const_cast<Rig*>(this)->s->scope()->loud(ring) : 0.0f; }
};
bool near(float a, float b, float by) { return std::fabs(a - b) <= by * b; }
}  // namespace

int main() {
    static_assert(Scope::kSamples == gfx::spectrum::kSamples, "a ring is what a spectrum takes");
    {
        Rig a;
        a.play(1, 0.2f);
        ok(a.top(0) == 0.0f && a.loud(0) == 0.0f, "nobody asks: nothing is written");
        a.looks = true;
        a.play(0x3ff, 0.3f);
        bool place = true, level = true;
        for (int p = 0; p < P; ++p) {
            const float hz = a.top(p);
            printf("     lane %d: %.0f Hz in, %.0f Hz seen, %.3f loud\n", p + 1, pitchOf(p), hz, a.loud(p));
            place = place && near(hz, pitchOf(p), 0.05f);
            level = level && near(a.loud(p), 0.25f, 0.05f);
        }
        ok(place, "each lane's tone stands at its pitch in its own spectrum");
        ok(level, "and is as loud as it is");
        a.play(4, 0.3f);
        ok(near(a.top(Scope::kMix), pitchOf(2), 0.05f) && near(a.top(2), pitchOf(2), 0.05f), "the mix's ring has what plays");
        ok(a.top(0) == 0.0f && a.loud(0) == 0.0f && a.top(9) == 0.0f, "a lane that has stopped is silence");
        a.gain[2] = 0.0f;
        a.play(4, 0.3f);
        ok(near(a.top(2), pitchOf(2), 0.05f) && near(a.loud(2), 0.25f, 0.05f), "its fader down: the lane's is there all the same");
        a.s->scope()->level(2, 0.1f);
        a.play(4, 0.8f);
        ok(near(a.loud(2), 0.025f, 0.05f), "taken at its sound's own trim");
        a.s->scope()->level(2, 1.0f);
        ok(a.top(Scope::kMix) == 0.0f, "and the mix's is silence");
        a.looks = false;
        a.play(4, 0.6f);
        ok(!a.s->look(kBlock), "nobody has looked for half a second: it stops");
        a.looks = true;
        a.play(0, 0.05f);
        ok(a.top(2) == 0.0f, "opened again, it starts from silence");
    }
    {   // PUMP after it
        Rig a;
        a.looks = true;
        a.f.comp[app::kFxDuckDepth] = 127;
        a.s->apply(a.f, 120);
        a.s->setDuckAmount(3, 1.0f);
        a.s->duckHit(0);
        const std::vector<float> out = a.play(8, 0.02f);
        float heard = 0.0f;
        for (size_t i = out.size() / 2; i < out.size(); ++i) heard = std::fmax(heard, std::fabs(out[i]));
        ok(heard < 0.1f && a.loud(3) > 0.2f, "PUMP presses the lane, and its own sound is whole");
        ok(a.s->duckLevel() > 0.5f, "what PUMP takes now can be read");
    }
    {   // an effect of the lane's own is in it
        Rig a;
        a.looks = true;
        fx::lane::Settings w;
        w.rec[0].effect = core::unit::LaneDelay;
        fx::lane::defaults(*fx::lane::find(core::unit::LaneDelay), w.rec[0].v);
        w.rec[0].v[fx::lane::WET] = 1000;
        a.s->setLane(1, w);
        a.play(2, 1.0f);
        a.play(0, 0.2f);
        ok(a.loud(1) > 0.02f && near(a.top(1), pitchOf(1), 0.05f), "a lane's echo is in its ring when the lane has stopped");
    }
    {
        Rig a, b;
        b.looks = true;
        a.f.send[1][0] = b.f.send[1][0] = 60;
        a.s->apply(a.f, 120);
        b.s->apply(b.f, 120);
        ok(a.play(0x155, 0.5f) == b.play(0x155, 0.5f), "asked for or not, the sound is the same, bit for bit");
        b.play(1, 0.2f, 3.0f);
        ok(near(b.top(0), pitchOf(0), 0.05f) && b.loud(0) > 2.0f, "over full scale it is cut, and says how far over it was");
    }
    printf("%s\n", fails ? "FAILED" : "all good");
    return fails ? 1 : 0;
}
