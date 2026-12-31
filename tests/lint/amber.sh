#!/usr/bin/env bash
# Amber is one word on the screen: this waits, for the bar line, the end of a Ground, or the hand (#2001). Its only name is kAmber (gfx/pages/Page.h), and
# these files alone may draw with it, so many times each. Fails on another use, and on amber written as a number.
# A new one here is a new thing that waits: add to its count, and say what it is.
cd "$(dirname "$0")/../.."
allowed="firmware/src/gfx/Screen.cpp 14
firmware/src/gfx/pages/Page.h 2
firmware/src/gfx/pages/Page.cpp 1
firmware/src/gfx/pages/Browse.cpp 1
firmware/src/gfx/pages/Play.cpp 2
firmware/src/gfx/pages/Row.cpp 1"
# Screen.cpp: NEXT and its tokens, REC that waits for PLAY, the fuse, PLAY that waits for a clock, a knob's value on its way, TEMP's mark where a knob goes home to. Page.h: its name, the mark
# round what waits. Page.cpp, Browse: a sound on trial. Play: the M of a mute that will flip. Row: the change that comes next.
now=$(grep -row 'kAmber' firmware/src --include='*.cpp' --include='*.h' | grep -v 'scenes/Wharf.cpp' | sed 's/:.*//' | sort | uniq -c | awk '{print $2, $1}' | sort)   # (Wharf's is a lantern's own)
bad=0
if [ "$now" != "$(sort <<<"$allowed")" ]; then diff <(sort <<<"$allowed") <(printf '%s\n' "$now"); echo "amber means only that something waits: use another colour, or count it in tests/lint/amber.sh"; bad=1; fi
hits=$(grep -rniE '0x(e8a640|e2a44c)' firmware/src --include='*.cpp' --include='*.h' | grep -v 'kAmber = 0xe8a640')
if [ -n "$hits" ]; then printf '%s\n' "$hits"; echo "amber written as a number: kAmber if it waits, another colour if not"; bad=1; fi
[ $bad = 0 ] && echo "amber: every use of it waits for something"
exit $bad
