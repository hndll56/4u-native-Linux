#include "core/heavenfall_repo.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>

#include "core/kv_file.h"

extern char** environ;

namespace linux_port {
namespace fs = std::filesystem;
namespace {

// git without a shell, never prompting, giving up on a stalled transfer. Output: stdout and stderr together.
bool Git(const std::vector<std::string>& args, std::string* out) {
    std::vector<std::string> all = {"env", "GIT_TERMINAL_PROMPT=0", "git", "-c", "http.lowSpeedLimit=1000",
                                    "-c", "http.lowSpeedTime=30"};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    int fd[2];
    if (pipe(fd) != 0) return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fd[1], 1);
    posix_spawn_file_actions_adddup2(&actions, fd[1], 2);
    posix_spawn_file_actions_addclose(&actions, fd[0]);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, "env", &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fd[1]);
    out->clear();
    std::array<char, 4096> buf{};
    for (ssize_t n; rc == 0 && (n = read(fd[0], buf.data(), buf.size())) > 0;) out->append(buf.data(), n);
    close(fd[0]);
    int status = 0;
    return rc == 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

struct Tag {
    int v[3] = {-1, -1, -1};
    std::string name, commit;
};

// The highest vX.Y.Z tag of `ls-remote --tags` (an annotated tag's ^{} line gives its commit).
Tag Newest(const std::string& listing) {
    Tag best;
    std::istringstream in(listing);
    for (std::string sha, ref; in >> sha >> ref;) {
        if (ref.rfind("refs/tags/", 0) != 0) continue;
        std::string name = ref.substr(10);
        const bool peeled = name.ends_with("^{}");
        if (peeled) name.resize(name.size() - 3);
        Tag t;
        int end = 0;
        if (std::sscanf(name.c_str(), "v%d.%d.%d%n", &t.v[0], &t.v[1], &t.v[2], &end) != 3 ||
            end != static_cast<int>(name.size()))
            continue;
        t.name = name;
        t.commit = sha;
        if (std::lexicographical_compare(best.v, best.v + 3, t.v, t.v + 3) || (peeled && t.name == best.name))
            best = t;
    }
    return best;
}

std::string Invalid(const fs::path& dir) {
    for (const char* f : {"core/__main__.py", "core/app/cli.py", "requirements.txt", "LICENSE"}) {
        if (!fs::is_regular_file(dir / f)) return std::string("missing ") + f;
    }
    std::ifstream in(dir / "core/app/cli.py");
    const std::string cli((std::istreambuf_iterator<char>(in)), {});
    if (cli.find("\"--port\"") == std::string::npos) return "this release has no recompiled-port mode (--port)";
    return {};
}

}  // namespace

HeavenfallSource LoadHeavenfallSource(const fs::path& root, std::string* why) {
    auto no = [&](const std::string& reason) {
        if (why) *why = reason;
        return HeavenfallSource{};
    };
    KeyValues kv;
    std::string error;
    if (!fs::exists(root / "current.ini")) return no("not installed");
    if (!ReadKv(root / "current.ini", &kv, &error)) return no(error);
    HeavenfallSource s{kv["tag"], kv["commit"], kv["installed_at"], kv["repository"], {}};
    const fs::path dir = root / "versions" / s.commit;
    if (s.commit.size() != 40 || !fs::is_directory(dir)) return no("installed files are missing");
    if (std::string bad = Invalid(dir); !bad.empty()) return no(bad);
    std::string out;
    if (!Git({"-C", dir.string(), "rev-parse", "HEAD"}, &out) || out.substr(0, 40) != s.commit)
        return no("installed commit does not match its record");
    if (!Git({"-C", dir.string(), "status", "--porcelain", "--untracked-files=no"}, &out) || !out.empty())
        return no("installed files were modified");
    s.path = dir;
    return s;
}

SyncResult SyncHeavenfallSource(const fs::path& root, std::string* message, const std::string& url) {
    const HeavenfallSource have = LoadHeavenfallSource(root);
    std::string out;
    if (!Git({"ls-remote", "--tags", url}, &out)) {
        *message = "Upstream is unreachable: " + out;
        return have.valid() ? SyncResult::Offline : SyncResult::Failed;
    }
    const Tag tag = Newest(out);
    if (tag.name.empty()) {
        *message = "Upstream has no release tags";
        return SyncResult::Failed;
    }
    if (have.valid() && have.commit == tag.commit) {
        *message = "Heavenfall is already up to date.";
        return SyncResult::UpToDate;
    }
    std::error_code ec;
    const fs::path staging = root / ("staging-" + std::to_string(getpid()));
    auto fail = [&](const std::string& reason) {
        fs::remove_all(staging, ec);
        *message = reason;
        return SyncResult::Failed;
    };
    fs::create_directories(root / "versions", ec);
    if (ec) return fail("cannot create " + root.string() + ": " + ec.message());
    fs::remove_all(staging, ec);
    if (fs::space(root, ec).available < (512ull << 20)) return fail("less than 512 MiB free");
    if (!Git({"clone", "--depth", "1", "--branch", tag.name, url, staging.string()}, &out))
        return fail("download failed: " + out);
    if (!Git({"-C", staging.string(), "rev-parse", "HEAD"}, &out) || out.substr(0, 40) != tag.commit)
        return fail("the download is not the commit of " + tag.name);
    if (std::string bad = Invalid(staging); !bad.empty()) return fail(tag.name + " refused: " + bad);

    const fs::path dest = root / "versions" / tag.commit;
    fs::remove_all(dest, ec);  // (only ever a broken or unrecorded copy: a good one was "up to date" above)
    fs::rename(staging, dest, ec);
    if (ec) return fail("cannot install: " + ec.message());
    char now[32] = {};
    const std::time_t t = std::time(nullptr);
    std::strftime(now, sizeof now, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
    std::string error;
    if (!WriteKv(root / "current.ini",
                 {{"tag", tag.name}, {"commit", tag.commit}, {"installed_at", now}, {"repository", url}}, &error))
        return fail(error);
    *message = (have.valid() ? "Heavenfall updated to " : "Heavenfall installed: ") + tag.name;
    return have.valid() ? SyncResult::Updated : SyncResult::Installed;
}

}  // namespace linux_port
