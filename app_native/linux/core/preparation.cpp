#include "core/preparation.h"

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

}  // namespace

int RemoveInterrupted(const fs::path& profiles) {
    int removed = 0;
    std::error_code ec;
    std::vector<fs::path> gone;
    for (fs::directory_iterator it(profiles, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.rfind(kPrefix, 0) != 0) continue;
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

    if (request.rebuild_only) {
        Stage(1, "Checking the update file and installation");
        if (request.update.empty() || !fs::is_regular_file(request.update, ec)) {
            return fail("select your Update v1.1 (.cia) dump first");
        }
        const fs::path code_dir = request.target_profile_dir / "code";
        if (!fs::is_directory(request.target_profile_dir, ec)) {
            return fail("target profile folder missing: " + request.target_profile_dir.string());
        }
        if (cancel_) return fail("cancelled");

        Stage(3, "Rebuilding native game code (this takes a while)");
        if (!Recompile(request, staging / "work", &error)) return fail(error);

        Stage(4, "Installing the rebuilt code");
        const fs::path built = staging / "work" / "recomp" / "linux";
        fs::create_directories(code_dir, ec);
        error = CheckCodeLibrary(built / (std::string(kLibrary) + ".so"));
        if (!error.empty()) return fail(error);
        for (const char* ext : {".so", ".id"}) {
            const fs::path dst = code_dir / (std::string(kLibrary) + ext);
            const fs::path bak = code_dir / (std::string(kLibrary) + ext + ".bak");
            if (fs::exists(dst, ec)) {
                fs::copy_file(dst, bak, fs::copy_options::overwrite_existing, ec);
                ec.clear();
            }
            const fs::path src = built / (std::string(kLibrary) + ext);
            fs::rename(src, dst, ec);
            if (ec) {
                // cross-device fallback
                ec.clear();
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
                if (ec) return fail("cannot install " + dst.string() + ": " + ec.message());
            }
        }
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

bool Preparation::Recompile(const PrepareRequest& request, const fs::path& out, std::string* error) {
    const fs::path script = request.tools / "build_game.py";
    std::error_code ec;
    if (!fs::is_regular_file(script, ec)) {
        *error = "build_game.py was not found in " + request.tools.string() + " (set the tools folder in Settings)";
        return false;
    }
    std::vector<std::string> args = {request.python, "-u", script.string(), "--linux", "--dump",
                                     Classify(request.update).path.string(), "--out", out.string()};
    if (!request.mods_user_dir.empty()) {
        args.insert(args.end(), {"--mods", request.mods_user_dir.string()});
    } else {
        args.push_back("--no-mods");
    }
    if (!request.compiler.empty()) args.insert(args.end(), {"--cc", request.compiler});
    if (request.fetch_compiler) args.push_back("--fetch-compiler");
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    int pipe_fd[2];
    if (::pipe2(pipe_fd, O_CLOEXEC) != 0) {
        *error = std::string("pipe: ") + std::strerror(errno);
        return false;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipe_fd[1], 1);
    posix_spawn_file_actions_adddup2(&actions, pipe_fd[1], 2);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);  // (its own group: cancelling ends the compilers too)
    posix_spawnattr_setpgroup(&attr, 0);
    pid_t child = 0;
    const int spawned = ::posix_spawnp(&child, argv[0], &actions, &attr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    ::close(pipe_fd[1]);
    if (spawned != 0) {
        ::close(pipe_fd[0]);
        *error = "cannot run " + request.python + ": " + std::strerror(spawned);
        return false;
    }
    ::fcntl(pipe_fd[0], F_SETFL, O_NONBLOCK);

    std::ofstream log;
    if (!request.log_file.empty()) log.open(request.log_file, std::ios::trunc);
    std::string pending, last;
    auto drain = [&] {
        char buffer[4096];
        for (ssize_t n; (n = ::read(pipe_fd[0], buffer, sizeof buffer)) > 0;) {
            if (log) log.write(buffer, n).flush();
            pending.append(buffer, static_cast<size_t>(n));
            for (size_t end; (end = pending.find_first_of("\r\n")) != std::string::npos; pending.erase(0, end + 1)) {
                if (end > 0) Line(last = pending.substr(0, end));
            }
        }
    };
    int status = 0;
    std::chrono::steady_clock::time_point asked{};
    for (;;) {
        pollfd p{pipe_fd[0], POLLIN, 0};
        ::poll(&p, 1, 100);
        drain();
        if (cancel_) {
            const auto now = std::chrono::steady_clock::now();
            if (asked == std::chrono::steady_clock::time_point{}) {
                asked = now;
                ::kill(-child, SIGTERM);
            } else if (now - asked > std::chrono::seconds(3)) {
                ::kill(-child, SIGKILL);
            }
        }
        // (WNOWAIT: the child stays a zombie, so its group id cannot be reused before the group is signalled)
        siginfo_t info{};
        if (::waitid(P_PID, child, &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid == child) break;
        if (p.revents & POLLHUP) ::usleep(20000);
    }
    if (cancel_) ::kill(-child, SIGKILL);  // (whatever of the group outlived the script)
    ::waitpid(child, &status, 0);
    drain();
    ::close(pipe_fd[0]);
    if (!pending.empty()) Line(last = pending);
    if (cancel_) {
        *error = "cancelled";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        *error = "the recompiler failed: " + (last.empty() ? "no output" : last);
        return false;
    }
    return true;
}

}  // namespace linux_port
