#include <catch2/catch_test_macros.hpp>
#include <cstdlib>

#include "harness/harness.hpp"

import std;
import aqr.platform;
#include "display_fixture.hpp"

static_assert(!std::is_move_constructible_v<aqr::native_surface>);
static_assert(!std::is_move_assignable_v<aqr::native_surface>);
static_assert(std::is_move_constructible_v<aqr::native_window>);
static_assert(std::is_move_assignable_v<aqr::native_window>);
static_assert(std::is_move_constructible_v<aqr::native_popup>);
static_assert(std::is_move_assignable_v<aqr::native_popup>);

TEST_CASE("platform.connect_failure", "[display]") {
    const auto display = aqr::native_display::connect("aqr-no-such-display");
    CHECK(!display.has_value());
}

TEST_CASE("platform.window", "[display]") {
    const auto display = test_display();
    auto created = aqr::native_window::create(display, {
                                                           .title = "AquariTK test",
                                                           .app_id = "aqr.test",
                                                           .size = {320, 240},
                                                       });
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    aqr::native_window window = std::move(*created);
    window.set_title("AquariTK test, renamed");

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!window.configured() && std::chrono::steady_clock::now() < deadline) {
        const auto dispatched = display.dispatch();
        CHECK(dispatched.has_value());

        if (!dispatched) {
            return;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(window.configured());
    CHECK(window.size().width > 0);
    CHECK(window.size().height > 0);
    CHECK(window.scale() > 0);

    window.set_size_limits({100.2f, 80}, {100.5f, 0});
    window.set_title("AquariTK test, limited");
    CHECK(display.dispatch().has_value());
    CHECK_ABORTS(window.set_size_limits({200, 0}, {100, 0}));
    CHECK_ABORTS(window.set_size_limits({-1, 0}, {}));
    CHECK_ABORTS(std::ignore = aqr::native_window::create(display, {.session_name = "\xff"}));
    CHECK_ABORTS(std::ignore = aqr::native_window::create(display, {.session_name = std::string(1025, 'a')}));

    display.wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(100));
    CHECK(display.dispatch().has_value());
}

TEST_CASE("platform.window_tokens", "[display]") {
    const auto display = test_display();
    aqr::native_window_token token;
    CHECK(!token.valid());
    CHECK(!token.handles());

    {
        auto first = aqr::native_window::create(display, {.title = "Token source"});
        auto second = aqr::native_window::create(display, {.title = "Token destination"});
        CHECK(first.has_value());
        CHECK(second.has_value());

        if (!first || !second) {
            return;
        }

        token = first->token();
        const auto replaced = second->token();
        CHECK(token.valid());
        CHECK(token.handles().has_value());
        CHECK(token != replaced);

        aqr::native_window moved = std::move(*first);
        CHECK(moved.token() == token);
        CHECK(token.valid());
        *second = std::move(moved);
        CHECK(second->token() == token);
        CHECK(token.valid());
        CHECK(!replaced.valid());
        CHECK(!replaced.handles());
    }

    CHECK(!token.valid());
    CHECK(!token.handles());
}

TEST_CASE("platform.file_uris", "[display]") {
    using aqr::detail::path_from_file_uri;
    CHECK(path_from_file_uri("file:///home/user/notes.txt") == std::filesystem::path("/home/user/notes.txt"));
    CHECK(path_from_file_uri("file://localhost/tmp/a") == std::filesystem::path("/tmp/a"));
    CHECK(path_from_file_uri("file:///tmp/My%20File%2fx%C3%A9") == std::filesystem::path("/tmp/My File/x\xC3\xA9"));
    CHECK(!path_from_file_uri("file://elsewhere/tmp/a"));
    CHECK(!path_from_file_uri("https://example.com/a"));
    CHECK(!path_from_file_uri("file:///tmp/%4"));
    CHECK(!path_from_file_uri("file:///tmp/%zz"));
    CHECK(!path_from_file_uri("file://"));
}

TEST_CASE("platform.uri_lists", "[display]") {
    using aqr::detail::paths_from_uri_list;
    const auto paths = paths_from_uri_list("# Dropped\r\nfile:///games/Zelda%20U.wua\r\nhttps://example.com/a\r\n\r\nfile:///amiibo/link.bin");
    CHECK(paths == std::vector<std::filesystem::path>{"/games/Zelda U.wua", "/amiibo/link.bin"});
    CHECK(paths_from_uri_list("").empty());
    CHECK(paths_from_uri_list("file:///a\n").size() == 1);
}

TEST_CASE("platform.find_filter", "[display]") {
    using aqr::detail::find_filter;
    const std::vector<aqr::file_filter> filters = {
        {.name = "Text", .patterns = {"*.txt"}, .mime_types = {}},
        {.name = "Markdown", .patterns = {"*.md"}, .mime_types = {"text/markdown"}},
        {.name = "Markdown", .patterns = {"*.markdown"}, .mime_types = {}},
    };
    CHECK(find_filter(filters, filters[1]) == 1);
    CHECK(find_filter(filters, filters[2]) == 2);
    CHECK(find_filter(filters, {.name = "Markdown", .patterns = {"*.MD"}, .mime_types = {}}) == 1);
    CHECK(!find_filter(filters, {.name = "Images", .patterns = {"*.png"}, .mime_types = {}}));
    CHECK(!find_filter({}, filters[0]));
}

