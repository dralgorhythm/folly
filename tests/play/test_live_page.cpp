// LIVE's page (gfx/scenes/LiveLamp.cpp) over what Folly hears: every knob shows, a sound lies where it was played, the
// lamp stands over the one that sounds, and after STOP it rests. LIVE_FILM=file: every picture, 960 x 540 RGB565.
//   ctest --test-dir tests/build -R live_page
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <algorithm>
#include <vector>

#include "ScreenStates.h"
#include "audio/Marks.h"
#include "audio/Strip.h"
#include "engines/Live.h"

namespace {
namespace lv = engines::live;
constexpr int kRate = 48000, kBlock = 32, kLane = 6, kFrameMs = 33, kBpm = 92;
constexpr double kStepSamples = kRate * 60.0 / kBpm / 4;
int checks = 0, fails = 0;
void ok(bool good, const char* what) {
    ++checks;
    if (!good) ++fails, printf("FAIL %s\n", what);
}

// A mouth's kick, clap and hat, and a tone while `bows`
struct Mouth {
    double t = 1e9, phase = 0;
    char what = '.';
    bool bows = false;
    uint32_t seed = 1;
    float white() {
        seed = seed * 1664525u + 1013904223u;
        return (float)(int32_t)seed / 2147483648.0f;
    }
    float next() {
        const float x = (float)t, loud = what < 'a' ? 0.8f : 0.4f;
        t += 1.0 / kRate;
        float y = bows ? 0.35f * sinf((float)(phase += 6.2831853 * 220 / kRate)) : 0.0f;
        const char c = (char)(what | 32);
        if (x < 0.4f && c == 'b') y += loud * expf(-16 * x) * sinf(6.2832f * (58 * x + 4 * (1 - expf(-35 * x))));
        if (x < 0.4f && c == 'k') y += loud * expf(-26 * x) * sinf(6.2832f * 900 * x) * (0.6f + 0.4f * white());
        if (x < 0.4f && c == 't') y += loud * expf(-40 * x) * white();
        return y;
    }
};

// The host's shelf is full of what a release has: LIVE's room takes the place of another's
const gfx::BackdropShelf& shelf() {
    static gfx::BackdropShelf s = testBackdrops();
    static std::vector<uint8_t> bytes[2];
    const std::string here = __FILE__, art = here.substr(0, here.rfind('/')) + "/../../content/art/live";
    for (int i = 0; i < 2; ++i) {
        std::ifstream file(art + (i ? "_cast.nbd" : ".nbd"), std::ios::binary);
        bytes[i].assign(std::istreambuf_iterator<char>(file), {});
        const core::UnitId was = core::unit::Wireless + (i ? gfx::kCast : 0);
        for (int k = 0; k < s.count; ++k)
            if (s.world[k] == was && gfx::Backdrop::parse(bytes[i].data(), bytes[i].size(), s.bd[k]))
                s.world[k] = lv::kDesc.id + (i ? gfx::kCast : 0);
    }
    return s;
}

struct Page {
    Rig r;
    audio::Strip strip;
    audio::Marks marks;
    std::vector<int16_t> own = std::vector<int16_t>(audio::Strip::kOwn), ring = std::vector<int16_t>(20 * kRate);
    std::vector<uint16_t> px, was;
    Mouth mouth;
    const char* plays = "................";
    float gain = 1.0f;
    double at = 0;   // samples since PLAY, or since the start
    long frames = 0;
    FILE* film = nullptr;
    uint32_t changed = 0, most = 0;

