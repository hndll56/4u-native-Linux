#include "core/python_env.h"

#include <fstream>
#include <vector>

#include "core/file_ops.h"
#include "core/process.h"

namespace linux_port {
namespace fs = std::filesystem;
namespace {

std::string Slurp(const fs::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The release's exact pins of the two packages the builder needs (not its GUI and lint tools).
std::vector<std::string> Pins(const fs::path& requirements) {
    std::vector<std::string> out;
    std::ifstream in(requirements);
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("zstandard", 0) == 0 || line.rfind("numpy", 0) == 0)
            out.push_back(line.substr(0, line.find_first_of(" #;\r")));
    }
    return out;
}

}  // namespace

bool EnsurePythonEnv(const std::string& system_python, const fs::path& venv, const fs::path& requirements,
                     const std::atomic<bool>& cancel, const std::function<void(const std::string&)>& line,
                     const fs::path& log_file, std::string* python, std::string* error) {
    std::string last;
    auto run = [&](std::vector<std::string> args) {
        return RunProcess(std::move(args), cancel, [&](const std::string& l) { line(last = l); }, log_file, error);
    };
    const char* const imports = "import zstandard, numpy";
    if (!run({system_python, "-c",
              "import sys; print('%d.%d.%d' % sys.version_info[:3]); sys.exit(sys.version_info < (3, 10))"})) {
        *error = "Python 3.10 or newer is needed (tried \"" + system_python + "\"). " + *error;
        return false;
    }
    const std::vector<std::string> pins = Pins(requirements);
    std::string wanted = system_python + "\n" + last + "\n";
    for (const std::string& p : pins) wanted += p + "\n";

    const FileLock lock(venv.string() + ".lock", true);
    if (!lock.held()) {
        *error = "cannot lock " + venv.string();
        return false;
    }
    const fs::path bin = venv / "bin" / "python", marker = venv / ".mh4u-ready";
    std::error_code ec;
    if (fs::exists(bin, ec) && Slurp(marker) == wanted && run({bin.string(), "-c", imports})) {
        *python = bin.string();
        return true;
    }
    if (cancel) return false;

    // (a venv without the marker is one cut short, or one of a Python since upgraded: made again)
    std::string why;
    fs::remove_all(venv, ec);
    if (ec) {
        why = "cannot remove the old environment: " + ec.message();
    } else if (!run({system_python, "-m", "venv", venv.string()})) {
        why = "cannot create a virtual environment (Debian/Ubuntu: install python3-venv). " + *error;
    } else {
        auto pip = [&](const std::vector<std::string>& packages) {
            std::vector<std::string> args = {bin.string(), "-m", "pip", "install", "--disable-pip-version-check",
                                             "--no-input"};
            args.insert(args.end(), packages.begin(), packages.end());
            return run(args);
        };
        // (pinned first; the ranges of the release's pyproject.toml when a pin has no wheel for this Python)
        const bool installed = (!pins.empty() && pip(pins)) || (!cancel && pip({"zstandard>=0.22", "numpy>=1.24"}));
        if (!installed || !run({bin.string(), "-c", imports})) {
            why = "cannot install zstandard and numpy (check the internet connection and free disk space). " + *error;
        } else if (WriteFileDurable(marker, wanted, &why)) {
            *python = bin.string();
            return true;
        }
    }
    if (!cancel && run({system_python, "-c", imports})) {
        line("Using the system's Python packages: " + why);
        *python = system_python;
        error->clear();
        return true;
    }
    fs::remove_all(venv, ec);
    *error = cancel ? "cancelled" : why;
    return false;
}

}  // namespace linux_port
