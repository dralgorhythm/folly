// C3: one parameter as the panel and the files see it, for engines and COLOUR (worlds have C2's WorldKnob). A value is
// an int16 in lo..hi. index = position in the unit's table, which only ever grows: files store ParamId {unit, index}.
#pragma once
#include <stdint.h>

namespace core {

// How a value reads, named for the unit it is stored in. Append-only: the panel's formatter keys on it. No file stores
// it.
enum class Display : uint8_t {
    Plain,
    List,   // ParamDef::list[v - lo]
    Permille,   // 0..1000 is 0..100.0 %
    Bipolar,   // -1000..1000 is -100..+100 %
    Pitch,   // tenths of a MIDI semitone (690 = A4), read as Hz and the nearest note
    Semis,   // tenths of a semitone, signed
    Ms,
    TenthMs,
    TenthDb,   // lo is mute when the unit says so
    Cycle,   // thousandths of a cycle
    Bank,   // a card wavetable bank (audio/WaveBanks.h): -1 is BUILT-IN
    Hz,   // 0 is OFF
    CentiHz,
    HectoHz,   // hundreds of Hz; 0 and the top are OFF
    // a library sample by its number, read as its name. Only an engine's value 0 (core/Id.h playsSample)
    Sample,
    Bits,   // a word length: 0 and the top are OFF
    Crush,   // 0..1000 as the bits left of ten, down to two; 0 is OFF
    MsRings,   // Ms; the top is RINGS, no end at all. Songs store it, so such a knob's `hi` never moves
};
constexpr bool inMs(Display d) { return d == Display::Ms || d == Display::MsRings; }   // who asks for Ms means this

enum ParamFlag : uint8_t {
    kLive = 1,   // safe to turn while it plays, on its key's first face
    // How its knob travels (app/KnobTravel.h): it only places values on the turn. What they mean, 0 and OFF with it, is
    // the engine's.
    kLowFine = 2,   // small steps near the bottom
    kHighFine = 4,   // small steps near the top
    kOffAtTop = 8,   // a low-pass whose 0 is OFF: OFF lies past its brightest end
    kLowCoarse = 16,   // large steps at the bottom, lost under the rest of the sound
    // less is more effect (a converter's bits): a turn right goes down from the top to one over the bottom, which is
    // OFF
    kDown = 32,
    // Two bits are left: make a sixth kind a small field.
    kTravel = kLowFine | kHighFine | kOffAtTop | kLowCoarse | kDown,   // at most one of these on a knob
};

struct ParamDef {
    const char* name;
    int16_t lo, hi, def;
    Display show;
    uint8_t flags;   // ParamFlag
    const char* const* list;   // Display::List: hi - lo + 1 names; else null
};

}   // namespace core
