// Installs Heavenfall for one prepared game, off the UI thread: source (heavenfall_repo) -> `python3 -m core --port`
// into staging -> build_game.py --linux against the staged mod -> verified -> activated. The live mod and the
// installed code library change only after everything before succeeded.
//
//   <profile>/code/                         the game's own library (never touched here)
//   <profile>/heavenfall/builds/<key>/      one library per built Heavenfall; <key> names all its inputs
//   <profile>/heavenfall/current.ini        which build goes with the installed mod
//   <user>/load/mods/HeavenfallBeta         the live mod
//   <user>/load/mods/_HeavenfallBeta.previous   the one before (folders starting '_' are not mods)
#pragma once
#include <atomic>
#include <deque>
#include <functional>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "core/heavenfall.h"
#include "core/heavenfall_repo.h"

namespace linux_port {

struct HfInstallRequest {
    std::filesystem::path source_root;   // the repository manager's folder
    std::filesystem::path profile_dir;   // a prepared profile
    std::filesystem::path user_dir;      // the save folder that profile runs with
    std::filesystem::path tools;         // mh4n/tools
    std::filesystem::path rom, update;   // the player's dumps, only read
    std::filesystem::path object_cache;  // empty: none
    std::filesystem::path log_file;      // empty: none
    std::string python = "python3", compiler, url = kHeavenfallUpstream;
    bool fetch_compiler = false;
    std::filesystem::path venv_dir;      // the launcher's Python environment; empty: `python` as it is
    std::function<void(const char*)> checkpoint;  // tests only: called between the steps of the activation
    bool check_upstream = false;         // "Update Heavenfall"; a missing source is downloaded either way
    HeavenfallConfig config;
};

enum class HfState { Idle, Running, Done, Failed, Cancelled };

struct HfInstallStatus {
    HfState state = HfState::Idle;
    std::string stage, message, error;
    int step = 0, steps = 6;
    std::deque<std::string> log;
};

class HeavenfallInstaller {
public:
    ~HeavenfallInstaller();
    bool Start(HfInstallRequest request);  // false while one is running
    void Cancel() { cancel_ = true; }
    void Wait();
    HfInstallStatus Status() const;

private:
    bool Run(const HfInstallRequest& request, const std::filesystem::path& staging, std::string* message,
             std::string* error);
    void Stage(int step, const char* text);
    void Line(const std::string& line);

    mutable std::mutex mutex_;
    HfInstallStatus status_;
    std::thread thread_;
    std::atomic<bool> cancel_{false};
};

struct HfLaunch {
    bool active = false;                 // the mod and its own library will be loaded
    std::filesystem::path code_lib;      // set when active
    std::string reason;                  // why not active
};

// True if the live HeavenfallBeta folder was made by this installer (not copied in by the player).
bool HeavenfallIsManaged(const std::filesystem::path& user_dir);

// What of the other code mods goes into the library, in load order. Empty when there is none.
std::string CodeModsFingerprint(const std::filesystem::path& mods_dir);

// <profile> when `code_lib` is <profile>/code/<file> of a prepared profile; empty otherwise.
std::filesystem::path ProfileOfLibrary(const std::filesystem::path& code_lib);

// Repairs an activation that was interrupted. No network.
void RecoverHeavenfall(const std::filesystem::path& profile_dir, const std::filesystem::path& user_dir);

// Whether the installed mod and library are the ones that were verified together. No network.
HfLaunch CheckHeavenfall(const std::filesystem::path& profile_dir, const std::filesystem::path& user_dir);

// CheckHeavenfall, then sets load_order.txt and MH4U_SINGLE_SCREEN to match. A folder the player installed by
// hand is left exactly as it is.
HfLaunch PrepareHeavenfallLaunch(const HeavenfallConfig& config, const std::filesystem::path& profile_dir,
                                 const std::filesystem::path& user_dir);

}  // namespace linux_port
