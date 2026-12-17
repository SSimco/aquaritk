#include <catch2/catch_test_macros.hpp>

import aqr.gfx;
import std;
import aqr.platform;

#include "display_fixture.hpp"

namespace {

bool software_dispatch_until(const aqr::native_display& display, const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        display.flush();
        display.wait(deadline);
        if (!display.dispatch()) {
            return false;
        }
    }
    return done();
}

aqr::graphics_device software_device(unsigned threads = 1) {
    auto device = aqr::graphics_device::create({.backend = aqr::graphics_backend::software, .software_threads = threads});
    REQUIRE(device.has_value());
    return std::move(*device);
}

class pixel_surface : public aqr::detail::software_surface_backend {
public:
    std::vector<std::uint8_t> pixels;
    std::function<void()> ready;
    bool busy = false;
    int submitted = 0;
    void on_ready(std::function<void()> handler) override { ready = std::move(handler); }
    std::expected<std::optional<aqr::detail::software_buffer>, std::string> acquire(int width, int height) override {
        if (busy) {
            return std::optional<aqr::detail::software_buffer>{};
        }

        pixels.resize(static_cast<std::size_t>(width) * height * 4);
        return aqr::detail::software_buffer{width, height, static_cast<std::size_t>(width) * 4, pixels, true};
    }
    std::expected<void, std::string> submit() override {
        ++submitted;
        return {};
    }
};

class pixel_surface_backend : public aqr::detail::surface_backend {
public:
    pixel_surface* pixels = nullptr;
    aqr::size extent{32, 16};
    float density = 1.25f;
    bool configured() const override { return true; }
    aqr::size size() const override { return extent; }
    float scale() const override { return density; }
    void set_buffer_scale(float) override {}
    void request_frame() override {}
    void set_cursor(aqr::cursor_shape) override {}
    aqr::native_handles handles() const override { return aqr::win32_handles{}; }
    std::expected<std::unique_ptr<aqr::detail::software_surface_backend>, std::string> create_software_surface(bool) override {
        auto made = std::make_unique<pixel_surface>();
        pixels = made.get();
        return made;
    }
    std::expected<std::unique_ptr<aqr::detail::popup_backend>, std::string> create_popup(aqr::native_popup_options) override { return std::unexpected("No popup."); }
    std::expected<std::unique_ptr<aqr::detail::child_surface_backend>, std::string> create_child() override { return std::unexpected("No child."); }
};
class test_pixel_surface : public aqr::native_surface {
public:
    test_pixel_surface() : native_surface(std::make_unique<pixel_surface_backend>()) {}
    pixel_surface_backend& backend() { return static_cast<pixel_surface_backend&>(*backend_); }
};

}

TEST_CASE("software.backend_selection") {
    const auto device = software_device();
    CHECK(device.backend() == aqr::graphics_backend::software);
    CHECK_FALSE(aqr::graphics_device::create({.backend = aqr::graphics_backend::software, .software_threads = 257}));
    aqr::canvas frame(device.atlas(), 1);
    CHECK_FALSE(device.render_to_image(frame, 0, 10));
    CHECK_FALSE(device.render_to_image(frame, std::numeric_limits<int>::max(), 1));
    CHECK_FALSE(device.render_to_image(frame, 10, -1));
    CHECK_FALSE(device.render_to_image(frame, std::numeric_limits<int>::max(), std::numeric_limits<int>::max()));
}

TEST_CASE("software.native_buffers") {
    const auto device = software_device();
    test_pixel_surface native;
    auto surface = aqr::window_surface::create(device, native, aqr::surface_alpha::transparent);
    REQUIRE(surface);
    auto& pixels = *native.backend().pixels;
    bool ready = false;
    surface->on_ready([&] { ready = true; });
    aqr::canvas frame(device.atlas(), native.scale());
    frame.clear({1, 0, 0, 0.5f});
    REQUIRE(surface->present(native, frame) == aqr::presentation_result::presented);
    CHECK(pixels.pixels.size() == 40 * 20 * 4);
    CHECK(pixels.pixels[0] == 0);
    CHECK(pixels.pixels[2] == 128);
    CHECK(pixels.pixels[3] == 128);
    pixels.busy = true;
    CHECK(surface->present(native, frame) == aqr::presentation_result::deferred);
    CHECK(pixels.submitted == 1);
    pixels.busy = false;
    pixels.ready();
    CHECK(ready);
    native.backend().extent = {0, 0};
    CHECK(surface->present(native, frame) == aqr::presentation_result::deferred);
}

TEST_CASE("software.initial_surface_fallback") {
    auto device = aqr::graphics_device::create();
    REQUIRE(device);
    test_pixel_surface native;
    auto surface = aqr::window_surface::create(*device, native);
    REQUIRE(surface);
    CHECK(device->backend() == aqr::graphics_backend::software);
    aqr::canvas frame(device->atlas(), native.scale());
    CHECK(surface->present(native, frame) == aqr::presentation_result::presented);
}

