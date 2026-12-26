#include "iw3xo/build.hpp"
#include "iw3xo/bsp.hpp"
#include "iw3xo/brushes.hpp"
#include "iw3xo/effects.hpp"
#include "iw3xo/entities.hpp"
#include "iw3xo/image.hpp"
#include "iw3xo/iwi.hpp"
#include "iw3xo/platform.hpp"
#include "iw3xo/process.hpp"
#include "iw3xo/text.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#ifdef IW3XO_GUI
int run_editor(int argc, char** argv, const char* path);
#endif

namespace {

using iw3xo::text::ParseError;

void help(std::ostream& output) {
    output <<
        "iw3xo-radiant native Linux core\n"
        "\n"
        "Usage:\n"
#ifdef IW3XO_GUI
        "  iw3xo-radiant [gui [FILE.map]]\n"
#endif
        "  iw3xo-radiant version\n"
        "  iw3xo-radiant paths\n"
        "  iw3xo-radiant entities list FILE\n"
        "  iw3xo-radiant entities layers FILE\n"
        "  iw3xo-radiant entities get FILE INDEX KEY\n"
        "  iw3xo-radiant entities set FILE INDEX KEY VALUE [-o OUTPUT]\n"
        "  iw3xo-radiant entities models FILE [--include-dynamic] [--include-prefabs]\n"
        "  iw3xo-radiant entities extract FILE [-o OUTPUT]\n"
        "  iw3xo-radiant entities validate FILE\n"
        "  iw3xo-radiant entities brushes FILE\n"
        "  iw3xo-radiant entities planes FILE\n"
        "  iw3xo-radiant bsp info FILE\n"
        "  iw3xo-radiant bsp lumps FILE\n"
        "  iw3xo-radiant bsp entities FILE\n"
        "  iw3xo-radiant bsp brushes FILE\n"
        "  iw3xo-radiant bsp validate FILE\n"
        "  iw3xo-radiant bsp export FILE -o OUTPUT.obj [--layered]\n"
        "  iw3xo-radiant effects info FILE\n"
        "  iw3xo-radiant effects validate FILE\n"
        "  iw3xo-radiant effects normalize FILE [-o OUTPUT]\n"
        "  iw3xo-radiant textures info FILE\n"
        "  iw3xo-radiant textures validate FILE\n"
        "  iw3xo-radiant textures export FILE -o OUTPUT.tga [--mip N] [--face N] [--slice N]\n"
        "  iw3xo-radiant map build FILE --output-dir DIR [--cod4map PATH] [--cod4rad PATH]\n"
        "      [--bsp-option OPT] [--light-option OPT] [--skip-bsp] [--skip-light]\n"
        "  iw3xo-radiant run [--cwd DIRECTORY] [--] PROGRAM [ARG ...]\n"
        "\n"
        "Entity indexes are 1-based. set edits in place unless -o is given.\n"
        "The run command executes directly with execvp and never invokes a shell.\n";
}

int usage_error(const std::string& message) {
    std::cerr << "error: " << message << "\nTry 'iw3xo-radiant help' for usage.\n";
    return 2;
}

std::size_t entity_index(const std::string& value, std::size_t count) {
    std::size_t index = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, index);
    if (parsed.ec != std::errc() || parsed.ptr != end || index == 0 || index > count) {
        throw std::invalid_argument("entity index must be between 1 and " +
                                    std::to_string(count));
    }
    return index - 1;
}

std::size_t nonnegative_index(const std::string& value, const char* option) {
    std::size_t result = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    if (parsed.ec != std::errc() || parsed.ptr != end) {
        throw std::invalid_argument(std::string(option) + " requires a nonnegative integer");
    }
    return result;
}

std::string output_argument(int argc, char** argv, int start, int& next) {
    if (start + 1 >= argc) {
        throw std::invalid_argument("-o requires an output path");
    }
    next = start + 2;
    return argv[start + 1];
}

