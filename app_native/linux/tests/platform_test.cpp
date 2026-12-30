// The pieces ported from the earlier Linux port: display sync, system monitor, crash handler.
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "crash_handler.h"
#include "display_sync.h"
#include "mh4n/pacing_trace.h"
#include "sys_monitor.h"

namespace fs = std::filesystem;
namespace pacing = mh4n::pacing;

static int failures = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static void Put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}

int main() {
    const double period = 1e9 / 60;
    auto run = [&](linux_port::DisplaySync& sync, double step, std::uint64_t blocked) {
        for (int i = 0; i < 200; ++i) sync.Present(1'000'000'000 + static_cast<std::uint64_t>(i * step), blocked, period);
    };
    {
        linux_port::DisplaySync off(nullptr), bad("abc");
        run(off, period, 2'000'000);
        Check(!off.Enabled() && !bad.Enabled() && pacing::g_vblank_lock_ns.load() == -1, "vsync lock is off by default");
    }
    {
        linux_port::DisplaySync sync("on");
        run(sync, period, 2'000'000);
        const double got = static_cast<double>(pacing::g_display_period_ns.load());
        Check(sync.Locked() && got > period - 10 && got < period + 10 && pacing::g_vblank_lock_ns.load() == 0,
              "steady blocking presents lock at the display's period");
        sync.Reset();
        Check(pacing::g_vblank_lock_ns.load() == -1 && pacing::g_display_vsync_ns.load() == 0, "reset releases the VBlank");
    }
    {
        linux_port::DisplaySync sync("on");
        run(sync, period, 1000);
        Check(!sync.Locked(), "presents that do not wait are not followed");
        sync.Reset();
        run(sync, period * 1.37, 2'000'000);
        Check(!sync.Locked(), "presents off the display's rate are not followed");
        linux_port::DisplaySync offset("1500");
        run(offset, period * 2, 2'000'000);
        Check(offset.Locked() && pacing::g_vblank_lock_ns.load() == 1'500'000, "half-rate presents and an offset");
    }

    char temp[] = "/tmp/mh4u-platform-XXXXXX";
    const fs::path root = mkdtemp(temp);
    const fs::path proc = root / "proc", sys = root / "sys";
    auto stat = [&](int cpu_busy, int thread_ticks) {
        Put(proc / "stat", "cpu  " + std::to_string(cpu_busy) + " 0 0 " + std::to_string(1000 - cpu_busy) + " 0 0 0 0\n");
        Put(proc / "self/task/7/stat",
            "7 (render (x)) S 1 1 1 0 -1 0 0 0 0 0 " + std::to_string(thread_ticks) + " 0 0 0\n");
    };
    Put(proc / "meminfo", "MemTotal: 8000000 kB\nMemAvailable:    2048000 kB\n");
    Put(sys / "class/drm/card0/device/gpu_busy_percent", "42\n");
    linux_port::SystemMonitor monitor(proc, sys);
    stat(100, 0);
    const auto first = monitor.Sample(1);
    Check(first.cpu_percent < 0 && first.threads.empty() && first.gpu_percent == 42 && first.ram_available_mb == 2000,
          "first sample: levels only");
    Put(proc / "stat", "cpu  200 0 0 1000 0 0 0 0\n");
    Put(proc / "self/task/7/stat", "7 (render (x)) S 1 1 1 0 -1 0 0 0 0 0 " + std::to_string(sysconf(_SC_CLK_TCK) / 2) + " 0 0 0\n");
    const auto second = monitor.Sample(1);
    Check(second.cpu_percent == 50 && second.threads.size() == 1 && second.threads[0].name == "render (x)" &&
              second.threads[0].percent == 50 && second.gpu_mhz < 0,
          "second sample: loads, names with brackets, missing figures stay -1");
    linux_port::SystemMonitor real;
    real.Sample(1);
    Check(!real.Sample(0.5).threads.empty(), "the real /proc is read");

    for (int signo : {SIGSEGV, SIGABRT, SIGFPE}) {
        const fs::path report = root / ("crash" + std::to_string(signo) + ".txt");
        const pid_t child = fork();
        if (child == 0) {
            if (!std::freopen("/dev/null", "w", stderr)) _exit(3);
            linux_port::InstallCrashHandler(report.string());
            std::raise(signo);
            _exit(0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        std::stringstream text;
        text << std::ifstream(report).rdbuf();
        Check(WIFSIGNALED(status) && WTERMSIG(status) == signo && text.str().find("crashed: SIG") != std::string::npos &&
                  text.str().find("memory map") != std::string::npos,
              "crash report written, signal kept");
    }
    fs::remove_all(root);
    std::puts(failures ? "FAILED" : "PASS");
    return failures != 0;
}
