// Real network test: makes the launcher's Python environment, reuses it, repairs it. Arguments: an empty
// directory and Heavenfall's requirements.txt.
#include <cstdio>
#include <filesystem>

#include "core/python_env.h"

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    namespace fs = std::filesystem;
    const fs::path venv = fs::absolute(argv[1]) / "venv";
    const std::atomic<bool> cancel{false};
    int failed = 0;
    auto run = [&](const std::string& system) {
        std::string python, error;
        const bool ok = linux_port::EnsurePythonEnv(system, venv, argv[2], cancel,
                                                    [](const std::string& l) { std::printf("  %s\n", l.c_str()); },
                                                    {}, &python, &error);
        std::printf("%s: %s%s\n", ok ? "ok" : "failed", python.c_str(), error.c_str());
        return ok && python == (venv / "bin/python").string();
    };
    failed += !run("python3");
    const auto made = fs::last_write_time(venv / ".mh4u-ready");
    failed += !run("python3");
    failed += fs::last_write_time(venv / ".mh4u-ready") != made;  // reused
    fs::remove(venv / ".mh4u-ready");                             // as a run cut short leaves it
    failed += !run("python3");
    failed += run("no-such-python");
    std::printf("%d failure(s)\n", failed);
    return failed != 0;
}
