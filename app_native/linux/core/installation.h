// The one installation the launcher plays. It is stored as a profile folder (see profiles.h): the settings remember
// which one is current, so a new preparation never touches the one that works until it has succeeded.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/game_source.h"
#include "core/profiles.h"

namespace linux_port {

enum class FilesState { Missing, Invalid, Ready };

struct Installation {
    FilesState files = FilesState::Missing;
    std::string files_problem;    // empty when Ready
    std::string runtime_problem;  // the code library; empty when it can be loaded
    Profile profile;              // id empty: nothing installed
    bool Ready() const { return files == FilesState::Ready && runtime_problem.empty(); }
};

// `preferred` if it still exists, else the first launchable profile (installs made before the single-game UI).
Installation CheckInstallation(const std::filesystem::path& profiles, const std::string& preferred);

// What stops build_game.py from running here; each line says what to install. Nothing is downloaded or run.
std::vector<std::string> MissingDependencies(const std::filesystem::path& tools, const std::string& python,
                                             const std::string& compiler, bool fetch_compiler);

// Where build_game.py is: MH4U_TOOLS_DIR; else beside an installed program (<bin>/../share/mh4u-linux/mh4n/tools);
// else `source_tools`, the tree it was compiled from. `bin_dir` empty: this program's own folder.
std::filesystem::path DefaultToolsDir(const std::filesystem::path& source_tools, std::filesystem::path bin_dir = {});

// Empty when the disk holding `where` (or its nearest existing parent) has `need_bytes` free, else what to say.
std::string DiskSpaceProblem(const std::filesystem::path& where, std::uintmax_t need_bytes);

}  // namespace linux_port
