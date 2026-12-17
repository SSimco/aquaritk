module aqr.gfx;

import std;
import vulkan;
import :wsi;

namespace aqr::detail {

std::span<const char* const> presentation_extensions() {
    static constexpr std::array extensions = {
        vk::KHRSurfaceExtensionName,
#ifdef VK_USE_PLATFORM_WAYLAND_KHR
        vk::KHRWaylandSurfaceExtensionName,
#endif
#ifdef VK_USE_PLATFORM_XCB_KHR
        vk::KHRXcbSurfaceExtensionName,
#endif
    };
    return extensions;
}

std::expected<vk::raii::SurfaceKHR, std::string> create_presentation_surface(const vk::raii::Instance& instance, const native_handles& handles) {
#ifdef VK_USE_PLATFORM_WAYLAND_KHR
    if (const auto* wayland = std::get_if<wayland_handles>(&handles)) {
        return create_wayland_surface(instance, *wayland);
    }
#endif
#ifdef VK_USE_PLATFORM_XCB_KHR
    if (const auto* x11 = std::get_if<x11_handles>(&handles)) {
        return create_xcb_surface(instance, *x11);
    }
#endif
    return std::unexpected("This build cannot present to the window's display backend");
}

}
