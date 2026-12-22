#include "app/MidiExport.h"

#include "app/Row.h"

#include <algorithm>
#include <new>
#include <string.h>

#include "app/MidiMap.h"
#include "app/Sequencer.h"

namespace app {

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr uint32_t kMostSeconds = 4 * 3600;   // an end for a song that would not have one

struct Counter : ByteSink {
    uint32_t bytes = 0;
    bool write(const void*, size_t n) override { bytes += (uint32_t)n; return true; }
};

bool be32(ByteSink& o, uint32_t v) { const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}; return o.write(b, 4); }
bool be16(ByteSink& o, uint32_t v) { const uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v}; return o.write(b, 2); }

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
constexpr int kEvents = 2 * kMidiMostNotes;   // 384 KB, taken once (midiExportInit), like the sequencer beside it
Event* gEvents = nullptr;
void* gSequencer = nullptr;
void* gTransport = nullptr;   // the Transport a collection runs on
bool gTooMany = false;

// The file's tempo map: a stretch for each run of the song at one tempo (one for a Ground alone; a row has one a slot whose tempo
// differs from the slot before, and one every second step while a ramp moves it). Where it starts in samples and in the file's ticks, and how fast the ticks run in it.
struct Stretch {
    uint64_t sample;
    uint32_t tick;
    int bpm;
};
struct TempoMap {
    static constexpr int kMost = cap::kRowSlots * (lim::kRampBars.hi * cap::kStepsPerBar / 2 + 1);
    Stretch s[kMost];
    int n = 0;
    uint64_t samples = 0;   // the whole song
    uint32_t ticks = 0;
    double exact = 0;       // `samples`, before it is rounded
    void add(int bpm, uint32_t steps) {   // `steps` more at `bpm`
        if (!n || s[n - 1].bpm != bpm) s[n++] = Stretch{samples, ticks, bpm};
        exact += steps * (kRate * 60.0 / bpm / 4.0);
        samples = (uint64_t)(exact + 0.5);
        ticks += steps * kMidiPpq / 4;
    }
    uint32_t tickOf(uint64_t sample) const {
        int i = n - 1;
        while (i > 0 && s[i].sample > sample) --i;
        return s[i].tick + (uint32_t)((double)(sample - s[i].sample) * (kMidiPpq * s[i].bpm / (60.0 * kRate)) + 0.5);
    }
};
// `song`: a Ground, or the row once through (kRowSong).
TempoMap* gMap = nullptr;   // (33 KB, taken once as the events are)
const TempoMap& tempoMap(const Project& pj, int song) {
    TempoMap& m = *gMap;
    m.n = 0;
    m.samples = 0;
    m.ticks = 0;
    m.exact = 0;
    if (song != kRowSong) m.add(bpmOf(pj, pj.grounds[song]), (uint32_t)pj.grounds[song].bars * cap::kStepsPerBar);
    else rowTempos(pj, pj.rowLen, [&](int bpm, uint32_t steps) { m.add(bpm, steps); });
    return m;
}

// A lane that plays a tune is its notes in the file, also when it shares its channel: a trigger note would be one note over and over. It gets the
// first channel no lane is on; a kick or a hat that shares one stays its trigger note there.
bool tune(const Project& pj, int lane) {
    const Sound& s = pj.sounds[lane];
    return s.midiCh && lanesOnChannel(pj, s.midiCh) > 1 && roleDesc(s.role).autoFollow != Follow::Free;
}
int channelOf(const Project& pj, int lane) {   // 0..15
    const auto own = [&](int l) { return pj.sounds[l].midiCh ? pj.sounds[l].midiCh - 1 : l; };
    if (!tune(pj, lane)) return own(lane);
    uint32_t taken = 1u << 9;   // (General MIDI's drums)
    for (int l = 0; l < kLanes; ++l) taken |= 1u << own(l);
    for (int l = 0;; ++l) {
        if (!tune(pj, l)) continue;
        const int ch = __builtin_ctz(~taken);
        if (l == lane) return ch;
        taken |= 1u << ch;
    }
}

// The notes as they come off the sequencer, which hands them over in order of time
class Collector : public NoteSink {
   public:
    Collector(const Project& pj, const TempoMap& map) : pj_(pj), map_(map) { memset(heldLane_, 0xFF, sizeof heldLane_); }
    uint64_t base = 0;   // the block's first sample
    int count = 0;
    bool full = false;
    uint32_t notes[kLanes] = {};

    int32_t noteOn(const NoteStart& n, int offset) override {
        const int note = tune(pj_, n.lane) ? clampi(n.sampler ? 60 + n.pitch : n.pitch, 0, 127) : noteOut(pj_, n.lane, n.pitch, n.sampler != 0);
        int vel = (int)(n.vel01 * 127.0f + 0.5f);
        vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
        const uint64_t at = base + (uint64_t)offset;
        for (int i = 0; i < kHeld; ++i)   // the same note again: it ends first, as it does at the socket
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
        add(n.lane, 0x80, note, 0, tick + 1);   // more at once than any part plays: it still ends
        return -1;
    }
    void noteOff(int, int32_t handle, int offset) override {
        const int i = handle & 0xFF;
        if (handle < 0 || i >= kHeld || heldLane_[i] == 0xFF || heldGen_[i] != (uint32_t)handle >> 8) return;   // (ended already, by the same note again)
        end(i, base + (uint64_t)offset);
    }
    void endAll(uint64_t at) {
        for (int i = 0; i < kHeld; ++i) if (heldLane_[i] != 0xFF) end(i, at);
    }

