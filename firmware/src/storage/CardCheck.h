#ifndef __STORAGE_CARD_CHECK_H
#define __STORAGE_CARD_CHECK_H

#include <stddef.h>
#include <stdint.h>

// Is this card safe to write to? FatFs believes the FAT: a cluster marked free is free, whatever a directory says. A card an earlier build damaged, or one that
// went bad somewhere else, therefore gets more damaged by a healthy firmware (a take written into a folder's clusters is how one lost its presets). So before
// the first write after a start the whole file system is read, with no code shared with FatFs and nothing written: every FAT entry, every folder, every chain.
// The firmware then refuses to write to a card that fails, keeps reading from it, and never repairs anything. That is a job for a computer.
//
// What is refused is what makes allocation dangerous or shows a card is not what it says. What is harmless passes, and has to, or one power cut would end saving
// on a card for good: clusters allocated to nothing (lost), a chain longer than its file, the second FAT behind the first (it is not even read).
//
// One thing is handed back instead: old data after the end mark of a folder. Every reader stops at that mark, but a new file overwrites it, and what lay behind
// it comes to life as entries. Nothing a reader can see is there, so the caller clears it (the report's tails) before the first write.
namespace storage {

enum class CardFault : uint8_t {
    None,
    ReadFailed,      // a sector could not be read
    NoVolume,        // no FAT32 volume where FatFs found one (FAT12/16, on cards of 2 GB and less, is not checked and so not written), or a boot sector that makes no sense
    VolumeTooBig,    // the volume claims more sectors than the card has
    BootCopyDiffers, // the backup boot sector describes a different volume
    HardError,       // the FAT's flag says a disk error was seen and not fixed
    BadFatEntry,     // a FAT entry points outside the volume
    BadFolder,       // a folder's or a file's start cluster is outside the volume, or more folders hold old data past their end than the report has room for
    FreeInChain,     // a file runs through a cluster marked free: the next write would land on it
    CrossLink,       // two files share a cluster
    ChainTooShort,   // a file's chain ends before its size says
    TooManyFolders,
};

const char* cardFaultName(CardFault f);   // for the screen and the debug mailbox

class SectorReader {
   public:
    virtual ~SectorReader() {}
    virtual bool read(uint32_t lba, uint8_t* buf, uint32_t count) = 0;   // false: not read
};

constexpr int kCardCheckTails = 16;

struct FolderTail {          // sectors of one cluster to clear, from a byte of the first
    uint32_t lba = 0, sectors = 0;
    uint32_t offset = 0;
};

struct CardReport {
    uint32_t clusters = 0, files = 0, folders = 0, lost = 0;
    bool dirty = false;       // the FAT's clean-shutdown flag is off: a computer lost the card while it was mounted
    uint32_t where = 0;       // the cluster or sector the fault was found at
    uint32_t fsInfoSector = 0;   // 0: the volume has none
    FolderTail tails[kCardCheckTails];
    int tailCount = 0;
    uint32_t freeClusters = 0, firstFree = 0;   // for FatFs, which would look for the first free one a sector at a time (firstFree 0: the volume is full)
};

constexpr size_t kCardCheckBuffer = 4096;      // whole sectors, 32-byte aligned for the SD driver
constexpr uint32_t kCardCheckFolders = 4096;   // folders the walk can hold at once
constexpr uint32_t kCardCheckFoldersAll = 65536;   // folders on the whole card: more is a ring of them, or nobody's sample card

// The check, a piece at a time, so the main loop can run it while someone plays. Nothing may be written to the card between begin() and the end of it.
// `volume` is where FatFs mounted: what is checked has to be what gets written. `buffer` is kCardCheckBuffer bytes, free for others between two steps. `map` is one
// bit per cluster, and a card that uses more clusters than it has room for is walked once per mapful: 512 GB takes no more memory than 32. `folders` is
// kCardCheckFolders entries; both are the check's until it is done, and come from the caller, who has SDRAM.
class CardCheck {
   public:
    void begin(SectorReader& disk, uint32_t cardSectors, uint32_t volume, uint8_t* buffer, uint8_t* map, size_t mapBytes, uint32_t* folders);
    bool step(uint32_t reads);   // goes on for about `reads` reads of the card (of kCardCheckBuffer at most). True: there is more
    CardFault fault() const { return fault_; }   // once step() was false
    const CardReport& report() const { return report_; }

   private:
    static constexpr uint32_t kSector = 512, kNoWindow = 0xFFFFFFFFu;
    enum class At : uint8_t { Done, Volume, Table, Folder, Entries, Tail };
    CardFault volume();
    CardFault table();
    CardFault folder();
    CardFault entries(uint32_t reads);
    CardFault tail();
    CardFault nextCluster();
    void walk();   // from the root, with the map empty
    CardFault chain(uint32_t first, uint32_t& length);
    bool entry(uint32_t cluster, uint32_t& value);
    bool read(uint32_t lba, uint8_t* to, uint32_t count);
    CardFault fault(CardFault f, uint32_t where) { report_.where = where; return f; }

    // Every start value is zero: one that isn't puts the whole object, sectorBuf_ too, into flash.
    alignas(32) uint8_t sectorBuf_[kSector] = {};   // (a folder's sector: the buffer has the FAT meanwhile)
    SectorReader* disk_ = nullptr;
    uint8_t *buffer_ = nullptr, *map_ = nullptr;
    uint32_t* folders_ = nullptr;
    size_t mapBytes_ = 0;
    uint32_t cardSectors_ = 0, part_ = 0;
    uint32_t fat_ = 0, fatSize_ = 0, data_ = 0, clusters_ = 0, perCluster_ = 0;   // the volume's shape
    uint32_t root_ = 0, highest_ = 0;   // highest_: the last cluster in use, past which there is nothing to walk for
    uint32_t mapBase_ = 0;              // the first cluster of this walk's mapful
    uint32_t window_ = 0, reads_ = 0;   // window_: set by every step()
    uint32_t head_ = 0, tail_ = 0;                     // the folders that wait
    uint32_t cluster_ = 0, sector_ = 0, byte_ = 0;     // where it is in a folder; sector_ also in the FAT
    CardReport report_;
    At at_ = At::Done;
    CardFault fault_ = CardFault::None;
};

}  // namespace storage

#endif
