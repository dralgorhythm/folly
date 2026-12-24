// What the hand, the cards and the controllers hold at once: none of it is in a project file.
// A capacity few files size themselves by has its own header here, so raising it rebuilds those files and not the firmware
// (core/Capacity.h has the ones a project's layout or the clock is made of, and the rule).
#pragma once

namespace cap {

constexpr int kTempEdits      = 32;    // values one TEMP hold can move (app/Temp.h): a knob is one, a 16-bit knob counts once
constexpr int kSongKnobs      = 16;    // knobs the song can hold at once (app/SongKnobs.h)
constexpr int kCardMoves      = 24;    // values one card on the table has moved (a lane or a world slot each): two effects on all ten lanes, and room
constexpr int kHitRing        = 256;   // per lane (with DBOY_RIDE on, four of them are spare: HitRing::kSpare)
constexpr int kLearned        = 32;    // controllers that have learned a knob (app/Learned.h): the instrument's, across songs
constexpr int kInputEvents    = 32;    // key/knob InputEvents waiting for the main loop (S07's queue)

}  // namespace cap
