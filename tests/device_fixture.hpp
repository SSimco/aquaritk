#pragma once

inline aqr::graphics_device test_device(aqr::graphics_backend requested = aqr::graphics_backend::automatic) {
    if (requested == aqr::graphics_backend::automatic) {
        const auto selected = aqr::detail::environment_variable("AQR_TEST_RENDERER");
        requested = selected == "software" ? aqr::graphics_backend::software : aqr::graphics_backend::vulkan;
    }
    auto device = aqr::graphics_device::create({.backend = requested});
    if (!device) {
        if (requested == aqr::graphics_backend::software) {
            FAIL("Cannot create the software renderer: " << device.error());
        }
        SKIP("No graphics device: " << device.error());
    }
    return std::move(*device);
}
