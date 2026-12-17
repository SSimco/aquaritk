#include <catch2/catch_test_macros.hpp>

#include <stdlib.h>

import std;
import aqr.platform;
#include "display_fixture.hpp"

TEST_CASE("platform_wayland.wayland_window", "[display][backend]") {
    const auto display = test_display(aqr::display_backend_kind::wayland);
    int resizes = 0;
    auto created = aqr::native_window::create(display, {
                                                           .title = "Wayland surface test",
                                                           .app_id = "aqr.test",
                                                           .size = {320, 240},
                                                           .on_resize = [&](aqr::size) { ++resizes; },
                                                       });
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    aqr::native_window window = std::move(*created);
    const auto handles = std::get<aqr::wayland_handles>(window.handles());
    CHECK(handles.display != nullptr);
    CHECK(handles.surface != nullptr);
    CHECK(!window.configured());

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!window.configured() && std::chrono::steady_clock::now() < deadline) {
        display.wait(deadline);
        CHECK(display.dispatch().has_value());
    }

    CHECK(window.configured());
    CHECK(resizes == 1);

    {
        auto child = aqr::native_child_surface::create(window);
        CHECK(child.has_value());

        if (!child) {
            return;
        }

        const auto child_handles = std::get<aqr::wayland_handles>(child->handles());
        CHECK(child_handles.display == handles.display);
        CHECK(child_handles.surface != nullptr);
        CHECK(child_handles.surface != handles.surface);
        CHECK(child->scale() >= 1);
        child->place({10.4f, 20, 100, 50.6f});
        child->parent_presented();
        child->place({12, 20, 0, 50});
        child->place({12, 20, 80, 40});
        child->place({14, 20, 90, 40});
        child->parent_presented();
        child->parent_presented();
        child->hide();
        child->place({0, 0, 30, 30});
        child->parent_presented();
        CHECK(display.dispatch().has_value());
    }

    display.wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(100));
    CHECK(display.dispatch().has_value());
}

bool wait_until(const aqr::native_display& display, const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);

    while (!done() && std::chrono::steady_clock::now() < deadline) {
        display.wait(deadline);
        CHECK(display.dispatch().has_value());
    }

    return done();
}

std::optional<aqr::native_window> open_session_window(const aqr::native_display& display, std::string name) {
    auto created = aqr::native_window::create(display, {
                                                           .title = "Wayland session test",
                                                           .app_id = "aqr.test.session",
                                                           .session_name = std::move(name),
                                                           .tag = "session test",
                                                           .size = {200, 150},
                                                       });
    CHECK(created.has_value());

    if (!created) {
        return std::nullopt;
    }

    CHECK(wait_until(display, [&] { return created->configured(); }));
    return std::move(*created);
}

TEST_CASE("platform_wayland.monitors", "[display][backend]") {
    const auto display = test_display(aqr::display_backend_kind::wayland);
    const auto listed = display.monitors();
    std::println("Monitors: {}", listed.size());

    for (const auto& monitor : listed) {
        CHECK(!monitor.name.empty());
        CHECK(monitor.pixel_width > 0);
        CHECK(monitor.pixel_height > 0);
        CHECK(monitor.size.width > 0);
        CHECK(monitor.size.height > 0);
        CHECK(monitor.scale > 0);
        CHECK(std::ranges::count(listed, monitor.name, &aqr::monitor::name) == 1);
    }

    int changes = 0;
    display.on_monitors_changed([&changes] { ++changes; });
    CHECK(display.dispatch().has_value());
    display.on_monitors_changed({});
    CHECK(display.monitors() == listed);
}

