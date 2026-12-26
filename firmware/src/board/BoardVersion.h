#ifndef __BOARD_BOARDVERSION_H
#define __BOARD_BOARDVERSION_H

// Which Drumboy Pro this is, for NEMDIAG.TXT and CRASH.TXT: a later one has another memory chip (Winbond W9812G6KH, not ISSI IS42S16800J), and Folly runs
// from that memory. The stock firmware (V1.10, Controller::hw_readVersion and Global.h, kHwIdRatio) says that PA3 is open on V1.00 and has a divider on
// every later board. An open pin follows its pull both ways; a divider holds it. That is as far as this looks: which divider would take the ADC.
// Nothing hangs on the answer. It comes with a question mark, because no board but ours has been read.
namespace board {

struct BoardPin { bool up = false, down = false; };   // what PA3 reads with the pull-up, and with the pull-down
constexpr const char* boardName(BoardPin p) { return p.up && !p.down ? "V1.00?" : !p.up && p.down ? "unknown" : "V2.00_or_later?"; }

BoardPin readBoardPin();   // once, at start-up: 2 to 4 ms

}  // namespace board

#endif
