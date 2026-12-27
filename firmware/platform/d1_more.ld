    /* More of the sound's code that runs from RAM_D1 (DBOY_MORE_SOUND_IN_D1): nothing calls it before memory::unpack() */
    */src/fx/FxTone.cpp.*(.text .text.*)
    */src/fx/FxSpring.cpp.*(.text .text.*)
    */src/fx/lane/Crush.cpp.*(.text .text.*)
    */src/fx/lane/Amp.cpp.*(.text .text.*)
    */src/fx/lane/Ice.cpp.*(.text .text.*)
    */src/engines/Drum.cpp.*(.text .text.*)
    */src/GampEffect.cpp.*(.text .text.*)
    /* ... and what a dear block waited for longest, a byte, while it lay in flash */
    */src/fx/lane/Room.cpp.*(.text .text.*)
    */src/fx/lane/Delay.cpp.*(.text .text.*)
    */src/audio/InstrumentMovers.cpp.*(.text .text.*)
    */src/audio/Instrument.cpp.*(.text._ZN5audio10Instrument10beginBlockEv)
