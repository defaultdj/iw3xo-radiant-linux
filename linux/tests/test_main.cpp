#include "iw3xo/brushes.hpp"
#include "iw3xo/effects.hpp"
#include "iw3xo/entities.hpp"
#include "iw3xo/image.hpp"
#include "iw3xo/math.hpp"
#include "iw3xo/process.hpp"
#include "iw3xo/text.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("check failed at line " + std::to_string(line) +
                                 ": " + expression);
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        path_ = std::filesystem::temp_directory_path() /
                ("iw3xo-native-tests-" + std::to_string(::getpid()));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void test_text_and_entities() {
    using namespace iw3xo;
    CHECK(text::starts_with("radiant", "rad"));
    CHECK(text::ends_with("radiant", "ant"));
    CHECK(text::iequals("IwFx", "iwfx"));
    CHECK(!text::iequals("iwfx", "iwmap"));

    std::string value = "a/b";
    text::replace_all(value, "/", "\\");
    CHECK(value == "a\\b");
    CHECK(text::quote("a\"b\\c\n") == "\"a\\\"b\\\\c\\n\"");
    CHECK(text::json_escape("a\n\"") == "a\\n\\\"");

    const std::string source =
        "iwmap 4\n"
        "// global data\n"
        "{\n"
        "  \"classname\" \"worldspawn\"\n"
        "  \"message\" \"a \\\"quoted\\\" value \\\\ path\"\n"
        "  /* a comment with { braces } */\n"
        "}\n";
    const auto document = entities::parse(source, "test.map");
    CHECK(document.has_map_header);
    CHECK(document.version == 4);
    CHECK(document.entities.size() == 1);
    CHECK(entities::property(document.entities[0], "classname") == "worldspawn");
    CHECK(entities::property(document.entities[0], "message") ==
          "a \"quoted\" value \\ path");

    const auto changed = entities::set_property(source, document, 0, "new_key",
                                                 "line1\nline2");
    const auto changed_document = entities::parse(changed, "changed.map");
    CHECK(entities::property(changed_document.entities[0], "new_key") ==
          "line1\nline2");
    CHECK(changed.find("/* a comment with { braces } */") != std::string::npos);

    bool parse_failed = false;
    try {
        static_cast<void>(entities::parse("{ \"key\" \"value\"", "bad.map"));
    } catch (const text::ParseError&) {
        parse_failed = true;
    }
    CHECK(parse_failed);
}

void test_repository_map() {
    const std::string path = "assets/map_source/prefabs/_iw3xo/dynamic_collision_bmodels.map";
    const auto source = iw3xo::text::read_file(path);
    const auto document = iw3xo::entities::parse(source, path);
    CHECK(document.entities.size() == 17);
    CHECK(document.entities[0].brush_count == 0);
    CHECK(document.entities[1].brush_count == 1);
    CHECK(iw3xo::entities::property(document.entities[1], "targetname") == "dynbrush01");

    const std::string new_name = "changed \"name\"";
    const auto changed = iw3xo::entities::set_property(source, document, 1, "targetname",
                                                        new_name);
    const auto changed_document = iw3xo::entities::parse(changed, path);
    CHECK(iw3xo::entities::property(changed_document.entities[1], "targetname") == new_name);
    CHECK(changed.find("contents detail;") != std::string::npos);
    CHECK(changed_document.entities[1].brush_count == 1);

    const auto added = iw3xo::entities::set_property(source, document, 1, "new_key", "value");
    const auto added_document = iw3xo::entities::parse(added, path);
    CHECK(iw3xo::entities::property(added_document.entities[1], "new_key") == "value");
    CHECK(added_document.entities[1].brush_count == 1);
    const auto added_to_world = iw3xo::entities::set_property(source, document, 0, "new_key", "value");
    CHECK(iw3xo::entities::property(iw3xo::entities::parse(added_to_world).entities[0],
                                    "new_key") == "value");

    const auto extracted = iw3xo::entities::extract(source, document);
    CHECK(extracted.find("iwmap") == std::string::npos);
    CHECK(extracted.find("classname") != std::string::npos);
}

