// REC with BARS (docs/RECORDING.md): a take keeps the song's bar lines and comes back in time and as loud as it was
// heard.
#include "gfx/Bench.h"
#include "gfx/Shelf.h"
#include "BarsRig.h"

namespace {
double loud(const float* x, size_t n) {
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) s += (double)x[i] * x[i];
    return 10.0 * log10(s / (double)n + 1e-20);
}

void twoBars(int main, int level, bool second = false, int swingAfter = 30, bool card = false) {
    Player p;
    p.pj->master = (uint8_t)main;
    defaultFx(p.pj->fx);   // what the song goes through it would go through twice
    p.pj->swing = 30;
    p.pj->sounds[kLane].colour[engines::colour::LEVEL] = (int16_t)level;
    p.pj->sounds[kLane].colour[engines::colour::REVERB] = 600;   // as another sound left it
    const int bar = kRate * 60 * 4 / 100;
    p.ui->keyDown(Key::Play);
    p.ui->keyUp(Key::Play);
    p.run(second ? 0.7 : 2.7);
    if (card) {
        ok(p.tp->cards.land(*p.pj, 19, CardCtx{0, (uint8_t)kLane, nullptr}), "Deep Water is down");
        for (Ground& g : p.pj->grounds) g.lanes[kLane].accent = 60, setRide(g.lanes[kLane], 1);
    }
    p.openRec(true);
    p.key(Key::Rec);
    ok(p.sv.recorder.state() == audio::Recorder::Armed && p.said().find("WAITING FOR THE BAR") == 0,
       "REC waits for the bar line: " + p.said());
    ok(p.until(REC_TAKING, 2.5) && p.tp->gstep % 16 == 0,
       "it begins on the next bar line: step " + std::to_string(p.tp->gstep));
    const int began = p.tp->gstep;
    ok(p.until(REC_DONE, 6.0) && p.tp->gstep == began + 32, "and ends by itself two bars on");
    const audio::Recorder& r = p.sv.recorder;
    ok(r.frames() == (uint32_t)(2 * bar) && r.bars() == 2, "two bars to the sample: " + std::to_string(r.frames()));

    const size_t done = p.out.size();
    p.run(10.0);
    // it sounds in place of the song, and the same again two bars later
    std::vector<int16_t> take(p.sv.room.begin(), p.sv.room.begin() + 2 * bar);
    const std::vector<int16_t> heard = take;
    size_t line = done;   // its first frame, found by its sound
    double best = 1e9;
    for (size_t at = done - kBlock; at < done; ++at) {
        double d = 0.0;
        for (size_t i = 500; i < 4000; ++i) d += fabs((double)p.out[at + i] - take[i] / 32767.0);
        if (d < best) best = d, line = at;
    }
    double worst = 0.0;
    for (size_t i = 500; i < (size_t)(3 * bar); ++i)
        if (i % (size_t)(2 * bar) > 500)
            worst = std::max(worst, fabs((double)p.out[line + i] - take[i % (size_t)(2 * bar)] / 32767.0));
    ok(worst < 1e-4, "it goes round and round in time: off by " + std::to_string(worst));

    const Sound was = p.pj->sounds[kLane];
    const LaneHead head = p.pj->grounds[1].lanes[kLane];
    size_t from = 0, to = 0;
    p.sv.writing = [&] {
        from = p.out.size();
        for (int i = 0; i < 2 * kRate / kBlock * 2; ++i) p.sound();
        to = p.out.size();
    };
    p.key(Key::Ok);
    worst = 0.0;
    for (size_t i = from + 500; i < to; ++i)
        if (const size_t at = (i - line) % (size_t)(2 * bar); at > 500)
            worst = std::max(worst, fabs((double)p.out[i] - heard[at] / 32767.0));
    ok(to > from && worst < 1e-3,
       "it goes on in the same place while the card is written: off by " + std::to_string(worst));
    const SliceMap* cut = findSlices(*p.pj, p.lib->count - 1);
    ok(cut && cut->count > 1 && cut->s[0].flags >> kSliceSwing == 30,
       "cut there and then, with the swing it has in it");
    const Sound& now = p.pj->sounds[kLane];
    ok(now.engine == core::unit::Sampler && audio::sounds::pagesOf(now)[lanePageIndex(PG_SLC)][SLC_MODE] == SLICE_SYNC,
       "three bars: the lane has it, on SYNC: " + p.said());
    ok(kSliceBeats[audio::sounds::pagesOf(now)[lanePageIndex(PG_SLC)][SLC_BEATS]] == 8, "as eight beats");
    if (began % 32) std::rotate(take.begin(), take.begin() + bar, take.end());   // it began on the loop's second bar
    ok(began % 32 == (second ? 16 : 0), "which bar it began on");
    ok(!now.mute && p.pj->sounds[0].mute, "the lanes that were in it are muted");
    p.pj->swing = (uint8_t)swingAfter;
    p.inst->watch();
    p.run(1.0);
    while (p.tp->gstep % 32 != 31) p.block();
    while (p.tp->gstep % 32) p.out.clear(), p.block();
    if (card)
        p.tp->cards.home(*p.pj), p.inst->watch(), p.run(4.8 * 2), p.out.erase(p.out.begin(), p.out.begin() + 4 * bar);
    p.run(5.0);
    std::vector<float> a(p.out.begin(), p.out.begin() + 2 * bar), b(take.size());
    for (size_t i = 0; i < b.size(); ++i) b[i] = take[i] / 32767.0f;
    const double diff = loud(a.data(), a.size()) - loud(b.data(), b.size());
    printf("MAIN %d, LEVEL %.1f: the kept take is %.2f dB from what was heard\n", main, level / 10.0, diff);
    ok(fabs(diff) < 1.0, "as loud as it was heard: " + std::to_string(diff) + " dB");
    double same = 0.0, rest = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
        same += (double)b[i] * b[i], rest += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
    ok((rest < 0.01 * same) == (swingAfter == 30),
       "and the same sound at the same time, swing and all: what differs is " +
           std::to_string(10.0 * log10(rest / same)) + " dB of it");
    p.pj->swing = 30;
    p.key(Key::SongK);
    if (!card)
        ok(!memcmp(&p.pj->sounds[kLane], &was, sizeof was) &&
               !memcmp(&p.pj->grounds[1].lanes[kLane], &head, sizeof head),
           "one UNDO brings the old lane back");
}

