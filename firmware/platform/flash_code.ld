/* What stays in flash of files that packed_code.ld takes whole: the functions of theirs that the audio interrupt calls. When tools/pack_image.py --check
   names another one of these files, it belongs here. */
    */src/app/Model.cpp.*(.text._ZN3app10findPhrase* .text._ZN3app10putKitPart* .text._ZN3app11findLoopFit* .text._ZN3app11laneEffects*
                          .text._ZN3app11putKitSound* .text._ZN3app11runtimeLock* .text._ZN3app12_GLOBAL__N_110eraseLocks*
                          .text._ZN3app12_GLOBAL__N_110lowerBound* .text._ZN3app14kitEngineLanes* .text._ZN3app15clearSlotMovers*
                          .text._ZN3app15dropLaneEffects* .text._ZN3app16clearEngineLocks* .text._ZN3app7tunedBy* .text._ZN3app8homeRoot*
                          .text._ZN3app8laneLent* .text._ZN3app8lockLoss* .text._ZN3app8rootWith* .text._ZN3app9findLocks* .text._ZN3app9markLocks*)
    /* These the main loop calls while it holds the audio. */
    */src/app/Model.cpp.*(.text._ZN3app7setLock* .text._ZN3app11lanePlaysOn* .text._ZN3app13rowGroundBars* .text._ZN3app10makeGround*)
    /* From a header, so in several files: the linker may keep the one of a file in RAM_D1. */
    *(.text._ZN3app4lens6source* .text._ZN3app4lens7notchOf* .text._ZN3app4lens8degreeOf*)
    /* Only a song whose movers follow another lane runs it. The rest of its file is in RAM_D1. */
    */src/audio/InstrumentMovers.cpp.*(.text._ZN5audio9MoverHost6fallen*)
