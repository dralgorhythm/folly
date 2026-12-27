#ifndef __APP_TOASTS_H
#define __APP_TOASTS_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"

// STEP as a house's own (gfx/pages/House.cpp)
#define FOLLY_HOUSE_TOASTS(X) \
    X(StepsRemoved, "# STEPS REMOVED")                      \
    X(StepCopied, "STEP # COPIED")                          \
    X(StepPasted, "STEP # PASTED")                          \
    X(StepsPasted, "# STEPS PASTED")                        \
    X(StepOn, "STEP # ON")                                  \
    X(StepOff, "STEP # OFF")                                \
    X(StepsSwitched, "# STEPS SWITCHED")                    \
    X(StepYours, "THIS STEP IS YOURS")                      \
    X(KeysOn, "KEYS PLAY LANE #")                           \
    X(KeysLanes, "KEYS ARE LANES")                          \
    X(KeysSteps, "KEYS ARE STEPS")                          \
    X(KeysChords, "KEYS ARE CHORDS")                        \
    X(KeysDoors, "KEYS ARE DOORS")                          \
    X(NoDoors, "NO DOORS HERE")                  \
    X(NoChordThere, "CHORDS END AT EIGHT")               \
    X(LitOn, "LIT NOTES: TAP KEYS")                         \
    X(LitOff, "LIT NOTES OUT")                              \
    X(LitFull, "EIGHT LIT AT MOST")                         \
    X(LitNotKept, "REC SKIPS LIT NOTES")                    \
    X(LaneEndsAt, "LANE ENDS AT #")                         \
    X(NoHigher, "NO HIGHER THAN THIS")                      \
    X(NoLower, "NO LOWER THAN THIS")
#define FOLLY_HOUSE_ERRORS(X) \
    X(NoteNotKept, "HEARD, NOT WRITTEN: THIS LANE CAN'T HOLD IT") \
    X(BarsChordSets, "THE BAR'S CHORD SETS THIS") \
    X(DotKeeps, "@ PLAYS THIS LANE: " GLYPH_KEEP " KEEPS IT AS STEPS") \
    X(EightAreSteps, "KEYS 1 TO 8 ARE STEPS, ARROWS GO ON") \
    X(NoStepCopied, "NO STEP COPIED: C COPIES ONE") \
    X(LaneIsCopied, "A LANE IS COPIED: HOLD P, PRESS ITS KEY") \
    X(StepIsCopied, "A STEP IS COPIED: " GLYPH_STEP " PASTES IT") \
    X(RecOnNotes, "REC WRITES ON NOTES, NOT HERE: " GLYPH_FORK " GOES THERE")

