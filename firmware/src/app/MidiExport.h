#ifndef __APP_MIDIEXPORT_H
#define __APP_MIDIEXPORT_H

#include "app/Model.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"

// Exports Ground `song`, or the whole song (kRowSong), as a Standard MIDI File, type 1: a tempo track, then one for
// each lane that plays. A second sequencer runs offline, so the file holds what plays, as MIDI out sends it (MidiMap.h
// noteOut), and playback goes on; PROB falls the same each time.
namespace app {

constexpr int kMidiPpq = 480;   // fine enough for a short arpeggio
constexpr int kMidiMostNotes = 24000;

// `work`: a copy the export may change. False: nothing to export, too many notes, or `out` refused.
bool writeSongMidi(Project& work, int song, const SampleLib* lib, ByteSink& out);
bool midiTooManyNotes();   // the last writeSongMidi failed on kMidiMostNotes
void midiExportInit();   // call at start-up: it can't get its memory later
// The export's list of notes, lent to another job of the main loop (app/Slicer.cpp) until that returns.
constexpr size_t kMidiExportRoom = 2 * 8 * kMidiMostNotes;
void* midiExportRoom();

}   // namespace app

#endif
