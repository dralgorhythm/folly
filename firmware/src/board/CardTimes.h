#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"

// What the card's pages and saves cost on the board (issue 2546), timed by a session's run while a part of PartTour's
// kFiles plays. All it makes lies in one folder at the card's root, and the song it packs in one of that name in
// Sample. It removes both again.
namespace board {

class CardTimes {
   public:
    static constexpr const char* kFolder = "_TIMES";
    static constexpr int kFolders = 300, kInEach = 10;   // files of one byte
    static constexpr int kNames = 1000;   // short, in one folder: it is read again for each new one
    static constexpr int kTimings = 22;
    // The song that is packed is called kFolder
    static constexpr const char* kPack = "Sample/_TIMES";
    static constexpr const char* kPacked = "Sample/_TIMES/_TIMES.DBP";
    // Quiet WAVs: one to move into kTo, and those the packed song plays
    static constexpr const char* kLarge = "LARGE.WAV";
    static constexpr const char* kTo = "_TIMES/TO";
    static constexpr int kOwn = 2;
    static constexpr const char* kOwnWav[kOwn] = {"A.WAV", "B.WAV"};
    static constexpr uint32_t kLargeKb = 8192, kOwnKb = 1024;
    void begin(int part, uint32_t now);
    // Main loop, once a pass. saveWaits: Ui's. True: the part is over (one with nothing to time ends with its time)
    bool step(const app::Project& pj, const app::SampleLib& lib, bool saveWaits, uint32_t now);
    int line(char* t, size_t cap) const;
    // " what=measured/limit" for each limit the part has; `ok` turns false when one is passed, or was never measured.
    // 0: it has none
    int limits(char* t, size_t cap, bool& ok) const;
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
    bool makeLarge();
    bool awaits(const app::Project& pj, const app::SampleLib& lib, uint32_t now);
    bool over(const app::Project& pj, const app::SampleLib& lib);
    void watch(uint32_t now);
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
    // the longest pass of the main loop with one of Card's calls in it
    uint32_t calls_ = 0, passFrom_ = 0, heldMs_ = 0;
    bool called_ = false;
    static constexpr int kSeen = 8;
    uint32_t seen_[kSeen] = {};   // the song's sounds, a mark for each time they changed
};

}   // namespace board
