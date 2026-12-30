#include "app/MidiExport.h"

#include "app/Row.h"

#include <algorithm>
#include <new>
#include <string.h>

#include "app/MidiMap.h"
#include "app/Sequencer.h"
#include "app/Slicer.h"
#include "app/Workroom.h"

namespace app {

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr uint32_t kMostSeconds = 4 * 3600;   // if a song would not end

struct Counter : ByteSink {
    uint32_t bytes = 0;
    bool write(const void*, size_t n) override {
        bytes += (uint32_t)n;
        return true;
    }
};

bool be32(ByteSink& o, uint32_t v) {
    const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    return o.write(b, 4);
}
bool be16(ByteSink& o, uint32_t v) {
    const uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v};
    return o.write(b, 2);
}

bool delta(ByteSink& o, uint32_t v) {
    uint8_t b[5];
    int n = 0;
    b[n++] = (uint8_t)(v & 0x7F);
    while ((v >>= 7) != 0) b[n++] = (uint8_t)((v & 0x7F) | 0x80);
    bool ok = true;
    while (n > 0) ok = o.write(&b[--n], 1) && ok;
    return ok;
}

bool text(ByteSink& o, uint8_t kind, const char* s) {
    const size_t n = strlen(s);
    const uint8_t b[3] = {0x00, 0xFF, kind};
    return o.write(b, 3) && delta(o, (uint32_t)n) && o.write(s, n);
}

struct Event {
    uint32_t tick;
    uint8_t lane, status, note, vel;
};
constexpr int kEvents = 2 * kMidiMostNotes;
static_assert(sizeof(Event) * kEvents <= kWorkroom && sizeof(Sequencer) + Sequencer::farBytes() <= kSideroom);
Event* gEvents = nullptr;
void* gSequencer = nullptr;
void* gTransport = nullptr;
void* gCollector = nullptr;
bool gTooMany = false;

// The song's tempos, laid before it plays: playing changes the project. A run lasts until the tempo changes (a ramp
// does that every second step), and where it starts follows from those before it.
class TempoMap {
   public:
    void clear() {
        n_ = 0;
        end_ = at_ = Place();
    }
    void add(int bpm, uint32_t steps) {
        if (!n_ || (int)runs_[n_ - 1].bpm != bpm) runs_[n_++] = Run{(uint32_t)bpm, 0};
        runs_[n_ - 1].steps += steps;
        end_ = after(end_, bpm, steps);
    }
    uint64_t samples() const { return end_.sample(); }
    uint32_t ticks() const { return end_.tick; }
    // The notes come nearly in order, so it goes on from the last one's run.
    uint32_t tickOf(uint64_t sample) {
        if (sample < at_.sample()) at_ = Place();
        while (at_.run + 1 < n_) {
            const Place next = after(at_, (int)runs_[at_.run].bpm, runs_[at_.run].steps);
            if (next.sample() > sample) break;
            at_ = next;
        }
        const double perSample = kMidiPpq * (int)runs_[at_.run].bpm / (60.0 * kRate);
        return at_.tick + (uint32_t)((double)(sample - at_.sample()) * perSample + 0.5);
    }
    template <class Fn>
    void each(Fn&& fn) const {   // fn(tick, bpm), where each run starts
        Place p;
        while (p.run < n_) {
            const int bpm = (int)runs_[p.run].bpm;
            fn(p.tick, bpm);
            p = after(p, bpm, runs_[p.run].steps);
        }
    }

   private:
    struct Run {
        uint32_t bpm : 10, steps : 22;
    };
    struct Place {
        int run = 0;
        uint32_t tick = 0;
        double exact = 0;   // in samples, before rounding
        uint64_t sample() const { return (uint64_t)(exact + 0.5); }
    };
    static Place after(const Place& p, int bpm, uint32_t steps) {
        Place q;
        q.run = p.run + 1;
        q.tick = p.tick + steps * kMidiPpq / 4;
        q.exact = p.exact + steps * (kRate * 60.0 / bpm / 4.0);
        return q;
    }
    static constexpr int kMost = cap::kRowSlots * (lim::kRampBars.hi * cap::kStepsPerBar / 2 + 1);
    Run runs_[kMost];
    int n_ = 0;
    Place end_, at_;
};
TempoMap* gMap = nullptr;   // 8 KB, taken once
TempoMap& tempoMap(const Project& pj, int song) {
    TempoMap& m = *gMap;
    m.clear();
    if (song != kRowSong) m.add(bpmOf(pj, pj.grounds[song]), (uint32_t)pj.grounds[song].bars * cap::kStepsPerBar);
    else rowTempos(pj, pj.rowLen, [&](int bpm, uint32_t steps) { m.add(bpm, steps); });
    return m;
}

