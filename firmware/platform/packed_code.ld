/* DBOY_PACKED_CODE: the code that only thinks about and draws pages, INCLUDEd in the linker script's .packed. Only what the main loop alone calls:
   tools/pack_image.py --check fails when an interrupt can reach any of it. */
    */src/gfx/pages/*(.text .text.*)
    */src/gfx/scenes/*(.text .text.*)
    */src/views/*(.text .text.*)
    */src/worlds/*Face.cpp.*(.text .text.*)
    */src/app/modes/*(.text .text.*)