void emit(const std::string& contents, const std::string& output_path = {}) {
    if (output_path.empty()) {
        std::cout << contents;
    } else {
        iw3xo::text::write_file_atomic(output_path, contents);
    }
}

void diagnostics(const std::string& path,
                 const std::vector<iw3xo::effects::Diagnostic>& items) {
    for (const auto& item : items) {
        std::cerr << path << ":" << item.line << ":" << item.column << ": "
                  << (item.warning ? "warning: " : "error: ") << item.message << '\n';
    }
}

bool has_errors(const std::vector<iw3xo::effects::Diagnostic>& items) {
    return std::any_of(items.begin(), items.end(),
                       [](const auto& item) { return !item.warning; });
}

const iw3xo::effects::Statement* find_statement(const iw3xo::effects::Element& element,
                                                 const std::string& key) {
    for (const auto& statement : element.statements) {
        if (statement.key == key) {
            return &statement;
        }
    }
    return nullptr;
}

bool is_visual_type(const std::string& key) {
    static const std::vector<std::string> types{
        "billboardSprite", "orientedSprite", "tail", "trail", "cloud", "model",
        "light", "spotLight", "sound", "decal", "runner"};
    return std::find(types.begin(), types.end(), key) != types.end();
}

int entities_command(int argc, char** argv) {
    if (argc < 3) {
        return usage_error("entities requires a subcommand");
    }
    const std::string command = argv[2];

    if (command == "list" || command == "layers" || command == "validate" ||
        command == "models" || command == "extract" || command == "brushes" ||
        command == "planes") {
        if (argc < 4) {
            return usage_error("entities " + command + " requires FILE");
        }
        const std::string path = argv[3];
        const std::string source = iw3xo::text::read_file(path);
        const auto document = iw3xo::entities::parse(source, path);

        if (command == "brushes" || command == "planes") {
            if (argc != 4) {
                return usage_error("entities " + command + " does not accept extra arguments");
            }
            const auto brush_list = iw3xo::brushes::parse(source, path);
            if (command == "brushes") {
                for (const auto& brush : brush_list) {
                    std::cout << "entity=" << (brush.entity_index + 1)
                              << " brush=" << (brush.index + 1)
                              << " type=\"" << iw3xo::text::json_escape(brush.kind) << "\""
                              << " planes=" << brush.planes.size()
                              << " contents=\"" << iw3xo::text::json_escape(brush.contents)
                              << "\" layer=\"" << iw3xo::text::json_escape(brush.layer) << "\"\n";
                }
            } else {
                for (const auto& brush : brush_list) {
                    for (std::size_t index = 0; index < brush.planes.size(); ++index) {
                        const auto& plane = brush.planes[index];
                        const auto normal = plane.normal();
                        std::cout << "entity=" << (brush.entity_index + 1)
                                  << " brush=" << (brush.index + 1)
                                  << " plane=" << (index + 1)
                                  << " material=\"" << iw3xo::text::json_escape(plane.material)
                                  << "\" normal=\"" << normal[0] << ' ' << normal[1] << ' '
                                  << normal[2] << "\" distance=\"" << plane.distance()
                                  << "\" arguments=\"" << iw3xo::text::json_escape(plane.arguments)
                                  << "\"\n";
                    }
                }
            }
            return 0;
        }

        if (command == "layers") {
            if (argc != 4) {
                return usage_error("entities layers does not accept extra arguments");
            }
            for (std::size_t index = 0; index < document.layers.size(); ++index) {
                const auto& layer = document.layers[index];
                std::cout << (index + 1) << ": name=\""
                          << iw3xo::text::json_escape(layer.name) << "\" flags=\""
                          << iw3xo::text::json_escape(layer.flags) << "\" line=" << layer.line
                          << " column=" << layer.column << '\n';
            }
            return 0;
        }
        if (command == "list") {
            for (std::size_t index = 0; index < document.entities.size(); ++index) {
                const auto& entity = document.entities[index];
                std::cout << (index + 1) << ": classname=\""
                          << iw3xo::text::json_escape(iw3xo::entities::property(entity, "classname"))
                          << "\" targetname=\""
                          << iw3xo::text::json_escape(iw3xo::entities::property(entity, "targetname"))
                          << "\" properties=" << entity.properties.size()
                          << " brushes=" << entity.brush_count << '\n';
            }
            return 0;
        }
        if (command == "validate") {
            if (document.has_map_header && (document.version < 1 || document.version > 4)) {
                std::cerr << path << ": unsupported iwmap version " << document.version << '\n';
                return 1;
            }

            if (!iw3xo::entities::looks_like_map(document)) {
                std::cerr << path << ": error: not an iwmap file (no 'iwmap' header and "
                             "no entity classname/def)\n";
                return 1;
            }

            bool valid = true;
            const auto brush_list = iw3xo::brushes::parse(source, path);
            const auto issues = iw3xo::brushes::validate(brush_list);
            for (const auto& issue : issues) {
                std::cerr << path << ':' << issue.line << ':' << issue.column
                          << ": error: " << issue.message << '\n';
            }
            if (!issues.empty()) {
                valid = false;
            }

            std::vector<std::size_t> brush_counts(document.entities.size(), 0);
            for (const auto& brush : brush_list) {
                if (brush.entity_index >= brush_counts.size()) {
                    std::cerr << path << ": error: brush references an invalid entity\n";
                    valid = false;
                } else {
                    ++brush_counts[brush.entity_index];
                }
            }
            for (std::size_t index = 0; index < document.entities.size(); ++index) {
                if (brush_counts[index] != document.entities[index].brush_count) {
                    std::cerr << path << ": error: entity " << (index + 1)
                              << " brush count mismatch\n";
                    valid = false;
                }
            }
            if (!valid) {
                return 1;
            }
            std::cout << path << ": OK (" << document.entities.size() << " entities, "
                      << brush_list.size() << " brushes)\n";
            return 0;
        }
        if (command == "models") {
            bool include_dynamic = false;
            bool include_prefabs = false;
            for (int index = 4; index < argc; ++index) {
                if (std::string_view(argv[index]) == "--include-dynamic") {
                    include_dynamic = true;
                } else if (std::string_view(argv[index]) == "--include-prefabs") {
                    include_prefabs = true;
                } else {
                    return usage_error("unknown entities models option");
                }
            }
            for (const auto& model : iw3xo::entities::script_models(
                     document, include_dynamic, include_prefabs)) {
                std::cout << (model.entity_index + 1) << ": " << model.classname
                          << " model=\"" << iw3xo::text::json_escape(model.model) << "\" origin=\""
                          << model.origin[0] << ' ' << model.origin[1] << ' ' << model.origin[2]
                          << "\" angles=\"" << model.angles[0] << ' ' << model.angles[1] << ' '
                          << model.angles[2] << "\"" << (model.dynamic ? " dynamic" : "")
                          << (model.prefab ? " prefab" : "") << '\n';
            }
            return 0;
        }

        int next = 4;
        std::string output;
        if (next < argc) {
            if (std::string_view(argv[next]) != "-o") {
                return usage_error("unknown entities extract option");
            }
            output = output_argument(argc, argv, next, next);
        }
        if (next != argc) {
            return usage_error("too many arguments for entities extract");
        }
        emit(iw3xo::entities::extract(source, document), output);
        return 0;
    }

    if (command == "get") {
        if (argc != 6) {
            return usage_error("entities get requires FILE INDEX KEY");
        }
        const std::string path = argv[3];
        const auto source = iw3xo::text::read_file(path);
        const auto document = iw3xo::entities::parse(source, path);
        const auto index = entity_index(argv[4], document.entities.size());
        const auto* property = iw3xo::entities::find_property(document.entities[index], argv[5]);
        if (property == nullptr) {
            std::cerr << "error: entity " << (index + 1) << " has no property '" << argv[5] << "'\n";
            return 1;
        }
        std::cout << property->value << '\n';
        return 0;
    }

    if (command == "set") {
        if (argc < 7) {
            return usage_error("entities set requires FILE INDEX KEY VALUE [-o OUTPUT]");
        }
        const std::string path = argv[3];
        const auto source = iw3xo::text::read_file(path);
        const auto document = iw3xo::entities::parse(source, path);
        const auto index = entity_index(argv[4], document.entities.size());
        int next = 7;
        std::string output;
        if (next < argc) {
            if (std::string_view(argv[next]) != "-o") {
                return usage_error("unknown entities set option");
            }
            output = output_argument(argc, argv, next, next);
        }
        if (next != argc) {
            return usage_error("too many arguments for entities set");
        }
        const auto changed = iw3xo::entities::set_property(source, document, index, argv[5], argv[6]);
        iw3xo::text::write_file_atomic(output.empty() ? path : output, changed);
        return 0;
    }

    return usage_error("unknown entities subcommand '" + command + "'");
}

