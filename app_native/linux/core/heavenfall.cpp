#include "core/heavenfall.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "core/file_ops.h"
#include "core/kv_file.h"

namespace linux_port {
namespace fs = std::filesystem;

namespace {

uint32_t ReadLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

std::string ReadFixedCString(const uint8_t* p, size_t cap) {
    size_t n = 0;
    while (n < cap && p[n] != '\0') ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

void ClassifyPatchName(const std::string& filename, HfPatchInfo* info) {
    if (filename.find("EUR-XX") != std::string::npos) info->region = "EUR-XX";
    else if (filename.find("USA-XX") != std::string::npos) info->region = "USA-XX";
    else if (filename.find("EUR") != std::string::npos) info->region = "EUR";
    else if (filename.find("USA") != std::string::npos) info->region = "USA";
    else info->region = "Unknown";

    if (filename.find("TwoScreens") != std::string::npos) info->variant = "TwoScreens";
    else if (filename.find("HUD50") != std::string::npos) info->variant = "HUD50";
    else if (filename.find("HUD60") != std::string::npos) info->variant = "HUD60";
    else if (filename.find("HUD70") != std::string::npos) info->variant = "HUD70";
    else if (filename.find("HUD80") != std::string::npos) info->variant = "HUD80";
    else if (filename.find("HUD90") != std::string::npos) info->variant = "HUD90";
    else info->variant = "Base";
}

bool HasZipExtension(const fs::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".zip";
}

std::string Trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::vector<std::string> ReadLines(const fs::path& file) {
    std::vector<std::string> out;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) out.push_back(line);
    return out;
}

bool CheckModEnabledInOrder(const fs::path& order_file) {
    std::error_code ec;
    if (!fs::is_regular_file(order_file, ec)) return false;
    for (const std::string& raw : ReadLines(order_file)) {
        const std::string t = Trim(raw);
        if (t == kHeavenfallModName) return true;
        if (t == std::string("# off: ") + kHeavenfallModName) return false;
    }
    return false;
}

bool FileExists(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

bool DirExists(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

}  // namespace

HfPatchInfo ParseHfPatchHeader(const uint8_t* data, size_t size, const fs::path& path) {
    HfPatchInfo info;
    info.path = path;
    info.file_size = size;
    if (!data || size < 0x80) {
        info.error = "file too small for HFPS header (< 128 bytes)";
        return info;
    }
    if (std::memcmp(data, "HFPS", 4) != 0) {
        info.error = "invalid magic (expected HFPS)";
        return info;
    }
    info.format_version = ReadLE32(data + 4);
    if (info.format_version < 1 || info.format_version > 5) {
        info.error = "unsupported HFPS format version: " + std::to_string(info.format_version);
        return info;
    }
    info.mod_name = ReadFixedCString(data + 0x40, 16);
    info.mod_version = ReadFixedCString(data + 0x50, 16);
    if (info.format_version == 5 && size >= 0x1A0) {
        info.base_name = ReadFixedCString(data + 0x160, 0x40);
    }
    ClassifyPatchName(path.filename().string(), &info);
    info.valid = true;
    return info;
}

HfPatchInfo InspectHfPatchFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        HfPatchInfo info;
        info.path = file;
        info.error = "cannot open file";
        return info;
    }
    std::vector<uint8_t> buf(0x1A0, 0);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    const size_t got = static_cast<size_t>(in.gcount());
    std::error_code ec;
    const uint64_t fsz = fs::file_size(file, ec);
    HfPatchInfo info = ParseHfPatchHeader(buf.data(), got, file);
    info.file_size = fsz;
    return info;
}

bool LoadHeavenfallConfig(const fs::path& file, HeavenfallConfig* out, std::vector<std::string>* warnings) {
    KeyValues kv;
    std::string err;
    *out = {};
    if (!ReadKv(file, &kv, &err)) {
        if (warnings && !err.empty()) warnings->push_back(err);
        return false;
    }
    auto flag = [&](const char* k, bool* dst) {
        auto it = kv.find(k);
        if (it == kv.end()) return;
        *dst = (it->second == "true" || it->second == "1" || it->second == "on");
    };
    auto str = [&](const char* k, std::string* dst) {
        auto it = kv.find(k);
        if (it != kv.end()) *dst = it->second;
    };
    auto num = [&](const char* k, int* dst, int lo, int hi) {
        auto it = kv.find(k);
        if (it == kv.end()) return;
        int n = 0;
        auto [end, ec] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), n);
        if (ec == std::errc() && end == it->second.data() + it->second.size()) {
            *dst = std::clamp(n, lo, hi);
        } else if (warnings) {
            warnings->push_back(std::string("heavenfall: invalid ") + k + " = " + it->second);
        }
    };

    flag("enabled", &out->enabled);
    // single_screen is not read: the Linux port is single screen only, so Heavenfall is always built with it.
    str("hud_scale", &out->hud_scale);
    if (out->hud_scale != "50" && out->hud_scale != "60" && out->hud_scale != "70" &&
        out->hud_scale != "80" && out->hud_scale != "90" && out->hud_scale != "100") {
        out->hud_scale = "70";
    }
    str("source_path", &out->source_path);
    str("rom_path", &out->rom_path);
    str("update_rom_path", &out->update_rom_path);
    str("xx_rom_path", &out->xx_rom_path);

    flag("layered_equipment", &out->layered_equipment);
    flag("layered_by_rank", &out->layered_by_rank);
    flag("rare_exchange", &out->rare_exchange);
    flag("quality_of_life", &out->quality_of_life);
    flag("quest_stars", &out->quest_stars);
    flag("scene_skip", &out->scene_skip);
    flag("jukebox", &out->jukebox);
    flag("jukebox_xx", &out->jukebox_xx);
    flag("battle_music", &out->battle_music);
    flag("skip_intro", &out->skip_intro);

    flag("lock_on", &out->lock_on);
    flag("hold_a", &out->hold_a);
    flag("fast_text", &out->fast_text);
    flag("box_equipment", &out->box_equipment);
    flag("damage_numbers", &out->damage_numbers);
    num("camera_speed", &out->camera_speed, 0, 20);
    str("camera_distance", &out->camera_distance);
    str("button_icons", &out->button_icons);

    flag("cheats_enabled", &out->cheats_enabled);
    flag("cheat_no_bloom_dof", &out->cheat_no_bloom_dof);
    str("cheat_fps", &out->cheat_fps);
    num("cheat_fov", &out->cheat_fov, 30, 120);
    flag("cheat_net_fix", &out->cheat_net_fix);
    str("cheat_aspect_ratio", &out->cheat_aspect_ratio);
    flag("cheat_raw_unbloat", &out->cheat_raw_unbloat);
    return true;
}