TEST_CASE("software.thread_equivalence") {
    const auto single = software_device(1);
    const auto multiple = software_device(4);
    aqr::canvas frame(single.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));

    for (int index = 0; index < 60; ++index) {
        const auto layer = frame.push_layer(0.7f, aqr::transform{}.translate(index * 3.25f, index * 2.5f));
        frame.fill_gradient({0, 0, 320, 260}, 12, {1, 0, 0, 0.7f}, {0, 0, 1, 0.3f}, aqr::gradient_direction::horizontal);
        frame.fill_path(aqr::path{}.move_to({20, 20}).line_to({280, 30}).line_to({140, 220}).close(), aqr::rgb(0x00ff00));
        frame.pop_layer();
        frame.set_layer_opacity(layer, 0.6f);
    }

    const auto expected = single.render_to_image(frame, 640, 480);
    REQUIRE(expected);

    for (int repetition = 0; repetition < 5; ++repetition) {
        const auto result = multiple.render_to_image(frame, 640, 480);
        REQUIRE(result);
        CHECK(result->rgba == expected->rgba);
    }
}

TEST_CASE("software.simd_equivalence") {
    std::mt19937 random(413);
    std::vector<float> source(257 * 4);
    std::vector<std::uint8_t> expected(source.size() + 16), result;

    for (auto& value : source) {
        value = static_cast<float>(random() % 256) / 255;
    }

    for (auto& value : expected) {
        value = static_cast<std::uint8_t>(random());
    }

    for (bool bgra : {false, true}) {
        for (std::size_t length : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{17}, std::size_t{257}}) {
            auto scalar = expected;
            result = expected;
            aqr::detail::software_compose(std::span(scalar).subspan(1), std::span(source).first(length * 4), bgra, true);
            aqr::detail::software_compose(std::span(result).subspan(1), std::span(source).first(length * 4), bgra);
            CHECK(result == scalar);
        }
    }
}

TEST_CASE("software.device_fallback") {
    if (!aqr::detail::environment_variable("AQR_TEST_NO_VULKAN")) {
        return;
    }

    const auto automatic = aqr::graphics_device::create();
    REQUIRE(automatic);
    CHECK(automatic->backend() == aqr::graphics_backend::software);
    CHECK_FALSE(aqr::graphics_device::create({.backend = aqr::graphics_backend::vulkan}));
}

TEST_CASE("software.singular_transform") {
    const auto device = software_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.push_transform(aqr::transform{}.scale(0));
    frame.fill_rounded_rect({0, 0, 20, 20}, 0, aqr::rgb(0xff0000));
    frame.pop_transform();
    const auto image = device.render_to_image(frame, 32, 32);
    REQUIRE(image);
    CHECK(std::ranges::all_of(image->rgba, [](auto component) { return component == 255; }));
}

TEST_CASE("software.rounded_clip_thread_and_simd_equivalence") {
    aqr::detail::software_force_scalar(true);
    struct restore {
        ~restore() { aqr::detail::software_force_scalar(false); }
    } restore_compositor;
    const auto scalar = software_device(1);
    aqr::detail::software_force_scalar(false);
    const auto single = software_device(1);
    const auto multiple = software_device(4);
    aqr::canvas frame(single.atlas(), 1.25f);
    frame.clear(aqr::rgb(0xffffff));

    for (int index = 0; index < 20; ++index) {
        frame.push_layer(0.7f, aqr::transform{}.translate(index * 6.25f, index * 4.5f).rotate(0.1f));
        frame.push_rounded_clip({8, 8, 180, 160}, 24);
        frame.push_rounded_clip({12, 10, 160, 150}, 12);
        frame.fill_gradient({0, 0, 220, 200}, 0, aqr::rgb(0xff0000), aqr::rgb(0x0000ff), aqr::gradient_direction::horizontal);
        frame.stroke_rounded_rect({20, 20, 100, 100}, 12, aqr::border_width::hairline(), aqr::rgb(0xffffff));
        frame.pop_clip();
        frame.pop_clip();
        frame.pop_layer();
    }

    const auto expected = scalar.render_to_image(frame, 640, 480);
    REQUIRE(expected);
    const auto simd = single.render_to_image(frame, 640, 480);
    const auto threaded = multiple.render_to_image(frame, 640, 480);
    REQUIRE(simd);
    REQUIRE(threaded);
    CHECK(simd->rgba == expected->rgba);
    CHECK(threaded->rgba == expected->rgba);
}

TEST_CASE("software.wayland_buffer_release", "[display]") {
    const auto device = software_device();
    const auto display = test_display();
    auto window = aqr::native_window::create(display, {.title = "Software buffers", .size = {64, 64}});
    REQUIRE(window);

    if (!std::holds_alternative<aqr::wayland_handles>(window->handles())) {
        SKIP("This test requires Wayland.");
    }

    REQUIRE(software_dispatch_until(display, [&] { return window->configured(); }));
    auto surface = aqr::window_surface::create(device, *window);
    REQUIRE(surface);
    bool ready = false;
    surface->on_ready([&] { ready = true; });
    aqr::canvas frame(device.atlas(), window->scale());
    frame.clear(aqr::rgb(0x336699));

    for (int index = 0; index < 3; ++index) {
        REQUIRE(surface->present(*window, frame) == aqr::presentation_result::presented);
    }

    CHECK(surface->present(*window, frame) == aqr::presentation_result::deferred);
    display.flush();
    REQUIRE(software_dispatch_until(display, [&] { return ready; }));
    CHECK(surface->present(*window, frame) == aqr::presentation_result::presented);
}
