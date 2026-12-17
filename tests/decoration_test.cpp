#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import std;
import aqr;
import aqr.gfx;
import aqr.widgets;
import aqr.controls;

#include "device_fixture.hpp"

namespace {

int red_at(const aqr::pixel_image& image, int x, int y) {
    return image.rgba[(static_cast<std::size_t>(y) * image.width + x) * 4];
}

aqr::draw red_box(aqr::size size = {40, 40}) {
    return aqr::draw(size, [](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) { target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000)); });
}

struct decoration_fixture {
    aqr::glyph_atlas atlas;
    aqr::window window;

    explicit decoration_fixture(aqr::element content) : window(aqr::window(content).padding(aqr::insets{})) {}

    aqr::canvas paint(aqr::size size = {80, 80}) {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(window, size, frame);
        return frame;
    }
};

}

static_assert(std::constructible_from<aqr::decorated, aqr::element>);
static_assert(std::same_as<decltype(std::declval<aqr::decorated>().content(aqr::element{})), aqr::decorated>);
static_assert(std::same_as<decltype(std::declval<const aqr::canvas&>().rounded_clip_table(std::span<const aqr::layer_parameters>{})), std::vector<aqr::rounded_clip_parameters>>);

TEST_CASE("widgets.decoration_layout_and_style") {
    const auto child = red_box();
    const aqr::signal<aqr::decoration_style> style(aqr::decoration_style{.corner_radius = 10, .border_width = 3});
    const auto wrapped = aqr::decorated(child).style(style).padding(aqr::insets::uniform(4));
    decoration_fixture app(aqr::row(wrapped).cross_alignment(aqr::cross_alignment::start));
    app.paint();
    CHECK(wrapped.measure_width(1).preferred == 48);
    CHECK(wrapped.measure_height(48, 1).preferred == 48);
    const auto child_bounds = aqr::detail::element_access::node_of(child)->bounds();
    CHECK(child_bounds.x == 4);
    CHECK(child_bounds.y == 4);
    CHECK(child_bounds.width == 40);

    const auto updates = aqr::detail::element_access::updates(wrapped);
    style.set(aqr::decoration_style{.corner_radius = 16, .border_width = aqr::border_width::hairline(), .background = aqr::rgb(0)});
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK_FALSE(updates->needs_layout);
    CHECK(wrapped.measure_width(1).preferred == 48);
    wrapped.content(red_box({20, 10}));
    CHECK(updates->needs_layout);
    app.paint();
    CHECK(wrapped.measure_width(1).preferred == 28);
    CHECK(wrapped.measure_height(28, 1).preferred == 18);

    for (float invalid : {-1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        CHECK_ABORTS(style.set(aqr::decoration_style{.corner_radius = invalid}); aqr::flush_updates());
        CHECK_ABORTS(style.set(aqr::decoration_style{.border_width = invalid}); aqr::flush_updates());
    }
}

TEST_CASE("widgets.decoration_input_and_focus") {
    std::vector<aqr::mouse_event_type> events;
    const auto child = red_box().on_mouse([&](const aqr::mouse_event& event, aqr::rect) {
        events.push_back(event.type);
        return true;
    });
    const auto wrapped = aqr::decorated(child).size(aqr::size{40, 40}).style(aqr::decoration_style{.corner_radius = 20});
    decoration_fixture app(wrapped);
    app.paint({40, 40});
    CHECK_FALSE(wrapped.hit_test({1, 1}));
    CHECK(wrapped.hit_test({20, 20}) == aqr::detail::element_access::node_of(child));
    aqr::detail::mouse_dispatcher mouse;
    mouse.dispatch(app.window.root(), {.type = aqr::mouse_event_type::press, .position = {20, 20}, .button = aqr::mouse_button::left});
    mouse.dispatch(app.window.root(), {.type = aqr::mouse_event_type::release, .position = {1, 1}, .button = aqr::mouse_button::left});
    CHECK(std::ranges::find(events, aqr::mouse_event_type::release) != events.end());
    wrapped.style(aqr::decoration_style{.corner_radius = 20, .clip = false});
    app.paint({40, 40});
    CHECK(wrapped.hit_test({1, 1}) == aqr::detail::element_access::node_of(child));

    const auto button = aqr::button("Go");
    wrapped.content(button);
    app.paint({40, 40});
    CHECK(aqr::detail::dispatch_key(app.window.root(), {.type = aqr::key_event_type::press, .key = aqr::key::tab}));
    CHECK(aqr::detail::element_access::updates(wrapped)->focused.lock() == aqr::detail::element_access::node_of(button));
}

TEST_CASE("gfx.rounded_clip_stack", "[gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    frame.push_rounded_clip({0, 0, 40, 40}, 100);
    CHECK_FALSE(frame.clip_contains({0, 0, 40, 40}));
    CHECK(frame.clip_contains({10, 10, 20, 20}));
    frame.push_scale(2);
    frame.push_clip({0, 0, 20, 20});
    frame.fill_rounded_rect({0, 0, 20, 20}, 0, aqr::rgb(0xff0000));
    frame.pop_clip();
    frame.pop_scale();
    frame.fill_rounded_rect({0, 0, 40, 40}, 0, aqr::rgb(0xff0000));
    frame.pop_clip();
    frame.fill_rounded_rect({0, 0, 40, 40}, 0, aqr::rgb(0xff0000));
    REQUIRE(frame.instances().size() == 3);
    CHECK(frame.instances()[0].offset[3] == frame.instances()[1].offset[3]);
    CHECK(frame.instances()[2].offset[3] == 0);
    CHECK_FALSE(frame.clip());
    CHECK(frame.clip_contains({-100, -100, 500, 500}));
    const auto clips = frame.rounded_clip_table(frame.layer_table());
    CHECK(clips[1].offset[2] == 40);
    CHECK_ABORTS(frame.push_rounded_clip({0, 0, 10, 10}, -1));
    CHECK_ABORTS(frame.push_rounded_clip({0, 0, 10, 10}, std::numeric_limits<float>::infinity()));
    frame.push_rounded_clip({0, 0, 0, 10}, 3);
    frame.fill_rounded_rect({0, 0, 40, 40}, 0, aqr::rgb(0xff0000));
    CHECK(frame.instances().size() == 3);
}

TEST_CASE("widgets.decoration_retained_layers") {
    for (bool wrapper_inside_layer : {false, true}) {
        const aqr::signal offset(aqr::point{});
        int draws = 0;
        const auto child = aqr::draw(aqr::size{40, 40}, [&](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
            ++draws;
            target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
        });
        const aqr::decoration_style style{.corner_radius = 12, .border_width = aqr::border_width::hairline()};
        const aqr::element root = wrapper_inside_layer
                                      ? aqr::element(aqr::layer(aqr::decorated(child).style(style)).translate(offset))
                                      : aqr::element(aqr::decorated(aqr::layer(child).translate(offset)).style(style));
        decoration_fixture app(root);
        auto kept = app.paint({40, 40});
        const auto updates = aqr::detail::element_access::updates(root);
        const int painted = draws;
        offset.set(aqr::point{20, 0});
        aqr::flush_updates();
        CHECK_FALSE(updates->needs_layout);
        CHECK_FALSE(updates->needs_paint);
        CHECK(updates->needs_composite);
        REQUIRE(aqr::detail::composite_layers(*updates, kept));
        CHECK(draws == painted);
        const auto clips = kept.rounded_clip_table(kept.layer_table());
        REQUIRE(clips.size() == 2);
        CHECK(clips[1].offset[0] == (wrapper_inside_layer ? -20.0f : 0.0f));
    }
}

TEST_CASE("gfx.rounded_clip_pixels", "[gfx]") {
    const auto device = test_device();

    for (float scale : {1.0f, 1.25f, 2.0f}) {
        aqr::canvas frame(device.atlas(), scale);
        frame.clear(aqr::rgb(0));
        frame.push_rounded_clip({8, 8, 32, 32}, 12);
        frame.push_clip({0, 0, 60, 60});
        frame.fill_rounded_rect({0, 0, 60, 60}, 0, aqr::rgb(0xff0000));
        frame.pop_clip();
        frame.pop_clip();
        const auto result = device.render_to_image(frame, 128, 128);
        REQUIRE(result);
        CHECK(red_at(*result, static_cast<int>(8 * scale), static_cast<int>(8 * scale)) == 0);
        CHECK(red_at(*result, static_cast<int>(24 * scale), static_cast<int>(24 * scale)) == 255);
        CHECK(red_at(*result, static_cast<int>(42 * scale), static_cast<int>(24 * scale)) == 0);
    }

    aqr::canvas single(device.atlas(), 1);
    aqr::canvas nested(device.atlas(), 1);

    for (auto* frame : {&single, &nested}) {
        frame->clear(aqr::rgb(0));
        frame->push_rounded_clip({8.25f, 8.25f, 32, 32}, 12);

        if (frame == &nested) {
            frame->push_rounded_clip({8.25f, 8.25f, 32, 32}, 12);
        }

        frame->fill_rounded_rect({0, 0, 60, 60}, 0, aqr::rgb(0xff0000));
    }

    const auto a = device.render_to_image(single, 64, 64);
    const auto b = device.render_to_image(nested, 64, 64);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->rgba == b->rgba);
}