int bsp_command(int argc, char** argv) {
    if (argc < 3) {
        return usage_error("bsp requires a subcommand");
    }
    const std::string command = argv[2];
    if (command != "info" && command != "lumps" && command != "entities" &&
        command != "brushes" && command != "validate" && command != "export") {
        return usage_error("unknown bsp subcommand '" + command + "'");
    }
    if (argc < 4) {
        return usage_error("bsp " + command + " requires FILE");
    }
    const std::string path = argv[3];
    const auto document = iw3xo::bsp::read(path);

    if (command == "validate") {
        if (argc != 4) {
            return usage_error("bsp " + command + " does not accept extra arguments");
        }
        const auto issues = iw3xo::bsp::validate_brushes(document);
        for (const auto& issue : issues) {
            std::cerr << path << ':' << issue.line << ':' << issue.column
                      << ": error: " << issue.message << '\n';
        }
        if (!issues.empty()) {
            return 1;
        }
        std::cout << path << ": OK (BSP v" << document.version << ", "
                  << document.chunks.size() << " lumps, " << document.planes.size()
                  << " planes, " << document.brushes.size() << " brushes, "
                  << document.models.size() << " models, "
                  << document.entity_document.entities.size() << " entities)\n";
        return 0;
    }

    if (command == "info" || command == "lumps" || command == "entities" ||
        command == "brushes") {
        if (argc != 4) {
            return usage_error("bsp " + command + " does not accept extra arguments");
        }
        if (command == "lumps") {
            for (const auto& chunk : document.chunks) {
                std::cout << "type=0x" << std::hex << chunk.type << std::dec
                          << " name=\"" << iw3xo::bsp::lump_name(static_cast<iw3xo::bsp::Lump>(chunk.type))
                          << "\" offset=" << chunk.offset << " length=" << chunk.length << '\n';
            }
            return 0;
        }
        if (command == "entities") {
            for (std::size_t index = 0; index < document.entity_document.entities.size(); ++index) {
                const auto& entity = document.entity_document.entities[index];
                std::cout << (index + 1) << ": classname=\""
                          << iw3xo::text::json_escape(
                                 iw3xo::entities::property(entity, "classname"))
                          << "\" targetname=\""
                          << iw3xo::text::json_escape(
                                 iw3xo::entities::property(entity, "targetname"))
                          << "\" properties=" << entity.properties.size() << '\n';
            }
            return 0;
        }
        if (command == "brushes") {
            for (std::size_t index = 0; index < document.brushes.size(); ++index) {
                const auto& brush = document.brushes[index];
                std::cout << "brush=" << index + 1 << " sides=" << brush.side_count
                          << " material=\""
                          << iw3xo::text::json_escape(
                                 brush.material < document.materials.size()
                                     ? document.materials[brush.material].name
                                     : std::string())
                          << "\"\n";
            }
            return 0;
        }
        std::cout << path << ": BSP v" << document.version << ", "
                  << document.materials.size() << " materials, "
                  << document.planes.size() << " planes, " << document.brushes.size()
                  << " brushes, " << document.models.size() << " models, "
                  << document.entity_document.entities.size() << " entities\n";
        return 0;
    }

    bool layered = false;
    std::string output;
    int next = 4;
    while (next < argc) {
        const std::string_view option(argv[next]);
        if (option == "-o") {
            output = output_argument(argc, argv, next, next);
        } else if (option == "--layered") {
            layered = true;
            ++next;
        } else {
            return usage_error("unknown bsp export option");
        }
    }
    if (output.empty()) {
        return usage_error("bsp export requires -o OUTPUT.obj");
    }
    emit(iw3xo::bsp::export_obj(document, !layered), output);
    return 0;
}

