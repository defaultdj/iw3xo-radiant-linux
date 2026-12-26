#include "iw3xo/build.hpp"
#include "iw3xo/geometry_edit.hpp"
#include "iw3xo/bsp.hpp"
#include "iw3xo/brushes.hpp"
#include "iw3xo/effects.hpp"
#include "iw3xo/entities.hpp"
#include "iw3xo/image.hpp"
#include "iw3xo/iwi.hpp"
#include "iw3xo/math.hpp"
#include "iw3xo/process.hpp"
#include "iw3xo/prefabs.hpp"
#include "iw3xo/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string>
#include <utility>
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

std::uint32_t get_u32(const std::string& input, std::size_t offset) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(input.data());
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

void put_u16(std::string& output, std::size_t offset, std::uint16_t value) {
    output[offset] = static_cast<char>(value & 0xffU);
    output[offset + 1] = static_cast<char>((value >> 8U) & 0xffU);
}

void put_u32(std::string& output, std::size_t offset, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index) {
        output[offset + index] = static_cast<char>((value >> (index * 8U)) & 0xffU);
    }
}

std::size_t bsp_directory_entry(const std::string& source, std::uint32_t type) {
    const std::uint32_t count = get_u32(source, 8);
    for (std::uint32_t index = 0; index < count; ++index) {
        const std::size_t entry = 12 + static_cast<std::size_t>(index) * 8;
        if (get_u32(source, entry) == type) {
            return entry;
        }
    }
    throw std::runtime_error("test fixture has no requested BSP chunk");
}

std::size_t bsp_chunk_offset(const std::string& source, std::uint32_t type) {
    const std::uint32_t count = get_u32(source, 8);
    std::size_t offset = 12 + static_cast<std::size_t>(count) * 8;
    for (std::uint32_t index = 0; index < count; ++index) {
        const std::size_t entry = 12 + static_cast<std::size_t>(index) * 8;
        const std::uint32_t length = get_u32(source, entry + 4);
        if (get_u32(source, entry) == type) {
            return offset;
        }
        offset += (static_cast<std::size_t>(length) + 3) & ~std::size_t{3};
    }
    throw std::runtime_error("test fixture has no requested BSP chunk");
}

std::size_t test_iwi_compressed_size(iw3xo::iwi::Format format, std::uint32_t width,
                                     std::uint32_t height, std::uint32_t depth) {
    using iw3xo::iwi::Format;
    if (format == Format::dxt1) {
        return ((width + 3) / 4) * ((height + 3) / 4) * depth * 8;
    }
    if (format == Format::dxt3 || format == Format::dxt5 || format == Format::dxn) {
        return ((width + 3) / 4) * ((height + 3) / 4) * depth * 16;
    }
    std::size_t bytes_per_pixel = 1;
    if (format == Format::rgba8) {
        bytes_per_pixel = 4;
    } else if (format == Format::rgb8) {
        bytes_per_pixel = 3;
    } else if (format == Format::luminance_alpha) {
        bytes_per_pixel = 2;
    }
    return static_cast<std::size_t>(width) * height * depth * bytes_per_pixel;
}

// Builds a small, valid v6 container. Levels are supplied in mip-0-first
// order, while the file stores the chain in reverse order.
std::string make_iwi(iw3xo::iwi::Format format, std::uint8_t flags,
                     std::uint32_t width, std::uint32_t height, std::uint32_t depth,
                     const std::vector<std::vector<std::uint8_t>>& levels) {
    std::string output(28, '\0');
    output[0] = 'I';
    output[1] = 'W';
    output[2] = 'i';
    output[3] = 6;
    output[4] = static_cast<char>(format);
    output[5] = static_cast<char>(flags);
    put_u16(output, 6, static_cast<std::uint16_t>(width));
    put_u16(output, 8, static_cast<std::uint16_t>(height));
    put_u16(output, 10, static_cast<std::uint16_t>(depth));

    const std::size_t faces = (flags & 0x04U) != 0 ? 6 : 1;
    std::size_t file_size = output.size();
    for (std::size_t reverse = levels.size(); reverse-- > 0;) {
        const std::size_t level = reverse;
        const std::uint32_t mip_width = std::max(1U, width >> level);
        const std::uint32_t mip_height = std::max(1U, height >> level);
        const std::uint32_t mip_depth = (flags & 0x08U) != 0
                                            ? std::max(1U, depth >> level)
                                            : 1;
        const std::size_t expected_size =
            test_iwi_compressed_size(format, mip_width, mip_height, mip_depth) * faces;
        CHECK(levels[level].size() == expected_size);
        file_size += expected_size;
        if (level < 4) {
            put_u32(output, 12 + level * 4, static_cast<std::uint32_t>(file_size));
        }
    }
    for (std::size_t reverse = levels.size(); reverse-- > 0;) {
        output.append(reinterpret_cast<const char*>(levels[reverse].data()),
                      levels[reverse].size());
    }
    return output;
}

void expect_iwi_error(const std::string& source, const std::string& message) {
    bool failed = false;
    try {
        static_cast<void>(iw3xo::iwi::parse(source, "synthetic.iwi"));
    } catch (const std::exception& error) {
        failed = std::string(error.what()).find(message) != std::string::npos;
    }
    CHECK(failed);
}

