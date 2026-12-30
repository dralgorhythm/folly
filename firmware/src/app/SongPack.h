#ifndef __APP_SONGPACK_H
#define __APP_SONGPACK_H

#include "app/Fmt.h"
#include "app/SampleLib.h"
#include "app/roles/CardFiles.h"
#include "app/roles/Exporter.h"

// EXPORT's TO SHARE: a folder in Sample with the song and the player's own samples it plays, which the song there
// already names. Copied to another card, FILES opens it. FOLLY's own samples are on every card and are only named. The
// song is written last: a folder without one was cut short. Every other kind goes to the exporter it was given. Main
// loop only.
namespace app {

class Panel;

class SongPack : public Exporter {
   public:
    SongPack(Panel& p, Exporter& others) : p_(p), others_(others) {}
    bool exportStart(int kind, int song) override;
    bool exportStep(ExportStatus& out) override;
    void exportCancel() override;
    Toast exportWhy() override { return on_ ? why_ : others_.exportWhy(); }
    const char* exportWhere() override { return on_ ? folder_.c_str() : others_.exportWhere(); }
    const char* exportPlace() override { return others_.exportPlace(); }

   private:
    using Path = Str<kSamplePathMax + 16>;
    bool begins();   // its folder
    void marks(SampleLib& lib);   // SampleItem::packed
    bool theirs(int i, Path& from) const;   // the player's own file, and where it is
    void copyOf(int i, Path& to) const;
    FilesRead copies(ExportStatus& out);   // the one at at_, a piece
    void undoes();
    Panel& p_;
    Exporter& others_;
    Str<48> folder_;
    Str<24> name_;
    int at_ = 0, all_ = 0, copied_ = 0, missing_ = 0;
    Toast why_ = kNoToast;
    bool on_ = false, stops_ = false;
};

}   // namespace app

#endif
