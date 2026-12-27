#ifndef __APP_SAMPLE_LIB_H
#define __APP_SAMPLE_LIB_H

#include <stddef.h>
#include <stdint.h>

#include <bitset>

#include "app/Roles.h"

// The SD card's samples (indexed at boot, loaded into an SDRAM cache when needed), or the twelve built-in drums (buildFactorySamples). Mono, 16 bit. One not
// loaded has data == nullptr and plays nothing.
namespace app {

constexpr int kMaxSamples = 4096;     // the stock card has 2500, our packs 384; one costs 48 B of SDRAM
constexpr int kMaxSampleCats = 128;   // past the end the folders share one, MORE; the last place is REC's
constexpr int kSampleNameLen = 24;

using SampleSet = std::bitset<kMaxSamples>;   // 512 B

struct SampleItem {
    char name[kSampleNameLen];
    uint8_t cat;                 // never 0: that is ALL
    int8_t level;                // its loudness match (TAGS.TXT), 0.5 dB; 0: as recorded
    uint16_t standIn;            // while the card is still being read: the sample a hit plays instead (its number + 1; 0: none)
    uint32_t length;             // frames
    uint32_t rate;               // Hz
    const int16_t* data;         // nullptr: not loaded
    const char* path;            // nullptr: built in
    uint8_t bad;                 // unreadable: not tried again until the card is started again
    uint8_t role;                // app::Role, from TAGS.TXT or the folder's name
    uint8_t root;                // MIDI note, from TAGS.TXT (0: none)
    uint8_t chord : 1;           // recorded as a whole chord (app/ChordSound.h)
    uint8_t partial : 1;         // data holds only the start (board/Card loadForAudition)
};

struct SampleLib {
    int count = 0;
    int sortedEnd = 0;                   // end of the card's sorted run: later ones (takes) are in no order. 0: all sorted
    SampleItem items[kMaxSamples];
    int catCount = 0;            // cats[0] is "ALL"
    char cats[kMaxSampleCats][12];

    // A folder's category by its whole name, capitals not counted: existing or new. Names alike when cut are kept apart.
    int addCategory(const char* name);
    void sortCategories(int from);       // those from `from` on, MORE at the end
    int foldersInMore() const { return inMore_; }   // how many share MORE
    // A sample's lasting name, for a project file: its path on the card, or "@" + a built-in one's name.
    void keyOf(int i, char* out, int size) const;
    void keyWithin(int i, char* out, int size) const;   // no room: "*" (no file name has one) + the key's end
    int find(const char* key) const;     // -1: none. Capitals do not count
    int whole(const char* path) const;   // letter for letter
    static void nameOf(const char* file, char (&out)[kSampleNameLen]);   // without .wav; a long one with its middle cut
    // In list order: a category's samples need not sit together. Main loop only.
    int catSize(int c) const;
    int catPlace(int i) const;           // among its category's, from 0
    int catFirst(int c) const;           // or -1
    int catNext(int i, int dir) const;   // or -1 at its end
    int catStep(int c, int dir, bool all) const;   // the nearest category with samples, or c at the end. `all`: ALL counts
    int catsInUse(int c, int& place) const;        // with samples; `place`: c's among them, from 0
    // A folder's TAGS.TXT (tools/sample_pack.py): a line a file, tab-separated, # comments: name, role, root (MIDI or -), three columns read elsewhere, level (dB),
    // WHOLE for a whole chord. Tags samples first..end-1 (one folder's); returns how many. A last part line is left over. A sample no line names keeps
    // roleOfFolder's.
    int applyTags(int first, int end, const char* text, size_t n, size_t* used = nullptr);
    static uint8_t roleOfFolder(const char* folder);   // the name's last word ("ATTIC KICK", "Hats"), or 0
    // Semitones (-5..+6) from a pitched Harmony or Air sample's root to the project's key (0..11); else 0. Not in the .cpp: the audio interrupt asks it, and
    // packed_panel.ld packs all of that file.
    int keyShift(int i, int key) const {
        if (i < 0 || i >= count || !items[i].root) return 0;
        const RoleGroup g = roleDesc(items[i].role).group;
        if (g != RoleGroup::Harmony && g != RoleGroup::Air) return 0;
        const int s = ((key - items[i].root) % 12 + 12) % 12;
        return s > 6 ? s - 12 : s;
    }
    float seconds(int i) const { return items[i].rate ? (float)items[i].length / (float)items[i].rate : 0.0f; }

   private:
    uint32_t whole_[kMaxSampleCats] = {};   // the whole name's hash: `cats` holds eleven letters
    int inMore_ = 0;
    // Where each category starts and ends, found in one walk when the list has grown, as a walk reads every sample from SDRAM. A sample's category must never change
    // once it is in the list.
    struct Cat { int16_t first = -1, last = -1, n = 0; };
    const Cat& cat(int c) const;
    mutable Cat found_[kMaxSampleCats];
    mutable int foundOf_ = -1;           // `count` then
};

// Some of the samples (or presets) as a list with rows, made in one walk.
class SampleRows {
   public:
    template <class F>
    void make(int count, F has) {
        n_ = 0;
        for (int w = 0; w < kWords; ++w) {
            before_[w] = (int16_t)n_;
            bits_[w] = 0;
            for (int i = w * 32; i < count && i < (w + 1) * 32; ++i) if (has(i)) { bits_[w] |= 1u << (i & 31); ++n_; }
        }
    }
    int count() const { return n_; }
    int at(int row) const;               // -1: none
    int rowOf(int i) const;              // -1: not in the list

   private:
    static constexpr int kWords = kMaxSamples / 32;
    uint32_t bits_[kWords] = {};
    int16_t before_[kWords] = {};        // how many come before each word's
    int n_ = 0;
};

// Set once at start-up; unset: a knob's text is a number.
void setSampleLib(const SampleLib* lib);
const SampleLib* sampleLib();

// `storage` must hold kFactoryFrames int16 values.
constexpr uint32_t kFactoryRate = 44100;
constexpr size_t kFactoryFrames = 285500;
void buildFactorySamples(SampleLib& lib, int16_t* storage, size_t capacity);

}  // namespace app

#endif
