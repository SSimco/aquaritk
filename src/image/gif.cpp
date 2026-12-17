module;

#include <gif_lib.h>

module aqr.image;

import std;

namespace aqr::detail {

namespace {

struct memory_source {
    std::span<const std::byte> bytes;
    std::size_t offset = 0;
};

int read_memory(GifFileType* gif, GifByteType* into, int length) {
    auto& source = *static_cast<memory_source*>(gif->UserData);
    const auto count = std::min(static_cast<std::size_t>(length), source.bytes.size() - source.offset);
    std::memcpy(into, source.bytes.data() + source.offset, count);
    source.offset += count;
    return static_cast<int>(count);
}

struct gif_closer {
    void operator()(GifFileType* gif) const { DGifCloseFile(gif, nullptr); }
};

std::string gif_error(int code) {
    const char* message = GifErrorString(code);
    return message ? message : "unknown error";
}

std::vector<int> row_order(int height, bool interlaced) {
    std::vector<int> rows;
    rows.reserve(static_cast<std::size_t>(height));

    if (!interlaced) {
        for (int row = 0; row < height; ++row) {
            rows.push_back(row);
        }

        return rows;
    }

    constexpr std::array<std::pair<int, int>, 4> passes{{{0, 8}, {4, 8}, {2, 4}, {1, 2}}};

    for (const auto& [start, step] : passes) {
        for (int row = start; row < height; row += step) {
            rows.push_back(row);
        }
    }

    return rows;
}

struct frame_area {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};

frame_area clipped_area(const GifImageDesc& frame, int width, int height) {
    const int left = std::clamp(frame.Left, 0, width);
    const int top = std::clamp(frame.Top, 0, height);
    const int right = std::clamp(frame.Left + frame.Width, left, width);
    const int bottom = std::clamp(frame.Top + frame.Height, top, height);
    return {left, top, right - left, bottom - top};
}

std::expected<void, std::string> draw_frame(GifFileType& gif, int transparent, std::vector<std::uint8_t>& canvas) {
    const GifImageDesc& frame = gif.Image;
    const ColorMapObject* colors = frame.ColorMap ? frame.ColorMap : gif.SColorMap;

    if (!colors) {
        return std::unexpected("The GIF image has no color table");
    }

    if (frame.Width <= 0 || frame.Height <= 0 || frame.Width > max_decoded_size || frame.Height > max_decoded_size) {
        return std::unexpected(std::format("The GIF image has a frame of {}x{}", frame.Width, frame.Height));
    }

    const int width = gif.SWidth;
    const int height = gif.SHeight;
    std::vector<GifPixelType> line(static_cast<std::size_t>(frame.Width));

    for (const int row : row_order(frame.Height, frame.Interlace)) {
        if (DGifGetLine(&gif, line.data(), frame.Width) == GIF_ERROR) {
            return std::unexpected(std::format("Can't decode the GIF image: {}", gif_error(gif.Error)));
        }

        const int y = frame.Top + row;

        if (y < 0 || y >= height) {
            continue;
        }

        for (int column = 0; column < frame.Width; ++column) {
            const int x = frame.Left + column;
            const int index = line[static_cast<std::size_t>(column)];

            if (x < 0 || x >= width || index == transparent || index >= colors->ColorCount) {
                continue;
            }

            const GifColorType color = colors->Colors[index];
            const auto at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
            canvas[at] = color.Red;
            canvas[at + 1] = color.Green;
            canvas[at + 2] = color.Blue;
            canvas[at + 3] = 255;
        }
    }

    return {};
}

void clear_area(std::vector<std::uint8_t>& canvas, int width, frame_area area) {
    for (int y = area.top; y < area.top + area.height; ++y) {
        const auto at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(area.left)) * 4;
        std::fill_n(canvas.begin() + static_cast<std::ptrdiff_t>(at), static_cast<std::size_t>(area.width) * 4, std::uint8_t{0});
    }
}

// The NETSCAPE2.0 extension counts the loops after the first play, with 0 for forever.
std::optional<int> netscape_loops(std::span<const GifByteType> name, std::span<const GifByteType> data) {
    constexpr std::string_view netscape = "NETSCAPE2.0";
    constexpr std::string_view animexts = "ANIMEXTS1.0";
    const auto named = [&](std::string_view expected) {
        return std::ranges::equal(name, expected, {}, {}, [](char value) { return static_cast<GifByteType>(value); });
    };

    if ((!named(netscape) && !named(animexts)) || data.size() < 3 || data[0] != 1) {
        return std::nullopt;
    }

    return data[1] | (data[2] << 8);
}
}

