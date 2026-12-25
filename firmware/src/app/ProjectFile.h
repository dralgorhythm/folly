#ifndef __APP_PROJECT_FILE_H
#define __APP_PROJECT_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/roles/CardStore.h"
#include "core/Crc32.h"

// One project = one file on the SD card (NMPJ, below). A file is checked (magic, version, size, CRC) and every value is clamped into range
// before it replaces the project, so a damaged card cannot crash the sequencer.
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

// The project file (NMPJ, below) with the registries (engines::paramsOf). DBPJ, the file before the type flip, has no importer.
// The file's bytes into `out`, and their count; 0 if `room` does not hold them (nothing is written past it). `lib`: the samples the project's
// numbers refer to (their names go into the file); null writes none.
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, const SampleLib* lib = nullptr);
void projectFileInit();   // takes the memory a save compares against: at start-up on the board, whose heap is sealed after it (else at the first save)
// Reads into `scratch` and only copies it to `out` when the file is good. `missing`: the samples the file names that `lib` lacks.
bool readProject(ByteSource& in, Project& scratch, Project& out, const SampleLib* lib = nullptr, int* missing = nullptr);
// A kit file (v10::encodeKit below) with the registries; readKit reads through `scratch`.
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, const SampleLib* lib = nullptr);
bool readKit(ByteSource& in, Project& scratch, Kit& out, const SampleLib* lib = nullptr, int* missing = nullptr);
// Clamp every field into its range, with the registries.
void sanitize(Project& pj);
// How many CATHODE sounds the last readProject/readKit/sanitize turned into PRISM's nearest (app/OldSynth.h; a file from before N-C5 #368): the UI says so.
int oldSoundsConverted();
int oldLocksLost();   // and how many of the locks their steps then need found no room (a step holds cap::kLocksPerStep, a Ground cap::kGroundLocks)

