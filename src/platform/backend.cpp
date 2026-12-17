module aqr.platform;

import std;

namespace aqr::detail {

std::expected<display_backend_kind, std::string> configured_display_backend(display_backend_kind selected) {
    if (selected != display_backend_kind::automatic) {
        return selected;
    }

    const auto configured = environment_variable("AQR_BACKEND");
    const std::string_view value = configured ? std::string_view(*configured) : "auto";

    if (value == "auto") {
        return display_backend_kind::automatic;
    }

    if (value == "wayland") {
        return display_backend_kind::wayland;
    }

    if (value == "x11") {
        return display_backend_kind::x11;
    }

    if (value == "win32") {
        return display_backend_kind::win32;
    }

    return std::unexpected(std::format("Invalid AQR_BACKEND value: {}", value));
}

}

namespace aqr {

std::expected<native_display, std::string> native_display::connect(const std::string& name) {
    return connect(name, display_backend_kind::automatic);
}

}
