// CABLES (nine dots and the information key): the house at dusk with a pole each side of it, and a wire for each socket. What runs on a wire is what is
// on the cable now: a clock is bright runs of the wire that go by a beat at a time, a note is a light that comes in to a window, or leaves the house. The lamp burns at whoever leads: on MIDI IN's pole, on SYNC IN's,
// or in the gable, where Folly keeps its own time. The picture (tools/art/cables.py) has the poles and the insulators these lines hang from.
#include <math.h>

#include "app/Arrivals.h"
#include "app/MidiMap.h"
#include "app/Wires.h"
#include "gfx/ArtPixel.h"
#include "gfx/Pets.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

using app::Wire;
using art::kPx;

constexpr uint32_t kCord = 0xb8b2cc, kGoes = 0xc8b48c, kLeads = 0xf0b050, kFast = 0xd8c08c, kNote = 0xff9428, kBeat = 0xfff6e6, kLit = 0xf2d488, kQuiet = 0xc4b49c, kPane = 0x1c1830,
                   kFrame = 0x131533, kSill = 0x8078a4;
constexpr float kPace = 60.0f;   // px a beat goes by
constexpr int kTicks = 24;       // count-ok: MIDI's, a beat
constexpr int kBeatWide = 15;
constexpr uint32_t kFadeMs = 500, kNoteMs = 420, kGapMs = 30, kInMs = 160;   // a note's way out, three fifths of the wire; what starts within the gap is one; the last of its way in
constexpr int kThin = 3, kThick = 5;

struct Cord {
    int16_t x, from, to, sag;
    int y(float t) const { return (int)(from + (to - from) * t + 4 * sag * t * (1 - t) + 0.5f); }
};
constexpr int kSpan = 300;
constexpr Cord kMidiIn{66, 143, 176, 16}, kMidiOut{594, 176, 143, 16}, kSyncIn{66, 293, 320, 14}, kSyncOut{594, 320, 293, 14};

void hang(Canvas& cv, const Cord& w, uint32_t c, int thick) {
    int16_t ys[kSpan];
    for (int i = 0; i < kSpan; ++i) ys[i] = (int16_t)(w.y((float)i / kSpan) * Canvas::kFine);
    cv.line(w.x, ys, kSpan, thick, c);
}

// The bright run of a wire `long` px round its place t, over the wire
void bead(Canvas& cv, const Cord& w, float t, int wide, int thick, uint32_t c) {
    int16_t ys[kBeatWide];
    const int at = (int)(kSpan * t) - wide / 2, from = at < 0 ? 0 : at, n = (at + wide > kSpan ? kSpan : at + wide) - from;
    if (n <= 0) return;
    for (int i = 0; i < n; ++i) ys[i] = (int16_t)(w.y((float)(from + i) / kSpan) * Canvas::kFine);
    cv.line(w.x + from, ys, n, thick, c);
}

// What runs on a wire, and for half a second runs on and fades when it has ended
struct Flow {
    float beat = 0, perMs = 0;
    uint32_t at = 0;
    int rate = 1;
    bool ran = false;
    // `perBeat`: how many of them a beat has. Up to 8 beads a beat can be told apart by eye; over that the wire itself is thicker and only the beat goes by.
    void draw(Canvas& cv, const Cord& w, uint32_t now, const app::Arrivals& a, int perBeat, uint32_t wire, bool goes = true) {
        const uint32_t gone = now - at;
        const bool on = a.on && goes;
        if (on) { beat = a.at(now) / (float)perBeat; perMs = (float)a.perMinute / (60000.0f * (float)perBeat); at = now; rate = perBeat; ran = true; }
        else if (!ran || gone >= kFadeMs) { ran = false; return; }
        const int fade = on ? 255 : (int)((kFadeMs - gone) * 255 / kFadeMs), show = rate <= 8 ? rate : 1;
        const float to = on ? beat : beat + (float)gone * perMs;
        for (int k = (int)floorf(beat * show); k >= 0; --k) {   // (none sets out once it has ended)
            const float t = (to - (float)k / show) * kPace / kSpan;
            if (t > 1) break;
            const bool small = k % show;
            bead(cv, w, t, small ? show > 4 ? 3 : 7 : kBeatWide, small ? 5 : 7, mix(kBeat, wire, small ? fade * 3 / 4 : fade));
        }
    }
};

