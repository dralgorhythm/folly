#ifndef __APP_MIDIEXPORT_H
#define __APP_MIDIEXPORT_H

#include "app/Model.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"

// Ground `song` as a Standard MIDI File, type 1: a tempo track, then one for each lane that plays. The real sequencer
// runs on its own, faster than time, so the file holds what plays; PROB falls the same each time. The notes are what
// MIDI out sends (MidiMap.h noteOut). What plays is not touched.
namespace app {

constexpr int kMidiPpq = 480;   // fine enough for a short arpeggio
constexpr int kMidiMostNotes = 24000;

// `work`: a copy the export may change. False: no such Ground, or `out` refused.
bool writeSongMidi(Project& work, int song, const SampleLib* lib, ByteSink& out);
bool midiTooManyNotes();   // why the last writeSongMidi failed: over kMidiMostNotes
void midiExportInit();   // call at start-up: takes its memory, which can't be had later

}   // namespace app

#endif
