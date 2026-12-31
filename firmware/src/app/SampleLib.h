#ifndef __APP_SAMPLE_LIB_H
#define __APP_SAMPLE_LIB_H

#include <stddef.h>
#include <stdint.h>

#include <bitset>

#include "app/Roles.h"

// The SD card's samples (indexed at boot, loaded into an SDRAM cache when needed), or the twelve built-in drums. Mono,
// 16 bit. One not loaded has data == nullptr and plays nothing.
namespace app {

constexpr int kMaxSamples = 4096;   // one costs 48 B of SDRAM
constexpr int kCardSamples = kMaxSamples - 128;   // the card's files stop here: the rest is for takes and missing ones
constexpr int kTakePlaces = 16;   // of those, the last ones are only a take's
constexpr int kShownSamples = 2;   // past the list: a file only looked at (FILES), and the one before it
constexpr int kSamplePathMax = 256;   // a song's file holds no longer key
constexpr int kMaxSampleCats = 128;   // past the end the folders share MORE; the last place is REC's
constexpr int kSampleNameLen = 24;

using SampleSet = std::bitset<kMaxSamples>;

struct SampleItem {
    char name[kSampleNameLen];
    uint8_t cat;   // never 0 (ALL)
    int8_t level;   // loudness match (TAGS.TXT), 0.5 dB; 0: as recorded
    // while the card is being read: the sample a hit plays instead, + 1; 0: none
    uint16_t standIn;
    uint32_t length;   // frames
    uint32_t rate;   // Hz
    const int16_t* data;   // nullptr: not loaded
    const char* path;   // nullptr: built in
    uint8_t bad;   // unreadable: not tried again until the card restarts
    uint8_t role;   // app::Role, from TAGS.TXT or the folder's name
    uint8_t root;   // MIDI note; 0: none
    uint8_t chord : 1;   // a whole chord (app/ChordSound.h)
    uint8_t partial : 1;   // data holds only the start
    uint8_t gone : 1;   // a song or kit names it and it was not on the card (SampleLib::addMissing)
    uint8_t untagged : 1;   // its folder's TAGS.TXT is still to be read
    uint8_t moved : 1;   // its path is another one since the list was sorted
    uint8_t packed : 1;   // copied beside the song being packed (app/SongPack.h)
};

struct SampleLib {
    int count = 0;
    // later ones (takes) are in no order. 0: all sorted
    int sortedEnd = 0;
    SampleItem items[kMaxSamples + kShownSamples];
    int catCount = 0;   // cats[0] is "ALL"
    char cats[kMaxSampleCats][12];

    // By the folder's whole name, case ignored. Names alike when cut stay apart.
    int addCategory(const char* name);
    void sortCategories(int from);
    int foldersInMore() const { return inMore_; }
    // For a project file: its path in Sample or FOLLY/SAMPLES, or from the card's root with a "/" first, or "@" + a
    // built-in one's name.
    void keyOf(int i, char* out, int size) const;
    // While a packed song's file is written: the folder in Sample that `packed` samples are named in, else nullptr.
    const char* packs = nullptr;
    // While a song's file outside the slots is read: its path from the card's root, else nullptr.
    const char* songAt = nullptr;
    // A key that begins with that file's own name is a sample packed beside it, wherever the folder lies now and
    // whatever it is called. False: not one, or not there. `i`: its place in the list, -1: no room.
    bool besideSong(const char* key, int& i);
    // A packed sample's file name. Files the card may take for one name get a number, the same each time it is asked.
    template <int N>
    void packedName(int i, Str<N>& out) const {
        const char* const file = fileOf(i);
        const int stem = (int)strlen(file) - 4;
        int same = 1;
        for (int k = 0; k < i; ++k) same += items[k].packed && maySame(fileOf(k), file);
        // a name that ends like a number of ours always gets one, or it could be another's
        const char* const mark = strrchr(file, '#');
        const bool marked =
            mark && mark[1] >= '0' && mark[1] <= '9' && (int)strspn(mark + 1, "0123456789") == file + stem - mark - 1;
        for (int k = 0; k < stem; ++k) out.ch(file[k]);
        if (same > 1 || marked) out.add(" #").num(same);
        out.add(file + stem);
    }
    void keyWithin(int i, char* out, int size) const;   // no room: "*" (no file name has one) + the key's end
    int find(const char* key) const;   // -1: none. Ignores case
    int whole(const char* path) const;   // exact case
    bool plays(int i) const { return i >= 0 && (i < count || (i >= kMaxSamples && i < kMaxSamples + kShownSamples)); }
    // A file by its path from the card's root, which begins with no "/": its place in the list. One not listed joins it
    // with `stay`, else it takes a shown place until the call after next. -1: no room, or the path is too long.
    int fileAt(const char* path, bool stay);
    // A file that has a copy at `to`, by such paths: whoever plays it plays the copy from here on, UNDO's songs and the
    // kits too. Its old place is in no list then
    void moved(const char* from, const char* to);
    void hide(const char* path, bool on);   // a file about to be deleted: no lane may play it
    static bool keyOfFile(const char* path, char (&key)[kSamplePathMax]);   // false: too long
    // The same, asking the card: where FOLLY/SAMPLES has one of the same name, one in Sample gets its "/" path
    bool keyAt(const char* path, char (&key)[kSamplePathMax]) const;
    uint32_t shows = 0;   // counts the shown ones
    bool (*onCard)(const char* path) = nullptr;   // whether the card has a file, by its path. Unset: no
    bool leftOut = false;   // the card has files that the list has not: no room, or packed since
    bool lacks(const char* key) const {   // the card, as far as is known
        const int i = find(key);
        return i < 0 ? !elsewhere(key) : items[i].gone;
    }
    // Lists a path the card lacks, with no audio, so a save names it again. -1: a built-in one's name, or no room.
    int addMissing(const char* path);
    // Memory for a listed path; nullptr: full. Below 0: the last bytes back. Unset: nothing missing is listed.
    char* (*pathRoom)(int bytes) = nullptr;
    static const char* folderName(const char* folder);   // a category's name from a folder's whole path
    static void nameOf(const char* file, char (&out)[kSampleNameLen]);   // without .wav; a long one loses its middle
    // A take's name, the song's first word and a number: "PAPER TAKE 2". Returns the number, 0: none is left. It is
    // `want` if that is free, else past `above` and the highest the list has with that word; after 9999 the lowest free
    // one past `above`. `but`: a sample that doesn't count
    int takeName(const char* song, int but, int above, char (&out)[kSampleNameLen], int want = 0) const;
    // A category's samples need not sit together. Main loop only.
    int catSize(int c) const;
    int catPlace(int i) const;   // from 0
    int catFirst(int c) const;   // -1: none
    int catNext(int i, int dir) const;   // -1 at its end
    // the nearest category with samples, or c at the end. `all`: ALL counts
    int catStep(int c, int dir, bool all) const;
    int catsInUse(int c, int& place) const;   // categories with samples; `place`: c's among them, from 0
    // A folder's TAGS.TXT (tools/sample_pack.py) on its samples first..end-1; returns how many. A line a file,
    // tab-separated, # comments: name, role, root (MIDI or -), three columns read elsewhere, level (dB), WHOLE for a
    // whole chord. An unfinished last line is left over. A sample no line names keeps roleOfFolder's.
    int applyTags(int first, int end, const char* text, size_t n, size_t* used = nullptr);
    static uint8_t roleOfFolder(const char* folder);   // by the name's last word ("ATTIC KICK", "Hats"), or 0
    // Semitones (-5..+6) from a pitched Harmony or Air sample's root to the project's key (0..11); else 0. Must stay in
    // the header: the audio interrupt asks it, and packed_panel.ld packs all of the .cpp.
    int keyShift(int i, int key) const {
        if (i < 0 || i >= count || !items[i].root) return 0;
        const RoleGroup g = roleDesc(items[i].role).group;
        if (g != RoleGroup::Harmony && g != RoleGroup::Air) return 0;
        const int s = ((key - items[i].root) % 12 + 12) % 12;
        return s > 6 ? s - 12 : s;
    }
    float seconds(int i) const { return items[i].rate ? (float)items[i].length / (float)items[i].rate : 0.0f; }