// What waits for the bar line or the end of a Ground is no toast: the footer's NEXT shows it (gfx/Screen.cpp drawNext). A press that only queues something
// calls Panel::queued(), which takes an older message off.
//
// Every toast the panel says, in one table (design 11.2 rule 6 and 11.5, issue #418): a toast states what happened in at most four words
// and 24 characters, and never teaches (how-to lives on the key map, design section 17); FOLLY_ERRORS below may. The static_asserts below are the length test, so
// an entry over the limit does not build; tests/lint/toasts.sh fails a toast built anywhere else.
//
// In an entry, `#` is a number (the message's a, then b) and `@` a name the message carries (a preset, a card, a sample, a page): a name
// counts as one word and kToastNameMin characters toward the limit, and shows whole up to kToastNameMax (a name is data, not wording).
#define FOLLY_TOASTS(X)                                     \
    X(None, "")                                             \
    /* a name on its own: a page, face, row or mode */      \
    X(Name, "@")                                            \
    X(Home, "HOME")                                         \
    X(AlreadyHome, "ALREADY HOME")                          \
    X(NotBuilt, "NO @ YET")                                 \
    X(InKey, "IN KEY")                                      \
    X(Borrowed, "BORROWED")                                 \
    X(NoChordInKey, "NO CHORD IN KEY")                      \
    X(ChordTied, "CHORD # TIED UP")                         \
    X(ChordUntied, "CHORD # UNTIED")                        \
    /* the ends of what the arrows walk */                  \
    X(LineStart, "THIS IS THE FIRST")                       \
    X(LineEnd, "THIS IS THE LAST")                          \
    X(LaneNamed, "LANE # @")                                \
    X(NoBerthLeft, "SIXTEEN CHORDS AT MOST")                \
    X(OneChordStays, "ONE CHORD STAYS")                     \
    X(ReadOnlyMidi, "MIDI IS PER LANE")                     \
    X(ReadOnly, "@ IS ONLY SHOWN")                           \
    /* the transport, patterns and lanes */                 \
    X(WaitingSync, "WAITING FOR SYNC")                      \
    X(StartIgnored, "NO START: SEE CABLES")           \
    X(FollyLeads, "FOLLY LEADS: STOP FIRST")               \
    X(OutIsIn, "OUT GOES INTO IN")                         \
    X(SongChangeOff, "SONG CHANGE: SEE CABLES")              \
    X(StayingOn, "STAYING ON GROUND #")                      \
    X(BackToGround, "BACK TO GROUND #")                      \
    X(ShowOn, "DEMO: ANY KEY ENDS")                  \
    X(ShowOver, "@ IS BACK")                               \
    X(EndOfSong, "END OF SONG")                             \
    X(RowFull, "SONG IS FULL")                            \
    X(SlotAdded, "SLOT # ADDED")                            \
    X(SlotCleared, "SLOT # CLEARED")                        \
    X(SlotRemoved, "SLOT # REMOVED")                        \
    X(SongFromSlot, "SONG FROM SLOT #")                     \
    X(SlotIsGround, "SLOT # GROUND #")                      \
    X(StopToType, "STOP FIRST")                            \
    X(NoSlotYet, "ADD A SLOT FIRST")                        \
    X(NoChanges, "NO CHANGES IN SLOT")                      \
    X(PickAChange, "PICK A CHANGE FIRST")                   \
    X(NameRemoved, "@ REMOVED")                             \
    X(GroundFrom, "GROUND # IS @")                              \
    X(PartOf, "G# IS G#'S @")                                \
    X(RoundDealt, "ROUND # DEALT")                          \
    X(Fill, "FILL TO THE BAR")                              \
    X(Drain, "ENERGY DRAINS TO BAR")                            \
    X(LaneMuted, "LANE # MUTED")                            \
    X(LanesMuted, "# LANES MUTED")                          \
    X(LaneOn, "LANE # ON")                                  \
    X(LaneStaysMuted, "LANE # STAYS MUTED")                 \
    X(LaneStaysOn, "LANE # STAYS ON")                       \
    X(TooManyWaiting, "TOO MANY CHANGES WAITING")           \
    X(Thrown, "LANE # INTO @")                              \
    X(MoveController, "NOW MOVE A CONTROLLER")              \
    X(ControllerHas, "CC # TURNS @")                        \
    X(ForgetAgain, GLYPH_RING GLYPH_OK " AGAIN FORGETS @")           \
    X(ControllerForgot, "CC # FORGOTTEN")                   \
    X(ControllerNone, "@ HAS NO CONTROLLER")                \
    X(NothingTaught, "NO CONTROLLER TAUGHT")               \
    X(ControllerLeaves, "CC # NOW @")                      \
    X(NotInThisSong, "NOT IN THIS SONG")                    \
    X(SocketsAgain, GLYPH_RING GLYPH_OK " AGAIN RESETS SOCKETS") \
    X(SocketsNew, "SOCKETS AS NEW")                       \
    X(ControllersFull, "CONTROLLER LIST FULL")              \
    X(NotLearnable, "NO CONTROLLER FOR @")                  \
    X(ThrowLatched, "LANE # THROW STAYS")                 \
    X(ThrowOff, "LANE # THROW OFF")                         \
    X(SendOn, "SEND @ ON")                                  \
    X(SendOff, "SEND @ OFF")                                \
    X(LaneHasNone, "LANE #: NO @")                            \
    X(InsertOn, "LANE # AMP ON")                         \
    X(InsertOff, "LANE # AMP OFF")                       \
    /* TEMP, REC, PRINT */                                  \
    X(Temp, "TEMP")                                         \
    X(TempFull, "TEMP IS FULL")                             \
    X(ChoicesStay, "TEMP: CHOICES STAY")                    \
    X(Morphing, "MORPH")                                    \
    X(NothingToMorph, "TURN KNOBS WITH TEMP")               \
    X(TweakKept, "TWEAK KEPT")                              \
    X(NothingToKeep, "NOTHING TO KEEP")                     \
    X(RecOn, "REC ON")                                      \
    X(RecOff, "REC OFF")                                    \
    X(RecWaits, "REC WAITS FOR PLAY")                       \
    X(RecByStep, "KEYS WRITE STEPS")                        \
    X(RecByChord, "KEYS WRITE CHORDS")                      \
    X(TapsNotKept, "TAPS ARE NOT KEPT")                     \
    X(KitNotKept, "KIT IS NOT KEPT")                        \
    X(KnobNotKept, "KNOB IS NOT KEPT")                      \
    X(SongKnobsFull, "SONG KNOBS ARE FULL")                 \
    X(ChangesKept, "# CHANGES KEPT")                        \
    X(ChangesFellOff, "# CHANGES CUT OFF")                 \
    X(SongMade, "SONG MADE: # SLOTS")                       \
    X(SongFullLost, "SONG FULL: # LOST")                    \
    X(RecWritesThese, "NOT RECORDED: REC OFF")                    \
    X(LaneOnSteps, "LANE # PLAYS STEPS")                    \
    X(RecDeviceOnly, "REC: DEVICE ONLY")                    \
    X(Recorder, "RECORDER")                                 \
    X(LanePlayedNothing, "LANE # PLAYED NOTHING")           \
    X(LanePrinted, "LANE # PRINTED")                        \
    X(AlreadySteps, "ALREADY ITS STEPS")                    \
    X(PrintedBars, "ONLY # BARS KEPT")                      \
    X(PrintedLocksLost, "PRINTED, # LOCKS LOST")            \
    X(KnobsStay, GLYPH_KNOB " STAYS")                      \
    X(KnobStays, "@ STAYS")                      \
    X(EverybodyOut, "M BRINGS THEM BACK")    \
    X(EverybodyBack, "EVERYBODY BACK")                      \
    X(BreakOff, "NO BREAK")                   \
    X(BreakNotRecorded, "BREAK NOT RECORDED")      \
    X(BreakWantsPlay, "NOTHING PLAYS: NO BREAK")            \
    X(LaneOutAtBar, "LANE # OUT NEXT")                \
    X(LaneInAtBar, "LANE # IN NEXT")                  \
    X(LaneInMuted, "LANE # STILL MUTED")                  \
    X(HoldDotFirst, "HOLD " GLYPH_KEEP ", THEN " GLYPH_OK) \
    X(GroundKept, "GROUND # KEPT")                          \
    X(KeptMerged, "KEPT, # DOUBLES MERGED")                 \
    X(KeptHitsCut, "KEPT, # HITS CUT")                      \
    X(KeptLocksLeft, "KEPT, # LOCKS LOST")                  \
    X(PhrasePrinted, "PHRASE PRINTED")                      \
    /* phrases (PATTERN on STEPS) */                         \
    X(NameKept, "@ KEPT")                                   \
    X(NameReplaced, "@ REPLACED")                           \
    X(KeptLocksLost, "KEPT, # LOCKS LOST")                  \
    X(PhraseTableFull, "PHRASE TABLE FULL")                 \
    /* cards and harmony */                                 \
    X(StartersMakeGrounds, "STARTERS BEGIN A SONG")         \
    X(NameDown, "@ DOWN")                                   \
    X(NameLifted, "@ LIFTED")                               \
    X(LiftCardFirst, "LIFT @ FIRST")                        \
    X(CardOutOfHand, "@ LEFT THE HAND")                     \
    X(Minted, "CARD MADE: @")                                   \
    X(DeckFull, "# OWN CARDS: FULL")                                 \
    X(CardGone, "@ GONE")                                   \
    X(CardCopied, "@ COPIED")                               \
    X(SongPlaysCard, "THE SONG PLAYS IT")                   \
    X(NameDoesNothing, "@ DOES NOTHING HERE")               \
    X(NameNow, "@ NOW")                                     \
    X(NameAtBar, "@ AT THE BAR")                            \
    X(NameOn, "@ ON")                                       \
    X(NameLiftsNow, "@ LIFTS NOW")                          \
    X(NameWritten, "@ WRITTEN")                             \
    X(NameWrittenUnheard, "NO LANE PLAYS @")                \
    X(NameWrittenNow, "@ WRITTEN NOW")                      \
    X(Key, "KEY @")                                         \
    X(ChordsFrom, "CHORDS FROM @")                          \
    /* copy, paste, clear, undo */                          \
    X(PatternCopied, "GROUND # COPIED")                      \
    X(NoEmptyGround, "NO GROUND IS EMPTY")                   \
    X(LaneCopied, "LANE # COPIED")                          \
    X(PastedToPattern, "PASTED TO GROUND #")                 \
    X(PastedSoundsDiffer, "PASTED, SOUNDS DIFFER")           \
    X(PastedEffectsFull, "PASTED, 12 FX MAX")                \
    X(PastedToLane, "PASTED TO LANE #")                     \
    X(PastedToLaneOf, "PASTED: G# LANE #")                  \
    X(PastedLocksLost, "PASTED, SOME LOCKS LOST")           \
    X(LockCleared, "LOCK CLEARED")                          \
    X(LocksCleared, "# LOCKS CLEARED")                      \
    X(NoLocksOnStep, "NO LOCKS ON STEP")                    \
    X(SongEmpty, "SONG IS EMPTY")                           \
    X(StepEmpty, "STEP # IS EMPTY")                         \
    X(StepRemoved, "STEP # REMOVED")                        \
    FOLLY_HOUSE_TOASTS(X)                                   \
    X(Alone, "LANE # ALONE")                                \
    X(OthersBack, "OTHER LANES BACK")                       \
    X(StepsKeep, "# STEPS HOLD @")                          \
    X(NoLaneDucks, "NO LANE HAS PUMP")                  \
    X(NoLaneSends, "NO LANE SENDS HERE")                    \
    X(TurnFirst, "TURN @ FIRST")                            \
    X(LaneIsPump, "LANE # PUMPS OTHERS")                    \
    X(PumpDepthOff, "PUMP'S PAGE: DEPTH 0")                 \
    X(IntoNeedsBoth, "NEEDS DELAY AND REVERB")              \
    X(LockStep, "LOCK STEP #")                              \
    X(LockOff, "LOCK OFF")                                  \
    X(NotLockable, "NOT LOCKABLE")                          \
    X(LaneEmpty, "LANE # IS EMPTY")                         \
    X(LaneEmptied, "LANE # EMPTIED")                        \
    X(EditsCleared, "EDITS CLEARED")                        \
    X(PatternEmpty, "GROUND # IS EMPTY")                     \
    X(PatternEmptied, "GROUND # EMPTIED")                    \
    X(Undone, "UNDONE: @")                                  \
    X(CalledOff, "CALLED OFF: @")                           \
    X(Redone, "REDONE: @")                                  \
    X(UndoneOne, "ONE STEP UNDONE")                         \
    X(RedoneOne, "ONE STEP REDONE")                         \
    /* projects on the card */                              \
    X(SlotDeleted, "SLOT # DELETED")                        \
    X(KitKept, "@ KEPT")                                    \
    X(KitDeleted, "@ DELETED")                              \
    X(KitBack, "@ BACK")                                    \
    X(UndoLosesSamples, "UNDO LOSES # SAMPLES")             \
    X(UndoBringsOlderSave, "UNDO BRINGS OLDER SAVE")        \
    X(EmptyAgain, GLYPH_RING " AGAIN EMPTIES @")            \
    X(TakeAgain, GLYPH_RING GLYPH_OK " AGAIN DELETES @")    \
    X(DeleteUnreadable, "UNREADABLE: " GLYPH_RING GLYPH_OK " DELETES")  \
    X(Loaded, "@ LOADED")                                   \
    X(LoadedLeft, "@ WITH YOUR CHANGES")                    \
    X(LoadedSaved, "@ AS SAVED")                            \
    X(Resumed, "@ IS BACK")                                 \
    X(OlderSaveLoaded, "OLDER SAVE LOADED")                 \
    X(SamplesMissing, "SAMPLES MISSING: #")                 \
    X(SavedToSlot, "SAVED TO SLOT #")                       \
    X(OverwroteSlot, "OVERWROTE SLOT #")                    \
    X(SongNotSaved, "@ NOT SAVED")                          \
    X(SongLeft, "@ CHANGES KEPT")                           \
    X(SongKept, "@ KEPT: SLOT #")                           \
    X(SongCopied, "@ COPIED")                               \
    X(SampleMemoryFull, "SAMPLE MEMORY FULL")               \
    X(SamplesAdded, "SAMPLES ADDED: #")                     \
    X(PresetsIgnored, "PRESETS IGNORED: #")                 \
    X(Loading, "LOADING" GLYPH_ELLIPSIS)                    \
    X(Deleting, "DELETING" GLYPH_ELLIPSIS)                  \
    X(SavingPreset, "SAVING PRESET" GLYPH_ELLIPSIS)         \
    X(Checking, "CHECKING" GLYPH_ELLIPSIS)                  \
    X(Saving, "SAVING" GLYPH_ELLIPSIS)                      \
    X(LoadingSamples, "LOADING SAMPLES" GLYPH_ELLIPSIS)     \
    /* the board's test sessions (K cards) */            \
    X(RunDone, "@ DONE: POWER OFF")                         \
    X(RunPowerCycle, "@: POWER CYCLE NOW")                  \
    X(RunByHand, "@ RUN #/#: PLAY")                         \
    X(RunHoldStop, "HOLD STOP TO END")                      \
    X(RunNamed, "RUN #/#: @")                               \
    /* presets, kits, samples */                            \
    X(SavePreset, "SAVE PRESET")                            \
    X(NoAlternates, "NO ALTERNATES HERE")                   \
    X(ReplaceAgain, GLYPH_OK " AGAIN REPLACES @")                  \
    X(PresetSaved, "@ SAVED")                               \
    X(KitLanding, "KIT STILL COMING IN")                      \
    X(SlotKitMissing, "NO KIT @")                          \
    X(SongKitsFull, "SONG HOLDS # KITS")                    \
    X(SongHasKit, "STOP TO CHANGE SOUNDS")     \
    X(ToLane, "@ > LANE #")                                 \
    X(NameNotKept, "@ NOT KEPT")                            \
    X(NameFound, "@ FOUND")                                 \
    X(VoicesCut, "VOICES CUT TO #")                         \
    X(LaneNow, "LANE # NOW @")                              \
    X(NameLocksLost, "@, # LOCKS LOST")                     \
    X(FirstIn, "FIRST IN @")                                \
    X(LastIn, "LAST IN @")                                  \
    X(FolderSamples, "@: # SAMPLES")                        \
    X(StepFollowsLane, "STEP # FOLLOWS LANE")               \
    X(MostSamplesCut, "# SAMPLES CUT ALREADY")              \
    X(Slices, "# SLICES, # BEATS")                          \
    X(SliceTooShort, "SLICE TOO SHORT")                     \
    X(OneSliceAtATime, "SLICES ONE BY ONE")                 \
    X(WholeSample, "WHOLE SAMPLE")                          \
    X(LoopFound, "LOOP FOUND")                              \
    X(NoBetterLoop, "NO BETTER LOOP")                       \
    /* recording and export */                              \
    X(TakeDropped, "TAKE DROPPED")                          \
    X(TakeNotKept, "TAKE NOT KEPT")                         \
    X(TakeKept, "@ KEPT IN REC")                            \
    X(RecDisarmed, "REC DISARMED")                          \
    X(RecAgainDrops, GLYPH_REC " AGAIN DROPS TAKE")                \
    X(NoRoomForTakes, "NO ROOM FOR TAKES")                  \
    X(SampleListFull, "SAMPLE LIST FULL")                   \
    X(WaitingForSound, "WAITING FOR SOUND")                 \
    X(Recording, "RECORDING")                               \
    X(WaitingForBar, "WAITING FOR THE BAR")                 \
    X(NoRoomForBars, "NO ROOM: FEWER BARS")                 \
    X(BarsDoIt, "BARS DOES THAT")                          \
    X(TakeOffBars, "TAKE LOST ITS BARS")                    \
    X(TakeClipped, "TAKE CLIPPED")                          \
    X(ExportMissing, "SAVED, # WAVS MISSING")               \
    X(SongSaved, "SONG SAVED TO @")                         \
    X(StemsSaved, "STEMS SAVED TO @")                       \
    X(MidiSaved, "MIDI SAVED TO @")                         \
    X(ExportStopped, "EXPORT STOPPED")                      \
    X(TooManyFiles, "TOO MANY FILES")                       \
    X(FolderNameTaken, "FOLDER NAME TAKEN")                 \
    X(NothingPlaysHere, "NOTHING PLAYS HERE")               \
    X(TooManyMidiNotes, "TOO MANY MIDI NOTES")              \
    X(TooLongToPreview, "TOO LONG TO PREVIEW")              \
    X(FileUnreadable, "FILE UNREADABLE")                    \
    X(PickedSample, "#/# @")                                \
    X(TooLongForWeb, "TOO LONG FOR WEB")                    \
    /* effects, filters, the CPU governor */                \
    X(FxReset, "@ RESET")                                   \
    X(NoEffectInPlace, "NO EFFECT HERE YET")                \
    X(EffectCopied, "@ COPIED")                             \
    X(EffectPasted, "@ ON LANE #")                          \
    X(NoEffectCopied, "NO EFFECT COPIED YET") \
    X(NothingToClear, "NOTHING TO CLEAR HERE")              \
    X(AlreadyDefaults, "ALREADY AT DEFAULTS")               \
    X(CpuGaveUp, "CPU: @")                                  \
    X(CpuRestored, "RESTORED: @")                           \
    /* why a knob is greyed (Cell::why) */                  \
    X(NeedsPitchOnKey, "NEEDS PITCH: FOLLOWS")            \
    X(WorldLanesOnly, "FOR WORLD LANES")                    \
    X(OwnStepsOnly, "FOR A LANE'S STEPS")                   \
    X(LoopHasItsTime, "A LOOP KEEPS TIME")                \
    X(NothingOnKnob, "NOTHING ON THIS KNOB")                \
    X(NothingToTurn, "NOTHING TO TURN")                     \
    X(NoStart, "@ HAS NO START")                            \
    X(NothingToPick, "NOTHING TO PICK HERE")                \
    X(NoSamplesOnCard, "NO SAMPLES ON CARD")                \
    X(NeedsArpMode, "NEEDS AN ARP MODE")                    \
    X(NeedsChord, "NEEDS A CHORD")                          \
    X(NeedsTwoSides, "NEEDS A STEREO SOUND")                \
    X(ArpSplitsStep, "ARP SPLITS THE STEP")                 \
    X(HitsFirst, "TURN HITS FIRST")                         \
    X(AlwaysStruck, "SOUND ALWAYS STRIKES")                 \
    X(LaneStaysHere, "PLAYS IS HERE ONLY")                \
    X(LaneOnlyOut, "LANE #: OUT ONLY")                    \
    X(LaneOutNoNotes, "SENDS HAS NO NOTES")               \
    X(NeedsMidiChannel, "NEEDS A MIDI CHANNEL")             \
    X(LineInOnly, "LINE IN ONLY")                           \
    X(WorldMovesChords, "A WORLD MOVES CHORDS")             \
    X(SoundLacksIt, "THIS SOUND LACKS IT")                  \
    X(OnlyAWave, "WAVES ONLY")                              \
    X(FadeNeedsNote, "FADE NEEDS EACH NOTE")                \
    X(GlideNeedsSmooth, "GLIDE NEEDS SMOOTH")               \
    X(ModelNotFilter, "MODEL MUST BE FILTER")              \
    X(MixHasNoHits, "MIX HAS NO HITS")                     \
    X(MoverAimed, "@")                                      \
    X(MoverCant, "NO MOD ON @")                             \
    X(NothingToReplace, "NOTHING TO REPLACE")               \
    X(NoWorldInSlot, "NO WORLD HERE YET")         \
    X(SourceMakesHits, "PATTERN MAKES THE HITS")            \
    X(LaneInNoWorld, "IN NO WORLD")                \
    X(LaneFollows, "IT FOLLOWS LANE #")            \
    X(NothingToThin, "NOTHING TO THIN HERE")       \
    X(ThinRestsIt, "HOME'S THIN RESTS IT")         \
    X(WorldsBusy, "ALL WORLDS ARE BUSY")           \
    X(OneWorldHere, "ONE WORLD HERE")                       \
    X(NoStepsYet, "NO STEPS YET")                  \
    X(LaneNoSteps, "LANE # OUT: EMPTY")            \
    X(NoStepsToRide, "LANE # IS EMPTY")           \
    X(WorldHearsNone, "HEARS NOTHING: KNOBS")      \
    X(LaneInName, "LANE # IN @")                            \
    X(LaneOut, "LANE # OUT")                                \
    X(LaneStays, "LANE # STAYS")                            \
    X(StepsUnder, "KEPT, ITS WORLD PLAYS")         \
    X(HitsSometimes, "NOT ALWAYS HEARD: #")        \
    X(WorldHearsNothing, "WORLD HEARS NO LANE")             \
    X(OnlyOneSetting, "ONLY ONE SETTING HERE")              \
    X(LanesKeepTiming, "LANES KEEP THEIR TIMING")           \
    X(NeedsNormalSpeed, "NEEDS RATE: NORMAL")               \
    X(NotUsedByEngine, "NOT USED BY ENGINE")                \
    X(NoSampleToSlice, "NO SAMPLE TO SLICE")                \
    X(SlicesFull, "SLICES ARE FULL")                        \
    X(NothingToMerge, "NOTHING BEFORE TO MERGE")            \
    X(NotOnThisPage, "NOT ON THIS PAGE")                    \
    X(SetupNotLockable, "SETUP KNOB: NOT LOCKABLE")         \
    X(NotUsedByModel, "NOT USED BY MODEL")