    Page() {
        r.lane(kLane) = r.lane(0);
        r.ui->layerDown(kLane);
        r.ui->layerUp(kLane);
        makeSound(r.sound(kLane), core::unit::Live, engines::paramsOf);
        r.key(Key::Flt1);
        r.pj->bpm = r.pj->grounds[0].bpm = kBpm;
        for (int l = 0; l < cap::kLanes; ++l)
            for (int s = 0; s < kMaxSteps; ++s) setStepOn(stepAt(r.pj->grounds[0], l, s), false);
        strip.init(own.data(), kRate);
        marks.init((float)kRate);
        strip.lend(ring.data(), (uint32_t)ring.size());
        r.sv.heard = &strip;
        r.sv.readsWork = false;
        r.seq = new Sequencer(*r.pj, r.tp, r.sink);
        r.seq->setSampleRate(kRate);
        r.seq->setHitRing(&r.ring);
        r.sv.ring = &r.ring;
        r.sv.seq = r.seq;
        if (const char* f = getenv("LIVE_FILM")) film = fopen(f, "ab");
        r.sv.now += 3000;
    }
    ~Page() {
        if (film) fclose(film);
    }
    int16_t& knob(int k) { return r.sound(kLane).params[k]; }
    void steps(std::initializer_list<int> on, int gate = 32) {
        for (int s = 0; s < 16; ++s) setStepOn(r.st(kLane, s), false);
        for (int s : on) setStepOn(r.st(kLane, s), true), r.st(kLane, s).vel = 110, r.st(kLane, s).gate = (uint8_t)gate;
    }
    void block() {
        r.seq->process(kBlock, r.sv.now);
        float x[kBlock];
        for (int i = 0; i < kBlock; ++i) {
            const int st = (int)((at + i) / kStepSamples);
            if (st != atStep) {
                atStep = st;
                if (plays[st % 16] != '.') mouth.what = plays[st % 16], mouth.t = 0;
            }
            x[i] = fmaxf(-1.0f, fminf(1.0f, gain * mouth.next()));
        }
        at += kBlock;
        BarNow now;
        now.playing = r.tp.playing;
        if (now.playing) {
            const double bar = 16 * kStepSamples, in = fmod(at - kBlock, bar);
            now.at = in < kBlock ? 0 : -1;
            now.bar = (int)((at - kBlock) / bar);
        }
        strip.block(x, kBlock, now, 0);
        marks.block(strip, x, kBlock);
    }
    int atStep = -1;
    void look() {
        static uint8_t arena[192 * 1024];
        gfx::Canvas cv(arena, sizeof arena);
        r.ui->settle();
        gfx::drawScreen(cv, *r.ui);
        was.swap(px);
        px.resize((size_t)gfx::kWidth * gfx::kHeight);
        for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(px.data() + (size_t)y * gfx::kWidth, y, 20);
        if (film) fwrite(px.data(), 2, px.size(), film);
        changed = 0;
        for (size_t i = 0; i < px.size() && was.size() == px.size(); ++i) changed += px[i] != was[i];
        if (changed > most) most = changed;
    }
    void picture() {
        for (int ms = 0; ms < kFrameMs; ms += 11) {
            for (; heard < (double)(r.sv.now + 11) * kRate / 1000; heard += kBlock) block();
            r.sv.now += 11;
            const uint32_t hit = r.tp.hitAtMs[kLane];
            if (hit) {
                const float gate = r.ring.count(kLane)
                    ? (float)r.ring.at(kLane, r.ring.count(kLane) - 1).gate * (float)(kStepSamples * 1000 / kRate) / 32
                    : 0.0f;
                r.sv.active[kLane] = (float)(r.sv.now - hit) < gate + (float)knob(lv::RELEASE);
            }
            r.ui->tick();
        }
        ++frames;
        look();
    }
    double heard = 0;
    void pass(float bars) {
        for (int n = (int)(bars * 16 * kStepSamples * 1000 / kRate / kFrameMs); n > 0; --n) picture();
    }
    void play() {
        r.key(Key::Play);
        at = 0, atStep = -1;
    }
};
}   // namespace