void test_brushes() {
    const std::string path = "assets/map_source/prefabs/_iw3xo/dynamic_collision_bmodels.map";
    const auto source = iw3xo::text::read_file(path);
    const auto brush_list = iw3xo::brushes::parse(source, path);
    CHECK(brush_list.size() == 16);
    CHECK(brush_list[0].entity_index == 1);
    CHECK(brush_list[0].index == 0);
    CHECK(brush_list[0].kind == "legacy");
    CHECK(brush_list[0].contents == "detail");
    CHECK(brush_list[0].layer == "000_Global/DYN_BRUSHES");
    CHECK(brush_list[0].planes.size() == 6);
    CHECK(brush_list[0].planes[0].material == "ap_stairs");
    CHECK(brush_list[0].planes[0].arguments.find("lightmap_gray") != std::string::npos);

    const std::string compact =
        "iwmap 4\n"
        "{\n\"classname\" \"worldspawn\"\n{\nbrushDef2\n{\n"
        "(0 0 0)(1 0 0)(0 1 0) test/mat 1 2 3\n"
        "}\n}\n}\n";
    const auto compact_brushes = iw3xo::brushes::parse(compact, "compact.map");
    CHECK(compact_brushes.size() == 1);
    CHECK(compact_brushes[0].kind == "brushDef2");
    CHECK(compact_brushes[0].planes.size() == 1);
    // .map convention: normal = (p2 - p0) x (p1 - p0), so (0 0 0)(1 0 0)(0 1 0)
    // faces -Z. The reversed order below faces +Z, which is the documented
    // "clockwise seen from the front" winding of the format.
    const auto normal = compact_brushes[0].planes[0].normal();
    CHECK(std::abs(normal[0]) < 0.0001F);
    CHECK(std::abs(normal[1]) < 0.0001F);
    CHECK(std::abs(normal[2] + 1.0F) < 0.0001F);
    CHECK(std::abs(compact_brushes[0].planes[0].distance()) < 0.0001F);

    const auto floor_brush = iw3xo::brushes::parse(
        "{\n{\n(0 0 0)(0 1 0)(1 0 0) floor 0 0 0\n}\n}\n", "floor.map");
    CHECK(floor_brush.size() == 1);
    const auto floor_normal = floor_brush[0].planes[0].normal();
    CHECK(std::abs(floor_normal[2] - 1.0F) < 0.0001F);

    // Closed convex brushes from a real map must keep their interior behind
    // every plane. Solving any three of them gives an interior point, which
    // verifies the outward normal convention instead of the inverted one.
    const auto& box = brush_list[0];
    CHECK(box.planes.size() >= 6);
    const auto solve_triplet = [](const std::vector<iw3xo::brushes::Plane>& planes,
                                  std::size_t a, std::size_t b, std::size_t c,
                                  iw3xo::math::Vec3& point) {
        const auto na = planes[a].normal();
        const auto nb = planes[b].normal();
        const auto nc = planes[c].normal();
        const double matrix[3][3] = {{na[0], na[1], na[2]},
                                     {nb[0], nb[1], nb[2]},
                                     {nc[0], nc[1], nc[2]}};
        const double rhs[3] = {planes[a].distance(), planes[b].distance(),
                               planes[c].distance()};
        const double determinant =
            matrix[0][0] * (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1]) -
            matrix[0][1] * (matrix[1][0] * matrix[2][2] - matrix[1][2] * matrix[2][0]) +
            matrix[0][2] * (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]);
        if (std::abs(determinant) < 1e-6) {
            return false;
        }
        for (std::size_t column = 0; column < 3; ++column) {
            double replaced[3][3];
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t index = 0; index < 3; ++index) {
                    replaced[row][index] = index == column ? rhs[row]
                                                           : matrix[row][index];
                }
            }
            const double column_determinant =
                replaced[0][0] * (replaced[1][1] * replaced[2][2] -
                                  replaced[1][2] * replaced[2][1]) -
                replaced[0][1] * (replaced[1][0] * replaced[2][2] -
                                  replaced[1][2] * replaced[2][0]) +
                replaced[0][2] * (replaced[1][0] * replaced[2][1] -
                                  replaced[1][1] * replaced[2][0]);
            point[column] = static_cast<float>(column_determinant / determinant);
        }
        return true;
    };
    iw3xo::math::Vec3 interior{};
    bool solved = false;
    for (std::size_t a = 0; a < box.planes.size() && !solved; ++a) {
        for (std::size_t b = a + 1; b < box.planes.size() && !solved; ++b) {
            for (std::size_t c = b + 1; c < box.planes.size() && !solved; ++c) {
                solved = solve_triplet(box.planes, a, b, c, interior);
            }
        }
    }
    CHECK(solved);
    for (const auto& plane : box.planes) {
        const auto plane_normal = plane.normal();
        const float side = plane_normal[0] * interior[0] + plane_normal[1] * interior[1] +
                           plane_normal[2] * interior[2] - plane.distance();
        CHECK(side <= 0.01F);
    }

    bool invalid_plane = false;
    try {
        static_cast<void>(iw3xo::brushes::parse(
            "{\n{\n(0 0 0) broken\n}\n}\n", "broken.map"));
    } catch (const iw3xo::text::ParseError&) {
        invalid_plane = true;
    }
    CHECK(invalid_plane);

    const std::string box_source = R"(iwmap 4
{
"classname" "worldspawn"
{
(1 0 0)(1 0 1)(1 1 0) mat
(0 0 0)(0 1 0)(0 0 1) mat
(0 1 0)(1 1 0)(0 1 1) mat
(0 0 0)(0 0 1)(1 0 0) mat
(0 0 1)(0 1 1)(1 0 1) mat
(0 0 0)(1 0 0)(0 1 0) mat
}
}
)";
    const auto cube = iw3xo::brushes::parse(box_source, "cube.map");
    CHECK(cube.size() == 1);
    CHECK(iw3xo::brushes::validate(cube).empty());
    const auto cube_bounds = iw3xo::brushes::bounds(cube[0]);
    CHECK(cube_bounds.valid);
    CHECK((cube_bounds.minimum == iw3xo::math::Vec3{0.0F, 0.0F, 0.0F}));
    CHECK((cube_bounds.maximum == iw3xo::math::Vec3{1.0F, 1.0F, 1.0F}));

    // Plane points are not necessarily vertices: the real brush has points
    // outside its actual polyhedron. Validation and bounds must use the
    // intersection of its half-spaces instead of averaging those points.
    CHECK(iw3xo::brushes::validate(brush_list).empty());
    const auto repository_bounds = iw3xo::brushes::bounds(box);
    CHECK(repository_bounds.valid);
    CHECK(std::abs(repository_bounds.minimum[0] - 988.0F) < 0.01F);
    CHECK(std::abs(repository_bounds.minimum[1] - 993.0F) < 0.01F);
    CHECK(std::abs(repository_bounds.minimum[2] - 960.0F) < 0.01F);
    CHECK(std::abs(repository_bounds.maximum[0] - 996.0F) < 0.01F);
    CHECK(std::abs(repository_bounds.maximum[1] - 1023.0F) < 0.01F);
    CHECK(std::abs(repository_bounds.maximum[2] - 1024.0F) < 0.01F);

    CHECK(!iw3xo::brushes::validate(compact_brushes).empty());

    auto degenerate = cube[0];
    degenerate.planes[0].points[1] = degenerate.planes[0].points[0];
    const auto degenerate_issues =
        iw3xo::brushes::validate(std::vector<iw3xo::brushes::Brush>{degenerate});
    CHECK(std::any_of(degenerate_issues.begin(), degenerate_issues.end(),
                      [](const auto& issue) {
                          return issue.message.find("degenerate") != std::string::npos;
                      }));
    CHECK(!iw3xo::brushes::bounds(degenerate).valid);

    auto inverted = cube[0];
    for (auto& plane : inverted.planes) {
        std::swap(plane.points[1], plane.points[2]);
    }
    CHECK(!iw3xo::brushes::validate(std::vector<iw3xo::brushes::Brush>{inverted})
               .empty());

    auto open = cube[0];
    open.planes.pop_back();
    const auto open_issues =
        iw3xo::brushes::validate(std::vector<iw3xo::brushes::Brush>{open});
    CHECK(std::any_of(open_issues.begin(), open_issues.end(),
                      [](const auto& issue) {
                          return issue.message.find("bounded") != std::string::npos;
                      }));
    CHECK(!iw3xo::brushes::bounds(open).valid);
}

