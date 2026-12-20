#include "app/MidiMap.h"

namespace app {

int lanesOnChannel(const Project& pj, int ch) {
    int n = 0;
    for (int i = 0; i < kLanes; ++i) n += pj.sounds[i].midiCh == ch;
    return n;
}

bool routeIn(const Project& pj, int pattern, int ch, int note, MidiRoute& out) {
    if (ch < 1 || ch > 16 || pattern < 0 || pattern >= kGrounds) return false;
    const int shared = lanesOnChannel(pj, ch);
    for (int i = 0; i < kLanes; ++i) {
        if (pj.sounds[i].midiCh != ch) continue;
        if (shared > 1 && pj.sounds[i].midiNote != note) continue;
        out.lane = i;
        out.sampler = pj.sounds[i].engine == core::unit::Sampler;
        if (shared > 1) out.pitch = out.sampler ? 0 : pj.grounds[pattern].lanes[i].root;   // a trigger note: the lane's own sound
        else if (out.sampler) {   // as far as the sequencer transposes a sample
            const int d = note - pj.sounds[i].midiNote;
            out.pitch = d < -48 ? -48 : d > 48 ? 48 : d;
        } else out.pitch = note;
        return true;
    }
    return false;
}

int noteOut(const Project& pj, int lane, int pitch, bool sampler) {
    const Sound& m = pj.sounds[lane];
    int n;
    if (m.midiCh && lanesOnChannel(pj, m.midiCh) > 1) n = m.midiNote;   // a shared channel: the lane is its trigger note
    else n = sampler ? m.midiNote + pitch : pitch;
    return n < 0 ? 0 : n > 127 ? 127 : n;
}

}  // namespace app
