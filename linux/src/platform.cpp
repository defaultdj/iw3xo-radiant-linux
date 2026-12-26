#include "iw3xo/platform.hpp"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace iw3xo::platform {
namespace {

std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
}

std::string home_directory() {
    std::string home = environment("HOME");
    if (!home.empty()) {
        return home;
    }
    const char* passwd_home = std::getenv("USERPROFILE");
    if (passwd_home != nullptr && *passwd_home != '\0') {
        return passwd_home;
    }
    throw std::runtime_error("cannot determine the home directory; set HOME");
}

std::string xdg_directory(const char* variable, const std::string& fallback) {
    const std::string configured = environment(variable);
    if (!configured.empty()) {
        return configured;
    }
    return (std::filesystem::path(home_directory()) / fallback).string();
}

} // namespace

Paths detect_paths() {
    Paths paths;
    paths.home = home_directory();
    paths.config = (std::filesystem::path(xdg_directory("XDG_CONFIG_HOME", ".config")) /
                    "iw3xo-radiant")
                       .string();
    paths.data = (std::filesystem::path(xdg_directory("XDG_DATA_HOME", ".local/share")) /
                  "iw3xo-radiant")
                     .string();
    paths.cod4_root = environment("COD4_ROOT");
    return paths;
}

std::string executable_version() {
#ifdef IW3XO_VERSION
    return IW3XO_VERSION;
#else
    return "native-development";
#endif
}

} // namespace iw3xo::platform