void stopped() {
    Player p;
    p.key(Key::Play);
    p.openRec(false);
    p.key(Key::Rec);
    p.until(REC_TAKING, 6.0);
    p.run(1.0);
    p.tp->playing = 0;
    p.run(0.1);
    ok(p.sv.recorder.state() == audio::Recorder::Done && !p.sv.recorder.bars() && p.sv.recorder.frames() > kRate / 2,
       "STOP ends the take where it is");
    p.key(Key::Ok);
    ok(audio::sounds::pagesOf(p.pj->sounds[kLane])[lanePageIndex(PG_SLC)][SLC_MODE] != SLICE_SYNC,
       "and it is a sample like another");

    p.key(Key::Rec);
    ok(p.ui->recSettings().need == 0 && !p.sv.recorder.bars() && p.sv.recorder.state() == audio::Recorder::Capturing,
       "stopped, the sound starts the take: " + p.said());
}

// The line input comes late: the take is shifted by that much
void lineIn() {
    Player p(120);
    p.sv.late = 96;
    p.key(Key::Play);
    p.openRec(false);
    p.ui->turn(7, -1);
    p.run(0.05);
    p.key(Key::Rec);
    ok(p.until(REC_DONE, 6.0) && p.sv.recorder.frames() == kRate * 2,
       "one bar of the line input: " + std::to_string(p.sv.recorder.frames()));
    p.run(0.5);
    const int beat = p.sv.recorder.playing();
    ok(beat > 0, "and it goes round over the song");
    p.ui->turn(0, 20);
    p.run(0.05);
    ok(p.ui->recSettings().source == 1 && p.sv.recorder.playing() > 0 &&
           loud(&p.out[p.out.size() - 1000], 1000) > -60.0,
       "still over it, with HEARS turned for the next");
    p.ui->turn(0, -20);
    p.ui->turn(7, 3);
    p.run(0.05);
    p.key(Key::Clear);
    p.key(Key::Clear);
    ok(p.sv.recorder.state() == audio::Recorder::Idle, "dropped");
    p.sv.room.resize(4 * kRate);
    p.key(Key::Rec);
    ok(p.sv.recorder.state() == audio::Recorder::Idle && p.said().find("FEWER BARS") != std::string::npos,
       "eight bars do not fit: " + p.said());

    p.ui->turn(7, -2);
    p.run(0.05);
    p.key(Key::Rec);
    ok(p.sv.recorder.state() == audio::Recorder::Armed && p.sv.recorder.bars() == 2, "two bars are asked for");
    p.ui->turn(7, -1);
    p.run(0.05);
    ok(p.sv.recorder.state() == audio::Recorder::Armed && p.sv.recorder.bars() == 1,
       "and one it is: " + std::to_string(p.sv.recorder.bars()));
    ok(p.until(REC_TAKING, 2.5), "it begins");
    p.run(0.1);
    p.ui->turn(7, 1);
    p.run(0.05);
    ok(kRecBars[p.ui->recSettings().bars] == 1, "a take under way keeps its bars");
    p.pj->bpm = 90;
    p.run(0.1);
    ok(p.sv.recorder.state() == audio::Recorder::Done && !p.sv.recorder.bars() && p.said() == "TAKE LOST ITS BARS",
       "the tempo moves: " + p.said());
    p.key(Key::Clear);
    p.key(Key::Clear);
    p.key(Key::Rec);
    p.key(Key::Lane);
    ok(p.sv.recorder.state() == audio::Recorder::Idle && p.said() == "REC DISARMED",
       "HOME gives the wait up: " + p.said());
}

// Kept between its end and the line where it begins again: the recorder alone
void turnedAtItsEnd() {
    static audio::LineIn line;
    audio::Recorder r;
    constexpr int kBars = 4 * kBlock;   // four blocks
    static int16_t room[3 * kBars];
    audio::Recorder::Config c;
    c.source = audio::Recorder::Output;
    c.bars = 2;
    r.start(room, 3 * kBars, c);
    float l[kBlock], rr[kBlock];
    const auto block = [&](int b) {
        BarNow now;
        now.playing = true;
        if (b % 4 == 0) now.at = 0, now.bar = b / 4;
        for (int i = 0; i < kBlock; ++i) l[i] = rr[i] = b / 4 % 2 ? 0.25f : 0.5f;   // the two bars differ
        r.block(line, l, rr, kBlock, now);
    };
    int b = 4;
    while (r.state() != audio::Recorder::Done) block(b++);
    while (b % 8 != 4) block(b++);
    r.fromTheTop(room);
    bool right = true;
    for (int k = 0; k < 16; ++k, ++b) {
        block(b);
        right = right && fabsf(l[kBlock - 1] - (b / 4 % 2 ? 0.25f : 0.5f)) < 0.1f;
    }
    ok(right, "kept at the very end of a round, it goes on from the next bar");
}

