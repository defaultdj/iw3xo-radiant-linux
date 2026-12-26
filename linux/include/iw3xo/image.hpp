#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iw3xo::image {

// Writes an uncompressed, top-left-origin TGA. Input pixels are BGRA (or
// BGR/BGRX when data_channels is 3), matching the original Radiant exporter.
void tga_write(const std::string& path, std::uint32_t width, std::uint32_t height,
               const std::uint8_t* pixels, std::size_t pixel_count,
               std::uint8_t data_channels = 4, std::uint8_t file_channels = 3);

[[nodiscard]] std::vector<std::uint8_t> tga_bytes(std::uint32_t width,
                                                  std::uint32_t height,
                                                  const std::uint8_t* pixels,
                                                  std::size_t pixel_count,
                                                  std::uint8_t data_channels = 4,
                                                  std::uint8_t file_channels = 3);

} // namespace iw3xo::image
