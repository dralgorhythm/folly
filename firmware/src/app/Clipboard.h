#ifndef __APP_CLIPBOARD_H
#define __APP_CLIPBOARD_H

#include "app/Model.h"

// The panel's copy/paste storage, split out of Ui: one lane, one pattern and one song can be held at a time, each in its own slot (copying
// a lane leaves the pattern and the song held). It stores and hands back; which key was pressed, what is pasted over what, the undo
// snapshot and the toasts stay with Ui. Big (a Pattern and a Song): the board allocates the Ui, and with it this, in SDRAM. Header only.
// Main loop only.
namespace app {

class Clipboard {
public:
    // ---- lane
    bool hasLane() const { return hasLane_; }
    void putLane(const Lane& l) { lane_ = l; hasLane_ = true; }
    const Lane& lane() const { return lane_; }

    // ---- pattern
    bool hasPattern() const { return hasPattern_; }
    void putPattern(const Pattern& p) { pattern_ = p; hasPattern_ = true; }
    const Pattern& pattern() const { return pattern_; }

    // ---- song
    bool hasSong() const { return hasSong_; }
    void putSong(const Song& s) { song_ = s; hasSong_ = true; }
    const Song& song() const { return song_; }

private:
    Lane lane_;
    Pattern pattern_;
    Song song_;
    bool hasLane_ = false, hasPattern_ = false, hasSong_ = false;
};

}  // namespace app

#endif
