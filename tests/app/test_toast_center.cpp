// ToastCenter on the host: the toast showing, expiring and being replaced, the lane flash's timing, the redraw signal, the clock wrapping.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <string>

#include "app/ToastCenter.h"
#include "app/Toasts.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}
static bool says(const ToastCenter& t, uint32_t now, const char* want) {
    const char* s = t.toast(now);
    return want ? (s && !strcmp(s, want)) : s == nullptr;
}

static void toastTests() {
    ToastCenter t;
    ok(says(t, 0, nullptr), "nothing said, no toast");
    ok(says(t, 5000, nullptr), "nothing said, no toast later either");

    t.say(ToastMsg{Toast::Home}, 1000);
    ok(says(t, 1000, "HOME"), "shows at once");
    ok(says(t, 1000 + ToastCenter::kToastMs - 1, "HOME"), "still showing the last ms");
    ok(says(t, 1000 + ToastCenter::kToastMs, nullptr), "gone at the deadline");
    ok(says(t, 1000 + ToastCenter::kToastMs + 5000, nullptr), "stays gone");

    t.say(ToastMsg{Toast::Temp}, 2000);
    t.say(ToastMsg{Toast::InKey}, 2500);
    ok(says(t, 2500, "IN KEY"), "a new toast replaces the one showing");
    ok(says(t, 2000 + ToastCenter::kToastMs, "IN KEY"), "the replacement's time runs from when it was said");
    ok(says(t, 2500 + ToastCenter::kToastMs, nullptr), "and ends at its own deadline");

    t.say(ToastMsg{}, 3000);
    ok(says(t, 3000, nullptr), "an empty message shows nothing");

    // an error stays until something is pressed; anything else is not touched by a press
    t.say(ToastMsg{Toast::NoCard}, 4000);
    ok(says(t, 4000 + 60000, "NO CARD IN THE SLOT"), "an error is still up a minute later");
    t.pressed();
    ok(says(t, 4000 + 60000, nullptr), "and goes with the next press");
    t.say(ToastMsg{Toast::Home}, 70000);
    t.pressed();
    ok(says(t, 70000, "HOME"), "a press leaves a message that is not an error");
    t.say(ToastMsg{Toast::NoCard}, 71000);
    t.say(ToastMsg{Toast::Home}, 71001);
    ok(says(t, 71001 + ToastCenter::kToastMs, nullptr), "a message after an error runs out as any other");

    // two things to tell: the second waits for the first to run out, then has its own full time
    {
        ToastCenter q;
        const uint32_t end = 1000 + ToastCenter::kToastMs;
        q.say(ToastMsg{Toast::Home}, 1000);
        q.then(ToastMsg{Toast::InKey});
        q.changed(1000);
        ok(says(q, end - 1, "HOME") && !q.changed(end - 1), "the first toast keeps its time");
        ok(q.changed(end) && says(q, end, "IN KEY"), "the waiting toast follows it, and asks for a redraw");
        ok(says(q, end + ToastCenter::kToastMs - 1, "IN KEY") && q.changed(end + ToastCenter::kToastMs) && says(q, end + ToastCenter::kToastMs, nullptr), "then ends at its own deadline");
        q.say(ToastMsg{Toast::Home}, 9000);
        q.then(ToastMsg{Toast::InKey});
        q.say(ToastMsg{Toast::Temp}, 9100);
        q.changed(9100);
        q.changed(9100 + ToastCenter::kToastMs);
        ok(says(q, 9100 + ToastCenter::kToastMs, nullptr), "a new toast drops the one waiting");
        // ... but not one that is owed: it comes after whatever is said meanwhile, and two of them come in turn
        ToastCenter o;
        o.say(ToastMsg{Toast::Home}, 0);
        o.then(ToastMsg{Toast::InKey}, true);
        o.then(ToastMsg{Toast::RecOff});
        o.say(ToastMsg{Toast::Temp}, 100);
        o.then(ToastMsg{Toast::Home}, true);
        const uint32_t first = 100 + ToastCenter::kToastMs, next = first + ToastCenter::kToastMs;
        ok(o.changed(first) && says(o, first, "IN KEY") && o.changed(next) && says(o, next, "HOME"), "what is owed is said after the toast that came between");
        ok(o.changed(next + ToastCenter::kToastMs) && says(o, next + ToastCenter::kToastMs, nullptr), "and nothing else is");
        // An error that waited stays until the next press, as one said at once does
        ToastCenter e;
        e.say(ToastMsg{Toast::Home}, 1000);
        e.then(ToastMsg{Toast::SongNoSlot, 0, 0, "DEMO"}, true);
        const uint32_t up = 1000 + ToastCenter::kToastMs;
        e.changed(up);
        ok(says(e, up + 20 * ToastCenter::kToastMs, "NO EMPTY SLOT: RIGHT S BRINGS BACK DEMO"), "an error that waited its turn stays up");
        e.pressed();
        ok(!e.toast(up + 20 * ToastCenter::kToastMs), "until a key is pressed");
        for (int i = 0; i < 9; ++i) o.then(ToastMsg{i < 8 ? Toast::Home : Toast::InKey}, true);
        uint32_t now = 50000;
        std::string last;
        for (int i = 0; i < 12; ++i, now += ToastCenter::kToastMs) { o.changed(now); if (const char* t = o.toast(now)) last = t; }
        ok(last == "IN KEY", "with no room left the newest is still said: " + last);
    }

    // a long name is cut at kToastNameMax, the words after it stay
    std::string longName(300, 'x');
    t.say(ToastMsg{Toast::Loaded, 0, 0, longName.c_str()}, 4000);
    ok(t.toast(4000) && strlen(t.toast(4000)) == (size_t)kToastNameMax + 7 && !strcmp(t.toast(4000) + kToastNameMax, " LOADED"), "a long name is cut, the words after it stay");

    // the clock wraps at 2^32: a toast across the wrap still lasts its time
    ToastCenter w;
    const uint32_t near = 0xFFFFFFFFu - 100;
    w.say(ToastMsg{Toast::RecOn}, near);
    ok(says(w, near + 50, "REC ON"), "shows before the wrap");
    ok(says(w, near + 200, "REC ON"), "shows after the wrap");
    ok(says(w, near + ToastCenter::kToastMs, nullptr), "ends after the wrap");
}

