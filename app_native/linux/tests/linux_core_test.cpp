// Unit tests for app_native/linux/core, graphics_config, graphics_pipeline, and linux_layout.
#include <SDL3/SDL.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "core/installation.h"
#include "core/preparation.h"
#include "core/game_options.h"
#include "core/game_source.h"
#include "core/saves.h"
#include "input.h"
#include "core/graphics_config.h"
#include "core/heavenfall.h"
#include "core/heavenfall_install.h"
#include "core/kv_file.h"
#include "core/launch.h"
#include "core/preparation.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "graphics_pipeline.h"
#include "linux_events.h"
#include "linux_layout.h"
#include "linux_paths.h"
#include "vignette.h"

namespace {

namespace fs = std::filesystem;
int g_failed = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << "\n";
        ++g_failed;
    }
}

void Write(const fs::path& file, const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string FakeElf() {
    std::string b(64, '\0');
    b[0] = 0x7f, b[1] = 'E', b[2] = 'L', b[3] = 'F';
    b[4] = 2, b[5] = 1, b[16] = 3, b[18] = 62;
    return b;
}

void TestGraphicsConfig() {
    Check(linux_port::NormalizeRenderScale(0.2) == 1.0, "old sub-1x scales clamp to 1x");
    Check(linux_port::NormalizeRenderScale(12.0) == 10.0, "render scale clamps high to 10x");
    Check(linux_port::NormalizeRenderScale(1.30) == 1.25, "render scale snaps to eighths");
    Check(linux_port::NormalizeRenderScale(std::numeric_limits<double>::quiet_NaN()) == 1.0, "render scale handles NaN");
    Check(linux_port::PercentToScale(0) == 1.0 && linux_port::PercentToScale(11) == 2.0 &&
              linux_port::PercentToScale(22) == 3.0 && linux_port::PercentToScale(100) == 10.0,
          "slider percent maps to 1x, 2x, 3x, 10x");
    Check(linux_port::ScaleToPercent(3.0) == 22, "3x shows as 22%");
    for (double s = 1.0; s <= 10.0; s += 0.125) {
        Check(linux_port::PercentToScale(linux_port::ScaleToPercent(s)) == s, "every step survives the slider");
    }
    Check(linux_port::NativeScaleText(2.5) == "2.5" && linux_port::NativeScaleText(3.625) == "3.625",
          "fractional scale reaches the renderer");

    const auto r30 = linux_port::ComputeInternalResolution(400, 240, 3.0);
    Check(r30.width == 1200 && r30.height == 720, "3.0x of 400x240 is 1200x720");
    const auto r45 = linux_port::ComputeInternalResolution(400, 240, 4.5);
    Check(r45.width == 1800 && r45.height == 1080, "4.5x of 400x240 is 1800x1080");

    const auto rclamp = linux_port::ComputeInternalResolution(400, 240, 4.0, 512);
    Check(rclamp.clamped && rclamp.width <= 512 && rclamp.height <= 512, "max texture dim clamping");

    Check(linux_port::EvaluateScaleImpact(1.0).high_gpu_load == false, "1.0x has no high load warning");
    Check(linux_port::EvaluateScaleImpact(2.0).high_gpu_load == true, "2.0x warns high GPU load");
    Check(linux_port::EvaluateScaleImpact(3.5).high_memory == true, "3.5x warns high memory");

    Check(linux_port::FrameLimitIntervalNs(0) == 0, "unlimited frame limiter");
    Check(linux_port::FrameLimitIntervalNs(60) > 16000000ULL && linux_port::FrameLimitIntervalNs(60) < 17000000ULL,
          "60 fps frame limiter interval");
}

void TestGraphicsPipeline() {
    // Build a 16x16 hard black/white vertical edge test image.
    constexpr int W = 16, H = 16;
    std::vector<uint8_t> img(W * H * 4, 255);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const uint8_t v = (x < y) ? 20 : 230;
            const size_t i = (static_cast<size_t>(y) * W + x) * 4;
            img[i + 0] = img[i + 1] = img[i + 2] = v;
            img[i + 3] = 255;
        }
    }

    // FXAA must modify diagonal edge pixels while leaving flat corners untouched.
    std::vector<uint8_t> fxaa = img;
    std::vector<uint8_t> scratch;
    linux_port::ApplyFxaaRgba(fxaa, W, H, 1, scratch);
    int changed = 0;
    for (size_t i = 0; i < img.size(); i += 4) {
        if (fxaa[i] != img[i]) ++changed;
    }
    Check(changed > 0, "FXAA actually smooths high-contrast diagonal edge pixels");
    Check(fxaa[0] == img[0], "FXAA preserves flat regions");

    // Color grading LUT must brighten when brightness > 0.
    std::vector<uint8_t> graded = img;
    linux_port::ApplyColorGradeRgba(graded, 0.2f, 1.0f, 1.0f);
    Check(graded[0] > img[0], "color grade brightness increases pixel value");

    // Resampling filters produce exact target dimensions and valid output.
    for (const char* filter : {"nearest", "linear", "sharp-bilinear", "lanczos"}) {
        std::vector<uint8_t> dst(32 * 24 * 4, 0);
        linux_port::ResampleRgba(img.data(), W, H, dst.data(), 32, 24, filter);
        Check(dst[3] == 255 && dst[32 * 24 * 4 - 1] == 255, std::string("resample alpha valid: ") + filter);
    }
}

