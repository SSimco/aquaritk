#pragma once

inline aqr::native_display test_display(aqr::display_backend_kind backend = aqr::display_backend_kind::automatic) {
    auto display = aqr::native_display::connect({}, backend);

    if (!display) {
        SKIP("No display: " << display.error());
    }

    return std::move(*display);
}
