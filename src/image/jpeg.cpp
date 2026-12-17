module;

#include <turbojpeg.h>

module aqr.image;

import std;

namespace aqr::detail {

namespace {

tjscalingfactor covering_factor(tjhandle decoder, int width, int height, aqr::size request) {
    const auto target = covering_size({width, height}, request);

    if (!target) {
        return TJUNSCALED;
    }

    int count = 0;
    const tjscalingfactor* factors = tj3GetScalingFactors(&count);
    tjscalingfactor chosen = TJUNSCALED;

    for (int index = 0; factors && index < count; ++index) {
        const auto factor = factors[index];
        const int scaled_width = TJSCALED(width, factor);
        const int scaled_height = TJSCALED(height, factor);

        if (scaled_width >= target->width && scaled_height >= target->height && scaled_width < TJSCALED(width, chosen)) {
            chosen = factor;
        }
    }

    return tj3SetScalingFactor(decoder, chosen) == 0 ? chosen : TJUNSCALED;
}

}

std::expected<image, std::string> decode_jpeg(std::span<const std::byte> bytes, aqr::size request) {
    const tjhandle decoder = tj3Init(TJINIT_DECOMPRESS);

    if (!decoder) {
        return std::unexpected("Can't start the JPEG decoder");
    }

    struct destroy_on_exit {
        tjhandle decoder;
        ~destroy_on_exit() { tj3Destroy(decoder); }
    } destroyer{decoder};

    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());

    if (tj3DecompressHeader(decoder, data, bytes.size()) != 0) {
        return std::unexpected(std::format("Can't read the JPEG image: {}", tj3GetErrorStr(decoder)));
    }

    const int stored_width = tj3Get(decoder, TJPARAM_JPEGWIDTH);
    const int stored_height = tj3Get(decoder, TJPARAM_JPEGHEIGHT);

    if (stored_width <= 0 || stored_height <= 0) {
        return std::unexpected(std::format("The JPEG image has an unsupported size, {}x{}", stored_width, stored_height));
    }

    const int orientation = jpeg_orientation(bytes);
    const aqr::size stored_request = orientation >= 5 ? aqr::size{request.height, request.width} : request;
    const auto factor = covering_factor(decoder, stored_width, stored_height, stored_request);
    const int width = TJSCALED(stored_width, factor);
    const int height = TJSCALED(stored_height, factor);

    if (width > max_decoded_size || height > max_decoded_size) {
        return std::unexpected(std::format("The JPEG image has an unsupported size, {}x{}", stored_width, stored_height));
    }

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);

    // libjpeg-turbo can decode partial data after a warning, such as a truncated file.
    if (tj3Decompress8(decoder, data, bytes.size(), rgba.data(), 0, TJPF_RGBA) != 0 && tj3GetErrorCode(decoder) == TJERR_FATAL) {
        return std::unexpected(std::format("Can't decode the JPEG image: {}", tj3GetErrorStr(decoder)));
    }

    int shown_width = width;
    int shown_height = height;
    rgba = apply_orientation(std::move(rgba), shown_width, shown_height, orientation);
    return image::from_premultiplied_rgba(shown_width, shown_height, std::move(rgba));
}

}
