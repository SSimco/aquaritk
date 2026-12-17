module aqr.platform;

import std;

namespace aqr::detail {

std::expected<std::shared_ptr<display_backend>, std::string> connect_wayland(const std::string& name);
std::expected<std::shared_ptr<display_backend>, std::string> connect_x11(const std::string& name);

constexpr log_category platform_log{"aqr.platform"};

struct unix_backend {
    display_backend_kind kind;
    std::string_view label;
    std::expected<std::shared_ptr<display_backend>, std::string> (*connect)(const std::string& name);
};

constexpr auto unix_backends = std::to_array<unix_backend>({
#if AQR_WITH_WAYLAND
    {display_backend_kind::wayland, "Wayland", connect_wayland},
#endif
#if AQR_WITH_X11
    {display_backend_kind::x11, "X11", connect_x11},
#endif
});
}

namespace aqr {

std::expected<native_display, std::string> native_display::connect(const std::string& name, display_backend_kind selected) {
    const auto resolved = detail::configured_display_backend(selected);

    if (!resolved) {
        return std::unexpected(resolved.error());
    }

    if (*resolved != display_backend_kind::automatic) {
        const auto found = std::ranges::find(detail::unix_backends, *resolved, &detail::unix_backend::kind);

        if (found == detail::unix_backends.end()) {
            return std::unexpected("The requested display backend is not available in this build");
        }

        auto backend = found->connect(name);

        if (!backend) {
            return std::unexpected(std::move(backend).error());
        }

        return native_display{*std::move(backend), found->kind};
    }

    std::string errors;

    for (const auto& candidate : detail::unix_backends) {
        auto backend = candidate.connect(name);

        if (backend) {
            log_info(detail::platform_log, "Using the {} display backend", candidate.label);
            return native_display{*std::move(backend), candidate.kind};
        }

        log_debug(detail::platform_log, "The {} display backend is unavailable: {}", candidate.label, backend.error());

        if (!errors.empty()) {
            errors += "; ";
        }

        errors += std::format("{}: {}", candidate.label, backend.error());
    }

    return std::unexpected(std::move(errors));
}

}
