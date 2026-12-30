// RecordSession against a fake Recorder and CardStore: what REC does in each state and what poll() says.
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/RecordSession.h"
#include "app/Toasts.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

struct FakeRec : Recorder, CardStore {
    bool slotInfo(int, SlotInfo&) override { return false; }
    bool saveSlot(int, const Project&) override { return false; }
    const Project* peekSlot(int, int&) override { return nullptr; }
    void takePeek(Project&) override {}
    Project& draft() override {
        static Project p;
        return p;
    }
    bool deleteSlot(int) override { return false; }
    RecStatus st;
    bool room = true;
    int keepResult = 7, saveError = 0, starts = 0, stops = 0, keeps = 0, discards = 0, listens = 0;
    bool listening = false;
    Toast problem = Toast::None;
    RecFrom from = REC_LINE;
    void recListen(const RecSettings&, RecFrom f, bool on) override {
        from = f;
        ++listens;
        listening = on;
    }
    bool recStart(const RecSettings&, RecFrom) override {
        ++starts;
        if (room) st.state = REC_TAKING;
        return room;
    }
    Toast recNoRoom() override { return Toast::NoRoomForTakes; }
    void recStop() override {
        ++stops;
        st.state = st.state == REC_ARMED ? REC_IDLE : REC_DONE;
    }
    void recStatus(RecStatus& out) override { out = st; }
    int recKeep(const char*) override {
        ++keeps;
        st.state = REC_IDLE;
        return keepResult;
    }
    int recSaveError() override { return saveError; }
    Toast cardProblem() override { return problem; }
    void recDiscard() override {
        ++discards;
        st.state = REC_IDLE;
    }
};

static uint8_t gHears = 0;   // the song's

static void keyTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    r.settings().autoCapture = 0;
    Toast m = r.key(0);   // manual: starts a take
    ok(sv.starts == 1 && m == Toast::Recording, "manual REC starts a take and says so");
    ok(sv.listens == 0, "key() does not touch the input");
    m = r.key(0);
    ok(sv.stops == 1 && m == Toast::None, "REC on a take stops it, no toast");
    ok(sv.st.state == REC_DONE, "the stop left a finished take");

    m = r.key(0);
    ok(m == Toast::RecAgainDrops && sv.discards == 0 && sv.starts == 1, "first REC on a finished take asks");
    m = r.key(0);
    ok(sv.discards == 1 && sv.starts == 2 && m == Toast::Recording, "second REC drops it and starts over");

    r.settings().autoCapture = 1;
    sv.st.state = REC_ARMED;   // the fake's recStart goes straight to TAKING: the arm is set here
    m = r.key(0);
    ok(m == Toast::RecDisarmed && sv.st.state == REC_IDLE, "REC while armed gives up the wait");
}

static void armedStartTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    r.settings().autoCapture = 1;
    sv.room = true;
    Toast m = r.key(0);
    ok(m == Toast::WaitingForSound, "AUTO says it is waiting");
    // poll tells the arm from a take by what it sees next, and the fake went straight to TAKING
    Toast msg = Toast::None;
    ok(r.poll(1000, msg), "poll runs");
    ok(msg == Toast::Recording, "armed then taking says the sound came");
}

static void refusalTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    sv.room = false;
    ok(r.key(0) == Toast::NoRoomForTakes && sv.starts == 1, "no memory: the Services' own words");
    sv.starts = 0;
    const Toast m = r.key(kMaxSamples);
    ok(sv.starts == 0 && m == Toast::SampleListFull, "a full list refuses before it starts, and says why");
    r.key(kMaxSamples - 1);
    ok(sv.starts == 1, "one short of full still tries");
}

static void keepTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    int n = -9;
    ok(!r.keep(n, "PAPER TRAM") && sv.keeps == 0, "no finished take: nothing to keep");
    sv.st.state = REC_DONE;
    ok(r.keep(n, "PAPER TRAM") && n == 7 && sv.keeps == 1,
       "a finished take is kept, as the sample Services made of it");
    ok(r.status().state == REC_IDLE,
       "and no take is open any more, with nobody polling: the song is kept again (#1870)");
    sv.st.state = REC_DONE;
    sv.keepResult = -1;
    ok(r.keep(n, "PAPER TRAM") && n == -1, "a take that could not be kept says -1");

    sv.saveError = 0;
    ok(!r.saveNote(), "saved: nothing to say");
    sv.saveError = -1;
    sv.problem = Toast::CardError;
    ok(r.saveNote().id == Toast::CardError, "no card: the card's problem");
    sv.problem = Toast::None;
    ok(r.saveNote().id == Toast::NoCard, "no card, no reason: NO CARD");
    sv.saveError = 5;
    const ToastMsg e = r.saveNote();
    ok(e.id == Toast::CardErrorNum && e.a == 5, "a card error number");
}

