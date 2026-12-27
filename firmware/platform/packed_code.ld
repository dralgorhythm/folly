/* The packed code: the code that only thinks about and draws pages, INCLUDEd in the linker script's .packed. Only what the main loop alone calls:
   tools/pack_image.py --check fails when an interrupt can reach any of it. */
    */src/gfx/pages/*(.text .text.*)
    */src/gfx/scenes/*(.text .text.*)
    */src/views/*(.text .text.*)
    */src/worlds/*Face.cpp.*(.text .text.*)
    */src/app/modes/*(.text .text.*)
    /* The page's frame, the presets' and hits' pictures, and what runs once for a press or a load. How much of it one stretch with the audio held
       (AudioHold) may run is limited: pack_image.py --check, HELD_MOST. */
    */src/gfx/PrismFace.cpp.*(.text .text.*)
    */src/gfx/Screen.cpp.*(.text .text.*)
    */src/gfx/Heard.cpp.*(.text .text.*)
    */src/gfx/Spectrum.cpp.*(.text .text.*)
    */src/gfx/Ensemble.cpp.*(.text .text.*)
    */src/gfx/Moments.cpp.*(.text .text.*)
    */src/gfx/Moves.cpp.*(.text .text.*)
    */src/gfx/SampleWave.cpp.*(.text .text.*)
    */src/gfx/Trace.cpp.*(.text .text.*)
    */src/gfx/HitFace.cpp.*(.text .text.*)
    */src/gfx/Frost.cpp.*(.text .text.*)
    */src/gfx/KnockFace.cpp.*(.text .text.*)
    */src/gfx/Splash.cpp.*(.text .text.*)
    */src/app/MidiPhrase.cpp.*(.text .text.*)
    */src/app/FactoryProjects.cpp.*(.text .text.*)
    */src/app/Slicer.cpp.*(.text .text.*)
    */src/app/FxPresets.cpp.*(.text .text.*)
    */src/app/FxKinds.cpp.*(.text .text.*)
    */src/app/DemoSet.cpp.*(.text .text.*)
    */src/app/Round.cpp.*(.text .text.*)
    */src/app/NextPart.cpp.*(.text .text.*)
    */src/app/PanelSessions.cpp.*(.text .text.*)
    */src/app/MidiExport.cpp.*(.text .text.*)
    */src/audio/SongExport.cpp.*(.text .text.*)
    */src/audio/WaveBanks.cpp.*(.text .text.*)
    */src/storage/CardCheck.cpp.*(.text .text.*)
    /* A song's or a kit's file, written and read: only Card.cpp and the bench sessions ask for it. */
    */src/app/ProjectFile.cpp.*(.text .text.*)
    /* From here on: the card's files. Passed on K12. The way back: delete these lines, and the code is in flash again.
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
    */src/app/FxParams.cpp.*(.text._ZN3app10sanitizeFx*)
    */src/app/Looper.cpp.*(.text._ZN3app14findLoopPoints* .text._ZN3appL10powerMatch* .text._ZN3appL9zeroMatch* .text._ZN3appL7alikeAt*
                           .text._ZN3appL13crossingsNear* .text._ZN3appL10energyOver*)
    */src/audio/Instrument.cpp.*(.text._ZN5audio10Instrument4init*)
    */src/fx/FxSection.cpp.*(.text._ZN2fx9FxSection4init*)
    */Oversampler.cpp.*(.text._ZN7nemesis3dsp11Oversampler7prepare*)
    /* What the effects, the sampler and the lanes are set up with, once at start. */
    */src/fx/*(.text._ZN2fx*7prepareEf .text._ZN2fx*7prepareEfPsi)
    */ReverbCore.cpp.*(.text._ZN7nemesis3dsp10ReverbCore7prepare* .text._ZN7nemesis3dsp10ReverbCore7Allpass7prepare*)
    */src/audio/Sampler.cpp.*(.text._ZN5audio7Sampler4init* .text._ZN5audio11SamplerPool4init*)
    */src/audio/EngineLanes.cpp.*(.text._ZN5audio11EngineLanes4init*)
    */src/fx/lane/*(.text._ZN2fx4lane*4initE*)
    /* FINDS and the knock: they look at what the player did, once a pass of the main loop. */
    */src/app/Finds.cpp.*(.text .text.* .rodata.*9kFindRowsE)
    */src/app/Knock.cpp.*(.text .text.*)
    */src/board/Diag.cpp.*(.text._ZN5board10formatDiag* .text._ZN5board8showDiag* .text._ZN5board10knobReport* .text._ZN5board13writeDiagFile*)
    /* What a page's knobs say, and what one press or the start-up runs. Passed on K12. Not Undo.cpp, Starters.cpp or CardTable::trade:
       nearly all of each runs while the audio is held (undo alone 5.5 KB). When this part is short before flash is: Model.cpp and LedRules.cpp
       pack worst, all of both out gives 12.8 KB here for 4.9 KB of flash (#1176). */
    */src/app/Bindings.cpp.*(.text .text.*)
    */src/app/StepNote.cpp.*(.text .text.*)
    */src/app/LaneNotes.cpp.*(.text .text.*)
    */src/app/Slides.cpp.*(.text .text.*)
    */src/app/Print.cpp.*(.text .text.*)
    */src/app/SampleLib.cpp.*(.text .text.*)
    */src/board/BoardServices.cpp.*(.text .text.*)
    */src/app/Clipboard.cpp.*(.text .text.*)
    */src/app/HotSet.cpp.*(.text .text.*)
    */src/gfx/FontBits.cpp.*(.text .text.*)
    */src/app/Model.cpp.*(.text._ZN3app3v109turnSteps* .text._ZN3app3v1011riddenPlace* .text._ZN3app3v109rideAsked* .text._ZN3app3v1011samplesUsed* .text._ZN3app3v1011makeProject* .text._ZN3app3v109makeSound*
                          .text._ZN3app3v1010loopFitFor* .text._ZN3app3v109barsToFit* .text._ZN3app3v109groundFit* .text._ZN3app3v1011phraseInUse*
                          .text._ZN3app3v1010sendsInUse* .text._ZN3app3v1010spreadHits* .text._ZN3app3v1011laneToSteps*
                          .text._ZN3app3v1011sliceMapFor* .text._ZN3app3v1020clearLaneEngineLocks* .text._ZN3app3v1011lanePlaysOn*
                          .text._ZN3app3v1013openLaneLocks* .text._ZN3app3v1011refreshIdle* .text._ZN3app3v1017keepLanesSounding*
                          .text._ZN3app3v1012_GLOBAL__N_113defaultValues* .text._ZN3app13rowGroundBars* .text._ZN3app9movesSort*
                          .text._ZN3app13putLaneEffect* .text._ZN3app8applyKit* .text._ZN3app13applyKitSound* .text._ZN3app5kitOf*)
    */src/app/Params.cpp.*(.text._ZN3app13applyPresetFx* .text._ZN3app13soundIsPreset* .text._ZN3app14presetMoversIn* .text._ZN3app12presetNextId*
                           .text._ZN3app11bringMovers* .text._ZN3app5fmtMs* .text._ZN3app5fmtHz* .text._ZN3app11presetsInit*
                           .text._ZN3app15parsePresetFile* .text._ZN3app11IndexWriter* .text._ZN3appL11readOneFile* .text._ZN3appL9stampFile*
                           .text._ZN3appL8listFind* .text._ZN3appL17folderFingerprint* .text._ZN3appL9isPrsName* .text._ZN3appL7placeOf*)
    */src/app/FxParams.cpp.*(.text._ZN3app10formatReal* .text._ZN3app8formatFx* .text._ZN3app13formatFxValue* .text._ZN3app8fxTurned*
                             .text._ZN3app9defaultFx*)
    */src/app/Cards.cpp.*(.text._ZN3app9CardTable8cameBack* .text._ZN3app9CardTable8swingOwn*)
    */src/audio/Instrument.cpp.*(.text._ZN3app9SequencerC* .text._ZN5audio11EngineLanesC* .text._ZN3app11presetSound* .text._ZN5audio9VoicePool4init*)
    */src/main.cpp.*(.text._ZL12startAndLoopv* .text._ZN3app2UiC* .text._ZN3app5PanelC* .text._ZN3app4Undo5start* .text._ZN3app4UndoC* .text._ZN3app9CardTableC* .text._ZN3app9CardSlots7readOne* .text._ZL14samplesLeftOut*)
    /* What starts a card, once when it is found: ST's part of it. What its interrupts call stays. */
    */stm32h7xx_hal_sd.c.*(.text.HAL_SD_ConfigWideBusOperation .text.HAL_SD_GetCardCSD .text.HAL_SD_InitCard .text.SD_InitCard .text.SD_SendSDStatus .text.SD_FindSCR
                           .text.HAL_SD_GetCardStatus .text.HAL_SD_Init .text.SD_PowerON .text.HAL_SD_GetCardCID .text.HAL_SD_GetCardInfo)
    */sdmmc.c.*(.text.HAL_SD_MspInit)
    */src/board/MadeLate.cpp.*(.text.startup .text.startup.* .text.*C1E* .text.*C2E*)
    */src/gfx/*(.text.startup .text.startup.*)
    */src/app/Panel.cpp.*(.text._ZN3app5Panel12switchEngine* .text._ZN3app5Panel7pickPut* .text._ZN3app5Panel13setLaneSample*
                          .text._ZN3app5Panel12copyGroundOn* .text._ZN3app5Panel11rootFollows* .text._ZN3app5Panel10takePhrase*
                          .text._ZN3app5Panel9emptyLane* .text._ZN3app5Panel9putStepEx* .text._ZN3app5Panel6lockTo* .text._ZN3app5Panel5clean*
                          .text._ZNK3app5Panel6stepEx* .text._ZNK3app5Panel9rootMoves* .text._ZNK3app5Panel6pickAt* .text._ZNK3app5Panel10lockKeyFor*
                          .text._ZNK3app5Panel14laneHasContent* .text._ZNK3app5Panel7lockHas* .text._ZNK3app5Panel9shownLoop* .text._ZN3app9copyClean*
                          .text._ZZN3app9copyClean*)
    */src/codec/Dac.cpp.*(.text._ZN3Dac10initialize* .text._ZN3Dac10openLineIn*)
    /* What plays a card's runs (DBOY_BOARD_SESSION; a player's build has none of it). Not SessionBench.cpp, which times the memories, nor Session.cpp, which is asked for the clock before the unpacking. */
    */src/board/SessionParts.cpp.*(.text .text.* .rodata .rodata.*)
    */src/board/RandomHands.cpp.*(.text .text.* .rodata .rodata.*)
    */src/board/SessionRunner.cpp.*(.text .text.* .rodata .rodata.*)
    */src/board/SessionViews.cpp.*(.text .text.* .rodata .rodata.*)
