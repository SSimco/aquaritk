module aqr.platform;

import std;

namespace aqr::detail {

std::expected<std::shared_ptr<display_backend>, std::string> connect_win32(const std::string& name);

}

namespace aqr {

std::expected<native_display, std::string> native_display::connect(const std::string& name, display_backend_kind selected) {
    const auto resolved = detail::configured_display_backend(selected);

    if (!resolved) {
        return std::unexpected(resolved.error());
    }

    if (*resolved != display_backend_kind::automatic && *resolved != display_backend_kind::win32) {
        return std::unexpected("The requested display backend is not available in this build");
    }

    auto backend = detail::connect_win32(name);

    if (!backend) {
        return std::unexpected(std::move(backend).error());
    }

    return native_display{*std::move(backend), display_backend_kind::win32};
}

}
