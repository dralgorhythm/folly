#ifndef __APP_PROJECT_FILE_H
#define __APP_PROJECT_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/roles/CardStore.h"
#include "core/Crc32.h"

// A file is checked and clamped before it replaces the project: a damaged card must not crash the sequencer.
namespace app {

struct Kit;   // app/Kit.h

class ByteSink {
   public:
    virtual ~ByteSink() {}
    virtual bool write(const void* data, size_t len) = 0;
};
class ByteSource {
   public:
    virtual ~ByteSource() {}
    virtual bool read(void* data, size_t len) = 0;
};

// Returns the byte count; 0: `room` is too small. `lib`: its samples' names go into the file; null writes none.
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, const SampleLib* lib = nullptr);
void projectFileInit();   // the board must call it at start-up, before the heap is sealed
// Writes `out` only when the file is good. `missing`: the samples `lib` lacks.
bool readProject(ByteSource& in, Project& scratch, Project& out, const SampleLib* lib = nullptr,
                 int* missing = nullptr);
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, const SampleLib* lib = nullptr);
bool readKit(ByteSource& in, Project& scratch, Kit& out, const SampleLib* lib = nullptr, int* missing = nullptr);
void sanitize(Project& pj);

// ==== NMPJ: the project file
// A fixed header, then sections: `tag[4] u16 version u16 flags u32 length` and the payload. Little-endian, written
// field by field, never as a memory image.
// - A section that is unknown or of a newer version is skipped. A version moves only when the payload changes meaning,
//   not when fields are appended.
// - Tables carry their count and record size, records their length. Missing fields take the model's defaults, newer
// ones are skipped, values past a capacity are dropped.
// - Ids, never positions: an engine is its UnitId; a lock a ParamId (or a LockStep), never StepLock::key; a step (lane,
// step).
// - The caller must give a copy without a card on the table or a held TEMP (app/Performers.h).
namespace v10 {

// moves only when the header or the section frame changes; a newer file is refused
constexpr uint16_t kFormatVersion = 1;
constexpr uint32_t kMaxFileBytes = 1u << 20;   // a full project is ~135 KB

constexpr uint32_t tag(const char (&t)[5]) {
    return (uint32_t)(uint8_t)t[0] | (uint32_t)(uint8_t)t[1] << 8 | (uint32_t)(uint8_t)t[2] << 16 |
        (uint32_t)(uint8_t)t[3] << 24;
}
constexpr uint32_t kTagMeta = tag("META"), kTagKit = tag("KIT "), kTagFx = tag("FX  "), kTagGround = tag("GRND"),
                   kTagSlices = tag("SLIC"),
                   // from PHRS on: written only when the project holds one
    kTagLoops = tag("LOOP"), kTagSamples = tag("SMPL"), kTagPhrases = tag("PHRS"),
                   kTagRow = tag("ROW "),   // app/Row.h
    kTagRowKits = tag("RKIT"),   // Project::rowKits
    kTagMoves = tag("AUTO"),   // app/SongMoves.h
    kTagDeck = tag("DECK");   // app/Mint.h

struct FileHeader {   // 36 bytes in the file
    char magic[4];   // "NMPJ"
    uint16_t version;
    uint16_t sections;
    uint32_t size;   // header included
    uint32_t crc;   // of everything after the header
    char name[16];   // name to group: the slot list reads these without the body
    uint16_t bpm;
    uint8_t grounds;   // Grounds something plays on
    uint8_t group;   // kKitGroups, 0 none; a project's is 0
};
constexpr int kFileHeaderBytes = 36;

// A sound's values are written up to its engine's count; an engine this build lacks keeps every value.
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, ParamsOf paramsOf,
                       const SampleLib* lib = nullptr);
// The same a part a call. Nothing may change the song meanwhile.
class ProjectPack {
   public:
    ProjectPack() {}
    ProjectPack(uint8_t* out, uint32_t room) : out_(out), room_(room) {}
    bool more(const Project& pj, ParamsOf paramsOf, const SampleLib* lib);   // false: done
    uint32_t bytes() const { return bytes_; }   // 0: it did not fit

   private:
    uint8_t* out_ = nullptr;
    uint32_t room_ = 0, n_ = 0, crc_ = 0, bytes_ = 0;
    int part_ = 0, sections_ = 0, grounds_ = 0;
};
// Writes `out` only when the whole file is good. Missing sections take makeProject's defaults. `lib`: this card's
// samples, found by SMPL's names and renumbered; `missing` counts those it lacks (their slices and loop points are
// dropped).
bool readProject(ByteSource& in, Project& scratch, Project& out, ParamsOf paramsOf, const SampleLib* lib = nullptr,
                 int* missing = nullptr);
// META (the name only), KIT, FX and SMPL, no Ground. Any project file reads as a kit.
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib = nullptr);
bool readKit(ByteSource& in, Project& scratch, Kit& out, ParamsOf paramsOf, const SampleLib* lib = nullptr,
             int* missing = nullptr);
bool readHeader(ByteSource& in, FileHeader& h);   // checks magic, version, size
void headerInfo(const FileHeader& h, SlotInfo& out);

}   // namespace v10
bool packMore(v10::ProjectPack& pack, const Project& pj, const SampleLib* lib);
using ProjectHeader = v10::FileHeader;   // what the slot list reads

}   // namespace app

#endif
