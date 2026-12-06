#include "util/process.hpp"

#include <cerrno>
#include <csignal>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace profiler
{

ProcessResult run_process(const ProcessOptions& options)
{
    ProcessResult result;
    if (options.argv.empty())
    {
        return result;
    }

    int pipe_fds[2];
    if (pipe2(pipe_fds, O_CLOEXEC) != 0)
    {
        return result;
    }

    std::vector<char*> argv;
    for (const std::string& arg : options.argv)
    {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0)
    {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return result;
    }

    if (pid == 0)
    {
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(pipe_fds[1], STDERR_FILENO);
        const int null_fd = open("/dev/null", O_RDONLY);
        if (null_fd >= 0)
        {
            dup2(null_fd, STDIN_FILENO);
        }
        for (const auto& [key, value] : options.environment)
        {
            setenv(key.c_str(), value.c_str(), 1);
        }
        if (!options.working_directory.empty() && chdir(options.working_directory.c_str()) != 0)
        {
            _exit(126);
        }
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(pipe_fds[1]);
    std::string pending;
    char buffer[4096];
    bool terminated = false;

    const auto emit_lines = [&](bool flush_tail)
    {
        std::size_t newline;
        while ((newline = pending.find('\n')) != std::string::npos)
        {
            if (options.on_line)
            {
                options.on_line(std::string_view(pending).substr(0, newline));
            }
            pending.erase(0, newline + 1);
        }
        if (flush_tail && !pending.empty())
        {
            if (options.on_line)
            {
                options.on_line(pending);
            }
            pending.clear();
        }
    };

    for (;;)
    {
        if (!terminated && options.cancel != nullptr && options.cancel->load())
        {
            kill(pid, SIGTERM);
            terminated = true;
            result.cancelled = true;
        }

        pollfd descriptor{pipe_fds[0], POLLIN, 0};
        const int ready = poll(&descriptor, 1, 100);
        if (ready < 0 && errno != EINTR)
        {
            break;
        }
        if (ready > 0)
        {
            const ssize_t n = read(pipe_fds[0], buffer, sizeof buffer);
            if (n <= 0)
            {
                break;
            }
            pending.append(buffer, static_cast<std::size_t>(n));
            emit_lines(false);
        }
    }
    emit_lines(true);
    close(pipe_fds[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    result.started = !(WIFEXITED(status) && WEXITSTATUS(status) == 127);
    result.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return result;
}

} // namespace profiler
