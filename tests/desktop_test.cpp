#include <catch2/catch_test_macros.hpp>

#include <stdlib.h>

import std;
import aqr.platform;

namespace {

void set_desktop_test_environment(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

bool same_rect(aqr::rect left, aqr::rect right) {
    return left.x == right.x && left.y == right.y && left.width == right.width && left.height == right.height;
}

class xsettings_writer {
public:
    explicit xsettings_writer(bool big_endian) : big_endian_(big_endian) {
        bytes_.push_back(std::byte{big_endian ? std::uint8_t{1} : std::uint8_t{0}});
        pad(3);
        number(7, 4);
        number(0, 4);
    }

    void integer(std::string_view name, std::int32_t value) {
        header(0, name);
        number(static_cast<std::uint32_t>(value), 4);
    }

    void string(std::string_view name, std::string_view value) {
        header(1, name);
        number(static_cast<std::uint32_t>(value.size()), 4);
        text(value);
    }

    void color(std::string_view name) {
        header(2, name);
        pad(8);
    }

    std::vector<std::byte> finish() {
        auto result = bytes_;
        const std::uint32_t count = count_;

        for (std::size_t index = 0; index < 4; ++index) {
            const std::size_t shift = big_endian_ ? 8 * (3 - index) : 8 * index;
            result[8 + index] = static_cast<std::byte>((count >> shift) & 0xff);
        }

        return result;
    }

private:
    void header(std::uint8_t type, std::string_view name) {
        ++count_;
        bytes_.push_back(static_cast<std::byte>(type));
        pad(1);
        number(static_cast<std::uint32_t>(name.size()), 2);
        text(name);
        number(0, 4);
    }

    void number(std::uint32_t value, std::size_t width) {
        for (std::size_t index = 0; index < width; ++index) {
            const std::size_t shift = big_endian_ ? 8 * (width - 1 - index) : 8 * index;
            bytes_.push_back(static_cast<std::byte>((value >> shift) & 0xff));
        }
    }

    void text(std::string_view value) {
        for (const char character : value) {
            bytes_.push_back(static_cast<std::byte>(character));
        }

        pad((4 - value.size() % 4) % 4);
    }

    void pad(std::size_t count) { bytes_.insert(bytes_.end(), count, std::byte{0}); }

    std::vector<std::byte> bytes_;
    std::uint32_t count_ = 0;
    bool big_endian_;
};

}

TEST_CASE("desktop.scale_overrides") {
    std::vector<std::string> diagnostics;
    const auto scales = aqr::detail::parse_monitor_scales(" DP-1=1.5; HDMI-1 = 2 ;;bad;=3;eDP-1=0;VGA-1=x", diagnostics);
    CHECK(scales.size() == 2);
    CHECK(scales.at("DP-1") == 1.5f);
    CHECK(scales.at("HDMI-1") == 2.0f);
    CHECK(diagnostics == std::vector<std::string>{"bad", "=3", "eDP-1=0", "VGA-1=x"});
    CHECK(aqr::detail::parse_scale(" 1.25 ") == 1.25f);
    CHECK_FALSE(aqr::detail::parse_scale("0"));
    CHECK_FALSE(aqr::detail::parse_scale("-1"));
    CHECK_FALSE(aqr::detail::parse_scale("17"));
    CHECK_FALSE(aqr::detail::parse_scale("inf"));
    CHECK_FALSE(aqr::detail::parse_scale("1.5x"));
}

TEST_CASE("desktop.scale_inference") {
    using aqr::detail::scale_for_physical_size;
    CHECK(scale_for_physical_size(3840, 2160, 597, 336) == 1.75f);
    CHECK(scale_for_physical_size(1920, 1080, 531, 299) == 1.0f);
    CHECK_FALSE(scale_for_physical_size(1920, 1080, 16, 9));
    CHECK_FALSE(scale_for_physical_size(1920, 1080, 0, 0));
    CHECK_FALSE(scale_for_physical_size(1920, 1080, 531, 150));
    CHECK(aqr::detail::scale_for_dpi(96) == 1.0f);
    CHECK(aqr::detail::scale_for_dpi(144) == 1.5f);
    CHECK(aqr::detail::scale_for_dpi(80) == 1.0f);
    CHECK(aqr::detail::scale_for_dpi(110) == 1.25f);

    aqr::detail::scale_settings settings;
    const aqr::size physical{597, 336};
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 3840, 2160, physical) == 1.75f);
    settings.desktop_dpi = 192;
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 3840, 2160, physical) == 1.75f);
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 3840, 2160, {}) == 2.0f);
    settings.all = 1.5f;
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 3840, 2160, physical) == 1.5f);
    settings.monitors["DP-1"] = 3;
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 3840, 2160, physical) == 3.0f);
    CHECK(aqr::detail::monitor_scale(settings, "HDMI-1", 3840, 2160, physical) == 1.5f);
    settings = {};
    CHECK(aqr::detail::monitor_scale(settings, "DP-1", 1920, 1080, {}) == 1.0f);
}