// A take of what was played already: it comes in at the next bar line, in the bar the song is in, and its window moves
// under it. The recorder alone
void keptLast() {
    static audio::LineIn line;
    constexpr int kBlocks = 64, kBar = kBlocks * kBlock, kTook = 5;   // bars 3 to 7 of the song
    static int16_t room[1000 + kTook * kBar];
    const auto level = [](int songBar) { return 0.1f + 0.1f * (float)songBar; };
    for (const bool turned : {false, true}) {
        audio::Recorder r;
        audio::Kept k;
        k.at = room + 1000;
        k.bars = kTook;
        k.firstBar = 3;
        for (int i = 0; i <= kTook; ++i) k.line[i] = (uint32_t)(i * kBar);
        for (int i = 0; i < kTook * kBar; ++i) k.at[i] = (int16_t)(level(3 + i / kBar) * 32767.0f);
        audio::Recorder::Config c;
        c.source = audio::Recorder::Output;
        r.begin(kTook * kBar, c, k);
        ok(r.state() == audio::Recorder::Done && r.bars() == kTook && r.playing() < 0, "it is a finished take");
        int b = 8 * kBlocks + 20;
        // the take is `n` bars from bar `first` of the song: does what is heard fit? Once `cut` is over
        const auto heard = [&](int blocks, int first, int n, bool song) {
            bool right = true;
            for (int i = 0; i < blocks; ++i, ++b) {
                BarNow now;
                now.playing = true;
                if (b % kBlocks == 0) now.at = 0, now.bar = b / kBlocks;
                float l[kBlock], rr[kBlock];
                for (int j = 0; j < kBlock; ++j) l[j] = rr[j] = 0.05f;
                r.block(line, l, rr, kBlock, now);
                const int bar = first + (((b / kBlocks - first) % n) + n) % n;
                const float want = song ? 0.05f : level(bar);
                if (b % kBlocks >= 24 && i >= 24) right = right && fabsf(l[31] - want) < 0.01f;
            }
            return right;
        };
        ok(heard(kBlocks - 20, 3, 5, true), "the song plays on until the bar line");
        ok(heard(11 * kBlocks + 30, 3, 5, false), "then the take, each bar where the song has it");
        r.window(3, 2);
        ok(r.bars() == 2 && r.windowFrom() == 3 && r.frames() == 2 * kBar && heard(5 * kBlocks, 6, 2, false),
           "BARS on 2: its last two, still in time");
        r.window(2, 2);
        ok(heard(5 * kBlocks + 7, 5, 2, false), "a bar earlier");
        r.window(4, 1);
        ok(heard(5 * kBlocks + 7, 7, 1, false), "one bar");
        r.window(0, 5);
        ok(heard(11 * kBlocks + 7, 3, 5, false), "and all of them again: nothing was lost");
        r.window(1, 4);
        ok(heard(9 * kBlocks + 7, 4, 4, false), "four");
        if (turned) r.window(0, 3);
        const int first = turned ? 3 : 4, n = turned ? 3 : 4;
        r.fromTheTop(room);
        bool whole = r.frames() == (uint32_t)(n * kBar) && r.data() == room;
        for (int i = 0; i < n; ++i) {
            const int at = first + ((i - first) % n + n) % n;
            whole = whole && fabsf((float)room[i * kBar + kBar / 2] / 32767.0f - level(at)) < 0.01f;
        }
        ok(whole, "kept, it lies at the beginning of its room, the loop's first bar first");
        ok(heard(9 * kBlocks, first, n, false), "and goes on as it was");
    }
    // moved and kept before it ever came in
    audio::Recorder r;
    audio::Kept k;
    k.at = room;
    k.bars = kTook;
    k.firstBar = 3;
    for (int i = 0; i <= kTook; ++i) k.line[i] = (uint32_t)(i * kBar);
    for (int i = 0; i < kTook * kBar; ++i) k.at[i] = (int16_t)(level(3 + i / kBar) * 32767.0f);
    r.begin(kTook * kBar, audio::Recorder::Config(), k);
    r.window(1, 4);
    ok(r.playing() < 0, "it waits for the bar line in any window");
    r.fromTheTop(room);
    float l[kBlock], rr[kBlock];
    bool right = true;
    for (int b = 8 * kBlocks + 5; b < 13 * kBlocks; ++b) {
        BarNow now;
        now.playing = true;
        if (b % kBlocks == 0) now.at = 0, now.bar = b / kBlocks;
        for (int j = 0; j < kBlock; ++j) l[j] = rr[j] = 0.0f;
        r.block(line, l, rr, kBlock, now);
        const float want = b < 9 * kBlocks ? 0.0f : level(4 + b / kBlocks % 4);
        if (b % kBlocks >= 24) right = right && fabsf(l[31] - want) < 0.01f;
    }
    ok(right, "kept while it waits: it still comes in on the line, in its bar");
    // one sound, in no bars
    k.bars = 0;
    k.at = room + 700;
    k.line[1] = 5000;
    room[700] = 1234;
    r.begin(kTook * kBar, audio::Recorder::Config(), k);
    ok(r.state() == audio::Recorder::Done && !r.bars() && r.frames() == 5000, "one sound is a take without bars");
    r.fromTheTop(room);
    ok(r.data() == room && room[0] == 1234, "and is moved down too");
}

// A lane louder than full scale before its LEVEL: its take isn't cut off, goes round as loud, and is kept as loud as
// fits
void loudLane(float loudest) {
    static audio::LineIn line;
    audio::Recorder r;
    constexpr int kBars = 40 * kBlock;
    static int16_t room[3 * kBars];
    audio::Recorder::Config c;
    c.source = audio::Recorder::Lane;
    c.lane = 0;
    c.bars = 1;
    r.setSource(c.source);
    r.start(room, 3 * kBars, c);
    int b = 0;
    float worst = 0.0f;
    const auto x = [&](int i) { return loudest * sinf(6.2831853f * (float)(i % 64) / 64.0f); };
    const auto run = [&](int blocks) {
        worst = 0.0f;
        for (const int from = b; b < from + blocks; ++b) {
            BarNow now;
            now.playing = true;
            if (b % 40 == 0) now.at = 0, now.bar = b / 40;
            float l[kBlock] = {}, rr[kBlock] = {}, lane[kBlock];
            r.inMix(l, rr, kBlock, now, 0.1f, 0.5f);
            for (int i = 0; i < kBlock; ++i) {
                lane[i] = x(b * kBlock + i);
                if (r.playing() >= 0 && b % 40 >= 15) worst = fmaxf(worst, fabsf(l[i] - 0.1f * lane[i]));
            }
            r.block(line, l, rr, kBlock, now, lane);
        }
    };
    run(81);
    const std::string how = std::to_string(20.0f * log10f(loudest)) + " dB: ";
    ok(r.state() == audio::Recorder::Done && r.whole() == audio::Strip::kLaneWhole, how + "a take of a lane");
    ok(r.clipped() == (loudest > audio::Strip::kLaneWhole), how + "it says whether it clipped");
    ok(fabsf(r.peak() - loudest / audio::Strip::kLaneWhole) < 0.01f, how + "the meter shows what a take holds");
    if (r.clipped()) return;
    run(80);
    ok(worst < 2e-4f, how + "it goes round as it was: " + std::to_string(worst));
    r.fromTheTop(room);
    run(80);
    ok(worst < 2e-4f, how + "and so after it was turned: " + std::to_string(worst));
    float off = 0.0f;
    for (uint32_t i = 0; i < r.frames(); ++i)
        off = fmaxf(off, fabsf((float)room[i] / 32767.0f * r.whole() - x((int)i)));
    ok(off < 3e-4f && fabsf(r.whole() - fmaxf(loudest, 1.0f)) < 1e-3f, how + "it is kept as loud as fits, and says so");
}

