#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"

// What a page that handles files would cost on the board (issue 2546), timed by a session's run, a part of PartTour's
// kFiles at a time. All it makes lies in one folder at the card's root, and it removes that again.
namespace board {

class CardTimes {
   public:
    static constexpr const char* kFolder = "_TIMES";
    static constexpr int kFolders = 300, kInEach = 10;   // files of one byte
    static constexpr int kNames = 600;   // of 28 letters, in one folder
    static constexpr uint32_t kCopied = 1024u * 1024u;
    static constexpr int kTimings = 12;
    void begin(int part, uint32_t now);
    // Main loop, once a pass. True: the part is over (one that listens ends with its time)
    bool step(app::Project& pj, app::SampleLib& lib, uint32_t now);
    bool ownsFeed() const { return swapped_ > 0; }   // no lane's sample may be loaded meanwhile (SampleFeed.h)
    void end(app::Project& pj);   // the lane gets its own sample back
    int line(char* t, size_t cap) const;
    // One thing less of what a run left that was cut off. True: call again
    bool clearSome();

   private:
    struct Work {   // the card's part of the main loop, in us
        uint32_t us = 0, most = 0, passes = 0;
        void add(uint32_t t);
    };
    bool makeFolders();
    bool makeNames();
    bool check(uint32_t now);
    bool list(uint32_t now);
    bool copy();
    bool audition(app::Project& pj, app::SampleLib& lib, uint32_t now);
    int pick(const app::SampleLib& lib);
    void failed(int why) {
        if (!error_) error_ = why;
    }
    int part_ = 0, error_ = 0;   // error_: FatFs's, or -1 where the card may not be written
    int at_ = 0, phase_ = 0;
    uint32_t from_ = 0, waitTill_ = 0;
    Work work_, copied_, readBack_;
    uint32_t firstUs_ = 0, halfUs_ = 0, onceMs_ = 0, wallMs_ = 0, crc_ = 0, backCrc_ = 0;
    int rounds_ = 0;
    int lane_ = -1, own_ = 0, swapped_ = 0, wanted_ = -1, picks_ = 0;
    uint32_t frames_ = 0, longest_ = 0;   // of what was read; the slowest from the pick to its sound, ms
};

}   // namespace board