TEST_CASE("gfx.rounded_clip_layers", "[gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0));
    const auto parent = frame.push_layer(1);
    frame.push_rounded_clip({8, 8, 32, 32}, 12);
    const auto child = frame.push_layer(1);
    frame.fill_rounded_rect({0, 0, 60, 60}, 0, aqr::rgb(0xff0000));
    frame.pop_layer();
    frame.pop_clip();
    frame.pop_layer();
    frame.set_layer_transform(parent, aqr::transform{}.translate(20, 0));
    auto result = device.render_to_image(frame, 100, 80);
    REQUIRE(result);
    CHECK(red_at(*result, 28, 8) == 0);
    CHECK(red_at(*result, 44, 24) == 255);
    CHECK(red_at(*result, 10, 24) == 0);
    frame.set_layer_transform(child, aqr::transform{}.translate(50, 0));
    result = device.render_to_image(frame, 100, 80);
    REQUIRE(result);
    CHECK(red_at(*result, 44, 24) == 0);

    aqr::canvas rotated(device.atlas(), 1);
    rotated.clear(aqr::rgb(0));
    rotated.push_transform(aqr::transform{}.translate(45, 10).rotate(0.5f).scale(1.5f, 0.75f));
    rotated.push_rounded_clip({0, 0, 24, 24}, 6);
    rotated.fill_rounded_rect({-50, -50, 120, 120}, 0, aqr::rgb(0xff0000));
    const auto image = device.render_to_image(rotated, 100, 80);
    REQUIRE(image);
    CHECK(red_at(*image, 45, 10) < 40);
    CHECK(red_at(*image, 56, 26) == 255);
    CHECK(red_at(*image, 30, 10) == 0);
}

