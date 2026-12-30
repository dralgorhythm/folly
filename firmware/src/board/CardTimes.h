#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"

// What the card's pages and saves cost on the board (issue 2546), timed by a session's run while a part of PartTour's
// kFiles plays. All it makes lies in one folder at the card's root, and it removes that again.
namespace board {

class CardTimes {
   public:
    static constexpr const char* kFolder = "_TIMES";
    static constexpr int kFolders = 300, kInEach = 10;   // files of one byte
    static constexpr int kNames = 3000;   // short, in one folder
    static constexpr int kTimings = 16;
    void begin(int part, uint32_t now);
    // Main loop, once a pass. saveWaits: Ui's. True: the part is over (one with nothing to time ends with its time)
    bool step(const app::Project& pj, const app::SampleLib& lib, bool saveWaits, uint32_t now);
    int line(char* t, size_t cap) const;
    // One thing less of what a run left that was cut off. True: call again
    bool clearSome();
    // the card is checked in pieces while a save waits for it, as in a player's build
    bool checksInPieces() const { return checks_; }

   private:
    struct Work {   // the card's part of the main loop, in us
        uint32_t us = 0, most = 0, passes = 0;
        void add(uint32_t t);
    };
    bool makeFolders();
    bool makeNames();
    bool save(bool waits, uint32_t now);
    void sounds(const app::Project& pj, uint32_t now);
    bool list(uint32_t now);
    bool rows(const app::SampleLib& lib);
    bool uses();
    void failed(int why) {
        if (!error_) error_ = why;
    }
    int part_ = 0, error_ = 0;   // error_: FatFs's, or -1 where the card may not be written
    int at_ = 0, phase_ = 0;
    uint32_t from_ = 0;
    Work work_;
    uint32_t wallMs_ = 0;
    int found_ = 0, rounds_ = 0;
    bool checks_ = false;
    static constexpr int kSeen = 8;
    uint32_t seen_[kSeen] = {};   // the song's sounds, a mark for each time they changed
};

}   // namespace board