void test_iwi_decoding() {
    using iw3xo::iwi::Format;
    const auto check_single = [](Format format, std::vector<std::uint8_t> payload,
                                 std::vector<std::uint8_t> expected) {
        const auto texture = iw3xo::iwi::parse(
            make_iwi(format, 0x02, 1, 1, 1, {std::move(payload)}), "single.iwi");
        CHECK(texture.format == format);
        CHECK(texture.mip_levels.size() == 1);
        CHECK((texture.mip_levels[0].pixels == expected));
    };

    // IWI's 32-bit uncompressed formats are BGR/BGRA in byte order.
    check_single(Format::rgba8, {0x11, 0x22, 0x33, 0x44},
                 {0x11, 0x22, 0x33, 0x44});
    check_single(Format::rgb8, {1, 2, 3}, {1, 2, 3, 255});
    check_single(Format::luminance_alpha, {7, 9}, {7, 7, 7, 9});
    check_single(Format::luminance, {7}, {7, 7, 7, 255});
    check_single(Format::alpha, {7}, {0, 0, 0, 7});

    // DXT1 four-color interpolation and the one-bit-alpha mode.
    const auto four_color = iw3xo::iwi::parse(
        make_iwi(Format::dxt1, 0x02, 4, 4, 1,
                 {{0x00, 0xf8, 0x1f, 0x00, 0x0e, 0, 0, 0}}),
        "dxt1.iwi");
    CHECK(four_color.mip_levels[0].pixels.size() == 4 * 4 * 4);
    CHECK((std::vector<std::uint8_t>(four_color.mip_levels[0].pixels.begin(),
                                     four_color.mip_levels[0].pixels.begin() + 4) ==
           std::vector<std::uint8_t>{85, 0, 170, 255}));
    CHECK((std::vector<std::uint8_t>(four_color.mip_levels[0].pixels.begin() + 4,
                                     four_color.mip_levels[0].pixels.begin() + 8) ==
           std::vector<std::uint8_t>{170, 0, 85, 255}));

    const auto one_bit_alpha = iw3xo::iwi::parse(
        make_iwi(Format::dxt1, 0x02, 4, 4, 1,
                 {{0, 0, 0xff, 0xff, 3, 0, 0, 0}}),
        "dxt1-alpha.iwi");
    CHECK((std::vector<std::uint8_t>(one_bit_alpha.mip_levels[0].pixels.begin(),
                                     one_bit_alpha.mip_levels[0].pixels.begin() + 4) ==
           std::vector<std::uint8_t>{0, 0, 0, 0}));
    CHECK((std::vector<std::uint8_t>(one_bit_alpha.mip_levels[0].pixels.begin() + 4,
                                     one_bit_alpha.mip_levels[0].pixels.begin() + 8) ==
           std::vector<std::uint8_t>{0, 0, 0, 255}));

    // DXT3 stores four-bit alpha nibbles before its color block.
    std::vector<std::uint8_t> dxt3(16, 0);
    dxt3[0] = 0xf0;
    dxt3[1] = 0x88;
    for (std::size_t index = 2; index < 8; ++index) {
        dxt3[index] = 0x88;
    }
    dxt3[8] = 0x00;
    dxt3[9] = 0xf8;
    dxt3[10] = 0x1f;
    const auto dxt3_texture = iw3xo::iwi::parse(
        make_iwi(Format::dxt3, 0x02, 4, 4, 1, {dxt3}), "dxt3.iwi");
    CHECK((std::vector<std::uint8_t>(dxt3_texture.mip_levels[0].pixels.begin(),
                                     dxt3_texture.mip_levels[0].pixels.begin() + 12) ==
           std::vector<std::uint8_t>{0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255, 136}));

    // DXN/BC5 uses the first alpha block for red and the second for green.
    std::vector<std::uint8_t> dxn(16, 0);
    dxn[0] = 255;
    dxn[8] = 255;
    const auto dxn_texture = iw3xo::iwi::parse(
        make_iwi(Format::dxn, 0x02, 4, 4, 1, {dxn}), "dxn.iwi");
    CHECK((std::vector<std::uint8_t>(dxn_texture.mip_levels[0].pixels.begin(),
                                     dxn_texture.mip_levels[0].pixels.begin() + 4) ==
           std::vector<std::uint8_t>{0, 255, 255, 255}));

    // Volume slices and cubemap faces retain their deterministic order.
    const auto volume = iw3xo::iwi::parse(
        make_iwi(Format::rgb8, 0x0a, 2, 1, 2,
                 {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}}),
        "volume.iwi");
    CHECK(volume.volume && !volume.cubemap);
    CHECK(volume.mip_levels[0].depth == 2);
    CHECK(volume.mip_levels[0].pixels.size() == 16);
    CHECK((std::vector<std::uint8_t>(volume.mip_levels[0].pixels.begin() + 12,
                                     volume.mip_levels[0].pixels.end()) ==
           std::vector<std::uint8_t>{10, 11, 12, 255}));

    std::vector<std::uint8_t> cube_payload;
    for (std::uint8_t face = 0; face < 6; ++face) {
        cube_payload.insert(cube_payload.end(),
                            {face, static_cast<std::uint8_t>(face + 1),
                             static_cast<std::uint8_t>(face + 2), 255});
    }
    const auto cube = iw3xo::iwi::parse(
        make_iwi(Format::rgba8, 0x06, 1, 1, 1, {cube_payload}), "cube.iwi");
    CHECK(cube.cubemap && iw3xo::iwi::face_count(cube) == 6);
    CHECK(cube.mip_levels[0].pixels.size() == 24);
    CHECK((std::vector<std::uint8_t>(cube.mip_levels[0].pixels.begin() + 20,
                                     cube.mip_levels[0].pixels.end()) ==
           std::vector<std::uint8_t>{5, 6, 7, 255}));

    // A non-square, non-multiple-of-four chain checks mip dimensions and
    // clipped edge blocks without reading beyond the compressed payload.
    const std::vector<std::uint8_t> block{0x00, 0xf8, 0x1f, 0x00, 0, 0, 0, 0};
    std::vector<std::uint8_t> mip0 = block;
    mip0.insert(mip0.end(), block.begin(), block.end());
    const auto mipmapped = iw3xo::iwi::parse(
        make_iwi(Format::dxt1, 0, 5, 3, 1, {mip0, block, block}), "mips.iwi");
    CHECK(mipmapped.mip_levels.size() == 3);
    CHECK(mipmapped.mip_levels[0].width == 5 && mipmapped.mip_levels[0].height == 3);
    CHECK(mipmapped.mip_levels[0].compressed.size() == 16);
    CHECK(mipmapped.mip_levels[1].width == 2 && mipmapped.mip_levels[1].height == 1);
    CHECK(mipmapped.mip_levels[1].compressed.size() == 8);
    CHECK(mipmapped.mip_levels[2].width == 1 && mipmapped.mip_levels[2].height == 1);
    CHECK(mipmapped.mip_levels[0].pixels.size() == 5 * 3 * 4);
}

