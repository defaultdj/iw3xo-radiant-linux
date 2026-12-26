#include "iw3xo/iwi.hpp"

#include "iw3xo/text.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace iw3xo::iwi {
namespace {

constexpr std::size_t header_size = 28;
// A malformed dimension must not be able to trigger an unbounded allocation.
// This is deliberately generous for normal game textures and 4K/8K previews.
constexpr std::size_t max_texture_bytes = 512ULL * 1024ULL * 1024ULL;

[[noreturn]] void fail(const std::string& source_name, const std::string& message) {
    throw std::runtime_error(source_name + ": " + message);
}

void require(bool condition, const std::string& source_name, const std::string& message) {
    if (!condition) {
        fail(source_name, message);
    }
}

std::uint16_t read_u16(const std::uint8_t* data) {
    return static_cast<std::uint16_t>(data[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[1]) << 8U);
}

std::uint32_t read_u32(const std::uint8_t* data) {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8U) |
           (static_cast<std::uint32_t>(data[2]) << 16U) |
           (static_cast<std::uint32_t>(data[3]) << 24U);
}

std::uint64_t read_u64(const std::uint8_t* data) {
    std::uint64_t result = 0;
    for (unsigned index = 0; index < 8; ++index) {
        result |= static_cast<std::uint64_t>(data[index]) << (index * 8U);
    }
    return result;
}

std::string format_code(std::uint8_t value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result = "0x00";
    result[2] = digits[(value >> 4U) & 0x0fU];
    result[3] = digits[value & 0x0fU];
    return result;
}

std::size_t multiply(std::size_t left, std::size_t right) {
    if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
        throw std::overflow_error("IWI size overflow");
    }
    return left * right;
}

std::size_t add(std::size_t left, std::size_t right) {
    if (right > std::numeric_limits<std::size_t>::max() - left) {
        throw std::overflow_error("IWI size overflow");
    }
    return left + right;
}

bool supported(Format format) {
    switch (format) {
    case Format::rgba8:
    case Format::rgb8:
    case Format::luminance_alpha:
    case Format::luminance:
    case Format::alpha:
    case Format::dxt1:
    case Format::dxt3:
    case Format::dxt5:
    case Format::dxn:
        return true;
    default:
        return false;
    }
}

struct FormatInfo {
    std::size_t bytes_per_pixel = 0;
    std::size_t block_bytes = 0;
    bool block_compressed = false;
};

FormatInfo format_info(Format format) {
    switch (format) {
    case Format::rgba8:
        return FormatInfo{4, 0, false};
    case Format::rgb8:
        return FormatInfo{3, 0, false};
    case Format::luminance_alpha:
        return FormatInfo{2, 0, false};
    case Format::luminance:
    case Format::alpha:
        return FormatInfo{1, 0, false};
    case Format::dxt1:
        return FormatInfo{0, 8, true};
    case Format::dxt3:
    case Format::dxt5:
    case Format::dxn:
        return FormatInfo{0, 16, true};
    default:
        throw std::invalid_argument("unsupported IWI pixel format");
    }
}

std::uint32_t mip_dimension(std::uint32_t value, std::size_t level) {
    if (level >= 32) {
        return 1;
    }
    return std::max(1U, value >> level);
}

std::size_t mip_count(const Texture& texture) {
    std::uint32_t largest = std::max(texture.width, texture.height);
    if (texture.volume) {
        largest = std::max(largest, texture.depth);
    }
    std::size_t result = 0;
    while (largest != 0) {
        ++result;
        largest >>= 1U;
    }
    return result;
}

std::size_t compressed_mip_size(Format format, std::uint32_t width,
                                std::uint32_t height, std::uint32_t depth) {
    const FormatInfo info = format_info(format);
    if (info.block_compressed) {
        const std::size_t blocks_x = (static_cast<std::size_t>(width) + 3) / 4;
        const std::size_t blocks_y = (static_cast<std::size_t>(height) + 3) / 4;
        return multiply(multiply(multiply(blocks_x, blocks_y), depth), info.block_bytes);
    }
    return multiply(multiply(multiply(width, height), depth), info.bytes_per_pixel);
}

std::size_t decoded_size(std::uint32_t width, std::uint32_t height,
                         std::uint32_t depth, std::size_t faces) {
    return multiply(multiply(multiply(multiply(width, height), depth), faces), 4);
}

void account(std::size_t& total, std::size_t amount) {
    total = add(total, amount);
    if (total > max_texture_bytes) {
        throw std::runtime_error("IWI texture exceeds the 512 MiB safety limit");
    }
}

struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
};

std::uint8_t expand5(std::uint16_t value) {
    return static_cast<std::uint8_t>((value << 3U) | (value >> 2U));
}

std::uint8_t expand6(std::uint16_t value) {
    return static_cast<std::uint8_t>((value << 2U) | (value >> 4U));
}

Color color565(std::uint16_t value) {
    return Color{expand5(static_cast<std::uint16_t>((value >> 11U) & 0x1fU)),
                 expand6(static_cast<std::uint16_t>((value >> 5U) & 0x3fU)),
                 expand5(static_cast<std::uint16_t>(value & 0x1fU))};
}

std::uint8_t interpolate_channel(std::uint8_t first, std::uint8_t second,
                                 unsigned first_weight, unsigned second_weight) {
    const unsigned sum = first_weight + second_weight;
    return static_cast<std::uint8_t>(
        (static_cast<unsigned>(first) * first_weight +
         static_cast<unsigned>(second) * second_weight) /
        sum);
}

Color interpolate(const Color& first, const Color& second,
                  unsigned first_weight, unsigned second_weight) {
    return Color{interpolate_channel(first.red, second.red, first_weight, second_weight),
                 interpolate_channel(first.green, second.green, first_weight, second_weight),
                 interpolate_channel(first.blue, second.blue, first_weight, second_weight)};
}

struct ColorBlock {
    std::array<Color, 4> colors{};
    std::array<std::uint8_t, 4> alpha{255, 255, 255, 255};
    bool four_color = true;
};

ColorBlock decode_color_block(const std::uint8_t* data, bool dxt1) {
    const std::uint16_t first = read_u16(data);
    const std::uint16_t second = read_u16(data + 2);
    ColorBlock result;
    result.colors[0] = color565(first);
    result.colors[1] = color565(second);
    result.four_color = !dxt1 || first > second;

    if (result.four_color) {
        result.colors[2] = interpolate(result.colors[0], result.colors[1], 2, 1);
        result.colors[3] = interpolate(result.colors[0], result.colors[1], 1, 2);
    } else {
        result.colors[2] = interpolate(result.colors[0], result.colors[1], 1, 1);
        result.colors[3] = Color{};
        result.alpha[3] = 0;
    }
    return result;
}

std::array<std::uint8_t, 16> decode_alpha_block(const std::uint8_t* data) {
    std::array<std::uint8_t, 8> table{};
    table[0] = data[0];
    table[1] = data[1];
    if (table[0] > table[1]) {
        table[2] = interpolate_channel(table[0], table[1], 6, 1);
        table[3] = interpolate_channel(table[0], table[1], 5, 2);
        table[4] = interpolate_channel(table[0], table[1], 4, 3);
        table[5] = interpolate_channel(table[0], table[1], 3, 4);
        table[6] = interpolate_channel(table[0], table[1], 2, 5);
        table[7] = interpolate_channel(table[0], table[1], 1, 6);
    } else {
        table[2] = interpolate_channel(table[0], table[1], 4, 1);
        table[3] = interpolate_channel(table[0], table[1], 3, 2);
        table[4] = interpolate_channel(table[0], table[1], 2, 3);
        table[5] = interpolate_channel(table[0], table[1], 1, 4);
        table[6] = 0;
        table[7] = 255;
    }

    std::uint64_t indices = 0;
    for (unsigned index = 0; index < 6; ++index) {
        indices |= static_cast<std::uint64_t>(data[2 + index]) << (index * 8U);
    }
    std::array<std::uint8_t, 16> result{};
    for (std::size_t pixel = 0; pixel < result.size(); ++pixel) {
        result[pixel] = table[(indices >> (pixel * 3U)) & 7U];
    }
    return result;
}

void decode_uncompressed(Format format, const std::uint8_t* source,
                         std::uint8_t* destination, std::uint32_t width,
                         std::uint32_t height) {
    const FormatInfo info = format_info(format);
    const std::size_t count = static_cast<std::size_t>(width) * height;
    for (std::size_t pixel = 0; pixel < count; ++pixel) {
        const std::uint8_t* input = source + pixel * info.bytes_per_pixel;
        std::uint8_t* output = destination + pixel * 4;
        switch (format) {
        case Format::rgba8:
            output[0] = input[0];
            output[1] = input[1];
            output[2] = input[2];
            output[3] = input[3];
            break;
        case Format::rgb8:
            output[0] = input[0];
            output[1] = input[1];
            output[2] = input[2];
            output[3] = 255;
            break;
        case Format::luminance_alpha:
            output[0] = input[0];
            output[1] = input[0];
            output[2] = input[0];
            output[3] = input[1];
            break;
        case Format::luminance:
            output[0] = input[0];
            output[1] = input[0];
            output[2] = input[0];
            output[3] = 255;
            break;
        case Format::alpha:
            output[0] = 0;
            output[1] = 0;
            output[2] = 0;
            output[3] = input[0];
            break;
        default:
            throw std::invalid_argument("not an uncompressed IWI format");
        }
    }
}

