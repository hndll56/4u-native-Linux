// The port's game options (the keys Windows and Android keep in <user>/mh4u.ini; port/src/hooks.cpp reads them when
// the game starts). Only options the player has chosen are written; every other line of the file stays.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace linux_port {

struct GameOption {
    const char* key;
    const char* label;
    std::vector<const char*> values;  // values[0] is what the game does without the key
};
const std::vector<GameOption>& GameOptions();
const GameOption* FindGameOption(const std::string& key);
// The chosen options as mh4u.ini lines, with `pace` added when a frame rate needs it.
bool WriteGameOptions(const std::filesystem::path& user_dir, const std::map<std::string, std::string>& chosen,
                      std::string* error);

// The pacing options a game runs with. "fps" and "steady" are always given: the launcher shows 60 and off before the
// player picks anything, so those must be what the game gets (an older steady=on left in mh4u.ini would lock the game
// at 30). `limiter` (the launcher's frame limiter, 0: off) lowers the game's own cap.
std::map<std::string, std::string> PacedGameOptions(std::map<std::string, std::string> chosen, int limiter);

// The emulated LCD's rate for a display of `display_hz`: the display's own with VSync on and about 60 Hz (the 3DS's
// 59.83 Hz beats against it and repeats a picture every few seconds), else "0" (the 3DS's).
std::string MatchedRefreshRate(float display_hz, bool vsync);

}  // namespace linux_port
