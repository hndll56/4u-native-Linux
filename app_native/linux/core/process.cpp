#include "core/process.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <fstream>

extern char** environ;

namespace linux_port {

bool RunProcess(std::vector<std::string> args, const std::atomic<bool>& cancel,
                const std::function<void(const std::string&)>& line, const std::filesystem::path& log_file,
                std::string* error) {
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    int pipe_fd[2];
    if (::pipe2(pipe_fd, O_CLOEXEC) != 0) {
        *error = std::string("pipe: ") + std::strerror(errno);
        return false;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, pipe_fd[1], 1);
    posix_spawn_file_actions_adddup2(&actions, pipe_fd[1], 2);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);  // (its own group: cancelling ends the compilers too)
    posix_spawnattr_setpgroup(&attr, 0);
    pid_t child = 0;
    const int spawned = ::posix_spawnp(&child, argv[0], &actions, &attr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    ::close(pipe_fd[1]);
    if (spawned != 0) {
        ::close(pipe_fd[0]);
        *error = "cannot run " + args[0] + ": " + std::strerror(spawned);
        return false;
    }
    ::fcntl(pipe_fd[0], F_SETFL, O_NONBLOCK);

    std::ofstream log;
    if (!log_file.empty()) log.open(log_file, std::ios::app);
    std::string pending, last;
    auto drain = [&] {
        char buffer[4096];
        for (ssize_t n; (n = ::read(pipe_fd[0], buffer, sizeof buffer)) > 0;) {
            if (log) log.write(buffer, n).flush();
            pending.append(buffer, static_cast<size_t>(n));
            for (size_t end; (end = pending.find_first_of("\r\n")) != std::string::npos; pending.erase(0, end + 1)) {
                if (end > 0) line(last = pending.substr(0, end));
            }
        }
    };
    int status = 0;
    std::chrono::steady_clock::time_point asked{};
    for (;;) {
        pollfd p{pipe_fd[0], POLLIN, 0};
        ::poll(&p, 1, 100);
        drain();
        if (cancel) {
            const auto now = std::chrono::steady_clock::now();
            if (asked == std::chrono::steady_clock::time_point{}) {
                asked = now;
                ::kill(-child, SIGTERM);
            } else if (now - asked > std::chrono::seconds(3)) {
                ::kill(-child, SIGKILL);
            }
        }
        // (WNOWAIT: the child stays a zombie, so its group id cannot be reused before the group is signalled)
        siginfo_t info{};
        if (::waitid(P_PID, child, &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid == child) break;
        if (p.revents & POLLHUP) ::usleep(20000);
    }
    if (cancel) ::kill(-child, SIGKILL);  // (whatever of the group outlived the script)
    ::waitpid(child, &status, 0);
    drain();
    ::close(pipe_fd[0]);
    if (!pending.empty()) line(last = pending);
    if (cancel) {
        *error = "cancelled";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        *error = args[0] + " failed: " + (last.empty() ? "no output" : last);
        return false;
    }
    return true;
}

}  // namespace linux_port