void decode_blocks(Format format, const std::uint8_t* source,
                   std::uint8_t* destination, std::uint32_t width,
                   std::uint32_t height) {
    const std::size_t blocks_x = (static_cast<std::size_t>(width) + 3) / 4;
    const std::size_t blocks_y = (static_cast<std::size_t>(height) + 3) / 4;
    const std::size_t block_bytes = format_info(format).block_bytes;

    for (std::size_t block_y = 0; block_y < blocks_y; ++block_y) {
        for (std::size_t block_x = 0; block_x < blocks_x; ++block_x) {
            const std::uint8_t* block =
                source + (block_y * blocks_x + block_x) * block_bytes;

            if (format == Format::dxn) {
                const auto red = decode_alpha_block(block);
                const auto green = decode_alpha_block(block + 8);
                for (std::size_t y = 0; y < 4; ++y) {
                    for (std::size_t x = 0; x < 4; ++x) {
                        const std::size_t local_x = block_x * 4 + x;
                        const std::size_t local_y = block_y * 4 + y;
                        if (local_x >= width || local_y >= height) {
                            continue;
                        }
                        const std::size_t pixel = y * 4 + x;
                        std::uint8_t* output =
                            destination + (local_y * width + local_x) * 4;
                        output[0] = 0;
                        output[1] = green[pixel];
                        output[2] = red[pixel];
                        output[3] = 255;
                    }
                }
                continue;
            }

            const bool dxt1 = format == Format::dxt1;
            const std::uint8_t* color_data = block + (dxt1 ? 0 : 8);
            const ColorBlock colors = decode_color_block(color_data, dxt1);
            std::array<std::uint8_t, 16> alpha{};
            std::uint64_t explicit_alpha = 0;
            if (format == Format::dxt3) {
                explicit_alpha = read_u64(block);
            } else if (format == Format::dxt5) {
                alpha = decode_alpha_block(block);
            }

            const std::uint32_t color_indices = read_u32(color_data + 4);
            for (std::size_t y = 0; y < 4; ++y) {
                for (std::size_t x = 0; x < 4; ++x) {
                    const std::size_t local_x = block_x * 4 + x;
                    const std::size_t local_y = block_y * 4 + y;
                    if (local_x >= width || local_y >= height) {
                        continue;
                    }
                    const std::size_t pixel = y * 4 + x;
                    const std::size_t color_index = (color_indices >> (pixel * 2U)) & 3U;
                    const Color& color = colors.colors[color_index];
                    std::uint8_t alpha_value = 255;
                    if (dxt1) {
                        alpha_value = colors.alpha[color_index];
                    } else if (format == Format::dxt3) {
                        alpha_value = static_cast<std::uint8_t>(
                            ((explicit_alpha >> (pixel * 4U)) & 0x0fU) * 17U);
                    } else {
                        alpha_value = alpha[pixel];
                    }
                    std::uint8_t* output =
                        destination + (local_y * width + local_x) * 4;
                    output[0] = color.blue;
                    output[1] = color.green;
                    output[2] = color.red;
                    output[3] = alpha_value;
                }
            }
        }
    }
}

std::vector<std::uint8_t> decode(Format format, const std::vector<std::uint8_t>& compressed,
                                 std::uint32_t width, std::uint32_t height,
                                 std::uint32_t depth, std::size_t faces) {
    const FormatInfo info = format_info(format);
    const std::size_t slice_compressed =
        compressed_mip_size(format, width, height, 1);
    const std::size_t slice_pixels = static_cast<std::size_t>(width) * height * 4;
    std::vector<std::uint8_t> result(decoded_size(width, height, depth, faces));

    for (std::size_t face = 0; face < faces; ++face) {
        for (std::uint32_t slice = 0; slice < depth; ++slice) {
            const std::size_t slice_index = face * depth + slice;
            const std::uint8_t* input = compressed.data() + slice_index * slice_compressed;
            std::uint8_t* output = result.data() + slice_index * slice_pixels;
            if (info.block_compressed) {
                decode_blocks(format, input, output, width, height);
            } else {
                decode_uncompressed(format, input, output, width, height);
            }
        }
    }
    return result;
}

} // namespace

