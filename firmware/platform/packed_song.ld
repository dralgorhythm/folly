/* What answers a knob that is turned, a key of a mode, a preset that is taken, and what the start-up runs once. The same rules as packed_code.ld's.
   By function where an interrupt calls the rest of the file. */
    */src/app/UiKeys.cpp.*(.text .text.*)
    */src/app/Take.cpp.*(.text .text.*)
    */src/app/Toasts.cpp.*(.text .text.*)
    */src/app/SampleCache.cpp.*(.text .text.*)
    */src/app/KnobHand.cpp.*(.text._ZN3app8KnobHand* .text._ZNK3app8KnobHand* .text._ZZN3app8KnobHand* .text._ZN3app9SongKnobs6turned* .text._ZN3app9SongKnobs8returned*)
    */src/app/Params.cpp.*(.text._ZN3app[^15]* .text._ZN3app1[^16]* .text._ZNK3app* .text._ZN3app11[^s]*)
    */src/app/Model.cpp.*(.text._ZN3app3v107setLock* .text._ZN3app3v1010makeGround* .text._ZN3app3v1010keepPhrase* .text._ZN3app3v109lockKeyOf*
                          .text._ZN3app3v109setEngine* .text._ZZN3app13rowGroundBars* .text._ZN3app11rowKitsFree* .text._ZN3app3v1010removeLock*
                          .text._ZN3app3v1013nextOwnPhrase*)
    */src/app/CostBridge.cpp.*(.text._ZN3app8partDescERKNS_3v107ProjectEih .text._ZN3app3StrILi24EE3num* .text._ZN3app3StrILi96EE3num*)
    */src/app/WaveLib.cpp.*(.text._ZN3app10formatWave*)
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
    /* ST's drivers name these, and nothing here asks for them: the board is no I2C slave, and its MIDI is a byte at a time through the FIFO. */
    */stm32h7xx_hal_i2c.c.*(.text.I2C_ITSlaveCplt .text.I2C_Slave_ISR_IT .text.I2C_Slave_ISR_DMA .text.I2C_ITAddrCplt .text.I2C_ITSlaveSeqCplt .text.I2C_ITListenCplt)
    */stm32h7xx_hal_uart.c.*(.text.UART_RxISR_16BIT*)