TEST_CASE("desktop.monitor_overlap") {
    const std::array<aqr::rect, 2> monitors = {aqr::rect{0, 0, 100, 100}, aqr::rect{100, 0, 100, 100}};
    CHECK(aqr::detail::overlapping_monitor(monitors, {10, 10, 50, 50}, std::nullopt) == 0uz);
    CHECK(aqr::detail::overlapping_monitor(monitors, {80, 10, 50, 50}, std::nullopt) == 1uz);
    CHECK(aqr::detail::overlapping_monitor(monitors, {75, 10, 50, 50}, 1uz) == 1uz);
    CHECK(aqr::detail::overlapping_monitor(monitors, {75, 10, 50, 50}, 0uz) == 0uz);
    CHECK(aqr::detail::overlapping_monitor(monitors, {75, 10, 50, 50}, std::nullopt) == 0uz);
    CHECK_FALSE(aqr::detail::overlapping_monitor(monitors, {300, 300, 10, 10}, 0uz));
}

TEST_CASE("desktop.popup_placement") {
    using aqr::detail::place_popup;
    using enum aqr::popup_side;
    const aqr::rect bounds{0, 0, 1000, 800};
    const aqr::rect anchor{100, 100, 80, 20};
    const auto at = [](aqr::detail::placed_popup place) { return std::pair{place.x, place.y}; };
    const auto ltr = aqr::layout_direction::left_to_right;
    const auto rtl = aqr::layout_direction::right_to_left;

    CHECK(at(place_popup(anchor, {200, 100}, {}, below, ltr, bounds)) == std::pair{100, 120});
    CHECK(at(place_popup(anchor, {200, 100}, {}, below, rtl, bounds)) == std::pair{0, 120});
    CHECK(at(place_popup(anchor, {200, 50}, {}, above, ltr, bounds)) == std::pair{100, 50});
    CHECK(at(place_popup(anchor, {200, 100}, {}, end, ltr, bounds)) == std::pair{180, 100});
    CHECK(at(place_popup(anchor, {50, 100}, {}, start, ltr, bounds)) == std::pair{50, 100});
    CHECK(at(place_popup(anchor, {200, 100}, {}, end, rtl, bounds)) == std::pair{180, 100});
    CHECK(at(place_popup(anchor, {200, 100}, {5, 7}, below, ltr, bounds)) == std::pair{105, 127});

    const aqr::rect low{100, 750, 80, 20};
    CHECK(at(place_popup(low, {200, 100}, {0, 4}, below, ltr, bounds)) == std::pair{100, 654});
    CHECK(at(place_popup(low, {200, 790}, {}, below, ltr, bounds)) == std::pair{100, 0});
    const aqr::rect right{950, 100, 40, 20};
    CHECK(at(place_popup(right, {200, 100}, {}, below, ltr, bounds)) == std::pair{800, 120});
    CHECK(at(place_popup(right, {200, 100}, {}, end, ltr, bounds)) == std::pair{750, 100});
    CHECK(at(place_popup(anchor, {1200, 100}, {}, below, ltr, bounds)) == std::pair{0, 120});
}

TEST_CASE("desktop.input_method_ranges") {
    using aqr::detail::character_range_to_bytes;
    using range = std::pair<std::size_t, std::size_t>;
    CHECK(character_range_to_bytes("hello", 0, 5, -2, 2) == range{3, 5});
    CHECK(character_range_to_bytes("hello", 100, 2, 1, 2) == range{103, 105});
    const std::string_view text = "a\xc3\xb1"
                                  "b\xe2\x82\xac"
                                  "c";
    CHECK(character_range_to_bytes(text, 0, 4, -3, 2) == range{0, 3});
    CHECK(character_range_to_bytes(text, 0, 4, 0, 2) == range{4, 8});
    CHECK(character_range_to_bytes(text, 0, 0, 0, 0) == range{0, 0});
    CHECK_FALSE(character_range_to_bytes(text, 0, 4, -5, 1));
    CHECK_FALSE(character_range_to_bytes(text, 0, 4, 0, 4));
    CHECK_FALSE(character_range_to_bytes(text, 0, 2, 0, 1));
    CHECK_FALSE(character_range_to_bytes(text, 0, 20, 0, 1));
    CHECK_FALSE(character_range_to_bytes("\xff", 0, 0, 0, 1));
}

