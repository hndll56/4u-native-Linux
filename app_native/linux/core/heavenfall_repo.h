// Heavenfall source manager: installs the newest release tag of the upstream repository, keeps the previous one
// until the new one is verified, and works offline. Blocking: call it off the UI thread.
#pragma once
#include <filesystem>
#include <string>

namespace linux_port {

inline constexpr const char* kHeavenfallUpstream = "https://github.com/popzol/4u-heavenfall-mod-beta.git";

struct HeavenfallSource {
    std::string tag, commit, installed_at, repository;
    std::filesystem::path path;
    bool valid() const { return !path.empty(); }
};

enum class SyncResult { Installed, Updated, UpToDate, Offline, Failed };

// The installed source if it is whole and unmodified; else an invalid one with *why. No network.
HeavenfallSource LoadHeavenfallSource(const std::filesystem::path& root, std::string* why = nullptr);

// Installs or updates `root` from `url`. On Offline and Failed the installed source is left as it was.
SyncResult SyncHeavenfallSource(const std::filesystem::path& root, std::string* message,
                                const std::string& url = kHeavenfallUpstream);

}  // namespace linux_port