   private:
    static constexpr int kHeld = 128;
    uint32_t ticks(uint64_t sample) const { return map_.tickOf(sample); }
    void end(int i, uint64_t sample) {
        const uint32_t tick = ticks(sample);
        add(heldLane_[i], 0x80, heldNote_[i], 0, tick > heldOn_[i] ? tick : heldOn_[i] + 1);   // (a note has a length, however short)
        heldLane_[i] = 0xFF;
    }
    void add(int lane, int status, int note, int vel, uint32_t tick) {
        if (count >= kEvents) { full = true; return; }
        gEvents[count++] = Event{tick, (uint8_t)lane, (uint8_t)status, (uint8_t)note, (uint8_t)vel};
    }
    const Project& pj_;
    const TempoMap& map_;
    uint8_t heldLane_[kHeld], heldNote_[kHeld];
    uint32_t heldOn_[kHeld] = {}, heldGen_[kHeld] = {}, gen_ = 0;
};

// The Ground once through, or the row (`song`: a Ground, or kRowSong). The same run each time: the sequencer starts from its own seed, on a
// transport of its own
bool collect(Project& pj, int song, uint64_t len, Collector& c) {
    Transport& tp = *new (gTransport) Transport;   // (some 4 KB: not on the main loop's stack, under the sequencer's own frames)
    if (song == kRowSong) { tp.songPlaying = 1; tp.startRow = 0; }
    else tp.pat = (uint8_t)song;
    tp.playing = 1;
    tp.playGen = 1;
    Sequencer* seq = new (gSequencer) Sequencer(pj, tp, c);
    seq->setSampleRate(kRate);
    uint64_t at = 0;
    const uint64_t most = (uint64_t)(kMostSeconds * kRate);
    while (tp.playing && at < most && at < len && !c.full) {
        const int n = (int)std::min<uint64_t>(kBlock, len - at);   // the last block stops at the Ground's end, not on the step after it
        c.base = at;
        seq->process(n, 0);
        at += n;
    }
    tp.playing = 0;   // the Ground's end, as a song's last row used to stop it: what is still sounding ends at its gate
    for (int i = 0; i < (int)(kRate * 4 / kBlock) && seq->pending() > 0 && !c.full; ++i) {   // what a strum or a long gate still has to end
        c.base = at;
        seq->process(kBlock, 0);
        at += kBlock;
    }
    seq->process(kBlock, 0);   // (stopped: a song leaves the project as it found it, on this transport's table)
    c.endAll(at);
    return !c.full;
}

// `end`: the delta to the end of the track goes in the file
bool laneEvents(const Project& pj, const Collector& c, int lane, uint32_t end, ByteSink& o) {
    const uint8_t ch = (uint8_t)channelOf(pj, lane);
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

}  // namespace

bool midiTooManyNotes() { return gTooMany; }

int laneFirstRow(const Project&, int, int) { return 0; }   // one Ground: its only row

void midiExportInit() {
    if (gEvents) return;
    gEvents = new Event[kEvents];
    gMap = new TempoMap;
    gSequencer = ::operator new(sizeof(Sequencer));
    gTransport = ::operator new(sizeof(Transport));
}

bool writeSongMidi(Project& pj, int song, const SampleLib* lib, ByteSink& out) {
    if (song == kRowSong ? !pj.rowLen : (song < 0 || song >= kGrounds)) return false;
    midiExportInit();
    gTooMany = false;
    const TempoMap& map = tempoMap(pj, song);   // each Ground's own tempo, as the sequencer plays it
    Collector c(pj, map);
    if (!collect(pj, song, map.samples, c)) { gTooMany = true; return false; }
    const uint32_t end = map.ticks;   // the song's last tick, rests and all, so that a track ends where it does
    int tracks = 1;
    for (int l = 0; l < kLanes; ++l) tracks += c.notes[l] ? 1 : 0;

    bool ok = out.write("MThd", 4) && be32(out, 6) && be16(out, 1) && be16(out, (uint32_t)tracks) && be16(out, kMidiPpq);
    Counter head;
    const auto tempoTrack = [&](ByteSink& o) {   // the name, 4/4, then a tempo where each stretch starts
        static const uint8_t kFourFour[] = {0x00, 0xFF, 0x58, 0x04, 0x04, 0x02, 0x18, 0x08}, kEnd[] = {0x00, 0xFF, 0x2F, 0x00};
        bool good = text(o, 0x03, pj.name) && o.write(kFourFour, sizeof kFourFour);
        uint32_t last = 0;
        for (int i = 0; i < map.n && good; ++i) {
            const uint32_t usPerBeat = (uint32_t)(60000000.0 / map.s[i].bpm + 0.5);
            const uint8_t tempo[] = {0xFF, 0x51, 0x03, (uint8_t)(usPerBeat >> 16), (uint8_t)(usPerBeat >> 8), (uint8_t)usPerBeat};
            good = delta(o, map.s[i].tick - last) && o.write(tempo, sizeof tempo);
            last = map.s[i].tick;
        }
        return good && o.write(kEnd, sizeof kEnd);
    };
    tempoTrack(head);
    ok = ok && out.write("MTrk", 4) && be32(out, head.bytes) && tempoTrack(out);

    for (int l = 0; l < kLanes && ok; ++l) {
        if (!c.notes[l]) continue;
        Str<48> name;
        name.add("Lane ").num(l + 1);
        const Sound& so = pj.sounds[l];
        if (so.engine == core::unit::Sampler && lib && so.params[0] >= 0 && so.params[0] < lib->count) name.ch(' ').add(lib->items[so.params[0]].name);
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

}  // namespace app
