#include "core/profiles.h"

#include <algorithm>
#include <charconv>
#include <ctime>
#include <fstream>

#include "core/kv_file.h"

namespace linux_port {
namespace fs = std::filesystem;

std::string CheckGameDir(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return "the game folder is missing: " + dir.string();
    for (const char* name : {"exheader.bin", "code.bin"}) {
        if (!fs::is_regular_file(dir / name, ec) || !std::ifstream(dir / name)) {
            return std::string(name) + " is missing or unreadable in " + dir.string();
        }
    }
    return {};
}

std::string CheckCodeLibrary(const fs::path& lib) {
    std::error_code ec;
    std::ifstream in(lib, std::ios::binary);
    char head[20] = {};
    if (!fs::is_regular_file(lib, ec) || !in.read(head, sizeof head)) {
        return "the code library is missing or unreadable: " + lib.string();
    }
    // 64-bit little-endian ELF, shared object, x86-64
    if (std::string(head, 4) != "\x7f" "ELF" || head[4] != 2 || head[5] != 1 || head[16] != 3 || head[18] != 62) {
        return "not a Linux x86-64 shared library: " + lib.string();
    }
    return {};
}

std::string MakeProfileId(const fs::path& profiles, const std::string& name) {
    std::string base;
    for (const char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            base += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else if (!base.empty() && base.back() != '-') {
            base += '-';
        }
        if (base.size() >= 40) break;
    }
    while (!base.empty() && base.back() == '-') base.pop_back();
    if (base.empty()) base = "game";
    std::string id = base;
    std::error_code ec;
    for (int n = 2; fs::exists(profiles / id, ec); ++n) id = base + "-" + std::to_string(n);
    return id;
}

std::vector<Profile> ListProfiles(const fs::path& profiles) {
    std::vector<Profile> out;
    std::error_code ec;
    for (fs::directory_iterator it(profiles, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string id = it->path().filename().string();
        KeyValues v;
        std::string error;
        if (id.empty() || id[0] == '.' || !fs::is_regular_file(it->path() / "profile.ini", ec)) continue;
        Profile p;
        p.id = id;
        if (!ReadKv(it->path() / "profile.ini", &v, &error)) {
            p.name = id;
            p.problem = error;
        } else {
            auto resolve = [&](const char* key) {
                const fs::path path = v[key];
                return path.empty() || path.is_absolute() ? path : it->path() / path;
            };
            p.name = v["name"].empty() ? id : v["name"];
            p.game_dir = resolve("game_dir");
            p.code_lib = resolve("code_lib");
            p.user_dir = resolve("user_dir");
            p.description = v["description"];
            p.notes = v["notes"];
            p.region = v["region"];
            p.version = v["version_label"];
            p.last_played = v["last_played"];
            p.favorite = v["favorite"] == "true";
            const std::string& pt = v["playtime_seconds"];
            if (!pt.empty()) {
                int64_t val = 0;
                auto [end_p, pec] = std::from_chars(pt.data(), pt.data() + pt.size(), val);
                if (pec == std::errc() && end_p == pt.data() + pt.size() && val >= 0) {
                    p.playtime_seconds = val;
                }
            }
            p.prepared = v["prepared"] == "true";
            p.problem = CheckGameDir(p.game_dir);
            if (p.problem.empty()) p.problem = CheckCodeLibrary(p.code_lib);
        }
        ec.clear();
        out.push_back(std::move(p));
    }
    std::sort(out.begin(), out.end(), [](const Profile& a, const Profile& b) {
        if (a.favorite != b.favorite) return a.favorite > b.favorite;
        return a.id < b.id;
    });
    return out;
}

bool WriteProfile(const fs::path& folder, const Profile& p, std::string* error) {
    return WriteKv(folder / "profile.ini",
                   {{"version", "2"}, {"name", p.name}, {"game_dir", p.game_dir.string()},
                    {"code_lib", p.code_lib.string()}, {"user_dir", p.user_dir.string()},
                    {"description", p.description}, {"notes", p.notes},
                    {"region", p.region}, {"version_label", p.version},
                    {"last_played", p.last_played},
                    {"playtime_seconds", std::to_string(std::max<int64_t>(0, p.playtime_seconds))},
                    {"favorite", p.favorite ? "true" : "false"},
                    {"prepared", p.prepared ? "true" : "false"}},
                   error);
}

bool RemoveProfile(const fs::path& profiles, const std::string& id, std::string* error) {
    if (id.empty() || id.find('/') != std::string::npos || id == "." || id == "..") {
        if (error) *error = "invalid profile id";
        return false;
    }
    const fs::path folder = profiles / id;
    std::error_code ec;
    if (!fs::exists(folder, ec)) {
        if (error) *error = "profile folder does not exist: " + folder.string();
        return false;
    }
    fs::remove_all(folder, ec);
    if (ec) {
        if (error) *error = "cannot remove profile: " + ec.message();
        return false;
    }
    return true;
}

bool RecordProfileSession(const fs::path& profiles, const std::string& id,
                          int64_t added_seconds, std::string* error) {
    const fs::path folder = profiles / id;
    for (Profile& p : ListProfiles(profiles)) {
        if (p.id != id) continue;
        p.playtime_seconds = std::max<int64_t>(0, p.playtime_seconds + std::max<int64_t>(0, added_seconds));
        std::time_t now = std::time(nullptr);
        std::tm tm{};
        localtime_r(&now, &tm);
        char buf[32];
        std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
        p.last_played = buf;
        return WriteProfile(folder, p, error);
    }
    if (error) *error = "profile not found: " + id;
    return false;
}

bool AddExistingProfile(const fs::path& profiles, const std::string& name, const fs::path& game_dir,
                        const fs::path& code_lib, std::string* id, std::string* error) {
    std::error_code ec;
    Profile p;
    p.name = name.empty() ? "Game" : name;
    p.game_dir = fs::absolute(game_dir, ec);
    p.code_lib = fs::absolute(code_lib, ec);
    *error = CheckGameDir(p.game_dir);
    if (error->empty()) *error = CheckCodeLibrary(p.code_lib);
    if (!error->empty()) return false;
    *id = MakeProfileId(profiles, p.name);
    return WriteProfile(profiles / *id, p, error);
}

std::string FormatPlaytime(int64_t seconds) {
    if (seconds < 60) return seconds > 0 ? "< 1m" : "0m";
    const int64_t total_min = seconds / 60;
    const int64_t hrs = total_min / 60;
    const int64_t mins = total_min % 60;
    if (hrs == 0) return std::to_string(mins) + "m";
    return std::to_string(hrs) + "h " + std::to_string(mins) + "m";
}

}  // namespace linux_port
