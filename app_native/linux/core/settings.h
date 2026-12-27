// The application's settings ($XDG_CONFIG_HOME/.../settings.ini). Unknown keys are kept, and a bad value becomes its
// default with a warning, so a file from another version stays usable.
#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "core/kv_file.h"

namespace linux_port {

struct KeyBinding {
    const char* id;     // the settings key: bind.<id>
    const char* label;  // shown in the settings screen
    int button;         // App::Button::Id
};
// The buttons the settings screen binds, in upstream's App::Button numbering.
inline constexpr std::array<KeyBinding, 14> kBindings{{{"a", "A", 0}, {"b", "B", 1}, {"x", "X", 2}, {"y", "Y", 3},
    {"up", "D-pad up", 4}, {"down", "D-pad down", 5}, {"left", "D-pad left", 6}, {"right", "D-pad right", 7},
    {"l", "L", 8}, {"r", "R", 9}, {"start", "Start", 10}, {"select", "Select", 11}, {"zl", "ZL", 14},
    {"zr", "ZR", 15}}};

struct Settings {
    // Rendering backend & resolution
    std::string gpu = "native-display";  // native-display, null-display
    int scale = 1;                       // legacy integer scale (kept in sync with render_scale for compat)
    double render_scale = 1.0;           // real internal render scale: 0.2 .. 4.0 (step 0.1)
    bool auto_resolution = true;         // auto-match window output size
    int output_width = 1280;             // custom window/output width
    int output_height = 800;             // custom window/output height
    std::string resolution_mode = "scale";  // "scale" (use render_scale), "native", "custom"
    int custom_internal_w = 400;         // used when resolution_mode == "custom"
    int custom_internal_h = 240;         // used when resolution_mode == "custom"
    bool render_thread = false;
    bool target_textures = true;         // native renderer: sample render targets directly
    bool async_screens = true;           // native renderer: async display transfers
    std::string lighting_fixup = "auto"; // auto, vs, gs, off

    // Presentation & display
    std::string layout = "stacked";      // stacked, side, large-top, single
    std::string aspect_ratio = "original"; // original, 4:3, 16:9, 16:10, 21:9, stretch, custom
    int custom_aspect_w = 16;
    int custom_aspect_h = 9;
    std::string display_mode = "windowed"; // windowed, fullscreen, borderless
    bool vsync = true;
    bool fullscreen = false;             // synced with display_mode != "windowed"
    int frame_limit = 0;                 // 0 = unlimited, or 30, 60, 90, 120, 144, etc.
    std::string frame_pacing = "balanced"; // balanced, low-latency, power-saver

    // Shadows, AA, Filtering, Post-Processing
    bool shadows = true;                 // native renderer: --shadows on|off (live toggleable via SetShadows)
    std::string aa_mode = "none";        // none, fxaa
    int aa_quality = 1;                  // 0 = fast, 1 = balanced, 2 = high (FXAA quality)
    std::string scaling_filter = "linear"; // nearest, linear, sharp-bilinear, lanczos
    bool mipmaps = true;                 // native renderer: --mipmaps on|off (live toggleable via SetMipmaps)
    int ps1_textures = 0;                // native renderer: 0..6 (0 = off / normal textures)
    bool ps1_geometry = false;           // native renderer: --ps1-geometry on|off
    bool post_processing = false;        // enable brightness/contrast/gamma color grading pass
    float brightness = 0.0f;             // -0.5 .. +0.5
    float contrast = 1.0f;               // 0.5 .. 2.0
    float gamma = 1.0f;                  // 0.5 .. 2.2
    std::string graphics_preset = "balanced"; // performance, balanced, quality, ultra, custom

    // Audio
    bool audio = true;
    int volume = 100;

    // Input & Controller
    int deadzone_left = 0, deadzone_right = 0;        // controller sticks, percent, 0..90
    float stick_sensitivity = 1.0f;                   // 0.25 .. 2.0
    std::array<std::string, kBindings.size()> keys;   // upstream's names ("W", "F | Mouse Right"); empty: default

    // Linux & General
    bool notifications = true;
    bool check_updates_notice = false;
    bool show_fps_overlay = false;
    std::string tools_dir;                            // mh4n/tools; empty: the one the app was built from
    std::string compiler;                             // empty: build_game.py's choice
    bool fetch_compiler = false;
    std::string last_profile;
    KeyValues other;  // keys this version does not know
};

Settings ParseSettings(const KeyValues& values, std::vector<std::string>* warnings);
KeyValues SettingsValues(const Settings& settings);
bool LoadSettings(const std::filesystem::path& file, Settings* out, std::vector<std::string>* warnings);
bool SaveSettings(const std::filesystem::path& file, const Settings& settings, std::string* error);

// Applies a named graphics preset ("performance", "balanced", "quality", "ultra", "recommended").
void ApplyGraphicsPreset(Settings* s, const std::string& preset);

// Two bindings that share a key: "A and B both use Z". Empty when there is none.
std::vector<std::string> DuplicateBindings(const std::array<std::string, kBindings.size()>& effective);

}  // namespace linux_port
