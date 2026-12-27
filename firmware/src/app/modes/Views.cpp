#include "app/modes/Views.h"

#include "app/Params.h"
#include "core/Capacity.h"
#include "engines/Registry.h"

namespace app {

// The right block (design section 5): PROJECTS SOUNDS HAND (on F, D and M) over the 3x3 (WHEN: WORLD NOTES STEPS / WHAT: EXCITE BODY COLOUR / WHERE: MOD FX MIX),
// then HOME HARMONY UNDO. REC is the left block's ring. What is printed on each key: app/KeyMap.h kCaps.
// F and D hold what they held in the stock firmware (FILE: new, load, save; DRUMKIT), so the letters say it.
const ViewRow kViews[] = {
    {Place::Home, Key::Lane, "HOME", Mode::Play, true, true},
    {Place::World, Key::Osc1, "WORLD", Mode::World, true, true},
    {Place::Notes, Key::Osc2, "NOTES", Mode::Notes, true, true},
    {Place::Step, Key::Sub, "STEPS", Mode::Step, true, true},
    {Place::Excite, Key::Flt1, "EXCITE", Mode::Sound, true, true},
    {Place::Body, Key::Flt2, "BODY", Mode::Sound, true, true},
    {Place::Colour, Key::Grit, "COLOUR", Mode::Sound, true, true},
    {Place::Movers, Key::Amp, "MOD", Mode::Movers, true, true},
    {Place::Fx, Key::ModK, "FX", Mode::Fx, true, true},
    {Place::Mix, Key::Mixer, "MIX", Mode::Mixer, true, true},
    {Place::File, Key::PartK, "SOUNDS", Mode::Browse, false, true},
    {Place::Deck, Key::Glob, "HAND", Mode::Song, true, true},   // the table and the hand (design 13.2)
    {Place::Memory, Key::File, "PROJECTS", Mode::ProjectM, false, true},
    {Place::Info, Key::Info, "HARMONY", Mode::Info, true, true},   // the harmony to play (T34)
    {Place::Rec, Key::Rec, "REC", Mode::Record, true, true},
    // Behind another page's key: L holds the Grounds, one and all of them; M the cards and what is found; D one sound and all ten; F the songs and the sockets
    {Place::Song, Key::Lane, "SONG", Mode::Song, true, true, true},
    {Place::Finds, Key::Glob, "FINDS", Mode::Info, false, true, true},
    {Place::Kits, Key::PartK, "KITS", Mode::Browse, false, true, true},
    {Place::Wires, Key::File, "MIDI", Mode::Info, false, true, true},
};
const int kViewCount = (int)(sizeof(kViews) / sizeof(kViews[0]));
static_assert(sizeof(kViews) / sizeof(kViews[0]) == (int)Place::Count, "one row per place, in Place order");

namespace {
// The faces of STEP, and the sampler's sound pages (it has no C3 row yet: X04 gives it one, and then it is built like the rest). The sampler's
// GRIT stays reachable behind COLOUR until its tape character moves onto COLOUR's own knobs.
constexpr Face kSampleExcite[] = {{"SAMPLE", PG_SMP}, {"SLICE", PG_SLC}, {"LOOP", PG_LOOP}};
constexpr Face kSampleBody[] = {{"FILTER", PG_SFLT}, {"AMP", PG_SAMP}};
constexpr Face kSampleColour[] = {{"COLOUR", kFaceColour}, {"GRIT", PG_GRIT}};
constexpr Face kWorld[] = {{"WORLD", -1}};
constexpr Face kMod[] = {{"MOVERS", -1}, {"ONE MOVER", -1}};   // MOD (W100): the lane's four, then the one turned last
constexpr Face kWholeMod[] = {{"MOVERS", -1}, {"ONE MOVER", -1}};   // ... and with nine dots the four that move the mix
constexpr Face kFx[] = {{"FIRST", -1}, {"SECOND", -1}, {"THIRD", -1}};   // FX: the lane's effects, in the order it goes through them (app/modes/SlotPages.h)
constexpr Face kMix[] = {{"MIX", -1}, {"SCOPE", -1}, {"EQ", -1}};   // MIX: the lane's (app/modes/MixPages.h). What is done to every lane stands behind nine dots:
constexpr Face kWires[] = {{"CABLES", -1}, {"LANES", -1}, {"TAUGHT", -1}};   // MIDI: how the sockets are used, what each lane hears and sends, which controller turns what
constexpr Face kWholeColour[] = {{"FILTER", -1}}, kWholeFx[] = {{"EFFECT A", -1}, {"EFFECT B", -1}}, kWholeMix[] = {{"MIX", -1}, {"EQ", -1}, {"COMP", -1}, {"PUMP", -1}};
constexpr Face kFinds[] = {{"FINDS", -1}, {"CREDITS", -1}};

constexpr int kFaceSlots = 7;   // room for a key's faces as built; the soft ceiling (kFacesPerKey) is what trims them, it sizes nothing
static_assert(kFaceSlots >= kFacesPerKey, "the ceiling fits the list");
struct Faces {
    Face f[kFaceSlots];
    int n;
};
template <int N> Faces table(const Face (&f)[N]) {
    static_assert(N <= kFaceSlots, "room for them");
    Faces o{};
    for (int i = 0; i < N; ++i) o.f[o.n++] = f[i];
    return o;
}

}  // namespace

// The pages an engine's row lists (the kernel registry's).
const engines::PageDef* enginePages(UnitId engine, int* count) {
    const engines::EngineDesc* d = engines::find(engine);
    *count = d ? d->nPages : 0;
    return d ? d->pages : nullptr;
}

namespace {
engines::Group groupOf(Place p) { return p == Place::Excite ? engines::Group::Excite : p == Place::Body ? engines::Group::Body : engines::Group::Colour; }

// A sound place from the engine's row (design 11.2, L7): COLOUR opens on the host's shared page, then the row's pages of that group in list order.
// A face past the ceiling is not shown (the engines test reports any such page).
// An engine with no row has nothing to play: it shows the COLOUR page alone.
Faces fromRow(Place p, UnitId engine) {
    Faces o{};
    const engines::Group g = groupOf(p);
    if (g == engines::Group::Colour) o.f[o.n++] = Face{"COLOUR", kFaceColour};
    int n = 0;
    const engines::PageDef* pages = enginePages(engine, &n);
    for (int i = 0; i < n && i < kFacePagesMax && o.n < kFacesPerKey; ++i) {
            const engines::PageDef& pg = pages[i];
            if (pg.group != g) continue;
            o.f[o.n++] = Face{pg.name, (int16_t)engineFace((int)g, i)};
        }
    if (o.n == 0) o.f[o.n++] = Face{viewOf(p).name, (int16_t)(kFaceEmpty + (int)g)};   // (no page there: the place still opens, on nothing to turn)
    return o;
}

Faces facesFor(Place p, UnitId engine) {
    const bool smp = engine == core::unit::Sampler;
    switch (p) {
        case Place::Excite: return smp ? table(kSampleExcite) : fromRow(p, engine);
        case Place::Body: return smp ? table(kSampleBody) : fromRow(p, engine);
        case Place::Colour: return smp ? table(kSampleColour) : fromRow(p, engine);
        case Place::World: return table(kWorld);
        case Place::Fx: return table(kFx);
        case Place::Mix: return table(kMix);
        case Place::Movers: return table(kMod);
        case Place::Wires: return table(kWires);
        case Place::Finds: return table(kFinds);
        default: return Faces{{{viewOf(p).name, -1}}, 1};
    }
}
}  // namespace

static Faces wholeFor(Place p) { return p == Place::Colour ? table(kWholeColour) : p == Place::Fx ? table(kWholeFx) : p == Place::Mix ? table(kWholeMix) : p == Place::Movers ? table(kWholeMod) : Faces{}; }
int wholeFacesOf(Place p) { return wholeFor(p).n; }
Face wholeFaceOf(Place p, int face) { return wholeFor(p).f[face]; }

int behindOf(Place p, UnitId engine, int page) {
    if (p == Place::Colour) {
        const Faces f = facesFor(p, engine);
        return f.n < 2 ? -1 : page == f.f[0].page ? f.f[1].page : page == f.f[1].page ? f.f[0].page : -1;
    }
    int n = 0;
    const engines::PageDef* const pages = enginePages(engine, &n);
    const int at = page >= kFaceEngine ? enginePageOf(page) : n;
    if (at >= n) return -1;
    int to = pages[at].behind;
    for (int i = 0; to == engines::kNoPage && i < n; ++i) if (pages[i].behind == at) to = i;
    return to < n ? engineFace((int)pages[at].group, to) : -1;
}

int facesOf(Place p, UnitId engine) { return facesFor(p, engine).n; }

Face faceOf(Place p, UnitId engine, int face) {
    const Faces f = facesFor(p, engine);
    return f.f[face < 0 ? 0 : face >= f.n ? f.n - 1 : face];
}

const ViewRow* viewOfKey(Key k) {
    for (const ViewRow& v : kViews)
        if (v.key == k && !v.behind) return &v;
    return nullptr;
}

const ViewRow* viewBehind(Key k) {
    for (const ViewRow& v : kViews)
        if (v.key == k && v.behind) return &v;
    return nullptr;
}

const ViewRow& viewOf(Place p) { return kViews[(int)p < kViewCount ? (int)p : 0]; }

Place placeOfSoundPage(int page, UnitId engine) {
    static constexpr Place kSound[] = {Place::Excite, Place::Body, Place::Colour};
    for (Place p : kSound) {
        const Faces f = facesFor(p, engine);
        for (int i = 0; i < f.n; ++i)
            if (f.f[i].page == page && page >= 0) return p;
    }
    return Place::Count;
}

// A page on screen when the lane changes under it: which place it was, whatever engine it belonged to (the place stays, the face goes to one).
Place placeOfAnyPage(int page) {
    if (page == kFaceColour) return Place::Colour;
    static constexpr Place kByGroup[] = {Place::Excite, Place::Body, Place::Colour};   // engines::Group order
    if (page >= kFaceEngine) return kByGroup[((page - kFaceEngine) / kFacePagesMax) % 3];
    if (page >= kFaceEmpty) return kByGroup[(page - kFaceEmpty) % 3];
    return placeOfSoundPage(page, core::unit::Sampler);   // today's pages: the sampler's
}

}  // namespace app
