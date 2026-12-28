#pragma once
// The audio interrupt between any two instructions of a main-loop function: for a main loop that READS what the
// interrupt writes, where a fact kept in two words can be read half old and half new. (tests/play/test_race.cpp splits
// the main loop's STORES.) body() runs one instruction at a time (the trap flag). At each one the process is copied: in
// the copy `interrupt` runs there and body() goes on. A copy that dies, or whose `good` says no, is a place where the
// interrupt breaks it. x86-64 Linux only: elsewhere kCanStep is false, and a test must say that it was not run. The
// board's compiler may order two reads otherwise, but there is a place between them on any processor.
#if defined(__linux__) && defined(__x86_64__)
#include <signal.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

namespace every_instruction {

constexpr bool kCanStep = true;
// instructions tried, those where the interrupt broke body(), and the first of them
struct Result {
    long places = 0, broken = 0, first = -1;
};

struct State {
    void (*interrupt)();
    bool (*good)();
    Result r;
    bool copy;
};
inline State g{};
constexpr long long kTrapFlag = 0x100;

inline void onTrap(int, siginfo_t*, void* context) {
    const long at = g.r.places++;
    const pid_t pid = fork();
    if (pid == 0) {   // body() is stepped no more
        g.copy = true;
        static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_EFL] &= ~kTrapFlag;
        g.interrupt();
        return;
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (!g.r.broken++) g.r.first = at;
    }
}

template <class Body>
__attribute__((noinline)) Result atEveryInstruction(Body&& body, void (*interrupt)(), bool (*good)() = nullptr) {
    g = State{interrupt, good, Result{}, false};
    struct sigaction now {
    }, was{};
    now.sa_sigaction = onTrap;
    now.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &now, &was);
    __asm__ volatile("leaq -128(%%rsp), %%rsp\n pushfq\n orq $0x100, (%%rsp)\n popfq\n leaq 128(%%rsp), %%rsp" ::
                         : "memory");
    body();
    __asm__ volatile("leaq -128(%%rsp), %%rsp\n pushfq\n andq $-257, (%%rsp)\n popfq\n leaq 128(%%rsp), %%rsp" ::
                         : "memory", "cc");
    if (g.copy) _exit(g.good && !g.good() ? 1 : 0);
    sigaction(SIGTRAP, &was, nullptr);
    return g.r;
}

}   // namespace every_instruction
#else
namespace every_instruction {
constexpr bool kCanStep = false;
struct Result {
    long places = 0, broken = 0, first = -1;
};
template <class Body>
Result atEveryInstruction(Body&&, void (*)(), bool (*)() = nullptr) {
    return Result{};
}
}   // namespace every_instruction
#endif
