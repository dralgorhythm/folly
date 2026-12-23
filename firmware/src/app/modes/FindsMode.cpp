#include "app/modes/FindsMode.h"

#if DBOY_FINDS
#include <math.h>

#include "app/Panel.h"

namespace app {
namespace {

constexpr const char* kPlaces[] = {"BEACH"};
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

struct Span { int first, n; };
Span rowsIn(FindPlace p) {   // a place's rows stand together
    Span s{0, 0};
    for (int i = 0; i < kFinds; ++i)
        if (kFindRows[i].place == p && !s.n++) s.first = i;
    return s;
}

}  // namespace

void FindsMode::bindings(Bind b[8]) const {   // count-ok: ModeController's eight knobs
    b[0] = Bind::of(Where);
    b[1] = Bind::of(Which);
}

bool FindsMode::describe(const Bind& b, int, Cell& c) const {
    const FindPlace at = kFindRows[row_].place;
    if (b.id == Where) {
        c.label.add("PLACE");
        c.value.add(kPlaces[(int)at]);
        constexpr int kPlaceCount = (int)FindPlace::Count;
        if (kPlaceCount == 1) c.ro = true;   // (nowhere else to go yet)
        else c.bar = (float)at / (float)(kPlaceCount > 1 ? kPlaceCount - 1 : 1);
        return true;
    }
    if (b.id != Which) return false;
    const Span s = rowsIn(at);
    c.label.add("FIND");
    c.value.add(kFindRows[row_].name);
    c.bar = (float)(row_ - s.first) / (float)(s.n - 1);
    return true;
}

bool FindsMode::place(const Bind& b, int& value, int& lo, int& hi) const {
    lo = 0;
    if (b.id == Where) { value = (int)kFindRows[row_].place; hi = (int)FindPlace::Count - 1; return true; }
    if (b.id != Which) return false;
    const Span s = rowsIn(kFindRows[row_].place);
    value = row_ - s.first;
    hi = s.n - 1;
    return true;
}

bool FindsMode::apply(const Bind& b, int d) {
    const int at = (int)kFindRows[row_].place;
    if (b.id == Where) {
        const int to = clampi(at + (d > 0 ? 1 : -1), 0, (int)FindPlace::Count - 1);
        if (to != at) pick(rowsIn((FindPlace)to).first);
        return true;
    }
    if (b.id != Which) return false;
    const Span s = rowsIn((FindPlace)at);
    pick(clampi(row_ + (d > 0 ? 1 : -1), s.first, s.first + s.n - 1));
    return true;
}

void FindsMode::entered(uint32_t now) {
    openedAt_ = now;
    live_ = 0;
    for (float& s : played_) s = 0.0f;
    for (int i = 0; i < kFinds; ++i)
        if (fresh_ >> i & 1) { play(i, now); toldAt_[i] = now; }
        else toldAt_[i] = now - kComesMs;
    fresh_ = 0;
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
    if (!seen) fresh_ |= 1u << row;
}

float FindsMode::turns(int row, uint32_t now) const {
    constexpr float kApart = 2.5f;
    return (float)(now - openedAt_) * 0.001f + kRound - kApart * (float)(row - rowsIn(kFindRows[row].place).first);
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

bool FindsMode::moving(int row, uint32_t now) const {
    const float at = turns(row, now);
    return at - floorf(at / kRound) * kRound < kMoves + 0.1f || (live_ >> row & 1 && now - playedAt_[row] < kPlaysMs + 100u);   // (and its last picture, at rest)
}

}  // namespace app
#endif
