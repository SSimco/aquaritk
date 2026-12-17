module aqr.gfx;

import std;
import vulkan;
import :wsi;

namespace aqr::detail {

std::span<const char* const> presentation_extensions() {
    static constexpr std::array extensions = {vk::KHRSurfaceExtensionName, vk::KHRWin32SurfaceExtensionName};
    return extensions;
}

std::expected<vk::raii::SurfaceKHR, std::string> create_presentation_surface(
    const vk::raii::Instance& instance, const native_handles& handles
) {
    if (!instance.getDispatcher()->vkCreateWin32SurfaceKHR) {
        return std::unexpected("This Vulkan driver cannot present to Win32 windows");
    }

    const auto* win32 = std::get_if<win32_handles>(&handles);

    if (!win32 || !win32->instance || !win32->window) {
        return std::unexpected("The Win32 window handles are invalid");
    }

    using create_info = vk::Win32SurfaceCreateInfoKHR;
    auto created = instance.createWin32SurfaceKHR({
        .hinstance = static_cast<decltype(create_info::hinstance)>(win32->instance),
        .hwnd = static_cast<decltype(create_info::hwnd)>(win32->window),
    });

    if (!created) {
        return std::unexpected(std::format("Vulkan failed to create a window surface: {}", vk::to_string(created.error())));
    }

    return *std::move(created);
}

}
