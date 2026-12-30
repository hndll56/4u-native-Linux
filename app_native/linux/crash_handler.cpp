#include "crash_handler.h"

#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstring>

namespace linux_port {
namespace {

// (in the handler: only write, open, read, close and backtrace's writer; no allocation, no stdio)
char g_file[1024];
char g_stack[64 * 1024];
std::atomic_flag g_reported = ATOMIC_FLAG_INIT;

void Put(int fd, const char* text) {
    for (size_t left = std::strlen(text); left > 0;) {
        const ssize_t n = write(fd, text, left);
        if (n <= 0) return;
        text += n;
        left -= static_cast<size_t>(n);
    }
}

void PutHex(int fd, std::uintptr_t v) {
    char text[2 + 16 + 1] = "0x";
    for (int i = 0; i < 16; ++i) text[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 15];
    text[18] = '\0';
    Put(fd, text);
}

void Report(int fd, int signo, const siginfo_t* info) {
    Put(fd, "\n=== mh4u-linux crashed: ");
    Put(fd, signo == SIGSEGV ? "SIGSEGV" : signo == SIGBUS ? "SIGBUS" : signo == SIGILL ? "SIGILL"
            : signo == SIGFPE ? "SIGFPE" : "SIGABRT");
    if (signo != SIGABRT && info != nullptr) {
        Put(fd, " at address ");
        PutHex(fd, reinterpret_cast<std::uintptr_t>(info->si_addr));
    }
    Put(fd, " ===\n");
    void* frames[64];
    backtrace_symbols_fd(frames, backtrace(frames, 64), fd);
}

void Handler(int signo, siginfo_t* info, void*) {
    if (!g_reported.test_and_set()) {
        Report(STDERR_FILENO, signo, info);
        const int fd = open(g_file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd >= 0) {
            Report(fd, signo, info);
            Put(fd, "--- memory map ---\n");
            const int maps = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
            if (maps >= 0) {
                char buffer[4096];
                for (ssize_t n; (n = read(maps, buffer, sizeof buffer)) > 0;) {
                    if (write(fd, buffer, static_cast<size_t>(n)) != n) break;
                }
                close(maps);
            }
            close(fd);
        }
    }
    struct sigaction dfl {};
    dfl.sa_handler = SIG_DFL;
    sigaction(signo, &dfl, nullptr);
    raise(signo);  // delivered when this handler returns
}

}  // namespace

void InstallCrashHandler(const std::string& report_file) {
    std::strncpy(g_file, report_file.c_str(), sizeof g_file - 1);
    void* warm[1];
    backtrace(warm, 1);  // its library is loaded now, not inside the handler
    stack_t stack{};
    stack.ss_sp = g_stack;
    stack.ss_size = sizeof g_stack;
    sigaltstack(&stack, nullptr);
    struct sigaction action {};
    action.sa_sigaction = Handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int signo : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(signo, &action, nullptr);
}

}  // namespace linux_port