TEST_CASE("platform.wake_event", "[display]") {
    const auto display = test_display();
    const auto wake = aqr::detail::wake_event::create();
    CHECK(wake.has_value());

    if (!wake) {
        return;
    }

    const std::array sources{wake->source()};
    const auto start = std::chrono::steady_clock::now();
    std::jthread notifier([&] { wake->notify(); });
    display.wait(start + std::chrono::seconds(10), sources);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    wake->clear();

    const auto expired = std::chrono::steady_clock::now();
    display.wait(expired, sources);
    CHECK(std::chrono::steady_clock::now() - expired < std::chrono::seconds(2));
}

TEST_CASE("platform.settings_portal", "[display]") {
    auto connected = aqr::detail::connect_settings();

    if (!connected) {
        std::println("Skipping settings test: {}", connected.error());
        return;
    }

    const auto& backend = **connected;
    const auto& read = backend.current();
    CHECK(read.text_scale > 0);
    CHECK(!(*connected)->dispatch().has_value());
}

TEST_CASE("platform.font_description", "[display]") {
    using aqr::detail::parse_font_description;
    const auto plain = parse_font_description("Noto Sans  10");
    CHECK((plain && plain->family == "Noto Sans" && std::abs(plain->size - 40.0f / 3) < 0.001f));
    const auto styled = parse_font_description("Cantarell Bold Italic 12px @wght=300");
    CHECK((styled && styled->family == "Cantarell" && styled->size == 12));
    const auto listed = parse_font_description("Inter, Noto Sans Semi-Bold 9");
    CHECK((listed && listed->family == "Inter" && listed->size == 12));
    const auto unsized = parse_font_description("DejaVu Sans");
    CHECK((unsized && unsized->family == "DejaVu Sans" && unsized->size == 0));
    CHECK(!parse_font_description(""));
    CHECK(!parse_font_description("Bold 10"));
}

TEST_CASE("platform.kde_palette", "[display]") {
    using aqr::rgb;
    aqr::detail::kde_settings values{
        {{"Colors:Window", "BackgroundNormal"}, "32,35,38"},
        {{"Colors:Window", "ForegroundNormal"}, "252,252,252"},
        {{"Colors:Window", "ForegroundInactive"}, "161,169,177"},
        {{"Colors:View", "BackgroundNormal"}, "20,22,24"},
        {{"Colors:View", "ForegroundLink"}, "29,153,243"},
        {{"Colors:View", "ForegroundNegative"}, "218,68,83"},
        {{"Colors:Button", "BackgroundNormal"}, "41,44,48,255"},
        {{"Colors:Selection", "BackgroundNormal"}, "61,174,233"},
        {{"Colors:Selection", "BackgroundAlternate"}, "30,87,116"},
        {{"Colors:Selection", "ForegroundNormal"}, "252,252,252"},
        {{"KDE", "frameContrast"}, "0.5"},
    };
    const auto palette = aqr::detail::kde_palette(values);
    CHECK(palette.has_value());

    if (!palette) {
        return;
    }

    const auto& active = palette->active;
    CHECK(active.window == rgb(0x202326));
    CHECK(active.view == rgb(0x141618));
    CHECK(active.button == rgb(0x292c30));
    CHECK(active.text == rgb(0xfcfcfc));
    CHECK(active.muted_text == rgb(0xa1a9b1));
    CHECK(active.selection == rgb(0x3daee9));
    CHECK(active.selected_text == rgb(0xfcfcfc));
    CHECK(active.link == rgb(0x1d99f3));
    CHECK(active.error == rgb(0xda4453));
    CHECK(active.border == rgb(0x202326).mix(rgb(0xfcfcfc), 0.5f));
    CHECK(palette->inactive.selection == rgb(0x1e5774));
    CHECK(!palette->inactive.window);
    values.insert_or_assign({"ColorEffects:Inactive", "ChangeSelectionColor"}, "false");
    CHECK(aqr::detail::kde_palette(values)->inactive == aqr::palette_colors{});
    values.insert_or_assign({"Colors:View", "BackgroundNormal"}, "20,22");
    values.insert_or_assign({"Colors:Button", "BackgroundNormal"}, "41,44,300");
    const auto partial = aqr::detail::kde_palette(values);
    CHECK((partial && !partial->active.view && !partial->active.button && partial->active.window));
    CHECK(!aqr::detail::kde_palette({}));
    CHECK(!aqr::detail::kde_palette({{{"KDE", "contrast"}, "4"}}));
}

