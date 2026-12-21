#include <new>

#include "views/WorldView.h"

#include "app/Model.h"
#include "app/roles/ViewSource.h"
#include "gfx/fonts/Fonts.h"
#include "worlds/Registry.h"
#include "worlds/WorldHost.h"

namespace views {

namespace {
const gfx::BackdropShelf* gShelf = nullptr;

struct State {
    worlds::SlotView v;          // the slot, copied whole
    const gfx::Backdrop* bd;     // its world's backdrop, or null
    int8_t slot;
    uint8_t channel;             // the selected lane's channel on it, or worlds::kNoChannel
    bool ok;                     // the copy was taken (a build with no world view: false)
};
static_assert(sizeof(State) <= cap::kViewStateBytes, "the WORLD view's state over C4's cap");

void frame(const app::ViewSource& ui, void* st) {
    State& s = *new (st) State();
    int slot = 0;
    s.ok = ui.worldView(s.v, slot, s.channel);
    s.slot = (int8_t)slot;
    if (s.ok && !s.v.desc) {   // not running (stopped, or not yet started on a bar line): the world as its setup starts it, so the page shows what PLAY will
        const app::WorldSetup& w = ui.worldSetup(slot);
        if (const worlds::WorldDesc* d = worlds::find(w.type)) {
            s.v.desc = d;
            memcpy(s.v.knobs, w.knobs, sizeof(s.v.knobs));
            d->reset(s.v.state, w.seed, s.v.knobs);
        }
    }
    s.bd = s.ok && s.v.desc && gShelf ? gShelf->find(s.v.desc->id) : nullptr;
}

const gfx::Backdrop* backdrop(const void* st) { return static_cast<const State*>(st)->bd; }

constexpr uint32_t kAccent = 0xf0c060, kDim = 0x6c7882;

void draw(gfx::Canvas& c, const void* st, Rect a) {
    const State& s = *static_cast<const State*>(st);
    const worlds::WorldDesc* d = s.ok ? s.v.desc : nullptr;
    if (!d || (!d->face && !d->draw)) {   // an empty slot (or a world with no drawing): say so, and where a world is set
        const int y = a.y + a.h / 2 - 30;
        c.text(gfx::fonts::kDisplay600_16, a.x + a.w / 2, y, s.slot ? "NO WORLD IN SLOT B" : "NO WORLD IN SLOT A", kAccent, gfx::Align::Center, 26);
        c.text(gfx::fonts::kDisplay600_16, a.x + a.w / 2, y + 30, "SOURCE SETS ONE", kDim, gfx::Align::Center, 26);
        return;
    }
    if (d->face) {
        worlds::FaceIn in{s.v.state, s.v.knobs, {}, s.v.cycle, s.channel, s.v.mischiefFired, kAccent};
        for (int i = 0; i < cap::kReadings; ++i) in.readings[i] = s.v.readings[i];
        d->face(in, c, a);
    } else {
        d->draw(s.v.state, c, a, kAccent);
    }
}
}  // namespace

const ViewDesc kWorld = {"WORLD", sizeof(State), frame, draw, backdrop};

void setBackdrops(const gfx::BackdropShelf* shelf) { gShelf = shelf; }

}  // namespace views
