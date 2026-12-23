/* DBOY_PACKED_PANEL: with packed_code.ld, the rest of what the main loop alone runs: the panel, a song's file, Starters.
   Not the canvas and the screen (drawn with on every frame), nor a file with a function an interrupt calls: tools/pack_image.py --check names it.
   Nor what runs after a fault: board/CrashGuard.cpp, which notes it in the clock's backup registers and restarts. The message is drawn after that start. */
    */src/app/Ui*(.text .text.*)
    */src/app/ProjectFile.cpp.*(.text .text.*)
    */src/app/SampleLib.cpp.*(.text .text.*)
    */src/app/LedRules.cpp.*(.text .text.*)
    */src/app/HotSet.cpp.*(.text .text.*)
    */src/app/Clipboard.cpp.*(.text .text.*)
    */src/app/Panel.cpp.*(.text .text.*)
    */src/app/Bindings.cpp.*(.text .text.*)
    */src/app/Starters.cpp.*(.text .text.*)
    */src/app/Print.cpp.*(.text .text.*)
