module aqr.gfx;

import std;
import vulkan;
import :wsi;

namespace aqr::detail {

std::expected<vk::raii::SurfaceKHR, std::string> create_xcb_surface(const vk::raii::Instance& instance, const x11_handles& handles) {
    if (!instance.getDispatcher()->vkCreateXcbSurfaceKHR) {
        return std::unexpected("This Vulkan driver cannot present to X11");
    }

    if (!handles.connection || handles.window == 0) {
        return std::unexpected("The X11 window handles are invalid");
    }

    auto created = instance.createXcbSurfaceKHR({.connection = handles.connection, .window = handles.window});

    if (!created) {
        return std::unexpected(std::format("Vulkan failed to create a window surface: {}", vk::to_string(created.error())));
    }

    return *std::move(created);
}

}
