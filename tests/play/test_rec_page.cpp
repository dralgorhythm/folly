// REC's page (gfx/pages/Record.cpp) with the recorder behind it: what comes in, the dot and its bars, a take, every
// knob, and rest after STOP. REC_FILM=file: every picture, 960 x 540 RGB565.
//   ctest --test-dir tests/build -R rec_page
#include "../app/BarsRig.h"
#include "LivePlace.h"

namespace {
constexpr int kBpm = 92;
constexpr double kStep = kRate * 60.0 / kBpm / 4;

struct Page {
    Player p{kBpm};
    Mouth mouth{kRate};
    const char* plays = "................";
    float gain = 1.0f;
    int atStep = -1;
    std::vector<uint16_t> px, was;
    uint32_t changed = 0, most = 0;
    long frames = 0;
    FILE* film = nullptr;

    Page() {
        views::setBackdrops(&shelf());
        if (const char* f = getenv("REC_FILM")) film = fopen(f, "wb");
        for (Sound& s : p.pj->sounds) s.mute = 1;
        p.plugged = [this] {
            const int st = p.tp->playing ? p.tp->gstep : -1;
            if (st != atStep) {
                atStep = st;
                if (st >= 0 && plays[st % 16] != '.') mouth.what = plays[st % 16], mouth.t = 0;
            }
            return fmaxf(-1.0f, fminf(1.0f, gain * mouth.next()));
        };
    }
    ~Page() {
        if (film) fclose(film);
    }
    void picture() {
        static uint8_t arena[192 * 1024];
        p.run(0.033);
        gfx::Canvas cv(arena, sizeof arena);
        p.ui->settle();
        gfx::drawScreen(cv, *p.ui);
        was.swap(px);
        px.resize((size_t)gfx::kWidth * gfx::kHeight);
        for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(px.data() + (size_t)y * gfx::kWidth, y, 20);
        if (film) fwrite(px.data(), 2, px.size(), film);
        changed = 0;
        for (size_t i = 0; i < px.size() && was.size() == px.size(); ++i) changed += px[i] != was[i];
        most = std::max(most, changed);
        ++frames;
    }
    void bars(double n) {
        for (int k = (int)(n * 16 * kStep / kRate / 0.033); k > 0; --k) picture();
    }
    // of the room between the knobs' two rows
    int moved(const std::vector<uint16_t>& from) const {
        int n = 0;
        for (size_t i = 118 * gfx::kWidth; i < 440 * gfx::kWidth; ++i) n += from[i] != px[i];
        return n;
    }
};
}   // namespace

