#include "app/Cards.h"
#include "app/KeyMap.h"
#include "app/KitSwap.h"
#include "app/LaneTrack.h"
#include "app/Row.h"
#include "app/RowEdit.h"
#include "app/SongRoll.h"
#include "app/StepNote.h"
#include "engines/Registry.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// ROW (design 13.1): the song as a paper roll, punched like a player piano's. Along the top the whole song as a strip, each slot as wide as
// it is long. Under it the roll: a sheet per slot, punched with one bar of its Ground, a row of holes per lane in the lane's colour. A lane that
// plays by itself (a world, a phrase, a lane it follows) is a thread until the song reaches it; then its holes are what it has just played. The
// roll keeps the picked slot in sight. Playing, a column of light glides over the sheet and the sheet turns to the bar being played.
namespace {

constexpr int kSheetW = app::SongRoll::kSheetW, kSheetY = 160, kSheetH = 278, kEdge = 14;   // the sheet and its feed-hole edges
constexpr int kColW = 17, kRowH = 20, kHole = 12, kGridX = 8, kGridY = kSheetY + 46;
constexpr int kSteps = cap::kStepsPerBar;
constexpr uint32_t kFeed = 0x14110e, kThread = 0xb09f7f;

// Which lanes are silent, a bit each, at every step of one bar of the song
struct Mutes {
    uint16_t at[kSteps];
};
uint16_t withChange(uint16_t m, const app::RowEvent& e) {
    if (e.what.kind != core::LandKind::MuteSet) return m;
    return (uint16_t)(e.what.v ? m | 1u << e.what.a : m & ~(1u << e.what.a));
}

// One sheet: `bar` of the Ground is punched on it. `ph`: the step of that bar sounding now, -1 none, and `part` of it gone, of 256; `track`: what the lanes just played, or null.
// `energy`: the level it plays at: a hit that level leaves out is dim, as on HOME.
void drawSheet(Canvas& cv, const Project& pj, int ground, int x, int bar, int ph, int part, const LaneTrack* track, bool lit, const Mutes& mutes, int energy) {
    const Ground& g = pj.grounds[ground];
    const uint32_t paper = lit ? kCardStock : kCardShade;
    cv.fill(x, kSheetY, kSheetW, kSheetH, paper);
    cv.fill(x + kSheetW - 1, kSheetY, 1, kSheetH, kCardLine);   // the fold to the next sheet
    for (int c = 0; c < kSteps; c += 2) {
        cv.fill(x + kGridX + c * kColW + 14, kSheetY + 4, 6, 6, kFeed, 255, 3);
        cv.fill(x + kGridX + c * kColW + 14, kSheetY + kSheetH - 10, 6, 6, kFeed, 255, 3);
    }
    for (int c = 4; c < kSteps; c += 4) cv.fill(x + kGridX + c * kColW - 1, kGridY, 1, cap::kLanes * kRowH, kCardLine, 60);   // the beats
    if (const int gone = ph * kColW + part * kColW / 256; ph >= 0)   // over a hole as it sounds, on its way to the next; off the sheet's edge at the bar's end
        cv.fill(x + kGridX + gone, kGridY - 2, gone < (kSteps - 1) * kColW ? kColW - 1 : kSteps * kColW - gone, cap::kLanes * kRowH + 2, kCardInk, 60, 3);
    for (int li = 0; li < cap::kLanes; ++li) {
        if (!lanePlaysOn(pj, g, li)) continue;
        const LaneHead& h = g.lanes[li];
        const int n = h.len ? h.len : 1, y = kGridY + li * kRowH + (kRowH - kHole) / 2;
        const bool itself = playsByItself(h), own = playsOwnSteps(h), smp = samplerOf(pj, li);   // `own`: a hole is a hit that sounds, not the rhythm waiting under a World
        bool heard = false;
        for (int c = 0; c < kSteps; ++c) heard = heard || !(mutes.at[c] >> li & 1);
        const uint32_t lane = heard ? kPartHex[li] : kThread;
        if (itself) art::dots(cv, x + kGridX + 6, y + kHole / 2, x + kGridX + kSteps * kColW - 8, y + kHole / 2, 9, mix(lane, paper, 150));
        for (int c = 0; c < kSteps; ++c) {
            const int s = (bar * kSteps + c) % n;
            const StepView sv = stepView(g, li, s, false, smp);
            bool on = own && sv.on, old = false;
            const bool out = on && (belowWindow(sv.c, energy) || aboveWindow(sv.c, energy));
            if (itself && track && !on) {   // the loudest of what fell in this step, this pass or the one before
                for (int p = s * LaneTrack::kPlaces / n; p < (s + 1) * LaneTrack::kPlaces / n; ++p)
                    if (track[li].at[p]) { on = true; old = track[li].at[p] & LaneTrack::kBefore; }
            }
            if (!on) continue;
            const uint32_t col = mutes.at[c] >> li & 1 ? kThread : kPartHex[li];
            const int hx = x + kGridX + c * kColW + (kColW - kHole) / 2;
            if (c == ph) cv.fill(hx - 2, y - 2, kHole + 4, kHole + 4, kCardInk, 255, 5);   // sounding now: ringed in ink
            cv.fill(hx, y, kHole, kHole, old ? mix(col, paper, 110) : out ? mix(col, paper, 90) : col, 255, 4);
        }
    }
}

// The knob a run turns, over the bar on the sheet that starts at step `first`: as high as the knob stands on each step, once the run has begun
void drawRun(Canvas& cv, const Project& pj, int slot, int run, int x, uint32_t first) {
    const app::SongKnob k = app::knobOf(pj.moves.v[run]);
    const app::KnobRange r = app::knobRange(k, engines::paramsOf);
    const bool lane = k.kind != app::MoveKind::Fx && k.kind != app::MoveKind::World && k.kind != app::MoveKind::Energy && k.at < cap::kLanes;
    const int wide = r.hi - r.lo, tall = cap::kLanes * kRowH - 6;
    for (int c = 0; c < kSteps; ++c) {
        const app::KnobNow now = app::knobNow(pj.moves, slot, k, first + (uint32_t)c, r.jumps);
        if (!now.moved) continue;
        const int h = wide > 0 ? clampi((now.from - r.lo) * tall / wide, 0, tall) : 0, cx = x + kGridX + c * kColW, y = kGridY + tall - h;
        cv.fill(cx, y, kColW, h + 6, lane ? kPartHex[k.at] : kCardInk, 90);
        cv.fill(cx, y, kColW - 1, 4, kCardInk, 255, 2);
    }
}

}  // namespace