static void flashTests() {
    ToastCenter t;
    ok(!t.laneFlashing(0, 0) && !t.laneFlashing(-1, 0) && !t.anyFlashing(0), "no flash at the start");
    ok(t.flashLeftMs(3, 1000) == 0, "no time left with no flash");

    t.flash(3, 1000);
    ok(t.laneFlashing(3, 1000), "the lane flashes at once");
    ok(!t.laneFlashing(2, 1000) && !t.laneFlashing(4, 1000), "other lanes do not");
    ok(t.anyFlashing(1000), "some lane is flashing");
    ok(t.flashLeftMs(3, 1000) == (int)ToastCenter::kFlashMs, "the whole time is left at the start");
    ok(t.flashLeftMs(3, 1400) == (int)ToastCenter::kFlashMs - 400, "the time left counts down");
    ok(t.flashLeftMs(2, 1400) == 0, "another lane has none");
    ok(t.laneFlashing(3, 1000 + ToastCenter::kFlashMs - 1), "flashing the last ms");
    ok(t.flashLeftMs(3, 1000 + ToastCenter::kFlashMs - 1) == 1, "1 ms left");
    ok(!t.laneFlashing(3, 1000 + ToastCenter::kFlashMs) && !t.anyFlashing(1000 + ToastCenter::kFlashMs), "over at the deadline");
    ok(t.flashLeftMs(3, 1000 + ToastCenter::kFlashMs) == 0, "no time left at the deadline");

    t.flash(1, 5000);
    t.flash(6, 5300);
    ok(!t.laneFlashing(1, 5300) && t.laneFlashing(6, 5300), "a new flash takes over from the lane before");
    ok(t.flashLeftMs(6, 5300) == (int)ToastCenter::kFlashMs, "its time runs from when it was started");
    ok(t.laneFlashing(6, 5300 + ToastCenter::kFlashMs - 1) && !t.laneFlashing(6, 5300 + ToastCenter::kFlashMs), "and ends at its own deadline");

    t.flash(6, 9000);
    t.flash(6, 9500);
    ok(t.flashLeftMs(6, 9500) == (int)ToastCenter::kFlashMs, "flashing the same lane again restarts it");

    ToastCenter w;
    const uint32_t near = 0xFFFFFFFFu - 100;
    w.flash(2, near);
    ok(w.laneFlashing(2, near + 200), "a flash lasts across the clock's wrap");
    ok(w.flashLeftMs(2, near + 200) == (int)ToastCenter::kFlashMs - 200, "and counts down across it");
    ok(!w.laneFlashing(2, near + ToastCenter::kFlashMs), "and ends after it");

    // the toast and the flash are independent
    ToastCenter b;
    b.say(ToastMsg{Toast::RecOff}, 100);
    ok(!b.anyFlashing(100), "a toast starts no flash");
    b.flash(0, 100);
    ok(says(b, 100, "REC OFF") && b.laneFlashing(0, 100), "both at once");
    ok(says(b, 100 + ToastCenter::kFlashMs, "REC OFF") && !b.laneFlashing(0, 100 + ToastCenter::kFlashMs), "the flash ends first");
}

