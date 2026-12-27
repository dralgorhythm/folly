// CABLES (nine dots and the information key): the house at dusk with a pole each side of it, and a wire for each socket. What runs on a wire is what is
// on the cable now: a clock is bright runs of the wire that go by a beat at a time, a note lights a window. The lamp burns at whoever leads: on MIDI IN's pole, on SYNC IN's,
// or in the gable, where Folly keeps its own time. The picture (tools/art/cables.py) has the poles and the insulators these lines hang from.
#include <math.h>

#include "app/Arrivals.h"
#include "app/Wires.h"
#include "gfx/ArtPixel.h"
#include "gfx/Pets.h"
#include "gfx/pages/Page.h"
#include "views/WorldView.h"

namespace gfx::page {
namespace {

using app::Wire;
using art::kPx;

constexpr uint32_t kCord = 0xb8b2cc, kGoes = 0xc8b48c, kLeads = 0xf0b050, kFast = 0xd8c08c, kBeat = 0xfff6e6, kLit = 0xf2d488, kQuiet = 0xc4b49c, kPane = 0x1c1830,
                   kFrame = 0x131533, kSill = 0x8078a4;
constexpr float kPace = 60.0f;   // px a beat goes by
constexpr int kTicks = 24;       // count-ok: MIDI's, a beat
constexpr int kBeatWide = 15;
constexpr uint32_t kFadeMs = 500;

struct Cord {
    int16_t x, from, to, sag;
    int y(float t) const { return (int)(from + (to - from) * t + 4 * sag * t * (1 - t) + 0.5f); }
};
constexpr int kSpan = 300;
constexpr Cord kMidiIn{66, 143, 176, 16}, kMidiOut{594, 176, 143, 16}, kSyncIn{66, 293, 320, 14}, kSyncOut{594, 320, 293, 14};

void hang(Canvas& cv, const Cord& w, uint32_t c) {
    int16_t ys[kSpan];
    for (int i = 0; i < kSpan; ++i) ys[i] = (int16_t)(w.y((float)i / kSpan) * Canvas::kFine);
    cv.line(w.x, ys, kSpan, 3, c);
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
    // `beats`: how many have come since it began. Up to 4 beads a beat can be counted by eye; over that the wire itself is lit and only the beat goes by.
    void draw(Canvas& cv, const Cord& w, uint32_t now, bool on, float beats, int bpm, int perBeat, uint32_t wire) {
        const uint32_t gone = now - at;
        if (on) { beat = beats; perMs = (float)bpm / 60000.0f; at = now; rate = perBeat; ran = true; }
        else if (!ran || gone >= kFadeMs) { ran = false; return; }
        const int fade = on ? 255 : (int)((kFadeMs - gone) * 255 / kFadeMs), show = rate < 8 ? rate : 1;
        const float to = on ? beat : beat + (float)gone * perMs;
        for (int k = (int)floorf(beat * show); k >= 0; --k) {   // (none sets out once it has ended)
            const float t = (to - (float)k / show) * kPace / kSpan;
            if (t > 1) break;
            const bool small = k % show;
            bead(cv, w, t, small ? 7 : kBeatWide, small ? 5 : 6, mix(small ? kCord : kBeat, wire, fade));
        }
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

void say(Canvas& cv, bool out, int y, const char* name, const Text& a, bool lit, const Text& b, bool now = false) {
    const int x = out ? kWidth - 92 : 92;
    const Align at = out ? Align::Right : Align::Left;
    cv.text(F::kDisplay600_16, x, y, name, kInk, at, kLs04);
    cv.text(F::kMono400_16, x, y + 21, a.c_str(), lit ? kLit : kCellText, at);
    cv.text(F::kMono400_16, x, y + 42, b.c_str(), lit ? kLit : now ? kInk : kQuiet, at);
}

// What a clock that comes in is, and what Folly does with it. `rate`: how many of them a beat has, as the knob says; `leads`: PLAY goes with it, or did; `tempo`: what Folly takes from it, 0 not known
void clock(Text& a, Text& b, const app::Arrivals& in, const char* what, int rate, bool followed, bool leads, int tempo, bool runs) {
    if (!in.on) { a.add(followed ? "waits for a clock" : "nothing comes in"); return; }
    a.add(what);
    const int bpm = (in.perMinute + rate / 2) / rate;
    if (in.perMinute && (bpm < 30 || bpm > 300)) {   // no song goes at that: the other machine sends another rate
        a.ch(' ').num(in.perMinute).add(" a minute");
        b.add(bpm > 300 ? "RATE IN is too low" : "RATE IN is too high");
        return;
    }
    if (in.perMinute) a.ch(' ').num(leads && tempo ? tempo : bpm).add(" BPM");
    b.add(!followed ? "heard, not followed" : !leads ? "heard, does not lead" : runs ? "leads Folly" : "PLAY goes with it");
}

}  // namespace

void drawCables(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const app::Transport& tp = ui.transport();
    const app::Wires& w = tp.wires;
    const app::Arrivals &ticks = ui.ticksIn(), &pulses = ui.pulsesIn();
    const Ui::Heard heard = ui.heard();
    const bool plays = tp.playing, runs = plays && f.tp.shownStep >= 0, byClock = tp.clockExt == 1, byPulses = tp.clockExt == 2;
    const int sends = w.sends(), when = w.get(Wire::PulsesOut);
    const bool clockOut = runs && sends & app::wires::kClock, pulsesOut = runs && when != app::wires::Never;

    // how far the music is, in beats: what goes out goes by it. It begins with the run, so nothing is on the wire before it was sent
    static struct { uint32_t run, since; bool on; } began;
    if (began.on != runs || began.run != tp.playGen) began = {tp.playGen, f.nowMs, runs};
    const float step = runs ? (float)f.tp.shownStep + (float)f.tp.stepPart * (1.0f / 256.0f) : 0.0f;
    const float phase = step * (1.0f / cap::kStepsPerBeat), sent = (float)(f.nowMs - began.since) * (float)f.tp.bpm / 60000.0f;
    const float part = phase - floorf(phase), beat = part + (sent > part ? floorf(sent - part + 0.5f) : 0.0f);
    const bool onBeat = runs && part < 0.3f;

    const uint32_t midiIn = ticks.on ? byClock ? kLeads : kFast : kCord, syncIn = !pulses.on ? kCord : byPulses ? kLeads : w.rateIn() >= 8 ? kFast : kCord;
    const uint32_t midiOut = clockOut ? kGoes : kCord, syncOut = pulsesOut ? kGoes : kCord;
    hang(cv, kMidiIn, midiIn);
    hang(cv, kSyncIn, syncIn);
    hang(cv, kMidiOut, midiOut);
    hang(cv, kSyncOut, syncOut);
    static Flow flows[4];   // count-ok: the sockets
    flows[0].draw(cv, kMidiIn, f.nowMs, ticks.on, ticks.at(f.nowMs) / kTicks, ticks.perMinute / kTicks, kTicks, midiIn);
    flows[1].draw(cv, kSyncIn, f.nowMs, pulses.on, pulses.at(f.nowMs) / (float)w.rateIn(), pulses.perMinute / w.rateIn(), w.rateIn(), syncIn);
    flows[2].draw(cv, kMidiOut, f.nowMs, clockOut, beat, f.tp.bpm, kTicks, midiOut);
    flows[3].draw(cv, kSyncOut, f.nowMs, pulsesOut, beat, f.tp.bpm, w.rateOut(), syncOut);

    for (int l = 0; l < kLanes; ++l) {   // a window a lane, two to a floor
        const int x = l % 2 ? 492 : 390, y = 162 + l / 2 * 50, glow = f.glow[l];
        const bool shut = pj.sounds[l].out.plays == app::PLAYS_OUT;
        cv.fill(x - 3, y - 3, 84, 42, kFrame);
        cv.fill(x, y, 78, 36, shut ? 0x5a4a78 : kPane);
        if (glow) cv.fill(x, y, 78, 36, kPartHex[l], glow);
        cv.fill(x + 37, y, 3, 36, kFrame);
        cv.fill(x - 6, y + 39, 90, 3, !w.get(Wire::KeysPlay) && l == ui.sel() ? kPartHex[l] : kSill);   // (the one a keyboard plays)
        Text n;
        n.num(l + 1);
        cv.text(F::kMono400_16, x + 58, y + 7, n.c_str(), glow > 127 ? kDark : 0xb8a890, Align::Center);
    }
    if (heard.fresh && heard.lane >= 0) cv.fill(363, 170, 9, 12, kPartHex[heard.lane]);   // a note has come down the wire
    lamp(cv, 474, 120, !byClock && !byPulses, onBeat);
    lamp(cv, 67, 118, byClock, onBeat);
    lamp(cv, 67, 268, byPulses, onBeat);

    // Milo on the ridge looks where the time comes from: out at the poles, or ahead
    if (const Backdrop* const sheet = views::backdropOf(kPetsSheet)) Pets{sheet, f.moves}.draw(cv, pets::kMiloBack, !byClock && !byPulses, 159 * kPx, 31 * kPx);

    Text a, b;
    if (tp.midiLoops) { a.add("Folly hears itself:"); b.add("OUT is cabled into IN"); }
    else {
        clock(a, b, ticks, "clock", kTicks, w.get(Wire::ClockIn), byClock, tp.extBpm, runs);
        if (heard.ch && (heard.lately || !ticks.on)) {
            b.clear();
            noteName(b, heard.note, pj);
            b.add(", channel ").num(heard.ch);
        }
    }
    say(cv, false, 72, "MIDI IN", a, tp.midiLoops || (byClock && runs), b, heard.lately);
    a.clear(); b.clear();
    clock(a, b, pulses, "pulses", w.rateIn(), w.get(Wire::PulsesIn), byPulses, tp.extBpm, runs);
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
