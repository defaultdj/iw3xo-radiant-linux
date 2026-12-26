#pragma once

#include <string>

namespace iw3xo::platform {

struct Paths {
    std::string home;
    std::string config;
    std::string data;
    std::string cod4_root;
};

[[nodiscard]] Paths detect_paths();
[[nodiscard]] std::string executable_version();

} // namespace iw3xo::platform