class Collector : public NoteSink {
   public:
    Collector(const Project& pj, TempoMap& map) : pj_(pj), map_(map) { memset(heldLane_, 0xFF, sizeof heldLane_); }
    uint64_t base = 0;
    int count = 0;
    bool full = false;
    uint32_t notes[kLanes] = {};

    int32_t noteOn(const NoteStart& n, int offset) override {
        const int note = noteOut(pj_, n.lane, n.pitch, n.sampler != 0);
        int vel = (int)(n.vel01 * 127.0f + 0.5f);
        vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
        const uint64_t at = base + (uint64_t)offset;
        for (int i = 0; i < kHeld; ++i)   // the same note again: end it first
            if (heldLane_[i] == n.lane && heldNote_[i] == (uint8_t)note) end(i, at);
        const uint32_t tick = ticks(at);
        add(n.lane, 0x90, note, vel, tick);
        ++notes[n.lane];
        for (int i = 0; i < kHeld; ++i) {
            if (heldLane_[i] != 0xFF) continue;
            heldLane_[i] = n.lane;
            heldNote_[i] = (uint8_t)note;
            heldOn_[i] = tick;
            heldGen_[i] = ++gen_;
            return (int32_t)gen_ << 8 | i;
        }
        add(n.lane, 0x80, note, 0, tick + 1);   // too many at once: it still ends
        return -1;
    }
    void noteOff(int, int32_t handle, int offset) override {
        const int i = handle & 0xFF;
        if (handle < 0 || i >= kHeld || heldLane_[i] == 0xFF || heldGen_[i] != (uint32_t)handle >> 8) return;
        end(i, base + (uint64_t)offset);
    }
    void endAll(uint64_t at) {
        for (int i = 0; i < kHeld; ++i)
            if (heldLane_[i] != 0xFF) end(i, at);
    }

   private:
    static constexpr int kHeld = 128;
    uint32_t ticks(uint64_t sample) { return map_.tickOf(sample); }
    void end(int i, uint64_t sample) {
        const uint32_t tick = ticks(sample);
        add(heldLane_[i], 0x80, heldNote_[i], 0, tick > heldOn_[i] ? tick : heldOn_[i] + 1);   // a note has a length
        heldLane_[i] = 0xFF;
    }
    void add(int lane, int status, int note, int vel, uint32_t tick) {
        if (count >= kEvents) {
            full = true;
            return;
        }
        gEvents[count++] = Event{tick, (uint8_t)lane, (uint8_t)status, (uint8_t)note, (uint8_t)vel};
    }
    const Project& pj_;
    TempoMap& map_;
    uint8_t heldLane_[kHeld], heldNote_[kHeld];
    uint32_t heldOn_[kHeld] = {}, heldGen_[kHeld] = {}, gen_ = 0;
};

// The same result each time: the sequencer has its own seed and a transport of its own.
bool collect(Project& pj, int song, uint64_t len, Collector& c) {
    Transport& tp = *new (gTransport) Transport;   // some 4 KB: not on the main loop's stack
    if (song == kRowSong) {
        tp.songPlaying = 1;
        tp.startRow = 0;
    } else tp.pat = (uint8_t)song;
    tp.playing = 1;
    tp.playGen = 1;
    Sequencer* seq = new (gSequencer) Sequencer(pj, tp, c, (char*)gSequencer + sizeof(Sequencer));
    seq->setSampleRate(kRate);
    uint64_t at = 0;
    const uint64_t most = (uint64_t)(kMostSeconds * kRate);
    while (tp.playing && at < most && at < len && !c.full) {
        const int n = (int)std::min<uint64_t>(kBlock, len - at);   // the last block stops at the Ground's end
        c.base = at;
        seq->process(n, 0);
        at += n;
    }
    tp.playing = 0;   // what still sounds ends at its gate
    for (int i = 0; i < (int)(kRate * 4 / kBlock) && seq->pending() > 0 && !c.full; ++i) {   // a strum or a long gate
        c.base = at;
        seq->process(kBlock, 0);
        at += kBlock;
    }
    seq->process(kBlock, 0);   // stopping lets a song put the project back
    c.endAll(at);
    return !c.full;
}

