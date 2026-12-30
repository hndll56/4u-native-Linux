// CPU, per-thread, memory and GPU figures from /proc, sysfs and (NVIDIA) NVML. Adapted from the earlier Linux port's
// pc_stats_linux.cpp and pc_perf_linux.cpp. A figure the system does not give is left at -1.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace linux_port {

struct ThreadLoad {
    std::string name;
    double percent = 0;  // of one core
};

struct SystemStats {
    double cpu_percent = -1;        // the whole machine
    double cpu_mhz = -1;            // the fastest core now
    double ram_available_mb = -1;
    double memory_pressure = -1;    // PSI "some", 10 s average
    double gpu_percent = -1;        // amdgpu, NVIDIA
    double gpu_mhz = -1;            // Intel
    double gpu_memory_mb = -1;      // amdgpu, NVIDIA (the whole card)
    std::vector<ThreadLoad> threads;  // this process, busiest first
};

class SystemMonitor {
public:
    // Other roots are for tests. NVML is only used with the real /sys.
    explicit SystemMonitor(std::filesystem::path proc = "/proc", std::filesystem::path sys = "/sys");
    // Loads are since the previous call (the first gives -1 and no threads).
    SystemStats Sample(double elapsed_s);

private:
    std::filesystem::path proc_, sys_;
    std::uint64_t busy_ = 0, total_ = 0;
    std::map<int, std::uint64_t> ticks_;
};

std::string Describe(const SystemStats& s);  // for the overlay and the log

}  // namespace linux_port
