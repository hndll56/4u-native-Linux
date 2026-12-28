// The runner's command line for a profile and the settings.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "core/profiles.h"
#include "core/settings.h"

namespace linux_port {

// Creates the save folder (the profile's, else `shared_user`). Empty with *error when the profile cannot be launched.
std::vector<std::string> LaunchArgs(const Profile& profile, const Settings& settings,
                                    const std::filesystem::path& shared_user, bool has_audio, std::string* error);

// The runtime settings the Windows app sets before a game (pc_main.cpp). A value
// already in the environment stays.
void SetRuntimeDefaults();

}  // namespace linux_port
