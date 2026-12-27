// Makes a profile from the player's game and update, on a thread of its own:
//   staging folder -> fs::dump::PrepareGameFolder -> build_game.py --linux -> profile.ini -> renamed into place.
// Only the staging folder is ever written or removed: the dumps are read, existing profiles and saves are not touched.
#pragma once
#include <atomic>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace linux_port {

struct PrepareRequest {
    std::filesystem::path game, update;  // the player's dumps
    std::string name;
    std::filesystem::path profiles;  // $XDG_DATA_HOME/.../profiles
    std::filesystem::path tools;     // mh4n/tools
    std::string python = "python3";
    std::string compiler;  // --cc; empty: build_game.py's choice
    bool fetch_compiler = false;
    std::filesystem::path mods_user_dir;  // --mods <dir> (parent of load/mods); empty: --no-mods
    bool rebuild_only = false;            // rebuild only code/mh4u_code_native.{so,id} for target_profile_dir
    std::filesystem::path target_profile_dir;
    std::filesystem::path log_file;  // empty: none
    std::filesystem::path object_cache;  // compiled objects reused by later builds; empty: none
};

enum class PrepareState { Idle, Running, Done, Failed, Cancelled };

struct PrepareStatus {
    PrepareState state = PrepareState::Idle;
    std::string stage, error, profile_id;
    int step = 0, steps = 4;
    std::deque<std::string> log;  // the last lines
};

class Preparation {
public:
    ~Preparation();
    bool Start(PrepareRequest request);  // false while one is running
    void Cancel();
    void Wait();
    PrepareStatus Status() const;

private:
    void Run(const PrepareRequest& request);
    bool CheckGame(const PrepareRequest& request, std::string* error);
    bool Recompile(const PrepareRequest& request, const std::filesystem::path& out, std::string* error);
    void Stage(int step, const char* text);
    void Line(const std::string& line);
    void Finish(PrepareState state, const std::string& error);

    mutable std::mutex mutex_;
    PrepareStatus status_;
    std::thread thread_;
    std::atomic<bool> cancel_{false};
};

// Finishes or undoes a library replacement that was cut short (<profile>/code). False if it could not.
bool RecoverRebuild(const std::filesystem::path& code_dir);

// Removes staging folders whose process is gone (an interrupted preparation). Returns how many.
int RemoveInterrupted(const std::filesystem::path& profiles);

}  // namespace linux_port
