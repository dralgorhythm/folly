#include "board/RandomHands.h"

#include "app/modes/Views.h"

namespace board {

using app::Key;

namespace {
constexpr Key kPages[] = {Key::Lane, Key::Osc1, Key::Osc2,  Key::Sub,   Key::Flt1, Key::Flt2, Key::Grit,
                          Key::Amp,  Key::ModK, Key::Mixer, Key::PartK, Key::Glob, Key::Info};
constexpr int kPageKeys = (int)(sizeof(kPages) / sizeof(kPages[0]));
constexpr int kKnobs = cap::kPageKnobs;
}   // namespace

const RandomHands::Gesture RandomHands::kGestures[] = {
    {16, &RandomHands::playLanes}, {6, &RandomHands::holdLanes}, {22, &RandomHands::turnKnobs},
    {8, &RandomHands::temp},       {5, &RandomHands::fill},      {8, &RandomHands::withKey},
    {8, &RandomHands::steps},      {6, &RandomHands::doors},     {6, &RandomHands::loadSong},
    {2, &RandomHands::saveSong},   {6, &RandomHands::sounds},    {6, &RandomHands::deck},
    {3, &RandomHands::round},      {3, &RandomHands::take},      {3, &RandomHands::theBreak},
    {4, &RandomHands::finds},      {5, &RandomHands::undo},      {4, &RandomHands::stopAndGo},
    {8, &RandomHands::anyKeys},    {5, &RandomHands::rest},      {10, &RandomHands::playKeys},
};

Key RandomHands::page() { return kPages[roll(kPageKeys)]; }

void RandomHands::playLanes() {
    for (int n = 3 + roll(16); n > 0; --n) {
        lane(roll(cap::kLanes), roll(3));
        wait(roll(6));
    }
}
void RandomHands::holdLanes() {   // a chord, one key after the other
    const int first = roll(cap::kLanes), n = 2 + roll(3);
    for (int i = 0; i < n; ++i) add(Do::LaneDown, (first + 2 * i) % cap::kLanes);
    wait(5 + roll(40));
    for (int i = 0; i < n; ++i) add(Do::LaneUp, (first + 2 * i) % cap::kLanes);
}
void RandomHands::turnKnobs() {   // a lane, a page, one of its faces, and up to three knobs there
    if (roll(2)) lane(roll(cap::kLanes), 1);
    const bool whole = roll(3) == 0;   // with nine dots: everything's half, where the page has one
    if (whole) down(Key::Shift);
    tap(page());
    if (whole) up(Key::Shift);
    for (int n = roll(3); n > 0; --n) tap(roll(3) ? Key::Right : Key::Left);
    for (int n = 1 + roll(3); n > 0; --n) turns(roll(kKnobs), 4 + roll(22), (roll(2) ? 1 : -1) * (1 + roll(4)));
}
void RandomHands::temp() {
    if (roll(2)) tap(page());
    down(Key::StepK);
    for (int n = 1 + roll(3); n > 0; --n) turns(roll(kKnobs), 3 + roll(15), (roll(2) ? 1 : -1) * (1 + roll(5)));
    if (roll(4) == 0) tap(Key::Add);   // kept
    wait(roll(20));
    up(Key::StepK);
}
void RandomHands::fill() {
    down(Key::Fill);
    wait(10 + roll(50));
    if (roll(2)) lane(roll(cap::kLanes), 2);
    up(Key::Fill);
}
void RandomHands::withKey() {   // throws, mutes, Grounds, cards, steps, notes, chords
    static constexpr Key kWith[] = {Key::ModK, Key::ModK, Key::Mute,  Key::Mute, Key::Lane, Key::Glob, Key::Mixer,
                                    Key::Osc1, Key::Copy, Key::Paste, Key::Sub,  Key::Osc2, Key::Info};
    const Key k = kWith[roll((int)(sizeof(kWith) / sizeof(kWith[0])))];
    down(k);
    for (int n = 1 + roll(3); n > 0; --n) {
        lane(roll(cap::kLanes), 1 + roll(20));
        wait(roll(5));
    }
    up(k);
}
void RandomHands::steps() {
    lane(roll(cap::kLanes), 1);
    tap(Key::Lane);
    shifted(Key::Sub);
    for (int n = 2 + roll(6); n > 0; --n) {
        const int at = roll(cap::kLanes);
        if (roll(3)) lane(at, 1);
        else {
            add(Do::LaneDown, at);
            turns(roll(kKnobs), 2 + roll(5), roll(2) ? 1 : -1);
            add(Do::LaneUp, at);
        }
        if (roll(4) == 0) tap(roll(2) ? Key::Right : Key::Left);
        if (roll(5) == 0) tap(roll(2) ? Key::Up : Key::Down);
    }
}
void RandomHands::doors() {
    tap(Key::Lane);
    tap(Key::Osc1);
    if (roll(2)) shifted(Key::Osc1);   // its doors, where it has some
    if (roll(3) == 0) turns(0, 1 + roll(3), 1);
    turns(1 + roll(kKnobs - 1), 3 + roll(15), roll(2) ? 2 : -2);
    const int a = roll(cap::kLanes), b = roll(cap::kLanes);
    add(Do::LaneDown, a);
    wait(5 + roll(30));
    if (b != a) lane(b, 5 + roll(30));
    add(Do::LaneUp, a);
}
void RandomHands::loadSong() {   // while the song plays
    tap(Key::Lane);
    tap(Key::File);
    constexpr int kRow = 4, kPack = 5;   // its knobs
    // PACK leaves EXPORT at the list's end, ROW alone stays there
    if (roll(4)) {
        turns(kPack, 1 + roll(5), roll(2) ? 1 : -1);
        turns(kRow, roll(7), roll(2) ? 1 : -1);
    } else {
        turns(kPack, 9, 1);
        turns(kRow, 8 + roll(8), 1);
    }   // a song of their own, saved before
    wait(roll(10));
    tap(Key::Ok);
    wait(8);
    add(Do::Again);
    wait(20 + roll(60));
    tap(Key::Lane);
}
void RandomHands::saveSong() {
    tap(Key::Lane);
    tap(Key::File);
    turns(4, roll(5), 1);
    shifted(Key::Ok);
    wait(10);
    add(Do::Again);
    wait(10);
    tap(Key::Lane);
}
void RandomHands::sounds() {   // SOUNDS: ENGINE or the kits, a preset heard and maybe taken
    lane(roll(cap::kLanes), 1);
    tap(Key::PartK);
    if (roll(3) == 0) turns(0, 1 + roll(12), roll(2) ? 1 : -1);
    turns(4, 2 + roll(14), roll(2) ? 1 : -1);
    wait(roll(15));
    if (roll(2)) tap(Key::Ok);
    if (roll(2)) tap(Key::Lane);
}
void RandomHands::deck() {
    down(Key::Glob);
    for (int n = 1 + roll(3); n > 0; --n) {
        lane(roll(cap::kLanes), 1);
        wait(5 + roll(30));
    }
    up(Key::Glob);
}
void RandomHands::round() {
    tap(Key::Lane);
    shifted(Key::Lane);
    turns(7, 1 + roll(4), roll(2) ? 1 : -1);   // ROUND
    tap(Key::Ok);
    wait(50 + roll(60));
    if (roll(2)) tap(Key::SongK);
}
void RandomHands::take() {
    tap(Key::Rec);
    add(Do::Play);
    for (int n = 3 + roll(10); n > 0; --n) {
        if (roll(3)) lane(roll(cap::kLanes), roll(4));
        else turns(roll(kKnobs), 2 + roll(6), roll(2) ? 1 : -1);
        wait(roll(8));
    }
    tap(Key::Rec);
}
void RandomHands::theBreak() {   // everybody out, some back one by one, and the rest
    add(Do::Play);
    shifted(Key::Mute);
    wait(30 + roll(60));
    if (roll(2)) {
        down(Key::Mute);
        for (int n = 1 + roll(3); n > 0; --n) {
            lane(roll(cap::kLanes), 1);
            wait(roll(20));
        }
        up(Key::Mute);
        wait(roll(60));
    }
    tap(roll(4) ? Key::Mute : Key::SongK);
}
void RandomHands::finds() {
    shifted(Key::Glob);
    turns(roll(2), 5 + roll(30), roll(2) ? 1 : -1);
    wait(roll(20));
}
void RandomHands::undo() {
    for (int n = 1 + roll(8); n > 0; --n) {
        tap(Key::SongK);
        wait(2 + roll(6));
    }
    for (int n = roll(4); n > 0; --n) {
        shifted(Key::SongK);
        wait(2 + roll(6));
    }
}
void RandomHands::stopAndGo() {
    add(Do::Stop);
    wait(roll(80));
    add(Do::Play);
}
// notes held over each other, the semitone, an octave, a knob with them; with REC on, or lit
void RandomHands::playKeys() {
    tap(Key::Lane);
    lane(roll(cap::kLanes), 1);
    if (roll(2)) tap(Key::Flt1);
    shifted(Key::Osc2);
    const bool rec = roll(4) == 0, lit = !rec && roll(3) == 0;
    if (rec) {
        tap(Key::Rec);
        add(Do::Play);
    }
    if (lit) tap(Key::Add);
    for (int n = 4 + roll(5); n > 0; --n) {
        const int key = roll(cap::kLanes), with = roll(cap::kLanes);
        const bool half = roll(5) == 0, two = with != key && roll(3) == 0;
        if (half) down(Key::Shift);
        add(Do::LaneDown, key);
        if (two) add(Do::LaneDown, with);
        if (half) up(Key::Shift);
        if (roll(3) == 0) turns(roll(kKnobs), 2 + roll(2), roll(2) ? 2 : -2);
        else wait(1 + roll(12));
        add(Do::LaneUp, key);
        if (two) add(Do::LaneUp, with);
    }
    if (rec) tap(Key::Rec);
    if (roll(2)) tap(Key::Lane);   // or they stay on, and what comes next plays them
}
void RandomHands::anyKeys() {
    if (roll(3) == 0) down(Key::Shift);
    for (int n = 2 + roll(8); n > 0; --n) {
        tap((Key)roll((int)Key::Shift));
        wait(roll(4));
        if (roll(3) == 0) turns(roll(kKnobs), 1 + roll(4), roll(2) ? 1 : -1);
    }
    up(Key::Shift);
}
void RandomHands::rest() { wait(20 + roll(100)); }

void RandomHands::act(app::Ui& ui, app::Transport& tp, const Act& a) {
    const auto key = [&](Key k, bool on) {
        const uint64_t bit = 1ull << (int)k;
        if (on == ((keys_ & bit) != 0)) return;
        // EXPORT holds the sound for minutes
        if (on && ui.place() == app::Place::Memory && k == Key::Ok && ui.slot() >= app::kCardSlots) return;
        // a take kept goes into /Sample/REC, the player's
        if (on && ui.place() == app::Place::Rec && (k == Key::Ok || k == Key::Rec)) return;
        keys_ ^= bit;
        if (on) ui.keyDown(k);
        else ui.keyUp(k);
        ++done_;
    };
    const auto lane = [&](int l, bool on) {
        const uint16_t bit = (uint16_t)(1u << l);
        if (on == ((lanes_ & bit) != 0)) return;
        lanes_ ^= bit;
        if (on) ui.layerDown(l);
        else ui.layerUp(l);
        ++done_;
    };
    switch (a.what) {
        case Do::Wait: waits_ = a.n; break;
        case Do::Down: key((Key)a.at, true); break;
        case Do::Up: key((Key)a.at, false); break;
        case Do::LaneDown: lane(a.at, true); break;
        case Do::LaneUp: lane(a.at, false); break;
        case Do::Turn:
            ui.turn(a.at, a.n);
            ++done_;
            break;
        case Do::Again:
            if (ui.asking()) {
                key(Key::Ok, true);
                key(Key::Ok, false);
            }
            break;
        case Do::Play:
            if (!tp.playing) {
                key(Key::Play, true);
                key(Key::Play, false);
            }
            break;
        case Do::Stop:
            if (tp.playing) {
                key(Key::Stop, true);
                key(Key::Stop, false);
            }
            break;
    }
}

void RandomHands::letGo(app::Ui& ui) {
    for (int k = 0; k < (int)Key::Count; ++k)
        if (keys_ & (1ull << k)) ui.keyUp((Key)k);
    for (int l = 0; l < cap::kLanes; ++l)
        if (lanes_ & (1u << l)) ui.layerUp(l);
    keys_ = 0;
    lanes_ = 0;
}

void RandomHands::step(app::Ui& ui, app::Transport& tp) {
    if (waits_ > 0) {
        --waits_;
        return;
    }
    if (at_ < count_) {
        act(ui, tp, acts_[at_++]);
        return;
    }
    letGo(ui);   // a gesture that was cut short holds nothing
    at_ = count_ = 0;
    int all = 0;
    for (const Gesture& g : kGestures) all += g.weight;
    int n = roll(all);
    for (const Gesture& g : kGestures) {
        if (n < g.weight) {
            (this->*g.plan)();
            break;
        }
        n -= g.weight;
    }
    if (roll(3)) add(Do::Play);   // mostly the song goes on
    wait(roll(25));
}

}   // namespace board