// Whatever shows what Folly hears shows a lane as it shows the same sound from the line input
void seenAsLineIn() {
    for (const float loudest : {0.006f, 0.1f, 0.5f}) {
        gfx::Bench bench[2];
        gfx::Shelf shelf[2];
        std::vector<int16_t> own[2], ring[2];
        audio::Strip strip[2];
        audio::Marks marks[2];
        for (int k = 0; k < 2; ++k) {
            own[k].resize(audio::Strip::kOwn), ring[k].resize(10 * kRate);
            strip[k].init(own[k].data(), kRate);
            strip[k].lend(ring[k].data(), (uint32_t)ring[k].size());
            strip[k].ofLane(k);
            marks[k].init(kRate);
        }
        int off = 0, tuned = 0, most = 0;
        const int bar = 2 * kRate / kBlock;
        for (int b = 0; b < 4 * bar; ++b) {
            BarNow now;
            now.playing = true;
            if (b % bar == 0) now.at = 0, now.bar = b / bar;
            float x[kBlock];
            for (int i = 0; i < kBlock; ++i) {
                const float at = (float)(b % (bar / 2) * kBlock + i) / kRate;
                x[i] = loudest * expf(-2.0f * at) * sinf(6.2831853f * 220.0f * at);
            }
            for (int k = 0; k < 2; ++k) {
                strip[k].block(x, kBlock, now, 0);
                marks[k].block(strip[k], x, kBlock);
                if (b % 45) continue;
                bench[k].hear(&strip[k]);
                bench[k].look(&strip[k], (uint32_t)((uint64_t)b * kBlock * 1000 / kRate), 125.0f, true,
                              16.0f * (float)(b % bar) / (float)bar);
                shelf[k].hear(&strip[k], true);
                shelf[k].read(&strip[k]);
            }
            tuned += b % 45 == 0 && bench[0].tuner().steady() && bench[1].tuner().steady();
            if (b % 45 == 0) off += bench[0].tuner().steady() != bench[1].tuner().steady();
        }
        int apart = 0;
        for (int c = 0; c < gfx::Icing::kCols; ++c) {
            apart = std::max(apart, abs(bench[0].icing(1).h[c] - bench[1].icing(1).h[c]));
            apart = std::max(apart, abs(shelf[0][0].h[c] - shelf[1][0].h[c]));
            most = std::max(most, (int)shelf[1][0].h[c]);
        }
        ok(apart <= 2 && most > 0, "the icing is as high: " + std::to_string(apart) + " of " + std::to_string(most));
        const auto newest = [&](int k) { return strip[k].marks() ? strip[k].mark(0).at : 0; };
        ok(strip[0].marks() == strip[1].marks() && newest(0) == newest(1) && (strip[0].marks() >= 7 || loudest < 0.1f),
           "the same marks: " + std::to_string(strip[0].marks()) + ", " + std::to_string(strip[1].marks()));
        ok(off <= 6 && tuned > 20,
           "and the tuner hears the note: " + std::to_string(tuned) + ", " + std::to_string(off));
    }
}

// The dot on REC: a take of what LINE IN played before the press
void theDot() {
    Player p(120);
    constexpr uint32_t kBar = 2 * kRate;
    p.plays = false;
    p.openRec(false);
    p.key(Key::Add);
    ok(p.sv.recorder.state() == audio::Recorder::Idle && p.said() == "NOTHING TO KEEP YET",
       "nothing was played: " + p.said());
    p.key(Key::Left);
    p.plays = true;
    p.key(Key::Play);
    p.run(2.0 * 6.4);
    p.key(Key::Add);
    const audio::Recorder& r = p.sv.recorder;
    ok(r.state() == audio::Recorder::Done && r.kept().bars == 6 && r.bars() == 2 && r.windowFrom() == 4,
       "six whole bars are there, and BARS says the last two count: " + p.said());
    ok(r.playing() < 0, "it waits for the bar line");
    p.run(2.0);
    ok(r.playing() >= 0, "and comes in there");
    const auto first = [&] {   // the sample played at the take's beginning
        for (uint32_t at = 0; at < p.samples; ++at) {
            bool same = true;
            for (uint32_t i = 0; same && i < 400; i += 7)
                same = abs(r.data()[i] - (int)(Player::played(at + i) * 32767.0f)) <= 1;
            if (same) return (int)at;
        }
        return -1;
    };
    const int two = first();
    p.key(Key::Left);
    ok(r.windowFrom() == 3 && first() == two - (int)kBar, "left: a bar earlier");
    for (int i = 0; i < 5; ++i) p.key(Key::Left);
    ok(r.windowFrom() == 0 && r.bars() == 2, "no further than the first");
    for (int i = 0; i < 9; ++i) p.key(Key::Right);
    ok(r.windowFrom() == 4 && first() == two, "nor than the last");
    p.key(Key::Left);
    p.ui->turn(7, 1);
    p.run(0.05);
    ok(r.bars() == 4 && r.windowFrom() == 1, "BARS on 4: those that end where the two did");
    p.ui->turn(7, 1);
    p.run(0.05);
    ok(r.bars() == 6 && r.windowFrom() == 0, "on 8: as many as there are");
    int8_t to[3];
    bool taken;
    p.ui->turn(2, 1);
    ok(!p.ui->recSettings().three && !p.ui->recLands(to, taken) && p.said() == "NO ROOM: FEWER BARS",
       "more than a lane has steps for, so not on three lanes: " + p.said());
    p.ui->turn(7, -3);
    p.run(0.05);
    ok(r.bars() == 1, "and one");
    p.ui->turn(7, 1);
    p.run(0.05);
    ok(r.bars() == 2, "two again");

    p.key(Key::Add);
    ok(r.state() == audio::Recorder::Done && p.said().find("AGAIN DROPS TAKE") != std::string::npos,
       "over a take the dot asks first: " + p.said());
    p.run(1.0);
    p.key(Key::Add);
    ok(r.state() == audio::Recorder::Done && r.kept().bars > 6 && first() > two, "and then takes the newest");
    const Sound was = p.pj->sounds[kLane];
    p.key(Key::SongK);
    ok(r.state() == audio::Recorder::Idle && p.said() == "TAKE DROPPED" &&
           !memcmp(&was, &p.pj->sounds[kLane], sizeof was),
       "UNDO drops it: " + p.said());

    p.key(Key::Add);
    p.run(3.0);
    const uint32_t frames = r.frames();
    p.key(Key::Ok);
    const Sound& now = p.pj->sounds[kLane];
    ok(p.sv.kept.size() == frames && frames == 2 * kBar && now.engine == core::unit::Sampler &&
           audio::sounds::pagesOf(now)[lanePageIndex(PG_SLC)][SLC_MODE] == SLICE_SYNC,
       "three bars keep the two that count, on the lane, on SYNC: " + p.said());
    p.key(Key::SongK);
    ok(!memcmp(&p.pj->sounds[kLane], &was, sizeof was), "one UNDO brings the old lane back");

    p.key(Key::Rec);
    ok(p.until(REC_DONE, 9.0), "a take of the large ring");
    p.key(Key::Left);
    ok(r.bars() == 2 && !r.kept().bars, "has no other bars to go to");
    p.key(Key::SongK);
    ok(r.state() == audio::Recorder::Done, "and UNDO leaves it alone");
    p.key(Key::Clear);
    p.key(Key::Clear);

    p.key(Key::Stop);
    p.plays = false;
    p.run(3.0);
    p.plays = true;
    p.run(1.0);
    p.plays = false;
    p.run(9.0);
    p.key(Key::Add);
    ok(r.state() == audio::Recorder::Done && !r.bars() && r.frames() > (uint32_t)kRate &&
           r.frames() < (uint32_t)kRate * 8 / 5,
       "stopped: the last thing played, " + std::to_string(r.frames()));
}