std::expected<int, std::string> decode_gif(std::span<const std::byte> bytes, const frame_sink& add) {
    memory_source source{bytes};
    int error = D_GIF_SUCCEEDED;
    const std::unique_ptr<GifFileType, gif_closer> gif(DGifOpen(&source, read_memory, &error));

    if (!gif) {
        return std::unexpected(std::format("Can't read the GIF image: {}", gif_error(error)));
    }

    const int width = gif->SWidth;
    const int height = gif->SHeight;

    if (width <= 0 || height <= 0 || width > max_decoded_size || height > max_decoded_size) {
        return std::unexpected(std::format("The GIF image has a size of {}x{}", width, height));
    }

    const auto read_error = [&] { return std::unexpected(std::format("Can't read the GIF image: {}", gif_error(gif->Error))); };
    // Browsers start the canvas transparent even when the logical screen specifies a background color.
    std::vector<std::uint8_t> canvas(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    GraphicsControlBlock control{.DisposalMode = DISPOSAL_UNSPECIFIED, .UserInputFlag = false, .DelayTime = 0, .TransparentColor = NO_TRANSPARENT_COLOR};
    // Without the NETSCAPE2.0 extension, a GIF plays once.
    int plays = 1;
    bool drawn = false;

    while (true) {
        GifRecordType record = UNDEFINED_RECORD_TYPE;

        if (DGifGetRecordType(gif.get(), &record) == GIF_ERROR) {
            return read_error();
        }

        switch (record) {
        case IMAGE_DESC_RECORD_TYPE: {
            if (DGifGetImageDesc(gif.get()) == GIF_ERROR) {
                return read_error();
            }

            const frame_area area = clipped_area(gif->Image, width, height);
            std::optional<std::vector<std::uint8_t>> previous;

            if (control.DisposalMode == DISPOSE_PREVIOUS) {
                previous = canvas;
            }

            if (const auto drew = draw_frame(*gif, control.TransparentColor, canvas); !drew) {
                return std::unexpected(drew.error());
            }

            drawn = true;
            const std::chrono::milliseconds duration{control.DelayTime * 10};

            if (!add(image::from_rgba(width, height, canvas), duration)) {
                return plays;
            }

            if (control.DisposalMode == DISPOSE_BACKGROUND) {
                clear_area(canvas, width, area);
            } else if (previous) {
                canvas = *std::move(previous);
            }

            control = {.DisposalMode = DISPOSAL_UNSPECIFIED, .UserInputFlag = false, .DelayTime = 0, .TransparentColor = NO_TRANSPARENT_COLOR};
            break;
        }
        case EXTENSION_RECORD_TYPE: {
            int code = 0;
            GifByteType* block = nullptr;

            if (DGifGetExtension(gif.get(), &code, &block) == GIF_ERROR) {
                return read_error();
            }

            GraphicsControlBlock parsed{};

            if (code == GRAPHICS_EXT_FUNC_CODE && block && DGifExtensionToGCB(block[0], block + 1, &parsed) == GIF_OK) {
                control = parsed;
            }

            const bool application = code == APPLICATION_EXT_FUNC_CODE && block;
            // The next sub-block overwrites the block's memory.
            const std::vector<GifByteType> application_name = application ? std::vector<GifByteType>(block + 1, block + 1 + block[0]) : std::vector<GifByteType>();

            while (block) {
                if (DGifGetExtensionNext(gif.get(), &block) == GIF_ERROR) {
                    return read_error();
                }

                if (application && block) {
                    if (const auto loops = netscape_loops(application_name, std::span<const GifByteType>(block + 1, block[0]))) {
                        plays = *loops == 0 ? 0 : *loops + 1;
                    }
                }
            }

            break;
        }
        case TERMINATE_RECORD_TYPE:
            if (!drawn) {
                return std::unexpected("The GIF file has no image");
            }

            return plays;
        default:
            break;
        }
    }
}
}
