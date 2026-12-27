#include "app/MidiMap.h"

#include "app/Roles.h"

namespace app {

constexpr int kMiddleC = 60;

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

static bool tune(const Sound& s) {
    const RoleGroup g = roleDesc(s.role).group;
    if (g == RoleGroup::None) return s.engine != core::kNoUnit && s.engine != core::unit::Sampler;   // (no role: a synth is a lead, as PRINT takes it)
    return g == RoleGroup::Harmony || g == RoleGroup::Air;
}

bool leavesDrums(const Project& pj, int lane) {
    return lane >= kDrumLane && !pj.sounds[lane].out.ch && pj.sounds[lane].midiCh == kDrumChannel && tune(pj.sounds[lane]) && lanesOnChannel(pj, kDrumChannel) > 1;
}

int channelOut(const Project& pj, int lane) {
    if (const int own = pj.sounds[lane].out.ch) return own;
    if (!leavesDrums(pj, lane)) return pj.sounds[lane].midiCh;
    uint32_t taken = 1u | 1u << kDrumChannel;   // a bit per channel (0 is off)
    for (const Sound& s : pj.sounds) taken |= 1u << s.midiCh | 1u << s.out.ch;
    for (int l = kDrumLane;; ++l) {
        if (!leavesDrums(pj, l)) continue;
        int ch = l + 1;   // the lane's own number where it is free, so it doesn't move with what the lanes beside it play
        while (taken >> ch & 1) ch = ch % lim::kMidiCh.hi + 1;
        if (l == lane) return ch;
        taken |= 1u << ch;
    }
}

int noteOut(const Project& pj, int lane, int pitch, bool sampler) {
    const Sound& m = pj.sounds[lane];
    int n;
    if (m.out.note) return m.out.note - 1;
    if (leavesDrums(pj, lane)) n = sampler ? kMiddleC + pitch : pitch;   // (its trigger note is a drum's: a sample's own pitch goes out as middle C)
    else if (!m.out.ch && m.midiCh && lanesOnChannel(pj, m.midiCh) > 1) n = m.midiNote;   // a shared channel: the lane is its trigger note
    else n = sampler ? m.midiNote + pitch : pitch;
    return n < 0 ? 0 : n > 127 ? 127 : n;
}

}  // namespace app
