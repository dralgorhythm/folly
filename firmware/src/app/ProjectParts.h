// Where things lie in a Project: TEMP, the song's knobs, the cards, UNDO and a song change all name a value by its
// offset. A field added to Project goes in the order list below. Then decide: is it the device's own (kOwnFrom..kOwnTo:
// never stored, undone or compared); can a step read it in a song's first bar (app/SongSwap.h first(), else rest());
// when does UNDO look at it (app/Undo.h range())?
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"

namespace app::parts {

// A new field must be placed here.
#define DBOY_NEXT(a, b) static_assert(offsetof(Project, b) >= offsetof(Project, a) + sizeof(Project::a), #a " then " #b)
DBOY_NEXT(name, bpm);
DBOY_NEXT(tempLand, hand);
DBOY_NEXT(hand, idle);
DBOY_NEXT(idle, ampHeld);
DBOY_NEXT(ampHeld, sounds);
DBOY_NEXT(sounds, fx);
DBOY_NEXT(fx, mixMovers);
DBOY_NEXT(mixMovers, grounds);
DBOY_NEXT(grounds, slices);
DBOY_NEXT(slices, loops);
DBOY_NEXT(loops, phrases);
DBOY_NEXT(phrases, moves);
DBOY_NEXT(moves, row);
DBOY_NEXT(row, rowEvents);
DBOY_NEXT(rowEvents, rowKits);
DBOY_NEXT(rowKits, nRowEvents);
DBOY_NEXT(nRowEvents, rowLen);
DBOY_NEXT(rowLen, rowLoop);
DBOY_NEXT(rowLoop, kit);
DBOY_NEXT(kit, hears);
DBOY_NEXT(hears, lineGain);
DBOY_NEXT(lineGain, lineSide);
DBOY_NEXT(lineSide, mints);
DBOY_NEXT(mints, minted);
DBOY_NEXT(minted, loud);
#undef DBOY_NEXT
static_assert(offsetof(Project, name) == 0 &&
                  offsetof(Project, loud) + sizeof(Project::loud) + alignof(Project) > sizeof(Project),
              "and nothing before or after them but padding");

// What the device works out by itself.
constexpr size_t kOwnFrom = offsetof(Project, idle), kOwnTo = offsetof(Project, sounds);

// They lie together: with the kit id, what a kit replaces.
constexpr size_t kSounds = offsetof(Project, sounds), kFx = offsetof(Project, fx),
                 kMixMovers = offsetof(Project, mixMovers), kSoundsTo = offsetof(Project, grounds);
constexpr size_t kFxTo = kMixMovers + sizeof(Project::mixMovers);   // a kit's in one piece
constexpr size_t soundAt(int lane) { return kSounds + (size_t)lane * sizeof(Sound); }
// an offset before the sounds wraps past them
constexpr size_t laneOf(size_t off) { return (off - kSounds) / sizeof(Sound); }
constexpr bool ofKit(size_t from, size_t to) {   // [from, to) lies in one of the parts a kit replaces
    const auto in = [=](size_t at, size_t n) { return from >= at && to <= at + n; };
    return in(kSounds, sizeof(Project::sounds)) || in(kFx, kFxTo - kFx) ||
        in(offsetof(Project, kit), sizeof(Project::kit));
}

constexpr size_t kGroundsAt = offsetof(Project, grounds);
constexpr size_t groundAt(int g) { return kGroundsAt + (size_t)g * sizeof(Ground); }
constexpr size_t worldsAt(int g) { return groundAt(g) + offsetof(Ground, worlds); }
// not a Ground's offset: at or past cap::kGrounds, or wrapped
constexpr size_t groundOf(size_t off) { return (off - kGroundsAt) / sizeof(Ground); }

}   // namespace app::parts