int main() {
    Page p;
    views::setBackdrops(&shelf());
    ok(views::backdropOf(lv::kDesc.id) && views::backdropOf(lv::kDesc.id + gfx::kCast), "its room and who is in it");
    p.heard = (double)p.r.sv.now * kRate / 1000;
    p.look();
    p.pass(0.3f);
    p.play();
    p.plays = "B.t.K.t.b.b.K.tt";
    p.pass(1);
    p.knob(lv::PLAYS) = lv::ON_STEPS, p.knob(lv::WHEN) = lv::LOW;
    p.steps({3, 6, 11, 14}, 48);
    p.pass(1);
    p.knob(lv::TUNE) = 120;
    p.pass(1);
    p.knob(lv::TUNE) = -50, p.knob(lv::REVERSE) = 1, p.knob(lv::WHEN) = lv::MID;
    p.pass(1);
    p.plays = "................", p.mouth.bows = true;
    p.knob(lv::PLAYS) = lv::ALWAYS, p.knob(lv::WHEN) = lv::BEAT, p.knob(lv::REVERSE) = 0;
    p.pass(1.5f);
    p.knob(lv::PLAYS) = lv::ON_STEPS, p.knob(lv::WHEN) = lv::LOW, p.knob(lv::REVERSE) = 1;
    p.steps({2, 6, 10, 14}, 80);
    p.pass(0.5f);
    p.mouth.bows = false, p.plays = "B.t.K.t.b.b.K.tt", p.gain = 2.0f;
    p.pass(1);
    p.plays = "................";
    p.r.key(Key::Play);
    p.pass(2);
    ok(p.changed == 0, "after STOP it rests");
    ok(p.most < gfx::kWidth * gfx::kHeight / 13, "a picture changes little");   // or the board holds it over two

    // what the panel does with a lane that stays open (audio/test_open_lane.cpp hears it)
    Transport& tp = p.r.tp;
    const uint16_t bit = 1 << kLane;
    tp.staysOpen = bit;
    p.r.key(Key::Stop);
    ok(tp.shut == bit, "STOP while nothing plays shuts it");
    p.r.key(Key::Mute);
    ok(!tp.shut && !p.r.pj->sounds[kLane].mute, "M opens what STOP shut");
    p.r.key(Key::Mute);
    ok(p.r.pj->sounds[kLane].mute, "M shuts it");
    p.r.key(Key::Mute);
    p.r.key(Key::Stop);
    p.r.key(Key::Play);
    p.r.ui->tick();
    ok(!tp.shut, "PLAY opens it");
    p.r.key(Key::Stop);
    ok(!tp.shut, "STOP while it plays leaves it open");
    tp.staysOpen = 0;
    // a World that must hear a lane hears what comes in
    setStepOn(stepAt(p.r.pj->grounds[tp.pat], 0, 0), true);
    p.r.ui->layerDown(2);
    p.r.ui->layerUp(2);
    p.r.key(Key::Osc1);
    ok(p.r.ui->mode() == Mode::World, "the World's page");
    const LaneHead& h = p.r.pj->grounds[tp.pat].lanes[2];
    const auto deaf = [&] {
        const worlds::WorldDesc* const d =
            h.over ? worlds::find(p.r.pj->grounds[tp.pat].worlds[h.world].type) : nullptr;
        return !d || d->ear != worlds::Ear::Needs;
    };
    for (int i = 0; i < 2 * worlds::places() && deaf(); ++i)
        p.r.ui->turn(0, i < worlds::places() ? 1 : -1), p.pass(0.1f);
    p.pass(0.2f);
    ok(!deaf() && p.r.pj->grounds[tp.pat].worlds[h.world].hear == kLane, "a World hears LIVE before a lane with steps");
    p.r.ui->layerDown(kLane);
    p.r.ui->layerUp(kLane);
    p.r.key(Key::Flt1);

    // each knob, one after the other from end to end, with nothing playing
    constexpr struct {
        int param, lo, hi, step;
    } kKnobs[] = {
        {lv::PLAYS, 0, 1, 1}, {lv::WHEN, 0, lv::kWhens - 1, 1}, {lv::REVERSE, 0, 1, 1}, {lv::TUNE, -240, 240, 60}};
    for (const auto& k : kKnobs) {
        p.knob(lv::PLAYS) = 0, p.knob(lv::WHEN) = lv::LOW, p.knob(lv::REVERSE) = 0, p.knob(lv::TUNE) = 0;
        std::vector<uint16_t> last;
        for (int v = k.lo; v <= k.hi; v += k.step) {
            p.knob(k.param) = (int16_t)v;
            for (int i = 0; i < 20; ++i) p.picture();
            int moved = 0;   // away from the knobs and the names
            for (size_t i = 92 * gfx::kWidth; i < 440 * gfx::kWidth && !last.empty(); ++i) moved += last[i] != p.px[i];
            if (!last.empty() && moved < 300)
                ++fails, printf("FAIL %s to %d moves %d pixels\n", lv::kDesc.params[k.param].name, v, moved);
            last = p.px;
        }
        ++checks;
    }
    // the light shows what shapes it
    p.knob(lv::ATTACK) = 0, p.knob(lv::SUSTAIN) = 1000;
    const auto brightest = [&](int encoder) {
        p.r.ui->turn(encoder, 1);
        uint32_t most = 0;
        for (int i = 0; i < 40; ++i) p.picture(), most = std::max(most, p.changed);
        return most;
    };
    ok(brightest(4) > 900 && brightest(6) > 900, "a turn of ATTACK or SUSTAIN shows the light");
    printf("live_page: %d checks, %d failed; %ld pictures, at most %.1f %% of the screen changed in one\n", checks,
           fails, p.frames, 100.0 * p.most / (gfx::kWidth * gfx::kHeight));
    return fails ? 1 : 0;
}
