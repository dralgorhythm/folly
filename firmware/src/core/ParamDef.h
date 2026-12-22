// One parameter as the panel and the files see it, for every kind of unit that needs a range and a display format (engines C3, COLOUR).
// Frozen with C3 (S11). Worlds keep C2's WorldKnob {name, def}; a world that later needs a display format gains a ParamDef pointer, additively. A value is an int16 between lo and hi; index = position in the unit's table, which only ever grows (files store ParamId {unit, index}).
#pragma once
#include <stdint.h>

namespace core {

// How a value reads on the panel. Append-only: the panel's formatter keys on it. Not in check_ids.py, because no file stores it (files store
// the value, never its format). The unit the number is stored in is the format's name.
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
    Bank,       // a card wavetable bank (audio/WaveBanks.h): -1 BUILT-IN, else the pack's name for it, else the number
    Hz,         // 0 is OFF
    CentiHz,    // hundredths of a Hz
    HectoHz,    // hundreds of Hz; 0 and the top are OFF (a converter at the full rate)
    Sample,     // a sample of the library (app/SampleLib.h), by its number now: its name. Only an engine's value 0 (core/Id.h playsSample)
    Bits,       // a word length: 0 and the top are OFF
    Crush,      // 0..1000 read as the bits left of ten, down to two; 0 is OFF (COLOUR's BITS)
};

enum ParamFlag : uint8_t {
    kLive = 1,   // a performance knob: safe to turn while it plays, and it sits on its key's first face (design section 11)
    // How its knob travels (app/KnobTravel.h), where even steps would spend much of the turn on nothing the ear hears. The engine's own reading of a value is the
    // truth, 0 and OFF with it: a bit only places it on the turn.
    kLowFine = 2,    // most is heard near the bottom (a level, an amount): small steps there
    kHighFine = 4,   // most is heard near the top (where a high-pass or a band sits: nothing lives at 20 Hz): small steps there
    kOffAtTop = 8,   // a low-pass whose 0 is OFF: OFF lies past its brightest end, not one step from its darkest
    kLowCoarse = 16, // the bottom is lost under the rest of the sound (noise behind a string): large steps there, near even ones after
    kDown = 32,      // less of it is more of the effect (a converter's bits and rate): a turn right takes it down from its top, to one over its bottom, which is OFF
    // Two bits of the flag byte are left: a sixth kind of travel becomes a small field, not a bit.
    kTravel = kLowFine | kHighFine | kOffAtTop | kLowCoarse | kDown,   // a knob travels one way: at most one of these (tests/app/test_bindings.cpp)
};

struct ParamDef {
    const char* name;
    int16_t lo, hi, def;
    Display show;
    uint8_t flags;              // ParamFlag
    const char* const* list;    // Display::List: hi - lo + 1 names; else null
};

}  // namespace core
