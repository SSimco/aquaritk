module aqr.gfx:wsi;

import std;
import vulkan;
import aqr.platform;

namespace aqr::detail {

std::span<const char* const> presentation_extensions();
std::expected<vk::raii::SurfaceKHR, std::string> create_presentation_surface(
    const vk::raii::Instance& instance,
    const native_handles& handles
);

std::expected<vk::raii::SurfaceKHR, std::string> create_wayland_surface(const vk::raii::Instance& instance, const wayland_handles& handles);
std::expected<vk::raii::SurfaceKHR, std::string> create_xcb_surface(const vk::raii::Instance& instance, const x11_handles& handles);

}
