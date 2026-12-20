#include "app/modes/Views.h"

#include "app/Params.h"

namespace app {

// The right block (design section 5): FILE DECK MEMORY over the 3x3 (WHEN: WORLD SOURCE STEP / WHAT: EXCITE BODY COLOUR / WHERE: LISTEN FX MIX),
// then HOME INFO UNDO. REC is the left block's ring. The printed caps are the stock ones (audit 04 section 2.1): the screen names them.
const ViewRow kViews[] = {
    {Place::Home, Key::Lane, "HOME", Mode::Play, true, true},
    {Place::World, Key::Osc1, "WORLD", Mode::World, true, true},
    {Place::Source, Key::Osc2, "SOURCE", Mode::Play, true, false},
    {Place::Step, Key::Sub, "STEP", Mode::Step, true, true},
    {Place::Excite, Key::Flt1, "EXCITE", Mode::Sound, true, true},
    {Place::Body, Key::Flt2, "BODY", Mode::Sound, true, true},
    {Place::Colour, Key::Grit, "COLOUR", Mode::Sound, true, true},
    {Place::Listen, Key::Amp, "LISTEN", Mode::Play, true, false},
    {Place::Fx, Key::ModK, "FX", Mode::Fx, true, true},
    {Place::Mix, Key::Glob, "MIX", Mode::Mixer, true, true},
    {Place::File, Key::File, "FILE", Mode::Browse, false, true},
    {Place::Deck, Key::PartK, "DECK", Mode::Play, true, false},
    {Place::Memory, Key::Mixer, "MEMORY", Mode::ProjectM, false, true},
    {Place::Info, Key::Info, "INFO", Mode::Info, false, true},
    {Place::Rec, Key::Rec, "REC", Mode::Record, true, true},
};
const int kViewCount = (int)(sizeof(kViews) / sizeof(kViews[0]));
static_assert(sizeof(kViews) / sizeof(kViews[0]) == (int)Place::Count, "one row per place, in Place order");

namespace {
// The sound places until U02 builds them from the engine descriptors: today's pages, grouped as design 11.3 has them. COLOUR's shared
// host face comes first when U02 lands; until then a sampler's GRIT sits on COLOUR, its AMP on BODY.
constexpr Face kSynthExcite[] = {{"OSC 1", PG_OSC1}, {"OSC 2", PG_OSC2}, {"SUB", PG_SUB}};
constexpr Face kSynthBody[] = {{"FILTER 1", PG_FLT1}, {"FILTER 2", PG_FLT2}, {"GRIT", PG_GRIT}};
constexpr Face kSynthColour[] = {{"AMP", PG_AMP}, {"MOD", PG_MOD}};
constexpr Face kSampleExcite[] = {{"SAMPLE", PG_SMP}, {"SLICE", PG_SLC}, {"LOOP", PG_LOOP}};
constexpr Face kSampleBody[] = {{"FILTER", PG_SFLT}, {"AMP", PG_SAMP}};
constexpr Face kSampleColour[] = {{"GRIT", PG_GRIT}, {"MOD", PG_MOD}};
constexpr Face kWorld[] = {{"WORLD A", -1}, {"WORLD B", -1}};   // the two world slots (U04): the arrows show the other
constexpr Face kStep[] = {{"STEPS", -1}, {"TRACKER", -1}, {"CHORD", -1}};
constexpr Face kStepSampler[] = {{"STEPS", -1}, {"TRACKER", -1}, {"SAMPLES", -1}};

struct Faces {
    const Face* f;
    int n;
};
template <int N> constexpr Faces faces(const Face (&f)[N]) { return Faces{f, N}; }

Faces facesFor(Place p, bool smp) {
    switch (p) {
        case Place::Excite: return smp ? faces(kSampleExcite) : faces(kSynthExcite);
        case Place::Body: return smp ? faces(kSampleBody) : faces(kSynthBody);
        case Place::Colour: return smp ? faces(kSampleColour) : faces(kSynthColour);
        case Place::Step: return smp ? faces(kStepSampler) : faces(kStep);
        case Place::World: return faces(kWorld);
        default: return Faces{nullptr, 1};
    }
}
}  // namespace

int facesOf(Place p, bool sampler) { return facesFor(p, sampler).n; }

Face faceOf(Place p, bool sampler, int face) {
    const Faces f = facesFor(p, sampler);
    if (!f.f) return Face{viewOf(p).name, -1};
    return f.f[face < 0 ? 0 : face >= f.n ? f.n - 1 : face];
}

const ViewRow* viewOfKey(Key k) {
    for (const ViewRow& v : kViews)
        if (v.key == k) return &v;
    return nullptr;
}

const ViewRow& viewOf(Place p) { return kViews[(int)p < kViewCount ? (int)p : 0]; }

Place placeOfSoundPage(int page, bool sampler) {
    static constexpr Place kSound[] = {Place::Excite, Place::Body, Place::Colour};
    for (Place p : kSound)
        for (int i = 0, n = facesOf(p, sampler); i < n; ++i)
            if (faceOf(p, sampler, i).page == page) return p;
    return Place::Count;
}

}  // namespace app