int main() {
    Page g;
    Player& p = g.p;
    p.openRec(false);
    ok(p.ui->onBench(), "REC shows what Folly hears");
    g.bars(0.3);
    const std::vector<uint16_t> empty = g.px;
    g.most = 0;
    p.key(Key::Play);
    g.plays = "B.t.K.t.b.b.K.tt";
    g.bars(2);
    int lies = 0;
    for (int y = 97 * 3; y < 134 * 3; ++y)
        for (int x = 118 * 3; x < 310 * 3; ++x)
            lies += g.px[(size_t)(y * gfx::kWidth + x)] != empty[(size_t)(y * gfx::kWidth + x)];
    ok(lies > 4000, "what was played lies on the cake: " + std::to_string(lies));
    g.gain = 4.0f, p.ui->turn(1, 1);
    g.bars(1);
    g.gain = 1.0f, p.ui->turn(1, -1), g.plays = "b.......k.......";
    g.bars(1.6);
    g.plays = "................", g.mouth.bows = true;
    g.bars(0.9);
    g.mouth.bows = false, g.plays = "B.t.K.t.b.b.K.tt";
    g.bars(1.2);
    p.key(Key::Add);
    ok(p.ui->recOfLast() && p.ui->recording().bars == 2, "the dot keeps the last two bars");
    g.plays = "................";
    g.bars(3);
    ok(p.ui->recording().playing >= 0, "and they play");
    p.key(Key::Left);
    g.bars(0.5);
    p.ui->turn(7, -1);
    g.bars(1.5);
    p.key(Key::Stop);
    g.bars(1.6);
    ok(!g.changed, "after STOP it rests");
    ok(g.most < gfx::kWidth * gfx::kHeight / 10, "a picture changes little: " + std::to_string(g.most));

    // each knob, with nothing in the input
    p.key(Key::Clear);
    ok(p.ui->recording().state == REC_DONE, "CLEAR asks before a take goes");
    p.key(Key::Clear);
    ok(p.ui->recording().state == REC_IDLE, "again: it is gone");
    p.ui->turn(7, 4), p.ui->turn(7, -4);   // BARS on FREE, or the sound starts nothing and stops nothing
    static const char* const kNames[] = {"HEARS", "GAIN",    "MAKES",     "THRESHOLD",
                                         "INPUT", "MONITOR", "AUTO STOP", "BARS"};
    for (int i = 0; i < 8; ++i) {
        if (i == 2) continue;   // of a take in bars: below
        p.ui->turn(i, -200);
        g.bars(0.7);
        const std::vector<uint16_t> low = g.px;
        p.ui->turn(i, i == 5 || i == 1 || i == 3 ? 200 : 8);
        g.bars(0.7);
        const int moved = g.moved(low);
        ok(moved > 75, std::string(kNames[i]) + " shows from end to end: " + std::to_string(moved));
        p.ui->turn(i, -200);
        g.bars(0.7);
    }

    // a take in bars
    p.ui->turn(7, 2);
    p.key(Key::Play);
    g.plays = "B.t.K.t.b.b.K.tt";
    g.bars(0.5);
    p.key(Key::Rec);
    g.bars(3.5);
    ok(p.ui->recording().state == REC_DONE && p.ui->recording().bars == 2, "two bars were taken");
    g.bars(1);

    // MAKES: it goes to three lanes, and one UNDO brings back what they played
    const std::vector<uint16_t> one = g.px;
    p.ui->turn(2, 1);
    g.bars(0.7);
    ok(g.moved(one) > 2000, "MAKES lays three cloths: " + std::to_string(g.moved(one)));
    int8_t to[3];
    bool taken;
    ok(p.ui->recLands(to, taken), "there are three lanes for it");
    std::unique_ptr<Project> before(new Project(*p.pj));
    p.key(Key::Ok);
    ok(p.ui->recording().state == REC_IDLE, "the take is kept");
    int hits[3] = {};
    for (int k = 0; k < 3; ++k) {
        ok(p.pj->sounds[to[k]].engine == core::unit::Sampler, "lane " + std::to_string(to[k] + 1) + " plays the take");
        for (int s = 0; s < 32; ++s) hits[k] += stepOn(stepAt(p.pj->grounds[p.tp->pat], to[k], s));
    }
    ok(hits[0] == 6 && hits[1] == 4 && hits[2] >= 6,
       "low, middle, high: " + std::to_string(hits[0]) + ", " + std::to_string(hits[1]) + ", " +
           std::to_string(hits[2]));
    g.bars(1.5);
    p.key(Key::SongK);
    bool back = true;
    for (int k = 0; k < 3; ++k)
        back = back && !memcmp(&p.pj->sounds[to[k]], &before->sounds[to[k]], sizeof(Sound)) &&
            !memcmp(&p.pj->grounds[0].lanes[to[k]], &before->grounds[0].lanes[to[k]], sizeof(LaneHead));
    ok(back, "one UNDO brings the three lanes back");

    // HEARS: a lane in place of the line input, stored with the song. Its take sounds in its place, and mutes it.
    p.key(Key::Stop);
    g.plays = "................";
    constexpr int kHeard = 3;
    p.ui->turn(0, -200);
    ok(!p.pj->hears && p.ui->recSettings().source == REC_LINE, "HEARS begins at LINE IN");
    p.ui->turn(1, -20), p.ui->turn(1, 4), p.ui->turn(4, 2);
    ok(p.pj->lineGain == 4 && p.pj->lineSide == 2, "GAIN and INPUT are the song's");
    p.ui->turn(1, -20), p.ui->turn(4, -2);
    makeSound(p.pj->sounds[0], core::unit::Live, engines::paramsOf);
    p.pj->sounds[0].mute = 0;
    p.ui->turn(5, 20);
    ok(p.ui->recSettings().monitor && !p.ui->recSettings().laneOpen, "MONITOR lets the input through");
    p.tp->staysOpen = 1;   // (the audio says so: tests/audio/test_open_lane.cpp)
    p.run(0.1);
    p.ui->turn(5, 1);
    ok(p.ui->recSettings().laneOpen && p.said() == "OPEN LANE PLAYS IT", "an open lane does it: " + p.said());
    p.pj->sounds[0].mute = 1;
    p.run(0.1);
    ok(!p.ui->recSettings().laneOpen, "a muted one doesn't");
    p.tp->staysOpen = 0;
    p.ui->turn(5, -200);
    p.ui->turn(0, 1);
    ok(p.pj->hears == 2, "a lane that is LIVE is passed over: " + std::to_string(p.pj->hears));
    p.pj->sounds[0] = before->sounds[0];
    p.ui->turn(0, 2);
    ok(p.pj->hears == kHeard + 1, "HEARS is lane 4: " + std::to_string(p.pj->hears));
    p.run(2.0);
    p.ui->turn(0, 200);
    ok(p.ui->recSettings().source == REC_FOLLY && p.pj->hears == kHeard + 1, "FOLLY leaves the song's own as it was");
    p.ui->turn(0, -1);
    p.ui->turn(0, -6);
    ok(p.pj->hears == kHeard + 1 && p.ui->recSettings().source == REC_LANE, "and back to the lane");
    makeSound(p.pj->sounds[kHeard], core::unit::Drum, engines::paramsOf);
    p.pj->sounds[kHeard].mute = 0;
    Ground& gr = p.pj->grounds[p.tp->pat];
    for (int s = 0; s < 16; s += 4) setStepOn(stepAt(gr, kHeard, s), true), stepAt(gr, kHeard, s).vel = 120;
    p.key(Key::Play);
    g.bars(0.5);
    ok(p.ui->recLevel() > 0.02f, "the lane is heard: " + std::to_string(p.ui->recLevel()));
    const auto loudest = [&](double n) {
        const size_t from = p.out.size();
        g.bars(n);
        float most = 0.0f;
        for (size_t i = from; i < p.out.size(); ++i) most = fmaxf(most, fabsf(p.out[i]));
        return most;
    };
    p.key(Key::Rec);
    g.bars(3.6);
    ok(p.ui->recording().state == REC_DONE && p.ui->recording().bars == 2, "two bars of the lane were taken");
    int16_t top = 0;
    for (uint32_t i = 0; i < p.ui->recording().frames; ++i)
        top = std::max<int16_t>(top, (int16_t)abs(p.ui->recording().data[i]));
    const float both = loudest(2);
    ok(both < 1.01f * (float)top / 32767.0f * p.ui->recording().whole,
       "the take sounds alone: " + std::to_string(both) + " of " +
           std::to_string((float)top / 32767.0f * p.ui->recording().whole));
    p.key(Key::Ok);
    ok(p.pj->sounds[kHeard].mute && p.pj->sounds[p.ui->sel()].engine == core::unit::Sampler,
       "the lane it is of is muted, the lane in hand plays it");
    printf("rec_page: %d checks, %d failed; %ld pictures, at most %.1f %% of the screen changed in one\n", checks,
           fails, g.frames, 100.0 * g.most / (gfx::kWidth * gfx::kHeight));
    return fails ? 1 : 0;
}