// Only compositors with placement restoration support create the session ID file.
void check_session(const std::filesystem::path& state) {
    const auto file = state / "aqr.test.session" / "wayland-session-test";
    std::optional<std::string> first_id;

    {
        const auto display = aqr::native_display::connect({}, aqr::display_backend_kind::wayland);
        CHECK(display.has_value());

        if (!display) {
            return;
        }

        auto main = open_session_window(*display, "main");
        auto duplicate = open_session_window(*display, "main");
        auto tool = open_session_window(*display, "tool");

        if (wait_until(*display, [&] { return std::filesystem::exists(file); })) {
            std::ifstream input(file);
            first_id.emplace(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            CHECK(!first_id->empty());
        } else {
            std::println("The compositor doesn't restore window placement");
        }

        tool.reset();
        tool = open_session_window(*display, "tool");
        CHECK(display->dispatch().has_value());
    }

    const auto display = aqr::native_display::connect({}, aqr::display_backend_kind::wayland);
    CHECK(display.has_value());

    if (display) {
        auto main = open_session_window(*display, "main");
        display->wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(200));
        CHECK(display->dispatch().has_value());

        if (first_id) {
            std::ifstream input(file);
            CHECK(std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()) == *first_id);
        }
    }
}

TEST_CASE("platform_wayland.session", "[display][backend]") {
    std::ignore = test_display(aqr::display_backend_kind::wayland);
    const auto state = std::filesystem::temp_directory_path() / "aqr-session-test";
    std::filesystem::remove_all(state);
    setenv("XDG_STATE_HOME", state.c_str(), 1);
    setenv("XDG_CURRENT_DESKTOP", "test", 1);
    check_session(state);
    std::filesystem::remove_all(state);
}

void present_solid(aqr::native_surface& surface) {
    auto software = surface.create_software_surface(true);
    REQUIRE(software.has_value());
    const aqr::size size = surface.size();
    const auto buffer = (*software)->acquire(static_cast<int>(size.width), static_cast<int>(size.height));
    REQUIRE(buffer.has_value());
    REQUIRE(buffer->has_value());
    std::ranges::fill((*buffer)->pixels, std::uint8_t{0x80});
    REQUIRE((*software)->submit().has_value());
}

TEST_CASE("platform_wayland.layer_surface", "[display][backend]") {
    const auto display = test_display(aqr::display_backend_kind::wayland);
    std::vector<aqr::size> resizes;
    auto created = aqr::native_layer_surface::create(
        display,
        {
            .layer_namespace = "aqr-test",
            .settings = {.anchors = {.top = true, .left = true, .right = true}, .auto_exclusive_zone = true},
            .size = {0, 24},
            .on_resize = [&](aqr::size size) { resizes.push_back(size); },
        }
    );

    if (!created) {
        SKIP("No layer shell: " << created.error());
    }

    auto& surface = *created;
    CHECK(std::get<aqr::wayland_handles>(surface.handles()).surface != nullptr);
    REQUIRE(wait_until(display, [&] { return surface.configured(); }));
    REQUIRE(resizes.size() == 1);
    CHECK(surface.size().width > 0);
    CHECK(surface.size().height == 24);
    present_solid(surface);

    surface.request_size({0, 40});
    CHECK(wait_until(display, [&] { return surface.size().height == 40; }));

    {
        bool popup_closed = false;
        auto popup = aqr::native_popup::create(surface, {.anchor = {4, 4, 20, 20}, .size = {60, 30}, .on_close = [&] { popup_closed = true; }});
        REQUIRE(popup.has_value());
        CHECK(wait_until(display, [&] { return popup->configured() || popup_closed; }));
        CHECK(popup->configured());
    }

    surface.set_settings({
        .layer = aqr::shell_layer::overlay,
        .anchors = {.bottom = true, .right = true},
        .margins = {.bottom = 8, .right = 8},
        .exclusive_zone = -1,
        .keyboard = aqr::layer_keyboard::on_demand,
        .click_through = true,
    });
    surface.request_size({120, 50});
    CHECK(wait_until(display, [&] { return surface.size().width == 120 && surface.size().height == 50; }));
    display.wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(50));
    CHECK(display.dispatch().has_value());
}
