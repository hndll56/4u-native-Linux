// XDG base directories for the unofficial Linux version (its own name: see ADDITIONAL-TERMS).
#pragma once
#include <cstdlib>
#include <filesystem>

namespace linux_port {

inline constexpr const char* kDirName = "mh4u-linux-unofficial";

// $variable if it is an absolute path (the XDG specification says to ignore relative ones), else $HOME/fallback.
// Empty when neither is usable.
inline std::filesystem::path XdgDir(const char* variable, const char* fallback) {
    const char* value = std::getenv(variable);
    if (value != nullptr && value[0] == '/') {
        return std::filesystem::path(value) / kDirName;
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || home[0] != '/') {
        return {};
    }
    return std::filesystem::path(home) / fallback / kDirName;
}

inline std::filesystem::path ConfigDir() { return XdgDir("XDG_CONFIG_HOME", ".config"); }
inline std::filesystem::path DataDir() { return XdgDir("XDG_DATA_HOME", ".local/share"); }
inline std::filesystem::path StateDir() { return XdgDir("XDG_STATE_HOME", ".local/state"); }
inline std::filesystem::path CacheDir() { return XdgDir("XDG_CACHE_HOME", ".cache"); }

}  // namespace linux_port