// The notes on their way out: a light of the lantern's, deeper than the wire and the clock on it, that leaves the house and goes out along the wire, one for all that start together. (The window
// says which lane, and LANES' wires; ten colours on a wire are a garland.) It learns of a note by the time its lane last played
struct Notes {
    static constexpr int kRoom = 16;   // more than kNoteMs holds, kGapMs apart
    uint32_t out[kRoom] = {}, seen[kLanes] = {}, last = 0;
    int next = 0;
    void look(uint32_t now, int lane, uint32_t hit, bool sends) {
        if (hit == seen[lane]) return;
        seen[lane] = hit;
        if (!sends || now - hit > kNoteMs || now - hit + kGapMs > now - last) return;
        out[next] = last = hit;
        next = (next + 1) % kRoom;
    }
    void draw(Canvas& cv, const Cord& w, uint32_t now, uint32_t wire) const {
        for (const uint32_t at : out)
            if (const uint32_t gone = now - at; at && gone < kNoteMs) bead(cv, w, 0.6f * (float)gone / kNoteMs, 13, 11, mix(kNote, wire, 255 - (int)(gone * gone * 255 / (kNoteMs * kNoteMs))));
    }
};

void lamp(Canvas& cv, int x, int y, bool on, bool beat) {
    if (on) {
        cv.fill(x - 21, y - 12, 42, 24, kLeads, 40);
        cv.fill(x - 15, y - 18, 30, 36, kLeads, 40);
    }
    cv.fill(x - 9, y - 12, 18, 24, kFrame);
    cv.fill(x - 6, y - 9, 12, 18, on ? kLeads : 0x2a2650);
    if (on && beat) cv.fill(x - 3, y - 6, 6, 12, kBeat);
}

void say(Canvas& cv, bool out, int y, const char* name, const Text& a, bool lit, const Text& b) {
    const int x = out ? kWidth - 92 : 92;
    const Align at = out ? Align::Right : Align::Left;
    cv.text(F::kDisplay600_16, x, y, name, kInk, at, kLs04);
    cv.text(F::kMono400_16, x, y + 21, a.c_str(), lit ? kLit : kCellText, at);
    cv.text(F::kMono400_16, x, y + 42, b.c_str(), lit ? kLit : kQuiet, at);
}

// What a clock that comes in is, and what Folly does with it. `rate`: how many of them a beat has, `knob`: as RATE IN says (MIDI's clock has always 24); `leads`: PLAY goes with it, or did; `none`: what to say without one
void clock(Text& a, Text& b, const app::Arrivals& in, const char* what, int rate, bool knob, bool followed, bool leads, const app::Transport& tp, bool runs, const char* none) {
    if (!in.on) { a.add(!followed || (!leads && tp.playing) ? none : knob || leads ? "waits for a clock" : "no clock: PLAY leads"); return; }   // (once Folly plays by another, or by itself, it takes no new leader)
    a.add(what);
    const int bpm = (in.perMinute + rate / 2) / rate;
    if (in.perMinute && knob && (bpm < 30 || bpm > 300)) {   // no song goes at that: the other machine sends another rate
        a.ch(' ').num(in.perMinute).add(" a minute");
        b.add(bpm > 300 ? "RATE IN is too low" : "RATE IN is too high");
        return;
    }
    if (in.perMinute) a.ch(' ').num(leads && tp.extBpm > 40 && tp.extBpm < 240 ? tp.extBpm : bpm).add(" BPM");
    b.add(!followed ? leads && runs ? "leads until STOP" : "heard, not followed" : !leads ? "heard, does not lead" : runs ? "leads Folly" : "PLAY goes with it");
}

}  // namespace

