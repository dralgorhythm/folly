// RecordSession on the host, against a fake Services: arm / take / keep / discard, the REC-again-drops-it question, the full sample list,
// walking off the screen, the 40 ms poll (meter and state-change messages), and the card-save note.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/RecordSession.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}
static bool same(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

struct FakeRec : Services {
    uint32_t nowMs() override { return 0; }
    uint32_t random() override { return 0; }
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int, const Project&) override { return false; }
    bool undoSave(int) override { return false; }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    bool deleteSlot(int) override { return false; }
    RecStatus st;
    bool room = true;
    int keepResult = 7, saveError = 0, starts = 0, stops = 0, keeps = 0, discards = 0, listens = 0;
    bool listening = false;
    const char* problem = nullptr;
    void recListen(const RecSettings&, bool on) override { ++listens; listening = on; }
    bool recStart(const RecSettings&) override { ++starts; if (room) st.state = REC_TAKING; return room; }
    const char* recNoRoom() override { return "NO ROOM"; }
    void recStop() override { ++stops; st.state = st.state == REC_ARMED ? REC_IDLE : REC_DONE; }
    void recStatus(RecStatus& out) override { out = st; }
    int recKeep() override { ++keeps; st.state = REC_IDLE; return keepResult; }
    int recSaveError() override { return saveError; }
    const char* cardProblem() override { return problem; }
    void recDiscard() override { ++discards; st.state = REC_IDLE; }
};

static void keyTests() {
    FakeRec sv;
    RecordSession r(sv);
    const char* m = r.key(0);   // manual: starts a take
    ok(sv.starts == 1 && same(m, "RECORDING"), "manual REC starts a take and says so");
    ok(sv.listens == 0, "key() does not touch the input");
    m = r.key(0);                // taking: REC stops it, silently
    ok(sv.stops == 1 && m == nullptr, "REC on a take stops it, no toast");
    ok(sv.st.state == REC_DONE, "the stop left a finished take");

    // a finished take: the first REC only asks, the second drops it and starts over
    m = r.key(0);
    ok(same(m, "REC AGAIN DROPS THE TAKE \xC2\xB7 OK KEEPS IT") && sv.discards == 0 && sv.starts == 1, "first REC on a finished take asks");
    m = r.key(0);
    ok(sv.discards == 1 && sv.starts == 2 && same(m, "RECORDING"), "second REC drops it and starts over");

    // AUTO arms, and REC gives up the wait
    r.settings().autoCapture = 1;
    sv.st.state = REC_ARMED;   // (the fake's recStart goes straight to TAKING: the arm is set here)
    m = r.key(0);
    ok(same(m, "NOT WAITING ANY MORE") && sv.st.state == REC_IDLE, "REC while armed gives up the wait");
}

static void armedStartTests() {
    FakeRec sv;
    RecordSession r(sv);
    r.settings().autoCapture = 1;
    sv.room = true;
    const char* m = r.key(0);
    ok(same(m, "WAITING FOR SOUND"), "AUTO says it is waiting");
    // the arm is told apart from a take by what poll sees next: the fake went straight to TAKING, so poll says SOUND: RECORDING
    const char* msg = nullptr;
    ok(r.poll(1000, msg), "poll runs");
    ok(same(msg, "SOUND: RECORDING"), "armed then taking says the sound came");
}

static void refusalTests() {
    FakeRec sv;
    RecordSession r(sv);
    sv.room = false;
    ok(same(r.key(0), "NO ROOM") && sv.starts == 1, "no memory: the Services' own words");
    sv.starts = 0;
    const char* m = r.key(kMaxSamples);
    ok(sv.starts == 0 && m && strstr(m, "THE SAMPLE LIST IS FULL: ") == m, "a full list refuses before it starts");
    ok(strstr(m, "NO ROOM FOR A TAKE") != nullptr, "...and says why");
    m = r.key(kMaxSamples - 1);
    ok(sv.starts == 1, "one short of full still tries");
}

