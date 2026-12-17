export module aqr.image:decode;

import std;
import :pixels;

namespace aqr {

/** Maximum decoded dimension, in pixels. */
export constexpr int max_decoded_size = 16384;

/** Maximum size of an animation's decoded frames together, in bytes. */
export constexpr std::size_t max_decoded_animation_bytes = std::size_t{512} << 20;

/**
    The target size preserves the aspect ratio and covers both requested dimensions. Zero leaves an
    axis unconstrained. Smaller images keep their size.
*/
export struct decode_options {
    aqr::size source_size;

    bool operator==(const decode_options&) const = default;
};

/** Decodes an image from bytes. For an animated source, returns the first composited frame. */
export std::expected<image, std::string> decode_image(std::span<const std::byte> bytes, const decode_options& options = {});

/** Reads and decodes an image file using the requested source size. Returns an error if reading or decoding fails. */
export std::expected<image, std::string> load_image(const std::filesystem::path& path, const decode_options& options = {});

/**
    Decodes every frame of an animated WebP or GIF file. Other files give one frame. Frames of 10
    milliseconds or less last 100 milliseconds, as browsers show them.
*/
export std::expected<animated_image, std::string> decode_animation(std::span<const std::byte> bytes, const decode_options& options = {});

/** Reads an image file as an animation, returning one frame for a still image. */
export std::expected<animated_image, std::string> load_animation(const std::filesystem::path& path, const decode_options& options = {});

/** The MIME types that decode_image reads, which depend on the formats the library was built with. */
export std::span<const std::string_view> decodable_mime_types();

/** Encodes the image as PNG. Returns an error for an empty image or when PNG support is unavailable. */
export std::expected<std::vector<std::byte>, std::string> encode_png(const image& source);

namespace detail {

std::expected<image, std::string> decode_png(std::span<const std::byte> bytes);
std::expected<std::vector<std::byte>, std::string> write_png(const image& source);
std::expected<image, std::string> decode_jpeg(std::span<const std::byte> bytes, aqr::size request);
using frame_sink = std::function<bool(image, std::chrono::milliseconds)>;

std::expected<int, std::string> decode_webp(std::span<const std::byte> bytes, const frame_sink& add);
std::expected<int, std::string> decode_gif(std::span<const std::byte> bytes, const frame_sink& add);

export std::chrono::milliseconds frame_duration(std::chrono::milliseconds stored);

export struct pixel_size {
    int width = 0;
    int height = 0;

    bool operator==(const pixel_size&) const = default;
};

export std::optional<pixel_size> covering_size(pixel_size natural, aqr::size request);

export image reduce_image(const image& source, pixel_size target);

export int jpeg_orientation(std::span<const std::byte> bytes);

export std::vector<std::uint8_t> apply_orientation(std::vector<std::uint8_t> rgba, int& width, int& height, int orientation);

}

}
