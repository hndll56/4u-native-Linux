// A child process without a shell: stdout and stderr read line by line, cancellable with its whole process group.
#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace linux_port {

// True if `args` ran and exited 0. On failure *error says why (the last line of output, or "cancelled").
// `log_file` (may be empty) gets the raw output appended.
bool RunProcess(std::vector<std::string> args, const std::atomic<bool>& cancel,
                const std::function<void(const std::string&)>& line, const std::filesystem::path& log_file,
                std::string* error);

}  // namespace linux_port