int effects_command(int argc, char** argv) {
    if (argc < 3) {
        return usage_error("effects requires a subcommand");
    }
    const std::string command = argv[2];
    if (argc < 4) {
        return usage_error("effects " + command + " requires FILE");
    }
    const std::string path = argv[3];
    const auto source = iw3xo::text::read_file(path);
    const auto document = iw3xo::effects::parse(source, path);
    const auto checks = iw3xo::effects::validate(document);

    if (command == "validate") {
        diagnostics(path, checks);
        if (has_errors(checks)) {
            return 1;
        }
        std::cout << path << ": OK (" << document.elements.size() << " elements)\n";
        return 0;
    }

    if (command == "info") {
        diagnostics(path, checks);
        if (has_errors(checks)) {
            return 1;
        }
        for (std::size_t index = 0; index < document.elements.size(); ++index) {
            const auto& element = document.elements[index];
            const auto* name = find_statement(element, "name");
            const iw3xo::effects::Statement* type = nullptr;
            for (const auto& statement : element.statements) {
                if (is_visual_type(statement.key)) {
                    type = &statement;
                    break;
                }
            }
            std::cout << (index + 1) << ": name=\""
                      << iw3xo::text::json_escape(name != nullptr && !name->values.empty()
                                                      ? name->values[0].token
                                                      : std::string())
                      << "\" type=\"" << (type == nullptr ? "" : type->key) << "\"";
            if (type != nullptr && !type->values.empty() &&
                type->values[0].kind == iw3xo::effects::Value::Kind::Group) {
                std::cout << " assets=" << type->values[0].values.size();
            }
            std::cout << '\n';
        }
        return 0;
    }

    if (command == "normalize") {
        diagnostics(path, checks);
        if (has_errors(checks)) {
            return 1;
        }
        int next = 4;
        std::string output;
        if (next < argc) {
            if (std::string_view(argv[next]) != "-o") {
                return usage_error("unknown effects normalize option");
            }
            output = output_argument(argc, argv, next, next);
        }
        if (next != argc) {
            return usage_error("too many arguments for effects normalize");
        }
        emit(iw3xo::effects::normalize(document), output);
        return 0;
    }

    return usage_error("unknown effects subcommand '" + command + "'");
}

