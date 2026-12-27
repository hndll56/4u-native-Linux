// The one installation the launcher plays. It is stored as a profile folder (see profiles.h): the settings remember
// which one is current, so a new preparation never touches the one that works until it has succeeded.
#pragma once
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

}  // namespace linux_port
