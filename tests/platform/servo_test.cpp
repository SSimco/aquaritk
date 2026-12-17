#include <catch2/catch_test_macros.hpp>
#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void* handle, unsigned long milliseconds);
#else
#include <poll.h>
#endif

import std;
import aqr;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import aqr.web.servo;
import aqr.widgets;

namespace {

bool servo_wait_until(std::predicate auto ready) {
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(15);

    while (std::chrono::steady_clock::now() < limit) {
        aqr::detail::run_posted();

        if (ready()) {
            return true;
        }

        std::vector<aqr::wait_source> sources;
        std::optional<std::chrono::steady_clock::time_point> deadline;
        aqr::detail::prepare_event_sources(sources, deadline);
        REQUIRE(sources.size() == 1);
#ifdef _WIN32
        if (WaitForSingleObject(std::get<aqr::win32_wait_source>(sources.front()).handle, 100) == 0) {
            aqr::detail::dispatch_event_sources();
        }
#else
        pollfd waiting{.fd = std::get<aqr::posix_wait_source>(sources.front()).fd, .events = POLLIN, .revents = 0};

        if (poll(&waiting, 1, 100) > 0) {
            aqr::detail::dispatch_event_sources();
        }
#endif
    }

    return false;
}

bool servo_wait_for_frame(const aqr::window& window, aqr::size size, float scale, std::array<unsigned, 3> rgb) {
    const int width = static_cast<int>(std::lround(size.width * scale));
    const int height = static_cast<int>(std::lround(size.height * scale));
    aqr::glyph_atlas atlas;
    return servo_wait_until([&] {
        aqr::canvas canvas(atlas, scale);
        aqr::paint_window(window, size, canvas);

        if (canvas.externals().empty()) {
            return false;
        }

        const auto& frame = *canvas.externals().front();
        const auto offset = 4 * static_cast<std::size_t>(width / 2) + frame.stride * static_cast<std::size_t>(height / 2);

        if (frame.width != width || frame.height != height || frame.pixels.size() < offset + 4) {
            return false;
        }

        const auto* pixel = frame.pixels.data() + offset;
        return std::array{std::to_integer<unsigned>(pixel[0]), std::to_integer<unsigned>(pixel[1]), std::to_integer<unsigned>(pixel[2])} == rgb;
    });
}

aqr::script_result servo_evaluate(const aqr::web_view_controller& controller, std::string_view script) {
    const auto result = std::make_shared<std::optional<aqr::script_result>>();
    controller.evaluate(script, [result](auto value) { *result = std::move(value); });
    REQUIRE(servo_wait_until([&] { return result->has_value(); }));
    return std::move(**result);
}

}

