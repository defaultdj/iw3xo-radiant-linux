#pragma once

#include "iw3xo/process.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace iw3xo::build {

struct MapOptions {
    std::filesystem::path source_map;
    std::filesystem::path output_directory;
    std::filesystem::path map_compiler = "cod4map";
    std::filesystem::path light_compiler = "cod4rad";
    bool compile_bsp = true;
    bool compile_light = true;
    bool cleanup = true;
    std::vector<std::string> bsp_options;
    std::vector<std::string> light_options;
    process::OutputCallback output_callback;
};

struct MapStep {
    std::string stage;
    process::Result result;
};

struct MapResult {
    std::vector<MapStep> steps;
    int exit_code = 1;
};

// Runs the native map/light compiler pipeline without a command interpreter.
// The compiler programs must be native executables; this function does not
// emulate or launch Windows batch files. Artifacts are left in place on a
// failed step so they can be inspected.
MapResult compile_map(const MapOptions& options);

} // namespace iw3xo::build
