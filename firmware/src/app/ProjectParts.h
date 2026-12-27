// Where things lie in a Project, said once. Much of the instrument names a value by its offset in the project (TEMP, the song's knobs, the cards,
// UNDO's journal, a song changed on the bar), so "where Ground g starts" and "which bytes are the kit's" each have one home here.
//
// A field added to Project: put it in the order list below, and then decide three things, each in its one place:
//   - is it the song's or the device's own working value? (kOwnFrom..kOwnTo: never stored, never undone, never compared)
//   - can a step read it in a song's first bar? (app/SongSwap.h first(): the audio interrupt's half; otherwise rest())
//   - when does UNDO look at it? (app/Undo.h range(): with the sounds, with the Ground on show, or with the rest)
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"

namespace app::parts {

// The fields in the order they lie. One added later is placed here before this compiles.
#define DBOY_NEXT(a, b) static_assert(offsetof(Project, b) >= offsetof(Project, a) + sizeof(Project::a), #a " then " #b)
DBOY_NEXT(name, bpm); DBOY_NEXT(tempLand, hand); DBOY_NEXT(hand, idle); DBOY_NEXT(idle, ampHeld); DBOY_NEXT(ampHeld, sounds);
DBOY_NEXT(sounds, fx); DBOY_NEXT(fx, mixMovers); DBOY_NEXT(mixMovers, grounds); DBOY_NEXT(grounds, slices); DBOY_NEXT(slices, loops); DBOY_NEXT(loops, phrases);
DBOY_NEXT(phrases, moves); DBOY_NEXT(moves, row); DBOY_NEXT(row, rowEvents); DBOY_NEXT(rowEvents, rowKits); DBOY_NEXT(rowKits, nRowEvents);
DBOY_NEXT(nRowEvents, rowLen); DBOY_NEXT(rowLen, rowLoop); DBOY_NEXT(rowLoop, kit); DBOY_NEXT(kit, clock); DBOY_NEXT(clock, mints);
DBOY_NEXT(mints, minted); DBOY_NEXT(minted, loud);
#undef DBOY_NEXT
static_assert(offsetof(Project, name) == 0 && offsetof(Project, loud) + sizeof(Project::loud) + alignof(Project) > sizeof(Project), "and nothing before or after them but padding");

// What the device works out by itself (idle, ampHeld): before it the song's head, after it the sounds.
constexpr size_t kOwnFrom = offsetof(Project, idle), kOwnTo = offsetof(Project, sounds);

// The sounds, the effects and the mix's movers, which lie together: with the kit id, what a kit replaces (app/KitSwap.h).
constexpr size_t kSounds = offsetof(Project, sounds), kFx = offsetof(Project, fx), kMixMovers = offsetof(Project, mixMovers), kSoundsTo = offsetof(Project, grounds);
constexpr size_t kFxTo = kMixMovers + sizeof(Project::mixMovers);   // the effects with their movers: a kit's in one piece
constexpr size_t soundAt(int lane) { return kSounds + (size_t)lane * sizeof(Sound); }
constexpr size_t laneOf(size_t off) { return (off - kSounds) / sizeof(Sound); }   // (an offset before the sounds wraps past them)
constexpr bool ofKit(size_t from, size_t to) {   // [from, to) lies in the sounds, the effects with the mix's movers, or the kit id
    const auto in = [=](size_t at, size_t n) { return from >= at && to <= at + n; };
    return in(kSounds, sizeof(Project::sounds)) || in(kFx, kFxTo - kFx) || in(offsetof(Project, kit), sizeof(Project::kit));
}

// The Grounds.
constexpr size_t kGroundsAt = offsetof(Project, grounds);
constexpr size_t groundAt(int g) { return kGroundsAt + (size_t)g * sizeof(Ground); }
constexpr size_t worldsAt(int g) { return groundAt(g) + offsetof(Ground, worlds); }
constexpr size_t groundOf(size_t off) { return (off - kGroundsAt) / sizeof(Ground); }   // (not a Ground's offset: at or past cap::kGrounds, or wrapped)

}  // namespace app::parts
