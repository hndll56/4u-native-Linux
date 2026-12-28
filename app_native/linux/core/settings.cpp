#include "core/settings.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "core/game_options.h"
#include "core/graphics_config.h"

namespace linux_port {

Settings ParseSettings(const KeyValues& values, std::vector<std::string>* warnings) {
    Settings s;
    KeyValues rest = values;
    auto take = [&](const std::string& key, std::string* out) {
        const auto it = rest.find(key);
        if (it == rest.end()) return false;
        *out = it->second;
        rest.erase(it);
        return true;
    };
    auto bad = [&](const std::string& key, const std::string& value) {
        if (warnings) warnings->push_back("settings: " + key + " = " + value + " is not valid, using the default");
    };
    auto number = [&](const std::string& key, int* out, int low, int high) {
        std::string v;
        if (!take(key, &v)) return;
        int n = 0;
        const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), n);
        if (ec != std::errc() || end != v.data() + v.size() || n < low || n > high) return bad(key, v);
        *out = n;
    };
    auto real = [&](const std::string& key, double* out, double low, double high) {
        std::string v;
        if (!take(key, &v)) return false;
        char* end = nullptr;
        const double d = std::strtod(v.c_str(), &end);
        if (end != v.c_str() + v.size() || !std::isfinite(d) || d < low || d > high) {
            bad(key, v);
            return false;
        }
        *out = d;
        return true;
    };
    auto real_f = [&](const std::string& key, float* out, float low, float high) {
        double d = *out;
        if (real(key, &d, low, high)) *out = static_cast<float>(d);
    };
    auto flag = [&](const std::string& key, bool* out) {
        std::string v;
        if (!take(key, &v)) return;
        if (v != "true" && v != "false") return bad(key, v);
        *out = v == "true";
    };
    auto choice = [&](const std::string& key, std::string* out, std::initializer_list<const char*> allowed) {
        std::string v;
        if (!take(key, &v)) return;
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* a) { return v == a; })) return bad(key, v);
        *out = v;
    };

    choice("gpu", &s.gpu, {"native-display", "null-display"});
    number("scale", &s.scale, 1, 10);
    double parsed_rscale = static_cast<double>(std::clamp(s.scale, 1, 10));
    if (real("render_scale", &parsed_rscale, 0.2, kRenderScaleMax)) {
        s.render_scale = NormalizeRenderScale(parsed_rscale);
        s.scale = NativeSupersampleFactor(s.render_scale);
    } else {
        // Backward compatibility: migrate legacy integer "scale" to render_scale.
        s.render_scale = NormalizeRenderScale(static_cast<double>(s.scale));
    }

    flag("auto_resolution", &s.auto_resolution);
    number("output_width", &s.output_width, 320, 16384);
    number("output_height", &s.output_height, 240, 16384);
    choice("resolution_mode", &s.resolution_mode, {"scale", "native", "custom"});
    number("custom_internal_w", &s.custom_internal_w, 64, 4096);
    number("custom_internal_h", &s.custom_internal_h, 48, 4096);
    rest.erase("render_thread");  // the old key: only ever the old default
    flag("renderer_thread", &s.render_thread);
    flag("target_textures", &s.target_textures);
    flag("async_screens", &s.async_screens);
    choice("lighting_fixup", &s.lighting_fixup, {"auto", "vs", "gs", "off"});

    choice("layout", &s.layout, {"stacked", "side", "large-top", "single"});
    choice("aspect_ratio", &s.aspect_ratio, {"original", "4:3", "16:9", "16:10", "21:9", "stretch", "custom"});
    number("custom_aspect_w", &s.custom_aspect_w, 1, 100);
    number("custom_aspect_h", &s.custom_aspect_h, 1, 100);
    const bool has_display_mode = rest.find("display_mode") != rest.end();
    choice("display_mode", &s.display_mode, {"windowed", "fullscreen", "borderless"});
    flag("vsync", &s.vsync);
    flag("fullscreen", &s.fullscreen);
    if (!has_display_mode && s.fullscreen) s.display_mode = "fullscreen";
    if (has_display_mode) s.fullscreen = (s.display_mode != "windowed");
    number("frame_limit", &s.frame_limit, 0, 360);
    choice("frame_pacing", &s.frame_pacing, {"balanced", "low-latency", "power-saver"});

    flag("shadows", &s.shadows);
    choice("aa_mode", &s.aa_mode, {"none", "fxaa", "smaa"});
    number("sharpness", &s.sharpness, 0, 100);
    number("aa_quality", &s.aa_quality, 0, 2);
    choice("scaling_filter", &s.scaling_filter, {"nearest", "linear", "sharp-bilinear", "lanczos", "fsr1"});
    flag("mipmaps", &s.mipmaps);
    number("ps1_textures", &s.ps1_textures, 0, 6);
    flag("ps1_geometry", &s.ps1_geometry);
    flag("post_processing", &s.post_processing);
    real_f("brightness", &s.brightness, -0.5f, 0.5f);
    real_f("contrast", &s.contrast, 0.5f, 2.0f);
    real_f("gamma", &s.gamma, 0.5f, 2.2f);
    for (const ColourControl& c : kColourControls) number(c.key, &(s.colour.*c.value), -c.max, c.max);
    number("vignette", &s.vignette, 0, 100);
    choice("graphics_preset", &s.graphics_preset,
           {"performance", "balanced", "quality", "ultra", "low-end", "toaster", "custom"});
    for (const GameOption& o : GameOptions()) {
        std::string v;
        if (!take(std::string("game.") + o.key, &v)) continue;
        if (std::none_of(o.values.begin(), o.values.end(), [&](const char* a) { return v == a; })) {
            bad(std::string("game.") + o.key, v);
        } else {
            s.game[o.key] = v;
        }
    }
    for (int i = 0; i < 3; ++i) take("colour_preset" + std::to_string(i + 1), &s.colour_presets[i]);
    take("vulkan_device", &s.vulkan_device);
    flag("stats_full", &s.stats_full);
    for (auto it = rest.begin(); it != rest.end();) {
        if (it->first.rfind("pad.", 0) == 0) {
            s.pad[it->first.substr(4)] = it->second;
            it = rest.erase(it);
        } else {
            ++it;
        }
    }
    flag("invert_camera_x", &s.invert_camera_x);
    flag("invert_camera_y", &s.invert_camera_y);
    flag("swap_sticks", &s.swap_sticks);
    flag("swap_triggers", &s.swap_triggers);
    number("mouse_sensitivity", &s.mouse_sensitivity, 1, 100);
    number("mouse_vertical", &s.mouse_vertical, 10, 200);
    number("mouse_deadzone", &s.mouse_deadzone, 0, 60);
    flag("mouse_invert_x", &s.mouse_invert_x);
    flag("mouse_invert_y", &s.mouse_invert_y);
    choice("input_mode", &s.input_mode, {"auto", "controller", "keyboard_mouse"});

    flag("audio", &s.audio);
    number("volume", &s.volume, 0, 100);
    number("deadzone_left", &s.deadzone_left, 0, 90);
    number("deadzone_right", &s.deadzone_right, 0, 90);
    real_f("stick_sensitivity", &s.stick_sensitivity, 0.25f, 2.0f);
    for (size_t i = 0; i < kBindings.size(); ++i) {
        take(std::string("bind.") + kBindings[i].id, &s.keys[i]);
    }
    flag("notifications", &s.notifications);
    flag("check_updates_notice", &s.check_updates_notice);
    flag("show_fps_overlay", &s.show_fps_overlay);
    take("tools_dir", &s.tools_dir);
    take("compiler", &s.compiler);
    flag("fetch_compiler", &s.fetch_compiler);
    take("last_profile", &s.last_profile);
    rest.erase("version");
    s.other = std::move(rest);
    return s;
}

