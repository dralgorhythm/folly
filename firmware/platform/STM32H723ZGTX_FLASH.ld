/*
******************************************************************************
**
**  File        : LinkerScript.ld
**
**  Author      : STM32CubeIDE
**
**  Abstract    : Linker script for STM32H7 series
**                1024Kbytes FLASH and 560Kbytes RAM
**
**                Set heap size, stack size and stack location according
**                to application requirements.
**
**                Set memory bank area and size if external memory is used.
**
**  Target      : STMicroelectronics STM32
**
**  Distribution: The file is distributed as is, without any warranty
**                of any kind.
**
*****************************************************************************
** @attention
**
** Copyright (c) 2025 STMicroelectronics.
** All rights reserved.
**
** This software is licensed under terms that can be found in the LICENSE file
** in the root directory of this software component.
** If no LICENSE file comes with this software, it is provided AS-IS.
**
****************************************************************************
*/

/* Entry Point */
ENTRY(Reset_Handler)

/* Highest address of the user mode stack: the end of DTCM, zero wait states and no D-cache traffic for the main loop's and the render ISR's spills
   (docs/HARDWARE_AUDIT.md, #68; proven in K1).
   Safe for DMA: the SD driver bounces buffers outside AXI SRAM (SD_DMA_REACHES) and no other DMA uses stack memory. */
_estack = ORIGIN(DTCMRAM) + LENGTH(DTCMRAM);
/* A link error if the stack doesn't fit. There is no heap here: `new` takes SDRAM (memory/SdramHeap.h) */
_Min_Stack_Size = 0x4000; /* required amount of stack */
_sstack = _estack - _Min_Stack_Size;   /* the bottom of the reserved stack: main() paints from here for the high-water mark */

/* Specify the memory areas */
MEMORY
{
  ITCMRAM (xrw)    : ORIGIN = 0x00000100,   LENGTH = 64K - 0x100   /* 0x0-0xFF is an MPU no-access null-pointer trap (memory/Mpu.cpp) */
  DTCMRAM (xrw)    : ORIGIN = 0x20000000,   LENGTH = 128K
  FLASH    (rx)    : ORIGIN = 0x08020000,   LENGTH = FLASH_BYTES   /* what the bootloader leaves of 1024K: 896K (firmware/CMakeLists.txt) */
  RAM_D1  (xrw)    : ORIGIN = 0x24000000,   LENGTH = 320K
  RAM_D2  (xrw)    : ORIGIN = 0x30000000,   LENGTH = 32K
  RAM_D3  (xrw)    : ORIGIN = 0x38000000,   LENGTH = 16K
  NOTES    (rw)    : ORIGIN = 0xC0000000, LENGTH = 48K   /* the start of the SDRAM: .sdram_bss, below. The heap begins where that ends, so this is a limit and not a cost */
  PACKED   (rx)    : ORIGIN = 0xC1000000 - PACKED_BYTES, LENGTH = PACKED_BYTES   /* the end of the SDRAM (firmware/CMakeLists.txt); the rest is the heap (memory/SdramHeap.h) */
}

