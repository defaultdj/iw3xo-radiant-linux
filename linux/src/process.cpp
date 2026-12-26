#include "iw3xo/process.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace iw3xo::process {
namespace {

[[noreturn]] void throw_errno(const std::string& operation, int error) {
    throw std::runtime_error(operation + ": " + std::strerror(error));
}

void reap_after_error(pid_t child, int descriptor) {
    if (descriptor >= 0) {
        ::close(descriptor);
    }
    ::kill(child, SIGTERM);
    while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) {
    }
}

} // namespace

Result run(const std::vector<std::string>& arguments, const Options& options) {
    if (arguments.empty() || arguments.front().empty()) {
        throw std::invalid_argument("cannot execute an empty program name");
    }

    int descriptors[2] = {-1, -1};
    if (::pipe(descriptors) != 0) {
        throw_errno("cannot create process output pipe", errno);
    }

    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for (const std::string& argument : arguments) {
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);

    const pid_t child = ::fork();
    if (child < 0) {
        const int error = errno;
        ::close(descriptors[0]);
        ::close(descriptors[1]);
        throw_errno("cannot fork process", error);
    }

    if (child == 0) {
        ::close(descriptors[0]);
        if (::dup2(descriptors[1], STDOUT_FILENO) < 0 ||
            ::dup2(descriptors[1], STDERR_FILENO) < 0) {
            _exit(126);
        }
        ::close(descriptors[1]);

        if (!options.working_directory.empty() &&
            ::chdir(options.working_directory.c_str()) != 0) {
            const int error = errno;
            ::dprintf(STDERR_FILENO, "cannot change working directory: %s\n",
                      std::strerror(error));
            _exit(126);
        }

        ::execvp(argv.front(), argv.data());
        const int error = errno;
        ::dprintf(STDERR_FILENO, "cannot execute '%s': %s\n", argv.front(),
                  std::strerror(error));
        _exit(127);
    }

    ::close(descriptors[1]);
    Result result;
    char buffer[8192];
    try {
        while (true) {
            const ssize_t count = ::read(descriptors[0], buffer, sizeof(buffer));
            if (count < 0) {
                if (errno == EINTR) {
                    continue;
                }
                throw_errno("cannot read process output", errno);
            }
            if (count == 0) {
                break;
            }
            const std::string chunk(buffer, static_cast<std::size_t>(count));
            result.output += chunk;
            if (options.output_callback) {
                options.output_callback(chunk);
            }
        }
    } catch (...) {
        reap_after_error(child, descriptors[0]);
        throw;
    }
    ::close(descriptors[0]);

    int status = 0;
    pid_t waited;
    do {
        waited = ::waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) {
        throw_errno("cannot wait for process", errno);
    }

    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.term_signal = WTERMSIG(status);
        result.exit_code = 128 + result.term_signal;
    }
    return result;
}

} // namespace iw3xo::process
