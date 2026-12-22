/* DBOY_PACKED_CODE: the code that only thinks about and draws pages. The linker places it where it runs, in SDRAM; tools/pack_code.py puts it, packed, behind
   the image in flash, and memory/PackedCode.cpp unpacks it there at start-up. INCLUDEd before .text, so .text does not claim it.
   Only what the main loop alone calls, and only after the unpacking: tools/pack_code.py --check fails when an interrupt can reach any of it. */
  .startup :   /* the static constructors run before SDRAM exists */
  {
    . = ALIGN(4);
    *(.text.startup .text.startup.*)
  } >FLASH

  .packed :
  {
    _spacked = .;
    */src/gfx/pages/*(.text .text.*)
    */src/gfx/scenes/*(.text .text.*)
    */src/views/*(.text .text.*)
    */src/worlds/*Face.cpp.*(.text .text.*)
    */src/app/modes/*(.text .text.*)
    . = ALIGN(4);
    _epacked = .;
  } >SDRAM_CODE
  _flash_end = ORIGIN(FLASH) + LENGTH(FLASH);
