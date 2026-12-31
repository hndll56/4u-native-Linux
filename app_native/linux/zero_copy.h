// Zero-copy display, Vulkan to Vulkan: the window has its own Vulkan device (on the game renderer's GPU and driver),
// imports the renderer's shared images (gpu/backend/shared, opaque fds), runs the launcher's picture passes on them
// (post_fx.h: SMAA, FXAA, FSR 1 EASU + RCAS, ...) and hands the result to SDL's "vulkan" renderer, which shares that
// device and owns the swapchain. No readback, no upload, no OpenGL.
//
// Synchronization: a picture is read once the renderer's timeline says it is finished (WaitReady); ownership goes from
// VK_QUEUE_FAMILY_EXTERNAL to the window's queue and back around the read; the picture is held (its memory is not
// drawn into again) until the fence of the submission that read it. The device and its one queue belong to the
// window's thread: the game's renderer never touches them.
// All calls on the window's thread.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/settings.h"
#include "mh4n/present.h"

namespace linux_port {

class ZeroCopy {
public:
    struct Stats {
        std::uint64_t shared_frames = 0;    // passes run on the renderer's memory
        std::uint64_t uploaded_frames = 0;  // ... on pixels the CPU had to give (no shared picture)
        std::uint64_t imports = 0;          // shared images imported
        std::uint64_t targets_made = 0;     // intermediate images created
        double record_ms = 0;               // CPU time of the last frame's recording and submission
        double gpu_ms = 0;                  // GPU time of the last finished frame (0: no timestamps)
    };

    ZeroCopy();
    ~ZeroCopy();
    ZeroCopy(const ZeroCopy&) = delete;
    ZeroCopy& operator=(const ZeroCopy&) = delete;

    // The window's renderer (SDL's "vulkan", on a device made here), or null and why. `window` needs
    // SDL_WINDOW_VULKAN. Destroy the renderer first, then call Shutdown.
    SDL_Renderer* CreateRenderer(SDL_Window* window, std::string* why);
    bool Ready() const;
    // An import was refused (another GPU, a driver error): the caller asks for pixels from then on.
    bool ImportFailed() const;
    // The window's device is lost: nothing more can be drawn.
    bool DeviceLost() const;
    std::string DeviceName() const;

    // The texture to draw (all of it) into a dst_w x dst_h rectangle. While the renderer has not finished `picture`:
    // the one before. Null when there is nothing to show.
    SDL_Texture* Show(const std::shared_ptr<const mh4n::present::SharedPicture>& picture,
                      const mh4n::present::ImageRegion& region, int dst_w, int dst_h, const Settings& settings);
    // The same passes on pixels, for the screens that come with no shared picture.
    SDL_Texture* Show(const std::shared_ptr<const std::vector<std::uint8_t>>& pixels, int w, int h, int dst_w,
                      int dst_h, const Settings& settings);
    // The size the passes of the last frame worked at.
    int InternalWidth() const;
    int InternalHeight() const;
    const Stats& GetStats() const;

    // Lets go of every picture, import and intermediate image (the game ended). The renderer stays usable.
    void ReleaseTargets();
    void Shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace linux_port
