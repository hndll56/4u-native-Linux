#include "core/kv_file.h"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <fstream>

namespace linux_port {

bool ReadKv(const std::filesystem::path& path, KeyValues* out, std::string* error) {
    out->clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) {
        return true;
    }
    std::ifstream in(path);
    if (ec || !in || !std::filesystem::is_regular_file(path, ec)) {
        *error = "cannot read " + path.string();
        return false;
    }
    for (std::string line; std::getline(in, line);) {
        const auto eq = line.find(" = ");
        if (line.empty() || line[0] == '#' || eq == std::string::npos) {
            continue;
        }
        (*out)[line.substr(0, eq)] = line.substr(eq + 3);
    }
    return true;
}

bool WriteKv(const std::filesystem::path& path, const KeyValues& values, std::string* error) {
    std::string text;
    for (const auto& [key, value] : values) {
        if (value.find('\n') != std::string::npos || key.find('\n') != std::string::npos) {
            *error = "a value with a line break cannot be saved: " + key;
            return false;
        }
        text += key + " = " + value + "\n";
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::string temp = path.string() + ".XXXXXX";
    const int fd = ec ? -1 : ::mkstemp(temp.data());
    bool ok = fd >= 0;
    for (size_t done = 0; ok && done < text.size();) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        ok = n > 0 || errno == EINTR;
        done += n > 0 ? static_cast<size_t>(n) : 0;
    }
    ok = ok && ::fsync(fd) == 0;
    if (fd >= 0) {
        ok = ::close(fd) == 0 && ok;
    }
    ok = ok && ::rename(temp.c_str(), path.c_str()) == 0;
    if (!ok) {
        *error = "cannot write " + path.string() + ": " + (ec ? ec.message() : std::string(std::strerror(errno)));
        if (fd >= 0) {
            ::unlink(temp.c_str());
        }
    }
    return ok;
}

}  // namespace linux_port