void mapsFull() {
    Player p;
    for (; p.lib->count < kSliceMaps; ++p.lib->count) p.lib->items[p.lib->count] = p.lib->items[0];
    int next = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        if (l != kLane)
            makeSound(p.pj->sounds[l], core::unit::Sampler, engines::paramsOf),
                p.pj->sounds[l].params[0] = (int16_t)next++;
    for (int i = 0; next < kSliceMaps; ++i, ++next)
        setStepOn(stepAt(p.pj->grounds[0], 0, i), true), setLock(p.pj->grounds[0], stepPos(0, i), 0, (int16_t)next);
    for (int i = 0; i < kSliceMaps; ++i) {
        SliceMap& m = p.pj->slices[i];
        memset(&m, 0, sizeof m);
        m.sample = (int16_t)i, m.count = 1, m.frames = p.lib->items[i].length;
    }
    p.inst->watch();
    p.key(Key::Play);
    p.openRec(false);
    p.key(Key::Rec);
    ok(p.until(REC_DONE, 9.0), "taken with every map in use");
    const LaneHead head = p.pj->grounds[1].lanes[kLane];
    p.key(Key::Ok);
    ok(audio::sounds::pagesOf(p.pj->sounds[kLane])[lanePageIndex(PG_SLC)][SLC_MODE] == SLICE_OFF &&
           !memcmp(&head, &p.pj->grounds[1].lanes[kLane], sizeof head),
       "a plain sample, on the lane's own steps: " + p.said());
}
// A lane as a Ground has it: its head, its steps and its locks
std::string laneBytes(const Project& pj, int lane) {
    std::string b((const char*)&pj.sounds[lane], sizeof(Sound));
    for (const Ground& g : pj.grounds) {
        b.append((const char*)&g.lanes[lane], sizeof(LaneHead));
        b.append((const char*)&g.steps[lane * kMaxSteps], kMaxSteps * sizeof(StepCore));
        for (int i = 0; i < g.nLocks; ++i)
            if (g.locks[i].pos / kMaxSteps == lane) b.append((const char*)&g.locks[i], sizeof(StepLock));
    }
    return b;
}

// A thump, a tock and a hat in turn, `beat` samples apart
std::function<float()> threeSounds(uint32_t beat) {
    return [beat, at = 0u, seed = 1u]() mutable {
        const uint32_t i = at++;
        const float x = (float)(i % beat) / kRate;
        seed = seed * 1664525u + 1013904223u;
        return i / beat % 3 == 0 ? 0.6f * expf(-14 * x) * sinf(6.2832f * 60 * x)
            : i / beat % 3 == 1  ? 0.6f * expf(-22 * x) * sinf(6.2832f * 900 * x)
                                 : 0.35f * expf(-45 * x) * (float)(int32_t)seed / 2147483648.0f;
    };
}

// Takes of one to eight bars, MAKES on 3 LANES: the page names the lanes that change, and no other does
void onThreeLanes() {
    Player p(200);
    p.plugged = threeSounds(kRate * 60 / 200);
    p.openRec(false);
    p.ui->turn(2, 1);
    p.ui->turn(7, 4);
    ok(p.ui->recSettings().three && kRecBars[p.ui->recSettings().bars] == 8, "3 LANES, and BARS on 8");
    p.key(Key::Play);
    std::unique_ptr<Project> was{new Project};
    for (int bars = 1; bars <= 8; ++bars)
        for (const int lane : {0, 8, 9}) {
            const auto bar = [&] { return p.tp->gstep / cap::kStepsPerBar; };
            while (bar() < bars || (lane == 0 && bar() == bars && p.tp->gstep % cap::kStepsPerBar < 2)) p.block();
            const std::string name = std::to_string(bars) + " bars, lane " + std::to_string(lane + 1) + ": ";
            p.ui->layerDown(lane);
            p.ui->layerUp(lane);
            p.key(Key::Add);
            ok(p.ui->recording().bars == bars, name + "taken, " + std::to_string(p.ui->recording().bars));
            memcpy((void*)was.get(), p.pj.get(), sizeof *was);
            int8_t to[3];
            bool taken;
            uint32_t named = 1u << lane, changed = 0;
            const bool three = p.ui->recLands(to, taken);
            if (three) named = 1u << to[0] | 1u << to[1] | 1u << to[2];
            ok(three == (bars <= 4), name + "the page says three lanes, or one");
            p.sv.spreadRoom->spread.lanes = -1;
            p.key(Key::Ok);
            ok((p.sv.spreadRoom->spread.lanes != -1) == three, name + "it is listened to only for three lanes");
            for (int l = 0; l < cap::kLanes; ++l) changed |= (uint32_t)(laneBytes(*was, l) != laneBytes(*p.pj, l)) << l;
            ok(changed == named,
               name + "lanes " + std::to_string(changed) + " changed, the page named " + std::to_string(named) + ": " +
                   p.said());
            p.key(Key::SongK);
            bool back = true;
            for (int l = 0; l < cap::kLanes; ++l) back = back && laneBytes(*was, l) == laneBytes(*p.pj, l);
            ok(back, name + "one UNDO gives the song back");
        }
    // no take on the table: BARS says it, not the take before
    int8_t to[3];
    bool taken;
    const auto three = [&] { return p.ui->recLands(to, taken); };
    ok(kRecBars[p.ui->recSettings().bars] == 8 && !three(), "8 bars kept, BARS on 8: one lane");
    p.ui->turn(7, -2);
    ok(kRecBars[p.ui->recSettings().bars] == 2 && three(), "8 bars kept, BARS to 2: three lanes");
    while (p.tp->gstep / cap::kStepsPerBar < 11) p.block();
    p.key(Key::Add);
    p.key(Key::Ok);
    ok(p.ui->recording().state == REC_IDLE && three(), "2 bars kept, BARS on 2: three lanes");
    p.ui->turn(7, 2);
    ok(kRecBars[p.ui->recSettings().bars] == 8 && !three(), "2 bars kept, BARS to 8: one lane");
    // a take not in bars goes to one lane, and BARS has no say in it
    const auto makes = [&] {
        Cell c[8];
        p.ui->settle();
        p.ui->cells(c);
        return c[2];
    };
    ok(!makes().idle && makes().dis, "8 bars to take: MAKES says why not");
    p.ui->turn(7, -4);
    p.run(0.05);
    ok(!kRecBars[p.ui->recSettings().bars] && !three() && makes().idle, "FREE: one lane");
    p.key(Key::Rec);
    p.run(0.5);
    p.key(Key::Rec);
    ok(p.ui->recording().state == REC_DONE && !p.ui->recording().bars, "a FREE take");
    for (const int up : {2, 2}) {
        p.ui->turn(7, up);
        p.run(0.05);
        ok(kRecBars[p.ui->recSettings().bars] > 1 && !three() && makes().idle && !makes().dis,
           "a FREE take, BARS on " + std::to_string(kRecBars[p.ui->recSettings().bars]) + ": one lane, and no reason");
    }
}

