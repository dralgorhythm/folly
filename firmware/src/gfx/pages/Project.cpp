#include "app/Row.h"
#include "app/Starters.h"
#include "gfx/ArtPixel.h"
#include "gfx/pages/Page.h"

namespace gfx::page {

// EXPORT, the last tape on the shelf: a pattern to files
static void drawExport(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const int song = ui.exportSongIndex();
    Text t;
    if (song == app::kRowSong) {   // the song: the row once through
        uint32_t steps = 0;
        for (int s = 0; s < pj.rowLen; ++s) steps += app::rowSlotSteps(pj, s);
        const int bars = (int)(steps / cap::kStepsPerBar);
        cv.text(F::kDisplay700_22, 32, 150, "THE SONG", acc);
        t.num(pj.rowLen).add(pj.rowLen == 1 ? " slot" GLYPH_DOT : " slots" GLYPH_DOT).num(bars).add(bars == 1 ? " bar" : " bars");
    } else {
        const Ground& g = pj.grounds[song];
        t.add("GROUND ").num(song + 1);
        cv.text(F::kDisplay700_22, 32, 150, t.c_str(), acc);
        t.clear();
        t.num(g.bars).add(g.bars == 1 ? " bar" GLYPH_DOT : " bars" GLYPH_DOT).num(app::bpmOf(pj, g)).add(" BPM");
    }
    cv.text(F::kMono400_16, 224, 153, t.c_str(), kInk);
    static const char* const kAbout[kExportKinds] = {"The pattern once through, stereo, 16-bit, 44.1 kHz, effects and all.", "A WAV for each lane that plays. They keep their effects, and line up from the start.",
                                                     "A MIDI file: a track for each lane, with the notes as they play."};
    cv.text(F::kMono400_16, 32, 198, kAbout[ui.exportKind()], kInk);
    cv.text(F::kMono400_16, 32, 226, ui.exportPlace(), kDim);
    if (ui.exporting()) {
        const ExportStatus& e = ui.exportStatus();
        const int w = 896;
        cv.fill(32, 300, w, 22, 0x2c251f, 255, 3);
        cv.fill(32, 300, w * e.percent / 100, 22, acc, 255, 3);
        t.clear();
        if (e.kind == EXPORT_STEMS) t.add("STEM ").num(e.stem).ch('/').num(e.stems).add(GLYPH_DOT);
        t.add(e.kind == EXPORT_MIDI ? "WRITING" : "RENDERING").add(GLYPH_DOT).num(e.percent).add("%");
        cv.text(F::kDisplay700_22, 32, 335, t.c_str(), kInk);
        cv.text(F::kMono400_16, 32, 372, "No sound while it works. STOP gives up.", kDim);
        return;
    }
    cv.text(F::kMono600_18, 32, 300, ui.exportKind() == EXPORT_MIDI ? GLYPH_OK " starts. What plays plays on." : GLYPH_OK " starts. No sound while it works, and " GLYPH_STOP " gives up.", kInk);
    if (ui.exportNote()[0]) cv.text(F::kMono400_16, 32, 340, ui.exportNote(), acc);
}

// MEMORY (PROJECT): a shelf of tapes. The one under the cursor is out of the shelf, big: its label carries what it is (the demo, a new
// song, a card slot), its name and its line; its reels turn while it is the loaded one and the transport runs. Under it the shelf: one spine
// per place (DEMO, a new song from each Starter, the card's slots), a used slot in its own colour, an empty one an outline, the cursor's pulled up.
static uint32_t tapeColour(int i, const char* name) {
    if (i == kDemoRow) return kPartHex[1];
    if (i < 0) return 0xddb24a;   // a Starter's gold, as its card
    uint32_t h = 2166136261u;
    for (const char* p = name; p && *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
    return kPartHex[h % kSounds];
}

static void drawReel(Canvas& cv, int cx, int cy, int r, int turn) {
    art::disc(cv, cx, cy, r, 0x5a4232);                      // the tape wound on it
    art::disc(cv, cx, cy, r * 11 / 20, kCardStock);          // the hub
    art::disc(cv, cx, cy, r / 4, kCardInk);
    static constexpr int8_t kDx[4] = {0, 6, 0, -6}, kDy[4] = {-6, 0, 6, 0};   // count-ok: a quarter turn a mark
    const int k = turn < 0 ? 0 : turn & 3;
    cv.fill(cx + kDx[k] * r / 18 - 2, cy + kDy[k] * r / 18 - 2, 4, 4, kCardInk);
}

static void drawTape(Canvas& cv, int x, int y, int w, int h, uint32_t col, const char* kind, const char* name, const char* line, uint32_t lineC,
                     bool empty, int turn) {
    cv.fill(x + 5, y + 6, w, h, 0x000000, 110, 12);                       // its shadow
    cv.fill(x, y, w, h, empty ? 0x221c17 : kCardInk, 255, 12);             // the shell
    cv.stroke(x, y, w, h, 2, 0x0b0907, false, 255, 12);
    for (int k = 0; k < 4; ++k) cv.fill(x + (k & 1 ? w - 14 : 8) , y + (k & 2 ? h - 14 : 8), 6, 6, 0x4a3d30, 255, 3);   // count-ok: four screws
    const int lx = x + 18, lw = w - 36, ly = y + 16, lh = h - 84;
    if (empty) {
        cv.stroke(lx, ly, lw, lh, 2, kOffText, true, 255, 4);
        cv.text(F::kDisplay600_16, lx + lw / 2, ly + lh / 2 - 10, name, kOffText, Align::Center, kLs06);
    } else {
        cv.fill(lx, ly, lw, lh, kCardStock, 255, 4);                        // the label
        cv.fill(lx, ly, lw, 26, col, 255, 4);                               // its band
        cv.fill(lx, ly + 22, lw, 4, col);
        cv.text(F::kDisplay600_16, lx + 12, ly + 4, kind, kCardInk, Align::Left, kLs06);
        cv.text(F::kDisplay700_22, lx + lw / 2, ly + 34, name, kCardInk, Align::Center, kLs02);
        if (line && *line) wrapText(cv, F::kMono400_16, lx + 14, ly + 64, lw - 28, 18, 2, line, lineC, Align::Center);
    }
    const int wy = y + h - 58, ww = w / 2, wx = x + (w - ww) / 2;          // the window and its reels
    cv.fill(wx, wy, ww, 44, 0x0b0907, 255, 20);
    if (!empty) cv.fill(wx + 40, wy + 30, ww - 80, 6, 0x3a2a1e);           // the tape between them
    drawReel(cv, wx + 30, wy + 22, 18, turn);
    drawReel(cv, wx + ww - 30, wy + 22, 18, turn < 0 ? turn : turn + 1);
}

void drawProject(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.projSub() == 2) { drawExport(cv, ui, acc); return; }
    cv.text(F::kDisplay600_16, 32, 102, "PROJECTS", kDim, Align::Left, kLs04);
    const Run runs[] = {{&F::kMono400_16, "ROW picks a project" GLYPH_DOT, kInk, 0}, {&F::kMono600_18, GLYPH_OK, kInk, 0}, {&F::kMono400_16, " loads" GLYPH_DOT, kInk, 0},
                         {&F::kMono600_18, GLYPH_SHIFT " + " GLYPH_OK, kInk, 0}, {&F::kMono400_16, " saves" GLYPH_DOT, kInk, 0},
                         {&F::kMono600_18, GLYPH_RING, kInk, 0}, {&F::kMono400_16, " deletes", kInk, 0}};
    drawRuns(cv, 224, 101, 704, 22, runs, int(sizeof(runs) / sizeof(runs[0])));
    // what a place is: its kind, its name, its line, its colour, and whether it holds anything
    struct Place { Str<16> kind; Str<24> name; Text line; uint32_t col, lineC = kCardLine; bool has = true; };
    auto placeOf = [&](int i, Place& p) {
        if (i < 0) {
            p.name.add(factoryProjectName(i - kDemoRow));
            if (i == kDemoRow) {
                p.kind.add("DEMO");
                p.line.add("four Grounds, made to be played");
            } else {   // a Starter, and its card's plain line
                p.kind.add("NEW SONG ").num(i - kNewRow + 1);
                if (const CardDef* c = cardById(kStarters[i - kNewRow].card)) p.line.add(c->plain);
            }
        } else {
            SlotInfo si;
            p.has = ui.slotInfo(i, si);
            p.kind.add("SLOT ").num(i + 1);
            if (p.has) {
                p.name.add(ui.rowLoaded(i) ? ui.project().name : si.name);   // (the loaded song's as it is being typed)
                p.line.num(si.usedPatterns).add(si.usedPatterns == 1 ? " pattern" : " patterns").add(GLYPH_DOT).num(si.bpm).add(" BPM");
            } else {
                p.name.add("EMPTY");
            }
            if (ui.deleteAsked() == i) { p.line.clear(); p.line.add(GLYPH_RING " again deletes this project"); p.lineC = kWarn; }
        }
        p.col = tapeColour(i, p.name.c_str());
    };
    const int sel = ui.slot();
    Place cur;
    placeOf(sel, cur);
    const bool loaded = ui.rowLoaded(sel);
    constexpr int kTapeW = 460, kTapeH = 192, kTapeX = (kWidth - kTapeW) / 2, kTapeY = 132;
    drawTape(cv, kTapeX, kTapeY, kTapeW, kTapeH, cur.col, cur.kind.c_str(), cur.name.c_str(), cur.line.c_str(), cur.lineC, !cur.has,
             loaded && f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep / 2 : -1);
    if (ui.nameCursor() >= 0 && cur.has) {   // the place CHARACTER turns: a bar under it, past the name's end too
        Str<24> upTo;
        for (int k = 0; k < ui.nameCursor(); ++k) upTo.ch(k < cur.name.size() ? cur.name.c_str()[k] : ' ');
        const char at[2] = {ui.nameCursor() < cur.name.size() ? cur.name.c_str()[ui.nameCursor()] : 'M', 0};
        const int w = Canvas::measure(F::kDisplay700_22, cur.name.c_str(), kLs02), x = kTapeX + kTapeW / 2 - w / 2 + Canvas::measure(F::kDisplay700_22, upTo.c_str(), kLs02);
        cv.fill(x, kTapeY + 74, Canvas::measure(F::kDisplay700_22, at[0] == ' ' ? "M" : at, 0), 3, kCardInk);
    }
    if (loaded) {
        const char* tag = ui.unsaved() ? "LOADED" GLYPH_DOT "NOT SAVED" : "LOADED";
        const int tw = Canvas::measure(F::kDisplay600_16, tag, kLs06) + 20;
        cv.fill(kTapeX + kTapeW - tw + 10, kTapeY - 10, tw, 26, ui.unsaved() ? kWarn : kGood, 255, 3);
        cv.text(F::kDisplay600_16, kTapeX + kTapeW - tw / 2 + 10, kTapeY - 8, tag, kDark, Align::Center, kLs06);
    }
    // the shelf
    const int total = -kDemoRow + kCardSlots;
    constexpr int kShelfX = 40, kShelfW = kWidth - 2 * kShelfX, kSpineY = 366, kSpineH = 56, kDemoGap = 36, kGroupGap = 24;   // (kDemoGap: DEMO's name fits over its one spine)
    const int pitch = (kShelfW - kDemoGap - kGroupGap) / total, sw = pitch - 4;
    cv.fill(kShelfX - 8, kSpineY + kSpineH, kShelfW + 16, 4, 0x3a2a1e);   // the shelf's board
    for (int j = 0; j < total; ++j) {
        const int i = j + kDemoRow;
        const int x = kShelfX + j * pitch + (i >= kNewRow ? kDemoGap : 0) + (i >= 0 ? kGroupGap : 0);
        const bool on = i == sel;
        const int y = on ? kSpineY - 16 : kSpineY;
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
            cv.fill(x, y, sw, kSpineH, c, on ? 255 : 190, 2);
            cv.fill(x + 3, y + 8, sw - 6, 12, kCardStock, on ? 255 : 170, 1);   // the spine's label
        } else {
            cv.stroke(x, y, sw, kSpineH, 1, kOffText, true, 200, 2);
        }
        if (on) cv.stroke(x - 3, y - 3, sw + 6, kSpineH + 6, 2, kInk, false, 255, 4);
        if (ui.loadedSlot() == i) cv.fill(x + sw / 2 - 3, kSpineY + kSpineH + 8, 6, 6, kGood, 255, 3);
        // the shelf's three parts, each named over its first spine; the one the row is in is lit
        const char* part = i == kDemoRow ? "DEMO" : i == kNewRow ? "NEW SONG" : i == 0 ? "YOURS" : nullptr;
        const bool here = i == kDemoRow ? sel == kDemoRow : i < 0 ? sel < 0 && sel != kDemoRow : sel >= 0;
        if (part) cv.text(F::kDisplay600_16, x, kSpineY - 36, part, here ? kInk : kDim, Align::Left, kLs04);
    }
}

}  // namespace gfx::page
