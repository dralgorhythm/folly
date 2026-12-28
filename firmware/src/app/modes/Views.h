#ifndef __APP_MODES_VIEWS_H
#define __APP_MODES_VIEWS_H

#include <stdint.h>

#include "app/PanelState.h"
#include "core/Capacity.h"
#include "core/Id.h"

namespace engines {
struct PageDef;
}

// The panel map: a row for each key that opens a page, and for each page behind it (nine dots + the key).
// docs/SCREENS.md is generated from it (tests/app/screens_doc); a host test checks one row per key and that every page
// can be reached.
namespace app {

using core::UnitId;

// Append-only: the web state and docs/SCREENS.md name them by position.
enum class Place : uint8_t {
    Home,
    World,
    Notes,
    Step,
    Excite,
    Body,
    Colour,
    Movers,
    Fx,
    Mix,
    File,
    Deck,
    Memory,
    Info,
    Rec,
    Song,
    Finds,
    Kits,
    Wires,
    Count
};

using cap::kFacesPerKey;

struct ViewRow {
    Place place;
    Key key;
    const char* name;
    Mode mode;
    bool performs;   // the first face is played, not set
    bool built;   // false: the key only says so
    bool behind = false;   // the key opens it with nine dots
};

// One page of a place, for the selected lane's engine. Page numbers are unique, so PanelState::page alone names it.
struct Face {
    const char* name;
    int16_t page;   // the sampler's PG_*, or a kFace* below; -1: no sound page
};
constexpr int16_t kFaceColour = 64;   // the shared COLOUR page (engines::colour::kPage)
constexpr int16_t kFaceEmpty = 70;   // + group: EXCITE or BODY where the engine has no page: no knobs
constexpr int16_t kFaceEngine = 80;   // + group * 16 + i: EngineDesc::pages[i]
constexpr int kFacePagesMax = 16;
inline bool isDescFace(int page) { return page >= kFaceColour; }
inline int engineFace(int group, int i) { return kFaceEngine + group * kFacePagesMax + i; }
inline int enginePageOf(int page) { return (page - kFaceEngine) % kFacePagesMax; }   // index in pages[]

const engines::PageDef* enginePages(UnitId engine, int* count);   // null, 0: none
// the page behind this one or in front of it (engines::PageDef::behind; COLOUR: GRIT); -1: none
int behindOf(Place p, UnitId engine, int page);
int facesOf(Place p, UnitId engine);   // 1: no extra faces
Face faceOf(Place p, UnitId engine, int face);
int wholeFacesOf(Place p);   // with nine dots; 0: only a lane has one
Face wholeFaceOf(Place p, int face);

extern const ViewRow kViews[];
extern const int kViewCount;
const ViewRow* viewOfKey(Key k);   // nullptr: it opens no page
// nullptr: none opens with nine dots (the mix's half of a key: wholeFacesOf)
const ViewRow* viewBehind(Key k);
const ViewRow& viewOf(Place p);
Place placeOfSoundPage(int page, UnitId engine);
// Count: no sound place. placeOfAnyPage: whatever the engine, as when a lane changed under it
Place placeOfAnyPage(int page);

}   // namespace app

#endif
