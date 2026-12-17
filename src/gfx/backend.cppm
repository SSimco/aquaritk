module aqr.gfx:backend;

import std;
import aqr.core;
import aqr.platform;
import :canvas;
import :device;

namespace aqr::detail {

struct presentation_backend {
    virtual ~presentation_backend() = default;
    virtual std::expected<presentation_result, std::string> present(native_surface&, const canvas&) = 0;
    virtual void on_ready(std::function<void()>) {}
};

struct renderer_backend {
    virtual ~renderer_backend() = default;
    virtual std::expected<pixel_image, std::string> render_to_image(const canvas&, int, int) = 0;
    virtual std::expected<std::unique_ptr<presentation_backend>, std::string> create_surface(const native_surface&, surface_alpha) = 0;
    virtual render_timings timings() const { return {}; }
    virtual std::size_t texture_count() const { return 0; }
    virtual std::size_t staging_size() const { return 0; }
    virtual std::vector<dmabuf_format> dmabuf_formats() const { return {}; }
    virtual std::optional<aqr::drm_nodes> drm_nodes() const { return std::nullopt; }
};

std::expected<std::unique_ptr<renderer_backend>, std::string> create_vulkan_renderer(glyph_atlas& atlas);
std::expected<std::unique_ptr<renderer_backend>, std::string> create_software_renderer(unsigned threads);

}
