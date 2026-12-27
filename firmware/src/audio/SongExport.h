#ifndef __AUDIO_SONGEXPORT_H
#define __AUDIO_SONGEXPORT_H

#include <stddef.h>
#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/roles/Exporter.h"
#include "app/Transport.h"
#include "audio/Instrument.h"

// A song to files. No HAL, no card: they go through ExportFiles. Runs in slices from the main loop, so the screen stays alive and STOP works. The caller must have
// taken the instrument off the audio interrupt; the governor is off and a block takes as long as it takes.
// A stem is the whole song again with one lane let through, from the same seed, so a step's PROB falls alike everywhere. It keeps its effects and DUCK; the master
// compressor is left out.
namespace audio {

class ExportFiles {
   public:
    virtual ~ExportFiles() {}
    virtual bool open(const char* folder, const char* name) = 0;   // never an existing one
    virtual bool write(const void* data, size_t n) = 0;
    virtual bool rewrite(uint32_t at, const void* data, size_t n) = 0;   // the WAV header, once the length is known
    virtual bool close(bool keep) = 0;                             // false: delete the file. True: check what reached it
};

class SongExport {
   public:
    // `scratch`: a project this may overwrite (the MIDI file needs a copy)
    SongExport(app::Project& pj, app::Transport& tp, Instrument& inst, const app::SampleLib& lib, app::Project& scratch, ExportFiles& files)
        : pj_(pj), tp_(tp), inst_(inst), lib_(lib), scratch_(scratch), files_(files) {}

    bool start(int kind, int song);
    int kind() const { return kind_; }
    app::Toast why() const { return why_; }      // why it did not start; None: the card's doing
    void setMissing(int samples) { missing_ = samples; }   // samples that could not be loaded: it renders without them and reports it
    bool step(app::ExportStatus& s, int blocks = 120);   // False: it is over, s.result says how
    void cancel() { cancel_ = true; }
    static bool lanePlays(const app::Project& pj, int song, int lane);

   private:
    bool nextFile();
    void beginPass();
    void startSong();
    void endPass();
    bool finishFile();
    void finish(uint8_t result);

    app::Project& pj_;
    app::Transport& tp_;
    Instrument& inst_;
    const app::SampleLib& lib_;
    app::Project& scratch_;
    ExportFiles& files_;

    int kind_ = 0, song_ = 0, lane_ = -1, stem_ = 0, stems_ = 0;
    uint8_t lanes_[app::kLanes] = {};
    uint8_t savedPat_ = 0, savedSong_ = 0, savedRow_ = 0, savedRep_ = 0;
    int8_t savedNext_ = -1, savedStart_ = -1;
    bool savedFeeds_ = false;
    bool savedDegrade_ = true, drain_ = false;
    uint32_t drained_ = 0;
    int missing_ = 0;
    app::Toast why_ = app::kNoToast;
    bool cancel_ = false, open_ = false, tail_ = false;
    uint8_t result_ = app::EXPORT_RUNNING;
    double songFrames_ = 0;
    uint32_t frames_ = 0, quiet_ = 0, tailFrames_ = 0;
    int have_ = 0;
    static constexpr int kBufferFrames = 1024;
    int16_t buffer_[2 * kBufferFrames];
};

}  // namespace audio

#endif
