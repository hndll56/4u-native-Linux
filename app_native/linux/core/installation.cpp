#include "core/installation.h"

#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace linux_port {
namespace fs = std::filesystem;
namespace {

bool OnPath(const std::string& program) {
    if (program.find('/') != std::string::npos) return ::access(program.c_str(), X_OK) == 0;
    const char* path = std::getenv("PATH");
    std::istringstream dirs(path ? path : "");
    for (std::string dir; std::getline(dirs, dir, ':');) {
        if (!dir.empty() && ::access((fs::path(dir) / program).c_str(), X_OK) == 0) return true;
    }
    return false;
}

// A prepared folder reads the game from the player's own dumps (source.txt): they must still be there.
std::string CheckSources(const fs::path& game_dir) {
    std::ifstream in(game_dir / "source.txt");
    for (std::string line; std::getline(in, line);) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        if (key != "base" && key != "update") continue;
        const fs::path file = line.substr(eq + 1);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec) || ::access(file.c_str(), R_OK) != 0) {
            return "the " + std::string(key == "base" ? "base game" : "update") +
                   " file is no longer readable: " + file.string();
        }
    }
    return {};
}

}  // namespace

Installation CheckInstallation(const fs::path& profiles, const std::string& preferred) {
    Installation out;
    const std::vector<Profile> all = ListProfiles(profiles);
    const Profile* chosen = nullptr;
    for (const Profile& p : all) {
        if (p.id == preferred) chosen = &p;
    }
    for (const Profile& p : all) {
        if (!chosen && CheckGameDir(p.game_dir).empty() && CheckCodeLibrary(p.code_lib).empty()) chosen = &p;
    }
    if (!chosen && !all.empty()) chosen = &all.front();
    if (!chosen) {
        out.files_problem = "no game has been prepared yet";
        out.runtime_problem = "no game code has been built yet";
        return out;
    }
    out.profile = *chosen;
    out.files_problem = CheckGameDir(chosen->game_dir);
    if (out.files_problem.empty()) out.files_problem = CheckSources(chosen->game_dir);
    out.files = out.files_problem.empty() ? FilesState::Ready : FilesState::Invalid;
    out.runtime_problem = CheckCodeLibrary(chosen->code_lib);
    return out;
}

std::vector<std::string> MissingDependencies(const fs::path& tools, const std::string& python,
                                             const std::string& compiler, bool fetch_compiler) {
    std::vector<std::string> out;
    std::error_code ec;
    if (!OnPath(python)) out.push_back("Python 3 was not found (Arch: sudo pacman -S python).");
    if (!fs::is_regular_file(tools / "build_game.py", ec)) {
        out.push_back("build_game.py is not in " + tools.string() + " (Settings > System > Tools folder).");
    }
    if (!compiler.empty()) {
        if (!OnPath(compiler)) out.push_back("The compiler set in Settings was not found: " + compiler);
    } else if (!fetch_compiler && !OnPath("clang") && !OnPath("cc")) {
        out.push_back("No C compiler was found (Arch: sudo pacman -S clang).");
    }
    return out;
}

fs::path DefaultToolsDir(const fs::path& source_tools, fs::path bin_dir) {
    std::error_code ec;
    if (const char* env = std::getenv("MH4U_TOOLS_DIR"); env != nullptr && *env != '\0') return env;
    if (bin_dir.empty()) bin_dir = fs::read_symlink("/proc/self/exe", ec).parent_path();
    const fs::path installed = bin_dir.parent_path() / "share/mh4u-linux/mh4n/tools";
    if (!bin_dir.empty() && fs::is_regular_file(installed / "build_game.py", ec)) return installed;
    return source_tools;
}

std::string DiskSpaceProblem(const fs::path& where, std::uintmax_t need_bytes) {
    std::error_code ec;
    fs::path at = where;
    while (!at.empty() && at != at.parent_path() && !fs::exists(at, ec)) at = at.parent_path();
    const fs::space_info space = fs::space(at, ec);
    if (ec || space.available >= need_bytes) return {};  // (unknown: the build itself will say)
    return "not enough free space in " + at.string() + ": " + std::to_string(space.available >> 20) + " MB free, " +
           std::to_string(need_bytes >> 20) + " MB needed";
}

}  // namespace linux_port
