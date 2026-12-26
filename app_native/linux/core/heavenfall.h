// Native Linux Heavenfall Mod Beta manager, HFPS patch header parser,
// config persistence ($XDG_CONFIG_HOME/.../heavenfall.ini), load_order.txt backup/restore,
// and native Python core builder command generation.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace linux_port {

inline constexpr const char* kHeavenfallModName = "HeavenfallBeta";
inline constexpr const char* kHeavenfallConfigFile = "heavenfall.ini";

struct HfPatchInfo {
    bool valid = false;
    uint32_t format_version = 0;  // 1..5
    std::string mod_name;
    std::string mod_version;
    std::string region;           // USA, EUR, USA-XX, EUR-XX
    std::string variant;          // Base, HUD50..HUD90, TwoScreens
    std::string base_name;        // populated for format 5 delta patches
    uint64_t file_size = 0;
    std::filesystem::path path;
    std::string error;
};

struct HeavenfallStatus {
    bool source_found = false;       // core/app/cli.py present (dir or zip)
    bool source_is_zip = false;
    bool patches_found = false;      // .hfpatch files present
    bool mod_installed = false;      // <user>/load/mods/HeavenfallBeta/ exists with romfs/ or exefs/
    bool mod_enabled_in_order = false;
    bool has_code_mod = false;       // exefs/code.bin or exheader.bin present in installed mod
    bool has_backup = false;         // load_order.txt.heavenfall.bak exists
    std::string version;
    std::string detected_region;
    std::vector<HfPatchInfo> patches;
    std::filesystem::path source_path;
    std::filesystem::path installed_dir;
    std::string summary;
    std::string error;
};

struct HeavenfallConfig {
    bool enabled = false;
    bool single_screen = true;       // Heavenfall Single Screen Mode (top screen layout + MH4U_SINGLE_SCREEN)
    std::string hud_scale = "70";    // 50, 60, 70, 80, 90, 100
    std::string source_path;         // path to extracted Heavenfall dir or 4u-heavenfall-mod-beta-main.zip
    std::string rom_path;            // optional decrypted .3ds/.cci/.cxi for building custom mod
    std::string update_rom_path;     // optional MH4U Update v1.1 .cia for rebuilding mh4u_code_native.so
    std::string xx_rom_path;         // optional MH XX decrypted dump for Layered Gear/Jukebox XX

    // Core module toggles (matching core/app/cli.py)
    bool layered_equipment = true;
    bool layered_by_rank = true;
    bool rare_exchange = true;
    bool quality_of_life = true;
    bool quest_stars = true;
    bool scene_skip = false;
    bool jukebox = true;
    bool jukebox_xx = false;
    bool battle_music = true;
    bool skip_intro = false;

    // QoL & Controls
    bool lock_on = true;             // L-button lock-on without touchscreen
    bool hold_a = true;              // Hold A to keep gathering
    bool fast_text = true;
    bool box_equipment = true;
    bool damage_numbers = true;
    int camera_speed = 0;            // 0 = default, or positive cap
    std::string camera_distance = "default"; // default, close, far, etc.
    std::string button_icons = "default";    // default, xbox, ps, etc.

    // Built-in Cheats
    bool cheats_enabled = false;
    bool cheat_no_bloom_dof = false;
    std::string cheat_fps = "default";       // default, 30, 60
    int cheat_fov = 50;                      // 50 = game default
    bool cheat_net_fix = false;
    std::string cheat_aspect_ratio = "default";
    bool cheat_raw_unbloat = false;
};

// Loads/saves $XDG_CONFIG_HOME/mh4u-linux-unofficial/heavenfall.ini
bool LoadHeavenfallConfig(const std::filesystem::path& file, HeavenfallConfig* out,
                          std::vector<std::string>* warnings = nullptr);
bool SaveHeavenfallConfig(const std::filesystem::path& file, const HeavenfallConfig& cfg,
                          std::string* error = nullptr);

// Parses an HFPS (.hfpatch) binary header (format 1..5). Never reads/copies game bytes.
HfPatchInfo ParseHfPatchHeader(const uint8_t* data, size_t size, const std::filesystem::path& path = {});
HfPatchInfo InspectHfPatchFile(const std::filesystem::path& file);

// Detects Heavenfall source, .hfpatch files, and installed mod state for a given user folder.
HeavenfallStatus DetectHeavenfall(const HeavenfallConfig& cfg,
                                  const std::filesystem::path& user_dir);

// Builds the exact native Python CLI arguments for `python3 -m core ... --port`.
std::vector<std::string> BuildHeavenfallCliArgs(const HeavenfallConfig& cfg,
                                                const std::filesystem::path& rom_path,
                                                const std::filesystem::path& out_mod_dir);

// Safely enables/disables HeavenfallBeta in <user>/load/mods/load_order.txt with .bak backup.
bool SetHeavenfallInLoadOrder(const std::filesystem::path& user_dir, bool enable, std::string* error = nullptr);
bool RestoreLoadOrderBackup(const std::filesystem::path& user_dir, std::string* error = nullptr);

// Applies/clears runtime environment & checks compatibility for launching MH4U with Heavenfall.
void ApplyHeavenfallRuntimeEnv(const HeavenfallConfig& cfg, bool mod_active);

}  // namespace linux_port
