#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iw3xo::iwi {

// Format IDs use the names from the IWI specification. Uncompressed
// BGR/BGRA payloads are converted to the same BGRA byte order used by
// image::tga_bytes; decoded pixels below are always BGRA.
enum class Format : std::uint8_t {
    invalid = 0,
    rgba8 = 0x01,
    rgb8 = 0x02,
    luminance_alpha = 0x03,
    luminance = 0x04,
    alpha = 0x05,
    wavelet_rgba = 0x06,
    wavelet_rgb = 0x07,
    wavelet_luminance_alpha = 0x08,
    wavelet_luminance = 0x09,
    wavelet_alpha = 0x0a,
    dxt1 = 0x0b,
    dxt3 = 0x0c,
    dxt5 = 0x0d,
    dxn = 0x0e,
};

struct Mip {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t depth = 1;

    // Compressed bytes for this level, including all cube faces or volume
    // slices. Mip levels are stored in the Texture in mip-0-first order.
    std::vector<std::uint8_t> compressed;

    // Decoded BGRA pixels. For a cubemap, faces are consecutive; for a
    // volume, slices are consecutive. Each pixel occupies four bytes.
    std::vector<std::uint8_t> pixels;
};

struct Texture {
    std::uint8_t version = 0;
    Format format = Format::invalid;
    std::uint8_t flags = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t depth = 1;
    bool cubemap = false;
    bool volume = false;
    bool mipmaps = false;
    std::vector<Mip> mip_levels;
};

// Parses the CoD4/IW3 IWI v6 container. Unsupported versions, wavelet
// formats, malformed sizes and truncated data are reported as exceptions.
[[nodiscard]] Texture parse(const std::string& source,
                            const std::string& source_name = "<memory>");
[[nodiscard]] Texture read(const std::string& path);

[[nodiscard]] const char* format_name(Format format);
[[nodiscard]] std::size_t face_count(const Texture& texture);

} // namespace iw3xo::iwi
