/* What the sound runs only now and then, INCLUDEd at the start of the linker script's .packed: it runs from SDRAM, where a line of code takes twice as long to
   come as from flash, and is packed there, which gives a third of its size back. By function: no shipped song runs any of these, and none is called while the main
   loop holds the audio (tools/pack_image.py --check, HELD_MOST). What a note, a step or a bar runs does not belong here: 8 KB of that kind raised songs by up to 2.2
   points at their dearest (tools/board_cost.py BUILD --as-card). A name that no longer exists is no fault: that function is in flash again. */
    /* A MIDI key or message, a sound that is tried, the stop of a song, what a lock changed and gives back */
    *(.text._ZN5audio10Instrument10endPreviewEv .text._ZN5audio10Instrument10midiNoteOnEiii .text._ZN5audio10Instrument10sendAllOffEv
      .text._ZN5audio10Instrument11laySwitchesEv .text._ZN5audio10Instrument11leaderStopsEv .text._ZN5audio10Instrument11midiNoteOffEii
      .text._ZN5audio10Instrument11releaseHeldERNS0_8MidiHeldE .text._ZN5audio10Instrument11sendNoteOffEiib .text._ZN5audio10Instrument11stopReadingEPKsS2_
      .text._ZN5audio10Instrument12previewNotesEi .text._ZN5audio10Instrument12stopAllSoundEv .text._ZN5audio10Instrument12stopSamplersEv
      .text._ZN5audio10Instrument17dropSurplusStartsEv .text._ZN5audio10Instrument4goOnEv .text._ZN5audio10Instrument5fxSetEiiPKN3app4LockEimi
      .text._ZN5audio10Instrument5letGoEv .text._ZN5audio10Instrument6keyOutEiiiii .text._ZN5audio10Instrument6locateEm
      .text._ZN5audio10Instrument7clearFxEb .text._ZN5audio10Instrument7followsEv .text._ZN5audio10Instrument7keepKeyERNS0_8MidiHeldEii
      .text._ZN5audio10Instrument7layDuckEi .text._ZN5audio10Instrument7newSongEv .text._ZN5audio10Instrument7ringsOnEi
      .text._ZN5audio10Instrument7sendOwnEPKhib.part.0 .text._ZN5audio10Instrument7takenAtEiRNS0_5TakenE .text._ZN5audio10Instrument8chainRunEv
      .text._ZN5audio10Instrument8keepLastEi .text._ZN5audio10Instrument8passThruERKN4midi5EventE .text._ZN5audio10Instrument8restThruEv
      .text._ZN5audio10Instrument9chordNoteERKN4midi5EventE .text._ZN5audio10Instrument9ctlOnwardEiRKN4midi5EventE .text._ZN5audio10Instrument9fxReleaseEimi
      .text._ZN5audio10Instrument9heldPlaceEii .text._ZN5audio10Instrument9keepTrialEv .text._ZN5audio10Instrument9takeTrialEv
      .text._ZN5audio10Instrument9tellFoundEm .text._ZN5audio8Resolver10layFxLocksEv .text._ZN5audio8Resolver12fxReleaseAllEv
      .text._ZNK5audio10Instrument12enginesGoingEv .text._ZNK5audio10Instrument6guidesEi .text._ZNK5audio10Instrument7mayLeadEv
      .text._ZNK5audio10Instrument8ownPatchERKN4midi5EventE .text._ZNK5audio10Instrument8songOverEv)
    /* The keys and lanes played by hand while the song runs */
    *(.text._ZN3app10channelOutERKNS_7ProjectEi .text._ZN3app7noteOutERKNS_7ProjectEiib .text._ZN3app7routeInERKNS_7ProjectEiiiRNS_9MidiRouteE
      .text._ZN3app8PlayKeys5tonicERKNS_8LaneHeadEhii .text._ZN3app9Sequencer11handsAtPlayEv .text._ZN3app9Sequencer7handKeyERKNS_7LiveHitEy
      .text._ZN3app9Sequencer8takeHandEim .text._ZN3app9Sequencer9rideAgainEm .text._ZNK3app9Sequencer6barNowEi .text._ZNK3app9Sequencer8intoStepEy
      .text._ZNK3app9Sequencer8ridersOfEi)
    /* Chords played or held by hand */
    *(.text._ZN3app4lens5inKeyEiiii .text._ZN3app4lens5restsERKNS0_4LaneEPKNS0_5ChordE .text._ZN3app7Harmony10carryNotesEiNS_6FollowEbmPii
      .text._ZN3app7Harmony3tapEmRKN4core7LandingE .text._ZN3app7Harmony4hearEii .text._ZN3app7Harmony5startEmm .text._ZNK3app7Harmony8degreeInEimi
      .text._ZZN3app9voiceLeadEPKiiiS1_iiiPiENKUlS1_iE0_clES1_i)
    /* A World that starts, or moves on unheard */
    *(.text._ZN3app10WorldSlots5startEm .text._ZN3app10WorldSlots7shadowsEib .text._ZN3app10WorldSlots9startSlotERNS0_3RunEiim)
    /* A held change that lands, and a card that changes itself bar by bar */
    *(.text._ZN3app10Performers3addEPviiii .text._ZN3app11TempOverlay10swapWorldsERNS_6GroundE .text._ZN3app11TempOverlay3addEPviiii
      .text._ZN3app6restFxERNS_10FxSettingsEh .text._ZN3app9CardTable4rampERNS_7ProjectERNS_11CardOnTableERNS_8CardMoveERKNS_6CardFxEPNS_7OverlayE
      .text._ZN3app9CardTable4stepERNS_7ProjectEmRKNS_7CardCtxE .text._ZN3app9SongKnobs13worldsSwappedERKNS_6GroundE .text._ZNK3app11TempOverlay4findEm
      .text._ZNK3app9CardTable6lifeAtERKNS_7ProjectENS_8CardSlotE)
    /* THIN's choice of what rests */
    *(.text._ZN3app7thinCutERKNS_6GroundEiPKNS_6PhraseE .text._ZN3app7thinCutERKNS_7ProjectERKNS_6GroundEi .text._ZNK3app8ThinRing5restsEiiim
      .text._ZSt13__adjust_heapIPtitN9__gnu_cxx5__ops15_Iter_less_iterEEvT_T0_S5_T1_T2_
      .text._ZSt13__introselectIPtiN9__gnu_cxx5__ops15_Iter_less_iterEEvT_S4_S4_T0_T1_
      .text._ZZN3app7thinCutERKNS_6GroundEiPKNS_6PhraseEENKUlRKNS_8StepCoreEiiE_clES8_ii)
    /* The rest: once at a landing or a load */
    *(.text._ZN3app11findLoopFitERKNS_7ProjectEiiiiiii .text._ZN3app11leavesDrumsERKNS_7ProjectEi .text._ZN3app13fxCharacter01Eiii
      .text._ZN3app14factoryKitIntoEiRNS_3KitE .text._ZN3app7delayMsEiii .text._ZN3app9emptySongERNS_7ProjectE
      .text._ZZZN5audio10Instrument8takeMidiEvENKUlT_E_clIZNS0_8takeMidiEvEUliE0_EEDaS1_ENKUliE_clEi
      .text._ZZZN5audio10Instrument8takeMidiEvENKUlT_E_clIZNS0_8takeMidiEvEUliE1_EEDaS1_ENKUliE_clEi
      .text._ZZZN5audio10Instrument8takeMidiEvENKUlT_E_clIZNS0_8takeMidiEvEUliE2_EEDaS1_ENKUliE_clEi
      .text._ZZZN5audio10Instrument8takeMidiEvENKUlT_E_clIZNS0_8takeMidiEvEUliE_EEDaS1_ENKUliE_clEi)
