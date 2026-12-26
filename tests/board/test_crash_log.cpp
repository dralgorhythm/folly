// board/CrashGuard.h: what a restart finds in the registers a crash wrote, and what is done about it.
#include "board/BoardVersion.h"
#include "board/CrashGuard.h"

#include <cstring>
#include <initializer_list>

using namespace board;

static int failures = 0, checks = 0;
static void check(bool good, const char* what) {
    ++checks;
    if (!good) { ++failures; printf("FAILED: %s\n", what); }
}

int main() {
    volatile uint32_t regs[CrashLog::kRegs];
    for (int i = 0; i < CrashLog::kRegs; ++i) regs[i] = 0x5A5A5A5Au;   // what power-on left
    CrashLog log(regs);

    CrashRecord c = log.take(true, false);
    check(c.kind == Crash::None && c.streak == 0 && crashSparesSong(c), "power-on is no crash, whatever the registers hold");
    c = log.take(false, true);
    check(c.kind == Crash::None && c.streak == 0, "nor is a restart somebody asked for");

    CrashRecord f;
    f.kind = Crash::Fault; f.pc = 0x08031234u; f.lr = 0x08035679u; f.status = 0x8200u; f.address = 0xFFFFFFF0u; f.upMs = 123456u;
    log.write(f);
    c = log.take(false, true);
    check(c.kind == Crash::Fault && c.pc == f.pc && c.lr == f.lr && c.status == f.status && c.address == f.address && c.upMs == f.upMs, "a fault's record comes back whole");
    check(c.streak == 1 && crashSparesSong(c), "after one crash the song comes back");
    char t[192];
    const size_t n = crashLine(c, "0920a03c1d2e", "V1.00?", t, sizeof(t));
    check(n > 0 && n == strlen(t) && strstr(t, "fault pc=08031234") && strstr(t, "build=0920a03c1d2e board=V1.00?\r\n") && t[n - 1] == '\n', "its line for the card");
    check(!strcmp(boardName({true, false}), "V1.00?") && !strcmp(boardName({false, false}), "V2.00_or_later?") && !strcmp(boardName({true, true}), "V2.00_or_later?"), "an open pin is the first board, a held one a later board");
    char small[20];
    check(crashLine(c, "0920a03c1d2e", "V1.00?", small, sizeof(small)) == strlen(small), "a line that does not fit is cut, not overrun");

    c = log.take(false, false);
    check(c.kind == Crash::Watchdog && c.pc == 0 && c.streak == 2 && !crashSparesSong(c), "a restart nobody can explain is the watchdog's, and the second in a row leaves the song");
    log.calm();
    log.write(f);
    c = log.take(false, true);
    check(c.streak == 1 && crashSparesSong(c), "a calm minute between two crashes: each is the first");
    c = log.take(false, true);
    check(c.kind == Crash::None && c.streak == 0, "a record is read once");

    log.write(f);
    regs[CrashLog::Head] = 0;   // cut short
    c = log.take(false, true);
    check(c.kind == Crash::None, "half a record is none");

    for (uint32_t i = 1; i < kGiveUp; ++i) { log.write(f); log.take(false, true); }
    check(log.streak() + 1 == kGiveUp, "the crash that gives up is counted");
    log.write(f);
    c = log.take(true, false);
    check(c.kind == Crash::None && log.streak() == 0, "and power-on starts over");

    for (uint32_t start : {0u, 1u, 5000u, 5001u, 0xFFFFFFFEu, 0xFFFFFFFFu}) {   // (even and odd: K9's fault was every even start)
        Since up;
        check(up(start) == 0 && up(start + 1) == 1 && up(start + kCalmMs) == kCalmMs, "the calm minute begins when it is first asked, whatever the clock says");
    }

    printf("crash log: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