Texture parse(const std::string& source, const std::string& source_name) {
    require(source.size() >= 4, source_name, "truncated IWI version header");
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(source.data());
    require(bytes[0] == 'I' && bytes[1] == 'W' && bytes[2] == 'i', source_name,
            "invalid IWI magic");
    require(bytes[3] == 6, source_name,
            "unsupported IWI version " + std::to_string(bytes[3]) + " (expected 6)");
    require(source.size() >= header_size, source_name, "truncated IWI header");

    Texture texture;
    texture.version = bytes[3];
    texture.format = static_cast<Format>(bytes[4]);
    texture.flags = bytes[5];
    texture.width = read_u16(bytes + 6);
    texture.height = read_u16(bytes + 8);
    texture.depth = read_u16(bytes + 10);
    texture.cubemap = (texture.flags & 0x04U) != 0;
    texture.volume = (texture.flags & 0x08U) != 0;
    texture.mipmaps = (texture.flags & 0x02U) == 0;

    require(supported(texture.format), source_name,
            "unsupported IWI format " + format_code(bytes[4]));
    require(texture.width != 0 && texture.height != 0 && texture.depth != 0,
            source_name, "IWI dimensions must be nonzero");
    require(!(texture.cubemap && texture.volume), source_name,
            "IWI cubemap and volume flags are mutually exclusive");
    require(!texture.cubemap && !texture.volume ? texture.depth == 1 : true,
            source_name, "2D IWI depth must be 1");
    require(!texture.cubemap || texture.depth == 1, source_name,
            "cubemap IWI depth must be 1");

    const std::size_t faces = face_count(texture);
    const std::size_t levels = texture.mipmaps ? mip_count(texture) : 1;
    texture.mip_levels.resize(levels);

    std::size_t cursor = header_size;
    std::size_t current_file_size = header_size;
    std::size_t total_compressed = header_size;
    std::size_t total_decoded = 0;
    for (std::size_t reverse = levels; reverse-- > 0;) {
        const std::size_t level = reverse;
        Mip mip;
        mip.width = mip_dimension(texture.width, level);
        mip.height = mip_dimension(texture.height, level);
        mip.depth = texture.volume ? mip_dimension(texture.depth, level) : 1;

        const std::size_t one_slice = compressed_mip_size(
            texture.format, mip.width, mip.height, mip.depth);
        const std::size_t compressed_size = multiply(one_slice, faces);
        current_file_size = add(current_file_size, compressed_size);
        if (level < 4) {
            const std::uint32_t expected = read_u32(bytes + 12 + level * 4);
            require(current_file_size == expected, source_name,
                    "invalid file size for picmip " + std::to_string(level));
        }
        require(cursor <= source.size() && compressed_size <= source.size() - cursor,
                source_name, "truncated IWI mip level " + std::to_string(level));

        const std::size_t decoded = decoded_size(mip.width, mip.height, mip.depth, faces);
        account(total_compressed, compressed_size);
        account(total_decoded, decoded);
        mip.compressed.assign(bytes + cursor, bytes + cursor + compressed_size);
        cursor += compressed_size;
        mip.pixels = decode(texture.format, mip.compressed, mip.width, mip.height,
                            mip.depth, faces);
        texture.mip_levels[level] = std::move(mip);
    }

    require(cursor == source.size(), source_name, "trailing data after IWI image");
    return texture;
}

Texture read(const std::string& path) {
    return parse(text::read_file(path), path);
}

const char* format_name(Format format) {
    switch (format) {
    case Format::rgba8:
        return "RGBA8";
    case Format::rgb8:
        return "RGB8";
    case Format::luminance_alpha:
        return "LuminanceAlpha";
    case Format::luminance:
        return "Luminance";
    case Format::alpha:
        return "Alpha";
    case Format::wavelet_rgba:
        return "WaveletRGBA";
    case Format::wavelet_rgb:
        return "WaveletRGB";
    case Format::wavelet_luminance_alpha:
        return "WaveletLuminanceAlpha";
    case Format::wavelet_luminance:
        return "WaveletLuminance";
    case Format::wavelet_alpha:
        return "WaveletAlpha";
    case Format::dxt1:
        return "DXT1";
    case Format::dxt3:
        return "DXT3";
    case Format::dxt5:
        return "DXT5";
    case Format::dxn:
        return "DXN/BC5";
    default:
        return "unknown";
    }
}

std::size_t face_count(const Texture& texture) {
    return texture.cubemap ? 6 : 1;
}

} // namespace iw3xo::iwi
