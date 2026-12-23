/* DBOY_PACKED_MORE: with packed_code.ld, the panel. It answers every key and knob, and parts of it run while the audio is held. K11's first build has it
   packed, in an older form; no card has played this one. With the option OFF it runs from flash again, and only it. The same rules as packed_code.ld's. */
    /* Not UiMarks.cpp: it holds the audio for every frame. */
    */src/app/Ui.cpp.*(.text .text.*)
    */src/app/UiMidi.cpp.*(.text .text.*)
    */src/app/UiFinds.cpp.*(.text .text.*)
    */src/app/UiKnock.cpp.*(.text .text.*)
    */src/app/UiMovers.cpp.*(.text .text.*)
    */src/app/UiShow.cpp.*(.text .text.*)
