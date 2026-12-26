// A phrase from a Standard MIDI File (F05 #311): the reader. The rules are app/MidiPhrase.h's.
#include "app/MidiPhrase.h"

#include <string.h>

#include "app/ChordKeys.h"
#include "app/Theory.h"

namespace app {
namespace {

constexpr int kDrumChannel = 9;                       // channel 10, General MIDI's drums
constexpr int kStepsPerQuarter = cap::kStepsPerBar / 4;
constexpr int kNoteMax = 127;
constexpr int kNoNote = -1;

// General MIDI drum notes by the phrase they go to.
enum Drum { DR_KICK, DR_SNARE, DR_HAT, DR_PERC, kDrums };
constexpr Role kDrumKind[kDrums] = {Role::Kick, Role::Snare, Role::Hat, Role::Perc};
constexpr char kDrumTag[kDrums] = {'K', 'S', 'H', 'P'};
Drum drumOf(int note) {
    switch (note) {
        case 35: case 36: return DR_KICK;                                    // count-ok: General MIDI note numbers
        case 37: case 38: case 39: case 40: return DR_SNARE;                 // count-ok: General MIDI note numbers
        case 42: case 44: case 46: case 51: case 59: return DR_HAT;          // count-ok: General MIDI note numbers (hats and rides)
        default: return DR_PERC;
    }
}

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;
    int u8() { if (p >= end) { ok = false; return 0; } return *p++; }
    uint32_t be(int bytes) { uint32_t v = 0; while (bytes--) v = v << 8 | (uint32_t)u8(); return v; }
    uint32_t vlq() {   // a variable-length quantity, at most 4 bytes
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {   // count-ok: the SMF spec's VLQ length
            const int b = u8();
            v = v << 7 | (uint32_t)(b & 0x7f);
            if (!(b & 0x80)) return v;
        }
        ok = false;
        return 0;
    }
    void skip(uint32_t n) { if (n > (uint32_t)(end - p)) { ok = false; p = end; } else p += n; }
};

// A note as the grid sees it.
struct Hit {
    int8_t pitch = kNoNote;
    uint8_t vel = 0;
    int8_t micro = 0;
    uint16_t len = 0;   // ticks, 0 until its note-off
};

struct Grid {
    Hit steps[kDrums][cap::kPhraseSteps];   // one row a drum, or row 0 for a melodic phrase
    int8_t openStep[kNoteMax + 1];          // where a sounding pitch started: its step (-1: not sounding), row and tick
    uint8_t openRow[kNoteMax + 1];
    uint32_t openTick[kNoteMax + 1];
    int lastStep = 0;
    void clear() {
        for (auto& row : steps)
            for (Hit& h : row) h = Hit{};
        memset(openStep, -1, sizeof openStep);
        lastStep = 0;
    }
};

// A track's note-ons and note-offs, one at a time; everything else in it is passed over.
struct Notes {
    Reader r;
    uint32_t t = 0;   // ticks from the track's start
    int status = 0, ch = 0, pitch = 0, vel = 0;   // vel 0: a note-off
    explicit Notes(const Reader& track) : r(track) {}
    bool next() {   // false: the track's end, or bytes that make no sense
        while (r.ok && r.p < r.end) {
            t += r.vlq();
            const int b = r.u8();
            if (b == 0xFF) { r.u8(); r.skip(r.vlq()); continue; }          // a meta event (end of track, tempo, names)
            if (b == 0xF0 || b == 0xF7) { r.skip(r.vlq()); continue; }      // sysex
            int d1;
            if (b & 0x80) { status = b; d1 = r.u8(); }
            else if (status) d1 = b;                                       // running status
            else return false;
            const int type = status & 0xF0;
            const int d2 = (type == 0xC0 || type == 0xD0) ? 0 : r.u8();
            if (type != 0x90 && type != 0x80) continue;
            ch = status & 0x0F;
            pitch = d1 & 0x7f;
            vel = type == 0x90 ? d2 : 0;
            return true;
        }
        return false;
    }
};

// One track's notes onto the grid (a drum split: its channel-10 notes, by drum); false if none land in the first four bars.
bool readTrack(const Reader& track, uint32_t division, Role kind, bool split, Grid& g) {
    const uint32_t stepTicks = division / kStepsPerQuarter;
    const uint32_t limit = stepTicks * cap::kPhraseSteps;
    bool any = false;
    for (Notes n(track); n.next();) {
        if (split && n.ch != kDrumChannel) continue;                       // a drum split: channel 10 only
        const uint32_t t = n.t;
        const int pitch = n.pitch;
        if (!n.vel) {                                                      // note off
            const int s = g.openStep[pitch];
            if (s >= 0) {
                Hit& h = g.steps[g.openRow[pitch]][s];
                const uint32_t dur = t - g.openTick[pitch];
                if (h.pitch == pitch && !h.len) h.len = (uint16_t)(dur > 0xffff ? 0xffff : dur ? dur : 1);
                g.openStep[pitch] = -1;
            }
            continue;
        }
        if (t >= limit) continue;
        const int s = (int)((t + stepTicks / 2) / stepTicks);
        if (s >= cap::kPhraseSteps) continue;
        const int row = split ? (int)drumOf(pitch) : 0;
        Hit& h = g.steps[row][s];
        const bool take = h.pitch == kNoNote || (kind == Role::Bass ? pitch < h.pitch : pitch > h.pitch);
        if (!take) continue;
        h.pitch = (int8_t)pitch;
        h.vel = (uint8_t)n.vel;
        h.micro = (int8_t)clampi(((int)t - s * (int)stepTicks) * cap::kTicksPerStep / (int)stepTicks, lim::kMicro.lo, lim::kMicro.hi);
        h.len = 0;
        g.openStep[pitch] = (int8_t)s;
        g.openRow[pitch] = (uint8_t)row;
        g.openTick[pitch] = t;
        if (s + 1 > g.lastStep) g.lastStep = s + 1;
        any = true;
    }
    return any;
}

// Any note on channel 10 in the track?
bool hasDrums(const Reader& track) {
    for (Notes n(track); n.next();)
        if (n.vel && n.ch == kDrumChannel) return true;
    return false;
}

// ---- the file's chords: the one each bar sounds longest, for as many bars as a progression has slots
constexpr int kPcs = 12;   // pitch classes
struct Bars {
    uint32_t heard[cap::kPhraseChords][kPcs];   // ticks each pitch class sounds in the bar
    int8_t low[cap::kPhraseChords][kPcs];       // the lowest note of that class
    uint32_t on[kNoteMax + 1];                // where a sounding note started, + 1 (0: not sounding)
    uint8_t struck[cap::kPhraseSteps];        // notes that start on each step
    uint32_t end;
    void clear() { memset(this, 0, sizeof *this); }
};

// `pitch` sounded from `from` to `to`, into its bars. A bar's second half counts half: where the chord changes inside a bar, the first has it.
void sounded(Bars& b, int pitch, uint32_t from, uint32_t to, uint32_t barTicks) {
    const int pc = pitch % kPcs;
    for (uint32_t bar = from / barTicks; bar < (uint32_t)cap::kPhraseChords && bar * barTicks < to; ++bar) {
        const uint32_t lo = bar * barTicks, mid = lo + barTicks / 2, hi = lo + barTicks;
        const uint32_t a = from > lo ? from : lo, z = to < hi ? to : hi;
        const uint32_t first = a < mid ? (z < mid ? z : mid) - a : 0, second = z > mid ? z - (a > mid ? a : mid) : 0;
        if (!b.heard[bar][pc] || pitch < b.low[bar][pc]) b.low[bar][pc] = (int8_t)pitch;
        b.heard[bar][pc] += 2 * first + second;   // count-ok: the two halves' weights
    }
}

// The track's chords in the project's key: false if it is not a chord part. `asked`: its folder says CHORD, else most of its hits must be chords.
bool readChords(const Reader& track, uint32_t division, int key, int scale, bool asked, Bars& b, PhraseChords& out) {
    const uint32_t stepTicks = division / kStepsPerQuarter, barTicks = stepTicks * cap::kStepsPerBar;
    b.clear();
    for (Notes n(track); n.next();) {
        if (n.ch == kDrumChannel) continue;
        uint32_t& on = b.on[n.pitch];
        if (on) { sounded(b, n.pitch, on - 1, n.t, barTicks); on = 0; if (n.t > b.end) b.end = n.t; }
        if (!n.vel || n.t >= barTicks * cap::kPhraseChords) continue;
        on = n.t + 1;
        const uint32_t s = (n.t + stepTicks / 2) / stepTicks;
        if (s < (uint32_t)cap::kPhraseSteps && b.struck[s] < kTriad) ++b.struck[s];
    }
    int hits = 0, chords = 0;
    for (const uint8_t k : b.struck) { hits += k > 0; chords += k == kTriad; }
    if (!asked && chords * 2 <= hits) return false;
    ChordSlot bar[cap::kPhraseChords] = {};
    int bars = (int)((b.end + barTicks - 1) / barTicks), known = -1;
    bars = clampi(bars, 0, cap::kPhraseChords);
    for (int i = 0; i < bars; ++i) {
        uint32_t most = 0;
        for (const uint32_t h : b.heard[i]) most = h > most ? h : most;
        NoteSet set;
        int n = 0;
        for (int pc = 0; pc < kPcs; ++pc)
            if (most && b.heard[i][pc] > most / 2) { set.set(b.low[i][pc]); ++n; }
        const FoundChord c = n >= kTriad ? chordOf(set, key, scale) : FoundChord{};
        if (!c.ok()) { if (known >= 0) bar[i] = bar[i - 1]; continue; }   // (a rest, or no chord of the key: the one before goes on)
        bar[i] = ChordSlot{(uint8_t)c.degree, (uint8_t)(c.borrow ? kSlotBorrow : 0)};
        if (known < 0) for (int k = 0; k < i; ++k) bar[k] = bar[i];   // (a bar before the first chord: it is that chord's)
        known = i;
    }
    if (known < 0) return false;
    const auto same = [&](int x, int y) { return bar[x].degree == bar[y].degree && bar[x].flags == bar[y].flags; };
    int len = bars;   // the shortest loop that is the whole of it
    for (int p = 1; p < len; ++p) {
        bool loops = bars % p == 0;
        for (int i = p; i < bars && loops; ++i) loops = same(i, i - p);
        if (loops) len = p;
    }
    int rate = len;   // the most bars a chord that every change falls on
    for (bool fits = false; !fits; rate -= !fits) {
        fits = len % rate == 0;
        for (int i = 0; i < len && fits; ++i) fits = same(i, i - i % rate);
    }
    memset(&out, 0, sizeof out);
    out.length = (uint8_t)(len / rate);
    out.rate = (uint8_t)rate;
    for (int i = 0; i < out.length; ++i) out.slots[i] = bar[i * rate];
    return true;
}

// The degree of `pitch` from `tonic` in `scale`, by its nearest scale note.
int degreeOf(int pitch, int tonic, int key, int scale) {
    const int m = scaleNote(pitch, key, scale);
    const int n = scaleSteps(scale);
    int d = n * floorDiv(m - tonic, 12);
    while (degreeNote(tonic, scale, d) < m) ++d;
    while (degreeNote(tonic, scale, d) > m) --d;
    return d;
}

// A pitch as a chord tone of the key's I triad, counted up from `tonic` (0 root, 1 third, 2 fifth, 3 the next root): the nearest, ties low.
int notchOf(int pitch, int tonic, int scale) {
    constexpr int kThirdMinor = 3, kThirdMajor = 4, kFifth = 7, kOctave = 12;
    const int iv[kTriad + 1] = {0, scaleHas(scale, kThirdMinor) && !scaleHas(scale, kThirdMajor) ? kThirdMinor : kThirdMajor, kFifth, kOctave};
    const int oct = floorDiv(pitch - tonic, kOctave), pc = mod(pitch - tonic, kOctave);
    int best = 0;
    for (int i = 1; i <= kTriad; ++i)
        if ((pc > iv[i] ? pc - iv[i] : iv[i] - pc) < (pc > iv[best] ? pc - iv[best] : iv[best] - pc)) best = i;
    return oct * kTriad + best;
}

void name(Phrase& ph, const char* base, int tag) {
    int i = 0;
    const int room = kPhraseName - 1 - (tag ? 2 : 0);
    for (; base && base[i] && i < room; ++i) {
        const char c = base[i];
        ph.name[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : (c >= ' ' && c <= '~') ? c : ' ';
    }
    if (tag) { ph.name[i++] = ' '; ph.name[i++] = (char)tag; }
}

struct Work { Grid grid; Bars bars; };
Work* gWork = nullptr;   // ~3 KB, taken once: the board's SDRAM heap gives nothing back, and its RAM_D1 has no room for a static one
}  // namespace

void midiPhrasesInit() { if (!gWork) gWork = new Work; }

int midiPhrases(const uint8_t* data, size_t n, const MidiPhraseOpts& o, Phrase* out, PhraseChords* chords) {
    // the KIND asked for as a phrase KIND: RIDE reads as HAT, TOM as PERC, PAD (which has none) as CHORD
    const Role asked = roleDesc((uint8_t)o.kind).phraseKind, kind = o.kind == Role::None ? Role::None : asked == Role::None ? Role::Chord : asked;
    Reader r{data, data + n};
    if (n < 14 || r.be(4) != 0x4D546864u || r.be(4) != 6) return 0;   // count-ok: "MThd" and its length, the SMF header
    r.be(2);                                                             // format: 0 or 1 read alike; 2 reads its first track
    const int tracks = (int)r.be(2);
    const uint32_t division = r.be(2);
    if (!r.ok || (division & 0x8000) || division < (uint32_t)kStepsPerQuarter) return 0;   // SMPTE time, or too coarse for 16ths
    midiPhrasesInit();
    Grid& g = gWork->grid;
    if (chords) chords->length = 0;
    int made = 0;
    for (int t = 0; t < tracks && r.ok && r.p + 8 <= r.end; ++t) {
        const uint32_t tag = r.be(4), len = r.be(4);
        if (len > (uint32_t)(r.end - r.p)) break;
        Reader tr{r.p, r.p + len};
        r.skip(len);
        if (tag != 0x4D54726Bu) continue;   // "MTrk"; any other chunk is skipped
        const bool drumKind = kind == Role::Kick || kind == Role::Snare || kind == Role::Hat || kind == Role::Perc;
        const bool split = kind == Role::None && hasDrums(tr);
        g.clear();
        if (!readTrack(tr, division, kind, split, g)) continue;
        const int len16 = clampi((g.lastStep + cap::kStepsPerBar - 1) / cap::kStepsPerBar * cap::kStepsPerBar, 1, cap::kPhraseSteps);
        const uint32_t stepTicks = division / kStepsPerQuarter;
        PhraseChords found{};
        const bool chordal = !split && (kind == Role::None || kind == Role::Chord) && readChords(tr, division, o.key, o.scale, kind == Role::Chord, gWork->bars, found);
        if (chordal && chords) *chords = found;
        const Role melodic = chordal ? Role::Chord : kind == Role::None ? Role::Lead : kind;
        int first = kNoNote;
        for (int s = 0; s < len16 && first == kNoNote; ++s) first = g.steps[0][s].pitch;
        const int tonic = first == kNoNote ? 0 : laneTonic(first, o.key);
        // A melody in the song's key keeps its notes outside the scale (a blue note, a passing sharp). One from another key is fitted to the
        // song's scale whole, as every file was: the same folder serves every song. In the key: three notes of four are the scale's.
        constexpr int kInKeyOf = 4, kInKey = 3;
        int inScale = 0, notes = 0;
        for (int s = 0; s < len16; ++s)
            if (g.steps[0][s].pitch != kNoNote) { ++notes; inScale += scaleNote(g.steps[0][s].pitch, o.key, o.scale) == g.steps[0][s].pitch; }
        const bool inKey = inScale * kInKeyOf >= notes * kInKey;
        for (int row = 0; row < (split ? (int)kDrums : 1); ++row) {
            Phrase& ph = out[made];
            memset(&ph, 0, sizeof ph);
            bool any = false;
            for (int s = 0; s < len16; ++s) {
                StepCore& st = ph.steps[s];
                freshStep(st, kGatePerStep / 2);
                const Hit& h = g.steps[row][s];
                if (h.pitch == kNoNote) continue;
                any = true;
                setStepOn(st, true);
                st.vel = (uint8_t)clampi(h.vel, lim::kVel.lo, lim::kVel.hi);
                st.micro = h.micro;
                if (h.len) st.gate = gateOf((int)((h.len * kGatePerStep + stepTicks / 2) / stepTicks));
                if (!split && !drumKind && !chordal) {   // (a chord part's hits are the Ground's chord: note 0)
                    // Its note outside the scale keeps its semitone beside the degree it is nearest to. A part that counts chord tones holds
                    // chord tones alone, as before: it has only the key's I triad to be read against, and a semitone beside one would be a guess.
                    const bool degrees = inKey && roleDesc((uint8_t)melodic).autoFollow == Follow::Key;
                    const int beside = h.pitch - scaleNote(h.pitch, o.key, o.scale);
                    const int v = roleDesc((uint8_t)melodic).autoFollow == Follow::Key ? degreeOf(h.pitch, tonic, o.key, o.scale) : notchOf(scaleNote(h.pitch, o.key, o.scale), tonic, o.scale);
                    setPhraseNotch(st, clampi(v, lim::kNote.lo, lim::kNote.hi), degrees && beside >= -1 && beside <= 1 ? beside : 0);
                }
            }
            if (!any) continue;
            ph.id = (uint16_t)(o.id + made);
            ph.kind = (uint8_t)(split ? kDrumKind[row] : melodic);
            ph.len = (uint8_t)len16;
            name(ph, o.name, split ? kDrumTag[row] : 0);
            sanitize(ph);
            ++made;
        }
        break;   // the first track with notes
    }
    return made;
}

}  // namespace app