bool SaveHeavenfallConfig(const fs::path& file, const HeavenfallConfig& c, std::string* error) {
    auto flag = [](bool b) { return std::string(b ? "true" : "false"); };
    KeyValues kv = {
        {"version", "1"},
        {"enabled", flag(c.enabled)},
        {"single_screen", flag(c.single_screen)},
        {"hud_scale", c.hud_scale},
        {"source_path", c.source_path},
        {"rom_path", c.rom_path},
        {"update_rom_path", c.update_rom_path},
        {"xx_rom_path", c.xx_rom_path},
        {"layered_equipment", flag(c.layered_equipment)},
        {"layered_by_rank", flag(c.layered_by_rank)},
        {"rare_exchange", flag(c.rare_exchange)},
        {"quality_of_life", flag(c.quality_of_life)},
        {"quest_stars", flag(c.quest_stars)},
        {"scene_skip", flag(c.scene_skip)},
        {"jukebox", flag(c.jukebox)},
        {"jukebox_xx", flag(c.jukebox_xx)},
        {"battle_music", flag(c.battle_music)},
        {"skip_intro", flag(c.skip_intro)},
        {"lock_on", flag(c.lock_on)},
        {"hold_a", flag(c.hold_a)},
        {"fast_text", flag(c.fast_text)},
        {"box_equipment", flag(c.box_equipment)},
        {"damage_numbers", flag(c.damage_numbers)},
        {"camera_speed", std::to_string(c.camera_speed)},
        {"camera_distance", c.camera_distance},
        {"button_icons", c.button_icons},
        {"cheats_enabled", flag(c.cheats_enabled)},
        {"cheat_no_bloom_dof", flag(c.cheat_no_bloom_dof)},
        {"cheat_fps", c.cheat_fps},
        {"cheat_fov", std::to_string(c.cheat_fov)},
        {"cheat_net_fix", flag(c.cheat_net_fix)},
        {"cheat_aspect_ratio", c.cheat_aspect_ratio},
        {"cheat_raw_unbloat", flag(c.cheat_raw_unbloat)},
    };
    return WriteKv(file, kv, error);
}

