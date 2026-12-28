#include "app/MidiMap.h"

#include "app/Roles.h"
#include "app/Transport.h"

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
        // a trigger note: the lane's own sound
        if (shared > 1) out.pitch = out.sampler ? 0 : pj.grounds[pattern].lanes[i].root;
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
    // no role: a synth is a lead, as PRINT takes it
    if (g == RoleGroup::None) return s.engine != core::kNoUnit && s.engine != core::unit::Sampler;
    return g == RoleGroup::Harmony || g == RoleGroup::Air;
}

bool leavesDrums(const Project& pj, int lane) {
    return lane >= kDrumLane && !pj.sounds[lane].out.ch && pj.sounds[lane].midiCh == kDrumChannel &&
        tune(pj.sounds[lane]) && lanesOnChannel(pj, kDrumChannel) > 1;
}

int channelOut(const Project& pj, int lane) {
    if (const int own = pj.sounds[lane].out.ch) return own;
    if (!leavesDrums(pj, lane)) return pj.sounds[lane].midiCh;
    uint32_t taken = 1u | 1u << kDrumChannel;   // a bit per channel; 0 is off
    for (const Sound& s : pj.sounds) taken |= 1u << s.midiCh | 1u << s.out.ch;
    for (int l = kDrumLane;; ++l) {
        if (!leavesDrums(pj, l)) continue;
        int ch = l + 1;   // its own number where free, so it doesn't move with the lanes beside it
        while (taken >> ch & 1) ch = ch % lim::kMidiCh.hi + 1;
        if (l == lane) return ch;
        taken |= 1u << ch;
    }
}

int noteOut(const Project& pj, int lane, int pitch, bool sampler) {
    const Sound& m = pj.sounds[lane];
    int n;
    if (m.out.note) return m.out.note - 1;
    // its trigger note is a drum's: a sample's own pitch goes out as middle C
    if (leavesDrums(pj, lane)) n = sampler ? kMiddleC + pitch : pitch;
    // a shared channel: the lane is its trigger note
    else if (!m.out.ch && m.midiCh && lanesOnChannel(pj, m.midiCh) > 1) n = m.midiNote;
    else n = sampler ? m.midiNote + pitch : pitch;
    return n < 0 ? 0 : n > 127 ? 127 : n;
}

DBOY_COLD bool laneSends(const Project& pj, const Transport& tp, int lane) {
    return (tp.wires.sends() & wires::kNotes) && channelOut(pj, lane) && pj.sounds[lane].out.plays != PLAYS_HERE &&
        !laneMuted(pj, tp, lane);
}
DBOY_COLD uint8_t drumOf(const Sound& s) {
    int note = s.midiNote;
    switch ((Role)s.role) {   // General MIDI's drums
        case Role::Kick: note = 36; break;
        case Role::Snare: note = 38; break;
        case Role::Hat: note = 42; break;
        case Role::Ride: note = 51; break;
        case Role::Perc: note = 39; break;
        case Role::Tom: note = 45; break;
        default: break;
    }
    return (uint8_t)(note + 1);
}
DBOY_COLD const char* drumName(int note) {
    static const char* const kDrums[] = {"KICK", "RIM", "SNARE",    "CLAP", "SNARE", "TOM",   "HAT", "TOM",
                                         "HAT",  "TOM", "OPEN HAT", "TOM",  "TOM",   "CRASH", "TOM", "RIDE"};
    constexpr int kFirst = 36;   // General MIDI's bass drum
    return note >= kFirst && note < kFirst + (int)(sizeof(kDrums) / sizeof(kDrums[0])) ? kDrums[note - kFirst]
                                                                                       : nullptr;
}

}   // namespace app
