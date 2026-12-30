#include "core/preparation.h"

#include "core/file_ops.h"
#include "core/process.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <vector>

#include "core/game_source.h"
#include "core/installation.h"
#include "core/profiles.h"
#include "services/fs/dump_source.h"

extern char** environ;

namespace linux_port {
namespace fs = std::filesystem;
namespace {

constexpr const char* kPrefix = ".staging-";
constexpr const char* kMarker = ".mh4u-staging";
constexpr const char* kLibrary = "mh4u_code_native";

void RemoveStaging(const fs::path& staging) {
    std::error_code ec;
    if (staging.filename().string().rfind(kPrefix, 0) == 0 && fs::exists(staging / kMarker, ec)) {
        fs::remove_all(staging, ec);
    }
}

// Puts the built library and its id in place of the old pair: both or neither.
bool ReplaceLibrary(const fs::path& built, const fs::path& code_dir, std::string* error) {
    std::error_code ec;
    fs::create_directories(code_dir, ec);
    if (ec) return *error = "cannot create " + code_dir.string() + ": " + ec.message(), false;
    const FileLock lock(code_dir / ".lock", true);
    if (!lock.held()) return *error = "cannot lock " + code_dir.string(), false;
    const fs::path so = code_dir / (std::string(kLibrary) + ".so"), id = code_dir / (std::string(kLibrary) + ".id");
    for (const fs::path& dst : {so, id}) {
        if (!CopyFileDurable(built / dst.filename(), dst.string() + ".new", error)) return false;
    }
    const bool had = fs::exists(so, ec) && fs::exists(id, ec);
    if (had) {
        for (const fs::path& dst : {so, id}) {
            if (!CopyFileDurable(dst, dst.string() + ".bak", error)) return false;  // (no backup, no change)
        }
    }
    if (!WriteFileDurable(code_dir / ".rebuild-journal", had ? "had\n" : "new\n", error)) return false;
    for (const fs::path& dst : {so, id}) {
        fs::rename(dst.string() + ".new", dst, ec);
        if (ec) {
            *error = "cannot install " + dst.string() + ": " + ec.message();
            break;
        }
    }
    if (ec) {  // (the .new left behind tells the recovery to put the backups back)
        if (had) {
            std::string why;
            if (CopyFileDurable(so.string() + ".bak", so, &why) && CopyFileDurable(id.string() + ".bak", id, &why))
                fs::remove(code_dir / ".rebuild-journal", ec);
        }
        return false;
    }
    SyncDir(code_dir);
    fs::remove(code_dir / ".rebuild-journal", ec);
    return true;
}

}  // namespace

bool RecoverRebuild(const fs::path& code_dir) {
    std::error_code ec;
    const fs::path journal = code_dir / ".rebuild-journal";
    if (!fs::exists(journal, ec)) return true;
    const FileLock lock(code_dir / ".lock", false);
    if (!lock.held()) return false;  // (being replaced right now)
    const fs::path so = code_dir / (std::string(kLibrary) + ".so"), id = code_dir / (std::string(kLibrary) + ".id");
    std::string had;
    std::ifstream(journal) >> had;
    const bool cut = fs::exists(so.string() + ".new", ec) || fs::exists(id.string() + ".new", ec);
    if (cut && had == "had") {
        std::string error;
        if (!CopyFileDurable(so.string() + ".bak", so, &error) || !CopyFileDurable(id.string() + ".bak", id, &error))
            return false;
    }
    for (const fs::path& dst : {so, id}) {
        if (cut && had != "had") fs::remove(dst, ec);
        fs::remove(dst.string() + ".new", ec);
    }
    fs::remove(journal, ec);
    return true;
}

int RemoveInterrupted(const fs::path& profiles) {
    int removed = 0;
    std::error_code ec;
    std::vector<fs::path> gone;
    for (fs::directory_iterator it(profiles, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.rfind(kPrefix, 0) != 0) {
            RecoverRebuild(it->path() / "code");
            continue;
        }
        const int pid = std::atoi(name.c_str() + std::strlen(kPrefix));
        if (pid > 0 && ::kill(pid, 0) != 0 && errno == ESRCH) gone.push_back(it->path());
    }
    for (const fs::path& staging : gone) {
        RemoveStaging(staging);
        removed += !fs::exists(staging, ec);
    }
    return removed;
}

Preparation::~Preparation() {
    Cancel();
    Wait();
}

void Preparation::Cancel() { cancel_ = true; }

void Preparation::Wait() {
    if (thread_.joinable()) thread_.join();
}

PrepareStatus Preparation::Status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

bool Preparation::Start(PrepareRequest request) {
    {
        std::lock_guard lock(mutex_);
        if (status_.state == PrepareState::Running) return false;
        status_ = {};
        status_.state = PrepareState::Running;
    }
    Wait();
    cancel_ = false;
    thread_ = std::thread([this, request = std::move(request)] { Run(request); });
    return true;
}

void Preparation::Stage(int step, const char* text) {
    std::lock_guard lock(mutex_);
    status_.step = step;
    status_.stage = text;
}

void Preparation::Line(const std::string& line) {
    std::lock_guard lock(mutex_);
    status_.log.push_back(line);
    if (status_.log.size() > 200) status_.log.pop_front();
}

void Preparation::Finish(PrepareState state, const std::string& error) {
    std::lock_guard lock(mutex_);
    status_.state = state;
    status_.error = error;
}

void Preparation::Run(const PrepareRequest& request) {
    static std::atomic<int> counter{0};
    const fs::path staging =
        request.profiles / (kPrefix + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    std::string error;
    auto fail = [&](const std::string& why) {
        RemoveStaging(staging);
        Finish(cancel_ ? PrepareState::Cancelled : PrepareState::Failed, cancel_ ? "cancelled" : why);
    };

    std::error_code ec;
    fs::create_directories(request.profiles, ec);
    if (!ec && !fs::create_directory(staging, ec) && !ec) ec = std::make_error_code(std::errc::file_exists);
    if (ec) return fail("cannot create " + staging.string() + ": " + ec.message());
    if (!std::ofstream(staging / kMarker)) return fail("cannot write in " + staging.string());

    // The build's own files (config/build_tuning.json "space": under 700 MB) and, for a first preparation, the game
    // data extracted from both dumps.
    std::uintmax_t need = std::uintmax_t{1024} << 20;
    if (!request.rebuild_only) {
        for (const fs::path& dump : {request.game, request.update}) {
            const std::uintmax_t size = fs::file_size(dump, ec);
            if (!ec) need += size;
        }
        ec.clear();
    }
    if (const std::string full = DiskSpaceProblem(staging, need); !full.empty()) return fail(full);

    if (request.rebuild_only) {
        Stage(1, "Checking the update file and installation");
        if (request.update.empty() || !fs::is_regular_file(request.update, ec)) {
            return fail("select your Update v1.1 (.cia) dump first");
        }
        const fs::path code_dir = request.target_profile_dir / "code";
        if (!fs::is_directory(request.target_profile_dir, ec)) {
            return fail("target profile folder missing: " + request.target_profile_dir.string());
        }
        if (!CheckGame(request, &error)) return fail(error);
        if (!RecoverRebuild(code_dir)) return fail("an earlier replacement of the library could not be repaired");
        if (cancel_) return fail("cancelled");

        Stage(3, "Rebuilding native game code (this takes a while)");
        if (!Recompile(request, staging / "work", &error)) return fail(error);

        Stage(4, "Installing the rebuilt code");
        const fs::path built = staging / "work" / "recomp" / "linux";
        error = CheckCodeLibrary(built / (std::string(kLibrary) + ".so"));
        if (!error.empty() || !ReplaceLibrary(built, code_dir, &error)) return fail(error);
        fs::remove_all(staging / "work", ec);
        fs::remove(staging / kMarker, ec);
        fs::remove_all(staging, ec);
        std::lock_guard lock(mutex_);
        status_.profile_id = request.target_profile_dir.filename().string();
        status_.state = PrepareState::Done;
        return;
    }

    Stage(1, "Validating the game files");
    const DumpFile game = Classify(request.game), update = Classify(request.update);
    error = PairProblem(game, update);
    if (!error.empty()) return fail(error);
    if (!CheckGame(request, &error)) return fail(error);
    Stage(2, "Extracting game data and applying the update");
    // (into the new staging folder only: PrepareGameFolder overwrites and removes files in its target)
    if (!mh4n::fs::dump::PrepareGameFolder(game.path.string(), update.path.string(), (staging / "game").string(),
                                           &error)) {
        return fail(error);
    }
    if (cancel_) return fail("cancelled");

    Stage(3, "Compiling native game code (this takes a while)");
    if (!Recompile(request, staging / "work", &error)) return fail(error);

    Stage(4, "Verifying and installing");
    const fs::path built = staging / "work" / "recomp" / "linux";
    fs::create_directory(staging / "code", ec);
    for (const char* ext : {".so", ".id"}) {
        fs::rename(built / (std::string(kLibrary) + ext), staging / "code" / (std::string(kLibrary) + ext), ec);
        if (ec) return fail("the recompiler made no " + std::string(kLibrary) + ext);
    }
    Profile profile;
    profile.name = request.name.empty() ? "Monster Hunter 4 Ultimate" : request.name;
    profile.game_dir = "game";  // (relative: the data folder can move)
    profile.code_lib = fs::path("code") / (std::string(kLibrary) + ".so");
    profile.prepared = true;
    error = CheckGameDir(staging / profile.game_dir);
    if (error.empty()) error = CheckCodeLibrary(staging / profile.code_lib);
    if (!error.empty() || !WriteProfile(staging, profile, &error)) return fail(error);
    if (cancel_) return fail("cancelled");
    fs::remove_all(staging / "work", ec);  // (our own build files: the generated source and objects)
    fs::remove(staging / kMarker, ec);
    const std::string id = MakeProfileId(request.profiles, profile.name);
    fs::rename(staging, request.profiles / id, ec);
    if (ec) {
        const std::string why = "cannot move the prepared game into place: " + ec.message();
        std::ofstream(staging / kMarker).flush();
        return fail(why);
    }
    std::lock_guard lock(mutex_);
    status_.profile_id = id;
    status_.state = PrepareState::Done;
}

// Version and region, before anything is extracted or compiled. A missing checker refuses too.
bool Preparation::CheckGame(const PrepareRequest& request, std::string* error) {
    std::vector<std::string> args = {request.python, "-u", (request.tools / "check_game.py").string(), "--dump",
                                     Classify(request.update).path.string()};
    if (!request.rebuild_only) args.insert(args.end(), {"--base", Classify(request.game).path.string()});
    return RunProcess(args, cancel_, [this](const std::string& l) { Line(l); }, {}, error);
}

bool Preparation::Recompile(const PrepareRequest& request, const fs::path& out, std::string* error) {
    const fs::path script = request.tools / "build_game.py";
    std::error_code ec;
    if (!request.log_file.empty()) std::ofstream(request.log_file, std::ios::trunc);
    if (!fs::is_regular_file(script, ec)) {
        *error = "build_game.py was not found in " + request.tools.string() + " (set the tools folder in Settings)";
        return false;
    }
    std::vector<std::string> args = {request.python, "-u", script.string(), "--linux", "--dump",
                                     Classify(request.update).path.string(), "--out", out.string(),
                                     "--jobs-by-memory"};  // (as many compilers as the free memory holds)
    if (!request.mods_user_dir.empty()) {
        args.insert(args.end(), {"--mods", request.mods_user_dir.string()});
    } else {
        args.push_back("--no-mods");
    }
    if (!request.compiler.empty()) args.insert(args.end(), {"--cc", request.compiler});
    if (request.fetch_compiler) args.push_back("--fetch-compiler");
    if (!request.object_cache.empty()) args.insert(args.end(), {"--object-cache", request.object_cache.string()});
    return RunProcess(args, cancel_, [this](const std::string& l) { Line(l); }, request.log_file, error);
}

}  // namespace linux_port
