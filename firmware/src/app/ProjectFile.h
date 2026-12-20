#ifndef __APP_PROJECT_FILE_H
#define __APP_PROJECT_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/roles/CardStore.h"

// One project = one file on the SD card: a small header (for the PROJECT screen's slot list) and the Project as it is in memory. The
// layout is pinned by static_asserts (host and ARM GCC lay it out the same); a change bumps kProjectVersion. A file is checked (magic,
// version, size, CRC) and every value is clamped into range before it replaces the project, so a damaged card cannot crash the sequencer.
namespace app {

constexpr uint16_t kProjectVersion = 9;   // 2: the samples by path after the project; 3: the lanes' MIDI; 4: the effects; 5: a part's preset as a 16-bit number; 6: seven parts; 7: slices; 8: the LOOP page and loop points; 9: GLOBAL's CLOCK means something (1-8 still load)

struct ProjectHeader {
    char magic[4];          // "DBPJ"
    uint16_t version;
    uint16_t headerSize;
    uint32_t payloadSize;   // sizeof(Project)
    uint32_t crc;           // CRC-32 of the payload (version 2: and of the sample table after it)
    char name[16];
    uint16_t bpm;
    uint8_t usedPatterns;
    uint8_t songs;
};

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

uint32_t crc32(const void* data, size_t len, uint32_t crc = 0);
void makeHeader(const Project& pj, ProjectHeader& h);
// `lib`: the samples the project's numbers refer to (their paths go into the file); null writes no sample paths.
bool writeProject(const Project& pj, ByteSink& out, const SampleLib* lib = nullptr);
// Reads into `scratch` and only copies it to `out` when the file is good.
// `lib`: the samples on this card: a version 2 file's sample references are looked up by path and renumbered; `missing` counts the
// ones this card does not have (their lanes play sample 0).
bool readProject(ByteSource& in, Project& scratch, Project& out, const SampleLib* lib = nullptr, int* missing = nullptr);
bool readHeader(ByteSource& in, ProjectHeader& h);
void headerInfo(const ProjectHeader& h, SlotInfo& out);
// Clamp every field into its range (a file from a damaged card, or an older layout).
void sanitize(Project& pj);

// ==== NMPJ: the v10 project file (cutover X02 #136; design-audit 05 section 6)
// One project is one file: a fixed header (magic, format version, section count, size, CRC-32 of everything after it, and the slot list's
// summary), then sections, each `tag[4] u16 version u16 flags u32 length` and its payload. Every number is little-endian and written field
// by field, never as a memory image, so a struct's layout or a capacity can change without a new format.
// - A reader skips a section it does not know, or one whose version is newer than it knows (a section's version moves only when its payload
//   changes meaning; appending fields does not move it). New sections (CARD, DECK, SONG, WSTA) need no new format version.
// - Counts are stored: tables carry their count and their record size, records their length. A reader takes the fields it knows and gives
//   the rest the model's defaults (missing) or skips them (newer). Values past a capacity are dropped, then sanitize clamps everything.
// - Ids, never positions: a sound names its engine by UnitId and its values by ParamDef index; a lock is stored as a ParamId {unit, index}
//   (or a LockStep for a step extra), never StepLock::key, and a step by (lane, step), never a pool position.
// - The file is the Project as stored. Nothing held (a TEMP tweak, L17) is in the Project, so a save cannot catch one; the table and the
//   hand join as sections with the cards (E8).
// No importer for DBPJ files (sequencing-plan decision 5).
namespace v10 {

constexpr uint16_t kFormatVersion = 1;   // moves only when the header or the section frame changes; a newer file is refused
constexpr uint32_t kMaxFileBytes = 1u << 20;   // a reader refuses a header that claims more (a full project is ~135 KB; cards add a few KB)

// Section tags: four ASCII bytes, as they read in the file.
constexpr uint32_t tag(const char (&t)[5]) { return (uint32_t)(uint8_t)t[0] | (uint32_t)(uint8_t)t[1] << 8 | (uint32_t)(uint8_t)t[2] << 16 | (uint32_t)(uint8_t)t[3] << 24; }
constexpr uint32_t kTagMeta = tag("META"), kTagKit = tag("KIT "), kTagFx = tag("FX  "), kTagGround = tag("GRND"), kTagSlices = tag("SLIC"),
                   kTagLoops = tag("LOOP"), kTagSamples = tag("SMPL");

struct FileHeader {            // 36 bytes in the file
    char magic[4];             // "NMPJ"
    uint16_t version;          // kFormatVersion
    uint16_t sections;
    uint32_t size;             // the whole file, header included
    uint32_t crc;              // CRC-32 of the size - 36 bytes after the header
    char name[16];             // the slot list's summary (PROJECT), readable without the body
    uint16_t bpm;
    uint8_t grounds;           // Grounds that differ from a new one
    uint8_t songs;             // 0 until SONG lands
};
constexpr int kFileHeaderBytes = 36;

// `paramsOf`: the registries (engines and COLOUR). A sound's values are written up to its engine's count, so a later firmware that appends a
// parameter gives it its default; an engine this build lacks keeps every value. `lib`: the samples' lasting names go into SMPL (null: none).
bool writeProject(const Project& pj, ByteSink& out, ParamsOf paramsOf, const SampleLib* lib = nullptr);
// Reads into `scratch` and copies it to `out` only when the whole file is good (magic, version, frame, size, CRC). Missing sections and fields
// take makeProject's defaults; everything is then sanitized. `lib`: the samples on this card, looked up by SMPL's names and renumbered;
// `missing` counts the names this card lacks (their slices and loop points are dropped).
bool readProject(ByteSource& in, Project& scratch, Project& out, ParamsOf paramsOf, const SampleLib* lib = nullptr, int* missing = nullptr);
bool readHeader(ByteSource& in, FileHeader& h);   // the 36 header bytes, checked (magic, version, size)
void headerInfo(const FileHeader& h, SlotInfo& out);

}  // namespace v10

}  // namespace app

#endif
