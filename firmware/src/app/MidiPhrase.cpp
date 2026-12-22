// A phrase from a Standard MIDI File (F05 #311): the reader. The rules are app/MidiPhrase.h's.
#include "app/MidiPhrase.h"

#include <string.h>

#include "app/Theory.h"

namespace app {
namespace {

constexpr int kDrumChannel = 9;                       // channel 10, General MIDI's drums
constexpr int kStepsPerQuarter = cap::kStepsPerBar / 4;
constexpr int kGatePerStep = 32;                      // lim::kGate's unit: 32nds of a step
constexpr int kNoteMin = 0, kNoteMax = 127;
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

// One track's notes onto the grid (a drum split: its channel-10 notes, by drum); false if none land in the first four bars.
bool readTrack(Reader r, uint32_t division, Role kind, bool split, Grid& g) {
    const uint32_t stepTicks = division / kStepsPerQuarter;
    const uint32_t limit = stepTicks * cap::kPhraseSteps;
    uint32_t t = 0;
    int status = 0;
    bool any = false;
    while (r.ok && r.p < r.end) {
        t += r.vlq();
        const int b = r.u8();
        if (b == 0xFF) { r.u8(); r.skip(r.vlq()); continue; }          // a meta event (end of track, tempo, names)
        if (b == 0xF0 || b == 0xF7) { r.skip(r.vlq()); continue; }      // sysex
        int d1;
        if (b & 0x80) { status = b; d1 = r.u8(); }
        else if (status) d1 = b;                                       // running status
        else return false;
        const int type = status & 0xF0, ch = status & 0x0F;
        const int d2 = (type == 0xC0 || type == 0xD0) ? 0 : r.u8();
        if (type != 0x90 && type != 0x80) continue;
        if (split && ch != kDrumChannel) continue;                     // a drum split: channel 10 only
        const int pitch = d1 & 0x7f;
        if (type == 0x80 || !d2) {                                     // note off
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
        h.vel = (uint8_t)d2;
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
bool hasDrums(Reader r) {
    int status = 0;
    while (r.ok && r.p < r.end) {
        r.vlq();
        int b = r.u8();
        if (b == 0xFF) { r.u8(); r.skip(r.vlq()); continue; }
        if (b == 0xF0 || b == 0xF7) { r.skip(r.vlq()); continue; }
        if (b & 0x80) { status = b; r.u8(); }
        else if (!status) return false;
        const int type = status & 0xF0;
        const int d2 = (type == 0xC0 || type == 0xD0) ? 0 : r.u8();
        if (type == 0x90 && d2 && (status & 0x0F) == kDrumChannel) return true;
    }
    return false;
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

Grid* gGrid = nullptr;   // ~1.8 KB, taken once: the board's SDRAM heap gives nothing back, and its RAM_D1 has no room for a static one
}  // namespace

void midiPhrasesInit() { if (!gGrid) gGrid = new Grid; }

int midiPhrases(const uint8_t* data, size_t n, const MidiPhraseOpts& o, Phrase* out) {
    // the KIND asked for as a phrase KIND: RIDE reads as HAT, TOM as PERC, PAD (which has none) as CHORD
    const Role asked = roleDesc((uint8_t)o.kind).phraseKind, kind = o.kind == Role::None ? Role::None : asked == Role::None ? Role::Chord : asked;
    Reader r{data, data + n};
    if (n < 14 || r.be(4) != 0x4D546864u || r.be(4) != 6) return 0;   // count-ok: "MThd" and its length, the SMF header
    r.be(2);                                                             // format: 0 or 1 read alike; 2 reads its first track
    const int tracks = (int)r.be(2);
    const uint32_t division = r.be(2);
    if (!r.ok || (division & 0x8000) || division < (uint32_t)kStepsPerQuarter) return 0;   // SMPTE time, or too coarse for 16ths
    midiPhrasesInit();
    Grid& g = *gGrid;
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
        const Role melodic = kind == Role::None ? Role::Lead : kind;
        int first = kNoNote;
        for (int s = 0; s < len16 && first == kNoNote; ++s) first = g.steps[0][s].pitch;
        const int tonic = first == kNoNote ? 0 : laneTonic(first, o.key);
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
                st.flags = kStepOn;
                st.vel = (uint8_t)clampi(h.vel, lim::kVel.lo, lim::kVel.hi);
                st.micro = h.micro;
                if (h.len) st.gate = (uint8_t)clampi((int)((h.len * kGatePerStep + stepTicks / 2) / stepTicks), lim::kGate.lo, lim::kGate.hi);
                if (!split && !drumKind) {
                    const int v = roleDesc((uint8_t)melodic).autoFollow == Follow::Key ? degreeOf(h.pitch, tonic, o.key, o.scale)
                                                                                       : notchOf(scaleNote(h.pitch, o.key, o.scale), tonic, o.scale);
                    st.note = (int8_t)clampi(v, lim::kNote.lo, lim::kNote.hi);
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