void test_iwi_errors() {
    using iw3xo::iwi::Format;
    const auto valid = make_iwi(Format::rgba8, 0x02, 1, 1, 1,
                                {{1, 2, 3, 4}});
    expect_iwi_error("", "truncated");
    expect_iwi_error("not an iwi", "magic");
    auto wrong_version = valid;
    wrong_version[3] = 5;
    expect_iwi_error(wrong_version, "version");
    expect_iwi_error(valid.substr(0, 27), "header");
    expect_iwi_error(valid.substr(0, valid.size() - 1), "truncated");
    expect_iwi_error(valid + "trailing", "trailing");

    auto wavelet = valid;
    wavelet[4] = 0x06;
    expect_iwi_error(wavelet, "unsupported");
    auto bad_size = valid;
    bad_size[12] = 0;
    expect_iwi_error(bad_size, "file size");
    auto zero_width = valid;
    zero_width[6] = 0;
    zero_width[7] = 0;
    expect_iwi_error(zero_width, "nonzero");
    auto conflicting = valid;
    conflicting[5] = 0x0e; // cubemap + volume + no mipmaps
    expect_iwi_error(conflicting, "mutually exclusive");
}

void test_repository_iwi() {
    const auto arrow = iw3xo::iwi::read("assets/bin/IW3xRadiant/images/arrow_down.iwi");
    CHECK(arrow.format == iw3xo::iwi::Format::dxt5);
    CHECK(arrow.width == 256 && arrow.height == 128);
    CHECK(arrow.mip_levels.size() == 1);
    CHECK(arrow.mip_levels[0].compressed.size() == 32768);
    CHECK(arrow.mip_levels[0].pixels.size() == 256 * 128 * 4);

    const auto folder = iw3xo::iwi::read("assets/bin/IW3xRadiant/images/folder.iwi");
    CHECK(folder.mip_levels.size() == 10);
    CHECK(folder.mip_levels[0].width == 512);
    CHECK(folder.mip_levels[9].width == 1 && folder.mip_levels[9].height == 1);
    CHECK(folder.mip_levels[0].compressed.size() == 262144);
    CHECK(folder.mip_levels[9].compressed.size() == 16);

    const auto cube = iw3xo::iwi::read(
        "assets/bin/IW3xRadiant/images/_default_cubemap.iwi");
    CHECK(cube.format == iw3xo::iwi::Format::dxt1);
    CHECK(cube.cubemap && iw3xo::iwi::face_count(cube) == 6);
    CHECK(cube.mip_levels[0].compressed.size() == 786432);
    CHECK(cube.mip_levels[0].pixels.size() == 6 * 512 * 512 * 4);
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
    CHECK(iw3xo::brushes::edges(cube[0]).size() == 12);
    const auto grid = iw3xo::brushes::parse(R"(iwmap 4
{
"classname" "worldspawn"
{
mesh
{
stone
lightmap_gray
2 2 16 8
(
v 1 2 3 t 0 0
v 1 3 3 t 0 1
)
(
v 2 2 3 t 1 0
v 2 3 3 t 1 1
)
}
}
}
)");
    CHECK(grid.size() == 1 && grid[0].kind == "mesh");
    CHECK(iw3xo::brushes::edges(grid[0]).size() == 4);
    CHECK(iw3xo::brushes::validate(grid).empty());
    iw3xo::surfaces::Mesh faces;
    iw3xo::surfaces::append(faces, cube[0], iw3xo::brushes::edges(cube[0]));
    CHECK(faces.at("mat").size() == 36);
    iw3xo::surfaces::append(faces, grid[0], iw3xo::brushes::edges(grid[0]));
    CHECK(faces.at("stone").size() == 6);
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

void test_map_layers() {
    const std::string path = "assets/map_source/prefabs/_iw3xo/iwmap4_layers_crlf.map";
    const std::string source = iw3xo::text::read_file(path);
    const auto document = iw3xo::entities::parse(source, path);
    CHECK(document.has_map_header);
    CHECK(document.version == 4);
    CHECK(document.layers.size() == 2);
    CHECK(document.layers[0].name == "000_Global");
    CHECK(document.layers[0].flags == "active");
    CHECK(document.layers[0].line == 2);
    CHECK(document.layers[0].source_begin < document.layers[0].source_end);
    CHECK(source.substr(document.layers[0].source_begin,
                        document.layers[0].source_end - document.layers[0].source_begin)
              .find("000_Global") != std::string::npos);
    CHECK(document.layers[1].name == "The Map");
    CHECK(document.layers[1].flags.empty());
    CHECK(document.layers[1].line == 3);

    std::string crlf = source;
    iw3xo::text::replace_all(crlf, "\r\n", "\n");
    iw3xo::text::replace_all(crlf, "\n", "\r\n");
    const auto crlf_document = iw3xo::entities::parse(crlf, path);
    CHECK(crlf_document.layers.size() == 2);
    CHECK(crlf_document.layers[0].name == "000_Global");
    CHECK(crlf_document.layers[0].flags == "active");
    CHECK(crlf_document.layers[1].name == "The Map");
    CHECK(crlf_document.layers[1].flags.empty());

    const std::string synthetic =
        "iwmap 4\n"
        "\"first\" flags active\n"
        "// a comment between declarations\n"
        "\"second\" flags\n"
        "\"third\" flags \"not active\"\n"
        "/* another comment */\n"
        "{\n\"classname\" \"worldspawn\"\n}\n";
    const auto synthetic_document = iw3xo::entities::parse(synthetic);
    CHECK(synthetic_document.layers.size() == 3);
    CHECK(synthetic_document.layers[0].name == "first");
    CHECK(synthetic_document.layers[0].flags == "active");
    CHECK(synthetic_document.layers[1].name == "second");
    CHECK(synthetic_document.layers[1].flags.empty());
    CHECK(synthetic_document.layers[2].name == "third");
    CHECK(synthetic_document.layers[2].flags == "not active");

    const auto next_line = iw3xo::entities::parse(
        "iwmap 4\n\"first\" flags\n\"second\" flags active\n"
        "{\n\"classname\" \"worldspawn\"\n}\n");
    CHECK(next_line.layers.size() == 2);
    CHECK(next_line.layers[0].flags.empty());
    CHECK(next_line.layers[1].flags == "active");

    const auto fragment = iw3xo::entities::parse(
        "\"first\" flags active\n{\n\"classname\" \"worldspawn\"\n}\n");
    CHECK(fragment.layers.empty());

    const auto changed = iw3xo::entities::set_property(source, document, 2, "angles", "0 90 0");
    const auto changed_document = iw3xo::entities::parse(changed, path);
    CHECK(changed_document.layers.size() == 2);
    CHECK(changed_document.layers[0].name == "000_Global");
    CHECK(changed_document.layers[0].flags == "active");
    CHECK(changed.find("\"000_Global\" flags  active") != std::string::npos);
}

void test_script_models() {
    const std::string source =
        "iwmap 4\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"models/test.xmodel\"\n"
        "\"origin\" \"1 2 3\"\n\"angles\" \"4 5 6\"\n}\n"
        "{\n\"classname\" \"dyn_model\"\n\"model\" \"models/dyn.xmodel\"\n}\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"*16\"\n}\n"
        "{\n\"classname\" \"script_model\"\n\"model\" \"excluded\"\n"
        "\"script_exploder\" \"1\"\n}\n"
        "{\n\"classname\" \"misc_prefab\"\n\"model\" \"prefabs/test.map\"\n"
        "\"origin\" \"7 8 9\"\n}\n";
    const auto document = iw3xo::entities::parse(source);
    const auto regular = iw3xo::entities::script_models(document);
    CHECK(regular.size() == 1);
    CHECK(regular[0].model == "models/test.xmodel");
    CHECK(regular[0].origin[2] == 3.0F);
    const auto with_dynamic = iw3xo::entities::script_models(document, true);
    CHECK(with_dynamic.size() == 2);
    CHECK(with_dynamic[1].dynamic);
    const auto with_prefabs = iw3xo::entities::script_models(document, false, true);
    CHECK(with_prefabs.size() == 2);
    CHECK(with_prefabs[1].prefab);
    CHECK(!with_prefabs[1].dynamic);
    CHECK(with_prefabs[1].classname == "misc_prefab");
    CHECK(with_prefabs[1].model == "prefabs/test.map");
    CHECK(with_prefabs[1].origin[0] == 7.0F);
    CHECK(with_prefabs[1].origin[1] == 8.0F);
    CHECK(with_prefabs[1].origin[2] == 9.0F);
    const auto with_all = iw3xo::entities::script_models(document, true, true);
    CHECK(with_all.size() == 3);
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

std::string shell_quote_for_test(const std::string& value) {
    std::string quoted("'");
    for (const char character : value) {
        if (character == '\'') {
            quoted += "'\\''";
        } else {
            quoted += character;
        }
    }
    quoted += '\'';
    return quoted;
}

void write_fake_compiler(const std::filesystem::path& path, const std::string& log_path,
                         bool succeed, bool line_file = false) {
    std::string script = "#!/bin/sh\n";
    script += "printf '%s\\n' \"$@\" > " + shell_quote_for_test(log_path) + "\n";
    if (!succeed) {
        script += "printf 'fake compiler failed\\n'\nexit 7\n";
    } else {
        script += "for last do :; done\n";
        script += "printf 'fake compiler ran\\n'\n";
        script += line_file ? ": > \"${last}.lin\"\n" : ": > \"${last}.d3dbsp\"\n";
    }
    iw3xo::text::write_file_atomic(path.string(), script);
    std::error_code error;
    std::filesystem::permissions(path, std::filesystem::perms::owner_exec,
                                 std::filesystem::perm_options::add, error);
    CHECK(!error);
}

void test_native_map_build() {
    namespace fs = std::filesystem;
    TemporaryDirectory temporary;
    const fs::path source_directory = temporary.path() / "source";
    const fs::path output_directory = temporary.path() / "output";
    const fs::path tools_directory = temporary.path() / "tools";
    fs::create_directories(source_directory);
    fs::create_directories(tools_directory);

    const fs::path source = source_directory / "demo.map";
    iw3xo::text::write_file_atomic(
        source.string(), "iwmap 4\n{\n\"classname\" \"worldspawn\"\n}\n");
    iw3xo::text::write_file_atomic((source_directory / "demo.grid").string(), "grid\n");
    const fs::path map_compiler = tools_directory / "cod4map";
    const fs::path light_compiler = tools_directory / "cod4rad";
    const fs::path map_log = temporary.path() / "map.args";
    const fs::path light_log = temporary.path() / "light.args";
    write_fake_compiler(map_compiler, map_log.string(), true);
    write_fake_compiler(light_compiler, light_log.string(), true, true);

    iw3xo::build::MapOptions options;
    options.source_map = source;
    options.output_directory = output_directory;
    options.map_compiler = map_compiler;
    options.light_compiler = light_compiler;
    const fs::path injected = temporary.path() / "shell-injection";
    options.bsp_options = {"-samplescale", "2; touch " + injected.string()};
    options.light_options = {"-fast", "option with spaces"};
    std::string streamed_output;
    options.output_callback = [&](const std::string& chunk) { streamed_output += chunk; };

    const auto result = iw3xo::build::compile_map(options);
    CHECK(result.exit_code == 0);
    CHECK(result.steps.size() == 2);
    CHECK(result.steps[0].stage == "Compiling BSP");
    CHECK(result.steps[1].stage == "Compiling light");
    CHECK(result.steps[0].result.output.find("fake compiler ran") != std::string::npos);
    CHECK(streamed_output.find("fake compiler ran") != std::string::npos);
    CHECK(fs::exists(output_directory / "demo.d3dbsp"));
    CHECK(!fs::exists(output_directory / "demo.map"));
    CHECK(!fs::exists(output_directory / "demo.grid"));
    CHECK(fs::exists(source_directory / "demo.grid"));
    CHECK(fs::exists(source_directory / "demo.lin"));
    CHECK(!fs::exists(injected));

    const std::string map_arguments = iw3xo::text::read_file(map_log.string());
    CHECK(map_arguments.find("-loadFrom\n") != std::string::npos);
    CHECK(map_arguments.find(source.string()) != std::string::npos);
    CHECK(map_arguments.find("2; touch " + injected.string()) != std::string::npos);
    const std::string light_arguments = iw3xo::text::read_file(light_log.string());
    CHECK(light_arguments.find("option with spaces") != std::string::npos);

    // An optional grid may be absent; this must not be treated as an error.
    fs::remove(source_directory / "demo.grid");

    // A failed compiler step stops the pipeline and deliberately leaves the
    // copied map and other artifacts for diagnosis.
    write_fake_compiler(map_compiler, map_log.string(), false);
    options.cleanup = false;
    options.output_callback = {};
    const auto failed = iw3xo::build::compile_map(options);
    CHECK(failed.exit_code == 7);
    CHECK(failed.steps.size() == 1);
    CHECK(fs::exists(output_directory / "demo.map"));

    // Light-only builds do not need a BSP compiler executable.
    write_fake_compiler(light_compiler, light_log.string(), true, true);
    options.compile_bsp = false;
    options.map_compiler = temporary.path() / "missing-cod4map";
    const auto light_only = iw3xo::build::compile_map(options);
    CHECK(light_only.exit_code == 0);
    CHECK(light_only.steps.size() == 1);
    CHECK(light_only.steps[0].stage == "Compiling light");

    // Never clean up a source map by accidentally using its own directory as
    // the output directory.
    options.output_directory = source_directory;
    bool rejected = false;
    try {
        static_cast<void>(iw3xo::build::compile_map(options));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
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

void test_bsp_real_fixtures() {
    struct Expected {
        const char* path;
        std::size_t chunks;
        std::size_t materials;
        std::size_t planes;
        std::size_t brushes;
        std::size_t sides;
        std::size_t models;
        std::size_t entities;
        std::size_t vertices;
        std::size_t indices;
        std::size_t soups;
    };
    const std::array<Expected, 4> expectations{{
        {"linux/tests/fixtures/bsp/mp_lobby.d3dbsp", 12, 2, 6, 6, 36, 1, 3, 24, 36, 1},
        {"linux/tests/fixtures/bsp/mp_test.d3dbsp", 12, 9, 342, 94, 1039, 1, 25, 102, 168, 12},
        {"linux/tests/fixtures/bsp/test.d3dbsp", 12, 3, 17, 11, 66, 1, 28, 88, 144, 5},
        {"linux/tests/fixtures/bsp/test_traverses.d3dbsp", 12, 15, 47, 61, 386, 12, 136, 287, 492, 11},
    }};

    for (const auto& expected : expectations) {
        const auto document = iw3xo::bsp::read(expected.path);
        CHECK(document.version == 22);
        CHECK(document.chunks.size() == expected.chunks);
        CHECK(document.materials.size() == expected.materials);
        CHECK(document.planes.size() == expected.planes);
        CHECK(document.brushes.size() == expected.brushes);
        CHECK(document.brush_sides.size() == expected.sides);
        CHECK(document.models.size() == expected.models);
        CHECK(document.entity_document.entities.size() == expected.entities);
        CHECK(document.simple_vertices.size() == expected.vertices);
        CHECK(document.simple_indices.size() == expected.indices);
        CHECK(document.simple_triangle_soups.size() == expected.soups);
        CHECK(iw3xo::bsp::validate_brushes(document).empty());
        for (std::size_t index = 0; index < document.brushes.size(); ++index) {
            const auto bounds = iw3xo::bsp::brush_bounds(document, index);
            CHECK(bounds.valid);
            CHECK(bounds.minimum[0] <= bounds.maximum[0]);
            CHECK(bounds.minimum[1] <= bounds.maximum[1]);
            CHECK(bounds.minimum[2] <= bounds.maximum[2]);
        }
    }

    const auto lobby = iw3xo::bsp::read("linux/tests/fixtures/bsp/mp_lobby.d3dbsp");
    // BSP brush zero corresponds to the source map's last axial brush. The
    // first six sides are negative/positive X, Y and Z distance pairs.
    const auto& box = lobby.brushes[0].planes;
    CHECK(box.size() == 6);
    const std::array<iw3xo::math::Vec3, 6> normals{{
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}}};
    const std::array<float, 6> distances{192, 192, -176, 240, 192, 192};
    for (std::size_t index = 0; index < box.size(); ++index) {
        const auto normal = box[index].normal();
        for (std::size_t axis = 0; axis < 3; ++axis) {
            CHECK(std::abs(normal[axis] - normals[index][axis]) < 0.0001F);
        }
        CHECK(std::abs(box[index].distance() - distances[index]) < 0.0001F);
    }

    const auto mp_test = iw3xo::bsp::read("linux/tests/fixtures/bsp/mp_test.d3dbsp");
    CHECK(mp_test.brushes[0].side_count == 13);
    CHECK(mp_test.brushes[0].planes.size() == 13);
    CHECK(iw3xo::bsp::brush_bounds(mp_test, 0).valid);

    const auto traverses =
        iw3xo::bsp::read("linux/tests/fixtures/bsp/test_traverses.d3dbsp");
    CHECK(traverses.models[0].first_brush == 0);
    CHECK(traverses.models[0].brush_count == 50);
    CHECK(traverses.models[1].first_brush == 50);
    CHECK(traverses.models[1].brush_count == 1);
    CHECK(traverses.models[1].first_triangle_soup[0] == 11);
    CHECK(traverses.models[1].first_triangle_soup[1] == 11);
    CHECK(traverses.models[1].triangle_soup_count[0] == 0);
    CHECK(traverses.models[1].triangle_soup_count[1] == 0);
    CHECK(traverses.models[11].first_brush == 60);
    CHECK(traverses.models[11].brush_count == 1);

    const auto check_obj = [](const std::string& contents, std::size_t vertices,
                              std::size_t faces) {
        std::size_t vertex_count = 0;
        std::size_t face_count = 0;
        std::istringstream input(contents);
        std::string line;
        while (std::getline(input, line)) {
            if (line.rfind("v ", 0) == 0) {
                ++vertex_count;
            } else if (line.rfind("f ", 0) == 0) {
                ++face_count;
                std::istringstream indices(line.substr(2));
                std::size_t index = 0;
                while (indices >> index) {
                    CHECK(index >= 1 && index <= vertex_count);
                }
            }
        }
        CHECK(vertex_count == vertices);
        CHECK(face_count == faces);
    };
    check_obj(iw3xo::bsp::export_obj(lobby), 24, 12);
    check_obj(iw3xo::bsp::export_obj(traverses), 287, 164);
}

void test_bsp_export_paths() {
    const std::string source =
        iw3xo::text::read_file("linux/tests/fixtures/bsp/test.d3dbsp");
    const auto reference = iw3xo::bsp::parse(source, "reference.d3dbsp");
    CHECK(!reference.simple_vertices.empty());
    CHECK(!reference.layered_vertices.empty());

    // The repository fixtures store byte-identical layered and unlayered lumps,
    // so exporting either pair yields the same OBJ and a path mix-up stays
    // invisible. Shift every unlayered vertex along X to tell them apart.
    const auto* chunk =
        iw3xo::bsp::find_chunk(reference, iw3xo::bsp::Lump::unlayered_draw_vertices);
    CHECK(chunk != nullptr);
    if (chunk == nullptr) {
        return;
    }
    constexpr std::size_t vertex_size = 68;
    CHECK(chunk->length == reference.simple_vertices.size() * vertex_size);
    std::string shifted_source = source;
    for (std::size_t offset = 0; offset + sizeof(float) <= chunk->length;
         offset += vertex_size) {
        float value = 0.0F;
        std::memcpy(&value, shifted_source.data() + chunk->offset + offset, sizeof(float));
        value += 1000.0F;
        std::memcpy(shifted_source.data() + chunk->offset + offset, &value, sizeof(float));
    }

    const auto shifted = iw3xo::bsp::parse(shifted_source, "shifted.d3dbsp");
    CHECK(shifted.simple_vertices.size() == reference.simple_vertices.size());
    CHECK(shifted.layered_vertices.size() == reference.layered_vertices.size());
    CHECK(std::abs((shifted.simple_vertices.front().position[0] -
                    reference.simple_vertices.front().position[0]) -
                   1000.0F) < 0.01F);
    CHECK(shifted.layered_vertices.front().position[0] ==
          reference.layered_vertices.front().position[0]);

    // The default export reads the unlayered pair, --layered reads its own pair.
    const std::string simple = iw3xo::bsp::export_obj(shifted, true);
    const std::string layered = iw3xo::bsp::export_obj(shifted, false);
    CHECK(simple != layered);
    CHECK(simple != iw3xo::bsp::export_obj(reference, true));
    CHECK(layered == iw3xo::bsp::export_obj(reference, false));

    const auto first_vertex = [](const std::string& obj) {
        const std::size_t start = obj.find("\nv ") + 2;
        return obj.substr(start, obj.find('\n', start) - start);
    };
    const auto first_position = [&](const std::string& obj) {
        std::istringstream fields(first_vertex(obj).substr(1));
        float x = 0.0F;
        float y = 0.0F;
        float z = 0.0F;
        fields >> x >> y >> z;
        return std::array<float, 3>{x, y, z};
    };
    const auto simple_position = first_position(simple);
    const auto reference_position = first_position(iw3xo::bsp::export_obj(reference, true));
    CHECK(std::abs((simple_position[0] - reference_position[0]) - 1000.0F) < 0.01F);
    CHECK(simple_position[1] == reference_position[1]);
    CHECK(simple_position[2] == reference_position[2]);
    CHECK(first_vertex(layered) == first_vertex(iw3xo::bsp::export_obj(reference, false)));
}

void expect_bsp_error(const std::string& source, const std::string& message) {
    bool failed = false;
    try {
        static_cast<void>(iw3xo::bsp::parse(source, "bad.d3dbsp"));
    } catch (const std::exception& error) {
        failed = std::string(error.what()).find(message) != std::string::npos;
    }
    CHECK(failed);
}

void test_bsp_errors() {
    const std::string original =
        iw3xo::text::read_file("linux/tests/fixtures/bsp/mp_lobby.d3dbsp");
    auto bad = original;
    bad[0] = 'X';
    expect_bsp_error(bad, "invalid BSP magic");
    bad = original;
    put_u32(bad, 4, 21);
    expect_bsp_error(bad, "unsupported BSP version");
    expect_bsp_error(original.substr(0, 10), "truncated BSP header");
    expect_bsp_error(original.substr(0, 20), "truncated BSP chunk directory");
    bad = original;
    bad.push_back('x');
    expect_bsp_error(bad, "trailing data");
    bad = original;
    put_u32(bad, bsp_directory_entry(bad, 0x04) + 4, 0xffffffffU);
    expect_bsp_error(bad, "extends past end of file");
    bad = original;
    put_u32(bad, bsp_directory_entry(bad, 0x04) + 4, 95);
    expect_bsp_error(bad, "partial element");
    bad = original;
    put_u32(bad, 12 + 8, get_u32(bad, 12));
    expect_bsp_error(bad, "duplicate BSP chunk");
    bad = original;
    put_u16(bad, bsp_chunk_offset(bad, 0x08) + 2, 0xffffU);
    expect_bsp_error(bad, "brush material index");

    const std::string mp_test =
        iw3xo::text::read_file("linux/tests/fixtures/bsp/mp_test.d3dbsp");
    const auto mp_document = iw3xo::bsp::parse(mp_test);
    bad = mp_test;
    put_u32(bad, bsp_chunk_offset(bad, 0x05) +
                     (mp_document.brushes[0].first_side + 6) * 8,
            0xffffffffU);
    expect_bsp_error(bad, "plane index is out of bounds");

    bad = original;
    put_u16(bad, bsp_chunk_offset(bad, 0x31), 99);
    expect_bsp_error(bad, "outside its vertex range");
    bad = original;
    const std::size_t entity = bsp_chunk_offset(bad, 0x27);
    const std::size_t entity_length = get_u32(bad, bsp_directory_entry(bad, 0x27) + 4);
    bad[entity + entity_length - 1] = 'x';
    expect_bsp_error(bad, "not NUL-terminated");
    bad = original;
    const auto closing_brace = bad.rfind('}', entity + entity_length - 1);
    CHECK(closing_brace >= entity && closing_brace < entity + entity_length);
    bad[closing_brace] = 'x';
    expect_bsp_error(bad, "unterminated entity block");
}

void test_map_detection() {
    using namespace iw3xo;

    // Filter, material-library and entity-definition files are not maps even
    // though they contain brace blocks; validating them used to print a
    // plausible entity count and exit 0.
    CHECK(!entities::looks_like_map(entities::parse(
        "Geometry World fdshow\n{\n\t((Misc world || KeyValue classname func_group) && "
        "!Contents detail)\n}\n")));
    CHECK(!entities::looks_like_map(entities::parse(
        "LayeredMaterialLibrary 1\n\na 1\n{\n\t0 \"case256\";\n}\n")));
    CHECK(!entities::looks_like_map(entities::parse(
        "// THIS FILE IS AUTOGENERATED\n"
        "/*QUAKED info_player (0.4 0.6 0.8) (-4 -4 -4) (4 4 4)\n"
        "spawn point\n*/\n")));
    CHECK(!entities::looks_like_map(entities::parse("")));

    // Binary assets carry NUL-padded fields and used to be lexed as map text,
    // which produced a misleading "unterminated quoted string" for a real
    // .xmodel. They are now rejected as binary before tokenising.
    const auto expect_binary = [](const std::string& bytes) {
        bool failed = false;
        try {
            static_cast<void>(entities::parse(bytes, "binary"));
        } catch (const text::ParseError& error) {
            failed = std::string(error.what()).find("binary") != std::string::npos;
        }
        CHECK(failed);
    };
    expect_binary(std::string("\x19\x00\x00\x99\xa6\x71\xc1", 7));   // .xmodel v25
    expect_binary(std::string("IW\x69\x06\x0d\x00", 6));                // .iwi v6
    expect_binary(std::string("IBSP\x16\x00\x00\x00", 8));              // .d3dbsp v22
    std::string late_binary(65536 + 32, ' ');
    late_binary[65536 + 7] = '\0';
    expect_binary(late_binary);

    // A header or a classname/def property marks a real document, and an
    // entity fragment produced by 'entities extract' stays valid.
    CHECK(entities::looks_like_map(entities::parse("iwmap 4\n{\n}\n")));
    CHECK(entities::looks_like_map(entities::parse("{\n\"classname\" \"worldspawn\"\n}\n")));
    CHECK(entities::looks_like_map(entities::parse("{\n\"classname\" \"light\"\n}\n")));
    CHECK(entities::looks_like_map(entities::parse("{\n\"def\" \"light_point_linear\"\n}\n")));

    // Real iwmap 4 layout, as written by Radiant for CoD4: layer declarations in
    // the header, a legacy worldspawn brush, a def-based entity with classname
    // and a misc_prefab reference, all with CRLF line endings.
    // The fixture is stored with LF endings and converted to CRLF in memory, so
    // the test does not depend on git checkout/whitespace settings mangling the
    // repository copy.
    const std::string path = "assets/map_source/prefabs/_iw3xo/iwmap4_layers_crlf.map";
    std::string source = text::read_file(path);
    text::replace_all(source, "\r\n", "\n");
    text::replace_all(source, "\n", "\r\n");
    CHECK(source.find("\"000_Global\" flags  active\r\n") != std::string::npos);
    const auto document = entities::parse(source, path);
    CHECK(entities::looks_like_map(document));
    CHECK(document.version == 4);
    CHECK(document.entities.size() == 3);
    CHECK(entities::property(document.entities[0], "classname") == "worldspawn");
    CHECK(document.entities[0].brush_count == 1);
    CHECK(entities::property(document.entities[1], "def") == "light_point_linear");
    CHECK(entities::property(document.entities[1], "classname") == "light");
    CHECK(entities::property(document.entities[2], "classname") == "misc_prefab");
    CHECK(entities::property(document.entities[2], "model") ==
          "prefabs/lamps/floodlight_hotspot.map");
    const auto prefabs = entities::script_models(document, false, true);
    CHECK(prefabs.size() == 1);
    CHECK(prefabs[0].prefab);
    CHECK(prefabs[0].classname == "misc_prefab");
    CHECK(prefabs[0].model == "prefabs/lamps/floodlight_hotspot.map");

    const auto brush_list = brushes::parse(source, path);
    CHECK(brush_list.size() == 1);
    CHECK(brush_list[0].planes.size() == 6);
    CHECK(brushes::validate(brush_list).empty());
    const auto box = brushes::bounds(brush_list[0]);
    CHECK(box.valid);
    CHECK(std::abs(box.minimum[0] + 64.0F) < 0.001F);
    CHECK(std::abs(box.minimum[2]) < 0.001F);
    CHECK(std::abs(box.maximum[1] - 64.0F) < 0.001F);
    CHECK(std::abs(box.maximum[2] - 32.0F) < 0.001F);

    // Editing a CRLF map with a layer header keeps the header and every line
    // ending intact.
    const auto changed = entities::set_property(source, document, 2, "angles", "0 90 0");
    CHECK(changed.find("\"000_Global\" flags  active\r\n") != std::string::npos);
    CHECK(changed.find("\"angles\" \"0 90 0\"\r\n") != std::string::npos);
    for (std::size_t index = 0; index < changed.size(); ++index) {
        if (changed[index] == '\n') {
            CHECK(index > 0 && changed[index - 1] == '\r');
        }
    }
    const auto changed_document = entities::parse(changed, path);
    CHECK(entities::property(changed_document.entities[2], "angles") == "0 90 0");
    CHECK(changed_document.entities[0].brush_count == 1);
}

void test_geometry_edit() {
    using namespace iw3xo;
    using geometry_edit::Action;
    const std::string header = "iwmap 4\r\n{\r\n\"classname\" \"worldspawn\"\r\n";
    const std::string tail = "}\r\n// preserve\r\n{\r\n\"classname\" \"light\"\r\n}\r\n";
    std::string source = header + tail;
    auto edit = [&](geometry_edit::Change change) {
        auto result = geometry_edit::apply(source, entities::parse(source),
                                           brushes::parse(source), change);
        CHECK(result.source.starts_with(header));
        CHECK(result.source.ends_with(tail));
        CHECK(result.owner == 0);
        source = result.source;
        return result.selection.empty() ? -1 : result.selection.front();
    };
    CHECK(edit({Action::Box, {}, {-32, 0, -4}, {16, 128, 4}, "wall"}) == 0);
    CHECK(brushes::validate(brushes::parse(source)).empty());
    const auto first = source.find(" ( ");
    source.insert(first, "layer \"Test\"\r\n  // original\r\n");
    auto original = source;
    edit({Action::Move, {0}, {0.5F, -16, 8}, {}, {}});
    auto b = brushes::parse(source).at(0);
    CHECK(b.layer == "Test");
    CHECK(source.find("// original\r\n") != std::string::npos);
    CHECK((brushes::bounds(b).minimum == math::Vec3{-31.5F, -16, 4}));
    edit({Action::Move, {0}, {-0.5F, 16, -8}, {}, {}});
    CHECK(source == original);
    CHECK(edit({Action::Clone, {0}, {8, 8, 0}, {}, {}}) == 1);
    edit({Action::Resize, {1}, {-40, -10, 0}, {10, 20, 32}, {}});
    edit({Action::Material, {1}, {}, {}, "me_brick_01"});
    auto blocks = brushes::parse(source);
    CHECK(blocks.size() == 2);
    CHECK((brushes::bounds(blocks[1]).maximum == math::Vec3{10, 20, 32}));
    CHECK(blocks[0].planes[0].material == "wall");
    for (const auto& p : blocks[1].planes) {
        CHECK(p.material == "me_brick_01");
        CHECK(p.arguments == "128 128 0 0 0 0 lightmap_gray 16384 16384 0 0 0 0");
    }
    auto cloned = geometry_edit::apply(source, entities::parse(source), blocks,
                                       {Action::Clone, {1, 0}, {8, 0, 0}, {}, {}});
    CHECK((cloned.selection == std::vector<int>{1, 3}));
    CHECK(cloned.source.ends_with(tail));
    auto mixed = blocks;
    mixed[1].kind = "mesh";
    bool mixedRejected = false;
    try {
        geometry_edit::apply(source, entities::parse(source), mixed,
                             {Action::Remove, {0, 1}, {}, {}, {}});
    } catch (const std::invalid_argument&) { mixedRejected = true; }
    CHECK(mixedRejected);
    CHECK(edit({Action::Remove, {1}, {}, {}, {}}) == -1);
    CHECK(brushes::parse(source).size() == 1);
    bool rejected = false;
    try {
        edit({Action::Material, {0}, {}, {}, "bad\n}"});
    } catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
}

void test_surfaces() {
    using namespace iw3xo;
    std::string material(100, '\0');
    put_u16(material, 48, 1);
    put_u32(material, 56, 64);
    put_u32(material, 64, 76);
    put_u32(material, 72, 85);
    material.replace(76, 8, "colorMap");
    material.replace(85, 5, "stone");
    CHECK(surfaces::color_map(material) == "stone");
    put_u32(material, 72, 0xffffffffU);
    bool invalid = false;
    try {
        surfaces::color_map(material);
    } catch (const std::runtime_error&) { invalid = true; }
    CHECK(invalid);

    TemporaryDirectory dir;
    auto raw = dir.path();
    std::filesystem::create_directories(raw / "xmodel");
    std::filesystem::create_directories(raw / "xmodelsurfs");
    std::string model(61, '\0');
    put_u16(model, 0, 25);
    model.replace(32, 3, "lod");
    put_u16(model, 59, 1);
    model += "stone";
    model.push_back('\0');
    text::write_file_atomic((raw / "xmodel/object").string(), model);
    std::string data(17 + 3 * 60 + 6, '\0');
    put_u16(data, 0, 25);
    put_u16(data, 2, 1);
    data[4] = 2;
    put_u16(data, 7, 3);
    put_u16(data, 9, 1);
    put_u16(data, 11, 3);
    put_u32(data, 17 + 60 + 48, 0x3f800000);
    put_u32(data, 17 + 120 + 52, 0x3f800000);
    put_u16(data, 17 + 180 + 2, 1);
    put_u16(data, 17 + 180 + 4, 2);
    auto path = (raw / "xmodelsurfs/lod").string();
    text::write_file_atomic(path, data);
    const auto mesh = surfaces::model(raw, "object");
    CHECK(mesh.at("stone").size() == 3);
    CHECK(mesh.at("stone")[1].point[0] == 1);
    CHECK(mesh.at("stone")[2].point[1] == 1);
    data.pop_back();
    text::write_file_atomic(path, data);
    invalid = false;
    try {
        surfaces::model(raw, "object");
    } catch (const std::runtime_error&) { invalid = true; }
    CHECK(invalid);
}

void test_prefabs() {
    using namespace iw3xo;
    TemporaryDirectory temp;
    const auto root = temp.path() / "map_source";
    std::filesystem::create_directories(root / "prefabs");
    const auto map = root / "main.map";
    const std::string parent = R"(iwmap 4
{
"classname" "worldspawn"
}
{
"classname" "misc_prefab"
"model" "PREFABS/Room.MAP"
"origin" "10 20 30"
"angles" "0 90 0"
"modelscale" "2"
}
)";
    text::write_file_atomic(map.string(), parent);
    text::write_file_atomic((root / "prefabs/room.map").string(), R"(iwmap 4
{
"classname" "misc_prefab"
"model" "piece.map"
"origin" "3 0 0"
"angles" "0 90 0"
}
)");
    text::write_file_atomic((root / "piece.map").string(), R"(iwmap 4
{
"classname" "worldspawn"
{
mesh
{
stone
lightmap_gray
2 2 16 8
(
v 1 0 0 t 0 0
v 2 0 0 t 1 0
)
(
v 1 1 0 t 0 1
v 2 1 0 t 1 1
)
}
}
}
{
"classname" "misc_prefab"
"model" "main.map"
}
{
"classname" "misc_prefab"
"model" "../outside.map"
}
)");
    text::write_file_atomic((temp.path() / "outside.map").string(), parent);
    prefabs::Library library(map);
    const auto doc = entities::parse(parent);
    const auto preview = library.expand(doc);
    CHECK(preview.instances == 2 && preview.missing == 2);
    CHECK(preview.lines.size() == 4);
    CHECK(preview.lines.front().owner == 1);
    CHECK(math::distance(preview.lines.front().edge[0], {8, 26, 30}) < 0.001F);
    const auto moved = entities::set_property(parent, doc, 1, "origin", "12 20 30");
    const auto second = library.expand(entities::parse(moved));
    CHECK(math::distance(second.lines.front().edge[0], {10, 26, 30}) < 0.001F);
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
        {"native map build", test_native_map_build},
        {"atomic files", test_atomic_files},
        {"file safety", test_file_safety},
        {"map detection", test_map_detection},
        {"map layers", test_map_layers},
        {"geometry edits", test_geometry_edit},
        {"surfaces", test_surfaces},
        {"prefabs", test_prefabs},
        {"math and TGA", test_math_and_tga},
        {"IWI decoding", test_iwi_decoding},
        {"IWI errors", test_iwi_errors},
        {"repository IWI", test_repository_iwi},
        {"repository BSP", test_bsp_real_fixtures},
        {"BSP errors", test_bsp_errors},
        {"BSP export paths", test_bsp_export_paths},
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
