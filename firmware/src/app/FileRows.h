#ifndef __APP_FILEROWS_H
#define __APP_FILEROWS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

namespace app {

enum class FileKind : uint8_t { Folder, Wav, Other, Song };

// A folder's names in borrowed memory: folders first, then files, each A to Z whatever the case. The names grow from
// its start and their order from its end.
class FileRows {
   public:
    void begin(uint8_t* at, size_t bytes) {   // `at + bytes` aligned for a uint32_t
        at_ = reinterpret_cast<char*>(at);
        end_ = reinterpret_cast<uint32_t*>(at + bytes);
        room_ = bytes;
        used_ = 0;
        n_ = 0;
        cut_ = false;
    }
    int count() const { return n_; }
    bool cut() const { return cut_; }   // there were more than it has room for
    FileKind kind(int row) const { return (FileKind)at_[end_[-1 - row]]; }
    const char* name(int row) const { return at_ + end_[-1 - row] + 1; }
    bool add(const char* name, FileKind kind) {
        const size_t need = strlen(name) + 2;
        if (used_ + need + 4 * (size_t)(n_ + 1) > room_) {
            cut_ = true;
            return false;
        }
        char* const at = at_ + used_;
        at[0] = (char)kind;
        memcpy(at + 1, name, need - 1);
        const int row = placeOf(name, kind == FileKind::Folder);
        memmove(end_ - n_ - 1, end_ - n_, sizeof(uint32_t) * (size_t)(n_ - row));
        end_[-1 - row] = (uint32_t)used_;
        used_ += need;
        ++n_;
        return true;
    }
    void drop(int row) {
        memmove(end_ - n_ + 1, end_ - n_, sizeof(uint32_t) * (size_t)(n_ - 1 - row));
        --n_;
    }
    int find(const char* name) const {   // -1: none
        for (int row = 0; row < n_; ++row)
            if (!strcasecmp(this->name(row), name)) return row;
        return -1;
    }

   private:
    int placeOf(const char* name, bool folder) const {
        int lo = 0, hi = n_;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            const bool theirs = kind(mid) == FileKind::Folder;
            if (theirs == folder ? strcasecmp(this->name(mid), name) <= 0 : theirs) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }
    char* at_ = nullptr;
    uint32_t* end_ = nullptr;
    size_t room_ = 0, used_ = 0;
    int n_ = 0;
    bool cut_ = false;
};

}   // namespace app

#endif
