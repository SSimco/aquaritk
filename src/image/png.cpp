module;

#include <png.h>

module aqr.image;

import std;

namespace aqr::detail {

std::expected<image, std::string> decode_png(std::span<const std::byte> bytes) {
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    // libpng permits cleanup after a successful read has already freed the image.
    struct free_on_exit {
        png_image& png;
        ~free_on_exit() { png_image_free(&png); }
    } freer{png};

    if (!png_image_begin_read_from_memory(&png, bytes.data(), bytes.size())) {
        return std::unexpected(std::format("Can't read the PNG image: {}", png.message));
    }

    if (png.width > max_decoded_size || png.height > max_decoded_size) {
        return std::unexpected(std::format("The PNG image is too large, at {}x{}", png.width, png.height));
    }

    png.format = PNG_FORMAT_RGBA;
    std::vector<std::uint8_t> rgba(PNG_IMAGE_SIZE(png));

    if (!png_image_finish_read(&png, nullptr, rgba.data(), 0, nullptr)) {
        return std::unexpected(std::format("Can't decode the PNG image: {}", png.message));
    }

    return image::from_rgba(static_cast<int>(png.width), static_cast<int>(png.height), std::move(rgba));
}

std::expected<std::vector<std::byte>, std::string> write_png(const image& source) {
    // PNG stores straight alpha.
    std::vector<std::uint8_t> rgba(source.rgba().begin(), source.rgba().end());

    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        const unsigned alpha = rgba[i + 3];

        for (std::size_t channel = 0; channel < 3; ++channel) {
            rgba[i + channel] = alpha == 0 ? 0 : static_cast<std::uint8_t>(std::min(255U, (rgba[i + channel] * 255U + alpha / 2) / alpha));
        }
    }

    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    png.width = static_cast<png_uint_32>(source.width());
    png.height = static_cast<png_uint_32>(source.height());
    png.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;

    if (!png_image_write_to_memory(&png, nullptr, &size, 0, rgba.data(), 0, nullptr)) {
        return std::unexpected(std::format("Can't encode the PNG image: {}", png.message));
    }

    std::vector<std::byte> bytes(size);

    if (!png_image_write_to_memory(&png, bytes.data(), &size, 0, rgba.data(), 0, nullptr)) {
        return std::unexpected(std::format("Can't encode the PNG image: {}", png.message));
    }

    bytes.resize(size);
    return bytes;
}

}