HeavenfallStatus DetectHeavenfall(const HeavenfallConfig& cfg, const fs::path& user_dir) {
    HeavenfallStatus st;
    const fs::path mods_dir = user_dir / "load" / "mods";
    st.installed_dir = mods_dir / kHeavenfallModName;
    const fs::path order_file = mods_dir / "load_order.txt";
    const fs::path backup_file = mods_dir / "load_order.txt.heavenfall.bak";

    st.has_backup = FileExists(backup_file);
    st.mod_enabled_in_order = CheckModEnabledInOrder(order_file);

    if (DirExists(st.installed_dir)) {
        const bool has_romfs = DirExists(st.installed_dir / "romfs") || DirExists(st.installed_dir / "romfs_ext");
        const bool has_code = FileExists(st.installed_dir / "exefs" / "code.bin") ||
                              FileExists(st.installed_dir / "code.bin") ||
                              FileExists(st.installed_dir / "exheader.bin");
        st.has_code_mod = has_code;
        st.mod_installed = has_romfs || has_code;
    }

    if (!cfg.source_path.empty()) {
        const fs::path src = cfg.source_path;
        std::error_code ec;
        if (FileExists(src) && HasZipExtension(src)) {
            st.source_found = true;
            st.source_is_zip = true;
            st.source_path = src;
            st.summary = "Heavenfall archive detected: " + src.filename().string();
        } else if (DirExists(src)) {
            st.source_path = src;
            if (FileExists(src / "core" / "app" / "cli.py")) {
                st.source_found = true;
            }
            for (const char* sub : {"android", "console"}) {
                const fs::path pdir = src / sub;
                if (!DirExists(pdir)) continue;
                for (fs::directory_iterator it(pdir, ec), end; !ec && it != end; it.increment(ec)) {
                    if (it->path().extension() == ".hfpatch") {
                        HfPatchInfo pi = InspectHfPatchFile(it->path());
                        if (pi.valid) {
                            if (st.version.empty() && !pi.mod_version.empty()) st.version = pi.mod_version;
                            st.patches.push_back(std::move(pi));
                        }
                    }
                }
            }
            st.patches_found = !st.patches.empty();
            if (st.source_found) {
                st.summary = "Heavenfall source ready (" + std::to_string(st.patches.size()) + " patch files found)";
            } else if (st.patches_found) {
                st.summary = std::to_string(st.patches.size()) + " .hfpatch files found (no Python core)";
            } else {
                st.error = "No Heavenfall core/app/cli.py or .hfpatch files in: " + src.string();
            }
        } else {
            st.error = "Heavenfall source path not found: " + src.string();
        }
    }

    if (st.summary.empty()) {
        if (st.mod_installed) {
            st.summary = st.mod_enabled_in_order ? "Heavenfall mod installed & active in load_order.txt"
                                                 : "Heavenfall mod installed (currently disabled)";
        } else {
            st.summary = "Heavenfall not yet installed. Select your Heavenfall folder or ZIP archive.";
        }
    }
    return st;
}

