module aqr.gfx;

import std;
import vulkan;
import :wsi;

namespace aqr::detail {

std::expected<vk::raii::SurfaceKHR, std::string> create_wayland_surface(const vk::raii::Instance& instance, const wayland_handles& handles) {
    if (!instance.getDispatcher()->vkCreateWaylandSurfaceKHR) {
        return std::unexpected("This Vulkan driver cannot present to Wayland");
    }

    if (!handles.display || !handles.surface) {
        return std::unexpected("The Wayland surface handles are invalid");
    }

    auto created = instance.createWaylandSurfaceKHR({.display = handles.display, .surface = handles.surface});

    if (!created) {
        return std::unexpected(std::format("Vulkan failed to create a window surface: {}", vk::to_string(created.error())));
    }

    return *std::move(created);
}

}