void test_script_models() {
    const std::string source =
        "iwmap 4\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"models/test.xmodel\"\n"
        "\"origin\" \"1 2 3\"\n\"angles\" \"4 5 6\"\n}\n"
        "{\n\"classname\" \"dyn_model\"\n\"model\" \"models/dyn.xmodel\"\n}\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"*16\"\n}\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"excluded\"\n"
        "\"script_exploder\" \"1\"\n}\n";
    const auto document = iw3xo::entities::parse(source);
    const auto regular = iw3xo::entities::script_models(document);
    CHECK(regular.size() == 1);
    CHECK(regular[0].model == "models/test.xmodel");
    CHECK(regular[0].origin[2] == 3.0F);
    const auto with_dynamic = iw3xo::entities::script_models(document, true);
    CHECK(with_dynamic.size() == 2);
    CHECK(with_dynamic[1].dynamic);
}

void test_repository_effect() {
    const std::string path = "assets/bin/IW3xRadiant/fx/iw3xradiant_def.efx";
    const auto source = iw3xo::text::read_file(path);
    const auto document = iw3xo::effects::parse(source, path);
    CHECK(document.version == 2);
    CHECK(document.elements.size() == 2);
    const auto diagnostics = iw3xo::effects::validate(document);
    for (const auto& diagnostic : diagnostics) {
        if (!diagnostic.warning) {
            std::cerr << path << ":" << diagnostic.line << ":" << diagnostic.column
                      << ": " << diagnostic.message << '\n';
        }
    }
    CHECK(std::none_of(diagnostics.begin(), diagnostics.end(),
                       [](const auto& diagnostic) { return !diagnostic.warning; }));

    const auto normalized = iw3xo::effects::normalize(document);
    const auto reparsed = iw3xo::effects::parse(normalized, "normalized.efx");
    CHECK(iw3xo::effects::normalize(reparsed) == normalized);
    const auto normalized_diagnostics = iw3xo::effects::validate(reparsed);
    CHECK(std::none_of(normalized_diagnostics.begin(), normalized_diagnostics.end(),
                       [](const auto& diagnostic) { return !diagnostic.warning; }));
}

