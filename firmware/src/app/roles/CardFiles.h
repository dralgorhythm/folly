#ifndef __APP_ROLES_CARDFILES_H
#define __APP_ROLES_CARDFILES_H

#include <stdint.h>

#include "app/FileRows.h"
#include "app/Fmt.h"

namespace app {

struct Project;
struct SampleLib;

struct FileLook {
    uint32_t bytes = 0;
    uint32_t frames = 0, rate = 0;   // of a WAV that plays, else 0
    uint8_t bits = 0, channels = 0;
};

// One of the songs on the card, both its saves and what was left of it, asked whether it names a sample.
struct SongUse {
    char name[16] = "";   // of the save that does
    uint8_t song = 0;   // the places of one song say the same
    bool uses = false, unread = false;
};

enum class SongFile : uint8_t { None, Same, Other };   // Same: as the last time it was asked

enum class FilesRead : uint8_t { More, Whole, Failed };

// The card as folders and files (FILES on SOUNDS). A path runs from the card's root, with no "/" before it. Main loop
// only.
class CardFiles {
   public:
    virtual ~CardFiles() {}
    virtual uint32_t cardNow() { return 0; }   // 0: no card. Another one after every start of the card
    virtual bool openFolder(const char* path) { return false; }   // nullptr: lets go of the one being read
    // Adds some of the open folder's rows, for a few ms. Whole and Failed let go of it.
    virtual FilesRead readFolder(FileRows& rows) { return FilesRead::Failed; }
    virtual bool lookAt(const char* path, FileLook& out) { return false; }
    virtual int sampleAt(const char* path, bool stay) { return -1; }   // SampleLib::fileAt
    // By either of the names a song's file may have for a sample, `orKey` its path after a '/'; the songs beside it
    // too. False: no song has the place `at`, nor any after it
    virtual bool songUse(int at, const char* key, const char* orKey, SongUse& out) { return false; }
    // Deletes a file. More: not yet, as the card is still being checked or the file is read; `now` waits for the check.
    // No path: only whether it could go now
    virtual FilesRead dropFile(const char* path, bool now) { return FilesRead::Failed; }
    // Copies a file to a place that has none and reads it back, a few ms a call; `done` is in percent. The same two
    // paths go on with it, others begin anew, and nullptr lets go of it: what was written goes. Failed, too, where the
    // file's folder has a TAGS.TXT that names it: CardStore::cardProblem says why
    virtual FilesRead copySome(const char* from, const char* to, int& done) { return FilesRead::Failed; }
    virtual SampleLib* list() { return nullptr; }   // the samples, to mark
    // Makes a folder, with a number behind its name if that is taken or FOLLY/SAMPLES has one of that name.
    virtual bool newFolder(Str<48>& path) { return false; }
    virtual void dropFolder(const char* path) {}   // an empty one
    virtual bool writeSong(const char* path, const Project& pj) { return false; }   // as a slot's; reads it back
    virtual SongFile openSong(const char* path) { return SongFile::None; }   // else kFileRow is this one from here on
    virtual void movedFile(const char* from, const char* to) {}   // SampleLib::moved
    virtual void hideFile(const char* path, bool on) {}   // SampleLib::hide
    virtual int64_t bytesLeft() { return -1; }   // on the card; -1: not known yet
};

}   // namespace app

#endif
