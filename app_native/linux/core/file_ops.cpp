#include "core/file_ops.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <vector>

namespace linux_port {
namespace fs = std::filesystem;
namespace {

bool WriteAll(int fd, const char* data, size_t size) {
    for (size_t done = 0; done < size;) {
        const ssize_t n = ::write(fd, data + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

// `fill` writes the new content into a temporary file beside `to`, which then takes its place.
template <class Fill>
bool Replace(const fs::path& to, mode_t mode, Fill fill, std::string* error) {
    std::string temp = to.string() + ".XXXXXX";
    const int fd = ::mkstemp(temp.data());
    bool ok = fd >= 0 && fill(fd) && ::fchmod(fd, mode) == 0 && ::fsync(fd) == 0;
    int why = errno;
    if (fd >= 0 && ::close(fd) != 0 && ok) ok = false, why = errno;
    if (ok && ::rename(temp.c_str(), to.c_str()) != 0) ok = false, why = errno;
    if (!ok) {
        if (fd >= 0) ::unlink(temp.c_str());
        if (error) *error = "cannot write " + to.string() + ": " + std::strerror(why);
        return false;
    }
    SyncDir(to.parent_path());
    return true;
}

}  // namespace

void SyncDir(const fs::path& dir) {
    const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    ::fsync(fd);
    ::close(fd);
}

bool WriteFileDurable(const fs::path& file, const std::string& data, std::string* error) {
    return Replace(file, 0644, [&](int fd) { return WriteAll(fd, data.data(), data.size()); }, error);
}

bool CopyFileDurable(const fs::path& from, const fs::path& to, std::string* error) {
    const int in = ::open(from.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        if (error) *error = "cannot read " + from.string() + ": " + std::strerror(errno);
        return false;
    }
    struct stat info {};
    const mode_t mode = ::fstat(in, &info) == 0 ? info.st_mode & 0777 : 0644;
    const bool ok = Replace(to, mode, [&](int out) {
        std::vector<char> buffer(1 << 16);
        for (;;) {
            const ssize_t n = ::read(in, buffer.data(), buffer.size());
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return n == 0;
            if (!WriteAll(out, buffer.data(), static_cast<size_t>(n))) return false;
        }
    }, error);
    ::close(in);
    return ok;
}

FileLock::FileLock(const fs::path& file, bool wait) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fd_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd_ >= 0 && ::flock(fd_, LOCK_EX | (wait ? 0 : LOCK_NB)) != 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

FileLock::~FileLock() {
    if (fd_ >= 0) ::close(fd_);
}

}  // namespace linux_port