int textures_command(int argc, char** argv) {
    if (argc < 3) {
        return usage_error("textures requires a subcommand");
    }
    const std::string command = argv[2];
    if (command != "info" && command != "validate" && command != "export") {
        return usage_error("unknown textures subcommand '" + command + "'");
    }
    if (argc < 4) {
        return usage_error("textures " + command + " requires FILE");
    }

    const std::string path = argv[3];
    const auto texture = iw3xo::iwi::read(path);
    if (command == "info" || command == "validate") {
        if (argc != 4) {
            return usage_error("textures " + command + " does not accept extra arguments");
        }
        std::cout << path << ": OK (IWI v" << static_cast<unsigned>(texture.version)
                  << ", " << iw3xo::iwi::format_name(texture.format) << ", "
                  << texture.width << 'x' << texture.height;
        if (texture.volume) {
            std::cout << 'x' << texture.depth;
        }
        std::cout << ", " << (texture.cubemap ? "cubemap" : texture.volume ? "volume" : "2D")
                  << ", " << texture.mip_levels.size() << " mip(s), "
                  << iw3xo::iwi::face_count(texture) << " face(s))\n";
        if (command == "info") {
            for (std::size_t index = 0; index < texture.mip_levels.size(); ++index) {
                const auto& mip = texture.mip_levels[index];
                std::cout << "mip=" << index << " size=\"" << mip.width << 'x' << mip.height;
                if (texture.volume) {
                    std::cout << 'x' << mip.depth;
                }
                std::cout << "\" compressed=" << mip.compressed.size()
                          << " decoded=" << mip.pixels.size() << '\n';
            }
        }
        return 0;
    }

    std::size_t mip_index = 0;
    std::size_t face_index = 0;
    std::size_t slice_index = 0;
    std::string output;
    int next = 4;
    while (next < argc) {
        const std::string_view option(argv[next]);
        if (option == "-o") {
            output = output_argument(argc, argv, next, next);
        } else if (option == "--mip" || option == "--face" || option == "--slice") {
            if (next + 1 >= argc) {
                return usage_error(std::string(option) + " requires a value");
            }
            const std::size_t value = nonnegative_index(argv[next + 1], argv[next]);
            if (option == "--mip") {
                mip_index = value;
            } else if (option == "--face") {
                face_index = value;
            } else {
                slice_index = value;
            }
            next += 2;
        } else {
            return usage_error("unknown textures export option");
        }
    }
    if (output.empty()) {
        return usage_error("textures export requires -o OUTPUT.tga");
    }
    if (mip_index >= texture.mip_levels.size()) {
        throw std::invalid_argument("mip index is out of range");
    }
    if (face_index >= iw3xo::iwi::face_count(texture)) {
        throw std::invalid_argument("cubemap face index is out of range");
    }

    const auto& mip = texture.mip_levels[mip_index];
    const std::size_t slices = texture.volume ? mip.depth : 1;
    if (slice_index >= slices) {
        throw std::invalid_argument("volume slice index is out of range");
    }
    if (!texture.volume && slice_index != 0) {
        throw std::invalid_argument("--slice is only valid for volume textures");
    }

    const std::size_t pixel_count = static_cast<std::size_t>(mip.width) * mip.height;
    const std::size_t slice = face_index * slices + slice_index;
    const std::size_t offset = slice * pixel_count * 4;
    if (offset > mip.pixels.size() || pixel_count * 4 > mip.pixels.size() - offset) {
        throw std::runtime_error("decoded IWI pixel buffer is inconsistent");
    }
    iw3xo::image::tga_write(output, mip.width, mip.height, mip.pixels.data() + offset,
                            pixel_count, 4, 4);
    return 0;
}

