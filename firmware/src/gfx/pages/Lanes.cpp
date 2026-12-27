// LANES (nine dots and the information key): the house from close by. Each lane is a window in its wall; a wire comes in from the left where MIDI IN
// plays it, and one goes out to the right where it plays another machine. So what is not cabled has no wire, a lane that only plays the other machine
// has its shutters closed, and a note is seen to come in, light the window and go out. The knobs are the lane's on screen.
#include "app/MidiMap.h"
#include "app/Wires.h"
#include "gfx/pages/Page.h"

namespace gfx::page {
namespace {

constexpr int kRowTop = 96, kRowH = 34, kWallX = 336, kWallW = 288, kWindowX = 354, kEdge = 104;   // (clear of the poles)
constexpr int kLowRow = 7;   // the first of the lanes in front of the horizon
constexpr int kWireLen = 70, kInX = kEdge + 60, kOutX = kWallX + kWallW + kWireLen + 10, kOutAs = kOutX + 60, kInWire = kWallX - kWireLen, kOutWire = kWallX + kWallW;
constexpr uint32_t kIdleWire = 0xb8b2cc, kQuiet = 0xb8a890, kWallColour = 0x3a2844, kCourse = 0x2c2038, kMoonEdge = 0x6a6290, kFrame = 0x0e1028, kPane = 0x1c1830, kChosen = 0x4a4078;

// A wire that hangs a little, from the wall's insulator outward
void wire(Canvas& cv, int x, int cy, uint32_t colour, bool runs, bool out) {   // `runs`: a note is on it now
    const uint32_t c = runs ? colour : kIdleWire;
    const int alpha = runs ? 255 : 120;
    constexpr int kPieces = 10, kPart = kWireLen / kPieces;
    for (int i = 0; i < kPieces; ++i) {
        const int d = 2 * i + 1 - kPieces, sag = 4 - 4 * d * d / (kPieces * kPieces);
        cv.fill(x + i * kPart, cy - 2 + sag, kPart, 3, c, alpha);
    }
    cv.fill(out ? x : x + kWireLen - 6, cy - 5, 6, 10, c, alpha);
}

void window(Canvas& cv, int y, uint32_t colour, int glow, bool shut) {
    constexpr int kW = 54, kLeaf = 25, kH = kRowH - 12;
    cv.fill(kWindowX - 3, y + 1, kW + 6, kH + 6, kFrame);
    cv.fill(kWindowX, y + 4, kW, kH, kPane);
    if (glow) cv.fill(kWindowX, y + 4, kW, kH, colour, glow);
    for (int leaf = 0; shut && leaf < 2; ++leaf) {   // count-ok: a pair of shutters
        const int x = kWindowX + leaf * (kW - kLeaf);
        cv.fill(x, y + 4, kLeaf, kH, kShutter);
        for (int q = y + 8; q < y + kH; q += 6) cv.fill(x + 3, q, kLeaf - 6, 2, kSlat);
    }
    if (!shut) cv.fill(kWindowX + kLeaf, y + 4, 4, kH, kFrame);
    cv.fill(kWindowX - 6, y + kH + 6, kW + 12, 3, colour);
}

}  // namespace

void drawLanes(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const app::Transport& tp = ui.transport();
    const bool toScreen = tp.wires.get(app::Wire::KeysPlay) == 0, notesOut = tp.wires.sends() & app::wires::kNotes;
    const Ui::Heard heard = ui.heard();

    cv.fill(kWallX, 0, kWallW, kHeight, kWallColour);
    cv.fill(kWallX, 0, 3, kHeight, kMoonEdge);
    cv.fill(kWallX + kWallW - 6, 0, 6, kHeight, kCourse);
    for (int y = kRowTop - 24; y < kHeight; y += kRowH) cv.fill(kWallX + 3, y, kWallW - 9, 3, kCourse);

    const int head = kRowTop - 24;
    cv.text(F::kDisplay600_16, kEdge, head, "MIDI IN", kInk, Align::Left, kLs04);
    cv.text(F::kDisplay600_16, kOutX, head, "MIDI OUT", kInk, Align::Left, kLs04);
    if (!notesOut) cv.text(F::kMono400_16, kOutX, kRowTop + 6, "SENDS HAS NO NOTES", kQuiet);
    Text t;
    if (tp.midiLoops) t.add("OUT is cabled into IN");
    else if (!heard.ch) t.add("nothing heard yet");
    else {
        if (heard.lane >= 0) t.add("heard ");
        noteName(t, heard.note, pj);
        t.add(", channel ").num(heard.ch);
        if (heard.lane < 0) t.add(": no lane");
    }
    cv.text(F::kMono400_16, kWallX + kWallW / 2, head, t.c_str(), heard.fresh ? kInk : kQuiet, Align::Center);

    for (int l = 0; l < kLanes; ++l) {
        const Sound& s = pj.sounds[l];
        const int y = kRowTop + l * kRowH, cy = y + kRowH / 2, ty = cy - 11;
        const bool me = l == ui.sel(), shared = app::lanesOnChannel(pj, s.midiCh) > 1;
        const uint32_t colour = kPartHex[l];
        const Font& font = F::kMono400_16;
        if (me) {
            cv.fill(0, y, kWidth, kRowH - 1, kChosen, 150);
            cv.fill(0, y, 5, kRowH - 1, colour);
        }

        const uint32_t quiet = l < kLowRow ? kQuiet : kCellText;   // (the sky is bright down there)
        // what plays it from outside: its channel always, dim while the keyboard goes to the lane on screen
        const bool pads = s.midiCh && (!toScreen || s.midiCh == app::kDrumChannel), keys = me && (toScreen || !s.midiCh);
        Text from, which;
        if (s.midiCh) from.add("CH ").num(s.midiCh); else from.ch('-');
        if (pads && shared) noteName(which, s.midiNote, pj); else if (pads && !keys) which.add("every note");
        if (keys) which.add(which.n ? " + keys" : "keys play");
        cv.text(font, kEdge, ty, from.c_str(), pads ? kInk : quiet);
        cv.text(font, kInX, ty, which.c_str(), keys ? kInk : quiet);
        if (pads || keys) wire(cv, kInWire, cy, colour, heard.fresh && heard.lane == l, false);

        // where it goes
        const int ch = app::channelOut(pj, l);
        if (notesOut && ch && s.out.plays != app::PLAYS_HERE) {
            const bool goes = app::laneSends(pj, tp, l);
            Text to, as;
            to.add("CH ").num(ch);
            if (!goes) as.add("MUTED");
            else {
                if (s.out.patch) as.add("patch ").num(s.out.patch);
                if (s.out.note || (shared && !s.out.ch && !app::leavesDrums(pj, l))) {
                    as.add(as.n ? ", " : "as ");
                    noteName(as, s.out.note ? s.out.note - 1 : s.midiNote, pj);
                }
            }
            cv.text(font, kOutX, ty, to.c_str(), goes ? kInk : quiet);
            cv.text(font, kOutAs, ty, as.c_str(), quiet);
            if (goes) wire(cv, kOutWire, cy, colour, f.glow[l], true);
        }

        window(cv, y, colour, f.glow[l], s.out.plays == app::PLAYS_OUT);
        Text name;
        name.num(l + 1).ch(' ');
        if (samplerOf(pj, l)) sampleName(name, ui, l); else name.add(soundName(s.engine, s.preset, s.role));
        upper(name);
        cv.text(font, kWindowX + 72, ty, name.c_str(), kInk, Align::Left, 0, kWallX + kWallW - 10 - (kWindowX + 72));
    }
}

}  // namespace gfx::page
