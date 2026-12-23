/* DBOY_PACKED_CODE: the code that only thinks about and draws pages, INCLUDEd in the linker script's .packed. Only what the main loop alone calls:
   tools/pack_image.py --check fails when an interrupt can reach any of it. */
    */src/gfx/pages/*(.text .text.*)
    */src/gfx/scenes/*(.text .text.*)
    */src/views/*(.text .text.*)
    */src/worlds/*Face.cpp.*(.text .text.*)
    */src/app/modes/*(.text .text.*)
    /* The presets' and hits' pictures, and what runs once for a press or a load. How much of it one stretch with the audio held
       (AudioHold) may run is limited: pack_image.py --check, HELD_MOST. */
    */src/gfx/PrismFace.cpp.*(.text .text.*)
    */src/gfx/Heard.cpp.*(.text .text.*)
    */src/gfx/Spectrum.cpp.*(.text .text.*)
    */src/gfx/Ensemble.cpp.*(.text .text.*)
    */src/gfx/Moments.cpp.*(.text .text.*)
    */src/gfx/Moves.cpp.*(.text .text.*)
    */src/gfx/SampleWave.cpp.*(.text .text.*)
    */src/gfx/HitFace.cpp.*(.text .text.*)
    */src/gfx/KnockFace.cpp.*(.text .text.*)
    */src/gfx/Splash.cpp.*(.text .text.*)
    */src/app/OldSynth.cpp.*(.text .text.*)
    */src/app/MidiPhrase.cpp.*(.text .text.*)
    */src/app/FactoryProjects.cpp.*(.text .text.*)
    */src/app/Slicer.cpp.*(.text .text.*)
    */src/app/FxPresets.cpp.*(.text .text.*)
    */src/app/FxKinds.cpp.*(.text .text.*)
    */src/app/DemoSet.cpp.*(.text .text.*)
    */src/app/Round.cpp.*(.text .text.*)
    */src/app/PanelSessions.cpp.*(.text .text.*)
    */src/app/MidiExport.cpp.*(.text .text.*)
    */src/audio/SongExport.cpp.*(.text .text.*)
    */src/audio/WaveBanks.cpp.*(.text .text.*)
    */src/storage/CardCheck.cpp.*(.text .text.*)
    /* A song's or a kit's file, written and read: only Card.cpp and the bench sessions ask for it. */
    */src/app/ProjectFile.cpp.*(.text .text.*)
    /* From here to the end: not played on a card yet. K12 answers for it by the card's times (docs/board_checks/packed-more.md, which has the way back).
       Next to none of it (12 B) runs while the audio is held. The card's files: the main loop reads and writes them. The driver under them (FATFS/Target,
       ST's HAL) stays: its interrupts call it. */
    */src/board/Card.cpp.*(.text .text.*)
    */ff.c.*(.text .text.*)
    */src/board/CardSoak.cpp.*(.text .text.*)
    /* Files of which a part runs while the audio waits, or in an interrupt, and stays: by function. A preset's file, the samples made
       at start-up and their tags. A name that is no longer there packs nothing: the ledger's FLASH line shows it. */
    */src/app/Params.cpp.*(.text._ZN3app10presetLoad* .text._ZN3app13parsePresetV2* .text._ZN3app11presetsOpen* .text._ZN3app10presetSave*
                           .text._ZN3app12presetFileOf* .text._ZN3app12presetHeadOk* .text._ZN3app16presetFileNameOk* .text._ZN3app11IndexReader* .text._ZN3appL7listAdd*
                           .text._ZN3app16encodePresetFile* .text._ZN3app17presetFileNameFor* .text._ZN3appL14writeIndexFile* .text._ZN3app11formatParam*)
    */src/app/SampleLib.cpp.*(.text._ZN3app9SampleLib* .text._ZN3app19buildFactorySamples* .text._ZN3app12_GLOBAL__N_13Gen* .text._ZZN3app12_GLOBAL__N_13Gen*)
    /* What a song's file is put right with as it is read, a sample's loop points, what is set up once at start-up, and the text of NEMDIAG.TXT. */
    */src/app/Model.cpp.*(.text._ZN3app3v108sanitize* .text._ZN3app3v1012_GLOBAL__N_1*sanitize* .text._ZN3app*sanitize* .text._ZN3app9ampToSlot*)
    */src/app/FxParams.cpp.*(.text._ZN3app10sanitizeFx* .text._ZN3app9fxFromOld*)
    */src/app/FactoryKits.cpp.*(.text._ZN3app15factoryKitSound* .text._ZN3app14factoryKitInto* .text._ZN3app12factoryKitFx*)
    */src/app/Looper.cpp.*(.text._ZN3app14findLoopPoints* .text._ZN3appL10powerMatch* .text._ZN3appL9zeroMatch* .text._ZN3appL7alikeAt*
                           .text._ZN3appL13crossingsNear* .text._ZN3appL10energyOver*)
    */src/audio/Instrument.cpp.*(.text._ZN5audio10Instrument4init*)
    */src/fx/FxSection.cpp.*(.text._ZN2fx9FxSection4init*)
    */Oversampler.cpp.*(.text._ZN7nemesis3dsp11Oversampler7prepare*)
    */src/board/Diag.cpp.*(.text._ZN5board10formatDiag* .text._ZN5board8showDiag* .text._ZN5board10knobReport* .text._ZN5board13writeDiagFile*)
