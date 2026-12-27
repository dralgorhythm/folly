/* What answers a knob that is turned, a key of a mode, a preset that is taken, and what the start-up runs once. The same rules as packed_code.ld's.
   By function where an interrupt calls the rest of the file. */
    */src/app/UiKeys.cpp.*(.text .text.*)
    */src/app/Take.cpp.*(.text .text.*)
    */src/app/Toasts.cpp.*(.text .text.*)
    */src/app/SampleCache.cpp.*(.text .text.*)
    */src/app/Params.cpp.*(.text._ZN3app[^15]* .text._ZN3app1[^16]* .text._ZNK3app* .text._ZN3app11[^s]*)
    */src/app/Model.cpp.*(.text._ZN3app3v107setLock* .text._ZN3app3v1010makeGround* .text._ZN3app3v1010keepPhrase* .text._ZN3app3v109lockKeyOf*
                          .text._ZN3app3v109setEngine* .text._ZZN3app13rowGroundBars* .text._ZN3app11rowKitsFree* .text._ZN3app3v1010removeLock*
                          .text._ZN3app3v1013nextOwnPhrase*)
    */src/app/CostBridge.cpp.*(.text._ZN3app8partDescERKNS_3v107ProjectEih .text._ZN3app3StrILi24EE3num* .text._ZN3app3StrILi96EE3num*)
    */src/worlds/*(.text._ZN6worlds*4stopEPKhi .text._ZN6worlds*3whyEPKhhh .rodata._ZZN6worlds*4stopEPKhiE*)
    */src/worlds/WorldHost.cpp.*(.text._ZN6worlds4viewE* .text._ZN6worlds6settleE*)
    */src/worlds/Switchyard.cpp.*(.text._ZN6worlds10switchyard5heardE* .text._ZN6worlds10switchyard6tramInE*)
    */src/audio/Instrument.cpp.*(.text._ZN5audio10Instrument7scopeOf*)
    */src/audio/Recorder.cpp.*(.text._ZN5audio8Recorder5start*)
    */src/board/Recovery.cpp.*(.text .text.*)
    */src/board/Leds.cpp.*(.text .text.*)
    */src/board/SampleFeed.cpp.*(.text .text.*)
    */src/board/SmallLibc.cpp.*(.text._ZN5board5small6format*)
    */src/board/Input.cpp.*(.text._ZN5board5Input4init* .text._ZN5board5Input8setupPad*)
    */src/board/Lcd.cpp.*(.text._ZN5board3Lcd4init* .text._ZN5board3Lcd5start* .text._ZN5board3Lcd5power*)
    */src/gfx/Backdrop.cpp.*(.text._ZN3gfx8Backdrop5parse*)
    */src/codec/Dac.cpp.*(.text._ZN3Dac[^CD]* .text._ZL9codecRead*)
