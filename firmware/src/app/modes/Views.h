#ifndef __APP_MODES_VIEWS_H
#define __APP_MODES_VIEWS_H

#include <stdint.h>

#include "app/PanelState.h"
#include "core/Id.h"

namespace engines { struct PageDef; }

// The panel map (U01 #156, design section 11.3): every key that opens a page is one row here, and a quiet page that stands behind it one more (`behind`:
// nine dots and the key). A page's extra faces move with the arrows and show as marks in the header; pressing the key again goes back.
// docs/SCREENS.md is generated from this table (tests/app/screens_doc), and a host test checks it: one row per key, every page reachable.
namespace app {

using core::UnitId;

// Places, append-only (the web state and docs/SCREENS.md name them by position).
enum class Place : uint8_t { Home, World, Notes, Step, Excite, Body, Colour, Movers, Fx, Mix, File, Deck, Memory, Info, Rec, Song, Finds, Kits, Wires, Count };

constexpr int kFacesPerKey = 3;   // design 11.2: the soft ceiling on faces (the slice report lists a key over it; it is not a wall)

struct ViewRow {
    Place place;
    Key key;            // the key that opens it
    const char* name;   // the page's name on screen
    Mode mode;          // the controller that runs it
    bool performs;      // face one is played, not set
    bool built;         // false: its stream has not landed, so the key says so and stays put
    bool behind = false;   // the key opens it with nine dots; alone it opens another row
};

// The faces of a place for the selected lane's engine: their names and, on a sound place, the page each one is. A sound face's page is either one
// of today's pages (PG_*, the sampler's, which keep their own drawings and rules) or a descriptor face (U02 #157): the host's
// shared COLOUR page, or a page of the engine's C3 row (EngineDesc::pages). Every page number is unique, so PanelState::page names it alone.
struct Face {
    const char* name;
    int16_t page;   // a sound page (PG_* or a descriptor face below), or -1
};
constexpr int16_t kFaceColour = 64;       // the host's shared COLOUR page (engines::colour::kPage): face one of COLOUR on every lane
constexpr int16_t kFaceEmpty = 70;        // kFaceEmpty + group: EXCITE or BODY on an engine with no page there (a missing id): no knobs
constexpr int16_t kFaceEngine = 80;       // kFaceEngine + group * 16 + i: the engine row's pages[i], in its group (so the page alone names its place)
constexpr int kFacePagesMax = 16;         // pages a row may list for its faces to be numbered (engines/Engine.h: a handful each)
inline bool isDescFace(int page) { return page >= kFaceColour; }
inline int engineFace(int group, int i) { return kFaceEngine + group * kFacePagesMax + i; }
inline int enginePageOf(int page) { return (page - kFaceEngine) % kFacePagesMax; }   // pages[] index of an engine face

const engines::PageDef* enginePages(UnitId engine, int* count);   // the pages of an engine's row (kFaceEngine + i is pages[i]); null, 0 for none
int behindOf(Place p, UnitId engine, int page);      // the page whose knobs lie behind this sound page's, or it behind theirs (engines::PageDef::behind; COLOUR: GRIT); -1: none
int facesOf(Place p, UnitId engine);                  // 1 when the place has no extra faces
Face faceOf(Place p, UnitId engine, int face);        // face 0..facesOf-1
int wholeFacesOf(Place p);                            // the pages of everything's half of a place (nine dots and its key), 0 where only a lane has one
Face wholeFaceOf(Place p, int face);

extern const ViewRow kViews[];
extern const int kViewCount;
const ViewRow* viewOfKey(Key k);       // the page a key opens, or nullptr (a held key, or a key that is not a page)
const ViewRow* viewBehind(Key k);      // the page it opens with nine dots, or nullptr (the mix's half of a key: wholeFacesOf)
const ViewRow& viewOf(Place p);
Place placeOfSoundPage(int page, UnitId engine);
Place placeOfAnyPage(int page);                     // the same for whichever engine the page belongs to (a lane changed under it)   // the sound place a page belongs to (Excite, Body or Colour), Place::Count if none

}  // namespace app

#endif