KeyValues SettingsValues(const Settings& s) {
    KeyValues v = s.other;
    auto flag = [](bool b) { return std::string(b ? "true" : "false"); };
    auto fmtf = [](double d) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.2f", d);
        return std::string(buf);
    };
    const double rs = NormalizeRenderScale(s.render_scale);
    v["version"] = "2";
    v["gpu"] = s.gpu;
    v["scale"] = std::to_string(NativeSupersampleFactor(rs));
    {
        v["render_scale"] = NativeScaleText(rs);
    }
    v["auto_resolution"] = flag(s.auto_resolution);
    v["output_width"] = std::to_string(s.output_width);
    v["output_height"] = std::to_string(s.output_height);
    v["resolution_mode"] = s.resolution_mode;
    v["custom_internal_w"] = std::to_string(s.custom_internal_w);
    v["custom_internal_h"] = std::to_string(s.custom_internal_h);
    v["renderer_thread"] = flag(s.render_thread);
    v["target_textures"] = flag(s.target_textures);
    v["async_screens"] = flag(s.async_screens);
    v["lighting_fixup"] = s.lighting_fixup;

    v["layout"] = s.layout;
    v["aspect_ratio"] = s.aspect_ratio;
    v["custom_aspect_w"] = std::to_string(s.custom_aspect_w);
    v["custom_aspect_h"] = std::to_string(s.custom_aspect_h);
    v["display_mode"] = s.display_mode;
    v["vsync"] = flag(s.vsync);
    v["fullscreen"] = flag(s.display_mode != "windowed" || s.fullscreen);
    v["frame_limit"] = std::to_string(s.frame_limit);
    v["frame_pacing"] = s.frame_pacing;

    v["shadows"] = flag(s.shadows);
    v["aa_mode"] = s.aa_mode;
    v["sharpness"] = std::to_string(s.sharpness);
    v["aa_quality"] = std::to_string(s.aa_quality);
    v["scaling_filter"] = s.scaling_filter;
    v["mipmaps"] = flag(s.mipmaps);
    v["ps1_textures"] = std::to_string(s.ps1_textures);
    v["ps1_geometry"] = flag(s.ps1_geometry);
    v["post_processing"] = flag(s.post_processing);
    v["brightness"] = fmtf(s.brightness);
    v["contrast"] = fmtf(s.contrast);
    v["gamma"] = fmtf(s.gamma);
    for (const ColourControl& c : kColourControls) v[c.key] = std::to_string(s.colour.*c.value);
    v["vignette"] = std::to_string(s.vignette);
    v["graphics_preset"] = s.graphics_preset;
    for (const auto& [key, value] : s.game) v["game." + key] = value;
    for (int i = 0; i < 3; ++i) v["colour_preset" + std::to_string(i + 1)] = s.colour_presets[i];
    v["vulkan_device"] = s.vulkan_device;
    v["stats_full"] = flag(s.stats_full);
    for (const auto& [key, value] : s.pad) v["pad." + key] = value;
    v["invert_camera_x"] = flag(s.invert_camera_x);
    v["invert_camera_y"] = flag(s.invert_camera_y);
    v["swap_sticks"] = flag(s.swap_sticks);
    v["swap_triggers"] = flag(s.swap_triggers);
    v["mouse_sensitivity"] = std::to_string(s.mouse_sensitivity);
    v["mouse_vertical"] = std::to_string(s.mouse_vertical);
    v["mouse_deadzone"] = std::to_string(s.mouse_deadzone);
    v["mouse_invert_x"] = flag(s.mouse_invert_x);
    v["mouse_invert_y"] = flag(s.mouse_invert_y);
    v["input_mode"] = s.input_mode;

    v["audio"] = flag(s.audio);
    v["volume"] = std::to_string(s.volume);
    v["deadzone_left"] = std::to_string(s.deadzone_left);
    v["deadzone_right"] = std::to_string(s.deadzone_right);
    v["stick_sensitivity"] = fmtf(s.stick_sensitivity);
    for (size_t i = 0; i < kBindings.size(); ++i) {
        if (!s.keys[i].empty()) v[std::string("bind.") + kBindings[i].id] = s.keys[i];
    }
    v["notifications"] = flag(s.notifications);
    v["check_updates_notice"] = flag(s.check_updates_notice);
    v["show_fps_overlay"] = flag(s.show_fps_overlay);
    v["tools_dir"] = s.tools_dir;
    v["compiler"] = s.compiler;
    v["fetch_compiler"] = flag(s.fetch_compiler);
    v["last_profile"] = s.last_profile;
    return v;
}

