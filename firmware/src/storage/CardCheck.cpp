#include "storage/CardCheck.h"

#include <string.h>

#include "core/Bytes.h"

namespace storage {

namespace {
using core::rd16;
using core::rd32;

constexpr uint32_t kBufferSectors = kCardCheckBuffer / 512, kEntry = 32;
constexpr uint32_t kBad = 0x0FFFFFF7u, kEnd = 0x0FFFFFF8u;
constexpr uint32_t kGoesOn = 0x80000000u;   // on a waiting cluster: its folder is half read, the word below says where
}   // namespace

const char* cardFaultName(CardFault f) {
    switch (f) {
        case CardFault::None: return "OK";
        case CardFault::ReadFailed: return "READ ERROR";
        case CardFault::NoVolume: return "CARD MUST BE FAT32";
        case CardFault::VolumeTooBig: return "WRONG SIZE";
        case CardFault::BootCopyDiffers: return "BOOT SECTOR DAMAGED";
        case CardFault::HardError: return "DISK ERROR FLAGGED";
        case CardFault::BadFatEntry: return "FILE TABLE DAMAGED";
        case CardFault::BadFolder: return "FOLDER DAMAGED";
        case CardFault::FreeInChain: return "FILE TABLE DAMAGED";
        case CardFault::CrossLink: return "FILES OVERLAP";
        case CardFault::ChainTooShort: return "FILE CUT SHORT";
        case CardFault::TooManyFolders: return "TOO MANY FOLDERS";
    }
    return "?";
}

void CardCheck::begin(SectorReader& disk, uint32_t cardSectors, uint32_t volume, uint8_t* buffer, uint8_t* map,
                      size_t mapBytes, uint32_t* folders) {
    report_ = CardReport{};
    fault_ = CardFault::None;
    waiting_ = sector_ = byte_ = mapBase_ = 0;
    disk_ = &disk;
    cardSectors_ = cardSectors;
    part_ = volume;
    buffer_ = buffer;
    map_ = map;
    mapBytes_ = mapBytes;
    folders_ = folders;
    at_ = At::Volume;
}

bool CardCheck::step(uint32_t reads) {
    reads_ = 0;
    window_ = kNoWindow;   // anybody may have used the buffer since the last step
    while (at_ != At::Done && reads_ < reads) {
        const CardFault f = at_ == At::Volume ? volume()
            : at_ == At::Table                ? table()
            : at_ == At::Folder               ? folder()
            : at_ == At::Entries              ? entries(reads)
                                              : tail();
        if (f == CardFault::None) continue;
        fault_ = f;
        at_ = At::Done;
    }
    return at_ != At::Done;
}

bool CardCheck::read(uint32_t lba, uint8_t* to, uint32_t count) {
    ++reads_;
    if (to == buffer_) window_ = kNoWindow;
    return disk_->read(lba, to, count);
}

bool CardCheck::entry(uint32_t cluster, uint32_t& value) {
    const uint32_t sector = cluster / (kSector / 4), first = sector & ~(kBufferSectors - 1);
    if (sector >= fatSize_) return false;
    if (first != window_) {
        const uint32_t n = fatSize_ - first < kBufferSectors ? fatSize_ - first : kBufferSectors;
        if (!read(fat_ + first, buffer_, n)) return false;
        window_ = first;
    }
    value = rd32(buffer_ + (cluster - first * (kSector / 4)) * 4) & 0x0FFFFFFFu;
    return true;
}

CardFault CardCheck::chain(uint32_t first, uint32_t& length) {
    length = 0;
    for (uint32_t c = first;;) {
        // longer than the volume: a ring, outside this walk's map
        if (length >= clusters_) return fault(CardFault::CrossLink, c);
        if (const uint32_t bit = c - mapBase_; bit < mapBytes_ * 8u) {   // others belong to another walk
            if (map_[bit >> 3] >> (bit & 7) & 1) return fault(CardFault::CrossLink, c);
            map_[bit >> 3] = (uint8_t)(map_[bit >> 3] | 1 << (bit & 7));
        }
        ++length;
        uint32_t next;
        if (!entry(c, next)) return fault(CardFault::ReadFailed, c);
        if (next == 0) return fault(CardFault::FreeInChain, c);
        if (next >= kEnd) return CardFault::None;
        if (next < 2 || next >= clusters_) return fault(CardFault::BadFatEntry, c);
        c = next;
    }
}

CardFault CardCheck::volume() {
    uint8_t* const buffer = buffer_;
    if (part_ >= cardSectors_) return CardFault::VolumeTooBig;
    if (!read(part_, buffer, 1)) return CardFault::ReadFailed;
    const uint32_t bps = rd16(buffer + 11), spc = buffer[13], reserved = rd16(buffer + 14), nfats = buffer[16],
                   total = rd32(buffer + 32), fatSize = rd32(buffer + 36);
    const uint32_t root = rd32(buffer + 44), backup = rd16(buffer + 50), fsInfo = rd16(buffer + 48);
    if (rd16(buffer + 510) != 0xAA55 || bps != kSector || spc == 0 || (spc & (spc - 1)) || reserved == 0 || nfats < 1 ||
        nfats > 2 || fatSize == 0 || total == 0 || rd16(buffer + 22) != 0 || rd16(buffer + 19) != 0)
        return CardFault::NoVolume;
    if ((uint64_t)part_ + total > cardSectors_) return CardFault::VolumeTooBig;
    if ((uint64_t)reserved + (uint64_t)nfats * fatSize >= total) return CardFault::NoVolume;
    if (backup != 0 && backup < reserved) {
        // only the volume's shape: an OS sets a dirty flag in the first copy alone, and an old backup is no fault
        if (!read(part_ + backup, buffer, 1)) return CardFault::ReadFailed;
        if (rd16(buffer + 510) == 0xAA55 &&
            (rd16(buffer + 11) != bps || buffer[13] != spc || rd16(buffer + 14) != reserved || buffer[16] != nfats ||
             rd32(buffer + 32) != total || rd32(buffer + 36) != fatSize || rd32(buffer + 44) != root))
            return CardFault::BootCopyDiffers;
    }
    if (fsInfo != 0 && fsInfo < reserved) report_.fsInfoSector = part_ + fsInfo;
    fat_ = part_ + reserved;
    fatSize_ = fatSize;
    perCluster_ = spc;
    data_ = fat_ + nfats * fatSize;
    clusters_ = (total - reserved - nfats * fatSize) / spc + 2;
    if (clusters_ <= 65525) return CardFault::NoVolume;
    if ((uint64_t)fatSize * (kSector / 4) < clusters_) return CardFault::NoVolume;
    if (root < 2 || root >= clusters_) return CardFault::NoVolume;
    if (!read(fat_, buffer, 1)) return CardFault::ReadFailed;
    const uint32_t flags = rd32(buffer + 4);
    report_.dirty = !((flags >> 27) & 1);
    if (!((flags >> 26) & 1)) return CardFault::HardError;
    root_ = highest_ = root;
    at_ = At::Table;
    return CardFault::None;
}

void CardCheck::walk() {
    memset(map_, 0, mapBytes_);
    report_.files = report_.folders = 0;
    report_.tailCount = 0;
    waiting_ = 1;
    folders_[0] = root_;
    at_ = At::Folder;
}

// The second copy of the FAT isn't read: it may be behind the first, and nothing uses it.
CardFault CardCheck::table() {
    const uint32_t s = sector_, n = fatSize_ - s < kBufferSectors ? fatSize_ - s : kBufferSectors;
    if (!read(fat_ + s, buffer_, n)) return fault(CardFault::ReadFailed, fat_ + s);
    for (uint32_t i = 0; i < n * (kSector / 4); ++i) {
        const uint32_t c = s * (kSector / 4) + i;
        if (c < 2 || c >= clusters_) continue;
        const uint32_t v = rd32(buffer_ + i * 4) & 0x0FFFFFFFu;
        if (v != 0) highest_ = c;
        else if (!report_.freeClusters++) report_.firstFree = c;
        if (v != 0 && v != kBad && v < kEnd && (v < 2 || v >= clusters_)) return fault(CardFault::BadFatEntry, c);
    }
    sector_ += n;
    if (sector_ >= fatSize_) walk();
    return CardFault::None;
}

CardFault CardCheck::folder() {
    if (!waiting_) {
        mapBase_ += (uint32_t)mapBytes_ * 8u;
        if (mapBase_ <= highest_) walk();
        else at_ = At::Done;
        return CardFault::None;
    }
    cluster_ = folders_[--waiting_];
    if (cluster_ & kGoesOn) {
        cluster_ &= ~kGoesOn;
        const uint32_t at = folders_[--waiting_];
        sector_ = at / (kSector + 1);
        byte_ = at % (kSector + 1);   // up to kSector: its sector is done
        at_ = At::Entries;
        return read(data_ + (cluster_ - 2) * perCluster_ + sector_, sectorBuf_, 1)
            ? CardFault::None
            : fault(CardFault::ReadFailed, cluster_);
    }
    if (report_.folders == kCardCheckFoldersAll) return CardFault::TooManyFolders;
    sector_ = byte_ = 0;
    ++report_.folders;
    at_ = At::Entries;
    uint32_t length = 0;
    return chain(cluster_, length);
}

CardFault CardCheck::entries(uint32_t reads) {
    const uint32_t c = cluster_;
    if (byte_ == 0 && !read(data_ + (c - 2) * perCluster_ + sector_, sectorBuf_, 1))
        return fault(CardFault::ReadFailed, c);
    while (byte_ < kSector) {
        const uint8_t* d = sectorBuf_ + byte_;
        if (d[0] == 0) {
            at_ = At::Tail;
            return CardFault::None;
        }
        byte_ += kEntry;
        // deleted, a piece of a long name, the volume label
        if (d[0] == 0xE5 || (d[11] & 0x0F) == 0x0F || (d[11] & 0x08)) continue;
        if (d[0] == '.' && (d[1] == ' ' || (d[1] == '.' && d[2] == ' '))) continue;
        const uint32_t start = rd16(d + 20) << 16 | rd16(d + 26), size = rd32(d + 28);
        if (d[11] & 0x10) {
            if (start < 2 || start >= clusters_) return fault(CardFault::BadFolder, c);
            const bool room = waiting_ < kCardCheckFolders - 2 * kCardCheckNested;
            if (!room) {
                if (waiting_ + 3 > kCardCheckFolders) return CardFault::TooManyFolders;
                folders_[waiting_++] = sector_ * (kSector + 1) + byte_;
                folders_[waiting_++] = c | kGoesOn;
            }
            folders_[waiting_++] = start;
            if (room) continue;
            at_ = At::Folder;
            return CardFault::None;
        }
        ++report_.files;
        if (start == 0) {
            if (size != 0) return fault(CardFault::ChainTooShort, c);
            continue;
        }
        if (start < 2 || start >= clusters_) return fault(CardFault::BadFolder, c);
        uint32_t length = 0;
        const CardFault f = chain(start, length);
        if (f != CardFault::None) return f;
        if ((uint64_t)length * perCluster_ * kSector < size) return fault(CardFault::ChainTooShort, start);
        if (reads_ >= reads && byte_ < kSector) return CardFault::None;
    }
    byte_ = 0;
    if (++sector_ < perCluster_) return CardFault::None;
    return nextCluster();
}

// From the end mark to the end of the chain: anything but zeros is reported.
CardFault CardCheck::tail() {
    const uint32_t c = cluster_, lba = data_ + (c - 2) * perCluster_;
    bool dirty = false;
    for (uint32_t k = sector_; k < perCluster_ && !dirty; k += kBufferSectors) {
        const uint32_t n = perCluster_ - k < kBufferSectors ? perCluster_ - k : kBufferSectors;
        if (!read(lba + k, buffer_, n)) return fault(CardFault::ReadFailed, c);
        for (uint32_t i = k == sector_ ? byte_ : 0; i < n * kSector && !dirty; ++i) dirty = buffer_[i] != 0;
    }
    if (dirty) {
        if (report_.tailCount == kCardCheckTails) return fault(CardFault::BadFolder, c);
        report_.tails[report_.tailCount++] = FolderTail{lba + sector_, perCluster_ - sector_, byte_};
    }
    return nextCluster();
}

CardFault CardCheck::nextCluster() {
    uint32_t next;
    if (!entry(cluster_, next)) return fault(CardFault::ReadFailed, cluster_);
    if (next >= kEnd) {
        at_ = At::Folder;
        return CardFault::None;
    }
    cluster_ = next;
    sector_ = byte_ = 0;
    return CardFault::None;
}

}   // namespace storage