void TestLayouts() {
    const auto orig = linux_port::Fit(1280, 720, 400, linux_port::ScreenMode::Stacked, "original");
    Check(orig.viewport.x > 0.0f && orig.top.w > 0.0f && orig.bottom.y > orig.top.y, "original aspect letterbox/pillarbox");

    const auto stretch = linux_port::Fit(1280, 720, 400, linux_port::ScreenMode::Stacked, "stretch");
    Check(std::fabs(stretch.viewport.w - 1280.0f) < 1.0f && std::fabs(stretch.viewport.h - 720.0f) < 1.0f,
          "stretch fills entire output");

    const auto ar169 = linux_port::Fit(1280, 1024, 400, linux_port::ScreenMode::Side, "16:9");
    Check(std::fabs(ar169.viewport.w / ar169.viewport.h - 16.0f / 9.0f) < 0.02f, "16:9 viewport aspect exact");

    const auto ar43 = linux_port::Fit(1920, 1080, 400, linux_port::ScreenMode::Side, "4:3");
    Check(std::fabs(ar43.viewport.w / ar43.viewport.h - 4.0f / 3.0f) < 0.02f, "4:3 viewport aspect exact");

    const auto custom = linux_port::Fit(1000, 1000, 400, linux_port::ScreenMode::Stacked, "custom", 2, 1);
    Check(std::fabs(custom.viewport.w / custom.viewport.h - 2.0f) < 0.02f, "custom 2:1 aspect exact");

    const auto touch = linux_port::TouchAt(orig, orig.bottom.x + orig.bottom.w * 0.5f,
                                           orig.bottom.y + orig.bottom.h * 0.5f, false);
    Check(touch.has_value() && touch->x >= 158 && touch->x <= 162 && touch->y >= 118 && touch->y <= 122,
          "touch coordinate maps center of bottom screen");
}

void TestSettingsAndLaunch(const fs::path& tmp) {
    // Legacy v1 migration: scale=2 migrates to render_scale=2.0
    std::vector<std::string> warnings;
    const auto migrated = linux_port::ParseSettings({{"scale", "2"}, {"vsync", "false"}, {"unknown_k", "v"}}, &warnings);
    Check(std::fabs(migrated.render_scale - 2.0) < 1e-6, "legacy scale migrates to render_scale");
    Check(!migrated.vsync, "legacy vsync preserved");
    Check(migrated.other.count("unknown_k") == 1, "unknown keys preserved");

    // Round-trip v2 settings
    linux_port::Settings s;
    s.render_scale = 2.5;
    s.shadows = false;
    s.aa_mode = "fxaa";
    s.aa_quality = 2;
    s.scaling_filter = "lanczos";
    s.aspect_ratio = "16:9";
    s.display_mode = "borderless";
    s.frame_limit = 60;
    s.post_processing = true;
    s.brightness = 0.1f;
    s.contrast = 1.2f;
    s.gamma = 1.1f;
    const fs::path ini = tmp / "settings.ini";
    std::string err;
    Check(linux_port::SaveSettings(ini, s, &err), "save settings");
    linux_port::Settings loaded;
    warnings.clear();
    Check(linux_port::LoadSettings(ini, &loaded, &warnings), "load settings");
    Check(std::fabs(loaded.render_scale - 2.5) < 1e-6, "round-trip render_scale");
    Check(!loaded.shadows, "round-trip shadows");
    Check(loaded.aa_mode == "fxaa" && loaded.aa_quality == 2, "round-trip fxaa");
    Check(loaded.scaling_filter == "lanczos", "round-trip scaling_filter");
    Check(loaded.aspect_ratio == "16:9", "round-trip aspect_ratio");
    Check(loaded.display_mode == "borderless", "round-trip display_mode");
    Check(loaded.frame_limit == 60, "round-trip frame_limit");
    Check(loaded.post_processing && std::fabs(loaded.brightness - 0.1f) < 0.01f, "round-trip post_processing");

    // Presets
    linux_port::ApplyGraphicsPreset(&loaded, "performance");
    Check(!loaded.shadows && loaded.render_scale == 1.0, "performance preset lowers scale and disables shadows");
    linux_port::ApplyGraphicsPreset(&loaded, "ultra");
    Check(loaded.shadows && loaded.render_scale == 4.5 && loaded.aa_mode == "none" &&
              loaded.scaling_filter == "sharp-bilinear",
          "ultra preset uses sharp 4x without blurry CPU FXAA");

    // LaunchArgs forwards real renderer flags
    const fs::path game = tmp / "game";
    Write(game / "exheader.bin", "exh");
    Write(game / "code.bin", "code");
    const fs::path lib = tmp / "libcode.so";
    Write(lib, FakeElf());
    linux_port::Profile p;
    p.game_dir = game;
    p.code_lib = lib;
    s.shadows = false;
    s.mipmaps = false;
    s.render_scale = 2.5;
    const auto args = linux_port::LaunchArgs(p, s, tmp / "user", true, &err);
    auto has_pair = [&](const std::string& flag, const std::string& val) {
        for (size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == flag && args[i + 1] == val) return true;
        }
        return false;
    };
    Check(has_pair("--scale", "2.5"), "LaunchArgs passes 2.5 as it is");
    Check(has_pair("--shadows", "off"), "LaunchArgs passes --shadows off");
    Check(has_pair("--mipmaps", "off"), "LaunchArgs passes --mipmaps off");
    Check(has_pair("--target-textures", "on"), "LaunchArgs passes --target-textures on");
}

