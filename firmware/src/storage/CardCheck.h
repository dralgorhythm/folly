#ifndef __STORAGE_CARD_CHECK_H
#define __STORAGE_CARD_CHECK_H

#include <stddef.h>
#include <stdint.h>

// Is this card safe to write to? FatFs believes the FAT, so writing to a damaged card damages it more. Before the first
// write after a start the whole file system is read, sharing no code with FatFs. A card that fails is still read, but
// never written or repaired.
//
// Refused: what makes allocation dangerous. Passed, or one power cut would end saving for good: clusters allocated to
// nothing, a chain longer than its file, a second FAT behind the first (it isn't read). Old data after a folder's end
// mark is handed back (the report's tails) and the caller must clear it before the first write: a new file overwrites
// the mark, and what lay behind would come to life as entries.
namespace storage {

enum class CardFault : uint8_t {
    None,
    ReadFailed,
    // no FAT32 volume where FatFs found one (FAT12/16, on cards of 2 GB and less, is not checked and so not written),
    // or a bad boot sector
    NoVolume,
    VolumeTooBig,   // more sectors than the card has
    BootCopyDiffers,
    HardError,   // the FAT's flag says a disk error was seen and not fixed
    BadFatEntry,   // a FAT entry points outside the volume
    BadFolder,   // a start cluster outside the volume, or more folder tails than the report has room for
    FreeInChain,   // a file runs through a cluster marked free: the next write would land on it
    CrossLink,   // two files share a cluster
    ChainTooShort,   // a file's chain ends before its size says
    TooManyFolders,
};

const char* cardFaultName(CardFault f);

class SectorReader {
   public:
    virtual ~SectorReader() {}
    virtual bool read(uint32_t lba, uint8_t* buf, uint32_t count) = 0;   // false: not read
};

constexpr int kCardCheckTails = 16;

struct FolderTail {   // sectors of one cluster to clear, from byte `offset` of the first
    uint32_t lba = 0, sectors = 0;
    uint32_t offset = 0;
};

struct CardReport {
    uint32_t clusters = 0, files = 0, folders = 0, lost = 0;
    bool dirty = false;   // the FAT's clean-shutdown flag is off: a computer lost the card while it was mounted
    uint32_t where = 0;   // the cluster or sector of the fault
    uint32_t fsInfoSector = 0;   // 0: the volume has none
    FolderTail tails[kCardCheckTails];
    int tailCount = 0;
    // for FatFs, whose own search goes a sector at a time (firstFree 0: the volume is full)
    uint32_t freeClusters = 0, firstFree = 0;
};

constexpr size_t kCardCheckBuffer = 4096;   // whole sectors, 32-byte aligned for the SD driver
constexpr uint32_t kCardCheckFolders = 4096;   // held at once
constexpr uint32_t kCardCheckFoldersAll = 65536;   // on the whole card; more is a ring of them

// In pieces, so the main loop can run it while someone plays. Write nothing to the card between begin() and the end.
// `volume`: where FatFs mounted. `buffer`: kCardCheckBuffer bytes, free for others between two steps. `map`: one bit
// per cluster; a card using more is walked once per mapful. `folders`: kCardCheckFolders entries. Both are the check's
// until it is done.
class CardCheck {
   public:
    void begin(SectorReader& disk, uint32_t cardSectors, uint32_t volume, uint8_t* buffer, uint8_t* map,
               size_t mapBytes, uint32_t* folders);
    // goes on for about `reads` card reads (of kCardCheckBuffer at most). True: there is more
    bool step(uint32_t reads);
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
    void walk();
    CardFault chain(uint32_t first, uint32_t& length);
    bool entry(uint32_t cluster, uint32_t& value);
    bool read(uint32_t lba, uint8_t* to, uint32_t count);
    CardFault fault(CardFault f, uint32_t where) {
        report_.where = where;
        return f;
    }

    // Every start value is zero: one that isn't puts the whole object, sectorBuf_ too, into flash.
    alignas(32) uint8_t sectorBuf_[kSector] = {};   // a folder's sector: the buffer has the FAT meanwhile
    SectorReader* disk_ = nullptr;
    uint8_t *buffer_ = nullptr, *map_ = nullptr;
    uint32_t* folders_ = nullptr;
    size_t mapBytes_ = 0;
    uint32_t cardSectors_ = 0, part_ = 0;
    uint32_t fat_ = 0, fatSize_ = 0, data_ = 0, clusters_ = 0, perCluster_ = 0;   // the volume's shape
    uint32_t root_ = 0, highest_ = 0;   // highest_: the last cluster in use
    uint32_t mapBase_ = 0;   // the first cluster of this walk's map
    uint32_t window_ = 0, reads_ = 0;   // window_: set by every step()
    uint32_t head_ = 0, tail_ = 0;
    uint32_t cluster_ = 0, sector_ = 0, byte_ = 0;   // the place in a folder; sector_ also in the FAT
    CardReport report_;
    At at_ = At::Done;
    CardFault fault_ = CardFault::None;
};

}   // namespace storage

#endif