// The lane had a phrase of two bars, turned: nothing of it is left that its own pattern has no steps for
void overATurnedPhrase() {
    Player p;
    for (Ground& g : p.pj->grounds) {
        LaneHead& h = g.lanes[kLane];
        h.under = SRC_PHRASE, h.phrase = 1, h.len = 32, h.lenAway = 16, h.euR = 30;
    }
    std::unique_ptr<Project> as{new Project};
    const auto valid = [&] {
        memcpy((void*)as.get(), p.pj.get(), sizeof *as);
        sanitize(*as);
        return laneBytes(*as, kLane) == laneBytes(*p.pj, kLane);
    };
    ok(valid(), "(a song may have such a lane)");
    p.key(Key::Play);
    p.openRec(false);
    p.key(Key::Rec);
    ok(p.until(REC_DONE, 12.0), "a take");
    p.key(Key::Ok);
    ok(p.pj->grounds[0].lanes[kLane].under == SRC_STEPS && valid(), "the lane is as a card would give it back");
}

// Another song lands while a take of a lane runs, and hears LINE IN
void songWithoutLane() {
    Player p;
    p.pj->hears = 3;
    p.key(Key::Play);
    p.openRec(false);
    const auto hears = [&] {
        Cell c[8];
        p.ui->settle();
        p.ui->cells(c);
        return std::string(c[0].value.c_str());
    };
    ok(p.ui->recHeardLane() == 3 && hears() == "LANE 3", "HEARS: " + hears());
    p.key(Key::Rec);
    ok(p.until(REC_TAKING, 6.0), "the take runs");
    p.pj->hears = 0;
    p.run(0.05);
    ok(p.ui->recSettings().source == REC_LANE && !p.ui->recHeardLane() && hears() == "LINE IN",
       "no lane is named: " + hears());
}

// Another song lands anywhere inside KEEP on 3 LANES: nothing of the take is in it, and one UNDO brings the old one
// back whole, however many of its lanes had the take by then
void landsInside() {
    int inside = 0, part = 0;
    for (int at = -10; at < 100; at += 5) {
        const bool own = at >= 0;   // under 0: a song of the firmware's, which KEEP names, at the first two holds
        Player p(200);
        p.plugged = threeSounds(kRate * 60 / 200);
        std::unique_ptr<Project> next{new Project}, other{new Project}, was{new Project};
        makeFactoryProject(1, *next);
        strcpy(next->name, "NEXT");
        ok(p.sv.saveSlot(3, *next), "a song to come");
        p.tp->song.other = other.get();
        p.tp->wires.set(Wire::SongChange, 1);
        if (own) strcpy(p.pj->name, "OURS");
        p.openRec(false);
        p.ui->turn(2, 1);
        p.key(Key::Play);
        while (p.tp->gstep < 33) p.block();
        midi::Event e{};
        e.type = midi::Type::ProgramChange;
        e.data1 = 3;
        p.ui->midiIn(e);
        for (int i = 0; i < 2000 && !p.tp->song.waits(); ++i) p.block();
        p.key(Key::Add);
        ok(p.ui->recording().state == REC_DONE && p.tp->song.waits(), "a take while a song waits");
        memcpy((void*)was.get(), p.pj.get(), sizeof *was);
        static int left;
        static Player* on;
        left = own ? at : (at + 10) / 5, on = &p;
        const int before = p.tp->song.landed;
        p.sv.onHold = [](bool h) {
            if (h || left-- != 0) return;
            for (const int l = on->tp->song.landed; on->tp->song.landed == l;) on->sound();
        };
        p.ui->keyDown(Key::Ok);
        p.ui->keyUp(Key::Ok);
        p.sv.onHold = nullptr;
        if (p.tp->song.landed == before) break;
        ++inside;
        p.run(0.05);
        const std::string name = "a song lands after hold " + std::to_string(at) + " of KEEP: ";
        const auto same = [](const Project& a, const Project& b) {
            for (int l = 0; l < cap::kLanes; ++l)
                if (laneBytes(a, l) != laneBytes(b, l)) return false;
            return true;
        };
        part += !same(*other, *was);
        ok(!strcmp(p.pj->name, "NEXT") && same(*p.pj, *next), name + "nothing of the take is in it");
        if (!own) continue;
        p.key(Key::SongK);
        for (int i = 0; i < 20000 && !strcmp(p.pj->name, "NEXT"); ++i) p.block();
        p.run(0.05);
        ok(!strcmp(p.pj->name, was->name) && same(*p.pj, *was), name + "one UNDO brings the old song back whole");
    }
    ok(inside > 5 && part > 2,
       "(landed inside: " + std::to_string(inside) + ", with part of the take in: " + std::to_string(part) + ")");
}
}   // namespace