void TestProfiles(const fs::path& tmp) {
    const fs::path profiles_dir = tmp / "profiles";
    const fs::path game = tmp / "g2";
    Write(game / "exheader.bin", "exh");
    Write(game / "code.bin", "code");
    const fs::path lib = tmp / "lib2.so";
    Write(lib, FakeElf());

    std::string id, err;
    Check(linux_port::AddExistingProfile(profiles_dir, "MH4U USA", game, lib, &id, &err), "AddExistingProfile");
    auto list = linux_port::ListProfiles(profiles_dir);
    Check(list.size() == 1 && list[0].name == "MH4U USA" && list[0].problem.empty(), "ListProfiles valid");

    list[0].region = "USA";
    list[0].favorite = true;
    list[0].description = "Guild Hall hunt";
    Check(linux_port::WriteProfile(profiles_dir / id, list[0], &err), "WriteProfile metadata");
    Check(linux_port::RecordProfileSession(profiles_dir, id, 3725, &err), "RecordProfileSession");
    list = linux_port::ListProfiles(profiles_dir);
    Check(list[0].region == "USA" && list[0].favorite && list[0].playtime_seconds == 3725, "metadata persisted");
    Check(!list[0].last_played.empty(), "last_played recorded");
    Check(linux_port::FormatPlaytime(3725) == "1h 2m", "FormatPlaytime");

    Check(linux_port::RemoveProfile(profiles_dir, id, &err), "RemoveProfile");
    Check(linux_port::ListProfiles(profiles_dir).empty(), "profile removed");
}