int map_command(int argc, char** argv) {
    if (argc < 3) {
        return usage_error("map requires a subcommand");
    }
    const std::string command = argv[2];
    if (command != "build") {
        return usage_error("unknown map subcommand '" + command + "'");
    }
    if (argc < 4) {
        return usage_error("map build requires FILE");
    }

    iw3xo::build::MapOptions options;
    options.source_map = argv[3];
    if (const char* value = std::getenv("COD4MAP"); value != nullptr && *value != '\0') {
        options.map_compiler = value;
    }
    if (const char* value = std::getenv("COD4RAD"); value != nullptr && *value != '\0') {
        options.light_compiler = value;
    }

    auto required_value = [&](int& index, const char* option) -> std::string {
        if (index + 1 >= argc) {
            throw std::invalid_argument(std::string(option) + " requires a value");
        }
        return argv[++index];
    };

    for (int index = 4; index < argc; ++index) {
        const std::string_view option(argv[index]);
        if (option == "-o" || option == "--output-dir") {
            options.output_directory = required_value(index, argv[index]);
        } else if (option == "--cod4map") {
            options.map_compiler = required_value(index, argv[index]);
        } else if (option == "--cod4rad") {
            options.light_compiler = required_value(index, argv[index]);
        } else if (option == "--bsp-option") {
            options.bsp_options.push_back(required_value(index, argv[index]));
        } else if (option == "--light-option") {
            options.light_options.push_back(required_value(index, argv[index]));
        } else if (option == "--skip-bsp") {
            options.compile_bsp = false;
        } else if (option == "--skip-light") {
            options.compile_light = false;
        } else if (option == "--keep-intermediates") {
            options.cleanup = false;
        } else {
            return usage_error("unknown map build option");
        }
    }
    if (options.output_directory.empty()) {
        return usage_error("map build requires --output-dir DIR");
    }
    if (!options.compile_bsp && !options.compile_light) {
        return usage_error("map build requires at least one compilation stage");
    }

    options.output_callback = [](const std::string& chunk) {
        std::cout.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        std::cout.flush();
    };
    const auto result = iw3xo::build::compile_map(options);
    return result.exit_code;
}

