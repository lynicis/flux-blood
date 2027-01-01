// Process-wide operations not exposed by Blood's portable child handle.
#include <stdint.h>
#include <stdatomic.h>

// One command per process. The preparation threads share the launch decision.
static atomic_int gate;
int32_t flux_interrupt_gate(int32_t expected, int32_t desired) {
    atomic_compare_exchange_strong(&gate, &expected, desired);
    return expected;
}
#ifdef _WIN32
#include <windows.h>
static volatile LONG cancelled;
static BOOL WINAPI control(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&cancelled, 1);
    return TRUE;
}
int32_t flux_interrupt_install(void) {
    InterlockedExchange(&cancelled, 0);
    return SetConsoleCtrlHandler(control, TRUE) != 0;
}
int32_t flux_interrupted(void) { return InterlockedCompareExchange(&cancelled, 0, 0); }
void flux_interrupt_restore(void) { SetConsoleCtrlHandler(control, FALSE); }
void flux_group_join(uint32_t pid) { (void)pid; }
int32_t flux_group_drain(uint32_t pid, int32_t force, int32_t exited) {
    (void)pid; (void)force; (void)exited;
    return 1; // IoChild.abort closes the Windows Job Object.
}
#else
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/wait.h>
static int previous_reaper;
#endif
static struct sigaction previous;
static _Atomic int cancelled;
static pid_t foreground;
static void interrupt(int signo) {
    (void)signo;
    atomic_store_explicit(&cancelled, 1, memory_order_relaxed);
}
int32_t flux_interrupt_install(void) {
    atomic_store(&cancelled, 0);
    struct sigaction handler = {0};
    sigemptyset(&handler.sa_mask);
    handler.sa_handler = interrupt;
    if (sigaction(SIGINT, &handler, &previous)) return 0;
#ifdef __linux__
    if (prctl(PR_GET_CHILD_SUBREAPER, &previous_reaper) || prctl(PR_SET_CHILD_SUBREAPER, 1UL)) {
        sigaction(SIGINT, &previous, NULL);
        return 0;
    }
#endif
    return 1;
}
int32_t flux_interrupted(void) { return atomic_load_explicit(&cancelled, memory_order_relaxed); }
static void set_foreground(pid_t group) {
    sigset_t mask, old;
    sigemptyset(&mask);
    sigaddset(&mask, SIGTTOU);
    if (pthread_sigmask(SIG_BLOCK, &mask, &old)) return;
    tcsetpgrp(STDIN_FILENO, group);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
}
void flux_interrupt_restore(void) {
    if (foreground > 0) set_foreground(foreground);
    foreground = 0;
    sigaction(SIGINT, &previous, NULL);
#ifdef __linux__
    prctl(PR_SET_CHILD_SUBREAPER, (unsigned long)previous_reaper);
#endif
}
void flux_group_join(uint32_t pid) {
    if (pid <= 1 || tcgetpgrp(STDIN_FILENO) != getpgrp()) return;
    if (setpgid(0, (pid_t)pid) != 0) return;
    foreground = tcgetpgrp(STDIN_FILENO);
    set_foreground((pid_t)pid);
    kill(-(pid_t)pid, SIGCONT);
}
int32_t flux_group_drain(uint32_t pid, int32_t force, int32_t exited) {
    if (pid <= 1 || pid > INT32_MAX) return 1;
    pid_t group = (pid_t)pid;
    if (getpgrp() == group && setpgid(0, 0)) return 0;
#ifdef __linux__
    if (exited) while (waitpid(-group, NULL, WNOHANG) > 0) {}
#else
    (void)exited;
#endif
    return kill(-group, force < 0 ? 0 : force ? SIGKILL : SIGINT) == -1 && errno == ESRCH;
}
#endif