bool laneEvents(const Project& pj, const Collector& c, int lane, uint32_t end, ByteSink& o) {
    const int out = channelOut(pj, lane);
    const uint8_t ch = (uint8_t)(out ? out - 1 : lane);   // MIDI off: still in the file
    uint32_t last = 0;
    bool ok = true;
    for (int i = 0; i < c.count && ok; ++i) {
        const Event& e = gEvents[i];
        if (e.lane != lane) continue;
        const uint32_t tick = e.tick < last ? last : e.tick;
        const uint8_t b[3] = {(uint8_t)(e.status | ch), e.note, e.vel};
        ok = delta(o, tick - last) && o.write(b, 3);
        last = tick;
    }
    return ok && delta(o, end > last ? end - last : 0);
}

}   // namespace

bool midiTooManyNotes() { return gTooMany; }

void midiExportInit() {
    if (gEvents) return;
    gEvents = reinterpret_cast<Event*>(workroom());
    gMap = new TempoMap;
    gSequencer = sideroom();
    gTransport = ::operator new(sizeof(Transport));
    gCollector = ::operator new(sizeof(Collector));
}

bool writeSongMidi(Project& pj, int song, const SampleLib* lib, ByteSink& out) {
    if (song == kRowSong ? !pj.rowLen : (song < 0 || song >= kGrounds)) return false;
    midiExportInit();
    stopSearch();   // it would go on in the sequencer's room
    gTooMany = false;
    TempoMap& map = tempoMap(pj, song);
    Collector& c = *new (gCollector) Collector(pj, map);   // 1.2 KB: not on the stack
    if (!collect(pj, song, map.samples(), c)) {
        gTooMany = true;
        return false;
    }
    const uint32_t end = map.ticks();   // rests and all, so every track ends with the song
    int tracks = 1;
    for (int l = 0; l < kLanes; ++l) tracks += c.notes[l] ? 1 : 0;

    bool ok =
        out.write("MThd", 4) && be32(out, 6) && be16(out, 1) && be16(out, (uint32_t)tracks) && be16(out, kMidiPpq);
    Counter head;
    const auto tempoTrack = [&](ByteSink& o) {   // the name, 4/4, then each tempo
        static const uint8_t kFourFour[] = {0x00, 0xFF, 0x58, 0x04, 0x04, 0x02, 0x18, 0x08},
                             kEnd[] = {0x00, 0xFF, 0x2F, 0x00};
        bool good = text(o, 0x03, pj.name) && o.write(kFourFour, sizeof kFourFour);
        uint32_t last = 0;
        map.each([&](uint32_t tick, int bpm) {
            const uint32_t usPerBeat = (uint32_t)(60000000.0 / bpm + 0.5);
            const uint8_t tempo[] = {
                0xFF, 0x51, 0x03, (uint8_t)(usPerBeat >> 16), (uint8_t)(usPerBeat >> 8), (uint8_t)usPerBeat};
            good = good && delta(o, tick - last) && o.write(tempo, sizeof tempo);
            last = tick;
        });
        return good && o.write(kEnd, sizeof kEnd);
    };
    tempoTrack(head);
    ok = ok && out.write("MTrk", 4) && be32(out, head.bytes) && tempoTrack(out);

    for (int l = 0; l < kLanes && ok; ++l) {
        if (!c.notes[l]) continue;
        Str<48> name;
        name.add("Lane ").num(l + 1);
        const Sound& so = pj.sounds[l];
        if (so.engine == core::unit::Sampler && lib && so.params[0] >= 0 && so.params[0] < lib->count)
            name.ch(' ').add(lib->items[so.params[0]].name);
        else name.add(" Part ").add(kPartName[l]);
        const auto track = [&](ByteSink& o) {
            static const uint8_t kEnd[] = {0xFF, 0x2F, 0x00};
            return text(o, 0x03, name.c_str()) && laneEvents(pj, c, l, end, o) && o.write(kEnd, sizeof kEnd);
        };
        Counter n;
        track(n);
        ok = out.write("MTrk", 4) && be32(out, n.bytes) && track(out);
    }
    return ok;
}

}   // namespace app