TEST_CASE("desktop.placements") {
    aqr::detail::window_placements placements;
    placements["main"] = {.monitor = "DP-1", .x = 10, .y = -20, .size = {800.5f, 600}, .maximized = true};
    placements["tab\tname\n%"] = {.monitor = "", .x = 5, .y = 6, .size = {300, 200}, .fullscreen = true, .relative = true};
    const auto text = aqr::detail::format_placements(placements);
    CHECK(aqr::detail::parse_placements(text) == placements);
    CHECK(text.starts_with("aqr-x11-placement 1\n"));

    CHECK(aqr::detail::parse_placements("other 1\nmain\t\t1\t2\t3\t4\t0\t0\t0\n").empty());
    const auto partial = aqr::detail::parse_placements(
        "aqr-x11-placement 1\nmain\t\t1\t2\t3\t4\t0\t0\t0\nshort\t1\nbad\t\tx\t2\t3\t4\t0\t0\t0\nempty\t\t1\t2\t0\t4\t0\t0\t0\nflag\t\t1\t2\t3\t4\t2\t0\t0\n"
    );
    CHECK(partial.size() == 1);
    CHECK(partial.contains("main"));

    const auto previous = aqr::detail::environment_variable("XDG_STATE_HOME");
    set_desktop_test_environment("XDG_STATE_HOME", "/state");
    CHECK(aqr::detail::placement_file("org.example.app") == std::filesystem::path("/state/org.example.app/x11-placement"));
    CHECK_FALSE(aqr::detail::placement_file(""));
    CHECK_FALSE(aqr::detail::placement_file(".."));
    CHECK_FALSE(aqr::detail::placement_file("a/b"));

    set_desktop_test_environment("XDG_STATE_HOME", previous ? previous->c_str() : nullptr);
}

TEST_CASE("desktop.clamp_to_areas") {
    const std::array<aqr::rect, 2> areas = {aqr::rect{0, 0, 1000, 800}, aqr::rect{1000, 0, 500, 400}};
    CHECK(same_rect(aqr::detail::clamp_to_areas({100, 100, 200, 100}, areas), {100, 100, 200, 100}));
    CHECK(same_rect(aqr::detail::clamp_to_areas({900, 700, 200, 200}, areas), {800, 600, 200, 200}));
    CHECK(same_rect(aqr::detail::clamp_to_areas({1200, 300, 400, 300}, areas), {1100, 100, 400, 300}));
    CHECK(same_rect(aqr::detail::clamp_to_areas({3000, 3000, 100, 100}, areas), {1400, 300, 100, 100}));
    CHECK(same_rect(aqr::detail::clamp_to_areas({0, 0, 2000, 2000}, areas), {0, 0, 1000, 800}));
    CHECK(same_rect(aqr::detail::clamp_to_areas({5, 5, 10, 10}, {}), {5, 5, 10, 10}));
}

TEST_CASE("desktop.latin1") {
    CHECK(aqr::detail::utf8_to_latin1("caf\xc3\xa9 \xe2\x82\xac") == "caf\xe9 ?");
    CHECK(aqr::detail::latin1_to_utf8("caf\xe9") == "caf\xc3\xa9");
    CHECK(aqr::detail::latin1_to_utf8(aqr::detail::utf8_to_latin1("plain")) == "plain");
}

TEST_CASE("desktop.drop_actions") {
    using aqr::detail::chosen_action;
    using enum aqr::drop_action;
    CHECK(chosen_action(copy | move, move, copy) == move);
    CHECK(chosen_action(copy | move, link, move) == move);
    CHECK(chosen_action(copy | move, none, none) == copy);
    CHECK(chosen_action(move | link, copy | move, none) == move);
    CHECK(chosen_action(link, none, copy) == link);
    CHECK(chosen_action(none, copy, copy) == none);
}

TEST_CASE("desktop.xsettings") {
    for (const bool big_endian : {false, true}) {
        xsettings_writer writer(big_endian);
        writer.integer("Net/CursorBlink", 0);
        writer.integer("Net/CursorBlinkTime", 1400);
        writer.string("Gtk/FontName", "Cantarell 11");
        writer.color("Gtk/ColorScheme");
        writer.integer("Net/DoubleClickTime", 250);
        writer.integer("Net/DndDragThreshold", 9);
        writer.integer("Gtk/CursorBlinkTimeout", 7);
        writer.string("Net/ThemeName", "Adwaita");
        const auto preferences = aqr::detail::parse_xsettings(writer.finish());
        CHECK(preferences.cursor_blink == false);
        CHECK(preferences.cursor_blink_time == std::chrono::milliseconds(1400));
        CHECK(preferences.cursor_blink_timeout == std::chrono::seconds(7));
        CHECK(preferences.double_click == std::chrono::milliseconds(250));
        CHECK(preferences.drag_threshold == 9.0f);
        REQUIRE(preferences.font);
        CHECK(preferences.font->family == "Cantarell");
    }

    xsettings_writer writer(false);
    writer.integer("Net/DoubleClickTime", 300);
    writer.string("Gtk/FontName", "Sans 10");
    auto bytes = writer.finish();
    bytes.resize(bytes.size() - 6);
    const auto truncated = aqr::detail::parse_xsettings(bytes);
    CHECK(truncated.double_click == std::chrono::milliseconds(300));
    CHECK_FALSE(truncated.font);
    CHECK(aqr::detail::parse_xsettings({}) == aqr::detail::desktop_preferences{});
}
