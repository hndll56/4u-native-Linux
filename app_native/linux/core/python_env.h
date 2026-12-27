// The launcher's own Python environment (venv) for Heavenfall's builder. The system Python is never changed.
#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

namespace linux_port {

// Sets `python` to an interpreter that has what `requirements` (Heavenfall's requirements.txt) lists of zstandard and
// numpy: the venv in `venv`, made or repaired as needed; the system one only if it has them and no venv can be made.
bool EnsurePythonEnv(const std::string& system_python, const std::filesystem::path& venv,
                     const std::filesystem::path& requirements, const std::atomic<bool>& cancel,
                     const std::function<void(const std::string&)>& line, const std::filesystem::path& log_file,
                     std::string* python, std::string* error);

}  // namespace linux_port