void TestHeavenfall(const fs::path& tmp) {
    // 1. HFPS binary header parser (format 5 delta patch)
    std::vector<uint8_t> hdr(0x1A0, 0);
    std::memcpy(hdr.data(), "HFPS", 4);
    hdr[4] = 5;  // format version 5
    std::memcpy(hdr.data() + 0x40, "HeavenfallBeta", 14);
    std::memcpy(hdr.data() + 0x50, "0.5.0", 5);
    std::memcpy(hdr.data() + 0x160, "HeavenfallBeta-android-USA.hfpatch", 34);
    const auto parsed = linux_port::ParseHfPatchHeader(hdr.data(), hdr.size(),
                                                       "HeavenfallBeta-android-USA-HUD80.hfpatch");
    Check(parsed.valid && parsed.format_version == 5, "HFPS v5 header valid");
    Check(parsed.mod_name == "HeavenfallBeta" && parsed.mod_version == "0.5.0", "HFPS name/version parsed");
    Check(parsed.region == "USA" && parsed.variant == "HUD80", "HFPS region/variant parsed");
    Check(parsed.base_name == "HeavenfallBeta-android-USA.hfpatch", "HFPS v5 base_name parsed");

    const uint8_t bad_magic[0x80] = {};
    Check(!linux_port::ParseHfPatchHeader(bad_magic, sizeof bad_magic).valid, "rejects invalid HFPS magic");

    // 2. Heavenfall config round-trip & CLI arg generation
    linux_port::HeavenfallConfig hf;
    hf.enabled = true;
    // Regression: with Heavenfall's code mod the port's own single screen must be off, or menus are moved twice.
    linux_port::ApplyHeavenfallRuntimeEnv(hf, true);
    Check(std::string(std::getenv("MH4U_SINGLE_SCREEN")) == "off", "Heavenfall active: port single screen off");
    linux_port::ApplyHeavenfallRuntimeEnv(hf, false);
    Check(std::string(std::getenv("MH4U_SINGLE_SCREEN")) == "1", "no mod: port single screen on");
    hf.single_screen = true;
    hf.hud_scale = "80";
    hf.damage_numbers = true;
    hf.cheats_enabled = true;
    hf.cheat_no_bloom_dof = true;
    hf.cheat_fov = 65;
    hf.update_rom_path = "/tmp/update_v11.cia";
    const fs::path hf_ini = tmp / "heavenfall.ini";
    std::string err;
    Check(linux_port::SaveHeavenfallConfig(hf_ini, hf, &err), "save heavenfall.ini");
    linux_port::HeavenfallConfig hf2;
    Check(linux_port::LoadHeavenfallConfig(hf_ini, &hf2, nullptr), "load heavenfall.ini");
    Check(hf2.enabled && hf2.single_screen && hf2.hud_scale == "80", "heavenfall core settings round-trip");
    Check(hf2.cheats_enabled && hf2.cheat_no_bloom_dof && hf2.cheat_fov == 65, "heavenfall cheat settings round-trip");
    Check(hf2.update_rom_path == "/tmp/update_v11.cia", "heavenfall update_rom_path round-trip");

    const auto cli = linux_port::BuildHeavenfallCliArgs(hf2, tmp / "mh4u.3ds", tmp / "out_mod");
    auto has = [&](const std::string& tok) {
        return std::find(cli.begin(), cli.end(), tok) != cli.end();
    };
    Check(has("--port") && has("--single-screen") && has("--hud-scale") && has("80"), "CLI args include single-screen & HUD");
    Check(has("--damage-numbers") && has("--cheats-enabled") && has("--cheat-no-bloom-dof"), "CLI args include features");

    // 3. Safe load_order.txt backup / enable / disable / restore
    const fs::path user = tmp / "hf_user";
    const fs::path order = user / "load" / "mods" / "load_order.txt";
    Write(order, "OtherMod\n");
    Check(linux_port::SetHeavenfallInLoadOrder(user, true, &err), "enable Heavenfall in load_order.txt");
    auto st = linux_port::DetectHeavenfall(hf2, user);
    Check(st.mod_enabled_in_order && st.has_backup, "Heavenfall enabled and backup created");
    Check(linux_port::SetHeavenfallInLoadOrder(user, false, &err), "disable Heavenfall in load_order.txt");
    st = linux_port::DetectHeavenfall(hf2, user);
    Check(!st.mod_enabled_in_order, "Heavenfall disabled in load_order.txt");
    Check(linux_port::RestoreLoadOrderBackup(user, &err), "restore load_order.txt backup");

    // 4. Single-screen layout math across aspect ratios
    const auto ss_orig = linux_port::Fit(1280, 720, 400, linux_port::ScreenMode::Single, "original");
    Check(ss_orig.top.w > 0 && ss_orig.bottom.w == 0 && ss_orig.bottom.h == 0, "Single mode hides bottom screen");
    Check(std::fabs(ss_orig.top.w / ss_orig.top.h - 400.0f / 240.0f) < 0.02f, "Single mode preserves 5:3 original aspect");
    const auto ss_169 = linux_port::Fit(1280, 1024, 400, linux_port::ScreenMode::Single, "16:9");
    Check(std::fabs(ss_169.top.w / ss_169.top.h - 16.0f / 9.0f) < 0.02f, "Single mode supports 16:9");
}

