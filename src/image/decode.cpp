module aqr.image;

import std;

namespace aqr {

namespace {

bool starts_with(std::span<const std::byte> bytes, std::initializer_list<unsigned char> prefix) {
    return bytes.size() >= prefix.size() && std::ranges::equal(bytes.first(prefix.size()), prefix, {}, {}, [](unsigned char value) {
               return std::byte{value};
           });
}

}

namespace detail {

int jpeg_orientation(std::span<const std::byte> bytes) {
    const auto at = [&](std::size_t index) { return static_cast<unsigned>(bytes[index]); };
    // Segments follow the start marker, each with a two-byte length that counts itself.
    std::size_t offset = 2;
    while (offset + 4 <= bytes.size() && at(offset) == 0xff) {
        const unsigned marker = at(offset + 1);

        // Stop at image data because EXIF must precede it.
        if (marker == 0xda || marker == 0xd9) {
            break;
        }

        const std::size_t length = (at(offset + 2) << 8) | at(offset + 3);

        if (length < 2 || offset + 2 + length > bytes.size()) {
            break;
        }

        const auto segment = bytes.subspan(offset + 4, length - 2);
        offset += 2 + length;
        constexpr std::array<unsigned char, 6> exif = {'E', 'x', 'i', 'f', 0, 0};

        if (marker != 0xe1 || segment.size() < 14 || !std::ranges::equal(segment.first(6), exif, {}, {}, [](unsigned char value) { return std::byte{value}; })) {
            continue;
        }

        const auto tiff = segment.subspan(6);
        const bool little = tiff[0] == std::byte{'I'};
        const auto read = [&](std::size_t index, std::size_t size) -> std::optional<std::uint32_t> {
            if (index + size > tiff.size()) {
                return std::nullopt;
            }

            std::uint32_t value = 0;

            for (std::size_t byte = 0; byte < size; ++byte) {
                const auto part = static_cast<std::uint32_t>(tiff[index + (little ? size - 1 - byte : byte)]);
                value = (value << 8) | part;
            }

            return value;
        };
        const auto directory = read(4, 4);
        const auto count = directory ? read(*directory, 2) : std::nullopt;

        if (!count) {
            return 1;
        }

        for (std::uint32_t entry = 0; entry < *count; ++entry) {
            const std::size_t place = *directory + 2 + std::size_t{entry} * 12;
            const auto tag = read(place, 2);

            if (!tag) {
                return 1;
            }

            if (*tag != 0x0112) {
                continue;
            }

            const auto value = read(place + 8, 2);
            return value && *value >= 1 && *value <= 8 ? static_cast<int>(*value) : 1;
        }

        return 1;
    }
    return 1;
}

std::optional<pixel_size> covering_size(pixel_size natural, aqr::size request) {
    const auto ratio = [](float wanted, int have) { return wanted > 0 ? static_cast<double>(wanted) / have : 0.0; };
    const double scale = std::max(ratio(request.width, natural.width), ratio(request.height, natural.height));

    if (scale <= 0 || scale >= 1) {
        return std::nullopt;
    }

    const auto scaled = [scale](int have) { return std::clamp(static_cast<int>(std::ceil(have * scale - 1e-6)), 1, have); };
    const pixel_size target{scaled(natural.width), scaled(natural.height)};
    return target == natural ? std::nullopt : std::optional(target);
}

namespace {

struct coverage {
    std::size_t first = 0;
    std::vector<float> weights;
};

std::vector<coverage> area_coverage(int from, int to) {
    std::vector<coverage> result(static_cast<std::size_t>(to));
    const double ratio = static_cast<double>(from) / to;

    for (int target = 0; target < to; ++target) {
        const double start = target * ratio;
        const double end = std::min((target + 1) * ratio, static_cast<double>(from));
        auto& covered = result[static_cast<std::size_t>(target)];
        covered.first = static_cast<std::size_t>(start);

        for (auto source = covered.first; static_cast<double>(source) < end; ++source) {
            const double overlap = std::min(end, source + 1.0) - std::max(start, static_cast<double>(source));
            covered.weights.push_back(static_cast<float>(overlap / ratio));
        }
    }

    return result;
}

}

image reduce_image(const image& source, pixel_size target) {
    require(target.width > 0 && target.height > 0 && target.width <= source.width() && target.height <= source.height(), "An image can only be reduced.");
    const auto from = source.rgba();
    const auto width = static_cast<std::size_t>(source.width());
    const auto height = static_cast<std::size_t>(source.height());
    const auto columns = area_coverage(source.width(), target.width);
    const auto rows = area_coverage(source.height(), target.height);
    const auto target_width = static_cast<std::size_t>(target.width);

    std::vector<float> narrowed(target_width * height * 4);

    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < target_width; ++x) {
            const auto& covered = columns[x];

            for (std::size_t i = 0; i < covered.weights.size(); ++i) {
                const auto at = (y * width + covered.first + i) * 4;

                for (std::size_t channel = 0; channel < 4; ++channel) {
                    narrowed[(y * target_width + x) * 4 + channel] += covered.weights[i] * from[at + channel];
                }
            }
        }
    }