/* Define output sections */
SECTIONS
{
  /* The startup code goes first into FLASH */
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector)) /* Startup code */
    . = ALIGN(4);
  } >FLASH

  /* Before .packed, which claims the rest of these files */
  .flashcode :
  {
    . = ALIGN(4);
    INCLUDE flash_code.ld
    . = ALIGN(4);
  } >FLASH

  /* The functions that miss the I-cache most run from ITCM (zero wait states). The list is picked by
     tools/gen_itcm.py (itcm_functions.ld); it is packed in flash with .packed, unpacked to the start of PACKED and
     copied from there (memory/Packed.cpp), so nothing before memory::unpack() may call it. It comes BEFORE .text so these input
     sections are not claimed by *(.text*). */
  _siitcm = LOADADDR(.itcm);
  .itcm :
  {
    . = ALIGN(4);
    _sitcm = .;
    *(.itcm)
    *(.itcm*)
    INCLUDE itcm_functions.ld
    . = ALIGN(4);
    _eitcm = .;
  } >ITCMRAM AT> PACKED

  /* The static constructors: they run before SDRAM exists, so nothing packed may claim them */
  .startup :
  {
    . = ALIGN(4);
    *(EXCLUDE_FILE(*/src/board/MadeLate.cpp.* */src/gfx/*) .text.startup EXCLUDE_FILE(*/src/board/MadeLate.cpp.* */src/gfx/*) .text.startup.*)
    *(.text._ZN7engines6colour5resetERNS0_5StateE)   /* one of them calls it (fx/MixGrit.h) */
  } >FLASH

  /* The rows that name each knob and its limits: the sound's interrupt reads them, so they can't stay in SDRAM. They are packed and copied like the code
     for ITCM, to RAM_D1, which answers sooner than flash. Nothing may read one before memory::unpack() (tools/pack_image.py --check). */
  .tables :
  {
    . = ALIGN(4);
    _stables = .;
    */src/engines/*(.rodata.*10kParamDefsE)
    */src/fx/lane/*(.rodata.*5kDefsE)
    */src/app/*(.rodata.*10kLaneBytesE .rodata.*13kSamplerKnobsE)
    */src/app/FxParams.cpp.*(.rodata.*L4kAmpE .rodata.*L5kCompE .rodata.*L6kDelayE .rodata.*L6kPunchE .rodata.*L7kChorusE .rodata.*L7kReverbE)
    /* What an engine, an effect and a World is: the calls the sound makes through it, and an effect's own presets */
    */src/engines/*(.rodata.*5kDescE)
    */src/worlds/*(.rodata.*5kDescE)
    */src/fx/lane/*(.rodata._ZN2fx4lane*k*E)
    /* The cards of the DECK, and which lock belongs to which knob of the shared effects */
    *(.rodata.*3app5kDeckE .rodata.*3app7kDeckFxE .rodata.*3app8kFxLocksE)
    . = ALIGN(4);
    _etables = .;
  } >RAM_D1 AT> PACKED

  /* Some of the sound's code runs from RAM_D1, which answers sooner than flash: packed, and copied like the code for ITCM */
  .d1code :
  {
    . = ALIGN(4);
    _sd1code = .;
    INCLUDE d1_code.ld
    . = ALIGN(4);
    _ed1code = .;
  } >RAM_D1 AT> PACKED

  /* Without the debug mailbox (DBOY_DEBUG_HOOK) more of it runs from the two small memories beside RAM_D1. Empty with it.
     The first 2 KB of RAM_D3 are not cached (memory/Mpu.cpp) and stay for what a transfer reads or writes. */
  .d2code :
  {
    . = ALIGN(4);
    _sd2code = .;
    INCLUDE d2_code_choice.ld
    . = ALIGN(4);
    _ed2code = .;
  } >RAM_D2 AT> PACKED

  .d3code ORIGIN(RAM_D3) + 2K :
  {
    . = ALIGN(4);
    _sd3code = .;
    INCLUDE d3_code_choice.ld
    . = ALIGN(4);
    _ed3code = .;
  } >RAM_D3 AT> PACKED

  /* What is packed in flash and used from SDRAM (memory/Packed.h): every text, the tables that are read when something is chosen or loaded, and
     the code only the main loop runs. It is placed where it is used; tools/pack_image.py puts it, packed, behind the image. Before .text and .rodata, so they
     do not claim it. Nothing may read it before memory::unpack(), and no interrupt may name a table of it (tools/pack_image.py --check). */
  .packed :
  {
    _spacked = .;
    _srare = .;
    INCLUDE rare_code.ld
    . = ALIGN(4);
    _erare = .;
    INCLUDE packed_code_choice.ld
    . = ALIGN(4);
    _packed_code = ABSOLUTE(.) - _siitcm;   /* bytes: all up to here is code, and packed as such (memory/PackedForm.h) */
    . = ALIGN(4);
    _slate = .;
    KEEP (*/src/board/MadeLate.cpp.*(.init_array .init_array.*))   /* what memory::makeLate() runs */
    KEEP (*/src/gfx/*(.init_array .init_array.*))
    _elate = .;
    */src/app/Factory*.cpp.*(.rodata .rodata.*)
    */src/app/Starters.cpp.*(.rodata .rodata.*)
    */src/app/DemoSet.cpp.*(.rodata .rodata.*)
    */src/app/Toasts.cpp.*(.rodata .rodata.*)
    */src/app/LedRules.cpp.*(.rodata .rodata.*)
    */src/app/NextPart.cpp.*(.rodata .rodata.*)
    */src/app/FxPresets.cpp.*(.rodata .rodata.*)
    */src/app/SampleLib.cpp.*(.rodata .rodata.*)
    */src/app/Bindings.cpp.*(.rodata.*kBindDescs*)
    */src/app/modes/*(.rodata .rodata.*)
    */src/gfx/pages/*(.rodata .rodata.*)
    */src/gfx/scenes/*(.rodata .rodata.*)
    */src/gfx/*Face.cpp.*(.rodata .rodata.*)
    */src/gfx/Screen.cpp.*(.rodata .rodata.*)
    */src/worlds/*Face.cpp.*(.rodata .rodata.*)
    */src/gfx/SplashArt.cpp.*(.rodata .rodata.*)
    */src/gfx/Spectrum.cpp.*(.rodata .rodata.*)
    */src/gfx/fonts/Fonts.cpp.*(.rodata .rodata.*)
    */ffunicode.c.*(.rodata .rodata.*)
    */src/engines/*(.rodata.*8kPresetsE)
    */src/board/Lcd.cpp.*(.rodata.*kNt35510Init*)
    */src/board/Session.cpp.*(.rodata.*)   /* its runs. (Not .rodata itself: what a static constructor copies) */
    *(.rodata.*3app10kParamRowsE .rodata.*6keymap5kCapsE .rodata.*6keymap7kBriefsE .rodata.*3app11kChordTypesE)
    */src/app/Params.cpp.*(.rodata.*kPages* .rodata.*14kEnginePresetsE)
    *(.rodata.str* .rodata.*.str*)
    . = ALIGN(4);
    _epacked = .;
  } >PACKED
  _copied_on = ABSOLUTE(_spacked) - _siitcm;   /* bytes: what stands before .packed is only copied on, and the heap has it afterwards (memory::packedGiven()) */
  _flash_end = ORIGIN(FLASH) + LENGTH(FLASH);

  /* The program code and other data goes into FLASH */
  .text :
  {
    . = ALIGN(4);
    _sorder = .;
    INCLUDE code_order.ld   /* the sound's busy functions, in the order that has them fight least over the instruction cache (tools/board_cost.py --order). Empty between releases */
    *(.text)           /* .text sections (code) */
    *(.text*)          /* .text* sections (code) */
    *(.glue_7)         /* glue arm to thumb code */
    *(.glue_7t)        /* glue thumb to arm code */
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;        /* define a global symbols at end of code */
  } >FLASH

  /* Constant data goes into FLASH */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
  } >FLASH

  .ARM.extab (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    *(.ARM.extab* .gnu.linkonce.armextab.*)
  } >FLASH
  .ARM (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH

  .preinit_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH

  .init_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH

  .fini_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH

  /* used by the startup to initialize data */
  _sidata = LOADADDR(.data);

  /* Initialized data sections goes into RAM, load LMA copy after code */
  .data :
  {
    . = ALIGN(4);
    _sdata = .;        /* create a global symbol at data start */
    *(.data)           /* .data sections */
    *(.data*)          /* .data* sections */
    *(.RamFunc)        /* .RamFunc sections */
    *(.RamFunc*)       /* .RamFunc* sections */

    . = ALIGN(4);
    _edata = .;        /* define a global symbol at data end */
  } >RAM_D1 AT> FLASH

  /* Uninitialized data section */
  . = ALIGN(4);
  /* What a page remembers from one picture to the next, and the tiles the panel shows: only the main loop's, so it need not lie in RAM_D1.
     memory::sdramHeapEnable() clears it: nothing before that may name it, and no interrupt ever, which would wait for the SDRAM (tools/pack_image.py --check). */
  .sdram_bss (NOLOAD) :
  {
    _ssdram_bss = .;
    . += 32;   /* (nobody's: the SDRAM's own first address is a number the sound's code compares with) */
    */src/gfx/*(.bss .bss.*)
    */src/board/Diag.cpp.*(.bss.*13writeDiagFile*)
    */src/board/Card.cpp.*(.bss.*gCheckE .bss.*7gPlayedE .bss.*19finishPresetReplace* .bss.*11readFolders* .bss.*10readFolder* .bss.*7gFolderE
                           .bss.*11CardPresets9writeFile* .bss.*7hasLeft*3dir .bss.*13loadBackdrops*3dir
                           .bss.*11listPhrases*3sub .bss.*11listPhrases*3dir .bss.*9beginKits*3dir)
    */src/board/Card.cpp.*(.bss.*L5gFileE .bss.*5gSongE .bss.*L7gSampleE .bss.*9gSongFileE .bss.*L7gExportE .bss.*L5gPackE .bss.*L9gKeepFileE .bss.*11gExportPathE .bss.*7ownPath*4path .bss.*8folderAt*)
    */src/board/SampleFeed.cpp.*(.bss.*6gTrialE)
    */src/app/Model.cpp.*(.bss.*11sliceMapFor*6played)
    */src/app/Slicer.cpp.*(.bss.*7gSearch*)
    */src/app/Ui.cpp.*(.bss.*9cutSlices*)
    */ff.c.*(.bss.LfnBuf)
    */src/board/Lcd.cpp.*(.bss._ZN5boardL5gHashE .bss._ZN5boardL4gInkE .bss._ZN5boardL7gInkNewE)
    . = ALIGN(32);
    _esdram_bss = .;
  } >NOTES

  .bss :
  {
    _sbss = .;         /* define a global symbol at bss start */
    __bss_start__ = _sbss;
    *(.bss.dmaBuffers)   /* a whole 1 KB block (memory/DmaBuffers.h): at the front it leaves no gap */
    *(.bss)
    *(.bss*)
    *(COMMON)

    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __bss_end__ = _ebss;
  } >RAM_D1

  /* FIREFORK P4: zero-filled fast data in DTCM (the shared FIR coefficient pool, the PD sine table). Zeroed by the startup code. */
  .dtcm_bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sdtcm_bss = .;
    *(.dtcm_bss)
    *(.dtcm_bss*)
    . = ALIGN(4);
    _edtcm_bss = .;
  } >DTCMRAM

  /* The stack takes the top of DTCM: a link error if it does not fit above .dtcm_bss. */
  ._dtcm_stack (NOLOAD) :
  {
    . = ALIGN(8);
    . = . + _Min_Stack_Size;
  } >DTCMRAM

  .RAM_D2 (NOLOAD) :
  {
    . = ALIGN(32);
    *(.RAM_D2)
    *(.RAM_D2*)
    . = ALIGN(32);
  } >RAM_D2

  .RAM_D3 ORIGIN(RAM_D3) (NOLOAD) :
  {
    . = ALIGN(4);
    *(.RAM_D3)
    *(.RAM_D3*)
    . = ALIGN(4);
  } >RAM_D3
  ASSERT(PACKED_BYTES - _copied_on / 16K * 16K <= 1M + 128K, "PACKED_BYTES: what stays unpacked is more than the 1 MB and 128 KB that memory/Mpu.cpp can keep from being written")
  ASSERT(_ed1code - _sd1code >= 96K, "RAM_D1: the unpacking learns where the sound's code goes afterwards (memory/Packed.cpp)")
  ASSERT(SIZEOF(.RAM_D3) <= 2K, "RAM_D3: only its first 2 KB are not cached (memory/Mpu.cpp)")

  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