void TestInstallation(const fs::path& tmp) {
    using linux_port::FilesState;
    const fs::path root = tmp / "install", profiles = root / "profiles";
    auto none = linux_port::CheckInstallation(profiles, "");
    Check(none.files == FilesState::Missing && !none.Ready(), "nothing installed: Missing");

    const fs::path one = profiles / "one";
    fs::create_directories(one / "game");
    Write(one / "game" / "exheader.bin", "x");
    Write(one / "game" / "code.bin", "x");
    std::string elf(20, '\0');
    elf.replace(0, 4, "\x7f" "ELF");
    elf[4] = 2; elf[5] = 1; elf[16] = 3; elf[18] = 62;
    Write(one / "lib.so", elf);
    Write(root / "base.cia", "b");
    Write(root / "update.cia", "u");
    Write(one / "game" / "source.txt",
          "base=" + (root / "base.cia").string() + "\nupdate=" + (root / "update.cia").string() + "\n");
    Write(one / "profile.ini", "name = One\ngame_dir = game\ncode_lib = lib.so\n");
    Check(linux_port::CheckInstallation(profiles, "gone").Ready(), "an older profile is picked up");

    // a preparation that fails leaves the working installation and no staging folder
    Write(root / "bad.cia", "not a dump");
    linux_port::Preparation preparation;
    linux_port::PrepareRequest request;
    request.game = root / "bad.cia";
    request.update = root / "missing.cia";
    request.profiles = profiles;
    Check(preparation.Start(request), "preparation starts");
    preparation.Wait();
    Check(preparation.Status().state == linux_port::PrepareState::Failed, "invalid and missing files fail");
    Check(linux_port::CheckInstallation(profiles, "one").Ready(), "the old installation survives a failure");
    Check(std::distance(fs::directory_iterator(profiles), fs::directory_iterator{}) == 1, "staging is removed");

    fs::remove(root / "update.cia");
    const auto moved = linux_port::CheckInstallation(profiles, "one");
    Check(moved.files == FilesState::Invalid && !moved.Ready(), "a moved dump is Invalid");
    Write(one / "lib.so", "junk");
    Check(!linux_port::CheckInstallation(profiles, "one").runtime_problem.empty(), "a bad library is a runtime error");
    Check(!linux_port::MissingDependencies(root, "no-such-python", "no-such-cc", false).empty(),
          "missing dependencies are reported");
}

void TestProfileOfLibrary(const fs::path& root) {
    const fs::path profile = root / "heavenfall";
    Write(profile / "profile.ini", "");
    Check(linux_port::ProfileOfLibrary(profile / "code" / "lib.so") == profile, "a profile's own library");
    Check(linux_port::ProfileOfLibrary(profile / "heavenfall" / "builds" / "k" / "lib.so").empty(), "a built one is kept");
    Check(linux_port::ProfileOfLibrary(root / "other" / "code" / "lib.so").empty(), "no profile.ini, no profile");
}

void TestXdgPaths() {
    setenv("XDG_CONFIG_HOME", "/tmp/mh4u-xdg-cfg", 1);
    setenv("XDG_DATA_HOME", "/tmp/mh4u-xdg-data", 1);
    setenv("XDG_STATE_HOME", "/tmp/mh4u-xdg-state", 1);
    setenv("XDG_CACHE_HOME", "/tmp/mh4u-xdg-cache", 1);
    Check(linux_port::ConfigDir() == fs::path("/tmp/mh4u-xdg-cfg") / linux_port::kDirName, "XDG_CONFIG_HOME");
    Check(linux_port::DataDir() == fs::path("/tmp/mh4u-xdg-data") / linux_port::kDirName, "XDG_DATA_HOME");
    Check(linux_port::StateDir() == fs::path("/tmp/mh4u-xdg-state") / linux_port::kDirName, "XDG_STATE_HOME");
    Check(linux_port::CacheDir() == fs::path("/tmp/mh4u-xdg-cache") / linux_port::kDirName, "XDG_CACHE_HOME");
}

void TestToolsDirAndSpace(const fs::path& root) {
    unsetenv("MH4U_TOOLS_DIR");
    Check(linux_port::DefaultToolsDir("/src/tools", root / "bin") == fs::path("/src/tools"), "tools: the source tree");
    Write(root / "share/mh4u-linux/mh4n/tools/build_game.py", "");
    Check(linux_port::DefaultToolsDir("/src/tools", root / "bin") == root / "share/mh4u-linux/mh4n/tools",
          "tools: beside an installed program");
    setenv("MH4U_TOOLS_DIR", "/elsewhere", 1);
    Check(linux_port::DefaultToolsDir("/src/tools", root / "bin") == fs::path("/elsewhere"), "tools: MH4U_TOOLS_DIR");
    unsetenv("MH4U_TOOLS_DIR");
    Check(linux_port::DiskSpaceProblem(root / "not/yet/there", 1).empty(), "space: enough");
    Check(!linux_port::DiskSpaceProblem(root, ~std::uintmax_t{0}).empty(), "space: not enough");
}