    std::vector<std::uint8_t> rgba(target_width * static_cast<std::size_t>(target.height) * 4);

    for (std::size_t y = 0; y < rows.size(); ++y) {
        const auto& covered = rows[y];

        for (std::size_t x = 0; x < target_width; ++x) {
            for (std::size_t channel = 0; channel < 4; ++channel) {
                float sum = 0;

                for (std::size_t i = 0; i < covered.weights.size(); ++i) {
                    sum += covered.weights[i] * narrowed[((covered.first + i) * target_width + x) * 4 + channel];
                }

                rgba[(y * target_width + x) * 4 + channel] = static_cast<std::uint8_t>(std::clamp(std::lround(sum), 0L, 255L));
            }
        }
    }

    return image::from_premultiplied_rgba(target.width, target.height, std::move(rgba)).with_scale(source.scale());
}

std::vector<std::uint8_t> apply_orientation(std::vector<std::uint8_t> rgba, int& width, int& height, int orientation) {
    if (orientation < 2 || orientation > 8) {
        return rgba;
    }

    const int source_width = width;
    const int source_height = height;
    const bool turned = orientation >= 5;

    if (turned) {
        std::swap(width, height);
    }

    std::vector<std::uint8_t> result(rgba.size());

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int from_x = x;
            int from_y = y;
            switch (orientation) {
            case 2:
                from_x = source_width - 1 - x;
                break;
            case 3:
                from_x = source_width - 1 - x;
                from_y = source_height - 1 - y;
                break;
            case 4:
                from_y = source_height - 1 - y;
                break;
            case 5:
                from_x = y;
                from_y = x;
                break;
            case 6:
                from_x = y;
                from_y = source_height - 1 - x;
                break;
            case 7:
                from_x = source_width - 1 - y;
                from_y = source_height - 1 - x;
                break;
            case 8:
                from_x = source_width - 1 - y;
                from_y = x;
                break;
            default:
                break;
            }
            const auto to = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
            const auto from = (static_cast<std::size_t>(from_y) * static_cast<std::size_t>(source_width) + static_cast<std::size_t>(from_x)) * 4;
            std::copy_n(rgba.begin() + static_cast<std::ptrdiff_t>(from), 4, result.begin() + static_cast<std::ptrdiff_t>(to));
        }
    }

    return result;
}

}

std::chrono::milliseconds detail::frame_duration(std::chrono::milliseconds stored) {
    using namespace std::chrono_literals;
    return stored <= 10ms ? 100ms : stored;
}

