#include "display_sync.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "mh4n/pacing_trace.h"

namespace linux_port {
namespace {
constexpr std::uint64_t kWaitedNs = 500'000;  // a present that took less did not wait for the display
}

DisplaySync::DisplaySync() : DisplaySync(std::getenv("MH4U_VBLANK_LOCK")) {}

DisplaySync::DisplaySync(const char* env) {
    if (env == nullptr || *env == '\0' || std::strcmp(env, "off") == 0) return;
    if (std::strcmp(env, "on") == 0) {
        offset_ns_ = 0;
        return;
    }
    char* end = nullptr;
    const long us = std::strtol(env, &end, 10);
    if (*end == '\0' && us >= 0 && us < 50'000) offset_ns_ = static_cast<std::int64_t>(us) * 1000;
}

void DisplaySync::Reset() {
    if (published_) {
        mh4n::pacing::g_vblank_lock_ns.store(-1, std::memory_order_relaxed);
        mh4n::pacing::g_display_vsync_ns.store(0, std::memory_order_relaxed);
        mh4n::pacing::g_display_period_ns.store(0, std::memory_order_relaxed);
    }
    first_ = last_ = intervals_ = 0;
    period_ = 0;
    uneven_ = 0;
    published_ = false;
}

void DisplaySync::Restart(std::uint64_t now_ns) {
    Reset();
    first_ = last_ = now_ns;
}

void DisplaySync::Present(std::uint64_t now_ns, std::uint64_t blocked_ns, double nominal_ns) {
    if (!Enabled() || nominal_ns <= 0) return;
    if (last_ == 0) {
        first_ = last_ = now_ns;
        return;
    }
    const double dt = static_cast<double>(now_ns - last_);
    const double ref = period_ > 0 ? period_ : nominal_ns;
    const double n = std::round(dt / ref);
    last_ = now_ns;
    if (n < 1 || n > 4 || std::fabs(dt - n * ref) > 0.1 * ref) {  // a hitch, or presents off the display's rate
        if (++uneven_ >= 20) Restart(now_ns);
        return;
    }
    if (uneven_ > 0) --uneven_;
    intervals_ += static_cast<std::uint64_t>(n);
    if (intervals_ < 60) return;
    const double measured = static_cast<double>(now_ns - first_) / static_cast<double>(intervals_);
    period_ = std::fabs(measured - nominal_ns) <= 0.01 * nominal_ns ? measured : nominal_ns;
    if (intervals_ >= 20000) {  // the mean starts over, the period standing
        intervals_ = 60;
        first_ = now_ns - static_cast<std::uint64_t>(period_ * 60);
    }
    if (blocked_ns < kWaitedNs) return;  // not a vsync's time: the last one published stands
    mh4n::pacing::g_display_period_ns.store(static_cast<std::uint64_t>(std::llround(period_)), std::memory_order_relaxed);
    mh4n::pacing::g_display_vsync_ns.store(now_ns, std::memory_order_relaxed);
    mh4n::pacing::g_vblank_lock_ns.store(offset_ns_, std::memory_order_relaxed);
    published_ = true;
}

}  // namespace linux_port
