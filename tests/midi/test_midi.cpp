// Host tests for firmware/src/midi/*: parser, queue, router. No framework: a failed CHECK prints and counts.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "midi/ControlMap.h"
#include "midi/MidiOutRing.h"
#include "midi/MidiParser.h"
#include "midi/MidiRouter.h"
#include "midi/MidiTypes.h"

using namespace midi;

static int gFail = 0, gChecks = 0;
#define CHECK(cond)                                                                   \
    do {                                                                              \
        ++gChecks;                                                                    \
        if (!(cond)) { ++gFail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static std::vector<Event> parse(Parser& p, std::initializer_list<int> bytes) {
    std::vector<Event> out;
    for (int b : bytes) {
        Event e;
        if (p.feed(static_cast<uint8_t>(b), e) && (e.type < Type::Clock || e.type == Type::SongPosition)) out.push_back(e);   // (real time has its own test)
    }
    return out;
}

static void testParserBasics() {
    Parser p;
    auto ev = parse(p, {0x90, 60, 100});
    CHECK(ev.size() == 1 && ev[0].type == Type::NoteOn && ev[0].channel == 0 && ev[0].data1 == 60 && ev[0].data2 == 100);
    ev = parse(p, {0x83, 60, 40});
    CHECK(ev.size() == 1 && ev[0].type == Type::NoteOff && ev[0].channel == 3 && ev[0].data2 == 40);
    ev = parse(p, {0xB0, 1, 127});
    CHECK(ev.size() == 1 && ev[0].type == Type::ControlChange && ev[0].data1 == 1 && ev[0].data2 == 127);
    ev = parse(p, {0xC5, 9});
    CHECK(ev.size() == 1 && ev[0].type == Type::ProgramChange && ev[0].channel == 5 && ev[0].data1 == 9);
    ev = parse(p, {0xD2, 77});
    CHECK(ev.size() == 1 && ev[0].type == Type::ChannelPressure && ev[0].data1 == 77);
    ev = parse(p, {0xE0, 0x00, 0x40});
    CHECK(ev.size() == 1 && ev[0].type == Type::PitchBend && ev[0].data1 == 0 && ev[0].data2 == 0x40);
    ev = parse(p, {0xA1, 64, 20});
    CHECK(ev.size() == 1 && ev[0].type == Type::PolyPressure);
}

static void testRunningStatus() {
    Parser p;
    auto ev = parse(p, {0x90, 60, 100, 62, 90, 64, 80});
    CHECK(ev.size() == 3);
    CHECK(ev[1].data1 == 62 && ev[2].data1 == 64 && ev[2].data2 == 80);
    // running status survives a real-time byte between messages
    ev = parse(p, {0x90, 60, 100, 0xF8, 62, 90});
    CHECK(ev.size() == 2);
    // note-on velocity 0 is a note-off, with release velocity 64
    ev = parse(p, {0x90, 60, 0});
    CHECK(ev.size() == 1 && ev[0].type == Type::NoteOff && ev[0].data1 == 60 && ev[0].data2 == 64);
    // running status after that carries over too
    ev = parse(p, {61, 0});
    CHECK(ev.size() == 1 && ev[0].type == Type::NoteOff && ev[0].data1 == 61);
}

static void testRealtimeEvents() {
    Parser p;
    Event e;
    CHECK(p.feed(0xF8, e) && e.type == Type::Clock);
    CHECK(p.feed(0xFA, e) && e.type == Type::Start);
    CHECK(p.feed(0xFB, e) && e.type == Type::Continue);
    CHECK(p.feed(0xFC, e) && e.type == Type::Stop);
    CHECK(!p.feed(0xFE, e));   // active sensing is not for anyone here
    CHECK(!p.feed(0x90, e));
    CHECK(p.feed(0xF8, e) && e.type == Type::Clock);   // in the middle of a note, which goes on
    CHECK(!p.feed(60, e));
    CHECK(p.feed(0xFA, e) && e.type == Type::Start);
    CHECK(p.feed(100, e) && e.type == Type::NoteOn && e.data1 == 60 && e.data2 == 100);
}

static void testRealtimeInsideMessage() {
    Parser p;
    auto ev = parse(p, {0x90, 0xF8, 60, 0xFE, 100});   // clock and active sensing inside a note-on
    CHECK(ev.size() == 1 && ev[0].type == Type::NoteOn && ev[0].data1 == 60 && ev[0].data2 == 100);
    ev = parse(p, {0xE0, 0x10, 0xFA, 0x20});
    CHECK(ev.size() == 1 && ev[0].type == Type::PitchBend && ev[0].data1 == 0x10 && ev[0].data2 == 0x20);
}

static void testSysexAndCommon() {
    Parser p;
    auto ev = parse(p, {0xF0, 0x7D, 1, 2, 3, 0xF7, 60, 100});   // data after F7 has no status
    CHECK(ev.empty());
    ev = parse(p, {0x90, 60, 100, 0xF0, 1, 2, 0xF7, 62, 90});   // sysex cancels running status
    CHECK(ev.size() == 1 && ev[0].data1 == 60);
    ev = parse(p, {0x90, 60, 100, 0xF2, 5, 6, 62, 90});          // song position is read, and cancels it too
    CHECK(ev.size() == 2 && ev[1].type == Type::SongPosition && ev[1].data1 == 5 && ev[1].data2 == 6);
    ev = parse(p, {0xF2, 5, 0xF8, 6, 7, 8, 0xF3, 1, 0xF1, 2});   // a clock inside it; no running status of its own; the other commons say nothing
    CHECK(ev.size() == 1 && ev[0].type == Type::SongPosition && ev[0].data1 == 5 && ev[0].data2 == 6);
    ev = parse(p, {0x90, 60, 100, 0xF0, 0x90, 64, 100, 0xF7});   // a status byte inside sysex ends it (and is a new status)
    CHECK(ev.size() == 2 && ev[1].data1 == 64);
}

static void testStrayAndPartial() {
    Parser p;
    CHECK(parse(p, {60, 100, 20}).empty());                       // data bytes with no status
    auto ev = parse(p, {0x90, 60, 0x91, 61, 100});                // partial note-on abandoned by a new status
    CHECK(ev.size() == 1 && ev[0].channel == 1 && ev[0].data1 == 61);
    ev = parse(p, {0x90, 60, 100});
    p.reset();
    CHECK(parse(p, {62, 90}).empty());                            // reset() forgets running status
}

static void testChannelFilter() {
    Parser p;
    p.setChannel(3);   // channel 3 = wire channel 2
    CHECK(parse(p, {0x90, 60, 100}).empty());
    auto ev = parse(p, {0x92, 60, 100});
    CHECK(ev.size() == 1 && ev[0].channel == 2);
    p.setChannel(0);   // omni
    CHECK(parse(p, {0x90, 60, 100}).size() == 1);
    p.setChannel(99);  // out of range falls back to omni
    CHECK(parse(p, {0x9F, 60, 100}).size() == 1);
}

static void testQueue() {
    SpscQueue<8> q;
    Event e;
    CHECK(!q.pop(e));
    for (int i = 0; i < 8; ++i) { Event x; x.data1 = i; CHECK(q.push(x)); }
    { Event x; x.data1 = 99; CHECK(!q.push(x)); }       // full: newest dropped
    CHECK(q.dropped() == 1 && q.size() == 8);
    for (int i = 0; i < 8; ++i) { CHECK(q.pop(e)); CHECK(e.data1 == i); }
    CHECK(!q.pop(e));
    for (int round = 0; round < 1000; ++round) {        // wrap-around, many times
        Event x; x.data1 = static_cast<uint8_t>(round);
        CHECK(q.push(x));
        CHECK(q.pop(e) && e.data1 == static_cast<uint8_t>(round));
    }
}

static void testQueueTwoThreads() {
    SpscQueue<64> q;
    const uint32_t kTotal = 2000000;
    std::atomic<bool> done{false};
    uint32_t received = 0, bad = 0;
    std::thread consumer([&] {
        uint32_t expect = 0;
        Event e;
        for (;;) {
            if (q.pop(e)) {
                const uint32_t v = static_cast<uint32_t>(e.data1) | (static_cast<uint32_t>(e.data2) << 8) | (static_cast<uint32_t>(e.channel) << 16);
                if (v < expect) ++bad;          // sequence numbers must never go backwards
                expect = v + 1;
                ++received;
            } else if (done.load()) {
                if (!q.pop(e)) break;
                ++received;
            }
        }
    });
    uint32_t sent = 0;
    for (uint32_t i = 0; i < kTotal; ++i) {
        Event e;
        e.data1 = i & 0xFF; e.data2 = (i >> 8) & 0xFF; e.channel = (i >> 16) & 0xFF;
        if (q.push(e)) ++sent;
    }
    done = true;
    consumer.join();
    CHECK(bad == 0);
    CHECK(received == sent);                          // nothing lost except what the queue counted as dropped
    CHECK(sent + q.dropped() == kTotal);
}

struct MockSink {
    std::string log;
    float lastBend = 99, lastWheel = 99, lastPress = 99;
    void noteOn(int n, float v) { char b[48]; std::snprintf(b, sizeof b, "on%d/%.3f ", n, v); log += b; }
    void noteOff(int n) { log += "off" + std::to_string(n) + " "; }
    void pitchBend(float v) { lastBend = v; }
    void modWheel(float v) { lastWheel = v; }
    void channelPressure(float v) { lastPress = v; }
    void allNotesOff() { log += "ALLOFF "; }
};

static Event ev(Type t, int d1, int d2) { Event e; e.type = t; e.data1 = static_cast<uint8_t>(d1); e.data2 = static_cast<uint8_t>(d2); return e; }

static void testRouter() {
    Router<MockSink> r;
    MockSink s;
    r.apply(ev(Type::NoteOn, 60, 127), s);
    r.apply(ev(Type::NoteOff, 60, 0), s);
    CHECK(s.log == "on60/1.000 off60 ");

    // sustain: note-off is held until the pedal lifts, then released exactly once
    s.log.clear();
    r.apply(ev(Type::ControlChange, 64, 127), s);
    r.apply(ev(Type::NoteOn, 62, 64), s);
    r.apply(ev(Type::NoteOff, 62, 0), s);
    CHECK(s.log == "on62/0.504 ");
    r.apply(ev(Type::ControlChange, 64, 0), s);
    CHECK(s.log == "on62/0.504 off62 ");
    r.apply(ev(Type::ControlChange, 64, 0), s);                  // lifting again changes nothing
    CHECK(s.log == "on62/0.504 off62 ");

    // re-striking a held note cancels its pending release
    s.log.clear();
    r.apply(ev(Type::ControlChange, 64, 100), s);
    r.apply(ev(Type::NoteOn, 65, 100), s);
    r.apply(ev(Type::NoteOff, 65, 0), s);
    r.apply(ev(Type::NoteOn, 65, 100), s);
    r.apply(ev(Type::ControlChange, 64, 0), s);
    CHECK(s.log.find("off65") == std::string::npos);

    // all notes off clears pending releases as well
    s.log.clear();
    r.apply(ev(Type::ControlChange, 64, 127), s);
    r.apply(ev(Type::NoteOn, 70, 100), s);
    r.apply(ev(Type::NoteOff, 70, 0), s);
    r.apply(ev(Type::ControlChange, 123, 0), s);
    r.apply(ev(Type::ControlChange, 64, 0), s);
    CHECK(s.log.find("ALLOFF") != std::string::npos && s.log.find("off70") == std::string::npos);

    // pitch bend: 8192 = centre, 0 = -1, 16383 just under +1
    r.apply(ev(Type::PitchBend, 0x00, 0x40), s);
    CHECK(s.lastBend == 0.0f);
    r.apply(ev(Type::PitchBend, 0x00, 0x00), s);
    CHECK(s.lastBend == -1.0f);
    r.apply(ev(Type::PitchBend, 0x7F, 0x7F), s);
    CHECK(s.lastBend > 0.999f && s.lastBend < 1.0f);

    // mod wheel, channel pressure, reset controllers
    r.apply(ev(Type::ControlChange, 1, 127), s);
    CHECK(s.lastWheel == 1.0f);
    r.apply(ev(Type::ChannelPressure, 64, 0), s);
    CHECK(std::fabs(s.lastPress - 64.0f / 127.0f) < 1e-6f);
    r.apply(ev(Type::ControlChange, 121, 0), s);
    CHECK(s.lastBend == 0.0f && s.lastWheel == 0.0f && s.lastPress == 0.0f && !r.sustainDown());
}

// MIDI DIN control (#400): the fixed map, its edges, and that is() (the audio interrupt's test) covers everything map() takes
static void testControlMap() {
    using CM = ControlMap;
    Control c;
    CHECK(CM::map(ev(Type::ProgramChange, 0, 0), c) && c.what == Ctl::LoadSlot && c.index == 0);
    CHECK(CM::map(ev(Type::ProgramChange, CM::kSlots - 1, 0), c) && c.index == CM::kSlots - 1);
    CHECK(!CM::map(ev(Type::ProgramChange, CM::kSlots, 0), c));
    CHECK(CM::map(ev(Type::ControlChange, 69, 0), c) && c.what == Ctl::Ground && c.index == 0);
    CHECK(CM::map(ev(Type::ControlChange, 69, cap::kGrounds - 1), c) && c.index == cap::kGrounds - 1);
    CHECK(!CM::map(ev(Type::ControlChange, 69, cap::kGrounds), c));
    CHECK(CM::map(ev(Type::ControlChange, 85, 63), c) && c.what == Ctl::SlotOn && c.index == 0 && c.value == 0);
    CHECK(CM::map(ev(Type::ControlChange, 86, 64), c) && c.what == Ctl::SlotOn && c.index == 1 && c.value == 1);
    CHECK(CM::map(ev(Type::ControlChange, 87, 64), c) && c.what == Ctl::Punch && c.value == 64);
    CHECK(CM::map(ev(Type::ControlChange, 87, 0), c) && c.value == 0);
    CHECK(CM::map(ev(Type::ControlChange, 20, 127), c) && c.what == Ctl::Throw && c.index == 0 && c.value == 1);
    CHECK(c.slot == 0 && CM::map(ev(Type::ControlChange, 52 + cap::kLanes - 1, 127), c) && c.what == Ctl::Throw && c.index == cap::kLanes - 1 && c.slot == 1);
    CHECK(!CM::map(ev(Type::ControlChange, 52 + cap::kLanes, 127), c) && !CM::map(ev(Type::ControlChange, 84, 127), c) && !CM::map(ev(Type::ControlChange, 116, 127), c));   // (nothing at + 64)
    c = Control{};
    CHECK(CM::map(ev(Type::ControlChange, 20 + cap::kLanes - 1, 10), c) && c.what == Ctl::Throw && c.index == cap::kLanes - 1 && c.value == 0);
    CHECK(CM::map(ev(Type::ControlChange, 89, 33), c) && c.what == Ctl::Morph && c.value == 33);
    CHECK(CM::map(ev(Type::ControlChange, 102, 64), c) && c.what == Ctl::InsertOn && c.index == 0 && c.value == 1);
    CHECK(CM::map(ev(Type::ControlChange, 102 + cap::kLanes - 1, 0), c) && c.index == cap::kLanes - 1 && c.value == 0);
    // a note in the control queue is a chord key (Instrument::chordNote puts it there); is() leaves notes to that
    CHECK(CM::map(ev(Type::NoteOn, 61, 90), c) && c.what == Ctl::ChordKey && c.index == 61 && c.value == 90);
    // the CCs a lane's notes answer never leave the interrupt; the neighbours of the map's ranges do (a learned knob may want them) and are not the map's
    for (int cc : {1, 64, 120, 121, 123, 127}) CHECK(!CM::is(ev(Type::ControlChange, cc, 64)) && !CM::map(ev(Type::ControlChange, cc, 64), c));
    for (int cc : {0, 7, 19, 101, 119, 88, 20 + cap::kLanes, 102 + cap::kLanes}) CHECK(CM::is(ev(Type::ControlChange, cc, 64)) && !CM::map(ev(Type::ControlChange, cc, 64), c));
    CHECK(!CM::is(ev(Type::NoteOn, 69, 100)) && !CM::is(ev(Type::PolyPressure, 85, 100)));
    // is() is a cheap superset: everything map() takes, plus the out-of-range PC and CC69 values map() then drops
    for (int t = 0; t < 2; ++t)
        for (int d1 = 0; d1 < 128; ++d1)
            for (int d2 = 0; d2 < 128; d2 += 9) {
                const Event e = ev(t ? Type::ControlChange : Type::ProgramChange, d1, d2);
                if (CM::map(e, c)) CHECK(CM::is(e));
            }
}

// A producer that works ahead: what it puts in waits for its release, and a release that comes twice, or for less than is there, lets nothing else go
static void testOutRingHeld() {
    OutRing<16> r(0);
    uint8_t b = 0;
    r.put(1, 2, 3);
    r.hold(true);
    const uint32_t first = r.head();
    r.put(4, 5, 6);
    const uint32_t second = r.head();
    int n = 0;
    while (r.take(b)) ++n;
    CHECK(n == 3 && b == 3);
    CHECK(!r.empty());
    r.release(first);
    CHECK(!r.take(b));
    r.release(second);
    r.put(7, 8, 9);
    for (n = 0; r.take(b);) ++n;
    CHECK(n == 3 && b == 6);
    r.hold(false);
    for (n = 0; r.take(b);) ++n;
    CHECK(n == 3 && b == 9 && r.empty());
}

int main() {
    testOutRingHeld();
    testParserBasics();
    testRunningStatus();
    testRealtimeInsideMessage();
    testRealtimeEvents();
    testSysexAndCommon();
    testStrayAndPartial();
    testChannelFilter();
    testQueue();
    testQueueTwoThreads();
    testRouter();
    testControlMap();
    std::printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