TEST_CASE("servo.renders_and_resizes", "[servo]") {
    const auto engine = aqr::create_servo_engine();
    REQUIRE(engine.has_value());
    const aqr::web_view_controller controller;
    // Servo's screenshot API waits for the reftest-wait class to be removed.
    const auto view = aqr::web_view(*engine)
                          .source(std::string("data:text/html,<!doctype html><html%20class=reftest-wait><style>html{background:%2300ff00}</style>"))
                          .controller(controller)
                          .on_error([](const std::string& error) { FAIL(error); });
    const auto window = aqr::window(view).padding(aqr::insets{});
    REQUIRE(servo_wait_for_frame(window, {120, 100}, 1.f, {0, 255, 0}));

    controller.load_html(R"HTML(
        <!doctype html>
        <title>Accessible page</title>
        <style>
            html { background: #0000ff; }
            @media (min-width: 160px) { html { background: #ff0000; } }
            body { margin: 0; min-width: 300px; min-height: 300px; }
            button, input { position: absolute; left: 150px; width: 40px; }
            button { top: 10px; }
            input { top: 50px; }
            h1 { margin: 0; font-size: 16px; }
            a { position: absolute; left: 10px; top: 30px; width: 80px; height: 20px; }
        </style>
        <h1>Page heading</h1>
        <a href="#target">Read more</a>
        <div style="display: none"><h2>Hidden heading</h2></div>
        <button>Click</button>
        <input>
        <script>
            const color = value => document.documentElement.style.background = value;
            const input = document.querySelector("input");
            document.querySelector("button").onclick = () => color("#00ff00");
            document.querySelector("a").onclick = event => {
                event.preventDefault();
                color("#00ffff");
            };
            input.onkeyup = event => {
                if (event.key === "A" && event.code === "KeyA" && event.shiftKey && input.value === "A") {
                    color("#ffffff");
                }
            };
            window.onscroll = () => { if (scrollY > 0) color("#ffff00"); };
        </script>
    )HTML");
    REQUIRE(servo_wait_for_frame(window, {120, 100}, 1.f, {0, 0, 255}));
    REQUIRE(servo_wait_for_frame(window, {200, 100}, 1.25f, {255, 0, 0}));

    const auto root = window.root();
    aqr::a11y::tree_update accessibility;
    aqr::detail::accessibility_targets targets;
    const auto read_accessibility = [&] {
        accessibility = {};
        targets.clear();
        aqr::detail::collect_accessibility(root, accessibility, targets);
    };
    const auto find_accessible = [&](aqr::a11y::role role, std::string_view name) {
        return std::ranges::find_if(accessibility.nodes, [&](const auto& item) { return item.second.role == role && item.second.name == name; });
    };
    const auto find_link = [&] { return find_accessible(aqr::a11y::role::link, "Read more"); };
    REQUIRE(servo_wait_until([&] {
        read_accessibility();
        return find_link() != accessibility.nodes.end() &&
               find_accessible(aqr::a11y::role::document, "Accessible page") != accessibility.nodes.end();
    }));
    const auto link_id = find_link()->first;
    const auto link_bounds = find_link()->second.bounds;
    CHECK(link_bounds.x == 10);
    CHECK(link_bounds.y == 30);
    CHECK(link_bounds.width == 80);
    CHECK(link_bounds.height == 20);
    CHECK(find_link()->second.actions == std::vector{aqr::a11y::action::click});
    CHECK(find_accessible(aqr::a11y::role::heading, "Page heading") != accessibility.nodes.end());
    CHECK(find_accessible(aqr::a11y::role::heading, "Hidden heading") == accessibility.nodes.end());
    REQUIRE(aqr::detail::perform_accessibility_action(root, targets, aqr::a11y::action_request{.target = link_id}));
    REQUIRE(servo_wait_for_frame(window, {200, 100}, 1.25f, {0, 255, 255}));

    aqr::detail::set_window_focus(root, true);
    aqr::detail::mouse_dispatcher pointer;
    const auto click = [&](aqr::point at) {
        pointer.dispatch(root, {.type = aqr::mouse_event_type::press, .position = at, .button = aqr::mouse_button::left});
        pointer.dispatch(root, {.type = aqr::mouse_event_type::release, .position = at, .button = aqr::mouse_button::left});
    };
    click({170, 20});
    REQUIRE(servo_wait_for_frame(window, {200, 100}, 1.25f, {0, 255, 0}));

    REQUIRE(servo_evaluate(controller, "document.querySelector('a').focus()").has_value());
    REQUIRE(servo_wait_until([&] {
        read_accessibility();
        return accessibility.focus == link_id;
    }));

    click({170, 60});
    aqr::key_event letter{.key = aqr::key::a, .modifiers = {.shift = true}, .text = "A", .code = aqr::physical_key::key_a};
    REQUIRE(aqr::detail::dispatch_key(root, letter));
    letter.type = aqr::key_event_type::release;
    letter.text.clear();
    REQUIRE(aqr::detail::dispatch_key(root, letter));
    REQUIRE(servo_wait_for_frame(window, {200, 100}, 1.25f, {255, 255, 255}));

    pointer.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {100, 50}, .scroll = {0, 80}});
    CHECK(servo_wait_for_frame(window, {200, 100}, 1.25f, {255, 255, 0}));

    const auto original_scroll_y = servo_evaluate(controller, "scrollY");
    pointer.dispatch(root, {.type = aqr::mouse_event_type::scroll, .position = {100, 50}, .scroll = {0, 80}, .modifiers = {.shift = true}});
    REQUIRE(servo_wait_until([&] { return servo_evaluate(controller, "scrollX > 0") == aqr::script_result("true"); }));
    CHECK(servo_evaluate(controller, "scrollY") == original_scroll_y);

    REQUIRE(servo_evaluate(controller, "document.querySelector('h1').textContent = 'Updated heading'").has_value());
    REQUIRE(servo_wait_until([&] {
        read_accessibility();
        return find_accessible(aqr::a11y::role::heading, "Updated heading") != accessibility.nodes.end();
    }));
    REQUIRE(find_link() != accessibility.nodes.end());
    CHECK(find_link()->first == link_id);

    controller.load_html("<title>Next document</title>");
    CHECK(servo_evaluate(controller, "document.title") == aqr::script_result(R"("Next document")"));
    REQUIRE(servo_wait_until([&] {
        read_accessibility();
        return find_accessible(aqr::a11y::role::document, "Next document") != accessibility.nodes.end() && !targets.contains(link_id);
    }));
    CHECK_FALSE(aqr::detail::perform_accessibility_action(root, targets, aqr::a11y::action_request{.target = link_id}));
    // Outside CHECK: MSVC's traditional preprocessor mishandles raw strings in macro arguments.
    const std::string values_script = R"JS(({values: ["a\"\n\u0000é", false, undefined, NaN, 2.5]}))JS";
    const std::string values_json = R"({"values":["a\"\n\u0000é",false,null,null,2.5]})";
    CHECK(servo_evaluate(controller, values_script) == aqr::script_result(values_json));

    const auto thrown = servo_evaluate(controller, "throw new Error('Servo evaluation test')");
    REQUIRE_FALSE(thrown.has_value());
    CHECK(thrown.error().contains("Servo evaluation test"));
    CHECK_FALSE(servo_evaluate(controller, "(").has_value());
    CHECK_FALSE(servo_evaluate(controller, "document.body").has_value());
    CHECK_FALSE(servo_evaluate(controller, "\xff").has_value());

    const auto cancelled = std::make_shared<std::vector<aqr::script_result>>();
    const auto receive = [cancelled](auto value) { cancelled->push_back(std::move(value)); };
    controller.evaluate("document.title", receive);
    aqr::detail::dispatch_event_sources();
    controller.evaluate("document.title", receive);
    aqr::detail::element_access::unmount(root);
    REQUIRE(servo_wait_until([&] { return cancelled->size() >= 2; }));
    REQUIRE(cancelled->size() == 2);
    CHECK(cancelled->at(0) == aqr::script_result(std::unexpected("The page closed.")));
    CHECK(cancelled->at(1) == aqr::script_result(std::unexpected("The page closed.")));
}
