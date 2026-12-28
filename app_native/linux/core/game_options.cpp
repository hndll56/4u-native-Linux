#include "core/game_options.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace linux_port {

const std::vector<GameOption>& GameOptions() {
    static const std::vector<GameOption> options = {
        {"fps", "Game frame rate cap (0 = game's own)", {"60", "0", "30", "90", "120", "144"}},
        {"steady", "Steady frame rate", {"off", "on"}},
        {"widescreen", "Widescreen", {"16:9", "off", "16:10", "21:9", "32:9"}},
        {"hud_edges", "HUD at the screen's edges", {"on", "off"}},
        {"hud_anchor", "HUD anchor", {"whole", "16:9", "21:9", "32:9"}},
        {"hud_size", "HUD size %", {"100", "90", "80", "70", "60"}},
        {"fov", "Field of view", {"1", "0.75", "1.25", "1.5", "2"}},
        {"antialiasing", "Game anti-aliasing", {"on", "off"}},
        {"bloom", "Bloom", {"off", "on"}},
        {"motion_blur", "Motion blur", {"on", "off"}},
        {"depth_of_field", "Depth of field", {"off", "on"}},
        {"radial_blur", "Radial blur", {"on", "off"}},
        {"haze", "Heat haze", {"on", "off"}},
        {"dither", "Dither pattern", {"off", "on"}},
        {"effects", "Effects", {"on", "off"}},
        {"grass", "Grass", {"on", "off"}},
        {"stereo_3d", "Second 3D pass", {"off", "on"}}};
    return options;
}

const GameOption* FindGameOption(const std::string& key) {
    for (const GameOption& o : GameOptions()) {
        if (key == o.key) return &o;
    }
    return nullptr;
}

std::map<std::string, std::string> PacedGameOptions(std::map<std::string, std::string> chosen, int limiter) {
    chosen.try_emplace("fps", "60");
    chosen.try_emplace("steady", "off");
    if (limiter > 0) {
        const int limit = std::max(limiter, 20);  // (lower than this the game is not playable)
        const int cap = std::atoi(chosen["fps"].c_str());  // (0: the game's own)
        chosen["fps"] = std::to_string(cap > 0 ? std::min(cap, limit) : limit);
    }
    return chosen;
}

std::string MatchedRefreshRate(float display_hz, bool vsync) {
    if (!vsync || display_hz < 59.0f || display_hz > 61.0f) return "0";
    char text[32];
    std::snprintf(text, sizeof text, "%.3f", display_hz);
    return text;
}

bool WriteGameOptions(const std::filesystem::path& user_dir, const std::map<std::string, std::string>& chosen,
                      std::string* error) {
    if (chosen.empty()) return true;
    std::map<std::string, std::string> set = chosen;
    const bool paced = (set.count("fps") && set["fps"] != "0") || (set.count("steady") && set["steady"] == "on");
    if (set.count("fps") || set.count("steady")) set["pace"] = paced ? "vblank" : "limiter";

    const std::filesystem::path file = user_dir / "mh4u.ini";
    std::vector<std::string> lines;
    {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) lines.push_back(line);
    }
    auto trim = [](std::string s) {
        const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    std::map<std::string, std::string> missing = set;
    for (std::string& line : lines) {
        const auto eq = line.find('=');
        const std::string key = eq == std::string::npos ? "" : trim(line.substr(0, eq));
        const auto it = set.find(key);
        if (it == set.end() || trim(line).front() == '#') continue;
        line = key + " = " + it->second;
        missing.erase(key);
    }
    for (const auto& [key, value] : missing) lines.push_back(key + " = " + value);

    std::error_code ec;
    std::filesystem::create_directories(user_dir, ec);
    const std::filesystem::path temp = file.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        for (const std::string& line : lines) out << line << '\n';
        out.flush();
        if (!out) {
            if (error) *error = "could not write " + temp.string();
            return false;
        }
    }
    std::filesystem::rename(temp, file, ec);
    if (ec && error) *error = "could not replace " + file.string() + ": " + ec.message();
    return !ec;
}

}  // namespace linux_port
