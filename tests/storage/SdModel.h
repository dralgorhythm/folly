#pragma once
#include <stddef.h>
#include <stdint.h>

#include <vector>

// The hardware under the real SD driver and FatFs: a card in memory, the SDMMC's DMA and the Cortex-M7 data cache, as unhelpful as
// the real ones are allowed to be.
// Host memory is what the core sees; every 32-byte line a transfer touches has a second copy, what RAM holds, and the DMA works on that
// alone. A line counts as cached until invalidated (the M7 fetches ahead), and a dirty one may be evicted at any moment, also on top of
// what a DMA has just delivered.
namespace sd {

struct Faults {
    uint32_t seed = 1;
    int evictPercent = 25;         // percent of the dirty lines that fall out of the cache during a transfer
    int programmingPolls = 3;      // status polls for which the card is still programming after a write
    bool directAll = false;        // every aligned buffer goes direct (the firmware decides by address; the host cannot)
    // Cut the power after this many sectors have landed (<0: never). The next lands torn, with `torn` at a random word, `tornInWord` a random byte.
    long cutAfterSectors = -1;
    bool torn = false;
    bool tornInWord = false;   // half a file-table entry: no card is known to do it, and the card check then refuses writes
    int lostOnCut = 0;             // sectors acknowledged but not committed when the power went: they revert
    long transferFails = -1;       // the n-th transfer from now fails with a CRC error, once
    long transferHangs = -1;       // the n-th from now never completes unless aborted; if it is not, it lands late
    long writeRejected = -1;       // the n-th write from now is refused: no data lands, and R1 says so at the next status poll
    long stopFails = -1;           // the n-th write from now fails at its stop command, after the data has gone
    long statusStuck = -1;         // the card never leaves programming, from the n-th write from now
    long deadSector = -1;          // every read that has this sector in it fails, for good
    bool noAnswer = false;         // the card does not start: half way in, or dead
    // A build that forgot its cache maintenance, which the model has to catch.
    bool noClean = false, noInvalidateBefore = false, noInvalidateAfter = false;
};

extern Faults faults;

struct Stats {
    long transfers = 0, sectorsWritten = 0, sectorsRead = 0, dirtyOverDma = 0, staleToCard = 0;
    long busyViolations = 0;       // a command sent while the card was programming
    long jumps = 0;                // reads that do not go on where the last one ended: slower on a real card
    long misaligned = 0;           // cache maintenance off a line boundary: it would hit a neighbour
    long lateLandings = 0;         // a transfer that completed after the driver had given up on it
};
extern Stats stats;

void open(uint32_t sectors);
void openSparse(uint32_t sectors); // at the size of a real card: only what is written takes memory. Not for copy(), restore() or same()
uint8_t* image();                  // to write to: the next restore() copies everything back. To read, view()
const uint8_t* view();
uint32_t sectors();
void powerCycle();
bool poweredOff();
void resetCounts();
void saveImage(const char* path);

// restore() of the image it last held copies back only the sectors written since: a power-cut sweep restores 44 MB thousands of times.
struct Image { std::vector<uint8_t> bytes; long id = 0; };
Image copy();
void restore(const Image& to);
const std::vector<uint32_t>& order();   // since the last copy or restore, in order
bool same(const Image& as);        // byte by byte

// A blank FAT32 volume in a partition, as a card is sold. Nothing of FatFs is used for it.
void format(uint32_t sectorsPerCluster);

}  // namespace sd
