#ifndef __APP_ROLES_CARDFILES_H
#define __APP_ROLES_CARDFILES_H

#include <stdint.h>

#include "app/FileRows.h"

namespace app {

struct FileLook {
    uint32_t bytes = 0;
    uint32_t frames = 0, rate = 0;   // of a WAV that plays, else 0
    uint8_t bits = 0, channels = 0;
};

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
    virtual int64_t bytesLeft() { return -1; }   // on the card; -1: not known yet
};

}   // namespace app

#endif
