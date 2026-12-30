// A report for a crash (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT): the signal, the address, a backtrace and the memory
// map, to stderr and a file. Then the signal's default action, so the system still keeps its core dump.
#pragma once

#include <string>

namespace linux_port {

// Call before the runtime starts: its memory-fault handler passes on what is not its own to this one.
// The alternate stack (for a stack overflow) covers the calling thread only.
void InstallCrashHandler(const std::string& report_file);

}  // namespace linux_port
