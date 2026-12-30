#include "app/LaneTrack.h"
#include "app/Row.h"
#include "app/Starters.h"
#include "app/Theory.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Shapes.h"
#include "worlds/World.h"

namespace gfx::page {

// EXPORT: a Ground, or the song, to files, drawn as they will hold it, a column per step (or per few).
namespace {

struct ExportCols {
    static constexpr int kMost = 64;
    int n = 0;
    // a bit per lane that sounds in it, and per lane that plays by itself somewhere in it
    uint32_t lanes = 0, itself = 0;
    uint16_t hit[kMost] = {};   // a bit per lane that has a step there
};
static_assert(cap::kLanes <= 16, "a column's lanes fit its bits");

ExportCols exportCols(const Project& pj, int song) {
    ExportCols c;
    const bool row = song == app::kRowSong;
    const int slots = row ? pj.rowLen : 1;
    auto stepsOf = [&](int s) {
        return row ? app::rowSlotSteps(pj, s) : (uint32_t)pj.grounds[song].bars * cap::kStepsPerBar;
    };
    uint32_t total = 0, at = 0;
    for (int s = 0; s < slots; ++s) total += stepsOf(s);
    if (!total) return c;
    c.n = total < (uint32_t)ExportCols::kMost ? (int)total : ExportCols::kMost;
    for (int s = 0; s < slots; ++s) {
        const Ground& g = pj.grounds[row ? pj.row[s].ground : song];
        const uint32_t steps = stepsOf(s);
        for (int li = 0; li < cap::kLanes; ++li) {
            if (!lanePlaysOn(pj, g, li) || pj.sounds[li].mute) continue;
            c.lanes |= 1u << li;
            if (playsByItself(g.lanes[li])) {
                c.itself |= 1u << li;
                continue;
            }
            const int len = g.lanes[li].len ? g.lanes[li].len : 1;
            const bool smp = samplerOf(pj, li);
            for (uint32_t i = 0; i < steps; ++i)
                if (stepView(g, li, (int)(i % (uint32_t)len), false, smp).on)
                    if (const uint32_t x = (uint32_t)((uint64_t)(at + i) * (uint32_t)c.n / total);
                        x < (uint32_t)ExportCols::kMost)
                        c.hit[x] |= (uint16_t)(1u << li);
        }
        at += steps;
    }
    return c;
}

constexpr int kExX = 32, kExW = 896, kExY = 140, kExH = 220;

// `done`: thousandths of the whole (all of it when no export runs).
void drawExportCols(Canvas& cv, const ExportCols& c, int kind, int done) {
    constexpr uint32_t kBand = kStepOff;
    constexpr int kWait = 70, kGap = 2;   // kWait: the alpha of what waits to be written
    int lanes = 0;
    for (int li = 0; li < cap::kLanes; ++li) lanes += c.lanes >> li & 1;
    const bool midi = kind == EXPORT_MIDI, stems = kind == EXPORT_STEMS;
    const int mid = kExY + kExH / 2;
    if (!stems) cv.fill(kExX, kExY, kExW, kExH, midi ? kCardStock : kBand, 255, 4);
    if (midi)
        for (int x = kExX + 10; x < kExX + kExW - 10; x += 28) {
            cv.fill(x, kExY + 5, 6, 6, kScreenBg, 255, 3);
            cv.fill(x, kExY + kExH - 11, 6, 6, kScreenBg, 255, 3);
        }
    if (!lanes) return;
    auto colX = [&](int i) { return kExX + 8 + i * (kExW - 16) / c.n; };
    if (!stems && !midi) {   // the mix
        cv.fill(kExX + 8, mid, kExW - 16, 1, kTabLine);
        const int unit = (kExH - 16) / lanes / 2;
        for (int i = 0; i < c.n; ++i) {
            const int x = colX(i), w = colX(i + 1) - x - kGap, a = i * 1000 < done * c.n ? 255 : kWait;
            int k = 0;
            for (int li = 0; li < cap::kLanes; ++li) k += c.hit[i] >> li & 1;
            for (int li = 0; li < cap::kLanes; ++li)
                if (c.hit[i] >> li & 1) {
                    cv.fill(x, mid - k * unit, w, 2 * k * unit, kBand, 255, 2);
                    cv.fill(x, mid - k * unit, w, 2 * k * unit, kPartHex[li], a, 2);
                    --k;
                }
        }
    }
    const int rowH = midi ? (kExH - 36) / lanes : kExH / lanes, top = midi ? kExY + 18 : kExY;
    int r = 0;
    for (int li = 0; li < cap::kLanes; ++li) {
        if (!(c.lanes >> li & 1)) continue;
        const int y = top + r * rowH, my = y + rowH / 2;
        const int mine = stems ? done * lanes - r * 1000 : done;
        ++r;
        if (stems) cv.fill(kExX, y, kExW, rowH - 3, kBand, 255, 3);
        if (c.itself >> li & 1)
            art::dots(cv, kExX + 10, my, kExX + kExW - 12, my, 12, kPartHex[li], mine > 0 ? 255 : kWait);
        if (!stems && !midi) continue;
        const int h = midi ? (rowH - 4 < 12 ? rowH - 4 : 12) : (rowH - 9 < 48 ? rowH - 9 : 48);
        for (int i = 0; i < c.n; ++i) {
            if (!(c.hit[i] >> li & 1)) continue;
            const int x = colX(i), w = colX(i + 1) - x - kGap;
            cv.fill(x, my - (h + (stems ? 3 : 0)) / 2, w, h, kPartHex[li], i * 1000 < mine * c.n ? 255 : kWait,
                    midi ? 4 : 2);
        }
    }
}

}   // namespace

static void drawExport(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const int song = ui.exportSongIndex(), kind = ui.exportKind();
    Text t;
    if (kind == app::EXPORT_PACK) cv.text(F::kDisplay700_22, kExX, 99, pj.name[0] ? pj.name : "THE SONG", acc);
    else if (song == app::kRowSong) {
        uint32_t steps = 0;
        for (int s = 0; s < pj.rowLen; ++s) steps += app::rowSlotSteps(pj, s);
        const int bars = (int)(steps / cap::kStepsPerBar);
        cv.text(F::kDisplay700_22, kExX, 99, "THE SONG", acc);
        t.num(pj.rowLen)
            .add(pj.rowLen == 1 ? " slot" GLYPH_DOT : " slots" GLYPH_DOT)
            .num(bars)
            .add(bars == 1 ? " bar" : " bars");
    } else {
        const Ground& g = pj.grounds[song];
        t.add("GROUND ").num(song + 1);
        cv.text(F::kDisplay700_22, kExX, 99, t.c_str(), acc);
        t.clear();
        t.num(g.bars).add(g.bars == 1 ? " bar" GLYPH_DOT : " bars" GLYPH_DOT).num(app::bpmOf(pj, g)).add(" BPM");
        if (!pj.rowLen) t.add(GLYPH_DOT "SONG page empty");
    }
    cv.text(F::kMono400_16, 224, 102, t.c_str(), kInk);
    static const char* const kAbout[kExportKinds] = {
        "one stereo WAV, effects and all", "a WAV per lane, with its effects", "a MIDI file, a track per lane",
        "the song and its samples, to give away"};
    cv.text(F::kMono400_16, kExX + kExW, 102, kAbout[kind], kDim, Align::Right);
    const ExportCols c = exportCols(pj, song);
    if (ui.exporting()) {
        const ExportStatus& e = ui.exportStatus();
        drawExportCols(cv, c, e.kind, e.percent * 10);
        t.clear();
        if (e.kind == EXPORT_STEMS && e.stems) t.add("STEM ").num(e.stem).ch('/').num(e.stems).add(GLYPH_DOT);
        t.add(exportsBeside(e.kind) ? "WRITING" : "RENDERING").add(GLYPH_DOT).num(e.percent).add("%");
        cv.text(F::kDisplay700_22, kExX, 374, t.c_str(), kInk);
        cv.text(F::kMono400_16, kExX, 408,
                exportsBeside(e.kind) ? GLYPH_STOP " gives up." : "No sound while it works. " GLYPH_STOP " gives up.",
                kDim);
        return;
    }
    drawExportCols(cv, c, kind, 1000);
    cv.text(F::kMono600_18, kExX, 374,
            exportsBeside(kind) ? GLYPH_OK " starts. What plays plays on."
                                : GLYPH_OK " starts. No sound while it works, and " GLYPH_STOP " gives up.",
            kInk);
    const char* const note = ui.exportNote();
    cv.text(F::kMono400_16, kExX, 408,
            note[0]                   ? note
                : kind == EXPORT_PACK ? "It goes to Sample, in a folder with the song's name. FILES opens it."
                                      : ui.exportPlace(),
            note[0] ? acc : kDim);
}

// MEMORY (PROJECT): a shelf of tapes: DEMO, a new song from each Starter, an empty one, the card's slots.
static uint32_t tapeColour(int i, const char* name) {
    if (i == kDemoRow) return kPartHex[1];
    if (i < 0) return 0xddb24a;
    uint32_t h = 2166136261u;
    for (const char* p = name; p && *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
    return kPartHex[h % kSounds];
}

// r: how much tape is wound on it; turn: in rounds
static void drawReel(Canvas& cv, int cx, int cy, int r, float turn) {
    art::disc(cv, cx, cy, r, 0x5a4232);
    art::disc(cv, cx, cy, 10, kCardStock);
    art::disc(cv, cx, cy, 4, kCardInk);
    for (int k = 0; k < 3; ++k) {
        const float at = 6.2831853f * (turn + (float)k / 3.0f), out = 7.0f;
        cv.fill(cx + scenes::nearest(out * sinf(at)) - 2, cy - scenes::nearest(out * cosf(at)) - 2, 4, 4, kCardInk);
    }
}

constexpr int kWound = 20, kGoesOver = 8;   // a full reel, and what it gives the other over the Ground's bars
static void drawTape(Canvas& cv, int x, int y, int w, int h, uint32_t col, const char* kind, const char* name,
                     const char* line, uint32_t lineC,
                     // over: the pixels of tape gone from the left reel to the right one
                     bool empty, float turn, int over) {
    cv.fill(x + 5, y + 6, w, h, 0x000000, 110, 12);
    cv.fill(x, y, w, h, empty ? 0x221c17 : kCardInk, 255, 12);
    cv.stroke(x, y, w, h, 2, 0x0b0907, false, 255, 12);
    for (int k = 0; k < 4; ++k) cv.fill(x + (k & 1 ? w - 14 : 8), y + (k & 2 ? h - 14 : 8), 6, 6, 0x4a3d30, 255, 3);
    const int lx = x + 18, lw = w - 36, ly = y + 16, lh = h - 84;
    if (empty) {
        cv.stroke(lx, ly, lw, lh, 2, kOffText, true, 255, 4);
        cv.text(F::kDisplay600_16, lx + lw / 2, ly + lh / 2 - 10, name, kOffText, Align::Center, kLs06);
    } else {
        cv.fill(lx, ly, lw, lh, kCardStock, 255, 4);
        cv.fill(lx, ly, lw, 26, col, 255, 4);
        cv.fill(lx, ly + 22, lw, 4, col);
        cv.text(F::kDisplay600_16, lx + 12, ly + 4, kind, kCardInk, Align::Left, kLs06);
        cv.text(F::kDisplay700_22, lx + lw / 2, ly + 34, name, kCardInk, Align::Center, kLs02);
        if (line && *line) wrapText(cv, F::kMono400_16, lx + 14, ly + 64, lw - 28, 18, 2, line, lineC, Align::Center);
    }
    const int wy = y + h - 58, ww = w / 2, wx = x + (w - ww) / 2;
    cv.fill(wx, wy, ww, 44, 0x0b0907, 255, 20);
    if (!empty) cv.fill(wx + 40, wy + 30, ww - 80, 6, 0x3a2a1e);
    drawReel(cv, wx + 30, wy + 22, kWound - over, turn);
    drawReel(cv, wx + ww - 30, wy + 22, kWound - kGoesOver + over, turn + 0.17f);
}

void drawProject(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.projSub() == 2) {
        drawExport(cv, ui, acc);
        return;
    }
    static const char* const kOwn[] = {"ROW picks a project" GLYPH_DOT,
                                       GLYPH_OK,
                                       " loads" GLYPH_DOT,
                                       GLYPH_SHIFT " + " GLYPH_OK,
                                       " saves" GLYPH_DOT,
                                       "C + " GLYPH_OK,
                                       " copies" GLYPH_DOT,
                                       GLYPH_RING " + " GLYPH_OK,
                                       " deletes"};
    static const char* const kOver[] = {"", GLYPH_SHIFT " + " GLYPH_OK,
                                        " saves over it" GLYPH_DOT "on an empty row it keeps both"};
    const bool over = ui.unsaved() && ui.slot() >= 0 && ui.rowLoaded(ui.slot());
    const int nRuns = over ? 3 : ui.slot() < 0 ? 7 : 9;
    Run runs[9];
    for (int i = 0; i < nRuns; ++i)
        runs[i] = {i & 1 ? &F::kMono600_18 : &F::kMono400_16, (over ? kOver : kOwn)[i], kInk, 0};
    if (ui.slot() < 0) {   // the firmware's own can't be copied or deleted
        runs[5].s = GLYPH_KNOB " + ROW";
        runs[6].s = ui.slot() == kDemoRow ? " skips ahead" : " skips to yours";
    }
    drawRuns(cv, 32, 101, 896, 22, runs, nRuns);
    struct Place {
        Str<16> kind;
        Str<24> name;
        Text line;
        uint32_t col, lineC = kCardLine;
        bool has = true, left = false;
        app::SongTold told;
    };
    auto placeOf = [&](int i, Place& p) {
        if (i < 0) {
            p.name.add(factoryProjectName(i - kDemoRow));
            if (i == kDemoRow) {
                p.kind.add("DEMO");
                p.line.add("four Grounds, made to be played");
            } else if (i == kEmptyRow) {
                p.kind.add("EMPTY SONG");
                p.line.add("ten sounds and no notes");
            } else {
                const PackPlace at = packOf(i - kNewRow);
                p.kind.add(kStarterPacks[at.pack].name).ch(' ').num(i - kNewRow - at.first + 1).ch('/').num(at.count);
                if (const CardDef* c = deckCard(kStarters[i - kNewRow].card)) p.line.add(c->plain);
            }
        } else {
            SlotInfo si;
            p.has = ui.slotInfo(i, si);
            p.left = p.has && si.left;
            const SlotInfo* const before = i == ui.slot() ? ui.saveBefore() : nullptr;
            if (before) si = *before;
            else if (p.has) p.told = si.told;
            p.kind.add("SLOT ").num(i + 1);
            if (p.has) {
                p.name.add(ui.rowLoaded(i) && !before ? ui.project().name : si.name);
                p.line.num(si.usedPatterns)
                    .add(si.usedPatterns == 1 ? " Ground" : " Grounds")
                    .add(GLYPH_DOT)
                    .num(si.bpm)
                    .add(" BPM");
                if (p.told.scale)
                    p.line.add(GLYPH_DOT)
                        .add(app::spelt(p.told.key, p.told.key, p.told.scale))
                        .ch(' ')
                        .add(app::kScales[p.told.scale].name);
            } else {
                p.name.add("EMPTY");
            }
            if (ui.deleteAsked() == i) {
                p.line.clear();
                p.line.add(GLYPH_RING GLYPH_OK " again deletes this song");
                p.lineC = kWarn;
            }
        }
        p.col = tapeColour(i, p.name.c_str());
    };
    const int sel = ui.slot();
    Place cur;
    placeOf(sel, cur);
    const bool loaded = ui.rowLoaded(sel);
    constexpr int kTurnSteps = 8;
    constexpr int kTapeW = 460, kTapeH = 192, kTapeX = (kWidth - kTapeW) / 2, kTapeY = 134;
    const float back = f.tp.playing && f.tp.shownPass ? 1.0f : 0.0f;
    drawTape(cv, kTapeX, kTapeY, kTapeW, kTapeH, cur.col, cur.kind.c_str(), cur.name.c_str(), cur.line.c_str(),
             cur.lineC, !cur.has, loaded ? fabsf(back - f.tp.through(kTurnSteps)) : 0.0f,
             loaded ? scenes::nearest((float)kGoesOver * fabsf(back - f.tp.through(f.tp.groundSteps))) : 0);
    if (cur.told.known) {   // the lanes that play in it, and its first World
        constexpr int kLamp = 10, kPitch = 19, kEdge = 20, kLampY = kTapeY + kTapeH - 41, kSide = cap::kLanes / 2;
        for (int l = 0; l < cap::kLanes; ++l) {   // half each side of the reels
            const int x = l < kSide ? kEdge + l * kPitch : kTapeW - kEdge - kLamp - (cap::kLanes - 1 - l) * kPitch;
            cv.fill(kTapeX + x, kLampY, kLamp, kLamp, cur.told.lanes >> l & 1 ? kPartHex[l] : 0x4a3d30, 255, kLamp / 2);
        }
        const worlds::WorldDesc* const w = worlds::find(cur.told.world);
        if (w && ui.deleteAsked() != sel) {
            Text t;
            t.add(w->name);
            if (cur.told.worlds > 1) t.add(" +").num(cur.told.worlds - 1);
            cv.text(F::kMono400_16, kTapeX + kTapeW / 2, kTapeY + 98, t.c_str(), kCardLine, Align::Center);
        }
    }
    if (ui.nameCursor() >= 0 && cur.has) {
        Str<24> upTo;
        for (int k = 0; k < ui.nameCursor(); ++k) upTo.ch(k < cur.name.size() ? cur.name.c_str()[k] : ' ');
        const char at[2] = {ui.nameCursor() < cur.name.size() ? cur.name.c_str()[ui.nameCursor()] : 'M', 0};
        const int w = Canvas::measure(F::kDisplay700_22, cur.name.c_str(), kLs02),
                  x = kTapeX + kTapeW / 2 - w / 2 + Canvas::measure(F::kDisplay700_22, upTo.c_str(), kLs02);
        cv.fill(x, kTapeY + 78, Canvas::measure(F::kDisplay700_22, at[0] == ' ' ? "M" : at, 0), 3, kCardInk);
    }
    const auto sticker = [&](int x, bool endsThere, const char* s, bool warn) {
        const int w = Canvas::measure(F::kDisplay600_16, s, kLs06) + 20;
        if (endsThere) x -= w;
        cv.fill(x, kTapeY - 6, w, 26, warn ? kWarn : kGood, 255, 3);
        cv.text(F::kDisplay600_16, x + w - w / 2, kTapeY - 4, s, kDark, Align::Center, kLs06);
    };
    // a song left with changes: the next load brings it with them, and the one after as it was saved
    if (ui.saveBefore()) sticker(kTapeX + kTapeW + 10, true, "LAST SAVE", false);
    else if (loaded || cur.left) {
        const bool warn = !loaded || ui.unsaved();
        const char* tag = !loaded ? "NOT SAVED"
            : ui.unsaved()        ? "LOADED" GLYPH_DOT "NOT SAVED"
            : cur.left            ? "LOADED" GLYPH_DOT "AS SAVED"
                                  : "LOADED";
        sticker(kTapeX + kTapeW + 10, true, tag, warn);
    }
    if (cur.told.missing) {
        Text t;
        t.num(cur.told.missing).add(cur.told.missing == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING");
        sticker(kTapeX - 10, false, t.c_str(), true);
    }
    const int total = -kDemoRow + kCardSlots;
    // kDemoGap: DEMO's name fits over its one spine
    constexpr int kShelfX = 40, kShelfW = kWidth - 2 * kShelfX, kSpineY = 372, kSpineH = 52, kDemoGap = 46,
                  kGroupGap = 24, kPackGap = 8;
    const int pitch = (kShelfW - kDemoGap - kGroupGap - kStarterPackCount * kPackGap) / total, sw = pitch - 4;
    // a row that is no Starter: before them, or after
    const auto packAt = [](int i) {
        return i < kNewRow ? -1 : i < 0 ? packOf(i - kNewRow).pack : (int)kStarterPackCount;
    };
    const int selPack = packAt(sel);
    cv.fill(kShelfX - 8, kSpineY + kSpineH, kShelfW + 16, 4, 0x3a2a1e);
    for (int j = 0; j < total; ++j) {
        const int i = j + kDemoRow;
        const int pack = packAt(i);
        const int x = kShelfX + j * pitch + (i >= kEmptyRow ? kDemoGap : 0) + (i >= 0 ? kGroupGap : 0) +
            (pack < kStarterPackCount ? pack + 1 : pack) * kPackGap;
        const bool starter = pack >= 0 && pack < kStarterPackCount, lit = i == sel || (starter && pack == selPack);
        const bool on = i == sel;
        const int y = on ? kSpineY - 10 : kSpineY;
        bool has = true;
        uint32_t c;
        if (i >= 0) {
            SlotInfo si;
            has = ui.slotInfo(i, si);
            c = tapeColour(i, has ? si.name : nullptr);
        } else {
            c = tapeColour(i, nullptr);
        }
        if (has) {
            cv.fill(x, y, sw, kSpineH, c, lit ? 255 : starter ? 130 : 190, 2);
            cv.fill(x + 3, y + 8, sw - 6, 12, kCardStock, lit ? 255 : starter ? 120 : 170, 1);
        } else {
            cv.stroke(x, y, sw, kSpineH, 1, kOffText, true, 200, 2);
        }
        if (on) cv.stroke(x - 3, y - 3, sw + 6, kSpineH + 6, 2, kInk, false, 255, 4);
        if (ui.loadedSlot() == i) cv.fill(x + sw / 2 - 3, kSpineY + kSpineH + 8, 6, 6, kGood, 255, 3);
        const char* part = i == kDemoRow ? "DEMO" : i == kEmptyRow ? "NEW SONG" : i == 0 ? "YOURS" : nullptr;
        const bool here = i == kDemoRow ? sel == kDemoRow : i < 0 ? sel < 0 && sel != kDemoRow : sel >= 0;
        if (i == kEmptyRow && selPack >= 0 && selPack < kStarterPackCount) {
            Text t;
            t.add(part).add(GLYPH_DOT).add(kStarterPacks[selPack].name);
            cv.text(F::kDisplay600_16, x, kSpineY - 41, t.c_str(), kInk, Align::Left, kLs04);
        } else if (part) cv.text(F::kDisplay600_16, x, kSpineY - 41, part, here ? kInk : kDim, Align::Left, kLs04);
    }
    cv.text(F::kDisplay600_16, kShelfX + kShelfW, kSpineY - 41, "EXPORT", kDim, Align::Right, kLs04);
}

}   // namespace gfx::page
