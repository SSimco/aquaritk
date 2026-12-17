export module aqr.gfx:external_image;

import std;
import aqr.core;

namespace aqr {

/** The channel order and alpha representation of four-byte pixels. */
export enum class pixel_format {
    rgba8_premultiplied,
    bgra8_premultiplied,
    /** Like bgra8_premultiplied, with the alpha bytes ignored. */
    bgrx8,
    /** Like rgba8_premultiplied, with the alpha bytes ignored. */
    rgbx8,
};

/** An integer rectangle in frame pixel coordinates. */
export struct pixel_rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const pixel_rect&) const = default;
};

/**
    A pixel frame that another component, such as a web engine, owns.
    The pixels must stay valid and unchanged until release runs.
    release runs on the UI thread after the last use of the frame. It must not throw.
*/
export struct shm_frame {
    int width = 0;
    int height = 0;
    /** Bytes from the start of one row to the next. Zero means width * 4. */
    std::size_t stride = 0;
    pixel_format format = pixel_format::bgra8_premultiplied;
    std::span<const std::byte> pixels{};
    /** The regions that differ from the previous frame. Empty means the whole frame. */
    std::vector<pixel_rect> damage{};
    move_only_function<void()> release{};
};

/** A borrowed DMA-BUF descriptor and the byte offset and row stride of one plane. */
export struct dmabuf_plane {
    int fd = -1;
    std::uint32_t offset = 0;
    /** Bytes from the start of one row to the next. */
    std::uint32_t stride = 0;
};

/**
    A pixel format and memory layout that a graphics device can draw from a DMA-BUF. The fourcc is a
    DRM fourcc, such as DRM_FORMAT_ARGB8888, and the modifier a DRM format modifier, such as
    DRM_FORMAT_MOD_LINEAR.
*/
export struct dmabuf_format {
    std::uint32_t fourcc = 0;
    std::uint64_t modifier = 0;

    bool operator==(const dmabuf_format&) const = default;
};

/**
    A Linux DMA-BUF frame that another component, such as a web engine, renders on the GPU.
    The fourcc is DRM_FORMAT_ARGB8888, XRGB8888, ABGR8888 or XBGR8888, with premultiplied alpha.
    Use a format and modifier that graphics_device::dmabuf_formats lists. Every plane is in the same buffer.
    Keep the descriptors open until release runs.
    Do not write to the buffer until release runs.

    Implicit synchronization waits for the producer's render operations.
    release runs on the UI thread after the last use of the frame. It must not throw.
*/
export struct dmabuf_frame {
    int width = 0;
    int height = 0;
    std::uint32_t fourcc = 0;
    std::uint64_t modifier = 0;
    std::vector<dmabuf_plane> planes{};
    move_only_function<void()> release{};
};

namespace detail {

constexpr std::uint32_t fourcc_code(char a, char b, char c, char d) {
    return static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b) << 8 | static_cast<std::uint32_t>(c) << 16 | static_cast<std::uint32_t>(d) << 24;
}

export constexpr std::uint32_t drm_argb8888 = fourcc_code('A', 'R', '2', '4');
constexpr std::uint32_t drm_xrgb8888 = fourcc_code('X', 'R', '2', '4');
constexpr std::uint32_t drm_abgr8888 = fourcc_code('A', 'B', '2', '4');
export constexpr std::uint32_t drm_xbgr8888 = fourcc_code('X', 'B', '2', '4');
export constexpr std::uint64_t drm_mod_linear = 0;

// DRM names channels by their position in a little-endian word. ARGB8888 is BGRA in memory.
export std::optional<pixel_format> pixel_format_of(std::uint32_t fourcc) {
    switch (fourcc) {
    case drm_argb8888:
        return pixel_format::bgra8_premultiplied;
    case drm_xrgb8888:
        return pixel_format::bgrx8;
    case drm_abgr8888:
        return pixel_format::rgba8_premultiplied;
    case drm_xbgr8888:
        return pixel_format::rgbx8;
    default:
        return std::nullopt;
    }
}

struct external_identity {};

struct external_frame {
    external_frame() = default;
    external_frame(const external_frame&) = delete;
    external_frame& operator=(const external_frame&) = delete;

    ~external_frame() {
        if (release) {
            release();
        }
    }

    std::shared_ptr<const external_identity> identity;
    std::uint64_t generation = 0;
    int width = 0;
    int height = 0;
    std::size_t stride = 0;
    pixel_format format = pixel_format::bgra8_premultiplied;
    std::span<const std::byte> pixels;
    std::vector<pixel_rect> damage;
    bool whole = true;
    std::uint32_t fourcc = 0;
    std::uint64_t modifier = 0;
    std::vector<dmabuf_plane> planes;
    move_only_function<void()> release;
};
}

