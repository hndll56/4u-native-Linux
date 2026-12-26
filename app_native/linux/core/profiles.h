// Game profiles: one folder each under $XDG_DATA_HOME/.../profiles/, with profile.ini. A prepared profile keeps its
// game files and code library inside (stored relative); an added one refers to the player's own folders.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace linux_port {

struct Profile {
    std::string id;    // the folder's name
    std::string name;  // any text
    std::filesystem::path game_dir, code_lib, user_dir;  // absolute; user_dir empty: the shared one
    std::string description;
    std::string notes;
    std::string region;           // optional metadata (e.g. USA, EUR, JPN)
    std::string version;          // optional version string (e.g. 1.1)
    std::string last_played;      // ISO-like timestamp or empty
    int64_t playtime_seconds = 0;
    bool favorite = false;
    bool prepared = false;
    std::string problem;  // why it cannot be launched; empty: it can
};

std::string CheckGameDir(const std::filesystem::path& dir);      // "" or what is missing
std::string CheckCodeLibrary(const std::filesystem::path& lib);  // "" or what is wrong
std::string MakeProfileId(const std::filesystem::path& profiles, const std::string& name);
std::vector<Profile> ListProfiles(const std::filesystem::path& profiles);
bool WriteProfile(const std::filesystem::path& folder, const Profile& profile, std::string* error);
bool RemoveProfile(const std::filesystem::path& profiles, const std::string& id, std::string* error);
bool RecordProfileSession(const std::filesystem::path& profiles, const std::string& id,
                          int64_t added_seconds, std::string* error);
// A profile for a game folder and library that already exist; neither is copied or changed.
bool AddExistingProfile(const std::filesystem::path& profiles, const std::string& name,
                        const std::filesystem::path& game_dir, const std::filesystem::path& code_lib, std::string* id,
                        std::string* error);

// Formats seconds into e.g. "0m", "42m", "3h 15m".
std::string FormatPlaytime(int64_t seconds);

}  // namespace linux_port
