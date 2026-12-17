export module aqr.gfx:device;

import std;
import aqr.core;
import aqr.platform;
import :canvas;

namespace aqr {

namespace detail {
struct device_state;
struct surface_state;
}

export class graphics_device;

namespace detail {
struct render_timings {
    double preparation_ms = 0;
    double raster_ms = 0;
};

export render_timings software_timings(const graphics_device& device);

export void software_force_scalar(bool enabled);
export void software_compose(std::span<std::uint8_t> destination, std::span<const float> source, bool bgra, bool scalar = false);
export std::size_t texture_count(const graphics_device& device);
export std::size_t staging_size(const graphics_device& device);

}

/** A rendered image with four RGBA bytes per pixel, packed row by row. */
export struct pixel_image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

/** Chooses Vulkan, software rendering, or automatic selection. */
export enum class graphics_backend {
    automatic,
    vulkan,
    software,
};

/** Options for creating a graphics device. */
export struct graphics_options {
    graphics_backend backend = graphics_backend::automatic;
    /** The count includes the UI thread. Zero selects up to four threads. */
    unsigned software_threads = 0;
};

/** The device files of a GPU, such as /dev/dri/card0 and /dev/dri/renderD128. */
export struct drm_nodes {
    std::filesystem::path primary;
    std::filesystem::path render;

    bool operator==(const drm_nodes&) const = default;
};

export class window_surface;

/** An initialized rendering backend and its resources. Use the device only on the UI thread. */
export class graphics_device {
public:
    /** Creates a device for the requested backend, or returns an initialization error. */
    static std::expected<graphics_device, std::string> create(graphics_options options = {});

    /** Returns the backend that the device uses. */
    graphics_backend backend() const;

    /** Returns the device's glyph atlas for recording text on a canvas. */
    glyph_atlas& atlas() const;

    /** Renders a canvas to RGBA pixels at the given size without opening a window. */
    std::expected<pixel_image, std::string> render_to_image(const canvas& frame, int width, int height) const;

    /**
        The DMA-BUF layouts that external_image frames can use with this device. Empty where the
        device can't draw DMA-BUFs, so that producers send shm_frame pixels instead.
    */
    std::vector<dmabuf_format> dmabuf_formats() const;
    /**
        The GPU that draws, so that producers allocate DMA-BUFs on it. Empty for the software
        renderer, and where the driver doesn't report it.
    */
    std::optional<aqr::drm_nodes> drm_nodes() const;

private:
    friend class window_surface;
    friend detail::render_timings detail::software_timings(const graphics_device& device);
    friend std::size_t detail::texture_count(const graphics_device& device);
    friend std::size_t detail::staging_size(const graphics_device& device);

    explicit graphics_device(std::shared_ptr<detail::device_state> state) : state_(std::move(state)) {}

    std::shared_ptr<detail::device_state> state_;
};

/** Controls whether a surface presents with an opaque or transparent background. */
export enum class surface_alpha {
    opaque,
    transparent,
};

/** Reports whether a frame was presented, must wait for readiness, or should be tried again. */
export enum class presentation_result {
    presented,
    deferred,
    retry,
};

namespace detail {

export struct swapchain_extent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    bool operator==(const swapchain_extent&) const = default;
};

export std::optional<swapchain_extent> choose_swapchain_extent(
    swapchain_extent requested, swapchain_extent current, swapchain_extent minimum, swapchain_extent maximum
) {
    if (requested.width == 0 || requested.height == 0 || maximum.width == 0 || maximum.height == 0) {
        return std::nullopt;
    }

    if (current.width != std::numeric_limits<std::uint32_t>::max()) {
        requested = current;
    }

    if (requested.width == 0 || requested.height == 0) {
        return std::nullopt;
    }

    return swapchain_extent{
        std::clamp(requested.width, minimum.width, maximum.width),
        std::clamp(requested.height, minimum.height, maximum.height),
    };
}

}

/** Rendering resources for presenting canvas frames on a native surface. */
export class window_surface {
public:
    /** Creates presentation resources for a device and a compatible native surface. */
    static std::expected<window_surface, std::string> create(
        const graphics_device& device,
        const native_surface& window,
        surface_alpha alpha = surface_alpha::opaque
    );

    /** Registers a callback for when a deferred surface is ready for another presentation attempt. */
    void on_ready(std::function<void()> handler);

    /** Transfers ownership of the presentation resources. */
    window_surface(window_surface&&) noexcept;
    window_surface& operator=(window_surface&&) noexcept;
    ~window_surface();

    /** Draws a canvas and attempts to present it. Use the result to determine whether another attempt is needed. */
    std::expected<presentation_result, std::string> present(native_surface& window, const canvas& frame);

private:
    explicit window_surface(std::unique_ptr<detail::surface_state> state);

    std::unique_ptr<detail::surface_state> state_;
};

}
