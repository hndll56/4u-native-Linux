// "key = value" files (settings, profiles): read leniently, written atomically.
#pragma once
#include <filesystem>
#include <map>
#include <string>

namespace linux_port {

using KeyValues = std::map<std::string, std::string>;

// False only if the file exists and cannot be read. A missing file is an empty map.
bool ReadKv(const std::filesystem::path& path, KeyValues* out, std::string* error);
// Writes a temporary file beside `path`, flushes it to disk and renames it over `path`.
bool WriteKv(const std::filesystem::path& path, const KeyValues& values, std::string* error);

}  // namespace linux_port
