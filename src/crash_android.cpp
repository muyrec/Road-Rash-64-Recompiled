// Road Rash 64: Recompiled - crash reports on Android.
// Copyright (C) 2026 Muyrec. GPL-3.0-or-later, see COPYING.
//
// stderr goes to log.txt in the app's files folder. If the game dies from a signal or an uncaught
// C++ exception, crash.txt gets the reason and a backtrace (library + offset), and the setup
// screen offers to share both on the next launch. "running" marks a session that never ended.
#ifdef __ANDROID__
#include <cstdio>
#include <cstring>
#include <csignal>
#include <exception>
#include <string>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <ucontext.h>
#include <unwind.h>
#include <android/log.h>

namespace {
char crash_path[512];
struct sigaction old_actions[32];

void put(int fd, const char* s) { if (s) (void)!write(fd, s, strlen(s)); }
void put_hex(int fd, uintptr_t v) {
    char b[19] = "0x"; for (int i = 0; i < 16; i++) { int d = (v >> ((15 - i) * 4)) & 15; b[2 + i] = char(d < 10 ? '0' + d : 'a' + d - 10); }
    b[18] = 0; put(fd, b);
}
void put_frame(int fd, uintptr_t pc) {
    Dl_info info{};
    put(fd, "  "); put_hex(fd, pc);
    if (dladdr((void*)pc, &info) && info.dli_fname) {
        const char* name = strrchr(info.dli_fname, '/'); put(fd, " "); put(fd, name ? name + 1 : info.dli_fname);
        put(fd, " +"); put_hex(fd, pc - (uintptr_t)info.dli_fbase);
        if (info.dli_sname) { put(fd, " "); put(fd, info.dli_sname); }
    }
    put(fd, "\n");
}
struct Walk { int fd; int n; };
_Unwind_Reason_Code walk(struct _Unwind_Context* ctx, void* arg) {
    Walk* w = (Walk*)arg; uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc) put_frame(w->fd, pc);
    return ++w->n < 48 ? _URC_NO_REASON : _URC_END_OF_STACK;
}

void handler(int sig, siginfo_t* si, void* uc) {
    int fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        put(fd, "signal "); put(fd, strsignal(sig)); put(fd, " ("); char n[4] = { char('0' + sig / 10), char('0' + sig % 10), ')', 0 }; put(fd, n);
        put(fd, " fault address "); put_hex(fd, (uintptr_t)si->si_addr); put(fd, "\n");
#if defined(__aarch64__)
        auto* mc = &((ucontext_t*)uc)->uc_mcontext;
        put(fd, "pc:\n"); put_frame(fd, mc->pc); put(fd, "lr:\n"); put_frame(fd, mc->regs[30]);
#endif
        put(fd, "backtrace:\n"); Walk w{ fd, 0 }; _Unwind_Backtrace(walk, &w);
        close(fd);
    }
    __android_log_print(ANDROID_LOG_FATAL, "RR64", "crashed with signal %d, report in crash.txt", sig);
    sigaction(sig, &old_actions[sig], nullptr);   // let Android record it as usual
    raise(sig);
}

void on_terminate() {
    std::string what = "uncaught C++ exception";
    if (auto e = std::current_exception()) { try { std::rethrow_exception(e); } catch (const std::exception& x) { what += ": "; what += x.what(); } catch (...) {} }
    int fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { put(fd, what.c_str()); put(fd, "\nbacktrace:\n"); Walk w{ fd, 0 }; _Unwind_Backtrace(walk, &w); close(fd); }
    __android_log_print(ANDROID_LOG_FATAL, "RR64", "%s", what.c_str());
    abort();
}
} // namespace

namespace rr64 {
void crash_reports_start(const std::string& dir) {
    snprintf(crash_path, sizeof crash_path, "%s/crash.txt", dir.c_str());
    std::string log = dir + "/log.txt";
    if (freopen(log.c_str(), "w", stderr)) { setvbuf(stderr, nullptr, _IOLBF, 0); dup2(fileno(stderr), STDOUT_FILENO); }
    FILE* m = fopen((dir + "/running").c_str(), "w"); if (m) fclose(m);
    static char altstack[64 * 1024];
    stack_t ss{}; ss.ss_sp = altstack; ss.ss_size = sizeof altstack; sigaltstack(&ss, nullptr);
    struct sigaction sa{}; sa.sa_sigaction = handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
    for (int s : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP }) sigaction(s, &sa, &old_actions[s]);
    std::set_terminate(on_terminate);
}
void crash_reports_clean_exit(const std::string& dir) { unlink((dir + "/running").c_str()); }
}
#endif