TEST_CASE("gfx.rounded_clip_snapped_bounds", "[gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0));
    frame.push_layer(1, aqr::transform{}.scale(5));
    frame.push_rounded_clip({8.25f, 8.25f, 32, 32}, 12);
    frame.fill_rounded_rect({0, 0, 60, 60}, 0, aqr::rgb(0xff0000));
    const auto image = device.render_to_image(frame, 256, 256);
    REQUIRE(image);
    CHECK(red_at(*image, 39, 120) == 0);
    CHECK(red_at(*image, 40, 120) == 255);
    CHECK(red_at(*image, 199, 120) == 255);
    CHECK(red_at(*image, 200, 120) == 0);
}

TEST_CASE("gfx.decoration_picture_and_vector_icon", "[gfx]") {
    const auto device = test_device();
    const auto svg = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="40" height="40"><rect width="40" height="40" fill="#ff0000"/></svg>)");
    REQUIRE(svg);
    const auto raster = aqr::image::from_rgba(1, 1, {255, 0, 0, 255});
    const std::array<aqr::element, 3> content{
        aqr::picture(raster).fit(aqr::image_fit::cover),
        aqr::picture(*svg).fit(aqr::image_fit::cover),
        aqr::icon(*svg).style(aqr::icon_style{.size = 40, .tinted = false}),
    };

    for (const auto& child : content) {
        const auto wrapped = aqr::decorated(child).size(aqr::size{40, 40}).style(aqr::decoration_style{.corner_radius = 12, .border_width = 2, .border = aqr::rgb(0x00ff00)});
        wrapped.measure(1);
        wrapped.arrange({8, 8, 40, 40});
        aqr::canvas frame(device.atlas(), 1);
        frame.clear(aqr::rgb(0));
        wrapped.paint(frame);
        const auto image = device.render_to_image(frame, 64, 64);
        REQUIRE(image);
        CHECK(red_at(*image, 8, 8) == 0);
        CHECK(red_at(*image, 28, 28) == 255);
        CHECK(red_at(*image, 28, 8) == 0);

        if (child.describe().starts_with("icon")) {
            CHECK(frame.images().empty());
        }
    }
}

