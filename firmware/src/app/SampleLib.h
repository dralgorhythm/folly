#ifndef __APP_SAMPLE_LIB_H
#define __APP_SAMPLE_LIB_H

#include <stddef.h>
#include <stdint.h>

#include <bitset>

#include "app/Roles.h"

// The samples the sampler parts can play: the SD card's (the board indexes every WAV in /Sample/<category>/ at boot and loads a sample's
// audio into an SDRAM cache when a project or the panel needs it), or the twelve drum sounds the mockup synthesises
// (buildFactorySamples), so the instrument always has drums. Mono, 16 bit. A sample whose audio is not loaded has data == nullptr and
// plays nothing.
namespace app {

constexpr int kMaxSamples = 4096;     // the stock card has 2500, our packs 384, the built-in ones 12: about 1200 are the player's (one costs 48 B of SDRAM here)
constexpr int kMaxSampleCats = 128;   // ours (25 folders in K17's pack), the built-in six, ALL and REC make 33; the rest is the player's own. Past the end the folders share one, MORE; the last place is REC's
constexpr int kSampleNameLen = 24;

using SampleSet = std::bitset<kMaxSamples>;   // some of them, by number: 512 B

struct SampleItem {
    char name[kSampleNameLen];
    uint8_t cat;                 // index into SampleLib::cats (never 0: 0 is ALL)
    int8_t level;                // its loudness match, 0.5 dB, from TAGS.TXT: every hit takes it, so files of a folder play equally loud (0: as recorded)
    uint16_t standIn;            // while the card is still being read for this one: the sample a hit plays instead (its number + 1; 0: none)
    uint32_t length;             // frames
    uint32_t rate;               // Hz
    const int16_t* data;         // nullptr: not loaded (yet)
    const char* path;            // the file on the card (nullptr: built in)
    uint8_t bad;                 // the file could not be read: not tried again until the card is started again
    uint8_t role;                // app::Role, from the folder's TAGS.TXT or else the folder's name (0: none)
    uint8_t root;                // the MIDI note a pitched sample sounds at, from TAGS.TXT (0: none)
    uint8_t chord : 1;           // it was recorded as a whole chord, from TAGS.TXT (app/ChordSound.h)
    uint8_t partial : 1;         // (one byte with `chord`: the list holds thousands of these) data holds only the start of the sample (a preview of a long one: board/Card loadForAudition)
};

struct SampleLib {
    int count = 0;
    int sortedEnd = 0;                   // where the card's sorted run ends: what comes later (takes) is in no order. 0: all of it is sorted
    SampleItem items[kMaxSamples];
    int catCount = 0;            // cats[0] is "ALL"
    char cats[kMaxSampleCats][12];

    // A folder's category, by its whole name (capitals not counted): its index, existing or new. Two names that read alike when cut get two that do not.
    int addCategory(const char* name);
    void sortCategories(int from);       // those from `from` on by name, MORE at the end: as they come off a card they are in no order
    int foldersInMore() const { return inMore_; }   // how many had no place of their own
    // A sample's lasting name, for a project file: its path on the card ("Kick/Altair_1.wav"), or "@" + the name of a built-in one.
    void keyOf(int i, char* out, int size) const;
    void keyWithin(int i, char* out, int size) const;   // ... in a place that may be short: a key with no room for it is "*" (no file name has one) + its end
    int find(const char* key) const;     // the sample with that key now, or -1. Capitals do not count, as on the card: Rec/ is found for REC/
    int whole(const char* path) const;   // ... of the card's own, letter for letter: quick when it is not there
    static void nameOf(const char* file, char (&out)[kSampleNameLen]);   // a file's name without .wav; a long one with its middle cut, so takes 1 and 2 read apart
    // The categories (the card's folders), in list order: a category's samples need not sit together (built-in ones, takes). Main loop only.
    int catSize(int c) const;            // how many samples category c has (0, ALL: every one)
    int catPlace(int i) const;           // sample i's place among its category's, from 0
    int catFirst(int c) const;           // the category's first sample, or -1
    int catNext(int i, int dir) const;   // the next sample of i's category that way, or -1 at its end
    int catStep(int c, int dir, bool all) const;   // the nearest category that way that has samples, or c at the end. `all`: ALL is one of them
    int catsInUse(int c, int& place) const;        // how many categories have samples, and c's place among them, from 0
    // Tags (design 16.5, C11). A folder's TAGS.TXT (tools/sample_prep.py, tools/sample_pack.py) has a line a
    // file: name, role, root (MIDI or -), three columns read elsewhere, level (dB), and WHOLE when it is a whole chord, tab-separated, # comments.
    // Tags samples first..end-1 (one folder's) by file name, capitals not counted; returns how many. `text` need not end on a whole line: the rest is left over.
    // A sample no line names keeps the role its folder's name gives (roleOfFolder).
    int applyTags(int first, int end, const char* text, size_t n, size_t* used = nullptr);
    static uint8_t roleOfFolder(const char* folder);   // the folder name's last word as a role ("ATTIC KICK", "Hats": KICK, HAT), or 0
    // Semitones that put sample i's root on the project's key (0..11): a pitched Harmony or Air sample is tuned so its degree 0
    // is the key (16.6), the nearer way (-5..+6). 0 for anything else: drums and untagged samples play as they are.
    // Here and not in the .cpp: a note asks it in the audio interrupt, and packed_panel.ld packs all of that file.
    int keyShift(int i, int key) const {
        if (i < 0 || i >= count || !items[i].root) return 0;
        const RoleGroup g = roleDesc(items[i].role).group;
        if (g != RoleGroup::Harmony && g != RoleGroup::Air) return 0;
        const int s = ((key - items[i].root) % 12 + 12) % 12;
        return s > 6 ? s - 12 : s;
    }
    float seconds(int i) const { return items[i].rate ? (float)items[i].length / (float)items[i].rate : 0.0f; }

   private:
    uint32_t whole_[kMaxSampleCats] = {};   // the whole name's hash: `cats` holds eleven letters of it
    int inMore_ = 0;
    // Where each category's samples start and end, and how many they are. Found in one walk when the list has grown (the start, a take kept): a walk
    // reads every sample from SDRAM, and a picture asks many times (#1873). A sample's category never changes once it is in the list.
    struct Cat { int16_t first = -1, last = -1, n = 0; };
    const Cat& cat(int c) const;
    mutable Cat found_[kMaxSampleCats];
    mutable int foundOf_ = -1;           // `count` then
};

// Some of the samples (or of the presets, by their place) as a list with rows: those of a category, of a role. Made in one walk, then a row is found without reading one.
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
    int at(int row) const;               // the sample on a row (-1: none)
    int rowOf(int i) const;              // sample i's row (-1: not in the list)

   private:
    static constexpr int kWords = kMaxSamples / 32;
    uint32_t bits_[kWords] = {};
    int16_t before_[kWords] = {};        // how many come before each word's
    int n_ = 0;
};

// The library as the instrument has it, for what is given only a number or a lasting name: a SAMPLE knob's text (core::Display::Sample), and a
// preset that plays a sample (presetLoad finds it by its lasting name). Set once at start-up; unset: numbers.
void setSampleLib(const SampleLib* lib);
const SampleLib* sampleLib();

// The mockup's twelve synthesised drum samples (same seed, same formulas). `storage` must hold kFactoryFrames int16 values.
constexpr uint32_t kFactoryRate = 44100;
constexpr size_t kFactoryFrames = 285500;
void buildFactorySamples(SampleLib& lib, int16_t* storage, size_t capacity);

}  // namespace app

#endif