void ApplyGraphicsPreset(Settings* s, const std::string& preset) {
    if (!s) return;
    if (preset == "low-end" || preset == "toaster") {
        // As Windows' Low-end mode: frames before looks. Toaster: an even 30.
        ApplyGraphicsPreset(s, "performance");
        s->graphics_preset = preset;
        s->render_scale = 1.0;
        s->ps1_textures = 0;
        for (const char* key : {"bloom", "motion_blur", "depth_of_field", "radial_blur", "haze", "antialiasing"}) {
            s->game[key] = "off";
        }
        s->game["fps"] = preset == "toaster" ? "30" : "60";
        return;
    }
    // Leaving a low-end preset puts those options back to the game's own.
    if (s->graphics_preset == "low-end" || s->graphics_preset == "toaster") {
        for (const char* key : {"bloom", "motion_blur", "depth_of_field", "radial_blur", "haze", "antialiasing", "fps"}) {
            s->game[key] = FindGameOption(key)->values[0];
        }
    }
    // Sharp picture: no glow, far blur or dither over it (what Heavenfall's own "sharp" defaults turn off).
    const auto sharp = [s](const char* antialiasing) {
        for (const char* key : {"bloom", "depth_of_field", "dither"}) s->game[key] = "off";
        s->game["antialiasing"] = antialiasing;
    };
    if (preset == "performance") {
        s->graphics_preset = "performance";
        s->resolution_mode = "scale";
        s->render_scale = 1.0;
        s->scale = 1;
        s->shadows = false;
        s->aa_mode = "none";
        s->aa_quality = 0;
        s->scaling_filter = "sharp-bilinear";
        s->mipmaps = false;
        s->post_processing = false;
        s->async_screens = true;
        s->target_textures = true;
        s->frame_pacing = "low-latency";
        sharp("off");
    } else if (preset == "quality") {
        s->graphics_preset = "quality";
        s->resolution_mode = "scale";
        s->render_scale = 3.0;
        s->scale = 3;
        s->shadows = true;
        s->aa_mode = "none";
        s->aa_quality = 1;
        s->scaling_filter = "sharp-bilinear";
        s->mipmaps = true;
        s->async_screens = true;
        s->target_textures = true;
        s->frame_pacing = "balanced";
        sharp("off");  // the game's own anti-aliasing pass costs frames at 3x
    } else if (preset == "ultra") {
        s->graphics_preset = "ultra";
        s->resolution_mode = "scale";
        s->render_scale = 4.5;  // (not the slider's end: 10x is for strong GPUs only)
        s->scale = 5;
        s->shadows = true;
        s->aa_mode = "none";  // CPU FXAA softens text/HUD and severely slows the window thread at 3x-4x
        s->aa_quality = 1;
        s->scaling_filter = "sharp-bilinear";
        s->mipmaps = true;
        s->async_screens = true;
        s->target_textures = true;
        s->frame_pacing = "balanced";
        sharp("on");
    } else {
        // "balanced" / "recommended"
        s->graphics_preset = "balanced";
        s->resolution_mode = "scale";
        s->render_scale = 1.0;
        s->scale = 1;
        s->shadows = true;
        s->aa_mode = "none";
        s->aa_quality = 1;
        s->scaling_filter = "sharp-bilinear";
        s->game["antialiasing"] = "on";
        s->mipmaps = true;
        s->post_processing = false;
        s->brightness = 0.0f;
        s->contrast = 1.0f;
        s->gamma = 1.0f;
        s->async_screens = true;
        s->target_textures = true;
        s->frame_pacing = "balanced";
    }
}