// As loud while a take goes round, and with it kept, as what it is of. `hears`: LINE IN 0, or a lane. `then`: HEARS is
// turned there while the take goes round.
void asLoud(int level, int trim, int main, int hears, int then, bool three = false, bool samples = false,
            bool loudMix = false, bool loudLane = false) {
    Player p;
    uint32_t at = 0;
    if (three)
        p.plugged = [&] {   // a low, a middle and a high sound, a beat each
            const int kind = (int)(at / (kRate * 60 / 100) % 3);
            const float x = (float)(at++ % (kRate * 60 / 100)) / kRate, hz = kind == 0 ? 60 : kind == 1 ? 900 : 7000;
            return 0.5f * expf(-20 * x) * sinf(6.2832f * hz * x);
        };
    defaultFx(p.pj->fx);
    if (loudMix) p.pj->fx.punch[kPunchLow] += 50;   // what the song does to its whole mix
    p.pj->master = (uint8_t)main;
    p.pj->hears = (uint8_t)hears;
    for (int l = 0; l < cap::kLanes; ++l) p.pj->sounds[l].mute = l != hears - 1;
    Sound& s = p.pj->sounds[0];
    if (samples) {   // a lane that plays samples has a MASTER of its own
        p.ui->startOf(s, core::unit::Sampler);
        p.ui->setLaneSample(0, 0);
        audio::sounds::pagesOf(s)[PG_GLOB][0] = 60;
        for (Ground& g : p.pj->grounds) setStepOn(stepAt(g, 0, 0), true);
    }
    s.colour[engines::colour::LEVEL] = (int16_t)level;
    s.trim = (int16_t)trim;
    s.colour[engines::colour::REVERB] = s.colour[engines::colour::DELAY] = 0;   // a take has no sends
    for (Ground& g : p.pj->grounds)   // soft: the loudest hits would clip in the take
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 0, i).vel = loudLane ? 127 : 60;
    if (loudLane) s.params[14] = s.params[20] = 127, s.colour[engines::colour::RESO] = 110;   // 8 dB over full scale
    p.inst->watch();
    p.ui->keyDown(Key::Play);
    p.ui->keyUp(Key::Play);
    p.run(1.0);
    float top = 0.0f;   // of the lane, before its LEVEL
    const auto now = [&] {
        while (p.tp->gstep % 32 != 31) p.block();
        while (p.tp->gstep % 32) p.block();
        const size_t from = p.out.size();
        for (int n = (int)(4.8 * kRate / kBlock); n > 0; --n) {
            p.block();
            if (const float* const x = p.inst->heardLane())
                for (int i = 0; i < kBlock; ++i) top = fmaxf(top, fabsf(x[i]));
        }
        return loud(&p.out[from], p.out.size() - from);
    };
    p.openRec(false);
    if (three) p.ui->turn(2, 1);
    const double before = now();
    if (loudLane) printf("the lane is at %.1f dB\n", 20 * log10f(top));
    p.key(Key::Rec);
    ok(p.until(REC_DONE, 12.0) && !p.sv.recorder.clipped(), "a take, and nothing clips in it");
    p.run(0.1);
    p.ui->turn(0, then - hears);
    ok(p.pj->hears == then, "HEARS is on " + std::to_string(p.pj->hears));
    p.run(5.0);
    const double round = now(), what = hears ? before : round;
    p.key(Key::Ok);
    p.run(5.0);
    const double kept = now();
    printf("HEARS %d, then %d%s, LEVEL %.1f, TRIM %.1f, MAIN %d%s: %.1f dB; going round %.2f from it, kept %.2f\n",
           hears, then,
           samples       ? ", samples"
               : loudMix ? ", loud mix"
                         : "",
           level / 10.0, trim / 10.0, main, three ? ", 3 LANES" : "", what, round - what, kept - what);
    ok(what > -50.0 && fabs(round - what) < 1.0, "it goes round as loud as it was");
    ok(fabs(kept - what) < 1.0, "and is as loud when it is kept");
    ok(p.inst->hears() == then - 1 && p.sv.recorder.lane() < 0, "and then Folly hears what HEARS says");
}

// Somebody sings through VOICE TUNE on a LIVE lane: the take is the bare voice, on a lane with the same VOICE TUNE
void sungThroughVoiceTune(bool bars, bool onLive, bool ofLane, bool full = false) {
    enum { kLive = 4, kOther = 2, kSpeed = fx::lane::kOwn + 1 };
    Player p(120);
    defaultFx(p.pj->fx);
    p.pj->hears = ofLane ? 1 : 0;
    p.ui->startOf(p.pj->sounds[kLive], core::unit::Live);
    fx::lane::Record tune = {core::unit::LaneVoiceTune, {1000, 0, 1, 640, -20, 2, 500, 600}};
    p.pj->sounds[kLive].slots.rec[1] = tune;
    p.pj->sounds[kLive].mute = false;
    for (int l = kLive + 1; full && laneEffects(*p.pj) < cap::kLaneFxRunning; ++l)
        for (int k = 0; k < cap::kLaneFx && laneEffects(*p.pj) < cap::kLaneFxRunning; ++k)
            p.pj->sounds[l].slots.rec[k] = tune;
    p.inst->watch();
    p.key(Key::Play);
    p.ui->layerDown(onLive ? kLive : kOther);
    p.ui->layerUp(onLive ? kLive : kOther);
    p.openRec(false);
    if (!bars) p.ui->turn(7, -9);
    p.run(0.05);
    p.key(Key::Rec);
    if (!bars) p.run(2.0), p.key(Key::Rec);
    ok(p.until(REC_DONE, 12.0), "a take");
    p.key(Key::Ok);
    const int to = onLive ? kLive : kOther;
    const Sound& s = p.pj->sounds[to];
    int has = 0, same = 0;
    for (const fx::lane::Record& r : s.slots.rec)
        if (r.effect == tune.effect) ++has, same += !memcmp(&r, &tune, sizeof r);
    if (full) {
        ok(!has && laneEffects(*p.pj) == cap::kLaneFxRunning, "no more effects than a song may have");
        bool said = false;
        for (int i = 0; i < 100 && !said; ++i) {
            p.run(0.1);
            const char* t = p.ui->toast();
            said = t && strstr(t, "NO SLOT: VOICE TUNE");
        }
        ok(said, "and the screen says why the take is not tuned");
        return;
    }
    ok(s.engine == core::unit::Sampler && has == !ofLane && same == has,
       std::string(bars ? "in bars" : "FREE") + (onLive ? ", on the LIVE lane" : ", on another lane") +
           (ofLane ? ": a take of a lane is as that lane was" : ": it has the VOICE TUNE that was heard"));
    if (!onLive) ok(p.pj->sounds[kLive].engine == core::unit::Live, "and the LIVE lane is as it was");
}

