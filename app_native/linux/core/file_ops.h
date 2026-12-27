// File operations that report every failure and survive a crash: write aside, fsync, rename.
#pragma once
#include <filesystem>
#include <string>

namespace linux_port {

bool WriteFileDurable(const std::filesystem::path& file, const std::string& data, std::string* error);
bool CopyFileDurable(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error);
void SyncDir(const std::filesystem::path& dir);

// An exclusive advisory lock, released when destroyed or when the process dies.
class FileLock {
public:
    FileLock(const std::filesystem::path& file, bool wait);
    ~FileLock();
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    bool held() const { return fd_ >= 0; }

private:
    int fd_ = -1;
};

}  // namespace linux_port
