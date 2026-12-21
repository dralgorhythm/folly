// A Standard MIDI File in memory, for the phrase reader's tests and fuzzer (app/MidiPhrase.h): format 1, a tempo track, then the note tracks.
#pragma once
#include <stdint.h>

#include <vector>

namespace smf {

struct Note {
    uint32_t at, len;   // ticks
    uint8_t pitch, vel, ch;
};

inline void be(std::vector<uint8_t>& o, uint32_t v, int bytes) {
    while (bytes--) o.push_back((uint8_t)(v >> (8 * bytes)));
}
inline void vlq(std::vector<uint8_t>& o, uint32_t v) {
    uint8_t b[5];
    int n = 0;
    do { b[n++] = (uint8_t)(v & 0x7f); v >>= 7; } while (v);
    while (n--) o.push_back((uint8_t)(b[n] | (n ? 0x80 : 0)));
}
// One track: note-ons and note-offs (as note-on velocity 0, in running status where it can), in time order.
inline std::vector<uint8_t> track(const std::vector<Note>& notes) {
    struct Ev { uint32_t t; uint8_t s, a, b; };
    std::vector<Ev> ev;
    for (const Note& n : notes) {
        ev.push_back({n.at, (uint8_t)(0x90 | n.ch), n.pitch, n.vel});
        ev.push_back({n.at + n.len, (uint8_t)(0x90 | n.ch), n.pitch, 0});
    }
    for (size_t i = 1; i < ev.size(); ++i)   // stable insertion sort by time, offs before ons at the same tick
        for (size_t j = i; j > 0 && (ev[j].t < ev[j - 1].t || (ev[j].t == ev[j - 1].t && !ev[j].b && ev[j - 1].b)); --j) std::swap(ev[j], ev[j - 1]);
    std::vector<uint8_t> body;
    uint32_t t = 0;
    int status = -1;
    for (const Ev& e : ev) {
        vlq(body, e.t - t);
        t = e.t;
        if (e.s != status) body.push_back(e.s);
        status = e.s;
        body.push_back(e.a);
        body.push_back(e.b);
    }
    body.insert(body.end(), {0x00, 0xFF, 0x2F, 0x00});
    std::vector<uint8_t> o = {'M', 'T', 'r', 'k'};
    be(o, (uint32_t)body.size(), 4);
    o.insert(o.end(), body.begin(), body.end());
    return o;
}
inline std::vector<uint8_t> file(int division, const std::vector<std::vector<Note>>& tracks) {
    std::vector<uint8_t> o = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1};
    be(o, (uint32_t)tracks.size() + 1, 2);
    be(o, (uint32_t)division, 2);
    const std::vector<uint8_t> tempo = {'M', 'T', 'r', 'k', 0, 0, 0, 11, 0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20, 0x00, 0xFF, 0x2F, 0x00};
    o.insert(o.end(), tempo.begin(), tempo.end());
    for (const auto& t : tracks) {
        const std::vector<uint8_t> b = track(t);
        o.insert(o.end(), b.begin(), b.end());
    }
    return o;
}

}  // namespace smf