   private:
    // FAT ignores case past ASCII too, by a table that is not here: any letters there count as the same ones.
    static bool maySame(const char* a, const char* b) {
        const auto far = [](const char*& s) {
            const bool is = *s & 0x80;
            while (*s & 0x80) ++s;
            return is;
        };
        for (;; ++a, ++b) {
            if (far(a) != far(b) || strncasecmp(a, b, 1)) return false;
            if (!*a) return true;
        }
    }
    const char* fileOf(int i) const {
        const char* const slash = strrchr(items[i].path, '/');
        return slash ? slash + 1 : items[i].path;
    }
    bool elsewhere(const char* key) const;   // on the card, and in no list: outside the two folders, or left out of it
    char shown_[kShownSamples][kSamplePathMax] = {};
    uint32_t whole_[kMaxSampleCats] = {};   // the whole name's hash: `cats` cuts it
    int inMore_ = 0;
    void placed(SampleItem& it, char* path);   // its name, folder and role
    // Found in one walk when the list has grown. A sample's category must never change in the list but by moved().
    struct Cat {
        int16_t first = -1, last = -1, n = 0;
    };
    const Cat& cat(int c) const;
    mutable Cat found_[kMaxSampleCats];
    mutable int foundOf_ = -1;   // `count` then
};

class SampleRows {
   public:
    template <class F>
    void make(int count, F has) {
        n_ = 0;
        for (int w = 0; w < kWords; ++w) {
            before_[w] = (int16_t)n_;
            bits_[w] = 0;
            for (int i = w * 32; i < count && i < (w + 1) * 32; ++i)
                if (has(i)) {
                    bits_[w] |= 1u << (i & 31);
                    ++n_;
                }
        }
    }
    int count() const { return n_; }
    int at(int row) const;   // -1: none
    int rowOf(int i) const;   // -1: not in the list

   private:
    static constexpr int kWords = kMaxSamples / 32;
    uint32_t bits_[kWords] = {};
    int16_t before_[kWords] = {};
    int n_ = 0;
};

// Once, at start-up; unset: a knob's text is a number.
void setSampleLib(SampleLib* lib);
const SampleLib* sampleLib();
// SampleLib::find; what the card has but no list joins it, and with `missing` what it lacks too. -1: neither
int listedSample(const char* key, bool missing = false);

// `storage`: kFactoryFrames values
constexpr uint32_t kFactoryRate = 44100;
constexpr size_t kFactoryFrames = 285500;
void buildFactorySamples(SampleLib& lib, int16_t* storage, size_t capacity);

}   // namespace app

#endif