void TestRebuildKeepsLibrary(const fs::path& root) {
    const fs::path tools = root / "tools", profile = root / "profiles" / "game", code = profile / "code";
    Write(root / "update.cia", "u");
    Write(code / "mh4u_code_native.so", "old so");
    Write(code / "mh4u_code_native.id", "old id");
    Write(tools / "build_game.py",
          "import os,sys\nout=sys.argv[sys.argv.index('--out')+1]+'/recomp/linux'; os.makedirs(out)\n"
          "open(out+'/mh4u_code_native.so','wb').write(bytes([127,69,76,70,2,1,1]+[0]*9+[3,0,62,0,0,0]))\n"
          "open(out+'/mh4u_code_native.id','w').write('new id')\n");
    auto rebuild = [&] {
        linux_port::PrepareRequest r;
        r.rebuild_only = true;
        r.update = root / "update.cia";
        r.profiles = root / "profiles";
        r.target_profile_dir = profile;
        r.tools = tools;
        linux_port::Preparation p;
        p.Start(r);
        p.Wait();
        return p.Status().state;
    };
    auto read = [&](const char* name) {
        std::ifstream in(code / name);
        std::string s;
        std::getline(in, s);
        return s;
    };
    // no checker, or one that refuses: nothing is replaced
    Check(rebuild() == linux_port::PrepareState::Failed, "rebuild without check_game.py is refused");
    Write(tools / "check_game.py", "import sys; sys.exit('Incompatible game files')\n");
    Check(rebuild() == linux_port::PrepareState::Failed, "incompatible dump is refused");
    Check(read("mh4u_code_native.so") == "old so", "library untouched after refusal");
    // the backup cannot be made: nothing is replaced
    Write(tools / "check_game.py", "pass\n");
    fs::create_directories(code / "mh4u_code_native.so.bak");
    Check(rebuild() == linux_port::PrepareState::Failed, "failed backup stops the rebuild");
    Check(read("mh4u_code_native.id") == "old id", "library untouched after failed backup");
    fs::remove_all(code / "mh4u_code_native.so.bak");
    Check(rebuild() == linux_port::PrepareState::Done, "rebuild succeeds");
    Check(read("mh4u_code_native.id") == "new id", "new library installed");
    // cut short between the two renames: both come back from the backups
    Write(code / "mh4u_code_native.id.new", "half");
    Write(code / ".rebuild-journal", "had\n");
    Check(linux_port::RecoverRebuild(code), "recovery runs");
    Check(read("mh4u_code_native.so") == "old so" && read("mh4u_code_native.id") == "old id", "pair restored");
    Check(!fs::exists(code / ".rebuild-journal"), "journal removed");
}