// What stops a press: an error, a refusal, or a question before work is lost (control ergonomics). Eyes are on the keys when one
// comes up, so it stays until the next press or turn, and it may name the key that gets past it: at most ten words and 48 characters. A key is
// named by what is printed on it (app/KeyMap.h kCaps). A row belongs here only if it stays true until the player does something.
#define FOLLY_ERRORS(X) \
    X(SamplesIgnored, "SAMPLES ON THE CARD LEFT OUT: #") \
    X(FoldersIgnored, "SAMPLE FOLDERS NOT READ: #") \
    X(FoldersInMore, "SAMPLE FOLDERS SHARING MORE: #") \
    X(EffectsAllTaken, "ALL # EFFECTS TAKEN: @") \
    X(AmpsTaken, "BOTH AMPS IN USE: @") \
    X(ShowAgain, GLYPH_OK " AGAIN PLAYS THE DEMO") \
    X(AgainReplaces, GLYPH_OK " REPLACES @") \
    X(AgainSavesOver, GLYPH_OK " SAVES OVER @") \
    X(SongNoSlot, "NO EMPTY SLOT: RIGHT S BRINGS BACK @") \
    X(WorkNoSlot, "NO EMPTY SLOT: SONG FROM BEFORE NOT KEPT") \
    X(NoEmptySlot, "NO EMPTY SLOT: ROW PICKS ONE TO REPLACE") \
    X(NothingToPlay, "NOTHING TO PLAY: " GLYPH_STEP " HAS STEPS, TOP F SONGS") \
    X(MusicElsewhere, "GROUND # IS EMPTY, YOUR MUSIC IS IN #") \
    X(NoPatternCopied, "NO GROUND COPIED: " GLYPH_SHIFT " + C COPIES IT") \
    X(NothingCopied, "NOTHING COPIED: C COPIES THE LANE") \
    X(NothingMarked, "NOTHING MARKED HERE") \
    X(KnobsWait, "LET GO OF @ TO TURN A KNOB") \
    X(KnobRests, "ANOTHER KNOB NOW: LET GO, THEN TURN") \
    X(NoChordHere, "NO CHORD HERE YET") \
    X(ChordCopied, "CHORD # COPIED") \
    X(NoChordCopied, "NO CHORD COPIED: HOLD C, PRESS " GLYPH_OK) \
    X(SlotCopied, "SLOT # COPIED") \
    X(NoSlotCopied, "NO SLOT COPIED: HOLD C, PRESS " GLYPH_OK) \
    X(PickAStep, "PICK A STEP FIRST: HOLD ITS KEY") \
    X(PickAHit, "PICK A HIT FIRST: " GLYPH_LEFT " OR " GLYPH_RIGHT) \
    X(NoMusicPast, "NO MUSIC PAST HERE: HOLD L, PRESS A LANE KEY") \
    FOLLY_HOUSE_ERRORS(X) \
    X(NoSongCopied, "NO SONG COPIED: HOLD C, PRESS " GLYPH_OK) \
    X(MoversBusy, "ALL FOUR ARE BUSY: SET ONE TO OFF") \
    X(KitStays, "@ IS NOT ONE YOU KEPT: IT STAYS") \
    X(KitNameTaken, "NAME TAKEN: CHARACTER TYPES ANOTHER") \
    X(KitNeedsName, "NO NAME: CHARACTER TYPES ONE") \
    X(KitsFull, "# KITS: " GLYPH_RING GLYPH_OK " DELETES YOURS") \
    X(NoCardCopied, "NO CARD COPIED: HOLD C, PRESS " GLYPH_OK) \
    X(CopiesOwnCards, "A FACTORY CARD: EVERY SONG HAS IT") \
    X(StepLocksFull, "STEP LOCKS FULL: " GLYPH_RING GLYPH_OK " CLEARS THEM") \
    X(PatternLocksFull, "NO ROOM FOR MORE LOCKS") \
    X(PrintWantsAPass, "PRINT KEEPS A WHOLE PASS: PLAY GROUND # ONCE") \
    X(PrintAfterTheBar, "NOT HEARD YET: PRINT AFTER THE BAR LINE") \
    X(LaneIsMuted, "LANE # IS MUTED: LEFT M UNMUTES IT") \
    X(NotOnSteps, "LANE # PLAYS @: " GLYPH_STEP " HAS ITS PATTERN") \
    X(UndoAgainStops, "RIGHT S AGAIN STOPS AND UNDOES @") \
    X(UndoOlder, "OLDER: RIGHT S AGAIN UNDOES @") \
    X(RedoAgainStops, "RIGHT S AGAIN STOPS AND REDOES @") \
    X(NothingToUndo, "NOTHING TO UNDO") \
    X(UndoNotThat, "NO UNDO FOR THAT: RIGHT S AGAIN UNDOES @") \
    X(TempHoldsNothing, "TEMP HOLDS NOTHING") \
    X(NothingToRedo, "NOTHING TO REDO") \
    X(NotUndone, "NOT UNDONE") \
    X(SlotEmpty, "SLOT # IS EMPTY: TURN ROW LEFT FOR NEW") \
    X(WorkUnreadable, "LAST SONG UNREADABLE: THIS IS THE DEMO") \
    X(CrashSongBack, "RESTARTED AFTER A CRASH: LAST SONG IS BACK") \
    X(CrashDemo, "CRASHED TWICE: SONG SET ASIDE, THIS IS THE DEMO") \
    X(WorkNotKept, "WORK NOT KEPT: CARD WRITE FAILED") \
    X(WorkSetAside, "UNSAVED SONG FROM BEFORE: NOW IN PROJECTS") \
    X(SlotUnreadable, "SLOT # UNREADABLE") \
    X(SlotNotDeleted, "SLOT # NOT DELETED") \
    X(PickASlotFirst, "TURN ROW TO A SAVED SONG FIRST") \
    X(CardError, "CARD ERROR: CHECK IT ON A COMPUTER") \
    X(CardRetry, "CARD ERROR, NOT SAVED: TRY AGAIN") \
    X(CardErrorNum, "CARD ERROR #") \
    X(CardWriteFailed, "CARD WRITE FAILED: NOT SAVED") \
    X(NoCard, "NO CARD IN THE SLOT") \
    X(SongFirst, "THE NEXT SONG COMES IN FIRST") \
    X(SongStays, "NO CARD: THIS SONG PLAYS ON") \
    X(CardFormat, "FORMAT THE CARD ON A COMPUTER: FAT32, MBR") \
    X(CardNoAnswer, "CARD DOES NOT ANSWER: TAKE IT OUT, PUT IT BACK") \
    X(CardLocked, "THE CARD IS LOCKED: NOTHING CAN BE SAVED") \
    X(SlotNotOurs, "SLOT HOLDS SOMETHING ELSE: ROW PICKS ANOTHER") \
    X(PresetNotSaved, "PRESET NOT SAVED") \
    X(NoPresetsHere, "NO PRESETS HERE") \
    X(NotTheLoadedSong, "TO NAME A SONG, LOAD OR SAVE IT FIRST") \
    X(CloseLockFirst, "CLOSE THE LOCK FIRST: TAP ITS STEP") \
    X(NameNeedsALetter, "NAME NEEDS A LETTER") \
    X(PresetGone, "NO PRESET TO REPLACE") \
    X(NoPresetFolder, "NO PRESET FOLDER") \
    X(PresetListFull, "PRESET LIST FULL") \
    X(NameTaken, "NAME ALREADY TAKEN") \
    X(CannotSaveThat, "CANNOT SAVE THAT") \
    X(PresetUnreadable, "PRESET UNREADABLE") \
    X(ShiftForSynth, GLYPH_KNOB " + TYPE: SYNTH LANE") \
    X(ShiftChangesInstrument, GLYPH_KNOB " + TURN CHANGES TYPE") \
    X(NothingBehind, GLYPH_KNOB ": NOTHING BEHIND THESE") \
    X(LetGoOfTemp, "LET GO OF TEMP FIRST: LEFT S") \
    X(TakeIsOpen, "SONG NOT LOADED: A TAKE IS OPEN") \
    X(KitTookTweak, "NEW SOUNDS REPLACED THE KNOBS YOU HELD") \
    X(NotExported, "NOT EXPORTED") \
    X(ExportFailed, "EXPORT FAILED") \
    X(CardFull, "CARD FULL: TOP F, THEN " GLYPH_RING GLYPH_OK " DELETES A SONG") \
    X(OnePage, "ONE PAGE HERE")                             \
    X(StepNoWholeMix, "A STEP HAS NO WHOLE MIX")            \
    X(NoCardOnKey, "KEY # IS EMPTY")