namespace {

enum class image_format {
    png,
    jpeg,
    webp,
    gif,
};

std::expected<image_format, std::string> detect_format(std::span<const std::byte> bytes) {
    if (starts_with(bytes, {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'})) {
        if constexpr (AQR_WITH_PNG) {
            return image_format::png;
        } else {
            return std::unexpected("AquariTK was built without PNG support");
        }
    }

    if (starts_with(bytes, {0xff, 0xd8, 0xff})) {
        if constexpr (AQR_WITH_JPEG) {
            return image_format::jpeg;
        } else {
            return std::unexpected("AquariTK was built without JPEG support");
        }
    }

    if (starts_with(bytes, {'R', 'I', 'F', 'F'}) && bytes.size() >= 12 && starts_with(bytes.subspan(8), {'W', 'E', 'B', 'P'})) {
        if constexpr (AQR_WITH_WEBP) {
            return image_format::webp;
        } else {
            return std::unexpected("AquariTK was built without WebP support");
        }
    }

    if (starts_with(bytes, {'G', 'I', 'F', '8', '7', 'a'}) || starts_with(bytes, {'G', 'I', 'F', '8', '9', 'a'})) {
        if constexpr (AQR_WITH_GIF) {
            return image_format::gif;
        } else {
            return std::unexpected("AquariTK was built without GIF support");
        }
    }

    return std::unexpected("The image isn't a PNG, JPEG, WebP or GIF file");
}

std::expected<int, std::string> decode_frames(std::span<const std::byte> bytes, aqr::size request, const detail::frame_sink& add) {
    const auto format = detect_format(bytes);

    if (!format) {
        return std::unexpected(format.error());
    }

    const auto still = [&](std::expected<image, std::string> decoded) -> std::expected<int, std::string> {
        if (!decoded) {
            return std::unexpected(decoded.error());
        }

        add(*std::move(decoded), {});
        return 1;
    };

    switch (*format) {
    case image_format::png:
        if constexpr (AQR_WITH_PNG) {
            return still(detail::decode_png(bytes));
        }

        break;
    case image_format::jpeg:
        if constexpr (AQR_WITH_JPEG) {
            return still(detail::decode_jpeg(bytes, request));
        }

        break;
    case image_format::webp:
        if constexpr (AQR_WITH_WEBP) {
            return detail::decode_webp(bytes, add);
        }

        break;
    case image_format::gif:
        if constexpr (AQR_WITH_GIF) {
            return detail::decode_gif(bytes, add);
        }

        break;
    }

    std::unreachable();
}

image reduced(image decoded, aqr::size request) {
    if (const auto target = detail::covering_size({decoded.width(), decoded.height()}, request)) {
        return detail::reduce_image(decoded, *target);
    }

    return decoded;
}

std::expected<std::vector<std::byte>, std::string> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        return std::unexpected(std::format("Can't open {}", path.string()));
    }

    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto view = std::as_bytes(std::span(bytes));
    return std::vector<std::byte>(view.begin(), view.end());
}
}

std::expected<image, std::string> decode_image(std::span<const std::byte> bytes, const decode_options& options) {
    image first;
    const auto decoded = decode_frames(bytes, options.source_size, [&](image frame, std::chrono::milliseconds) {
        first = std::move(frame);
        return false;
    });

    if (!decoded) {
        return std::unexpected(decoded.error());
    }

    return reduced(std::move(first), options.source_size);
}

std::expected<animated_image, std::string> decode_animation(std::span<const std::byte> bytes, const decode_options& options) {
    std::vector<animation_frame> frames;
    std::size_t total = 0;
    bool too_large = false;
    const auto plays = decode_frames(bytes, options.source_size, [&](image frame, std::chrono::milliseconds duration) {
        frame = reduced(std::move(frame), options.source_size);
        total += frame.rgba().size();

        if (total > max_decoded_animation_bytes) {
            too_large = true;
            return false;
        }

        frames.push_back({std::move(frame), detail::frame_duration(duration)});
        return true;
    });

    if (!plays) {
        return std::unexpected(plays.error());
    }

    if (too_large) {
        return std::unexpected(std::format("The animation's frames take more than {} MiB", max_decoded_animation_bytes >> 20));
    }

    return animated_image::from_frames(std::move(frames), *plays);
}

std::span<const std::string_view> decodable_mime_types() {
    static const std::vector<std::string_view> types = [] {
        std::vector<std::string_view> built;

        if constexpr (AQR_WITH_PNG) {
            built.emplace_back("image/png");
        }

        if constexpr (AQR_WITH_JPEG) {
            built.emplace_back("image/jpeg");
        }

        if constexpr (AQR_WITH_WEBP) {
            built.emplace_back("image/webp");
        }

        if constexpr (AQR_WITH_GIF) {
            built.emplace_back("image/gif");
        }

        return built;
    }();
    return types;
}

std::expected<std::vector<std::byte>, std::string> encode_png(const image& source) {
    detail::require(!source.empty(), "Encoding needs an image");

    if constexpr (AQR_WITH_PNG) {
        return detail::write_png(source);
    } else {
        return std::unexpected("AquariTK was built without PNG support");
    }
}

std::expected<image, std::string> load_image(const std::filesystem::path& path, const decode_options& options) {
    const auto bytes = read_file(path);

    if (!bytes) {
        return std::unexpected(bytes.error());
    }

    auto decoded = decode_image(*bytes, options);

    if (!decoded) {
        return std::unexpected(std::format("{}: {}", path.string(), decoded.error()));
    }

    return decoded;
}

std::expected<animated_image, std::string> load_animation(const std::filesystem::path& path, const decode_options& options) {
    const auto bytes = read_file(path);

    if (!bytes) {
        return std::unexpected(bytes.error());
    }

    auto decoded = decode_animation(*bytes, options);

    if (!decoded) {
        return std::unexpected(std::format("{}: {}", path.string(), decoded.error()));
    }

    return decoded;
}
}
