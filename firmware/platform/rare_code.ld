/* What the sound and the hands ask for only now and then, INCLUDEd at the start of the linker script's .packed: it runs from SDRAM, where a line of code takes twice as long to
   come as from flash, and is packed there, which gives a third of its size back. By function: what one key, one press, one landing or one start asks for. How
   much of it may run while the main loop holds the audio is limited (tools/pack_image.py --check). What a note, a step, a bar or a stream of messages runs does not belong here, nor what
   runs while an option is on or a block is late, though no shipped song shows it: 8 KB of what notes and bars run raised songs by up to 2.2 points at their dearest
   (tools/board_cost.py BUILD --as-card). A name that no longer exists is no fault: that function is in flash again. */
    /* A MIDI key, a sound that is tried, a stop, another song */
    *(.text._ZN5audio10Instrument10endPreviewEv .text._ZN5audio10Instrument10midiNoteOnEiii .text._ZN5audio10Instrument10sendAllOffEv
      .text._ZN5audio10Instrument11leaderStopsEv .text._ZN5audio10Instrument11midiNoteOffEii .text._ZN5audio10Instrument11releaseHeldERNS0_8MidiHeldE
      .text._ZN5audio10Instrument11stopReadingEPKsS2_ .text._ZN5audio10Instrument12stopAllSoundEv .text._ZN5audio10Instrument12stopSamplersEv
      .text._ZN5audio10Instrument4goOnEv .text._ZN5audio10Instrument5letGoEv .text._ZN5audio10Instrument6locateEm .text._ZN5audio10Instrument7clearFxEb
      .text._ZN5audio10Instrument7newSongEv .text._ZN5audio10Instrument8restThruEv .text._ZN5audio10Instrument9takeTrialEv)
    /* The keys and lanes played by hand while the song runs */
    *(.text._ZN3app7routeInERKNS_7ProjectEiiiRNS_9MidiRouteE .text._ZN3app8PlayKeys5tonicERKNS_8LaneHeadEhii .text._ZN3app9Sequencer11handsAtPlayEv
      .text._ZN3app9Sequencer7handKeyERKNS_7LiveHitEy .text._ZN3app9Sequencer8takeHandEim .text._ZN3app9Sequencer9rideAgainEm)
    /* Chords played or held by hand */
    *(.text._ZN3app7Harmony3tapEmRKN4core7LandingE .text._ZN3app7Harmony4hearEii .text._ZN3app7Harmony5startEmm)
    /* A World that starts */
    *(.text._ZN3app10WorldSlots5startEm .text._ZN3app10WorldSlots9startSlotERNS0_3RunEiim)
    /* A held change that lands */
    *(.text._ZN3app10Performers3addEPviiii .text._ZN3app11TempOverlay10swapWorldsERNS_6GroundE .text._ZN3app11TempOverlay3addEPviiii
      .text._ZN3app9SongKnobs13worldsSwappedERKNS_6GroundE)
    /* THIN's choice of what rests */
    *(.text._ZN3app7thinCutERKNS_6GroundEiPKNS_6PhraseE .text._ZN3app7thinCutERKNS_7ProjectERKNS_6GroundEi
      .text._ZSt13__adjust_heapIPtitN9__gnu_cxx5__ops15_Iter_less_iterEEvT_T0_S5_T1_T2_
      .text._ZSt13__introselectIPtiN9__gnu_cxx5__ops15_Iter_less_iterEEvT_S4_S4_T0_T1_
      .text._ZZN3app7thinCutERKNS_6GroundEiPKNS_6PhraseEENKUlRKNS_8StepCoreEiiE_clES8_ii)
    /* The rest: once at a landing or a load */
    *(.text._ZN3app14factoryKitIntoEiRNS_3KitE .text._ZN3app9emptySongERNS_7ProjectE)
    /* What a press asks for once and the main loop runs with the audio held: pack_image.py, HELD_ONCE. A card also when it lands */
    /* A card that is put down, taken off, undone, or changes what lies under it */
    *(.text._ZN3app9CardTable10drumPhraseERKNS_7ProjectERKNS_8LaneHeadEiit .text._ZN3app9CardTable10phraseMoveERKNS_6GroundEiihPKNS_7OverlayENS_6CardDoE
      .text._ZN3app9CardTable11harmonyHomeERNS_7ProjectERNS_6GroundERKNS_8CardMoveE .text._ZN3app9CardTable11phraseAfterERKNS_7ProjectEt
      .text._ZN3app9CardTable11swapPhrasesERNS_7ProjectERNS_6GroundERNS_11CardOnTableEhRKNS_7CardCtxE
      .text._ZN3app9CardTable11tradeWorldsERNS_6GroundEPNS_7OverlayE .text._ZN3app9CardTable12drumsMayPlayERKNS_7ProjectEiRKNS_6PhraseE
      .text._ZN3app9CardTable3putERNS_7ProjectERNS_11CardOnTableERKNS_7CardDefERKNS_7CardCtxE .text._ZN3app9CardTable4fitsENS_6CardDoERKNS_8LaneHeadE
      .text._ZN3app9CardTable4homeERNS_7ProjectE .text._ZN3app9CardTable4landERNS_7ProjectEtRKNS_7CardCtxE
      .text._ZN3app9CardTable4redoERNS_7ProjectERNS_11CardOnTableEPNS_7OverlayE
      .text._ZN3app9CardTable4roomERNS_7ProjectERNS_6GroundERKNS_8CardMoveEiPKNS_7OverlayE .text._ZN3app9CardTable4turnERNS_11ProgressionEii
      .text._ZN3app9CardTable4undoERNS_7ProjectERNS_11CardOnTableEPNS_7OverlayE
      .text._ZN3app9CardTable5lanesERKNS_7ProjectERKNS_6GroundENS_10CardTargetERKNS_7CardCtxERKNS_7CardDefE
      .text._ZN3app9CardTable5playsERKNS_7ProjectERKNS_7CardCtxEi .text._ZN3app9CardTable5slotsERKNS_6GroundERKNS_6CardFxE
      .text._ZN3app9CardTable7harmonyERNS_7ProjectERNS_6GroundERNS_8CardMoveERKNS_6CardFxEPKNS_7OverlayE
      .text._ZN3app9CardTable7mayTakeERKNS_7ProjectERKNS_6GroundENS_10CardTargetERKNS_7CardCtxERKNS_7CardDefE
      .text._ZN3app9CardTable7restOffERNS_7ProjectERNS_11CardOnTableEPNS_7OverlayE
      .text._ZN3app9CardTable7takeOffERNS_7ProjectERNS_11CardOnTableEiPNS_7OverlayE .text._ZN3app9CardTable8drumLaneERKNS_7ProjectERKNS_6GroundEii
      .text._ZN3app9CardTable8drumMoveERKNS_6GroundEihPKNS_7OverlayE
      .text._ZN3app9CardTable8roleLaneERKNS_7ProjectERKNS_6GroundENS_10CardTargetERKNS_7CardCtxE .text._ZNK3app9CardTable12phrasesUnderEPti
      .text._ZNK3app9CardTable6sharedERKNS_11CardOnTableERKNS_8CardMoveE)
    /* UNDO, and what a held knob remembers */
    *(.text._ZN3app11UndoJournalINS_4Undo3TagELi256ENS1_5InKitEE3addEjj .text._ZN3app11UndoJournalINS_4Undo3TagELi256ENS1_5InKitEE4takeEjjRKS2_PKh
      .text._ZN3app11UndoJournalINS_4Undo3TagELi256ENS1_5InKitEE5beginERKS2_ .text._ZN3app4Undo10cardsOnOwnEv .text._ZN3app4Undo4endsEv
      .text._ZN3app4Undo4redoEm .text._ZN3app4Undo5joinsEjjPKh .text._ZN3app4Undo5ownedEjjNS0_4LookE .text._ZN3app4Undo5takesEjjPKh
      .text._ZN3app4Undo6lookAtEj .text._ZN3app4Undo6lookOnEj .text._ZN3app4Undo7compareEjjbPKh .text._ZN3app4Undo7songKitEv .text._ZN3app4Undo9absorbKitEb
      .text._ZN3app4Undo9leftAsOwnERNS_7ProjectE .text._ZN3app4Undo9songOnOwnEv .text._ZN3app6knobAtERKNS_7ProjectEijRNS_8SongKnobE
      .text._ZN3app8KnobHand4keepERKNS_8SongKnobEi .text._ZN3app8KnobHand5afterEv .text._ZN3app8KnobHand6turnedEbb
      .text._ZN3app9PedalHomeC1ERNS_7ProjectERNS_7TempLogEi .text._ZN3app9PedalHomeC2ERNS_7ProjectERNS_7TempLogEi .text._ZN3app9PedalHomeD1Ev
      .text._ZN3app9PedalHomeD2Ev .text._ZN3app9SongKnobs6turnedERKNS_8SongKnobEmib
      .text._ZNK3app11UndoJournalINS_4Undo3TagELi256ENS1_5InKitEE4idleERKNS4_3RecE .text._ZNK3app11UndoJournalINS_4Undo3TagELi256ENS1_5InKitEE4sameEjjPKh
      .text._ZNK3app4Undo5rangeEiRjS1_ .text._ZZN3app8KnobHand5afterEvENKUljiiE_clEjii)
    /* A Starter, a kit, a pattern or a sound that is dealt */
    *(.text._ZN3app10makeGroundERNS_6GroundE .text._ZN3app10putKitPartERNS_7ProjectERKNS_3KitEPS3_ .text._ZN3app11dealStarterERNS_7ProjectEtibPKNS_7KitBankE
      .text._ZN3app11dealWindowsERNS_6GroundEiiPKc .text._ZN3app12_GLOBAL__N_110dealPhraseERNS_7ProjectERNS_6GroundEitPKc
      .text._ZN3app12_GLOBAL__N_113putFactoryKitERNS_7ProjectEii .text._ZN3app12_GLOBAL__N_18dealLaneERNS_7ProjectERNS_6GroundEiRKNS_11StarterLaneE
      .text._ZN3app12_GLOBAL__N_19layGroundERNS_7ProjectERKNS_10StarterDefEPKNS_11StarterPartEib .text._ZN3app12enginePresetERNS_5SoundEtPKc
      .text._ZN3app12factoryKitFxERKNS_13FactoryKitDefERNS_10FxSettingsE .text._ZN3app12setStepNotchERKNS_7ProjectERNS_6GroundEiiii
      .text._ZN3app12vibratoMovesERNS_5SoundE .text._ZN3app13factoryPhraseEiRNS_6PhraseE.part.0 .text._ZN3app13rowGroundBarsERNS_7ProjectEii.isra.0
      .text._ZN3app15dropLaneEffectsERNS_7ProjectEi .text._ZN3app15factoryKitSoundERKNS_13FactoryKitDefEiRNS_5SoundE
      .text._ZN3app16applyPresetSoundEtPsS0_iS0_ .text._ZN3app16clearEngineLocksERNS_6GroundEy .text._ZN3app3StrILi32EE3numEl
      .text._ZN3app4lens7atNotchEiNS_6FollowEhh .text._ZN3app5tagAtERKNS_6GroundEi .text._ZN3app8lockLossEiRKNS_5SoundES2_
      .text._ZN3app9markLocksERNS_6GroundEi .text._ZN5audio10Instrument13previewPresetEii
      .text._ZN5audio10Instrument8trySoundEiRKN3app5SoundERKNS1_10FxSettingsE .text._ZN5audio8Recorder5beginEmRKNS0_6ConfigERKNS_4KeptE
      .text._ZN5audio8Recorder6windowEii .text._ZN6worlds8presetOfERKNS_9WorldDescEPKh)