void drawCables(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const app::Transport& tp = ui.transport();
    const app::Wires& w = tp.wires;
    const app::Arrivals &ticks = ui.cable(Ui::TicksIn), &pulses = ui.cable(Ui::PulsesIn), &ticksOut = ui.cable(Ui::TicksOut), &pulsesOut = ui.cable(Ui::PulsesOut);
    const Ui::Heard heard = ui.heard();
    const bool plays = tp.playing, runs = plays && f.tp.shownStep >= 0, byClock = tp.clockExt == 1, byPulses = tp.clockExt == 2;
    const int sends = w.sends(), when = w.get(Wire::PulsesOut);
    const bool onBeat = runs && (float)(f.tp.shownStep % cap::kStepsPerBeat) + (float)f.tp.stepPart * (1.0f / 256.0f) < 0.3f * cap::kStepsPerBeat;

    const bool pulsesGo = plays || when == app::wires::Always;
    const uint32_t midiIn = ticks.on ? byClock ? kLeads : kFast : kCord, syncIn = !pulses.on ? kCord : byPulses ? kLeads : w.rateIn() >= 8 ? kFast : kCord;
    const uint32_t midiOut = ticksOut.on ? kGoes : kCord, syncOut = pulsesOut.on && pulsesGo ? kGoes : kCord;
    hang(cv, kMidiIn, midiIn, ticks.on ? kThick : kThin);
    hang(cv, kSyncIn, syncIn, pulses.on && w.rateIn() > 8 ? kThick : kThin);
    hang(cv, kMidiOut, midiOut, ticksOut.on ? kThick : kThin);
    hang(cv, kSyncOut, syncOut, pulsesOut.on && pulsesGo && w.rateOut() > 8 ? kThick : kThin);
    static Flow flows[4];   // count-ok: the sockets
    flows[0].draw(cv, kMidiIn, f.nowMs, ticks, kTicks, midiIn);
    flows[1].draw(cv, kSyncIn, f.nowMs, pulses, w.rateIn(), syncIn);
    flows[2].draw(cv, kMidiOut, f.nowMs, ticksOut, kTicks, midiOut);
    flows[3].draw(cv, kSyncOut, f.nowMs, pulsesOut, w.rateOut(), syncOut, pulsesGo);
    static Notes notes;
    for (int l = 0; l < kLanes; ++l) notes.look(f.nowMs, l, tp.hitAtMs[l], app::laneSends(pj, tp, l));
    notes.draw(cv, kMidiOut, f.nowMs, midiOut);
    if (const uint32_t gone = f.nowMs - heard.at; heard.ch && gone < kInMs)   // a note comes in: its last stretch, for it sounds already
        bead(cv, kMidiIn, 0.6f + 0.4f * (float)gone / kInMs, 13, 8, heard.lane >= 0 ? kPartHex[heard.lane] : kBeat);
    if (w.get(Wire::Thru)) {   // the way through, under the eaves
        const uint32_t c = heard.fresh ? kLit : kCord;
        cv.fill(366, 150, 225, 4, c);
        cv.fill(366, 150, 4, 24, c);
        cv.fill(588, 150, 4, 24, c);
    }

    const bool byChannel = w.get(Wire::KeysPlay);
    for (int l = 0; l < kLanes; ++l) {   // a window a lane, two to a floor
        const int x = l % 2 ? 492 : 390, y = 162 + l / 2 * 50, glow = f.glow[l];
        const bool shut = pj.sounds[l].out.plays == app::PLAYS_OUT;
        cv.fill(x - 3, y - 3, 84, 42, kFrame);
        cv.fill(x, y, 78, 36, shut ? kShutter : kPane);
        for (int q = y + 4; shut && q < y + 36; q += 6) cv.fill(x + 3, q, 72, 2, kSlat);
        if (glow) cv.fill(x, y, 78, 36, kPartHex[l], glow);
        cv.fill(x + 37, y, 3, 36, kFrame);
        cv.fill(x - 6, y + 39, 90, 3, (byChannel ? pj.sounds[l].midiCh != 0 : l == ui.sel()) ? kPartHex[l] : kSill);   // (what a keyboard plays)
        Text n;
        n.num(l + 1);
        cv.text(F::kMono400_16, x + 58, y + 7, n.c_str(), glow > 127 ? kDark : 0xb8a890, Align::Center);
    }
    lamp(cv, 474, 120, !byClock && !byPulses, onBeat);
    lamp(cv, 67, 118, byClock, onBeat);
    lamp(cv, 67, 268, byPulses, onBeat);

    // Milo on the ridge looks where the time comes from: out at the poles, or ahead
    if (const Backdrop* const sheet = views::backdropOf(kPetsSheet)) Pets{sheet, f.moves}.draw(cv, pets::kMiloBack, !byClock && !byPulses, 159 * kPx, 31 * kPx);

    Text a, b;
    if (tp.midiLoops) { a.add("Folly hears itself:"); b.add("OUT is cabled into IN"); }
    else {
        clock(a, b, ticks, "clock", kTicks, false, w.get(Wire::ClockIn), byClock, tp, runs, heard.ch ? "no clock" : "nothing comes in");
        const Ui::Came& came = ui.came();
        if (came.e.type != midi::Type::None) {   // what came last that no lane plays, for as long as anyone looks
            Text n;
            if (came.e.type == midi::Type::ControlChange) n.add("CC ").num(came.e.data1);
            else if (came.e.type == midi::Type::ProgramChange) n.add("song ").num(came.e.data1 + 1);
            else { n.add("chord "); noteName(n, came.e.data1, pj); }
            n.add(", CH ").num(came.e.channel + 1);
            cv.text(F::kMono400_16, 176, 72, n.c_str(), kInk);
        } else if (heard.ch) {   // the last note, beside the socket's name
            Text n;
            noteName(n, heard.note, pj);
            n.add(", channel ").num(heard.ch);
            cv.text(F::kMono400_16, 176, 72, n.c_str(), heard.lately ? kInk : kQuiet);
        }
    }
    say(cv, false, 72, "MIDI IN", a, tp.midiLoops || (byClock && runs), b);
    a.clear(); b.clear();
    clock(a, b, pulses, "pulses", w.rateIn(), true, w.get(Wire::PulsesIn), byPulses, tp, runs, "nothing comes in");
    say(cv, false, 222, "SYNC IN", a, byPulses && runs, b);
    a.clear(); b.clear();
    if (!sends) a.add("nothing of its own");
    else {
        if (sends & app::wires::kNotes) a.add("notes");
        if (sends & app::wires::kClock) a.add(a.n ? ", clock" : "clock");
        if (sends & app::wires::kStart) a.add(", START");
    }
    if (w.get(Wire::Thru)) b.add("and what comes in");
    say(cv, true, 72, "MIDI OUT", a, false, b);
    a.clear(); b.clear();
    a.add(when == app::wires::Never ? "no pulses" : when == app::wires::Always ? "pulses, always" : "pulses while it plays");
    say(cv, true, 222, "SYNC OUT", a, false, b);

    // whose work this is and its licence (GPL-3.0 section 5d); the whole list is the site's credits page
    const auto small = [&](bool right, int y, const char* s) { cv.text(F::kMono400_16, right ? kWidth - 92 : 92, y, s, kQuiet, right ? Align::Right : Align::Left); };
    small(false, 337, "FOLLY, BUILT ON NEMESIS");
    small(false, 357, "BY ULF SANDFROST");
    small(true, 337, "GPL 3 OR LATER,");
    small(true, 357, "NO WARRANTY");
}

}  // namespace gfx::page
