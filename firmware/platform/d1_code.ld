    /* What runs from RAM_D1, behind its tables: whole files of the sound that nothing calls before memory::unpack() */
    */src/engines/Modal.cpp.*(.text .text.*)
    */src/engines/String.cpp.*(.text .text.*)
    */src/engines/Metal.cpp.*(.text .text.*)
    */src/engines/Grain.cpp.*(.text .text.*)
    /* And what the main loop runs with the sound held, or for every picture: SDRAM would answer later, and the hold would last longer. */
    */src/app/Undo.cpp.*(.text .text.*)
    */src/app/UiMarks.cpp.*(.text .text.*)
    */src/app/Temp.cpp.*(.text .text.*)
    */src/app/Starters.cpp.*(.text .text.*)
    /* Both: a knob's turn, and what the sequencer plays a take's turns back with (SongKnobs, 2.3 KB) */
    */src/app/KnobHand.cpp.*(.text .text.*)
