#include "app/SongPack.h"

#include "app/Panel.h"
#include "app/ProjectFile.h"
#include "app/SongNames.h"

namespace app {

constexpr int kRoot = 7;   // "Sample/"

bool SongPack::exportStart(int kind, int song) {
    on_ = kind == EXPORT_PACK;
    if (!on_) return others_.exportStart(kind, song);
    stops_ = false;
    missing_ = copied_ = 0;
    at_ = -1;
    name_.clear();
    why_ = kNoToast;
    folder_.clear();
    const Project& pj = p_.project();
    for (int s = 0; s < pj.rowLen; ++s)
        if (const char* const kit = rowKitName(pj, pj.row[s].kit)) {
            why_ = Toast::SongUsesKit;
            folder_.add(kit);
            return false;
        }
    if (!p_.files().list()) return false;
    p_.songsName(name_);
    folder_.add("Sample/");
    addFileName(name_.c_str(), folder_);
    return true;
}

bool SongPack::begins() {
    if (!p_.files().newFolder(folder_)) return false;
    at_ = 0;
    p_.files().list()->leftOut = true;
    p_.nameSong(name_.c_str(), p_.transport().soundsLanded());
    marks(*p_.files().list());
    return true;
}

void SongPack::marks(SampleLib& lib) {
    SampleSet used;
    samplesNamed(p_.clean(), used, lib.count);
    all_ = 0;
    for (int i = 0; i < lib.count; ++i) {
        Path from;
        const bool own = used[(size_t)i] && theirs(i, from);
        // the list may not know yet that one has gone
        const bool gone = lib.items[i].gone || (own && lib.onCard && !lib.onCard(from.c_str()));
        lib.items[i].packed = own && !gone;
        all_ += lib.items[i].packed;
        missing_ += used[(size_t)i] && gone;
    }
}

bool SongPack::theirs(int i, Path& from) const {
    const SampleLib& lib = p_.samples();
    if (!lib.items[i].path) return false;
    if (lib.items[i].path[0] == '/') from.add(lib.items[i].path + 1);
    else {
        from.add("FOLLY/SAMPLES/").add(lib.items[i].path);
        if (lib.onCard && lib.onCard(from.c_str())) return false;
        from.clear();
        from.add("Sample/").add(lib.items[i].path);
    }
    return strncasecmp(from.c_str(), "FOLLY/", 6) != 0;
}

void SongPack::copyOf(int i, Path& to) const {
    to.add(folder_.c_str()).ch('/');
    p_.samples().packedName(i, to);
}

// What was copied goes again: the folder was new, so nothing else is in it.
void SongPack::undoes() {
    if (at_ < 0) return;
    CardFiles& files = p_.files();
    const SampleLib& lib = p_.samples();
    for (int i = 0; i <= at_ && i < lib.count; ++i) {
        if (!lib.items[i].packed) continue;
        Path file;
        copyOf(i, file);
        int done;
        if (i == at_) files.copySome(nullptr, file.c_str(), done);
        else files.dropFile(file.c_str(), true);
    }
    files.dropFolder(folder_.c_str());
}

bool SongPack::exportStep(ExportStatus& out) {
    if (!on_) return others_.exportStep(out);
    const auto ends = [&](ExportResult r) {
        if (r != EXPORT_DONE) undoes();
        out.result = r;
        out.missing = (uint16_t)missing_;
        return false;
    };
    if (stops_) return ends(EXPORT_STOPPED);
    if (at_ < 0) {
        // a change on its way to the card gets there first; a kit on its way would land in the song and not in the
        // folder
        if (p_.card().checking() || p_.card().keepGoes() || kitPending(p_.transport().kit) || begins()) return true;
        why_ = p_.cardFailure();
        return ends(EXPORT_FAILED);
    }
    CardFiles& files = p_.files();
    SampleLib& lib = *files.list();
    while (at_ < lib.count && !lib.items[at_].packed) ++at_;
    if (at_ < lib.count) {
        const FilesRead r = copies(out);
        if (r == FilesRead::Failed) return ends(EXPORT_FAILED);
        if (r == FilesRead::Whole) {
            ++at_;
            ++copied_;
        }
        return true;
    }
    Str<96> file;
    file.add(folder_.c_str()).ch('/').add(folder_.c_str() + kRoot).add(".DBP");
    lib.packs = folder_.c_str() + kRoot;
    const bool ok = files.writeSong(file.c_str(), p_.clean());
    lib.packs = nullptr;
    if (!ok) why_ = p_.cardFailure();
    return ends(ok ? EXPORT_DONE : EXPORT_FAILED);
}

FilesRead SongPack::copies(ExportStatus& out) {
    Path from, to;
    theirs(at_, from);
    copyOf(at_, to);
    int done = 0;
    // a longer path would be cut, and a song can't name it
    const bool fits = to.size() < kSamplePathMax - 2;
    const FilesRead r = fits ? p_.files().copySome(from.c_str(), to.c_str(), done) : FilesRead::Failed;
    if (r == FilesRead::Failed) why_ = fits ? p_.cardFailure() : Toast::PathTooLong;
    if (r == FilesRead::More) out.percent = (uint8_t)((copied_ * 100 + done) / (all_ + 1));
    return r;
}

void SongPack::exportCancel() {
    if (on_) stops_ = true;
    else others_.exportCancel();
}

}   // namespace app