// Colour and vignette: against colour_filter.h's own formula, through ScreenTarget, and in drawn pixels.
void TestColourAndVignette() {
    const int levels[] = {0, 1, 17, 64, 127, 128, 200, 254, 255};
    std::vector<uint8_t> input;
    for (int r : levels)
        for (int g : levels)
            for (int b : levels) input.insert(input.end(), {uint8_t(r), uint8_t(g), uint8_t(b), 77});

    auto neutral = input;
    linux_port::ApplyColourAdjustRgba(neutral, ColourAdjust{});
    Check(neutral == input, "neutral colour leaves every byte");

    int worst = 0;
    bool alpha_kept = true;
    const ColourAdjust cases[] = {{90, 0, 0, 0, 0, 0, 0}, {0, 100, -100, 0, 0, 0, 0}, {0, 0, 0, 100, 100, 0, 0},
        {0, 0, 0, 0, 0, -100, 100}, {-180, -100, 100, -100, -100, 100, -100}, {180, 100, 100, 100, 100, 100, 100}};
    for (const ColourAdjust& a : cases) {
        ColourMatrix m;
        colour_matrix(&a, &m);
        auto out = input;
        linux_port::ApplyColourAdjustRgba(out, a);
        for (size_t p = 0; p < input.size(); p += 4) {
            for (int i = 0; i < 3; ++i) {
                float v = m.row[i][3];
                for (int j = 0; j < 3; ++j) v += m.row[i][j] * std::pow(input[p + j] / 255.0f, m.gamma);
                const int want = static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
                worst = std::max(worst, std::abs(want - out[p + i]));
            }
            alpha_kept = alpha_kept && out[p + 3] == 77;
        }
    }
    Check(worst <= 1, "colour filter within 1/255 of colour_filter.h");
    Check(alpha_kept, "colour filter keeps alpha");

    linux_port::Settings s;
    s.colour = {-30, 1, 2, 3, 4, 5, 6};
    s.vignette = 55;
    const auto back = linux_port::ParseSettings(linux_port::SettingsValues(s), nullptr);
    Check(back.colour.hue == -30 && back.colour.gamma == 6 && back.vignette == 55, "colour settings round trip");

    SDL_Surface* surface = SDL_CreateSurface(64, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    Check(renderer != nullptr, "software renderer");
    if (renderer) {
        const auto white = std::make_shared<const std::vector<uint8_t>>(64 * 32 * 4, uint8_t{255});
        linux_port::ScreenTarget target;
        linux_port::Settings draw;
        auto pixel = [&](int x, int y, int vignette) {
            Check(target.Update(renderer, white, 64, 32, draw, 4096), "screen update");
            const SDL_FRect dst{0, 0, 64, 32};
            SDL_RenderTexture(renderer, target.Texture(), nullptr, &dst);
            vignette_set(vignette);
            vignette_draw(renderer, dst);
            SDL_FlushRenderer(renderer);
            Uint8 r = 0, g = 0, b = 0, a = 0;
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            return static_cast<int>(r);
        };
        Check(pixel(32, 16, 0) == 255, "drawn white");
        draw.colour.brightness = -100;  // the same picture again: the change alone must redraw it
        const int dim = pixel(32, 16, 0);
        Check(dim >= 190 && dim <= 192, "brightness reaches the drawn picture");
        draw.colour = {};
        Check(pixel(0, 0, 100) < 120, "vignette darkens the corner");
        Check(pixel(32, 16, 100) == 255, "vignette leaves the middle");
        vignette_set(0);
        target.Reset();
        SDL_DestroyRenderer(renderer);
    }
    SDL_DestroySurface(surface);
}

void TestGameOptionsPadAndSaves(const fs::path& dir) {
    fs::create_directories(dir / "opt");
    Write(dir / "opt" / "mh4u.ini", "# mine\nbloom = off\nfov = 2\n");
    std::string error;
    Check(linux_port::WriteGameOptions(dir / "opt", {{"bloom", "on"}, {"fps", "30"}}, &error), "game options written");
    std::ifstream in(dir / "opt" / "mh4u.ini");
    const std::string ini{std::istreambuf_iterator<char>(in), {}};
    Check(ini == "# mine\nbloom = on\nfov = 2\nfps = 30\npace = vblank\n", "only chosen keys change");

    linux_port::Settings s;
    linux_port::ApplyGraphicsPreset(&s, "toaster");
    s.pad["a"] = "b";
    s.pad["y"] = "off";
    s.swap_sticks = s.invert_camera_y = true;
    const auto back = linux_port::ParseSettings(linux_port::SettingsValues(s), nullptr);
    Check(back.game == s.game && back.pad == s.pad && back.graphics_preset == "toaster" && back.swap_sticks,
          "new settings round trip");
    SDL_Event m{};
    for (int b = 1; b <= 5; ++b) {
        m.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        m.button.button = static_cast<Uint8>(b);
        Check(::App::Input::KeyCode(linux_port::BindingName(m)) != 0, "the runtime knows every mouse name");
    }
    m = {};
    m.type = SDL_EVENT_MOUSE_WHEEL;
    m.wheel.y = -1;
    Check(::App::Input::KeyCode(linux_port::BindingName(m)) != 0, "the runtime knows the wheel name");
    Check(linux_port::Settings{}.render_thread, "render thread on by default");
    Check(linux_port::ParseSettings({{"render_thread", "false"}}, nullptr).render_thread, "old saved default ignored");
    Check(!linux_port::ParseSettings({{"renderer_thread", "false"}}, nullptr).render_thread, "player's choice kept");
    setenv("MH4U_PACE", "limiter", 1);
    linux_port::SetRuntimeDefaults();
    Check(std::string(std::getenv("MH4U_PACE")) == "limiter" && std::string(std::getenv("MH4N_IO_LATENCY_SCALE")) == "25",
          "runtime defaults do not override the environment");
    using Type = ::App::InputEvent::Type;
    ::App::InputEvent e;
    e.type = Type::PadButton;
    e.button = 0;
    linux_port::ApplyPadSettings(e, s);
    Check(e.button == 1, "button remapped");
    e.button = 3;
    linux_port::ApplyPadSettings(e, s);
    Check(e.type != Type::PadButton, "button turned off");
    e = {};
    e.type = Type::PadAxis;
    e.axis = 1;
    e.value = -32768;
    linux_port::ApplyPadSettings(e, s);
    Check(e.axis == 3 && e.value == 32767, "sticks swapped, camera inverted");

    const fs::path zero = "00000000000000000000000000000000";
    auto data = [&](const fs::path& root) {
        return root / "sdmc" / "Nintendo 3DS" / zero / zero / "title" / "00040000" / "00126100" / "data" / "00000001";
    };
    auto make = [&](const fs::path& root, char fill) {
        fs::create_directories(data(root));
        Write(data(root) / "system", std::string(512, fill));
        Write(data(root) / "user1", std::string(81408, fill));
    };
    auto first = [&](const fs::path& root) {
        std::ifstream f(data(root) / "user1", std::ios::binary);
        return static_cast<char>(f.get());
    };
    const fs::path mine = dir / "mine", other = dir / "other", backups = dir / "backups";
    make(mine, 'A');
    make(other, 'B');
    Check(linux_port::DescribeSave(mine).hunters == 1, "save described");
    Check(linux_port::ImportSave(other, mine, backups, &error), "import");
    Check(first(mine) == 'B', "import replaced the save");
    const auto kept = linux_port::ListBackups(backups);
    Check(kept.size() == 1 && first(kept[0]) == 'A', "old save backed up");
    Check(!kept.empty() && linux_port::ImportSave(kept[0], mine, backups, &error) && first(mine) == 'A', "restore");

    Write(data(other) / "user1", "short");
    Check(!linux_port::ImportSave(other, mine, backups, &error) && first(mine) == 'A', "bad file refused, save kept");
    make(other, 'B');
    fs::remove(data(other) / "user1");
    fs::create_symlink(data(mine) / "user1", data(other) / "user1");
    Check(!linux_port::ImportSave(other, mine, backups, &error) && first(mine) == 'A', "symlink refused");
    fs::create_directories(dir / "out");
    const auto exported = linux_port::ExportSave(mine, dir / "out", &error);
    Check(!exported.empty() && first(exported) == 'A', "export");

    // cut short after the old save was moved aside
    const fs::path aside = mine / ".mh4u-old" / "00126100" / "data";
    fs::create_directories(aside.parent_path());
    fs::rename(data(mine), aside);
    Write(mine / ".mh4u-swapping", "00126100");
    linux_port::RecoverSave(mine);
    Check(first(mine) == 'A' && !fs::exists(mine / ".mh4u-old"), "interrupted import recovered");
}

}  // namespace