void test_effect_types_and_errors() {
    const std::string source =
        "iwfx 2\n"
        "{\n"
        " name \"trail\";\n"
        " flags spawnRelative;\n"
        " trailDef { 0 0 0 1 1 0.5 } { 0 1 };\n"
        " trail { \"material\" };\n"
        "}\n"
        "{\n"
        " name \"light\";\n"
        " light;\n"
        "}\n";
    const auto document = iw3xo::effects::parse(source);
    const auto diagnostics = iw3xo::effects::validate(document);
    CHECK(std::none_of(diagnostics.begin(), diagnostics.end(),
                       [](const auto& diagnostic) { return !diagnostic.warning; }));

    const std::string bad =
        "iwfx 2\n{\n name \"bad\";\n flags notAFlag;\n"
        " billboardSprite { \"material\" };\n}\n";
    const auto bad_document = iw3xo::effects::parse(bad);
    const auto bad_diagnostics = iw3xo::effects::validate(bad_document);
    CHECK(std::any_of(bad_diagnostics.begin(), bad_diagnostics.end(),
                      [](const auto& diagnostic) { return !diagnostic.warning; }));

    bool parse_failed = false;
    try {
        static_cast<void>(iw3xo::effects::parse("iwfx 2 { name \"x\";", "bad.efx"));
    } catch (const iw3xo::text::ParseError&) {
        parse_failed = true;
    }
    CHECK(parse_failed);
}

