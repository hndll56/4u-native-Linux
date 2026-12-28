#include "core/launch.h"

#include <cstdlib>
#include <utility>

#include "core/graphics_config.h"

namespace linux_port {

std::vector<std::string> LaunchArgs(const Profile& profile, const Settings& s, const std::filesystem::path& shared_user,
                                    bool has_audio, std::string* error) {
    *error = CheckGameDir(profile.game_dir);
    if (error->empty()) *error = CheckCodeLibrary(profile.code_lib);
    if (!error->empty()) return {};
    const std::filesystem::path user = profile.user_dir.empty() ? shared_user : profile.user_dir;
    std::error_code ec;
    if (user.empty() || (std::filesystem::create_directories(user, ec), ec)) {
        *error = "cannot create the save folder " + user.string() + (ec ? ": " + ec.message() : "");
        return {};
    }
    std::vector<std::string> out = {profile.game_dir.string(), "--code", profile.code_lib.string(), "--user",
        user.string(), "--gpu", s.gpu, "--input-source", "live", "--input-latch", "none", "--audio",
        has_audio && s.audio ? "sdl" : "null", "--frames", "4000000000"};
    if (has_audio && s.audio) out.insert(out.end(), {"--volume", std::to_string(s.volume)});
    if (s.gpu == "native-display") {
        const int native_scale = s.resolution_mode == "native"
                                     ? 1
                                     : NativeSupersampleFactor(s.render_scale);
        out.insert(out.end(), {
            "--scale", std::to_string(native_scale),
            "--render-thread", s.render_thread ? "on" : "off",
            "--shadows", s.shadows ? "on" : "off",
            "--mipmaps", s.mipmaps ? "on" : "off",
            "--target-textures", s.target_textures ? "on" : "off",
            "--async-screens", s.async_screens ? "on" : "off",
            "--lighting-fixup", s.lighting_fixup,
            "--ps1-geometry", s.ps1_geometry ? "on" : "off",
            "--ps1-textures", std::to_string(std::clamp(s.ps1_textures, 0, 6)),
        });
    }
    return out;
}

void SetRuntimeDefaults() {
    // frames start on the game's VBlank and its limiter sleeps; the render queue counts pictures, not VBlanks; above
    // 60 FPS the job workers look for work every 200 us; cartridge delays at a quarter (shorter loading).
    // MH4N_RING_MEMORY=host: the renderer writes vertices and uniforms to cached system memory (measured upstream on
    // Windows; MH4N_RING_MEMORY=device in the environment puts it back)
    for (const auto& [name, value] : {std::pair{"MH4U_PACE", "vblank"}, {"MH4U_LIMITER_SLEEP", "1"},
             {"MH4N_RENDER_QUEUE_SWAPS", "1"}, {"MH4U_JOB_POLL_US", "200"}, {"MH4N_IO_LATENCY_SCALE", "25"},
             {"MH4N_RING_MEMORY", "host"}}) {
        setenv(name, value, 0);
    }
}

}  // namespace linux_port
