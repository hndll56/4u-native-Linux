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

}  // namespace linux_port
