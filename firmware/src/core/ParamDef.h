// One parameter as the panel and the files see it, for every kind of unit (engines C3, COLOUR, and worlds at the C2 freeze). Frozen with C3
// (S11). A value is an int16 between lo and hi; index = position in the unit's table, which only ever grows (files store ParamId {unit, index}).
#pragma once
#include <stdint.h>

namespace core {

// How a value reads on the panel. Append-only: the panel's formatter keys on it. The unit the number is stored in is the format's name.
enum class Display : uint8_t {
    Plain,      // the number as it is
    List,       // ParamDef::list[v - lo]
    Permille,   // 0..1000 read as 0..100.0 %
    Bipolar,    // -1000..1000 read as -100..+100 % (0 is the centre)
    Pitch,      // tenths of a MIDI semitone (690 = A4) read as Hz and the nearest note
    Semis,      // tenths of a semitone, signed
    Ms,         // milliseconds
    TenthMs,    // tenths of a millisecond
    TenthDb,    // tenths of a dB (lo is mute when the unit says so)
    Cycle,      // thousandths of a cycle (a phase)
};

enum ParamFlag : uint8_t {
    kLive = 1,   // a performance knob: safe to turn while it plays, and it sits on its key's first face (design section 11)
};

struct ParamDef {
    const char* name;
    int16_t lo, hi, def;
    Display show;
    uint8_t flags;              // ParamFlag
    const char* const* list;    // Display::List: hi - lo + 1 names; else null
};

}  // namespace core