static void keepClearsDropAskTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    sv.st.state = REC_DONE;
    r.key(0);   // asks
    int n;
    ok(r.keep(n, "PAPER TRAM"), "keeps");
    sv.st.state = REC_DONE;
    const Toast m = r.key(0);
    ok(m == Toast::RecAgainDrops && sv.discards == 0, "a keep puts the drop question back");
}

static void discardTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    ok(!r.discard() && sv.discards == 0, "CLEAR with no take does nothing");
    sv.st.state = REC_TAKING;
    ok(!r.discard() && sv.discards == 0, "CLEAR on a running take does nothing");
    sv.st.state = REC_DONE;
    ok(r.discard() && sv.discards == 1, "CLEAR drops a finished take");
    ok(r.status().state == REC_IDLE, "and no take is open any more");
    sv.st.state = REC_DONE;
    r.key(0);   // asks
    ok(r.discard(), "drop");
    sv.st.state = REC_DONE;
    const Toast m = r.key(0);
    ok(m == Toast::RecAgainDrops, "a discard puts the drop question back");
}

static void eachKeyAsksTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    bool gone;
    sv.st.state = REC_DONE;
    ok(r.drop(gone) == Toast::ClearAgainDrops && !gone && sv.discards == 0, "CLEAR on a finished take asks");
    ok(r.key(0) == Toast::RecAgainDrops && sv.discards == 0, "REC after it asks for itself");
    ok(r.drop(gone) == Toast::ClearAgainDrops && !gone, "and CLEAR again");
    r.forget();
    ok(r.drop(gone) == Toast::ClearAgainDrops && !gone, "another key or a turn between: it asks again");
    ok(r.drop(gone) == Toast::None && gone && sv.discards == 1, "twice: the take goes");
    ok(r.drop(gone) == Toast::None && !gone && sv.discards == 1, "with no take there is nothing to ask");
}

static void leaveTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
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
    r.enter();
    ok(sv.listening && sv.listens == 1 && r.status().state == REC_DONE, "open: input on and the status looked at");
}

static void pollTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    Toast msg = Toast::Home;
    ok(!r.poll(10, msg) && msg == Toast::None, "inside 40 ms of the start (last_ is 0): not yet");
    sv.st.peak = 0.5f;
    ok(r.poll(40, msg) && msg == Toast::None, "40 ms: looks");
    ok(r.level() == 0.5f, "the meter jumps to a louder peak");
    sv.st.peak = 0.0f;
    ok(!r.poll(79, msg), "39 ms later: not yet");
    ok(r.poll(80, msg), "40 ms later: looks");
    ok(r.level() == 0.5f * 0.8f, "and falls by a fifth");
    ok(r.poll(120, msg) && r.level() < 0.5f * 0.8f, "falls again");
    ok(r.status().peak == 0.0f, "status is the last look");

    // a take that ends by itself
    sv.st.state = REC_DONE;
    ok(r.poll(160, msg) && msg == Toast::None,
       "a take that ended leaves it to the screen, whose line says what each key does");
    ok(r.poll(200, msg) && msg == Toast::None, "said once");
    sv.st.state = REC_IDLE;
    r.poll(240, msg);
    sv.st.state = REC_DONE;
    sv.st.clipped = true;
    ok(r.poll(280, msg) && msg == Toast::TakeClipped, "a clipped take says so");
}

static void hearsTests() {
    FakeRec sv;
    RecordSession r(sv, sv, gHears);
    r.listen(true);
    gHears = 3;
    r.listenAnew();
    ok(sv.from == REC_LANE && sv.listens == 2, "the song's HEARS goes to a lane: the recorder is told");
    r.listenAnew();
    gHears = 5;
    r.listenAnew();
    ok(sv.listens == 2, "once, and another lane is the same to it");
    r.settings().folly = 1;
    ok(r.from() == REC_FOLLY, "FOLLY is for the take");
    r.settings().folly = 0;
    sv.st.state = REC_TAKING;
    sv.st.lane = 4;
    r.refresh();
    gHears = 0;
    r.listenAnew();
    ok(r.from() == REC_LANE && sv.listens == 2,
       "a song that hears LINE IN lands in a take of a lane: it is still that");
    sv.st.state = REC_IDLE;
    sv.st.lane = -1;
    r.refresh();
    r.listenAnew();
    ok(sv.from == REC_LINE, "and after the take, LINE IN");
}

int main() {
    keyTests();
    hearsTests();
    armedStartTests();
    refusalTests();
    keepTests();
    keepClearsDropAskTests();
    discardTests();
    eachKeyAsksTests();
    leaveTests();
    pollTests();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
