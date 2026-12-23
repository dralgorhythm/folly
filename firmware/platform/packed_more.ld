/* DBOY_PACKED_MORE: with packed_code.ld, what was packed after card K10 and is more than drawing or one press: the panel, the card's files, a song's, a kit's
   and a preset's file. K11's first build had the panel and the song's file packed, in an older form; no card has played this list. With the option OFF it all
   runs from flash again. The same rules as packed_code.ld's. */
    /* The card's files: the main loop reads and writes them. The driver under them (FATFS/Target, ST's HAL) stays: its interrupts call it. */
    */src/board/Card.cpp.*(.text .text.*)
    */ff.c.*(.text .text.*)
    */src/app/ProjectFile.cpp.*(.text .text.*)
    /* The panel, and the card's own test. Not UiMarks.cpp: it holds the audio for every frame. */
    */src/app/Ui.cpp.*(.text .text.*)
    */src/app/UiMidi.cpp.*(.text .text.*)
    */src/app/UiFinds.cpp.*(.text .text.*)
    */src/app/UiKnock.cpp.*(.text .text.*)
    */src/app/UiMovers.cpp.*(.text .text.*)
    */src/app/UiShow.cpp.*(.text .text.*)
    */src/board/CardSoak.cpp.*(.text .text.*)
    /* Files of which a part runs while the audio waits, or in an interrupt, and stays: by function. A preset's file, the samples made
       at start-up and their tags. A name that is no longer there packs nothing: the ledger's FLASH line shows it. */
    */src/app/Params.cpp.*(.text._ZN3app10presetLoad* .text._ZN3app13parsePresetV2* .text._ZN3app11presetsOpen* .text._ZN3app10presetSave*
                           .text._ZN3app16encodePresetFile* .text._ZN3app17presetFileNameFor* .text._ZN3appL14writeIndexFile* .text._ZN3app11formatParam*)
    */src/app/SampleLib.cpp.*(.text._ZN3app9SampleLib* .text._ZN3app19buildFactorySamples* .text._ZN3app12_GLOBAL__N_13Gen* .text._ZZN3app12_GLOBAL__N_13Gen*)