void drawRow(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    int dealt = -1;   // the Ground a Starter would make
    const Project* const would = ui.rowWouldBe(&dealt);   // STARTER or ROUND is being turned: the song as it would be, what is new in it faint
    const Project& pj = would ? *would : ui.project();
    const bool round = would && dealt < 0;
    int madeFrom = 0;
    const char* const part = ui.rowWouldPart(&madeFrom);   // it is a next part: this one, of that Ground
    const app::SongDraft* made = f.tp.playing && !would ? ui.draft() : nullptr;   // a song being made by playing it: its slots are not in the project yet
    const app::RowSlot* row = made ? made->slots : pj.row;
    const int n = made ? f.tp.playRow + 1 : pj.rowLen, cur = made ? n - 1 : round ? 0 : ui.rowWouldSlot();
    const auto slotSteps = [&](int s) { return (uint32_t)pj.grounds[row[s].ground].bars * cap::kStepsPerBar * row[s].times; };
    const bool live = f.tp.playing && f.tp.songPlaying && !round;
    constexpr uint8_t kFaint = 130;   // count-ok: an alpha
    constexpr int kX = 32, kW = app::SongRoll::kWide, kY = 128, kH = 24;   // the strip: 896 px for the whole song
    Text t;
    const app::Transport& tp = ui.transport();
    uint16_t own = 0, now = 0;   // the lanes silent before the song touches them, and at this moment
    for (int l = 0; l < cap::kLanes; ++l) {
        if (pj.sounds[l].mute) own |= (uint16_t)(1u << l);
        if (app::laneMuted(pj, tp, l)) now |= (uint16_t)(1u << l);
    }
    if (round) t.add("ROUND ").num(ui.rowRoundPick());
    else if (const int r = ui.onChanges() ? 0 : ui.rowRound()) t.add("ROUND ").num(r);   // (the footer has the page's name)
    cv.text(F::kDisplay600_16, kX, 102, t.c_str(), kDim, Align::Left, kLs04);
    const int lineX = t.n ? 224 : kX;
    t.clear();
    if (!n) {   // the first sheet waits off the roll: the Ground on show, and the key that puts it on
        t.add(would ? "NOT DEALT YET" : ui.onChanges() ? "NOTHING TO CHANGE YET" : "NO SONG YET").add(pj.rowLoop ? GLYPH_DOT "LOOPS" : GLYPH_DOT "PLAYS ONCE");
        cv.text(F::kMono400_16, lineX, 101, t.c_str(), kInk);
        t.clear();
        // the strip is the Ground's bars, as BARS makes them; over the first of them TEMPO climbs to the Ground's own, and past its end if it takes longer
        const Ground& g = pj.grounds[f.tp.pat];
        constexpr int kBar = kW / cap::kGroundBars;
        const int ramp = g.bpm == kFollowBpm && g.swing == kFollowSwing ? 0 : g.rampBars, drawn = ramp > g.bars ? ramp : g.bars;
        for (int b = 0; b < drawn && b < cap::kGroundBars; ++b) {
            if (b < g.bars) cv.fill(kX + b * kBar, kY, kBar - 4, kH, kCardLine, 255, 3);
            const int up = b < ramp ? (b + 1) * kH / ramp : 0;
            if (up) cv.fill(kX + b * kBar, kY + kH - up, kBar - 4, up, acc, 255, 3);
        }
        if (pj.rowLoop) cv.fill(kX, kY + kH + 3, g.bars * kBar - 4, 3, acc);   // and round again
        Mutes all;
        for (uint16_t& m : all.at) m = now;
        const bool plays = f.tp.playing && f.tp.shownStep >= 0 && !would;   // then the Ground is heard, and its sheet goes by as a song's do
        const int step = plays ? f.tp.shownStep : 0;
        drawSheet(cv, pj, f.tp.pat, kX, step / kSteps % g.bars, plays ? step % kSteps : -1, f.tp.stepPart, plays ? f.track : nullptr, false, all, plays ? f.energy : g.rest);
        if (would) cv.fill(kX, kSheetY, kSheetW, kSheetH, kScreenBg, kFaint);
        t.add("GROUND ").num(f.tp.pat + 1);
        cv.text(F::kDisplay600_16, kX + 14, kSheetY + 14, t.c_str(), kCardInk, Align::Left, kLs06);
        cv.stroke(kX + kSheetW + 12, kSheetY, kW - kSheetW - 12, kSheetH, 2, kOffText, true, 255, 4);
        // the ways to start one, the keys drawn as keys
        struct Way { const char* keys[2]; const char* does; };
        const Way starts[] = {{{app::keymap::capOf(Key::Ok), nullptr}, "adds the Ground on show"},
                            {{app::keymap::capOf(Key::Lane), "1-10"}, "hold, and type Grounds on the lane keys"},
                            {{app::keymap::capOf(Key::Rec), app::keymap::capOf(Key::Play)}, "makes it as you play"},
                            {{app::keymap::capOf(Key::Shift), app::keymap::capOf(Key::Add)}, "keeps what all lanes just played"}};
        const Way first[] = {{{app::keymap::capOf(Key::Spare), nullptr}, "the slots, to put a Ground in first"},   // CHANGES: what they need, and what makes them
                             {{app::keymap::capOf(Key::Rec), app::keymap::capOf(Key::Play)}, "keeps mutes, fills and cards as you play"}};
        const bool none = ui.onChanges() && !would;
        const Way* const ways = none ? first : starts;
        const int count = none ? 2 : (int)(sizeof(starts) / sizeof(starts[0]));
        constexpr int kKeyW = 52, kKeyH = 40, kPitch = 58;
        const int x0 = kX + kSheetW + 44, tx = x0 + 2 * kKeyW + 26;
        for (int w = 0; w < count; ++w) {
            const int y = kSheetY + (kSheetH - count * kPitch) / 2 + w * kPitch;
            for (int k = 0; k < 2; ++k) {   // count-ok: a key, or two together
                if (!ways[w].keys[k]) continue;
                const int kx = x0 + (ways[w].keys[1] ? k : 1) * (kKeyW + 6);
                capsule(cv, kx, y, kKeyW, kKeyH, 0, 8);
                cv.text(F::kMono600_18, kx + kKeyW / 2, y + 9, ways[w].keys[k], kInk, Align::Center);
            }
            cv.text(F::kMono400_16, tx, y + 10, ways[w].does, kInk);
        }
        return;
    }
    Text soon;
    if (live && !made && f.tp.playRow < n) {   // the card on its way, and how far off it is
        const int s = f.tp.playRow;
        const uint32_t gl = app::rowSlotSteps(pj, s) / pj.row[s].times, in = f.tp.shownStep >= 0 ? (uint32_t)f.tp.shownStep % gl : 0;
        int bars = 0;
        if (const app::RowEvent* e = app::rowNextCard(pj, s, (uint32_t)(pj.row[s].times - f.tp.repLeft) * gl + in, bars)) {
            app::CardDef own;
            if (const app::CardDef* c = app::cardOf(pj, e->what.v, own)) {
                soon.add(c->name);
                if (!bars) soon.add(" THIS BAR");
                else soon.add(" IN ").num(bars).add(bars == 1 ? " BAR" : " BARS");
            }
        }
    }
    uint32_t total = 0;
    for (int s = 0; s < n; ++s) total += slotSteps(s);
    const bool changes = ui.onChanges() && !made && !would;
    if (changes) {
        const int in = app::rowItems(pj, cur);
        if (in) t.num(in);
        else t.add("NO");
        t.add(in == 1 ? " CHANGE IN SLOT " : " CHANGES IN SLOT ").num(cur + 1);
    } else t.num(n).add(n == 1 ? " SLOT" : " SLOTS").add(GLYPH_DOT).num((int)(total / cap::kStepsPerBar)).add(" BARS");
    if (!made && !changes && soon.empty()) t.add(GLYPH_DOT).add(pj.rowLoop ? "LOOPS" : "PLAYS ONCE");
    if (would) t.add(GLYPH_DOT "NOT DEALT YET");
    else if (live) t.add(ui.taking() ? GLYPH_DOT "RECORDING" : GLYPH_DOT "PLAYING");
    else if (!changes) t.add(GLYPH_DOT "PLAY STARTS AT SLOT ").num(ui.rowPlaySlot() + 1);
    const int told = lineX + cv.text(F::kMono400_16, lineX, 101, t.c_str(), kInk);
    if (!soon.empty()) fitText(cv, kX + kW, 101, kX + kW - told - 24, soon.c_str(), kAmber, Align::Right);
    // on the strip a slot is at least 6 px wide; the changes placed in it are ticks along its foot
    // the roll: as many sheets as fit, wound on to keep the picked one in sight, or the one that plays
    const int rollX = kX - ui.songRoll(n, cur, live ? f.tp.playRow : -1);
    uint32_t at = 0;
    int ev = 0, mv = 0;
    for (int s = 0; s < n; ++s) {
        const app::RowSlot& sl = row[s];
        const Ground& g = pj.grounds[sl.ground];
        const uint32_t steps = slotSteps(s), gl = steps / sl.times;
        const int x0 = kX + (int)((uint64_t)at * kW / total), x1 = kX + (int)((uint64_t)(at + steps) * kW / total);
        const int w = x1 - x0 - 2 > 6 ? x1 - x0 - 2 : 6;   // count-ok: pixels
        const bool on = live && f.tp.playRow == s;
        const app::RowItem it = s == cur && !round ? ui.rowPicked() : app::RowItem{};   // the change picked: its bar is on the sheet, unless the song is in this slot
        const int pick = it.run ? -1 : it.at, run = it.run ? it.at : -1;
        const uint32_t from = pick >= 0 ? pj.rowEvents[pick].step : run >= 0 ? pj.moves.v[run].step : 0, ps = from < steps ? from : 0;
        const int pass = on ? sl.times - f.tp.repLeft : (int)(ps / gl);
        const int step = on && f.tp.shownStep >= 0 ? (int)((uint32_t)f.tp.shownStep % gl) : (int)(ps % gl);
        const bool offered = part && sl.ground == dealt;   // the part not dealt yet: it and the Ground it is made from turn their bars together, with what plays
        const int bar = (offered || (part && !live && sl.ground == madeFrom)) && f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep / kSteps % g.bars : step / kSteps;
        cv.fill(x0, kY, w, kH, on ? kCardStock : kCardLine, 255, 3);
        if (s == cur) cv.stroke(x0 - 2, kY - 2, w + 4, kH + 4, 2, acc, false, 255, 4);
        if (on) {   // where the song is inside the slot
            const uint32_t in = (uint32_t)pass * gl + (uint32_t)step;
            cv.fill(x0 + (int)((uint64_t)(in < steps ? in : steps - 1) * (uint32_t)w / steps), kY, 3, kH, kCardInk);
        }
        if (w >= 26) {   // count-ok: pixels, room for the Ground's two digits
            t.clear();
            t.num(sl.ground + 1);
            const int tw = Canvas::measure(F::kMono400_16, t.c_str());
            if (on) cv.fill(x0 + 3, kY + 1, tw + 6, 18, kCardStock);   // the mark of the place passes behind it
            cv.text(F::kMono400_16, x0 + 6, kY - 1, t.c_str(), on ? kCardInk : kCardStock);
        }
        const int x = rollX + s * kSheetW;
        const bool seen = x < kWidth && x + kSheetW > 0;
        Mutes mutes{};   // the bar on show, as the song's changes leave the lanes; from the step that sounds on, as they are now (a hand may have been there)
        const uint32_t first = ((uint32_t)pass * (gl / kSteps) + (uint32_t)bar) * kSteps;
        int k = app::rowFirst(pj, s);
        const auto upTo = [&](uint32_t to) { for (; k < pj.nRowEvents && pj.rowEvents[k].slot == s && pj.rowEvents[k].step <= to; ++k) own = withChange(own, pj.rowEvents[k]); };
        for (int c = 0; c < kSteps; ++c) {
            upTo(first + (uint32_t)c);
            if (on && c == step % kSteps) own = now;
            mutes.at[c] = own;
        }
        upTo(steps - 1);   // and on to the slot's end, for the next one
        if (seen) drawSheet(cv, pj, sl.ground, x, bar, on ? step % kSteps : -1, f.tp.stepPart, on ? f.track : nullptr, on || (!live && s == cur), mutes, on ? f.energy : g.rest);
        const auto mark = [&](const app::RowEvent& e, uint32_t tick, uint32_t flag) {
            const uint32_t es = e.step;
            if (e.slot != s || es >= steps) return;
            cv.fill(x0 + (int)((uint64_t)es * (uint32_t)w / steps), kY + kH - 7, 3, 7, tick);
            if (seen && (int)(es / kSteps) == pass * (int)(gl / kSteps) + bar)   // and a flag on the sheet, over the step it lands on
                cv.fill(x + kGridX + (int)(es % kSteps) * kColW, kGridY - 6, kColW - 1, 5, flag, 255, 2);
        };
        for (; ev < pj.nRowEvents && pj.rowEvents[ev].slot <= s; ++ev) if (ev != pick) mark(pj.rowEvents[ev], kInk, kWarn);
        for (int i = 0; i < ui.take().count(); ++i) mark(ui.take().at(i), kWarn, kWarn);   // the take's, as they land
        if (pick >= 0) {   // last, over any it shares a step with: ringed on the strip, its column outlined on the sheet
            mark(pj.rowEvents[pick], acc, kCardInk);
            cv.fill(x0 + (int)((uint64_t)ps * (uint32_t)w / steps) - 1, kY + kH, 5, 5, acc, 255, 2);
            if (seen && (int)(ps / kSteps) == pass * (int)(gl / kSteps) + bar) {
                const int cx = x + kGridX + (int)(ps % kSteps) * kColW - 1;
                const core::Landing& what = pj.rowEvents[pick].what;
                if (what.kind == core::LandKind::MuteSet && what.a < cap::kLanes) {   // one lane's: its cell, in its colour
                    cv.fill(cx + 2, kGridY + what.a * kRowH, kColW - 3, kRowH, kPartHex[what.a]);
                    cv.stroke(cx, kGridY + what.a * kRowH - 1, kColW + 1, kRowH + 2, 2, kCardInk);
                }
                cv.stroke(cx, kGridY - 7, kColW + 1, cap::kLanes * kRowH + 9, 2, kCardInk, false, 255, 4);
            }
        }
        if (run >= 0) {   // a knob's: how long it turns on the strip, and its way over the sheet
            const uint32_t to = pj.moves.v[app::rowRunEnd(pj.moves, run) - 1].step;
            const int a = x0 + (int)((uint64_t)ps * (uint32_t)w / steps), b = x0 + (int)((uint64_t)(to < steps ? to : steps - 1) * (uint32_t)w / steps);
            cv.fill(a - 1, kY + kH, b - a + 5, 5, acc, 255, 2);
            if (seen) drawRun(cv, pj, s, run, x, first);
        }
        at += steps;
        if (round || sl.ground == dealt) {
            cv.fill(x0, kY, w, kH, kScreenBg, kFaint, 3);
            if (seen) cv.fill(x, kSheetY, kSheetW - 1, kSheetH, kScreenBg, kFaint);
        }
        uint32_t lanes = 0;   // the lanes with a knob that moves in this slot; past them, the mix's, the effects', the worlds' and ENERGY's
        const auto moves = [&](const app::SongKnob& k) {
            const bool lane = k.kind == app::MoveKind::Sound || k.kind == app::MoveKind::Colour || k.kind == app::MoveKind::Listen || k.kind == app::MoveKind::Slot;
            lanes |= 1u << (lane && k.at < cap::kLanes ? k.at : cap::kLanes);
        };
        for (; mv < pj.moves.n && pj.moves.v[mv].slot <= s; ++mv) moves(app::knobOf(pj.moves.v[mv]));
        ui.takeMoves().each(s, moves);
        if (!seen) continue;
        for (int l = 0; l <= cap::kLanes; ++l)   // a tab on the sheet's edge, by the lane's row of holes
            if (lanes >> l & 1) cv.fill(x + kSheetW - 7, kGridY + l * kRowH + (kRowH - kHole) / 2, 5, l < cap::kLanes ? kHole : 6, l < cap::kLanes ? kPartHex[l] : kCardInk, 255, 2);
        if (s == cur) cv.stroke(x + 1, kSheetY - 2, kSheetW - 3, kSheetH + 4, 4, acc, false, 255, 4);
        t.clear();
        if (offered) t.ch('G').num(madeFrom + 1).add("'S ").add(part);
        else t.add("GROUND ").num(sl.ground + 1);
        cv.text(F::kDisplay600_16, x + 14, kSheetY + 14, t.c_str(), kCardInk, Align::Left, kLs06);
        t.clear();
        if (g.bars > 1) t.add("BAR ").num(bar + 1).ch('/').num(g.bars);
        if (!offered) t.add(g.bars > 1 ? "  x" : "x").num(sl.times);   // (a part's name is long, and it plays once)
        cv.text(F::kMono400_16, x + kSheetW - 14, kSheetY + 13, t.c_str(), kCardInk, Align::Right);
        const char* kit = app::slotKitName(pj, sl.kit);
        const int pitch = kit && sl.times > 8 ? 8 : 16;   // count-ok: pixels, and the times that fit beside a kit's name
        for (int k = 0; k < sl.times; ++k)   // its times over, the ones played inked in
            cv.fill(x + 14 + k * pitch, kSheetY + kSheetH - 25, pitch - 6 < 4 ? 4 : pitch - 6, 6, on && k <= pass ? kCardInk : kThread, 255, 3);   // count-ok: pixels
        if (kit) cv.text(F::kMono400_16, x + kSheetW - 14, kSheetY + kSheetH - 33, kit, kCardInk, Align::Right);
    }
}

}  // namespace gfx::page
