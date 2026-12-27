// What the hand, the cards and the controllers hold at once. None of it is in a project file.
#pragma once

namespace cap {

constexpr int kTempEdits      = 32;
constexpr int kSongKnobs      = 16;    // knobs the song can hold at once (app/SongKnobs.h)
constexpr int kCardMoves      = 24;    // a lane or a world slot each: two effects on all ten lanes, and room
constexpr int kHitRing        = 256;   // per lane (four are spare: HitRing::kSpare)
constexpr int kLearned        = 32;    // the instrument's, across songs
constexpr int kInputEvents    = 32;

}  // namespace cap
