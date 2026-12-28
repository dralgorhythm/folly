// ExportSession on the host, against a fake Exporter: the knobs, WAV / stems / MIDI steps, progress, cancel, a refused
// start, a failed render, and the message at the end (file kind, where, samples missing). Run: ctest --test-dir
// tests/build
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/ExportSession.h"
#include "app/Toasts.h"

using namespace app;
using Pump = ExportSession::Pump;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}
static bool same(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

struct FakeExport : Exporter {
    bool accept = true;
    int startKind = -1, startSong = -1, steps = 0, cancels = 0;
    int slices = 3;   // pumps before it ends
    uint8_t result = EXPORT_DONE;
    uint16_t missing = 0;
    Toast why = Toast::None;
    bool cancelled = false;
    bool exportStart(int kind, int song) override {
        startKind = kind;
        startSong = song;
        steps = 0;
        cancelled = false;
        return accept;
    }
    bool exportStep(ExportStatus& out) override {
        ++steps;
        if (cancelled) {
            out.result = EXPORT_STOPPED;
            return false;
        }
        if (steps > slices) {
            out.result = result;
            out.missing = missing;
            out.percent = 100;
            return false;
        }
        out.percent = (uint8_t)(steps * 100 / (slices + 1));
        return true;
    }
    void exportCancel() override {
        ++cancels;
        cancelled = true;
    }
    Toast exportWhy() override { return why; }
    const char* exportWhere() override { return "EXPORT/DEMO"; }
};

static void knobTests() {
    FakeExport sv;
    ExportSession e(sv);
    ok(e.song() == 0 && e.kind() == EXPORT_WAV && !e.running(), "starts on song 1, SONG WAV, idle");
    ok(e.pump() == Pump::Idle && sv.steps == 0, "idle pumps do not reach Services");
    e.setSong(3);
    e.setKind(EXPORT_STEMS);
    ok(e.song() == 3 && e.kind() == EXPORT_STEMS, "knobs hold");
}

static void flowTests(int kind, const char* what) {
    FakeExport sv;
    ExportSession e(sv);
    e.setSong(2);
    e.setKind(kind);
    ok(e.start(), std::string(what) + ": starts");
    ok(sv.startKind == kind && sv.startSong == 2, std::string(what) + ": Services is asked for that song and kind");
    ok(e.running() && e.status().kind == kind && e.status().percent == 0,
       std::string(what) + ": running, status is fresh");
    ok(*e.noteText() == 0, std::string(what) + ": no note while running");
    ok(e.pump() == Pump::Progress && e.status().percent == 25,
       std::string(what) + ": first slice moves the percentage");
    ok(e.pump() == Pump::Progress && e.pump() == Pump::Progress, std::string(what) + ": and the rest");
    ok(e.running(), std::string(what) + ": still running");
    ok(e.pump() == Pump::Finished && !e.running(), std::string(what) + ": finishes");
    ok(e.status().result == EXPORT_DONE, std::string(what) + ": status says done");
    const char* want = kind == EXPORT_MIDI ? "MIDI SAVED TO EXPORT/DEMO"
        : kind == EXPORT_STEMS             ? "STEMS SAVED TO EXPORT/DEMO"
                                           : "SONG SAVED TO EXPORT/DEMO";
    ok(same(e.noteText(), want), std::string(what) + ": the note: " + e.noteText());
    ok(e.pump() == Pump::Idle, std::string(what) + ": then idle");
    ok(same(e.noteText(), want), std::string(what) + ": the note stays until the next");
}

static void runningNoProgressTests() {
    FakeExport sv;
    sv.slices = 300;   // many steps for one percent: some pumps move nothing
    ExportSession e(sv);
    e.start();
    ok(e.pump() == Pump::Running && e.running(), "a slice that moves no percent is Running: no redraw");
    int progress = 0;
    for (int i = 0; i < 10; ++i)
        if (e.pump() == Pump::Progress) ++progress;
    ok(progress == 0 || e.status().percent > 0, "the percentage shows once it moves");
}

static void missingTests() {
    FakeExport sv;
    sv.slices = 0;
    sv.missing = 1;
    ExportSession e(sv);
    e.start();
    ok(e.pump() == Pump::Finished, "ends at once");
    ok(e.note().id == Toast::ExportMissing && e.note().a == 1, "one sample missing: that, before where it went");
    sv.missing = 4;
    e.start();
    e.pump();
    ok(same(e.noteText(), "SAVED, 4 WAVS MISSING"), "samples missing");
}

static void cancelTests() {
    FakeExport sv;
    ExportSession e(sv);
    e.start();
    e.pump();
    e.cancel();
    ok(sv.cancels == 1, "STOP reaches Services");
    ok(e.running(), "...but the render ends on the next pump");
    ok(e.pump() == Pump::Finished && !e.running(), "stopped");
    ok(same(e.noteText(), "EXPORT STOPPED"), "the note");
}

static void failTests() {
    FakeExport sv;
    sv.slices = 1;
    sv.result = EXPORT_FAILED;
    sv.why = Toast::CardFull;
    ExportSession e(sv);
    e.start();
    e.pump();
    ok(e.pump() == Pump::Finished, "ends");
    ok(e.note().id == Toast::CardFull, "failed: the card's reason");
    sv.why = Toast::None;
    e.start();
    e.pump();
    e.pump();
    ok(same(e.noteText(), "EXPORT FAILED"), "failed, no reason");
}

static void refusedTests() {
    FakeExport sv;
    sv.accept = false;
    sv.why = Toast::NoCard;
    ExportSession e(sv);
    ok(!e.start() && !e.running(), "refused: not running");
    ok(same(e.noteText(), "NO CARD IN THE SLOT"), "refused: why");
    sv.why = Toast::None;
    e.start();
    ok(same(e.noteText(), "NOT EXPORTED"), "refused, no reason");
    ok(e.pump() == Pump::Idle, "nothing to pump");
    sv.accept = true;
    ok(e.start() && *e.noteText() == 0, "a later start clears the note");
}

int main() {
    knobTests();
    flowTests(EXPORT_WAV, "wav");
    flowTests(EXPORT_STEMS, "stems");
    flowTests(EXPORT_MIDI, "midi");
    runningNoProgressTests();
    missingTests();
    cancelTests();
    failTests();
    refusedTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
