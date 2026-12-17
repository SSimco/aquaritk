module;

module aqr.gfx;

import std;
import :backend;

namespace aqr::detail {

struct device_state {
    glyph_atlas atlas;
    graphics_options options;
    graphics_backend selected = graphics_backend::software;
    std::unique_ptr<renderer_backend> renderer;
    bool surface_created = false;
};

struct surface_state {
    std::shared_ptr<device_state> owner;
    std::unique_ptr<presentation_backend> backend;
};

std::expected<std::unique_ptr<renderer_backend>, std::string> software_renderer(unsigned threads) {
#if AQR_WITH_SOFTWARE_RENDERER
    return create_software_renderer(threads);
#else
    return std::unexpected("The software renderer is disabled.");
#endif
}

}

namespace aqr {

std::expected<graphics_device, std::string> graphics_device::create(graphics_options options) {
    auto state = std::make_shared<detail::device_state>();
    state->options = options;
    std::string vulkan_error;

    if (options.backend != graphics_backend::software) {
#if AQR_WITH_VULKAN
        auto made = detail::create_vulkan_renderer(state->atlas);

        if (made) {
            state->renderer = *std::move(made);
            state->selected = graphics_backend::vulkan;
            return graphics_device{std::move(state)};
        }

        vulkan_error = made.error();
#else
        vulkan_error = "The Vulkan renderer is disabled.";
#endif

        if (options.backend == graphics_backend::vulkan) {
            return std::unexpected(vulkan_error);
        }
    }

    auto made = detail::software_renderer(options.software_threads);

    if (!made) {
        return std::unexpected(vulkan_error.empty() ? made.error() : vulkan_error + "\n" + made.error());
    }

    state->renderer = *std::move(made);
    return graphics_device{std::move(state)};
}

detail::render_timings detail::software_timings(const graphics_device& device) { return device.state_->renderer->timings(); }

graphics_backend graphics_device::backend() const { return state_->selected; }
glyph_atlas& graphics_device::atlas() const { return state_->atlas; }
std::size_t detail::texture_count(const graphics_device& device) { return device.state_->renderer->texture_count(); }
std::size_t detail::staging_size(const graphics_device& device) { return device.state_->renderer->staging_size(); }
std::vector<dmabuf_format> graphics_device::dmabuf_formats() const { return state_->renderer->dmabuf_formats(); }
std::optional<drm_nodes> graphics_device::drm_nodes() const { return state_->renderer->drm_nodes(); }

std::expected<pixel_image, std::string> graphics_device::render_to_image(const canvas& frame, int width, int height) const {
    if (width <= 0 || height <= 0 || width > std::numeric_limits<int>::max() / 4 || height > std::numeric_limits<int>::max() - 31 || static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() / 4 / static_cast<std::size_t>(height)) {
        return std::unexpected("Image dimensions are invalid.");
    }

    if (static_cast<std::size_t>(width) * height > std::vector<std::uint8_t>{}.max_size() / 4) {
        return std::unexpected("Image dimensions are too large.");
    }

    return state_->renderer->render_to_image(frame, width, height);
}

std::expected<window_surface, std::string> window_surface::create(const graphics_device& device, const native_surface& window, surface_alpha alpha) {
    auto& owner = *device.state_;
    auto made = owner.renderer->create_surface(window, alpha);

    if (!made && owner.options.backend == graphics_backend::automatic && owner.selected == graphics_backend::vulkan && !owner.surface_created) {
        const auto error = made.error();
        auto software = detail::software_renderer(owner.options.software_threads);

        if (!software) {
            return std::unexpected(error + "\n" + software.error());
        }

        auto replacement = (*software)->create_surface(window, alpha);

        if (!replacement) {
            return std::unexpected(error + "\n" + replacement.error());
        }

        owner.renderer = *std::move(software);
        owner.selected = graphics_backend::software;
        made = std::move(replacement);
    }

    if (!made) {
        return std::unexpected(made.error());
    }

    owner.surface_created = true;
    auto state = std::make_unique<detail::surface_state>();
    state->owner = device.state_;
    state->backend = *std::move(made);
    return window_surface{std::move(state)};
}

window_surface::window_surface(std::unique_ptr<detail::surface_state> state) : state_(std::move(state)) {}
window_surface::window_surface(window_surface&&) noexcept = default;
window_surface& window_surface::operator=(window_surface&&) noexcept = default;
window_surface::~window_surface() = default;
void window_surface::on_ready(std::function<void()> handler) { state_->backend->on_ready(std::move(handler)); }
std::expected<presentation_result, std::string> window_surface::present(native_surface& window, const canvas& frame) {
    return state_->backend->present(window, frame);
}

}
