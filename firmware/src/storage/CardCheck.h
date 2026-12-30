#ifndef __STORAGE_CARD_CHECK_H
#define __STORAGE_CARD_CHECK_H

#include <stddef.h>
#include <stdint.h>

// Is this card safe to write to? FatFs trusts the FAT, so writing to a damaged card damages it more. Before the first
// write after a start this reads the whole file system, sharing no code with FatFs. A card that fails is still read,
// but never written or repaired.
//   Refused: what makes allocation dangerous. Passed, as one power cut can cause them: lost clusters, a chain longer
// than its file, a second FAT that differs from the first (it isn't read).
//   Old data after a folder's end mark is reported (the tails). The caller must clear it before the first write, or it
// comes to life when a new file overwrites the mark.
namespace storage {

enum class CardFault : uint8_t {
    None,
    ReadFailed,
    // no FAT32 volume where FatFs found one (FAT12/16 is not checked and so not written), or a bad boot sector
    NoVolume,
    VolumeTooBig,
    BootCopyDiffers,
    HardError,   // the FAT's flag for a disk error seen and not fixed
    BadFatEntry,
    BadFolder,   // a start cluster outside the volume, or too many folder tails for the report
    FreeInChain,   // a file's cluster is marked free: the next write would land on it
    CrossLink,   // two files share a cluster
    ChainTooShort,   // before the file's size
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
    uint32_t files = 0, folders = 0, lost = 0;
    bool dirty = false;   // the FAT's clean-shutdown flag is off
    uint32_t where = 0;   // the cluster or sector of the fault
    uint32_t fsInfoSector = 0;   // 0: the volume has none
    FolderTail tails[kCardCheckTails];
    int tailCount = 0;
    // for FatFs, whose own search goes a sector at a time (firstFree 0: the volume is full)
    uint32_t freeClusters = 0, firstFree = 0;
};

constexpr size_t kCardCheckBuffer = 4096;   // whole sectors, 32-byte aligned for the SD driver
constexpr uint32_t kCardCheckFolders = 4096;   // a word each that waits; more are read before their own folder goes on
constexpr uint32_t kCardCheckNested = 256;   // that many in one another, two words each, once the others are taken
constexpr uint32_t kCardCheckFoldersAll = 65536;   // on the whole card; more is a ring of them

// In pieces, so the main loop can run it while someone plays. Write nothing to the card between begin() and the end.
// `volume`: the sector FatFs mounted. `buffer`: kCardCheckBuffer bytes, free for others between two steps. `map`: one
// bit per cluster; a bigger card is walked once per mapful. `folders`: kCardCheckFolders entries. Both are the check's
// until it is done.
class CardCheck {
   public:
    void begin(SectorReader& disk, uint32_t cardSectors, uint32_t volume, uint8_t* buffer, uint8_t* map,
               size_t mapBytes, uint32_t* folders);
    // about `reads` card reads (of kCardCheckBuffer at most). True: there is more
    bool step(uint32_t reads);
    CardFault fault() const { return fault_; }   // valid once step() was false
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

    // Every start value is zero: any other puts the whole object, sectorBuf_ too, into flash.
    alignas(32) uint8_t sectorBuf_[kSector] = {};
    SectorReader* disk_ = nullptr;
    uint8_t *buffer_ = nullptr, *map_ = nullptr;
    uint32_t* folders_ = nullptr;
    size_t mapBytes_ = 0;
    uint32_t cardSectors_ = 0, part_ = 0;
    uint32_t fat_ = 0, fatSize_ = 0, data_ = 0, clusters_ = 0, perCluster_ = 0;   // the volume's shape
    uint32_t root_ = 0, highest_ = 0;
    uint32_t mapBase_ = 0;   // the first cluster of this walk's map
    uint32_t window_ = 0, reads_ = 0;   // window_: the first FAT sector in the buffer
    uint32_t waiting_ = 0;   // in folders_, the last one first
    uint32_t cluster_ = 0, sector_ = 0, byte_ = 0;
    CardReport report_;
    At at_ = At::Done;
    CardFault fault_ = CardFault::None;
};

}   // namespace storage

#endif