TEST_CASE("platform.physical_keys", "[display]") {
    CHECK(aqr::physical_key_name(aqr::physical_key::key_y) == "Y");
    CHECK(aqr::physical_key_name(aqr::physical_key::digit_7) == "7");
    CHECK(aqr::physical_key_name(aqr::physical_key::numpad_3) == "Numpad 3");
    CHECK(aqr::physical_key_name(aqr::physical_key::f24) == "F24");
    CHECK(aqr::physical_key_name(aqr::physical_key::shift_right) == "Right Shift");
    CHECK(aqr::physical_key_name(aqr::physical_key::unidentified).empty());
    CHECK(aqr::location_of(aqr::physical_key::control_left) == aqr::key_location::left);
    CHECK(aqr::location_of(aqr::physical_key::meta_right) == aqr::key_location::right);
    CHECK(aqr::location_of(aqr::physical_key::numpad_enter) == aqr::key_location::numpad);
    CHECK(aqr::location_of(aqr::physical_key::num_lock) == aqr::key_location::standard);
    CHECK(aqr::location_of(aqr::physical_key::enter) == aqr::key_location::standard);
}

class german_layout final : public aqr::detail::keyboard_layout {
public:
    std::string label(aqr::physical_key value) const override {
        switch (value) {
        case aqr::physical_key::key_y:
            return "Z";
        case aqr::physical_key::key_z:
            return "Y";
        case aqr::physical_key::minus:
            return "\u00df";
        default:
            return {};
        }
    }
};

TEST_CASE("platform.key_labels", "[display]") {
    CHECK(aqr::detail::active_keyboard_layout() == nullptr);
    CHECK(aqr::key_label(aqr::physical_key::key_y) == "Y");

    const german_layout layout;
    aqr::detail::active_keyboard_layout() = &layout;
    CHECK(aqr::key_label(aqr::physical_key::key_y) == "Z");
    CHECK(aqr::key_label(aqr::physical_key::minus) == "\u00df");
    CHECK(aqr::key_label(aqr::physical_key::key_a) == "A");
    CHECK(aqr::key_label(aqr::physical_key::numpad_1) == "Numpad 1");
    CHECK(aqr::key_label(aqr::physical_key::shift_left) == "Left Shift");
    aqr::detail::active_keyboard_layout() = nullptr;
}

TEST_CASE("platform.backend_selection") {
#ifdef _WIN32
    constexpr auto unavailable = aqr::display_backend_kind::wayland;
#else
    constexpr auto unavailable = aqr::display_backend_kind::win32;
#endif
    const auto display = aqr::native_display::connect({}, unavailable);
    REQUIRE_FALSE(display.has_value());
    CHECK(display.error().find("not available") != std::string::npos);
}

TEST_CASE("platform.backend_environment") {
    if (!aqr::detail::environment_variable("AQR_TEST_INVALID_BACKEND")) {
        return;
    }

    const auto automatic = aqr::native_display::connect();
    REQUIRE_FALSE(automatic.has_value());
    CHECK(automatic.error().find("Invalid AQR_BACKEND") != std::string::npos);
#ifdef _WIN32
    constexpr auto unavailable = aqr::display_backend_kind::wayland;
#else
    constexpr auto unavailable = aqr::display_backend_kind::win32;
#endif
    const auto explicit_choice = aqr::native_display::connect({}, unavailable);
    REQUIRE_FALSE(explicit_choice.has_value());
    CHECK(explicit_choice.error().find("not available") != std::string::npos);
}

#if defined(__linux__) || defined(__FreeBSD__)
TEST_CASE("platform.unix_backend_selection") {
    constexpr const char* nowhere = ":9999";
    const char* previous = std::getenv("AQR_BACKEND");
    const std::optional<std::string> restore = previous ? std::optional<std::string>(previous) : std::nullopt;
    unsetenv("AQR_BACKEND");

    const auto x11 = aqr::native_display::connect(nowhere, aqr::display_backend_kind::x11);
    REQUIRE_FALSE(x11.has_value());
    const auto wayland = aqr::native_display::connect(nowhere, aqr::display_backend_kind::wayland);
    REQUIRE_FALSE(wayland.has_value());
    const auto automatic = aqr::native_display::connect(nowhere, aqr::display_backend_kind::automatic);
    REQUIRE_FALSE(automatic.has_value());

#if AQR_WITH_X11
    CHECK(x11.error().contains("X server"));
#else
    CHECK(x11.error().contains("not available"));
#endif
#if AQR_WITH_WAYLAND
    CHECK(wayland.error().contains("Wayland compositor"));
#else
    CHECK(wayland.error().contains("not available"));
#endif
#if AQR_WITH_WAYLAND && AQR_WITH_X11
    CHECK(automatic.error().starts_with("Wayland: "));
    CHECK(automatic.error().contains("; X11: "));
#endif

    setenv("AQR_BACKEND", "x11", 1);
    const auto forced = aqr::native_display::connect(nowhere);
    REQUIRE_FALSE(forced.has_value());
    CHECK_FALSE(forced.error().contains("Wayland"));
    const auto chosen = aqr::native_display::connect(nowhere, aqr::display_backend_kind::wayland);
    REQUIRE_FALSE(chosen.has_value());
    CHECK_FALSE(chosen.error().contains("X server"));

    if (restore) {
        setenv("AQR_BACKEND", restore->c_str(), 1);
    } else {
        unsetenv("AQR_BACKEND");
    }
}
#endif
