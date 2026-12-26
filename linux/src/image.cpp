#include "iw3xo/image.hpp"

#include "iw3xo/text.hpp"

#include <limits>
#include <stdexcept>
#include <string>

namespace iw3xo::image {

std::vector<std::uint8_t> tga_bytes(std::uint32_t width, std::uint32_t height,
                                    const std::uint8_t* pixels, std::size_t pixel_count,
                                    std::uint8_t data_channels,
                                    std::uint8_t file_channels) {
    if (width == 0 || height == 0 || width > 65535 || height > 65535) {
        throw std::invalid_argument("TGA dimensions must be between 1 and 65535");
    }
    if (data_channels == 0 || data_channels > 4 || file_channels == 0 ||
        file_channels > 4 || file_channels > data_channels) {
        throw std::invalid_argument("TGA channel counts must be in the range 1..4");
    }
    const std::uint64_t expected_pixels = static_cast<std::uint64_t>(width) * height;
    if (expected_pixels != pixel_count) {
        throw std::invalid_argument("TGA pixel count does not match its dimensions");
    }
    if (pixel_count != 0 && pixels == nullptr) {
        throw std::invalid_argument("TGA pixel buffer is null");
    }
    if (pixel_count > (std::numeric_limits<std::size_t>::max() - 18) / file_channels) {
        throw std::overflow_error("TGA output is too large");
    }

    std::vector<std::uint8_t> result(18 + pixel_count * file_channels, 0);
    result[2] = 2; // uncompressed true-color image
    result[12] = static_cast<std::uint8_t>(width & 0xff);
    result[13] = static_cast<std::uint8_t>((width >> 8) & 0xff);
    result[14] = static_cast<std::uint8_t>(height & 0xff);
    result[15] = static_cast<std::uint8_t>((height >> 8) & 0xff);
    result[16] = static_cast<std::uint8_t>(file_channels * 8);
    result[17] = 0x20; // top-left origin

    for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
        for (std::uint8_t channel = 0; channel < file_channels; ++channel) {
            result[18 + pixel * file_channels + channel] =
                pixels[pixel * data_channels + (channel % data_channels)];
        }
    }
    return result;
}

void tga_write(const std::string& path, std::uint32_t width, std::uint32_t height,
               const std::uint8_t* pixels, std::size_t pixel_count,
               std::uint8_t data_channels, std::uint8_t file_channels) {
    const auto bytes = tga_bytes(width, height, pixels, pixel_count, data_channels,
                                 file_channels);
    const std::string contents(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    text::write_file_atomic(path, contents);
}

} // namespace iw3xo::image