void test_process() {
    const auto echo = iw3xo::process::run({"/bin/echo", "hello world"});
    CHECK(echo.exit_code == 0);
    CHECK(echo.output == "hello world\n");

    const auto failure = iw3xo::process::run(
        {"/bin/sh", "-c", "printf out; printf err >&2; exit 7"});
    CHECK(failure.exit_code == 7);
    CHECK(failure.output.find("out") != std::string::npos);
    CHECK(failure.output.find("err") != std::string::npos);

    const auto missing = iw3xo::process::run({"/definitely/not/a/real/program"});
    CHECK(missing.exit_code == 127);
    CHECK(missing.output.find("cannot execute") != std::string::npos);

    TemporaryDirectory temporary;
    iw3xo::process::Options options;
    options.working_directory = temporary.path().string();
    const auto pwd = iw3xo::process::run({"/bin/pwd"}, options);
    CHECK(pwd.exit_code == 0);
    CHECK(pwd.output.find(temporary.path().string()) != std::string::npos);
}

void test_atomic_files() {
    TemporaryDirectory temporary;
    const auto path = temporary.path() / "binary.dat";
    const std::string contents("a\0b\n", 4);
    iw3xo::text::write_file_atomic(path.string(), contents);
    CHECK(iw3xo::text::read_file(path.string()) == contents);
    iw3xo::text::write_file_atomic(path.string(), "replacement");
    CHECK(iw3xo::text::read_file(path.string()) == "replacement");
}

