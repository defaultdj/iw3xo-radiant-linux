#include "iw3xo/build.hpp"

#include "iw3xo/text.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace iw3xo::build {
namespace {

namespace fs = std::filesystem;

fs::path source_parent(const fs::path& source) {
    const fs::path parent = source.parent_path();
    return parent.empty() ? fs::path(".") : parent;
}

void require_source_map(const fs::path& source) {
    std::error_code error;
    if (!fs::is_regular_file(source, error)) {
        if (error) {
            throw std::runtime_error("cannot inspect source map '" + source.string() +
                                     "': " + error.message());
        }
        throw std::runtime_error("source map is not a regular file: '" + source.string() + "'");
    }
    // Use the same file-safety checks as the other native commands. In
    // particular, this rejects directories and special files before any child
    // process is started.
    static_cast<void>(text::read_file(source.string()));
}

bool same_file(const fs::path& left, const fs::path& right) {
    std::error_code error;
    const bool right_exists = fs::exists(right, error);
    if (error) {
        throw std::runtime_error("cannot inspect '" + right.string() +
                                 "': " + error.message());
    }
    if (!right_exists) {
        return false;
    }
    const bool same = fs::equivalent(left, right, error);
    if (error) {
        throw std::runtime_error("cannot compare '" + left.string() + "' and '" +
                                 right.string() + "': " + error.message());
    }
    return same;
}

void copy_file_safely(const fs::path& source, const fs::path& destination) {
    if (same_file(source, destination)) {
        return;
    }
    std::error_code error;
    fs::copy_file(source, destination, fs::copy_options::overwrite_existing, error);
    if (error) {
        throw std::runtime_error("cannot copy '" + source.string() + "' to '" +
                                 destination.string() + "': " + error.message());
    }
}

void remove_if_exists(const fs::path& path) {
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (error) {
        if (error == std::errc::no_such_file_or_directory) {
            return;
        }
        throw std::runtime_error("cannot inspect '" + path.string() +
                                 "': " + error.message());
    }
    if (!fs::exists(status)) {
        return;
    }
    if (fs::is_directory(status)) {
        throw std::runtime_error("refusing to remove directory during cleanup: '" +
                                 path.string() + "'");
    }
    const bool removed = fs::remove(path, error);
    if (error) {
        throw std::runtime_error("cannot remove '" + path.string() +
                                 "': " + error.message());
    }
    static_cast<void>(removed);
}

void move_line_file(const fs::path& output_base, const fs::path& source_directory) {
    const fs::path line = output_base.string() + ".lin";
    std::error_code error;
    if (!fs::exists(line, error)) {
        if (error) {
            throw std::runtime_error("cannot inspect '" + line.string() +
                                     "': " + error.message());
        }
        return;
    }
    const fs::path destination = source_directory / line.filename();
    if (same_file(line, destination)) {
        return;
    }
    if (fs::exists(destination, error)) {
        if (error) {
            throw std::runtime_error("cannot inspect '" + destination.string() +
                                     "': " + error.message());
        }
        throw std::runtime_error("refusing to overwrite existing line file '" +
                                 destination.string() + "'");
    }
    fs::rename(line, destination, error);
    if (error) {
        throw std::runtime_error("cannot move '" + line.string() + "' to '" +
                                 destination.string() + "': " + error.message());
    }
}

void cleanup(const fs::path& output_base, const fs::path& source_directory) {
    remove_if_exists(output_base.string() + ".map");
    remove_if_exists(output_base.string() + ".d3dprt");
    remove_if_exists(output_base.string() + ".d3dpoly");
    remove_if_exists(output_base.string() + ".vclog");
    remove_if_exists(output_base.string() + ".grid");
    move_line_file(output_base, source_directory);
}

process::Result run_step(const std::string& stage, const std::vector<std::string>& arguments,
                         const MapOptions& options, MapResult& result) {
    if (options.output_callback) {
        std::cout << "[CSTATUS] " << stage << '\n';
    }
    process::Options process_options;
    process_options.output_callback = options.output_callback;
    result.steps.push_back(MapStep{stage, {}});
    result.steps.back().result = process::run(arguments, process_options);
    result.exit_code = result.steps.back().result.exit_code;
    return result.steps.back().result;
}

} // namespace

MapResult compile_map(const MapOptions& options) {
    if (!options.compile_bsp && !options.compile_light) {
        throw std::invalid_argument("map build requires at least one compilation stage");
    }
    require_source_map(options.source_map);
    if (options.output_directory.empty()) {
        throw std::invalid_argument("map build requires an output directory");
    }
    if (options.source_map.extension() != ".map") {
        throw std::invalid_argument("map build source must have a .map extension");
    }

    const fs::path source_directory = source_parent(options.source_map);
    std::error_code error;
    if (fs::equivalent(source_directory, options.output_directory, error)) {
        throw std::invalid_argument("output directory must differ from the source map directory");
    }
    if (error) {
        // equivalent() reports an error when the destination does not exist;
        // that is expected and is checked again after creating it below.
        error.clear();
    }
    fs::create_directories(options.output_directory, error);
    if (error) {
        throw std::runtime_error("cannot create output directory '" +
                                 options.output_directory.string() +
                                 "': " + error.message());
    }
    if (fs::equivalent(source_directory, options.output_directory, error)) {
        throw std::invalid_argument("output directory must differ from the source map directory");
    }
    if (error) {
        throw std::runtime_error("cannot compare source and output directories: " +
                                 error.message());
    }

    const fs::path stem = options.source_map.stem();
    if (stem.empty()) {
        throw std::invalid_argument("source map has an empty name");
    }
    const fs::path output_base = options.output_directory / stem;
    const fs::path output_map = output_base.string() + ".map";
    copy_file_safely(options.source_map, output_map);

    // The original batch script copies an optional light grid beside the map.
    // Keep that behavior, but never touch the source grid itself.
    if (options.compile_light) {
        const fs::path source_grid = source_directory / (stem.string() + ".grid");
        std::error_code grid_error;
        const bool grid_exists = fs::exists(source_grid, grid_error);
        if (grid_error) {
            throw std::runtime_error("cannot inspect light grid '" + source_grid.string() +
                                     "': " + grid_error.message());
        }
        if (grid_exists) {
            if (!fs::is_regular_file(source_grid, grid_error)) {
                if (grid_error) {
                    throw std::runtime_error("cannot inspect light grid '" + source_grid.string() +
                                             "': " + grid_error.message());
                }
                throw std::runtime_error("light grid is not a regular file: '" +
                                         source_grid.string() + "'");
            }
            copy_file_safely(source_grid, output_base.string() + ".grid");
        }
    }

    MapResult result;
    if (options.compile_bsp) {
        std::vector<std::string> arguments{
            options.map_compiler.string(), "-platform", "pc", "-loadFrom",
            options.source_map.string()};
        arguments.insert(arguments.end(), options.bsp_options.begin(), options.bsp_options.end());
        arguments.push_back(output_base.string());
        const auto step = run_step("Compiling BSP", arguments, options, result);
        if (step.exit_code != 0) {
            return result;
        }
    }

    if (options.compile_light) {
        std::vector<std::string> arguments{options.light_compiler.string(), "-platform", "pc"};
        arguments.insert(arguments.end(), options.light_options.begin(), options.light_options.end());
        arguments.push_back(output_base.string());
        const auto step = run_step("Compiling light", arguments, options, result);
        if (step.exit_code != 0) {
            return result;
        }
    }

    if (options.cleanup) {
        cleanup(output_base, source_directory);
    }
    result.exit_code = 0;
    return result;
}

} // namespace iw3xo::build