int run_command(int argc, char** argv) {
    std::string working_directory;
    int index = 2;
    while (index < argc) {
        const std::string_view argument(argv[index]);
        if (argument == "--") {
            ++index;
            break;
        }
        if (argument == "--cwd") {
            if (index + 1 >= argc) {
                return usage_error("--cwd requires a directory");
            }
            working_directory = argv[index + 1];
            index += 2;
            continue;
        }
        break;
    }
    if (index >= argc) {
        return usage_error("run requires a program");
    }

    std::vector<std::string> arguments;
    for (; index < argc; ++index) {
        arguments.emplace_back(argv[index]);
    }
    iw3xo::process::Options options;
    options.working_directory = working_directory;
    options.output_callback = [](const std::string& chunk) {
        std::cout.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        std::cout.flush();
    };
    const auto result = iw3xo::process::run(arguments, options);
    return result.exit_code;
}

} // namespace

int main(int argc, char** argv) {
#ifdef IW3XO_GUI
    if (argc == 1 || std::string_view(argv[1]) == "gui") {
        if (argc > 3) return usage_error("gui expects at most one map path");
        return run_editor(argc, argv, argc == 3 ? argv[2] : nullptr);
    }
    if (argc == 2 && std::string_view(argv[1]).ends_with(".map"))
        return run_editor(argc, argv, argv[1]);
#endif
    if (argc < 2) {
        help(std::cout);
        return 0;
    }

    const std::string command = argv[1];
    try {
        if (command == "help" || command == "--help" || command == "-h") {
            help(std::cout);
            return 0;
        }
        if (command == "version" || command == "--version") {
            std::cout << iw3xo::platform::executable_version() << '\n';
            return 0;
        }
        if (command == "paths") {
            const auto paths = iw3xo::platform::detect_paths();
            std::cout << "home=" << paths.home << "\nconfig=" << paths.config
                      << "\ndata=" << paths.data << "\ncod4_root=" << paths.cod4_root << '\n';
            return 0;
        }
        if (command == "entities") {
            return entities_command(argc, argv);
        }
        if (command == "bsp") {
            return bsp_command(argc, argv);
        }
        if (command == "effects") {
            return effects_command(argc, argv);
        }
        if (command == "textures") {
            return textures_command(argc, argv);
        }
        if (command == "map") {
            return map_command(argc, argv);
        }
        if (command == "run") {
            return run_command(argc, argv);
        }
        return usage_error("unknown command '" + command + "'");
    } catch (const ParseError& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