export class external_image;

namespace detail {
std::shared_ptr<const external_frame> current_frame(const external_image& source);
}

/**
    A texture whose pixels another component replaces frame by frame, such as the output of a web
    engine. Copies share the texture. Use it only on the UI thread.
*/
export class external_image {
public:
    /** Creates a shared image handle with no frame yet. */
    external_image() : state_(std::make_shared<state>()) {}

    /** Replaces the shown frame. Widgets that draw this image must repaint to show it. */
    void update(shm_frame frame) const {
        detail::require(frame.width > 0 && frame.height > 0, "An external frame needs a positive size.");
        const std::size_t row = static_cast<std::size_t>(frame.width) * 4;
        const std::size_t stride = frame.stride == 0 ? row : frame.stride;
        detail::require(stride >= row, "An external frame's stride must hold a row.");
        detail::require(frame.pixels.size() >= stride * static_cast<std::size_t>(frame.height - 1) + row, "An external frame's pixels must cover its size.");

        auto next = std::make_shared<detail::external_frame>();
        next->identity = state_->identity;
        next->generation = ++state_->generation;
        next->width = frame.width;
        next->height = frame.height;
        next->stride = stride;
        next->format = frame.format;
        next->pixels = frame.pixels;
        next->release = std::move(frame.release);

        for (const pixel_rect& region : frame.damage) {
            const int left = std::clamp(region.x, 0, frame.width);
            const int top = std::clamp(region.y, 0, frame.height);
            const int right = std::clamp(region.x + std::max(region.width, 0), 0, frame.width);
            const int bottom = std::clamp(region.y + std::max(region.height, 0), 0, frame.height);

            if (right > left && bottom > top) {
                next->damage.push_back({left, top, right - left, bottom - top});
            }
        }

        next->whole = frame.damage.empty();
        state_->frame = std::move(next);
    }

    /** Replaces the frame with a DMA-BUF image. Widgets that draw it must repaint to show the replacement. */
    void update(dmabuf_frame frame) const {
        detail::require(frame.width > 0 && frame.height > 0, "An external frame needs a positive size.");
        const auto format = detail::pixel_format_of(frame.fourcc);
        detail::require(format.has_value(), "A DMA-BUF frame needs an ARGB8888, XRGB8888, ABGR8888 or XBGR8888 fourcc.");
        detail::require(!frame.planes.empty() && frame.planes.size() <= 4, "A DMA-BUF frame needs one to four planes.");
        detail::require(std::ranges::all_of(frame.planes, [](const dmabuf_plane& plane) { return plane.fd >= 0; }), "A DMA-BUF plane needs a file descriptor.");
        detail::require(frame.planes.front().stride >= static_cast<std::uint64_t>(frame.width) * 4, "A DMA-BUF frame's stride must hold a row.");

        auto next = std::make_shared<detail::external_frame>();
        next->identity = state_->identity;
        next->generation = ++state_->generation;
        next->width = frame.width;
        next->height = frame.height;
        next->stride = frame.planes.front().stride;
        next->format = *format;
        next->fourcc = frame.fourcc;
        next->modifier = frame.modifier;
        next->planes = std::move(frame.planes);
        next->release = std::move(frame.release);
        state_->frame = std::move(next);
    }

    /** Clears the current frame. Existing canvas recordings can still draw it. */
    void clear() const { state_->frame.reset(); }

    /** Returns true when there is no current frame. */
    bool empty() const { return !state_->frame; }
    /** Returns the frame width in pixels, or zero without a frame. */
    int width() const { return state_->frame ? state_->frame->width : 0; }
    /** Returns the frame height in pixels, or zero without a frame. */
    int height() const { return state_->frame ? state_->frame->height : 0; }

    /** Compares whether the handles share the same image state. */
    bool operator==(const external_image& other) const { return state_ == other.state_; }

private:
    friend std::shared_ptr<const detail::external_frame> detail::current_frame(const external_image& source);

    struct state {
        std::shared_ptr<const detail::external_identity> identity = std::make_shared<detail::external_identity>();
        std::uint64_t generation = 0;
        std::shared_ptr<const detail::external_frame> frame;
    };

    std::shared_ptr<state> state_;
};

namespace detail {

std::shared_ptr<const external_frame> current_frame(const external_image& source) {
    return source.state_->frame;
}
}

}
