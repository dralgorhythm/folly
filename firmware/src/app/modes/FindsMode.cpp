#include "app/modes/FindsMode.h"
#include "app/Staged.h"

#if DBOY_FINDS
#include <math.h>

#include "app/Panel.h"

namespace app {
namespace {

constexpr const char* kPlaces[] = {"BEACH", "VILLAGE", "WOODS", "HIGH LAKE"};
static_assert(sizeof(kPlaces) / sizeof(kPlaces[0]) == (size_t)FindPlace::Count, "a name for each place");

constexpr float kPi = 3.14159265f;
// How far a clock has come `s` seconds into a run of `len` that starts and stops softly: half of `len`, in the end
float eased(float s, float len) {
    if (s <= 0.0f) return 0.0f;
    if (s >= len) return len * 0.5f;
    return s * 0.5f - len / (4.0f * kPi) * sinf(2.0f * kPi * s / len);
}
// ... and `s` seconds after its key: at once at full speed, then softly to a stop
float struck(float s) {
    constexpr float kFull = 1.5f, kSlows = 1.5f;
    if (s <= kFull) return s;
    const float u = s - kFull < kSlows ? s - kFull : kSlows;
    return kFull + u * 0.5f + kSlows / (2.0f * kPi) * sinf(kPi * u / kSlows);
}

}  // namespace

void FindsMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    b[0] = Bind::of(Where);
    if (!onPorch()) b[1] = Bind::of(Which);
}

bool FindsMode::describe(const Bind& b, int, Cell& c) const {
    const FindPlace at = kFindRows[row_].place;
    if (b.id == Where) {
        c.label.add("PLACE");
        c.value.add(onShore() ? "SHORE" : onPorch() ? "PORCH" : kPlaces[(int)at]);
        c.bar = (float)stop() / (float)(stops() - 1);
        return true;
    }
    if (b.id != Which) return false;
    c.label.add("FIND");
    c.value.add(kFindRows[row_].name);
    c.bar = onShore() ? (float)row_ / (float)(kFinds - 1) : (float)(row_ - firstOf(at)) / (float)(kFindsAPlace - 1);
    return true;
}

bool FindsMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    lo = 0;
    if (b.id == Where) { value = stop(); hi = stops() - 1; return true; }
    if (b.id != Which) return false;
    value = onShore() ? row_ : row_ - firstOf(kFindRows[row_].place);
    hi = (onShore() ? kFinds : kFindsAPlace) - 1;
    return true;
}

bool FindsMode::apply(const Bind& b, int d) {
    const int at = (int)kFindRows[row_].place;
    if (b.id == Where) {
        const int was = stop(), to = clampi(was + (d > 0 ? 1 : -1), 0, stops() - 1);
        if (to == was) return true;
        if (!to) at_ = At::Shore;
        else if (to == kPorch) toPorch();
        else open((FindPlace)(to - 1), p_.clock().nowMs());
        return true;
    }
    if (b.id != Which) return false;
    const int first = onShore() ? 0 : firstOf((FindPlace)at);
    pick(clampi(row_ + (d > 0 ? 1 : -1), first, first + (onShore() ? kFinds : kFindsAPlace) - 1));
    return true;
}

void FindsMode::entered(uint32_t now) {
    at_ = At::Shore;
    openedAt_ = now;
    live_ = 0;
    for (float& s : played_) s = 0.0f;
    for (int i = 0; i < kFinds; ++i)
        if (fresh_ >> i & 1) { play(i, now); toldAt_[i] = now; }
        else toldAt_[i] = now - kNewMs;
}

void FindsMode::open(FindPlace place, uint32_t now) {   // what is new there comes up now, for the player to see
    at_ = At::Place;
    if (kFindRows[row_].place != place) pick(firstOf(place));
    for (int i = firstOf(place), n = 0; n < kFindsAPlace; ++i, ++n)
        if (fresh_ >> i & 1) { play(i, now); toldAt_[i] = now; }
    fresh_ &= ~(((1u << kFindsAPlace) - 1) << firstOf(place));
}

void FindsMode::play(int row, uint32_t now) {
    if (live_ >> row & 1) played_[row] += struck((float)(now - playedAt_[row]) * 0.001f);
    playedAt_[row] = now;
    live_ |= 1u << row;
    pick(row);
}

void FindsMode::turnedUp(int row, uint32_t now, bool seen) {
    play(row, now);
    toldAt_[row] = now;
    if (!seen || at_ != At::Place) fresh_ |= 1u << row;
}

float FindsMode::turns(int row, uint32_t now) const {
    constexpr float kApart = 2.5f;
    return (float)(now - openedAt_) * 0.001f + kRound - kApart * (float)(row % kFindsAPlace);
}

float FindsMode::clockOf(int row, uint32_t now) const {
    const float at = turns(row, now), round = floorf(at / kRound);
    const float s = round * kMoves * 0.5f + eased(at - round * kRound, kMoves) + played_[row];
    return live_ >> row & 1 ? s + struck((float)(now - playedAt_[row]) * 0.001f) : s;
}

float FindsMode::shown(int row, uint32_t now) const {
    const uint32_t ms = now - toldAt_[row];
    return ms < kComesMs ? (float)ms / (float)kComesMs : 1.0f;
}

float FindsMode::fresh(int row, uint32_t now) const {
    const uint32_t ms = now - toldAt_[row];
    return ms < kNewMs ? 1.0f - (float)ms / (float)kNewMs : 0.0f;
}

bool FindsMode::moving(int row, uint32_t now) const {
    const float at = turns(row, now);
    return at - floorf(at / kRound) * kRound < kMoves + 0.1f || (live_ >> row & 1 && now - playedAt_[row] < kPlaysMs + 100u);   // (and its last picture, at rest)
}

}  // namespace app
#endif