void test_file_safety() {
    using namespace iw3xo;
    TemporaryDirectory temporary;

    // Directories and special files are not maps: reading them used to yield
    // empty contents and report success.
    const auto directory_error = [&] {
        try {
            static_cast<void>(text::read_file(temporary.path().string()));
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    CHECK(directory_error());
    const auto special_error = [&] {
        try {
            static_cast<void>(text::read_file("/dev/null"));
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    CHECK(special_error());

    // A UTF-8 BOM must not hide the iwmap header, otherwise the version check is
    // skipped and unsupported maps validate as OK.
    const std::string bom_source = "\xEF\xBB\xBFiwmap 4\n{\n\"classname\" \"bom\"\n}\n";
    const auto bom_document = entities::parse(bom_source, "bom.map");
    CHECK(bom_document.has_map_header);
    CHECK(bom_document.version == 4);
    CHECK(bom_document.entities.size() == 1);
    CHECK(entities::property(bom_document.entities[0], "classname") == "bom");
    const auto bom_blank = text::Lexer("\xEF\xBB\xBF", "bom-only").tokenize();
    CHECK(bom_blank.size() == 1);

    // Editing through a symlink must update the link target, not replace the link.
    const auto target = temporary.path() / "target.map";
    const auto link = temporary.path() / "link.map";
    text::write_file_atomic(target.string(), "iwmap 4\n{\n\"classname\" \"a\"\n}\n");
    std::error_code link_error;
    std::filesystem::create_symlink(target.filename(), link, link_error);
    CHECK(!link_error);
    const auto link_source = text::read_file(link.string());
    const auto link_document = entities::parse(link_source, link.string());
    text::write_file_atomic(link.string(),
                            entities::set_property(link_source, link_document, 0,
                                                   "classname", "changed"));
    CHECK(std::filesystem::is_symlink(link));
    CHECK(text::read_file(target.string()).find("changed") != std::string::npos);

    // New properties must follow the file's line ending style.
    const std::string crlf_source = "iwmap 4\r\n{\r\n\"classname\" \"crlf\"\r\n}\r\n";
    const auto crlf_document = entities::parse(crlf_source, "crlf.map");
    const auto crlf_changed =
        entities::set_property(crlf_source, crlf_document, 0, "targetname", "t");
    CHECK(crlf_changed.find("\r\n\t\"targetname\" \"t\"\r\n") != std::string::npos);
    CHECK(crlf_changed.find("\n\t\"targetname\"") == std::string::npos ||
          crlf_changed.find("\r\n\t\"targetname\"") != std::string::npos);
    for (std::size_t index = 0; index < crlf_changed.size(); ++index) {
        if (crlf_changed[index] == '\n') {
            CHECK(index > 0 && crlf_changed[index - 1] == '\r');
        }
    }
    CHECK(entities::property(entities::parse(crlf_changed, "crlf.map").entities[0],
                             "targetname") == "t");
}

void test_math_and_tga() {
    using namespace iw3xo;
    math::Vec3 vector{3.0F, 4.0F, 0.0F};
    CHECK(math::length(vector) == 5.0F);
    CHECK(math::normalize(vector) == 5.0F);
    CHECK(std::abs(vector[0] - 0.6F) < 0.0001F);
    CHECK(std::abs(vector[1] - 0.8F) < 0.0001F);
    const auto cross = math::cross(math::Vec3{1.0F, 0.0F, 0.0F},
                                   math::Vec3{0.0F, 1.0F, 0.0F});
    CHECK((cross == math::Vec3{0.0F, 0.0F, 1.0F}));

    const float angle = math::radians(90.0F) * 0.5F;
    const math::Quat quaternion{0.0F, 0.0F, std::sin(angle), std::cos(angle)};
    const auto rotated = math::rotate(math::Vec3{1.0F, 0.0F, 0.0F}, quaternion);
    CHECK(std::abs(rotated[0]) < 0.0001F);
    CHECK(std::abs(rotated[1] - 1.0F) < 0.0001F);
    const auto axis = math::quaternion_to_axis(quaternion);
    const auto roundtrip = math::axis_to_quaternion(axis);
    CHECK(std::abs(roundtrip[2] - quaternion[2]) < 0.0001F);
    CHECK(std::abs(roundtrip[3] - quaternion[3]) < 0.0001F);

    math::Vec3 forward{};
    math::angle_vectors(math::Vec3{0.0F, 90.0F, 0.0F}, &forward);
    CHECK(std::abs(forward[0]) < 0.0001F);
    CHECK(std::abs(forward[1] - 1.0F) < 0.0001F);
    CHECK(math::pack_float(0.0F) == 0);
    CHECK(math::pack_float(1.0F) == 255);
    CHECK(math::pack_float(2.0F) == 255);
    CHECK(math::pack_float(std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(math::pack_float(std::numeric_limits<float>::infinity()) == 255);
    CHECK(math::unpack_float(255) == 1.0F);

    const std::uint8_t pixels[] = {1, 2, 3, 4, 5, 6, 7, 8};
    const auto bytes = image::tga_bytes(2, 1, pixels, 2);
    CHECK(bytes.size() == 24);
    CHECK(bytes[2] == 2 && bytes[12] == 2 && bytes[16] == 24 && bytes[17] == 0x20);
    CHECK(bytes[18] == 1 && bytes[19] == 2 && bytes[20] == 3);
    CHECK(bytes[21] == 5 && bytes[22] == 6 && bytes[23] == 7);

    TemporaryDirectory temporary;
    const auto path = temporary.path() / "pixel.tga";
    image::tga_write(path.string(), 2, 1, pixels, 2);
    CHECK(image::tga_bytes(2, 1, pixels, 2).size() ==
          iw3xo::text::read_file(path.string()).size());
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests{
        {"text and entities", test_text_and_entities},
        {"repository map", test_repository_map},
        {"brushes", test_brushes},
        {"script models", test_script_models},
        {"repository effect", test_repository_effect},
        {"effect types and errors", test_effect_types_and_errors},
        {"process", test_process},
        {"atomic files", test_atomic_files},
        {"file safety", test_file_safety},
        {"math and TGA", test_math_and_tga},
    };

    int failed = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "[PASS] " << name << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "[FAIL] " << name << ": " << error.what() << '\n';
        }
    }
    if (failed != 0) {
        std::cerr << failed << " test(s) failed\n";
        return 1;
    }
    std::cout << tests.size() << " test groups passed\n";
    return 0;
}