TEST_CASE("gfx.hairline_transforms", "[gfx]") {
    const auto device = test_device();

    for (float density : {1.0f, 1.25f, 2.0f}) {
        for (float zoom : {1.0f, 2.0f}) {
            aqr::canvas frame(device.atlas(), density);
            frame.clear(aqr::rgb(0));
            const auto layer = frame.push_layer(1);
            frame.stroke_rounded_rect({8, 8, 24, 24}, 4, aqr::border_width::hairline(), aqr::rgb(0xff0000));
            frame.pop_layer();
            frame.set_layer_transform(layer, aqr::transform{}.scale(zoom, 1));
            const auto image = device.render_to_image(frame, 160, 100);
            REQUIRE(image);
            const int left = static_cast<int>(8 * density * zoom);
            const int y = static_cast<int>(20 * density);
            CHECK(red_at(*image, left, y) == 255);
            CHECK(red_at(*image, left + 1, y) == 0);
        }
    }
}

TEST_CASE("gfx.rounded_clip_text", "[gfx]") {
    const auto face = aqr::font::find("sans-serif");

    if (!face) {
        SKIP("No test font is available.");
    }

    const auto device = test_device();
    const auto text = aqr::shape(*face, "MMMM", 40);
    aqr::canvas whole(device.atlas(), 1);
    aqr::canvas clipped(device.atlas(), 1);

    for (auto* frame : {&whole, &clipped}) {
        frame->clear(aqr::rgb(0));

        if (frame == &clipped) {
            frame->push_rounded_clip({8, 8, 32, 32}, 16);
        }

        frame->draw_text({0, 36}, text, aqr::rgb(0xff0000));
    }

    const auto a = device.render_to_image(whole, 80, 64);
    const auto b = device.render_to_image(clipped, 80, 64);
    REQUIRE(a);
    REQUIRE(b);
    int full_red = 0;
    int clipped_red = 0;

    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 80; ++x) {
            full_red += red_at(*a, x, y);
            clipped_red += red_at(*b, x, y);
        }
    }

    CHECK(clipped_red > 0);
    CHECK(clipped_red < full_red);
    CHECK(red_at(*b, 8, 8) == 0);
    CHECK(red_at(*b, 48, 20) == 0);
}

TEST_CASE("gfx.rounded_clip_renderer_equivalence", "[gfx][vulkan]") {
    const auto gpu = aqr::graphics_device::create({.backend = aqr::graphics_backend::vulkan});

    if (!gpu) {
        SKIP("No Vulkan device is available.");
    }

    const auto cpu = aqr::graphics_device::create({.backend = aqr::graphics_backend::software});

    if (!cpu) {
        SKIP("The software renderer is unavailable.");
    }

    aqr::canvas frame(gpu->atlas(), 1.25f);
    frame.clear(aqr::rgb(0));

    for (const auto& transform : std::array{aqr::transform{}, aqr::transform{}.translate(40, 15).rotate(0.4f).scale(1.7f, 0.6f), aqr::transform{}.translate(65, 5).scale(-1.3f, 1.4f)}) {
        frame.push_layer(0.7f, transform);
        frame.push_rounded_clip({8, 8, 32, 32}, 12);
        frame.push_rounded_clip({8, 8, 32, 32}, 4);
        frame.fill_rounded_rect({0, 0, 60, 60}, 0, aqr::rgb(0xff0000));
        frame.pop_clip();
        frame.pop_clip();
        frame.stroke_rounded_rect({8, 8, 32, 32}, 12, aqr::border_width::hairline(), aqr::rgb(0x00ff00));
        frame.pop_layer();
    }

    const auto a = gpu->render_to_image(frame, 160, 100);
    const auto b = cpu->render_to_image(frame, 160, 100);
    REQUIRE(a);
    REQUIRE(b);
    int largest_difference = 0;

    for (std::size_t index = 0; index < a->rgba.size(); ++index) {
        largest_difference = std::max(largest_difference, std::abs(int{a->rgba[index]} - int{b->rgba[index]}));
    }

    CHECK(largest_difference <= 2);
}
