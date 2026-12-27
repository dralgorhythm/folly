// TAUGHT (nine dots and the information key): the controllers that have learned a knob, a row each: which it is, where it stands, whose knob it turns. One
// that is moved comes to its row by itself, so "what does this knob on my keyboard do?" is asked by turning it. The list is the instrument's (app/Learned.h).
#include "app/FxParams.h"
#include "app/Learned.h"
#include "fx/lane/LaneFx.h"
#include "gfx/pages/Page.h"
#include "worlds/Registry.h"

namespace gfx::page {
namespace {

constexpr int kRowTop = 100, kRowH = 36, kRows = 8, kEdge = 48, kBarX = 222, kBarW = 140, kChipX = 400, kKnobX = 446;
constexpr uint32_t kQuiet = 0xb8a890, kTrack = 0x4a4468, kStands = 0xb8b2cc;

struct Turns { Text knob, where; int lane = -1; };   // the knob's name, whose it is, and its lane

// Where a player finds one of COLOUR's values: eight are on its page, the rest on HOME and MIX
const char* colourPlace(int p) {
    using namespace engines::colour;
    switch (p) {
        case FILTER: case RESO: case ENV: case ENV_DECAY: case DRIVE: case BITS: case RATE: case DRIFT: return "COLOUR";
        case LEVEL: case DELAY: return "HOME";
        default: return "MIX";
    }
}

Turns turnsWhat(const Project& pj, int ground, const app::KnobRef& r) {
    using app::KnobRef;
    using app::MoveKind;
    Turns t;
    const auto named = [&](MoveKind kind) { t.knob.add(app::knobName({r.unit, kind, r.index, r.at}, engines::paramsOf)); };
    switch (r.kind) {
        case KnobRef::Master: t.knob.add("MAIN"); t.where.add("MIX"); break;
        case KnobRef::Morph: t.knob.add("MORPH"); t.where.add("WHAT TEMP LAST TURNED"); break;
        case KnobRef::Thin: t.lane = r.at; t.knob.add("THIN"); t.where.add("HOME"); break;
        case KnobRef::Listen: t.lane = r.at < kLanes ? r.at : -1; t.knob.add("DEPTH ").num(r.index + 1); t.where.add(t.lane < 0 ? "MOD, WHOLE MIX" : "MOD"); break;
        case KnobRef::World: {
            const worlds::WorldDesc* const w = worlds::find(pj.grounds[ground].worlds[r.at % cap::kWorldSlots].type);
            t.knob.add(r.index == app::kKnobMischief ? "MISCHIEF" : w && r.index < worlds::kKnobs ? w->knob[r.index].name : "KNOB");
            t.where.add("WORLD ").ch((char)('A' + r.at));
            if (w) t.where.add(": ").add(w->name);
            break;
        }
        case KnobRef::Effect: {
            const auto* const fx = fx::lane::find(r.unit);
            t.lane = r.at;
            named(MoveKind::Slot);
            t.where.add(fx ? fx->name : "FX");
            break;
        }
        default:
            if (app::unitIsFx(r.unit)) {
                const int row = app::fxLockRow(app::ParamId{r.unit, r.index});
                if (r.unit == core::unit::FxAmp) t.lane = r.at;
                named(MoveKind::Fx);
                t.where.add(row < 0 ? "MIX" : app::fxViewName(app::kFxLocks.view[row]));
                break;
            }
            t.lane = r.at;
            named(r.unit == core::unit::Colour ? MoveKind::Colour : MoveKind::Sound);
            t.where.add(r.unit != core::unit::Colour ? app::engineName(r.unit) : colourPlace(r.index));
    }
    upper(t.knob);
    upper(t.where);
    return t;
}

}  // namespace

void drawTaught(Canvas& cv, const Ui& ui) {
    const app::LearnedList& list = ui.controllers();
    const int n = list.count(), row = ui.taughtRow(), ground = ui.transport().pat;
    const Ui::MovedCc& moved = ui.movedCc();
    cv.fill(0, 60, kWidth, kPillY - 64, kScreenBg, 150);
    const int head = kRowTop - 28;
    if (n) {
        cv.text(F::kDisplay600_16, kEdge, head, "CONTROLLER", kQuiet, Align::Left, kLs04);
        cv.text(F::kDisplay600_16, kChipX, head, "TURNS", kQuiet, Align::Left, kLs04);
        Text of;
        of.num(n).add(" of ").num(cap::kLearned);
        cv.text(F::kMono400_16, kWidth - kEdge, head, of.c_str(), kQuiet, Align::Right);
    }
    const int first = n <= kRows ? 0 : clampi(row - kRows / 2, 0, n - kRows);   // (the row stays in the middle of a long list)
    for (int i = first; i < n && i < first + kRows; ++i) {
        const app::Learned& l = list.at(i);
        const int y = kRowTop + (i - first) * kRowH, ty = y + 6;
        const bool me = i == row;
        const Font& font = me ? F::kMono600_18 : F::kMono400_16;
        app::LearnedSpot spot;
        const bool here = l.knob.kind == app::KnobRef::Morph || app::knobSpot(const_cast<Project&>(ui.project()), ground, l.knob, spot);   // (it only looks)
        const Turns t = turnsWhat(ui.project(), ground, l.knob);
        const uint32_t ink = here ? kInk : kQuiet;
        if (me) {
            cv.fill(0, y, kWidth, kRowH - 1, kRowNow);
            cv.fill(0, y, 5, kRowH - 1, t.lane >= 0 ? kPartHex[t.lane] : kStands);
        }
        Text cc, ch;
        cc.add("CC ").num(l.cc);
        ch.add("CH ").num(l.channel + 1);
        cv.text(font, kEdge, ty, cc.c_str(), kInk);
        cv.text(F::kMono400_16, kEdge + 86, ty, ch.c_str(), kCellText);
        cv.fill(kBarX, y + 15, kBarW, 5, kTrack);
        if (l.last >= 0) cv.fill(kBarX, y + 15, kBarW * l.last / app::kCcTop, 5, me && t.lane >= 0 ? kPartHex[t.lane] : kStands);
        if (t.lane >= 0) {
            Str<4> no;
            no.num(t.lane + 1);
            cv.fill(kChipX, y + 5, 32, 24, kPartHex[t.lane], here ? 255 : kOpacityOff, 3);
            cv.text(F::kMono600_18, kChipX + 16, ty - 1, no.c_str(), kDark, Align::Center);
        }
        cv.text(font, kKnobX, ty, t.knob.c_str(), ink);
        cv.text(F::kMono400_16, kWidth - kEdge, ty, here ? t.where.c_str() : "NOT IN THIS SONG", kQuiet, Align::Right);
    }
    constexpr int kFoot = kRowTop + kRows * kRowH + 14;
    Text foot;
    if (moved.cc >= 0 && list.find(moved.cc, moved.channel) < 0) foot.add("CC ").num(moved.cc).add(", CH ").num(moved.channel + 1).add(" just moved: it has learned no knob");
    else if (n) foot.add(GLYPH_RING " forgets the row.  Move a controller to find its row");
    if (foot.n) cv.text(F::kMono400_16, n ? kEdge : kWidth / 2, kFoot, foot.c_str(), kQuiet, n ? Align::Left : Align::Center);
    if (!n) {   // what the page is for, while it is empty
        cv.text(F::kMono600_18, kWidth / 2, 200, "Hold I, turn a knob, then move a controller", kInk, Align::Center);
        cv.text(F::kMono400_16, kWidth / 2, 234, "From then on it turns that knob, in every song", kQuiet, Align::Center);
    }
}

}  // namespace gfx::page