bool LoadSettings(const std::filesystem::path& file, Settings* out, std::vector<std::string>* warnings) {
    KeyValues values;
    std::string error;
    if (!ReadKv(file, &values, &error)) {
        if (warnings) warnings->push_back(error);
        *out = {};
        return false;
    }
    *out = ParseSettings(values, warnings);
    return true;
}

bool SaveSettings(const std::filesystem::path& file, const Settings& settings, std::string* error) {
    return WriteKv(file, SettingsValues(settings), error);
}

std::vector<std::string> DuplicateBindings(const std::array<std::string, kBindings.size()>& effective) {
    std::map<std::string, size_t> owner;
    std::vector<std::string> out;
    for (size_t i = 0; i < kBindings.size(); ++i) {
        for (size_t at = 0; at <= effective[i].size();) {
            const size_t bar = std::min(effective[i].find('|', at), effective[i].size());
            std::string key = effective[i].substr(at, bar - at);
            at = bar + 1;
            const auto first = key.find_first_not_of(' ');
            if (first == std::string::npos) continue;
            key.erase(0, first);
            key.erase(key.find_last_not_of(' ') + 1);
            std::string lower = key;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
            if (key.empty()) continue;
            const auto [it, fresh] = owner.emplace(lower, i);
            if (!fresh && it->second != i) {
                out.push_back(std::string(kBindings[it->second].label) + " and " + kBindings[i].label +
                              " both use " + key);
            }
        }
    }
    return out;
}

}  // namespace linux_port