// ==== NMPJ: the v10 project file (cutover X02 #136; design-audit 05 section 6)
// One project is one file: a fixed header (magic, format version, section count, size, CRC-32 of everything after it, and the slot list's
// summary), then sections, each `tag[4] u16 version u16 flags u32 length` and its payload. Every number is little-endian and written field
// by field, never as a memory image, so a struct's layout or a capacity can change without a new format.
// - A reader skips a section it does not know, or one whose version is newer than it knows (a section's version moves only when its payload
//   changes meaning; appending fields does not move it). New sections (CARD, DECK, WSTA) need no new format version; ROW, the song row, and AUTO, its knob moves, came that way.
// - Counts are stored: tables carry their count and their record size, records their length. A reader takes the fields it knows and gives
//   the rest the model's defaults (missing) or skips them (newer). Values past a capacity are dropped, then sanitize clamps everything.
// - Ids, never positions: a sound names its engine by UnitId and its values by ParamDef index; a lock is stored as a ParamId {unit, index}
//   (or a LockStep for a step extra), never StepLock::key, and a step by (lane, step), never a pool position.
// - The file is the Project it is given. A card on the table and a held TEMP (L17) are in the Project that plays, so a save gives it a copy
//   without them (app/Performers.h).
// No importer for DBPJ files (sequencing-plan decision 5).
namespace v10 {

constexpr uint16_t kFormatVersion = 1;   // moves only when the header or the section frame changes; a newer file is refused
constexpr uint32_t kMaxFileBytes = 1u << 20;   // a reader refuses a header that claims more (a full project is ~135 KB; cards add a few KB)

// Section tags: four ASCII bytes, as they read in the file.
constexpr uint32_t tag(const char (&t)[5]) { return (uint32_t)(uint8_t)t[0] | (uint32_t)(uint8_t)t[1] << 8 | (uint32_t)(uint8_t)t[2] << 16 | (uint32_t)(uint8_t)t[3] << 24; }
constexpr uint32_t kTagMeta = tag("META"), kTagKit = tag("KIT "), kTagFx = tag("FX  "), kTagGround = tag("GRND"), kTagSlices = tag("SLIC"),
                   kTagLoops = tag("LOOP"), kTagSamples = tag("SMPL"), kTagPhrases = tag("PHRS"),   // PHRS: written only when the project holds a phrase
                   kTagRow = tag("ROW "),        // the song row (app/Row.h): written only when it has a slot
                   kTagRowKits = tag("RKIT"),    // the kits its slots name (Project::rowKits): written only when a slot names one
                   kTagMoves = tag("AUTO"),      // its knob moves (app/SongMoves.h): written only when it has one
                   kTagDeck = tag("DECK");       // the project's own cards (app/Mint.h): written only when it has one

struct FileHeader {            // 36 bytes in the file
    char magic[4];             // "NMPJ"
    uint16_t version;          // kFormatVersion
    uint16_t sections;
    uint32_t size;             // the whole file, header included
    uint32_t crc;              // CRC-32 of the size - 36 bytes after the header
    char name[16];             // the slot list's summary (PROJECT), readable without the body
    uint16_t bpm;
    uint8_t grounds;           // Grounds something plays on
    uint8_t group;             // a kit's group (kKitGroups, app/Kit.h), 0 none; a project's is 0
};
constexpr int kFileHeaderBytes = 36;

// `paramsOf`: the registries (engines and COLOUR). A sound's values are written up to its engine's count, so a later firmware that appends a
// parameter gives it its default; an engine this build lacks keeps every value. `lib`: the samples' lasting names go into SMPL (null: none).
uint32_t encodeProject(const Project& pj, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib = nullptr);
// The same a part a call (a Ground, at most), for a song that is kept while it plays (#1661): the main loop goes round in between. Nothing may change the song meanwhile.
class ProjectPack {
   public:
    ProjectPack() {}
    ProjectPack(uint8_t* out, uint32_t room) : out_(out), room_(room) {}
    bool more(const Project& pj, ParamsOf paramsOf, const SampleLib* lib);   // false: that was all of it
    uint32_t bytes() const { return bytes_; }   // the file's size, once it is; 0: it did not fit

   private:
    uint8_t* out_ = nullptr;
    uint32_t room_ = 0, n_ = 0, crc_ = 0, bytes_ = 0;
    int part_ = 0, sections_ = 0, grounds_ = 0;
};
// Reads into `scratch` and copies it to `out` only when the whole file is good (magic, version, frame, size, CRC). Missing sections and fields
// take makeProject's defaults; everything is then sanitized. `lib`: the samples on this card, looked up by SMPL's names and renumbered;
// `missing` counts the names this card lacks (their slices and loop points are dropped).
bool readProject(ByteSource& in, Project& scratch, Project& out, ParamsOf paramsOf, const SampleLib* lib = nullptr, int* missing = nullptr);
// A kit file (app/Kit.h, C07 #335): the same frame with META (the kit's name, nothing else), KIT, FX and SMPL (its sampler sounds'
// samples), its group in the header, and no Ground. Any project file reads as a kit: its sounds and effects. readKit reads through `scratch` as readProject does.
uint32_t encodeKit(const Kit& k, uint8_t* out, uint32_t room, ParamsOf paramsOf, const SampleLib* lib = nullptr);
bool readKit(ByteSource& in, Project& scratch, Kit& out, ParamsOf paramsOf, const SampleLib* lib = nullptr, int* missing = nullptr);
bool readHeader(ByteSource& in, FileHeader& h);   // the 36 header bytes, checked (magic, version, size)
void headerInfo(const FileHeader& h, SlotInfo& out);

}  // namespace v10
bool packMore(v10::ProjectPack& pack, const Project& pj, const SampleLib* lib);   // ProjectPack::more with the registries
using ProjectHeader = v10::FileHeader;   // what the slot list reads (readHeader, headerInfo)

}  // namespace app

#endif