static void keepTests() {
    FakeRec sv;
    RecordSession r(sv);
    int n = -9;
    ok(!r.keep(n) && sv.keeps == 0, "no finished take: nothing to keep");
    sv.st.state = REC_DONE;
    ok(r.keep(n) && n == 7 && sv.keeps == 1, "a finished take is kept, as the sample Services made of it");
    sv.st.state = REC_DONE;
    sv.keepResult = -1;
    ok(r.keep(n) && n == -1, "a take that could not be kept says -1");

    Text t;
    sv.saveError = 0;
    r.saveNote(t);
    ok(t.empty(), "saved: nothing added");
    sv.saveError = -1;
    sv.problem = "CARD FULL";
    r.saveNote(t);
    ok(same(t.c_str(), " \xC2\xB7 CARD FULL: NOT SAVED"), "no card: the card's problem");
    Text t2;
    sv.problem = nullptr;
    r.saveNote(t2);
    ok(same(t2.c_str(), " \xC2\xB7 NO CARD: NOT SAVED"), "no card, no reason: NO CARD");
    Text t3;
    sv.saveError = 5;
    r.saveNote(t3);
    ok(same(t3.c_str(), " \xC2\xB7 CARD ERROR 5: NOT SAVED"), "a card error number");
}

static void keepClearsDropAskTests() {
    FakeRec sv;
    RecordSession r(sv);
    sv.st.state = REC_DONE;
    r.key(0);                    // asks
    int n;
    ok(r.keep(n), "keeps");
    sv.st.state = REC_DONE;
    const char* m = r.key(0);    // asks again: the keep cleared the earlier question
    ok(m && strstr(m, "REC AGAIN DROPS") == m && sv.discards == 0, "a keep puts the drop question back");
}

static void discardTests() {
    FakeRec sv;
    RecordSession r(sv);
    ok(!r.discard() && sv.discards == 0, "CLEAR with no take does nothing");
    sv.st.state = REC_TAKING;
    ok(!r.discard() && sv.discards == 0, "CLEAR on a running take does nothing");
    sv.st.state = REC_DONE;
    ok(r.discard() && sv.discards == 1, "CLEAR drops a finished take");
    sv.st.state = REC_DONE;
    r.key(0);                    // asks
    ok(r.discard(), "drop");
    sv.st.state = REC_DONE;
    const char* m = r.key(0);
    ok(m && strstr(m, "REC AGAIN DROPS") == m, "a discard puts the drop question back");
}

static void leaveTests() {
    FakeRec sv;
    RecordSession r(sv);
    ok(!r.leaving() && sv.stops == 0, "idle: nothing to keep");
    sv.st.state = REC_ARMED;
    ok(!r.leaving() && sv.stops == 1 && sv.st.state == REC_IDLE, "a wait is given up");
    sv.st.state = REC_TAKING;
    ok(r.leaving() && sv.stops == 2 && sv.st.state == REC_DONE, "a take in progress ends and is kept by the caller");
    sv.st.state = REC_DONE;
    ok(r.leaving() && sv.stops == 2, "a finished take is left alone and kept");
    r.listen(true);
    ok(sv.listening, "listen on");
    r.listen(false);
    ok(!sv.listening, "listen off");
    sv.listens = 0;
    sv.st.state = REC_DONE;
    r.open();
    ok(sv.listening && sv.listens == 1 && r.status().state == REC_DONE, "open: input on and the status looked at");
}

static void pollTests() {
    FakeRec sv;
    RecordSession r(sv);
    const char* msg = "x";
    ok(!r.poll(10, msg) && msg == nullptr, "inside 40 ms of the start (last_ is 0): not yet");
    sv.st.peak = 0.5f;
    ok(r.poll(40, msg) && msg == nullptr, "40 ms: looks");
    ok(r.level() == 0.5f, "the meter jumps to a louder peak");
    sv.st.peak = 0.0f;
    ok(!r.poll(79, msg), "39 ms later: not yet");
    ok(r.poll(80, msg), "40 ms later: looks");
    ok(r.level() == 0.5f * 0.8f, "and falls by a fifth");
    ok(r.poll(120, msg) && r.level() < 0.5f * 0.8f, "falls again");
    ok(r.status().peak == 0.0f, "status is the last look");

    // a take that ends by itself
    sv.st.state = REC_DONE;
    ok(r.poll(160, msg) && same(msg, "OK KEEPS, \xE2\x97\x8B DROPS, REC AGAIN"), "a take that ended says so");
    ok(r.poll(200, msg) && msg == nullptr, "said once");
    sv.st.state = REC_IDLE;
    r.poll(240, msg);
    sv.st.state = REC_DONE;
    sv.st.clipped = true;
    ok(r.poll(280, msg) && same(msg, "TAKE CLIPPED: LOWER THE GAIN \xC2\xB7 OK KEEPS, \xE2\x97\x8B DROPS"), "a clipped take says so");
}

int main() {
    keyTests();
    armedStartTests();
    refusalTests();
    keepTests();
    keepClearsDropAskTests();
    discardTests();
    leaveTests();
    pollTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
