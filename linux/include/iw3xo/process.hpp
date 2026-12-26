#pragma once

#include <functional>
#include <string>
#include <vector>

namespace iw3xo::process {

struct Result {
    int exit_code = -1;
    int term_signal = 0;
    std::string output;
};

using OutputCallback = std::function<void(const std::string&)>;

struct Options {
    std::string working_directory;
    OutputCallback output_callback;
};

// Executes a program directly (never through a shell), captures stdout and
// stderr together, and returns the child's status. Arguments are passed as an
// argv array so paths and compiler options cannot be injected by a shell.
[[nodiscard]] Result run(const std::vector<std::string>& arguments,
                         const Options& options = {});

} // namespace iw3xo::process
