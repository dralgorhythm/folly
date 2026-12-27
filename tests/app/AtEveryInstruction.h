#pragma once
// The interrupt between any two instructions of a main-loop function, every place tried once.
//
// On the board the audio interrupt comes between any two instructions of the main loop and runs to its end before the main loop goes on. The race
// harness (tests/play/test_race.cpp) splits the main loop's STORES for an interrupt that reads. This is the other half: the main loop READS what the
// interrupt writes, and a fact kept in two words can be read half old and half new (audio/Resolver.h had a lane number and a pointer; K20 stopped on it).
//
// atEveryInstruction(body, interrupt) runs body() one instruction at a time (the processor's trap flag). At each instruction the process is copied:
// in the copy `interrupt` runs there and then, as the board's would, and body() goes on to its end at full speed. A copy that dies, or whose `good`
// says no, is a place where the interrupt breaks the function. One pass of body() tries them all, so the answer is the same on every run.
//
// x86-64 Linux only (CI's host). The instructions are the host compiler's, not the board's: the order of two reads can differ, but two reads of one
// fact have a place between them on any processor, and every place is tried. Elsewhere kCanStep is false and a test says that it was not run.
#if defined(__linux__) && defined(__x86_64__)
#include <signal.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

namespace every_instruction {

constexpr bool kCanStep = true;
struct Result { long places = 0, broken = 0, first = -1; };   // instructions tried, those where the interrupt broke body(), and the first of them

struct State { void (*interrupt)(); bool (*good)(); Result r; bool copy; };
inline State g{};
constexpr long long kTrapFlag = 0x100;   // count-ok: EFLAGS.TF

inline void onTrap(int, siginfo_t*, void* context) {
    const long at = g.r.places++;
    const pid_t pid = fork();
    if (pid == 0) {   // the copy: the interrupt comes here, and body() is not stepped any more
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
    struct sigaction now {}, was {};
    now.sa_sigaction = onTrap;
    now.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &now, &was);
    __asm__ volatile("leaq -128(%%rsp), %%rsp\n pushfq\n orq $0x100, (%%rsp)\n popfq\n leaq 128(%%rsp), %%rsp" ::: "memory");   // count-ok: the red zone, the trap flag
    body();
    __asm__ volatile("leaq -128(%%rsp), %%rsp\n pushfq\n andq $-257, (%%rsp)\n popfq\n leaq 128(%%rsp), %%rsp" ::: "memory", "cc");   // count-ok: the same, off
    if (g.copy) _exit(g.good && !g.good() ? 1 : 0);
    sigaction(SIGTRAP, &was, nullptr);
    return g.r;
}

}  // namespace every_instruction
#else
namespace every_instruction {
constexpr bool kCanStep = false;
struct Result { long places = 0, broken = 0, first = -1; };
template <class Body>
Result atEveryInstruction(Body&&, void (*)(), bool (*)() = nullptr) { return Result{}; }
}  // namespace every_instruction
#endif