namespace app {

enum class Toast : uint16_t {
#define FOLLY_TOAST_ID(id, text) id,
    FOLLY_TOASTS(FOLLY_TOAST_ID) FOLLY_ERRORS(FOLLY_TOAST_ID)
#undef FOLLY_TOAST_ID
};

inline constexpr const char* kToastText[] = {
#define FOLLY_TOAST_TEXT(id, text) text,
    FOLLY_TOASTS(FOLLY_TOAST_TEXT) FOLLY_ERRORS(FOLLY_TOAST_TEXT)
#undef FOLLY_TOAST_TEXT
};
inline constexpr int kToasts = (int)(sizeof(kToastText) / sizeof(kToastText[0]));

#define FOLLY_TOAST_ONE(id, text) +1
inline constexpr int kFirstError = 0 FOLLY_TOASTS(FOLLY_TOAST_ONE);
#undef FOLLY_TOAST_ONE
constexpr bool toastStays(Toast t) { return (int)t >= kFirstError; }   // until the next press or turn (ToastCenter)

inline constexpr int kErrorWords = 10, kErrorChars = 48;
inline constexpr int kToastWords = 4;      // design 11.5
inline constexpr int kToastChars = 24;     // design 11.5: characters on screen (a UTF-8 glyph is one)
inline constexpr int kToastNumChars = 3;   // a number counts as three digits
inline constexpr int kToastNameMin = 6;    // what a name counts toward kToastChars
inline constexpr int kToastNameMax = 40;   // the most of a name a toast shows: where an export went ("Export/", a song's name, "/Song 1 (2).wav"), the longest a toast names

// Characters on screen of `t` with its numbers and names at their counted widths, and its words (runs between spaces).
constexpr int toastChars(const char* t) {
    int n = 0;
    for (; *t; ++t) n += *t == '#' ? kToastNumChars : *t == '@' ? kToastNameMin : ((unsigned char)*t & 0xC0) == 0x80 ? 0 : 1;
    return n;
}
constexpr int toastWords(const char* t) {
    int w = 0;
    for (bool in = false; *t; ++t) {
        if (*t == ' ') in = false;
        else if (!in) { in = true; ++w; }
    }
    return w;
}
constexpr bool toastFits(const char* t) { return toastWords(t) <= kToastWords && toastChars(t) <= kToastChars; }

#define FOLLY_TOAST_CHECK(id, text) static_assert(toastFits(text), "toast " #id " is over four words or 24 characters (design 11.5)");
FOLLY_TOASTS(FOLLY_TOAST_CHECK)
#undef FOLLY_TOAST_CHECK
#define FOLLY_ERROR_CHECK(id, text) static_assert(toastWords(text) <= kErrorWords && toastChars(text) <= kErrorChars, "error " #id " is over ten words or 48 characters");
FOLLY_ERRORS(FOLLY_ERROR_CHECK)
#undef FOLLY_ERROR_CHECK

static_assert(Toast::None == kNoToast, "kNoToast (app/Toast.h) is Toast::None");

// `m` as the panel shows it: its numbers written in, its name cut at kToastNameMax.
template <int N>
void toastText(Str<N>& out, const ToastMsg& m) {
    const char* t = kToastText[(int)m.id < kToasts ? (int)m.id : 0];
    Str<16> nums[2];
    nums[0].num(m.a);
    nums[1].num(m.b);
    int k = 0;
    out.clear();
    for (; *t; ++t) {
        if (*t == '#') out.add(nums[k < 2 ? k++ : 1].c_str());
        else if (*t == '@') {
            int c = 0;
            for (const char* s = m.name; s && *s; ++s) {
                const bool lead = ((unsigned char)*s & 0xC0) != 0x80;
                if (lead && c == kToastNameMax) break;
                c += lead;
                out.ch(*s);
            }
        } else out.ch(*t);
    }
}

}  // namespace app

#endif