// changed(): true once for each start and each end, so the screen is redrawn then and not on every pass
static void changedTests() {
    ToastCenter t;
    ok(!t.changed(0), "nothing happened, nothing to redraw");
    t.say(ToastMsg{Toast::Home}, 100);
    ok(t.changed(100), "a toast starting redraws");
    ok(!t.changed(101), "once");
    ok(!t.changed(100 + ToastCenter::kToastMs - 1), "not while it shows");
    ok(t.changed(100 + ToastCenter::kToastMs), "its end redraws");
    ok(!t.changed(100 + ToastCenter::kToastMs + 1), "once");

    t.flash(2, 2000);
    ok(t.changed(2000), "a flash starting redraws");
    ok(!t.changed(2500), "not while it runs");
    ok(t.changed(2000 + ToastCenter::kFlashMs), "its end redraws");
    ok(!t.changed(2000 + ToastCenter::kFlashMs + 1), "once");

    // replaced while showing: the screen is already showing a toast, the text is the Ui's own dirty()
    t.say(ToastMsg{Toast::Temp}, 5000);
    ok(t.changed(5000), "a toast after another has ended redraws");
    t.say(ToastMsg{Toast::InKey}, 5200);
    ok(!t.changed(5200), "a toast replaced while showing is no new change here (say() is dirtied by its caller)");

    // a toast and a flash that both start and end between two calls are not seen at all
    ToastCenter q;
    q.say(ToastMsg{Toast::Home}, 100);
    q.flash(0, 100);
    ok(q.changed(100), "both starting redraws");
    ok(!q.changed(150), "and then once");
    ok(q.changed(100 + ToastCenter::kToastMs), "the toast ending (the flash did before) redraws once");
    ok(!q.changed(100 + ToastCenter::kToastMs + 10), "and then once");
}

// The table (app/Toasts.h): its length rule holds by static_assert; here, what a message reads as once its numbers and name are in.
static void tableTests() {
    Str<96> t;
    toastText(t, ToastMsg{Toast::LaneMuted, 3});
    ok(!strcmp(t.c_str(), "LANE 3 MUTED"), "a number in its place: " + std::string(t.c_str()));
    toastText(t, ToastMsg{Toast::SlotIsGround, 2, 1});
    ok(!strcmp(t.c_str(), "SLOT 2 GROUND 1"), "two numbers in order: " + std::string(t.c_str()));
    toastText(t, ToastMsg{Toast::ToLane, 4, 0, "KICK 909"});
    ok(!strcmp(t.c_str(), "KICK 909 > LANE 4"), "a name and a number: " + std::string(t.c_str()));
    toastText(t, ToastMsg{Toast::Name, 0, 0, nullptr});
    ok(t.empty(), "no name: nothing");
    ok(toastChars(GLYPH_RING " AGAIN DELETES @") == 16 + kToastNameMin, "a glyph counts as one character");
    for (int i = 1; i < kToasts; ++i) ok((toastStays((Toast)i) || toastFits(kToastText[i])) && kToastText[i][0], "entry " + std::to_string(i) + " is a toast: " + kToastText[i]);
}

int main() {
    tableTests();
    toastTests();
    flashTests();
    changedTests();
    printf("%d tests passed, %d tests failed\n", checks - fails, fails);
    return fails ? 1 : 0;
}