std::vector<std::string> BuildHeavenfallCliArgs(const HeavenfallConfig& c,
                                                const fs::path& rom_path,
                                                const fs::path& out_mod_dir) {
    std::vector<std::string> a = {
        "-m", "core",
        "--rom", rom_path.string(),
        "--out", out_mod_dir.string(),
        "--port",
    };
    // --port refuses to run without --code: the 1.1 update whose executable the recompiled game runs.
    if (!c.update_rom_path.empty()) {
        a.insert(a.end(), {"--code", c.update_rom_path});
    }
    if (!c.xx_rom_path.empty()) {
        a.insert(a.end(), {"--xx-rom", c.xx_rom_path});
    }
    auto bflag = [&](bool val, const char* name) {
        a.emplace_back(val ? std::string("--") + name : std::string("--no-") + name);
    };
    bflag(c.single_screen, "single-screen");
    bflag(c.layered_equipment, "layered-equipment");
    bflag(c.layered_by_rank, "layered-by-rank");
    bflag(c.rare_exchange, "rare-exchange");
    bflag(c.quality_of_life, "quality-of-life");
    bflag(c.quest_stars, "quest-stars");
    bflag(c.scene_skip, "scene-skip");
    bflag(c.jukebox, "jukebox");
    bflag(c.jukebox_xx, "jukebox-xx");
    bflag(c.battle_music, "battle-music");
    bflag(c.skip_intro, "skip-intro");
    bflag(c.lock_on, "lock-on");
    bflag(c.hold_a, "hold-a");
    bflag(c.fast_text, "fast-text");
    bflag(c.box_equipment, "box-equipment");
    bflag(c.damage_numbers, "damage-numbers");
    if (c.camera_speed > 0) a.insert(a.end(), {"--camera-speed", std::to_string(c.camera_speed)});
    if (!c.camera_distance.empty() && c.camera_distance != "default") {
        a.insert(a.end(), {"--camera-distance", c.camera_distance});
    }
    if (!c.button_icons.empty() && c.button_icons != "default") {
        a.insert(a.end(), {"--button-icons", c.button_icons});
    }
    if (!c.hud_scale.empty() && c.hud_scale != "100") {
        a.insert(a.end(), {"--hud-scale", c.hud_scale});
    }
    bflag(c.cheats_enabled, "cheats-enabled");
    if (c.cheats_enabled) {
        bflag(c.cheat_no_bloom_dof, "cheat-no-bloom-dof");
        if (!c.cheat_fps.empty() && c.cheat_fps != "default") {
            a.insert(a.end(), {"--cheat-fps", c.cheat_fps});
        }
        if (c.cheat_fov != 50) a.insert(a.end(), {"--cheat-fov", std::to_string(c.cheat_fov)});
        bflag(c.cheat_net_fix, "cheat-net-fix");
        if (!c.cheat_aspect_ratio.empty() && c.cheat_aspect_ratio != "default") {
            a.insert(a.end(), {"--cheat-aspect-ratio", c.cheat_aspect_ratio});
        }
        bflag(c.cheat_raw_unbloat, "cheat-raw-unbloat");
    }
    return a;
}

bool SetHeavenfallInLoadOrder(const fs::path& user_dir, bool enable, std::string* error) {
    const fs::path mods_dir = user_dir / "load" / "mods";
    std::error_code ec;
    fs::create_directories(mods_dir, ec);
    if (ec) {
        if (error) *error = "cannot create mods directory: " + ec.message();
        return false;
    }
    const fs::path order_file = mods_dir / "load_order.txt";
    const fs::path backup_file = mods_dir / "load_order.txt.heavenfall.bak";

    // Create one-time safety backup before modifying an existing load_order.txt.
    if (FileExists(order_file) && !FileExists(backup_file)) {
        if (!CopyFileDurable(order_file, backup_file, error)) return false;  // (no backup, no change)
    }

    std::vector<std::string> out_lines;
    bool found = false;
    const std::string entry = enable ? std::string(kHeavenfallModName) : std::string("# off: ") + kHeavenfallModName;
    if (FileExists(order_file)) {
        if (!std::ifstream(order_file)) {  // (read as empty it would be overwritten)
            if (error) *error = "cannot read " + order_file.string();
            return false;
        }
        for (const std::string& raw : ReadLines(order_file)) {
            const std::string t = Trim(raw);
            if (t == kHeavenfallModName || t == std::string("# off: ") + kHeavenfallModName) {
                if (!found) {
                    out_lines.push_back(entry);
                    found = true;
                }
            } else {
                out_lines.push_back(raw);
            }
        }
    } else {
        out_lines.push_back("# Managed by MH4U Linux Port (Heavenfall integration)");
    }
    if (!found) out_lines.push_back(entry);

    std::string text;
    for (const std::string& l : out_lines) text += l + '\n';
    return WriteFileDurable(order_file, text, error);
}

bool RestoreLoadOrderBackup(const fs::path& user_dir, std::string* error) {
    const fs::path mods_dir = user_dir / "load" / "mods";
    const fs::path order_file = mods_dir / "load_order.txt";
    const fs::path backup_file = mods_dir / "load_order.txt.heavenfall.bak";
    if (!FileExists(backup_file)) {
        if (error) *error = "no load_order.txt backup found";
        return false;
    }
    return CopyFileDurable(backup_file, order_file, error);
}

void ApplyHeavenfallRuntimeEnv(const HeavenfallConfig& cfg, bool mod_active) {
    (void)cfg;
    // Heavenfall's code mod moves the touch-screen menus itself. The port's own single screen (onescreen.cpp) must be
    // off then, or every menu is moved twice. "off" (not unset) also overrides single_screen in mh4u.ini. Without the
    // mod the port's single screen is used, so the menus stay reachable: the touch screen is never shown.
    setenv("MH4U_SINGLE_SCREEN", mod_active ? "off" : "1", 1);
}

}  // namespace linux_port
