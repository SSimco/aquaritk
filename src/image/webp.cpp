module;

#include <webp/demux.h>

module aqr.image;

import std;

namespace aqr::detail {

// The WebP animation decoder accepts still images and composites frames onto the animation canvas.
std::expected<int, std::string> decode_webp(std::span<const std::byte> bytes, const frame_sink& add) {
    WebPAnimDecoderOptions options;

    if (!WebPAnimDecoderOptionsInit(&options)) {
        return std::unexpected("Can't set up the WebP decoder");
    }

    options.color_mode = MODE_RGBA;
    const WebPData data{reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
    const std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> decoder(WebPAnimDecoderNew(&data, &options), WebPAnimDecoderDelete);
    WebPAnimInfo info{};

    if (!decoder || !WebPAnimDecoderGetInfo(decoder.get(), &info)) {
        return std::unexpected("Can't read the WebP image");
    }

    if (info.canvas_width > max_decoded_size || info.canvas_height > max_decoded_size) {
        return std::unexpected(std::format("The WebP image is too large, at {}x{}", info.canvas_width, info.canvas_height));
    }

    const auto width = static_cast<int>(info.canvas_width);
    const auto height = static_cast<int>(info.canvas_height);
    const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    int previous = 0;

    while (WebPAnimDecoderHasMoreFrames(decoder.get())) {
        std::uint8_t* pixels = nullptr;
        // WebP timestamps identify frame end times in milliseconds.
        int timestamp = 0;

        if (!WebPAnimDecoderGetNext(decoder.get(), &pixels, &timestamp)) {
            return std::unexpected("Can't decode the WebP image");
        }

        const std::chrono::milliseconds duration{std::max(timestamp - previous, 0)};
        previous = timestamp;

        if (!add(image::from_rgba(width, height, std::vector<std::uint8_t>(pixels, pixels + size)), duration)) {
            break;
        }
    }

    // WebP uses zero for continuous playback.
    return static_cast<int>(info.loop_count);
}
}
