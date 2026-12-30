#include "sys_monitor.h"

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace linux_port {
namespace fs = std::filesystem;
namespace {

std::string FirstLine(const fs::path& p) {
    std::ifstream in(p);
    std::string line;
    std::getline(in, line);
    return line;
}

double Number(const fs::path& p) {
    const std::string s = FirstLine(p);
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() ? -1 : v;
}

// NVML, when the NVIDIA driver is there (loaded once; no link dependency)
void Nvml(SystemStats* s) {
    struct Util { unsigned gpu, memory; };
    struct Memory { unsigned long long total, free, used; };
    static void* device = nullptr;
    static int (*util)(void*, Util*) = nullptr;
    static int (*memory)(void*, Memory*) = nullptr;
    static const bool ready = [] {
        void* lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
        if (lib == nullptr) return false;
        auto init = reinterpret_cast<int (*)()>(dlsym(lib, "nvmlInit_v2"));
        auto handle = reinterpret_cast<int (*)(unsigned, void**)>(dlsym(lib, "nvmlDeviceGetHandleByIndex_v2"));
        util = reinterpret_cast<int (*)(void*, Util*)>(dlsym(lib, "nvmlDeviceGetUtilizationRates"));
        memory = reinterpret_cast<int (*)(void*, Memory*)>(dlsym(lib, "nvmlDeviceGetMemoryInfo"));
        return init && handle && util && memory && init() == 0 && handle(0, &device) == 0;
    }();
    if (!ready) return;
    Util u{};
    Memory m{};
    if (util(device, &u) == 0) s->gpu_percent = u.gpu;
    if (memory(device, &m) == 0) s->gpu_memory_mb = static_cast<double>(m.used) / (1024.0 * 1024.0);
}

}  // namespace

SystemMonitor::SystemMonitor(fs::path proc, fs::path sys) : proc_(std::move(proc)), sys_(std::move(sys)) {}

SystemStats SystemMonitor::Sample(double elapsed_s) {
    SystemStats s;
    std::error_code ec;
    {
        std::istringstream in(FirstLine(proc_ / "stat"));
        std::string label;
        std::uint64_t v = 0, total = 0, idle = 0;
        in >> label;
        for (int i = 0; i < 8 && in >> v; ++i) {
            total += v;
            if (i == 3 || i == 4) idle += v;  // idle, iowait
        }
        const std::uint64_t busy = total - idle;
        if (total_ != 0 && total > total_ && busy >= busy_) {
            s.cpu_percent = 100.0 * static_cast<double>(busy - busy_) / static_cast<double>(total - total_);
        }
        busy_ = busy;
        total_ = total;
    }
    {
        std::ifstream in(proc_ / "meminfo");
        for (std::string line; std::getline(in, line);) {
            if (line.rfind("MemAvailable:", 0) == 0) s.ram_available_mb = std::atof(line.c_str() + 13) / 1024.0;
        }
        const std::string psi = FirstLine(proc_ / "pressure" / "memory");
        if (const auto at = psi.find("avg10="); at != std::string::npos) s.memory_pressure = std::atof(psi.c_str() + at + 6);
    }
    for (fs::directory_iterator it(sys_ / "devices/system/cpu", ec), end; !ec && it != end; it.increment(ec)) {
        const double khz = Number(it->path() / "cpufreq/scaling_cur_freq");
        if (khz > 0) s.cpu_mhz = std::max(s.cpu_mhz, khz / 1000.0);
    }
    ec.clear();
    for (fs::directory_iterator it(sys_ / "class/drm", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos) continue;
        if (const double v = Number(it->path() / "device/gpu_busy_percent"); v >= 0) s.gpu_percent = std::max(s.gpu_percent, v);
        if (const double v = Number(it->path() / "device/mem_info_vram_used"); v >= 0) s.gpu_memory_mb = std::max(s.gpu_memory_mb, v / (1024.0 * 1024.0));
        if (const double v = Number(it->path() / "gt_cur_freq_mhz"); v >= 0) s.gpu_mhz = std::max(s.gpu_mhz, v);
    }
    if (sys_ == "/sys" && s.gpu_percent < 0) Nvml(&s);

    const double hz = static_cast<double>(sysconf(_SC_CLK_TCK));
    std::map<int, std::uint64_t> now;
    ec.clear();
    for (fs::directory_iterator it(proc_ / "self/task", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string stat = FirstLine(it->path() / "stat");
        const auto open = stat.find('('), close = stat.rfind(')');
        if (open == std::string::npos || close == std::string::npos) continue;
        std::istringstream in(stat.substr(close + 1));
        std::string field;
        std::uint64_t utime = 0, stime = 0;
        for (int i = 3; i < 14 && in >> field; ++i) {}  // fields 3..13
        if (!(in >> utime >> stime)) continue;
        const int tid = std::atoi(stat.c_str());
        now[tid] = utime + stime;
        const auto before = ticks_.find(tid);
        if (before != ticks_.end() && elapsed_s > 0 && utime + stime >= before->second) {
            s.threads.push_back({stat.substr(open + 1, close - open - 1),
                                 100.0 * static_cast<double>(utime + stime - before->second) / hz / elapsed_s});
        }
    }
    ticks_ = std::move(now);
    std::sort(s.threads.begin(), s.threads.end(), [](const auto& a, const auto& b) { return a.percent > b.percent; });
    return s;
}

std::string Describe(const SystemStats& s) {
    std::string out;
    auto add = [&out](const char* format, double v) {
        if (v < 0) return;
        char text[64];
        std::snprintf(text, sizeof text, format, v);
        if (!out.empty()) out += "  ";
        out += text;
    };
    add("CPU %.0f%%", s.cpu_percent);
    add("%.0f MHz", s.cpu_mhz);
    add("GPU %.0f%%", s.gpu_percent);
    add("GPU %.0f MHz", s.gpu_mhz);
    add("VRAM %.0f MB", s.gpu_memory_mb);
    add("RAM free %.0f MB", s.ram_available_mb);
    add("mem pressure %.1f", s.memory_pressure);
    for (size_t i = 0; i < s.threads.size() && i < 4; ++i) {
        char text[64];
        std::snprintf(text, sizeof text, "%s%s %.0f%%", i == 0 ? "\nthreads: " : ", ", s.threads[i].name.c_str(),
                      s.threads[i].percent);
        out += text;
    }
    return out;
}

}  // namespace linux_port