// What is heard while the take goes round is what is kept, whatever became of its lane or of HEARS before that
void whatIsHeard(int what) {
    enum { HearsAfterLast, HearsInsideLast, LaneEmptied, SongLands };
    static const char* const kWhat[] = {"KEEP LAST, then HEARS turned", "HEARS turned inside the bars of KEEP LAST",
                                        "the lane emptied", "another song"};
    Player p;
    defaultFx(p.pj->fx);
    p.pj->master = 60;
    p.pj->hears = 1;
    for (int l = 0; l < cap::kLanes; ++l) p.pj->sounds[l].mute = l != 0;
    Sound& s = p.pj->sounds[0];
    s.colour[engines::colour::LEVEL] = -120;
    s.colour[engines::colour::REVERB] = s.colour[engines::colour::DELAY] = 0;
    for (Ground& g : p.pj->grounds)
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 0, i).vel = 60;
    p.inst->watch();
    p.ui->keyDown(Key::Play);
    p.ui->keyUp(Key::Play);
    p.run(1.0);
    const auto now = [&] {
        while (p.tp->gstep % 32 != 31) p.block();
        while (p.tp->gstep % 32) p.block();
        const size_t from = p.out.size();
        p.run(4.8);
        return loud(&p.out[from], p.out.size() - from);
    };
    p.openRec(false);
    const double lane = now();
    now();
    if (what == HearsInsideLast) p.ui->turn(0, -1), p.run(0.4);
    if (what <= HearsInsideLast) p.key(Key::Add);
    else p.key(Key::Rec);
    ok(p.until(REC_DONE, 12.0), "a take");
    p.run(0.1);
    ok(p.sv.recorder.lane() == 0, "it knows what it is of");
    if (what == HearsAfterLast) p.ui->turn(0, 6), ok(p.pj->hears == 7, "HEARS is on 7");
    if (what == LaneEmptied) {
        const AudioHold hold(p.sv);
        p.ui->startOf(s, core::unit::Sampler);
        for (Ground& g : p.pj->grounds) p.ui->emptyLane(g, 0);
    }
    if (what == SongLands) {
        std::unique_ptr<Project> other{new Project};
        makeFactoryProject(1, *other);
        other->bpm = 100;
        other->master = 100;
        for (Ground& g : other->grounds) g.bpm = kFollowBpm, g.swing = kFollowSwing;
        for (Sound& o : other->sounds) o.mute = true;
        defaultFx(other->fx);
        memcpy((void*)p.pj.get(), other.get(), sizeof *other);
    }
    p.inst->watch();
    p.run(5.0);
    const double round = now();
    p.key(Key::Ok);
    p.run(5.0);
    const double kept = now();
    printf("%s: the lane %.1f dB, going round %.1f, kept %.1f\n", kWhat[what], lane, round, kept);
    if (what <= HearsInsideLast) ok(fabs(round - lane) < 1.0, "KEEP LAST of a lane goes round as loud as the lane");
    ok(round > -60.0 && fabs(kept - round) < 1.0, "it is kept as loud as it went round");
}

// HEARS turned at a bar line inside what KEEP LAST takes: each bar comes back as loud as it was heard
void twoSources(bool lineFirst, int level, int main) {
    Player p;
    p.plays = true;   // LINE IN has a sound
    defaultFx(p.pj->fx);
    p.pj->master = (uint8_t)main;
    p.pj->hears = lineFirst ? 0 : 1;
    for (int l = 0; l < cap::kLanes; ++l) p.pj->sounds[l].mute = l != 0;
    Sound& s = p.pj->sounds[0];
    s.colour[engines::colour::LEVEL] = (int16_t)level;
    s.colour[engines::colour::REVERB] = s.colour[engines::colour::DELAY] = 0;
    for (Ground& g : p.pj->grounds)
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 0, i).vel = 60;
    p.inst->watch();
    p.openRec(false);
    p.ui->keyDown(Key::Play);
    p.ui->keyUp(Key::Play);
    p.run(1.0);
    const auto toLine = [&](int bars) {
        while (p.tp->gstep % (bars * 16) != bars * 16 - 1) p.block();
        while (p.tp->gstep % (bars * 16)) p.block();
    };
    const auto bar = [&] {
        const size_t from = p.out.size();
        p.run(2.3);
        return loud(&p.out[from] + 2000, p.out.size() - from - 4000);
    };
    toLine(2);
    const double lane = bar(), line = 10.0 * log10((0.2 * 0.2 + 0.1 * 0.1) / 2.0);
    toLine(2);
    toLine(1);
    p.ui->turn(0, lineFirst ? 1 : -1);
    toLine(2);
    p.run(0.1);
    p.key(Key::Add);
    ok(p.ui->recording().bars == 2 && p.sv.recorder.gain() > 0.0f, "two bars, of two sources");
    ok(p.sv.recorder.lane() == (lineFirst ? 0 : -1), "it is of the last one");
    for (Ground& g : p.pj->grounds)   // that lane would sound under its own take
        for (int i = 0; i < cap::kMaxSteps; ++i) stepAt(g, 0, i).vel = 0;
    p.inst->watch();
    const double want[2] = {lineFirst ? line : lane, lineFirst ? lane : line};
    for (const bool kept : {false, true}) {
        if (kept) p.key(Key::Ok);
        p.run(5.0);
        toLine(2);
        const double first = bar();
        toLine(1);
        const double second = bar();
        printf("%s, LEVEL %.1f, MAIN %d, %s: %.1f for %.1f, then %.1f for %.1f\n",
               lineFirst ? "LINE IN then a lane" : "a lane then LINE IN", level / 10.0, main,
               kept ? "kept" : "going round", first, want[0], second, want[1]);
        ok(fabs(first - want[0]) < 1.0 && fabs(second - want[1]) < 1.0, "each bar is as loud as it was heard");
    }
}

int main() {
    turnedAtItsEnd();
    keptLast();
    for (const float loudest : {0.3f, 1.0f, 3.2f, 4.5f}) loudLane(loudest);
    seenAsLineIn();
    if (engines::find(core::unit::Live)) theDot();   // its option on: play/take_bars_live_test
    mapsFull();
    onThreeLanes();
    landsInside();
    songWithoutLane();
    overATurnedPhrase();
    twoBars(100, 0);
    twoBars(127, -400, true);   // far down in the mix
    twoBars(100, 0, true, 0);   // SWING goes on moving it
    twoBars(100, 0, false, 30, true);   // a card on the table, which lifts
    for (const bool lineFirst : {false, true}) twoSources(lineFirst, -120, 60), twoSources(lineFirst, 0, 127);
    for (int what = 0; what < 4; ++what) whatIsHeard(what);
    if (engines::find(core::unit::Live)) {
        for (int k = 0; k < 6; ++k) sungThroughVoiceTune(k & 1, k & 2, k >= 4);
        sungThroughVoiceTune(true, false, false, true);
    }
    asLoud(0, 0, 100, 1, 1);
    asLoud(-120, 30, 60, 1, 1);
    asLoud(-120, 30, 60, 1, 0);
    asLoud(-60, 0, 100, 1, 1, false, true);
    asLoud(-60, 0, 100, 1, 1, false, false, true);
    asLoud(-120, 0, 100, 1, 1, false, false, false, true);
    asLoud(-120, 30, 60, 1, 7);
    asLoud(-120, 30, 60, 1, cap::kLanes);
    asLoud(-300, 0, 100, 0, 1);
    asLoud(0, 0, 100, 0, 0, true);
    asLoud(-120, 30, 60, 0, 0, true);
    stopped();
    lineIn();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