void TestPacedGameOptions() {
    using linux_port::PacedGameOptions;
    auto p = PacedGameOptions({}, 0);
    Check(p["fps"] == "60" && p["steady"] == "off", "pacing: 60 and steady off unless chosen");
    p = PacedGameOptions({{"fps", "120"}, {"steady", "on"}}, 0);
    Check(p["fps"] == "120" && p["steady"] == "on", "pacing: the player's choice is kept");
    Check(PacedGameOptions({{"fps", "60"}}, 30)["fps"] == "30", "pacing: the limiter lowers the cap");
    Check(PacedGameOptions({{"fps", "30"}}, 144)["fps"] == "30", "pacing: the limiter never raises it");
    Check(PacedGameOptions({{"fps", "0"}}, 45)["fps"] == "45", "pacing: the limiter over the game's own");
    Check(PacedGameOptions({}, 5)["fps"] == "20", "pacing: lowest limit");
    Check(linux_port::MatchedRefreshRate(60.0f, true) == "60.000", "refresh: 60 Hz matched");
    Check(linux_port::MatchedRefreshRate(60.0f, false) == "0", "refresh: VSync off");
    Check(linux_port::MatchedRefreshRate(144.0f, true) == "0", "refresh: 144 Hz left alone");
}

int main() {
    TestPacedGameOptions();
    const fs::path tmp = fs::temp_directory_path() / ("mh4u-linux-core-test-" + std::to_string(getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    TestGraphicsConfig();
    TestGraphicsPipeline();
    TestLayouts();
    TestSettingsAndLaunch(tmp);
    TestProfiles(tmp);
    TestHeavenfall(tmp);
    TestInstallation(tmp);
    TestRebuildKeepsLibrary(tmp / "rebuild");
    TestXdgPaths();
    TestToolsDirAndSpace(tmp / "tools-dir");
    TestProfileOfLibrary(tmp / "lib");
    TestColourAndVignette();
    TestGameOptionsPadAndSaves(tmp / "parity");

    fs::remove_all(tmp);
    if (g_failed != 0) {
        std::cerr << g_failed << " test(s) failed\n";
        return 1;
    }
    std::cout << "All mh4u-linux-core-test checks passed.\n";
    return 0;
}
