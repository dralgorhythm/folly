// How the four sockets are used: who leads, how fast the SYNC sockets count, what goes out. The instrument's own, never a song's: a loaded song changes
// none of it, and it is kept in MY FOLLY/CABLES.TXT. A new setting is a row at the end of kWires. The panel writes a value, the audio interrupt reads it:
// a byte each, and no two have to change together. The file keeps a choice by its place in its list, so a list grows at its end too (ctest app holds them). Who leads and why: docs/MIDI.md.
#pragma once
#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"
#include "core/Cold.h"

namespace app {

enum class Wire : uint8_t { ClockIn, PulsesIn, RateIn, Sends, RateOut, PulsesOut, KeysPlay, Thru, SongChange, ChordsOn, Count };
constexpr int kWireCount = (int)Wire::Count;

struct WireDef {
    const char* name;            // the knob's label, and the file's word: renamed, a kept setting is forgotten
    uint8_t top, start;          // 0..top; what a new instrument has
    const char* const* choices;  // null: a channel, 0 is OFF
};

namespace wires {
inline constexpr const char* kFollow[] = {"IGNORE", "FOLLOW"};
inline constexpr const char* kRates[] = {"1 A BEAT", "2 A BEAT", "4 A BEAT", "8 A BEAT", "24 A BEAT", "48 A BEAT"};
inline constexpr uint8_t kRate[] = {1, 2, 4, 8, 24, 48};
inline constexpr const char* kSends[] = {"ALL", "CLOCK+START", "NOTES+CLOCK", "NOTES", "OFF"};
enum SendBit : uint8_t { kNotes = 1, kClock = 2, kStart = 4 };
inline constexpr uint8_t kSendBits[] = {kNotes | kClock | kStart, kClock | kStart, kNotes | kClock, kNotes, 0};
enum Pulses : uint8_t { WithPlay, Always, Never };
inline constexpr const char* kPulses[] = {"WITH PLAY", "ALWAYS", "OFF"};
inline constexpr const char* kKeys[] = {"LANE ON SCREEN", "BY CHANNEL"};
inline constexpr const char* kOnOff[] = {"OFF", "ON"};
}  // namespace wires

inline constexpr WireDef kWires[] = {
    {"CLOCK IN", 1, 0, wires::kFollow},
    {"PULSES IN", 1, 0, wires::kFollow},
    {"RATE IN", 5, 1, wires::kRates},
    {"SENDS", 4, 0, wires::kSends},
    {"RATE OUT", 5, 1, wires::kRates},
    {"PULSES OUT", 2, wires::WithPlay, wires::kPulses},
    {"KEYS PLAY", 1, 0, wires::kKeys},
    {"THRU", 1, 0, wires::kOnOff},
    {"SONG CHANGE", 1, 0, wires::kOnOff},
    {"CHORDS ON", 16, 16, nullptr},
};
static_assert(sizeof(kWires) / sizeof(kWires[0]) == (size_t)kWireCount, "a row a setting");

class Wires {
   public:
    Wires() { reset(); }
    Wires(const Wires& o) { *this = o; }
    Wires& operator=(const Wires& o) { for (int i = 0; i < kWireCount; ++i) v_[i] = o.v_[i]; return *this; }
    bool operator==(const Wires& o) const { for (int i = 0; i < kWireCount; ++i) if (v_[i] != o.v_[i]) return false; return true; }

    int get(Wire w) const { return v_[(int)w]; }
    void set(Wire w, int v) { const int top = kWires[(int)w].top; v_[(int)w] = (uint8_t)(v < 0 ? 0 : v > top ? top : v); }
    void reset() { for (int i = 0; i < kWireCount; ++i) v_[i] = kWires[i].start; }

    int rateIn() const { return wires::kRate[get(Wire::RateIn)]; }
    int rateOut() const { return wires::kRate[get(Wire::RateOut)]; }
    int sends() const { return wires::kSendBits[get(Wire::Sends)]; }

    // The file: a line a setting, its name and its number. A line that is none is passed over, and a setting with no line is as a new instrument has it.
    static constexpr int kTextMax = kWireCount * 16;   // count-ok: the longest line is "PULSES OUT 2\n"
    template <int N>
    void print(Str<N>& out) const { for (int i = 0; i < kWireCount; ++i) out.add(kWires[i].name).ch(' ').num(v_[i]).ch('\n'); }
    DBOY_COLD void parse(const char* t) {
        reset();
        if (!strncmp(t, "\xEF\xBB\xBF", 3)) t += 3;   // count-ok: the mark some editors put before a text
        while (*t) {
            for (int i = 0; i < kWireCount; ++i) {
                const size_t n = strlen(kWires[i].name);
                if (strncmp(t, kWires[i].name, n) || t[n] != ' ' || t[n + 1] < '0' || t[n + 1] > '9') continue;
                int v = 0;
                for (const char* p = t + n + 1; *p >= '0' && *p <= '9'; ++p) if (v <= kWires[i].top) v = v * 10 + (*p - '0');
                if (v <= kWires[i].top) v_[i] = (uint8_t)v;
            }
            while (*t && *t != '\n') ++t;
            if (*t) ++t;
        }
    }

   private:
    volatile uint8_t v_[kWireCount];
};

}  // namespace app
