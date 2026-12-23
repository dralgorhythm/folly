// A song or a kit that lands while a picture is drawn or a knob turned (#1576). On the board the audio interrupt changes the lanes' sounds and
// effects and the Ground in one go, wherever the main loop is: code that asks twice which engine, effect or World a lane has can take its index from one song
// to a table of the other. Here every page and face is walked, and a timer's signal lands another song at a random moment of each draw and turn, but not
// while the audio is held (as on the board). Built with the address and undefined-behaviour checks: what goes past the end stops the run, and says where.
//
//   ctest --test-dir tests/build -R mid_picture     two walks of every page, the second with a knob turned under each picture
//   mid_picture_test <seed> [walks]                 those walks. When the signal falls is the machine's: a walk that fails may pass the next time, and is a fault still
//   PLACE=<page> mid_picture_test <seed>            that page only
#define main long_play_main
#include "test_long_play.cpp"
#undef main
#include <signal.h>
#include <time.h>

#include "app/SongSwap.h"

namespace {

char at[120];
Player* player;
Project* other;
int ground;
volatile int landed;
timer_t timer;

void land(int) {
    if (player->sv.held) return;
    songswap::first(*player->pj, *other, ground);
    landed = landed + 1;
}
void arm(long ns) {
    itimerspec t{};
    t.it_value.tv_nsec = ns;
    timer_settime(timer, 0, &t, nullptr);
}
double nowNs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

// Another song: a Starter with its lanes turned round, often other engines, other effects and other settings
void deal(std::mt19937& rng) {
    makeFactoryProject((int)(rng() % kFactoryProjects), *other);
    std::rotate(other->sounds, other->sounds + rng() % kLanes, other->sounds + kLanes);
    if (rng() % 2 == 0) for (Sound& s : other->sounds) makeSound(s, engines::at((int)(rng() % (unsigned)engines::count()))->id, engines::paramsOf);
    if (rng() % 2 == 0) laneEffects(*other, rng());
    for (Sound& s : other->sounds) {
        int n = 0;
        const core::ParamDef* d = engines::paramsOf(s.engine, &n);
        if (s.engine == core::unit::Sampler || !d || rng() % 2) continue;
        for (int i = 0; i < n; ++i) s.params[i] = (int16_t)(d[i].lo + (int)(rng() % (unsigned)(d[i].hi - d[i].lo + 1)));
    }
    const HeapOpen own;
    sanitize(*other);
    ground = player->tp->pat < kGrounds ? player->tp->pat : 0;
}

void walk(uint32_t seed, bool turning) {
    constexpr int kFaces = 7, kDraws = 40, kDrawsASong = 5;
    std::mt19937 rng(seed * 7 + 5);
    static Player p(seed);
    player = &p;
    other = new Project;
    sigevent se{};
    se.sigev_notify = SIGEV_SIGNAL;
    se.sigev_signo = SIGUSR1;
    signal(SIGUSR1, land);
    timer_create(CLOCK_MONOTONIC, &se, &timer);

    long draws = 0, hit = 0;
    double took = 1e5;   // ns a draw, as it goes: the signal falls anywhere in it, or just after
    p.tap(Key::Play);
    p.run(300);
    if (seed % 2) p.tap(Key::Stop);
    const char* const only = getenv("PLACE");
    for (int pl = 0; pl < (int)Place::Count; ++pl) for (int face = 0; face < kFaces; ++face) for (int up = 0; up < 2; ++up) {
        const auto& view = viewOf((Place)pl);
        if (only && strcmp(view.name, only)) continue;
        p.tap(Key::Lane);
        if (p.ui->mode() != Mode::Play) p.tap(Key::Lane);
        p.lane((int)(rng() % kLanes), 15);
        if ((Place)pl != Place::Home) p.tap(view.key);
        for (int i = 0; i < face; ++i) p.tap(Key::Right);
        if (up) p.tap(Key::Spare);
        if (rng() % 3 == 0) for (int i = 0; i < 3; ++i) { const int knob = (int)(rng() % 8); p.turn(knob, (int)(rng() % 9) - 4); }
        if (rng() % 8 == 0) p.press(Key::Spare);
        snprintf(at, sizeof at, "%s face %d%s", view.name, face + 1, up ? ", a level up" : "");
        for (int k = 0; k < kDraws; ++k) {
            if (k % kDrawsASong == 0) {
                if (p.sv.rendering || p.tp->song.waits() || p.sv.held) break;
                deal(rng);
            }
            landed = 0;
            const double from = nowNs();
            arm(1000 + (long)(took * (double)(rng() % 1100) / 1000));
            if (turning) {
                p.ui->tick();
                const int knob = (int)(rng() % 8);
                p.turn(knob, (int)(rng() % 5) - 2);
                if (rng() % 4 == 0) p.ui->undoing();
            }
            p.draw();
            arm(0);
            took = 0.9 * took + 0.1 * (nowNs() - from);
            ++draws;
            hit += landed;
            p.sv.now += 20;
            if ((landed & 1) && k % 3) songswap::first(*p.pj, *other, ground);   // (home again, mostly: the page goes on with its own song)
        }
        if (p.ui->shift()) p.lift(Key::Shift);
        p.lift(Key::Spare);
        const HeapOpen own;
        sanitize(*p.pj);
    }
    printf("walk %u%s: %ld draws, a song landed in %ld\n", seed, turning ? ", turning" : "", draws, hit);
    if (hit * 4 < draws) { printf("  too few: the walk tests nothing\n"); fflush(stdout); _exit(1); }
    fflush(stdout);
    _exit(0);
}

}  // namespace

extern "C" void __asan_on_error() { fprintf(stderr, "a song landed on %s\n", at); }

int main(int argc, char** argv) {
    cardFiles();
    const uint32_t seed = argc > 1 ? (uint32_t)atol(argv[1]) : 1;
    const int walks = argc > 2 ? atoi(argv[2]) : 1;
    int bad = 0;
    for (uint32_t s = seed; s < seed + (uint32_t)walks; ++s) for (const bool turning : {false, true}) {
        fflush(stdout);
        const pid_t child = fork();
        if (!child) { alarm(300); walk(s, turning); }
        int status = 0;
        waitpid(child, &status, 0);
        if (status) { ++bad; printf("  walk %u%s failed: mid_picture_test %u\n", s, turning ? ", turning," : "", s); }
    }
    printf("%d walks, %d failed\n", walks * 2, bad);
    return bad ? 1 : 0;
}
