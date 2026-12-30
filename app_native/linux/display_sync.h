// The display's vsync for the game's emulated VBlank to follow (mh4n pacing, gsp FollowDisplay), learned from the
// window's own presents. Adapted from the earlier Linux port's pc_vsync_linux.cpp.
// Experimental and off unless MH4U_VBLANK_LOCK=on (or =<microseconds after the vsync>): a present that does not wait
// for the display says nothing about its vsync (the VBlank would follow itself), so only presents that waited count,
// and how reliably SDL's renderer waits depends on the driver and compositor.
#pragma once

#include <cstdint>

namespace linux_port {

class DisplaySync {
public:
    DisplaySync();                         // reads MH4U_VBLANK_LOCK
    explicit DisplaySync(const char* env);
    ~DisplaySync() { Reset(); }

    bool Enabled() const { return offset_ns_ >= 0; }
    // Right after a present: when it returned, how long the call took, the display's own period (0: unknown).
    void Present(std::uint64_t now_ns, std::uint64_t blocked_ns, double nominal_ns);
    void Reset();  // the VBlank back on its own clock
    bool Locked() const { return published_; }

private:
    void Restart(std::uint64_t now_ns);

    std::int64_t offset_ns_ = -1;
    std::uint64_t first_ = 0, last_ = 0, intervals_ = 0;
    double period_ = 0;
    int uneven_ = 0;
    bool published_ = false;
};

}  // namespace linux_port
