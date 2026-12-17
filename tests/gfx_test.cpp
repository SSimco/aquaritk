#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.gfx;
import aqr.platform;
import std;

#include "device_fixture.hpp"
#include "display_fixture.hpp"
#include "font_fixture.hpp"

bool same_canvas_rect(aqr::rect left, aqr::rect right) {
    const auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
    return near(left.x, right.x) && near(left.y, right.y) && near(left.width, right.width) && near(left.height, right.height);
}

struct pixel {
    int r;
    int g;
    int b;
};

pixel at(const aqr::pixel_image& image, int x, int y) {
    const auto* found = image.rgba.data() + (std::ptrdiff_t{y} * image.width + x) * 4;
    return {found[0], found[1], found[2]};
}

bool near(pixel a, pixel b) {
    return std::abs(a.r - b.r) <= 2 && std::abs(a.g - b.g) <= 2 && std::abs(a.b - b.b) <= 2;
}

constexpr pixel white = {255, 255, 255};
constexpr pixel red = {255, 0, 0};

aqr::image gfx_solid_image(int width, int height, std::array<std::uint8_t, 4> rgba) {
    std::vector<std::uint8_t> pixels;

    for (int i = 0; i < width * height; ++i) {
        pixels.insert(pixels.end(), rgba.begin(), rgba.end());
    }

    return aqr::image::from_rgba(width, height, std::move(pixels));
}

TEST_CASE("gfx.swapchain_extent", "[display][gfx]") {
    using aqr::detail::choose_swapchain_extent;
    using aqr::detail::swapchain_extent;
    constexpr auto variable = std::numeric_limits<std::uint32_t>::max();
    constexpr swapchain_extent requested{640, 480};
    constexpr swapchain_extent minimum{1, 1};
    constexpr swapchain_extent maximum{4096, 4096};

    CHECK(choose_swapchain_extent(requested, {variable, variable}, minimum, maximum) == requested);
    CHECK(choose_swapchain_extent(requested, {800, 600}, minimum, maximum) == swapchain_extent{800, 600});
    CHECK(choose_swapchain_extent({8000, 20}, {variable, variable}, {100, 100}, maximum) == swapchain_extent{4096, 100});
    CHECK(!choose_swapchain_extent({0, 480}, {variable, variable}, minimum, maximum));
    CHECK(!choose_swapchain_extent({640, 0}, {variable, variable}, minimum, maximum));
    CHECK(!choose_swapchain_extent(requested, {0, 0}, {0, 0}, {0, 0}));
    CHECK(!choose_swapchain_extent(requested, {0, 480}, minimum, maximum));
    CHECK(!choose_swapchain_extent(requested, {variable, variable}, minimum, {0, 4096}));

    CHECK(choose_swapchain_extent(requested, requested, requested, requested) == requested);
}

TEST_CASE("gfx.canvas_push_scale", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    frame.push_transform(aqr::transform{}.translate(5, 0));
    frame.push_clip({0, 0, 40, 40});
    frame.push_scale(3);
    CHECK(frame.scale() == 6);
    frame.fill_rounded_rect({1, 1, 2, 2}, 0, aqr::rgb(0));
    CHECK(frame.clip().has_value());
    CHECK(same_canvas_rect(*frame.clip(), {5.0f / 3, 0, 40.0f / 3, 40.0f / 3}));
    frame.push_clip({0, 0, 100, 100});
    frame.fill_rounded_rect({1, 1, 2, 2}, 0, aqr::rgb(0));
    frame.pop_clip();
    frame.pop_scale();
    CHECK(frame.scale() == 2);
    frame.fill_rounded_rect({3, 3, 6, 6}, 0, aqr::rgb(0));
    frame.pop_clip();
    frame.pop_transform();
    REQUIRE(frame.instances().size() == 3);

    const auto device = [&](std::size_t index) {
        const auto& instance = frame.instances()[index];
        return aqr::rect{instance.rect[0] * instance.axes[0] + instance.offset[0], instance.rect[1] * instance.axes[3] + instance.offset[1], instance.rect[2] * instance.axes[0], instance.rect[3] * instance.axes[3]};
    };
    CHECK(same_canvas_rect(device(0), device(2)));
    CHECK(same_canvas_rect(device(0), {16, 6, 12, 12}));
    CHECK(frame.instances()[0].axes == std::array{1.0f, 0.0f, 0.0f, 1.0f});

    const auto table = frame.layer_table();

    for (const auto& batch : frame.batches()) {
        const auto clip = frame.device_clip(batch, table);
        REQUIRE(clip.has_value());
        CHECK(same_canvas_rect(*clip, {10, 0, 80, 80}));
    }

    frame.pop_scale();
    CHECK(frame.scale() == 2);
    CHECK_ABORTS(frame.push_scale(0));
    CHECK_ABORTS(frame.push_scale(std::numeric_limits<float>::infinity()));
}

TEST_CASE("gfx.canvas_zero_width_stroke", "[gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    frame.stroke_rounded_rect({0, 0, 10, 10}, 2, 0, aqr::rgb(0xff0000));
    frame.stroke_rounded_rect({0, 0, 10, 10}, 2, -1, aqr::rgb(0xff0000));
    CHECK(frame.instances().empty());
    frame.stroke_rounded_rect({0, 0, 10, 10}, 2, 1, aqr::rgb(0xff0000));
    CHECK(frame.instances().size() == 1);
}

TEST_CASE("gfx.canvas_clips", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    const auto fill = [&] { frame.fill_rounded_rect({0, 0, 100, 100}, 0, aqr::rgb(0xff0000)); };
    fill();
    CHECK(!frame.clip());
    frame.push_clip({10, 20, 30, 40});
    fill();
    frame.draw_line({0, 0}, {100, 100}, 2, aqr::rgb(0xff0000));
    frame.push_clip({20, 10, 30, 30});
    const auto clip = frame.clip();
    CHECK((clip && clip->x == 20 && clip->y == 20 && clip->width == 20 && clip->height == 20));
    fill();
    frame.push_clip({200, 200, 10, 10});
    fill();
    frame.draw_line({0, 0}, {100, 100}, 2, aqr::rgb(0xff0000));
    frame.pop_clip();
    fill();
    frame.pop_clip();
    fill();
    frame.pop_clip();
    fill();

    const auto batches = frame.batches();
    CHECK(frame.instances().size() == 7);
    CHECK(batches.size() == 5);

    if (batches.size() != 5) {
        return;
    }

    CHECK(!batches[0].clip);
    CHECK(batches[0].first_instance == 0);
    CHECK(batches[0].instance_count == 1);
    CHECK(batches[1].clip);
    CHECK(batches[1].first_instance == 1);
    CHECK(batches[1].instance_count == 2);
    CHECK(batches[2].clip);
    CHECK(batches[2].first_instance == 3);
    CHECK(batches[2].instance_count == 2);
    CHECK(batches[3].clip);
    CHECK(batches[3].first_instance == 5);
    CHECK(batches[3].instance_count == 1);
    CHECK(!batches[4].clip);
    CHECK(batches[4].first_instance == 6);
    CHECK(batches[4].instance_count == 1);

    if (!batches[1].clip || !batches[2].clip || !batches[3].clip) {
        return;
    }

    const aqr::rect outer = *batches[1].clip;
    const aqr::rect inner = *batches[2].clip;
    CHECK(outer.x == 20);
    CHECK(outer.y == 40);
    CHECK(outer.width == 60);
    CHECK(outer.height == 80);
    CHECK(inner.x == 40);
    CHECK(inner.y == 40);
    CHECK(inner.width == 40);
    CHECK(inner.height == 40);
    CHECK(batches[3].clip->x == outer.x);
    CHECK(batches[3].clip->y == outer.y);
    CHECK(batches[3].clip->width == outer.width);
    CHECK(batches[3].clip->height == outer.height);
    CHECK(frame.instances()[1].rect[0] == 0);
    CHECK(frame.instances()[1].rect[2] == 200);

    frame.push_clip({0, 0, 0, 10});
    fill();
    frame.pop_clip();
    frame.push_clip({0, 0, -10, 10});
    fill();
    frame.pop_clip();
    CHECK(frame.instances().size() == 7);
    CHECK(frame.batches().size() == 5);

    for (float value : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        CHECK_ABORTS(frame.push_clip({0, value, 10, 10}));
    }

    fill();
    CHECK(frame.batches().size() == 5);
    CHECK(frame.batches().back().instance_count == 2);
}

TEST_CASE("gfx.canvas_opacity", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    const auto alpha = [&](std::size_t index) { return frame.instances()[index].color[3]; };

    frame.push_opacity(0.5f);
    frame.fill_rounded_rect({0, 0, 10, 10}, 0, aqr::rgb(0xff0000));
    frame.push_opacity(0.5f);
    frame.fill_rounded_rect({0, 0, 10, 10}, 0, aqr::rgb(0xff0000).with_alpha(0.5f));
    frame.pop_opacity();
    frame.pop_opacity();
    frame.fill_rounded_rect({0, 0, 10, 10}, 0, aqr::rgb(0xff0000));
    CHECK(alpha(0) == 0.5f);
    CHECK(alpha(1) == 0.125f);
    CHECK(alpha(2) == 1);
    CHECK(frame.opacity() == 1);

    frame.push_opacity(-1);
    frame.fill_rounded_rect({0, 0, 10, 10}, 0, aqr::rgb(0xff0000));
    frame.pop_opacity();
    frame.push_opacity(2);
    CHECK(frame.opacity() == 1);
    frame.pop_opacity();
    CHECK(frame.instances().size() == 3);

    CHECK_ABORTS(frame.push_opacity(std::numeric_limits<float>::quiet_NaN()));
    CHECK(frame.opacity() == 1);
}

TEST_CASE("gfx.canvas_images", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    const auto first = gfx_solid_image(4, 2, {255, 0, 0, 255});
    const auto second = gfx_solid_image(1, 1, {0, 0, 255, 255});

    frame.draw_image({1.2f, 2, 3, 4}, first);
    frame.draw_image({0, 0, 10, 10}, first, {.source = aqr::rect{1, 0, 2, 2}, .corner_radius = 20, .colorize = aqr::rgb(0x00ff00), .sampling = aqr::image_sampling::nearest});
    frame.push_opacity(0.5f);
    frame.draw_image({0, 0, 10, 10}, second);
    frame.pop_opacity();
    CHECK(frame.instances().size() == 3);
    CHECK(frame.images().size() == 2);

    if (frame.instances().size() != 3 || frame.images().size() != 2) {
        return;
    }

    CHECK(frame.images()[0].state() == first.state());
    CHECK(frame.images()[1].state() == second.state());

    const auto& plain = frame.instances()[0];
    CHECK((plain.rect == std::array{2.0f, 4.0f, 6.0f, 8.0f}));
    CHECK((plain.data == std::array{0.0f, 0.0f, 1.0f, 1.0f}));
    CHECK((plain.color == std::array{1.0f, 1.0f, 1.0f, 1.0f}));
    CHECK((plain.shape == std::array{0.0f, 0.0f, aqr::detail::kind_image, 0.0f}));

    const auto& part = frame.instances()[1];
    CHECK((part.data == std::array{0.25f, 0.0f, 0.5f, 1.0f}));
    CHECK(part.color[1] == 1);
    CHECK(part.color[0] == 0);
    CHECK(part.shape[0] == 10);
    CHECK(part.shape[1] == static_cast<float>(aqr::detail::image_colorize | aqr::detail::image_nearest));
    CHECK(frame.instances()[2].shape[3] == 1);
    CHECK(frame.instances()[2].color[3] == 0.5f);

    frame.draw_image({0, 0, 10, 10}, aqr::image{});
    frame.draw_image({0, 0, 0, 10}, first);
    frame.push_clip({0, 0, 0, 0});
    frame.draw_image({0, 0, 10, 10}, gfx_solid_image(1, 1, {0, 0, 0, 255}));
    frame.pop_clip();
    CHECK(frame.instances().size() == 3);
    CHECK(frame.images().size() == 2);

    CHECK_ABORTS(frame.draw_image({0, 0, 10, 10}, first, {.source = aqr::rect{3, 0, 2, 2}}));
    CHECK_ABORTS(frame.draw_image({0, 0, 10, 10}, first, {.source = aqr::rect{0, 0, 0, 2}}));
}

TEST_CASE("gfx.canvas_svg", "[display][gfx]") {
    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="#00f"/></svg>)");

    if (!document) {
        std::println("Skipping SVG drawing tests: {}", document.error());
        return;
    }

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    frame.draw_svg({0, 0, 12, 6}, *document);
    frame.draw_svg({20, 0, 12, 6}, *document, aqr::rgb(0xff0000));
    CHECK(frame.instances().size() == 2);
    CHECK(frame.images().empty());
    CHECK(!frame.clip());
    CHECK(frame.current_transform() == aqr::transform{});

    if (frame.instances().size() == 2) {
        const auto& blue = frame.instances()[0];
        const auto& tinted = frame.instances()[1];
        CHECK(((blue.rect == std::array<float, 4>{0, 0, 24, 12}) && blue.color[2] == 1 && blue.color[0] == 0));
        CHECK(tinted.rect[0] == 40);
        CHECK(tinted.rect[2] == 24);
        CHECK(tinted.color[0] == 1);
        CHECK(tinted.color[2] == 0);
    }

    frame.push_clip({100, 100, 10, 10});
    frame.draw_svg({0, 0, 13, 6}, *document);
    frame.pop_clip();
    frame.push_opacity(0);
    frame.draw_svg({0, 0, 14, 6}, *document);
    frame.pop_opacity();
    frame.draw_svg({0, 0, 15, 6}, aqr::svg_document{});
    frame.draw_svg({0, 0, 0, 6}, *document);
    CHECK(frame.instances().size() == 2);
}

aqr::path rect_path(aqr::rect area) {
    return aqr::path{}
        .move_to({area.x, area.y})
        .line_to({area.x + area.width, area.y})
        .line_to({area.x + area.width, area.y + area.height})
        .line_to({area.x, area.y + area.height})
        .close();
}

bool has_point(const aqr::detail::contour& part, aqr::point wanted) {
    return std::ranges::any_of(part.points, [&](aqr::point value) { return std::abs(value.x - wanted.x) < 1e-4f && std::abs(value.y - wanted.y) < 1e-4f; });
}

TEST_CASE("gfx.path_outlines", "[display][gfx]") {
    using aqr::detail::contour;
    const auto curve = aqr::path{}.move_to({0, 0}).quad_to({50, 100}, {100, 0});
    const auto flat = aqr::detail::flatten(curve, {}, 0.1f);
    CHECK(flat.size() == 1);
    CHECK(flat[0].points.size() == 24);
    CHECK(!flat[0].closed);
    const auto doubled = aqr::detail::flatten(curve, aqr::transform{}.scale(2), 0.1f);
    CHECK(doubled.size() == 1);
    CHECK(doubled[0].points.size() == 33);
    CHECK(doubled[0].points.back().x == 200);
    CHECK(aqr::detail::flatten(rect_path({0, 0, 1, 1}), {}, 0.1f).front().closed);
    CHECK(std::abs(aqr::detail::largest_scale(aqr::transform{}.rotate(1).scale(3, 2)) - 3) < 1e-4f);

    const std::vector<contour> line = {{.points = {{0, 0}, {10, 0}}}};
    const auto dashed = [&](std::vector<float> pattern, float offset) { return aqr::detail::dash(line, pattern, offset); };
    const auto halves = dashed({2, 3}, 0);
    CHECK(halves.size() == 2);
    CHECK(halves[1].points.size() == 2);
    CHECK(halves[1].points[0].x == 5);
    CHECK(halves[1].points[1].x == 7);
    CHECK(dashed({2, 3}, 1).size() == 3);
    CHECK(dashed({2, 3}, -4).size() == 3);
    const auto repeated = dashed({2}, 0);
    CHECK(repeated.size() == 3);
    CHECK(repeated[2].points[0].x == 8);
    const auto dots = dashed({0, 5}, 0);
    CHECK(dots.size() == 2);
    CHECK(dots[0].points.size() == 2);
    CHECK(dots[0].points[1].x == 0);
    CHECK(dots[1].points[0].x == 5);
    CHECK(dots[1].points[1].x == 5);
    CHECK(dashed({}, 0).size() == 1);
    CHECK(dashed({0, 0}, 0).size() == 1);
    CHECK(dashed({1e-6f, 1e-6f}, 0).size() == 1);
    const std::vector<contour> square = {{.points = {{0, 0}, {10, 0}, {10, 10}, {0, 10}}, .closed = true}};
    CHECK(aqr::detail::dash(square, std::array{15.0f, 5.0f}, 0).size() == 2);

    const auto stroked = [](const std::vector<contour>& lines, aqr::stroke_style style) { return aqr::detail::stroke_outline(lines, style, 0.1f); };
    const auto butt = stroked(line, {.width = 2});
    CHECK((butt.size() == 1 && butt[0].closed && butt[0].points.size() == 4 && has_point(butt[0], {0, 1}) && has_point(butt[0], {10, -1})));
    const auto squared = stroked(line, {.width = 2, .cap = aqr::line_cap::square});
    CHECK(squared.size() == 1);
    CHECK(has_point(squared[0], {11, 1}));
    CHECK(has_point(squared[0], {-1, -1}));
    const auto rounded = stroked(line, {.width = 2, .cap = aqr::line_cap::round});
    CHECK(rounded.size() == 1);
    CHECK(rounded[0].points.size() > 8);
    CHECK(has_point(rounded[0], {11, 0}));
    CHECK(has_point(rounded[0], {-1, 0}));

    const std::vector<contour> dot = {{.points = {{5, 5}, {5, 5}}}};
    CHECK(stroked(dot, {.width = 2}).empty());
    CHECK(stroked(dot, {.width = 2, .cap = aqr::line_cap::round}).size() == 1);
    CHECK(stroked(dot, {.width = 2, .cap = aqr::line_cap::square}).front().points.size() == 4);
    CHECK(stroked(square, {.width = 2}).size() == 2);
    CHECK(stroked(line, {.width = 0}).empty());

    const std::vector<contour> corner = {{.points = {{0, 0}, {10, 0}, {10, 10}}}};
    CHECK(has_point(stroked(corner, {.width = 2}).front(), {11, -1}));
    CHECK(!has_point(stroked(corner, {.width = 2, .join = aqr::line_join::bevel}).front(), {11, -1}));
    CHECK(!has_point(stroked(corner, {.width = 2, .miter_limit = 1.2f}).front(), {11, -1}));
    const auto round_join = stroked(corner, {.width = 2, .join = aqr::line_join::round}).front();
    const aqr::point diagonal{10 + std::numbers::sqrt2_v<float> / 2, -std::numbers::sqrt2_v<float> / 2};
    CHECK(std::ranges::any_of(round_join.points, [&](aqr::point value) { return std::hypot(value.x - diagonal.x, value.y - diagonal.y) < 0.2f; }));
}

TEST_CASE("gfx.canvas_paths", "[display][gfx]") {
    using aqr::detail::kind_path;
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    const auto square = rect_path({0, 0, 20, 20});
    frame.fill_path(square, aqr::rgb(0xff0000));
    CHECK(frame.instances().size() == 3);
    CHECK(frame.path_data().size() == 6);

    if (frame.instances().size() == 3) {
        const auto& last = frame.instances()[2];
        CHECK((last.rect == std::array<float, 4>{0, 32, 40, 8}));
        CHECK((last.shape == std::array<float, 4>{4, 2, kind_path, 0}));
        CHECK(last.color[0] == 1);
        CHECK(last.color[3] == 1);
        CHECK((last.axes == std::array<float, 4>{1, 0, 0, 1}));
    }

    aqr::canvas odd(atlas, 1);
    odd.push_clip({0, 0, 20, 5});
    odd.fill_path(square, aqr::rgb(0), aqr::fill_rule::even_odd);
    odd.pop_clip();
    CHECK(odd.instances().size() == 1);
    CHECK(odd.instances()[0].rect[3] == 5);
    CHECK(odd.instances()[0].shape[3] == aqr::detail::path_even_odd);
    odd.push_clip({100, 100, 5, 5});
    odd.fill_path(square, aqr::rgb(0));
    odd.pop_clip();
    odd.push_opacity(0);
    odd.fill_path(square, aqr::rgb(0));
    odd.stroke_path(square, {}, aqr::rgb(0));
    odd.pop_opacity();
    odd.fill_path(aqr::path{}, aqr::rgb(0));
    odd.fill_path(aqr::path{}.move_to({0, 0}).line_to({10, 0}), aqr::rgb(0));
    CHECK(odd.instances().size() == 1);

    aqr::canvas moved(atlas, 2);
    moved.push_transform(aqr::transform{}.translate(100, 0));
    moved.fill_path(square, aqr::rgb(0));
    moved.pop_transform();
    CHECK((!moved.instances().empty() && moved.instances()[0].rect[0] == 200));

    aqr::canvas busy(atlas, 1);
    aqr::path comb;

    for (int tooth = 0; tooth < 100; ++tooth) {
        const auto x = static_cast<float>(tooth * 2);
        comb.move_to({x, 0}).line_to({x + 1, 0}).line_to({x + 1, 8}).line_to({x, 8}).close();
    }

    busy.fill_path(comb, aqr::rgb(0));
    CHECK(busy.instances().size() > 1);
    CHECK(std::ranges::all_of(busy.instances(), [](const auto& band) { return band.shape[1] <= 64 || band.rect[3] == 1; }));

    aqr::canvas shaded(atlas, 2);
    shaded.fill_path(square, aqr::gradient::linear({0, 0}, {20, 0}, {{0, aqr::rgb(0xff0000)}, {1, aqr::rgb(0x0000ff).with_alpha(0.5f)}}, aqr::gradient_spread::reflect));
    const auto data = shaded.path_data();
    CHECK(data.size() == 5 + 6);
    CHECK(!shaded.instances().empty());

    if (data.size() == 11 && !shaded.instances().empty()) {
        CHECK(std::abs(data[0][0] - 1.0f / 40) < 1e-6f);
        CHECK(data[0][3] == 0);
        CHECK(data[1][3] == 1);
        CHECK(data[2][0] == 0);
        CHECK(data[2][1] == 1);
        CHECK((data[4] == std::array<float, 4>{0, 0, 0.5f, 0.5f}));
        const auto& band = shaded.instances()[0];
        CHECK(band.shape[3] == aqr::detail::path_gradient);
        CHECK(band.data[0] == 0);
        CHECK(band.data[1] == 2);
        CHECK(band.shape[0] == 5);
    }

    aqr::canvas plain(atlas, 1);
    plain.fill_path(square, aqr::gradient::linear({0, 0}, {0, 0}, {{0, aqr::rgb(0xff0000)}, {1, aqr::rgb(0x00ff00)}}));
    plain.fill_path(square, aqr::gradient::radial({0, 0}, 5, {{0, aqr::rgb(0x0000ff)}}));
    CHECK(plain.path_data().size() == 8);
    CHECK(plain.instances().size() == 4);
    CHECK(plain.instances()[0].color[1] == 1);
    CHECK(plain.instances()[0].shape[3] == 0);
    CHECK(plain.instances()[2].color[2] == 1);

    aqr::canvas lines(atlas, 1);
    lines.stroke_path(aqr::path{}.move_to({0, 0}).line_to({10, 0}), {.width = 2, .dashes = {2, 2}}, aqr::rgb(0));
    CHECK(lines.instances().size() == 1);
    CHECK(lines.path_data().size() == 6);

    CHECK_ABORTS(lines.stroke_path(square, {.width = -1}, aqr::rgb(0)));
    CHECK_ABORTS(lines.stroke_path(square, {.miter_limit = 0.5f}, aqr::rgb(0)));
    CHECK_ABORTS(lines.stroke_path(square, {.dashes = {1, -1}}, aqr::rgb(0)));
    CHECK_ABORTS(lines.fill_path(square, aqr::gradient::linear({0, 0}, {1, 0}, {})));
}

TEST_CASE("gfx.render_images", "[display][gfx]") {
    const auto device = test_device();
    const auto checker = [] {
        std::vector<std::uint8_t> pixels;

        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const std::uint8_t value = (x + y) % 2 == 0 ? 0 : 255;
                pixels.insert(pixels.end(), {value, value, value, 255});
            }
        }

        return aqr::image::from_rgba(64, 64, std::move(pixels));
    }();
    const auto halves = aqr::image::from_rgba(2, 1, {0, 0, 0, 255, 255, 255, 255, 255});

    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.draw_image({0, 0, 20, 20}, gfx_solid_image(4, 4, {255, 0, 0, 255}), {.corner_radius = 10});
    frame.draw_image({20, 0, 20, 20}, gfx_solid_image(1, 1, {0, 0, 255, 128}));
    frame.draw_image({40, 0, 20, 20}, gfx_solid_image(2, 2, {255, 255, 255, 255}), {.colorize = aqr::rgb(0x00ff00)});
    frame.draw_image({0, 20, 20, 10}, halves, {.sampling = aqr::image_sampling::nearest});
    frame.draw_image({20, 20, 20, 10}, halves);
    frame.draw_image({40, 20, 8, 8}, checker);

    const auto image = device.render_to_image(frame, 60, 40);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 10, 10), red));
    CHECK(near(at(*image, 0, 0), white));
    CHECK(near(at(*image, 30, 10), {127, 127, 255}));
    CHECK(near(at(*image, 50, 10), {0, 255, 0}));
    CHECK(near(at(*image, 9, 25), {0, 0, 0}));
    CHECK(near(at(*image, 10, 25), white));
    CHECK(near(at(*image, 20, 25), {0, 0, 0}));
    CHECK(near(at(*image, 39, 25), white));
    const pixel blended = at(*image, 30, 25);
    CHECK(blended.r > 64);
    CHECK(blended.r < 192);
    const pixel gray = at(*image, 44, 24);
    CHECK(std::abs(gray.r - 128) < 24);
}

TEST_CASE("gfx.canvas_gradients", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    frame.fill_gradient({0, 0, 10, 5}, 2, aqr::rgb(0xff0000), aqr::rgb(0x0000ff).with_alpha(0.5f), aqr::gradient_direction::vertical);
    frame.fill_hue_spectrum({0, 0, 10, 5}, 0, aqr::gradient_direction::horizontal, 0.5f);
    frame.fill_saturation_value({0, 0, 10, 5}, 0, 1.25f);
    frame.push_opacity(0.5f);
    frame.fill_checkerboard({0, 0, 10, 5}, 0, 3, aqr::rgb(0xffffff), aqr::rgb(0x000000));
    frame.pop_opacity();
    CHECK(frame.instances().size() == 4);

    if (frame.instances().size() != 4) {
        return;
    }

    const auto& gradient = frame.instances()[0];
    CHECK((gradient.rect == std::array{0.0f, 0.0f, 20.0f, 10.0f}));
    CHECK((gradient.color == std::array{1.0f, 0.0f, 0.0f, 1.0f}));
    CHECK((gradient.data == std::array{0.0f, 0.0f, 1.0f, 0.5f}));
    CHECK((gradient.shape == std::array{4.0f, 0.0f, aqr::detail::kind_gradient, 1.0f}));
    const auto& hue = frame.instances()[1];
    CHECK(hue.color[3] == 0.5f);
    CHECK(hue.shape[2] == aqr::detail::kind_hue);
    CHECK(hue.shape[3] == 0);
    const auto& square = frame.instances()[2];
    CHECK(square.data[0] == 0.25f);
    CHECK(square.shape[2] == aqr::detail::kind_saturation_value);
    const auto& checker = frame.instances()[3];
    CHECK(checker.color[3] == 0.5f);
    CHECK(checker.data[3] == 0.5f);
    CHECK(checker.shape[3] == 6);
    CHECK_ABORTS(frame.fill_checkerboard({0, 0, 10, 10}, 0, 0, aqr::rgb(0xffffff), aqr::rgb(0)));
}

TEST_CASE("gfx.render_gradients", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.fill_gradient({0, 0, 60, 10}, 0, aqr::rgb(0x000000), aqr::rgb(0xffffff), aqr::gradient_direction::horizontal);
    frame.fill_gradient({0, 10, 60, 10}, 0, aqr::rgb(0xff0000), aqr::rgb(0x000000).with_alpha(0), aqr::gradient_direction::horizontal);
    frame.fill_hue_spectrum({0, 20, 60, 10}, 0, aqr::gradient_direction::horizontal);
    frame.fill_saturation_value({0, 30, 60, 60}, 0, 2.0f / 3);
    frame.fill_checkerboard({0, 90, 20, 10}, 0, 5, aqr::rgb(0xffffff), aqr::rgb(0x000000));
    frame.fill_gradient({20, 90, 10, 10}, 0, aqr::rgb(0xff0000), aqr::rgb(0x00ff00), aqr::gradient_direction::vertical);

    const auto image = device.render_to_image(frame, 60, 100);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 0, 5), {2, 2, 2}));
    CHECK(std::abs(at(*image, 30, 5).r - 128) <= 3);
    CHECK(near(at(*image, 0, 15), red));
    const pixel faded = at(*image, 30, 15);
    CHECK(faded.r > 250);
    CHECK(std::abs(faded.g - 128) <= 3);
    const auto hue_at = [&](int x) { return at(*image, x, 25); };
    CHECK(hue_at(0).r == 255);
    CHECK(hue_at(0).g < 20);
    CHECK(hue_at(0).b == 0);
    CHECK(hue_at(10).r > 235);
    CHECK(hue_at(10).g > 235);
    CHECK(hue_at(10).b == 0);
    CHECK(hue_at(20).g == 255);
    CHECK(hue_at(20).r == 0);
    CHECK(hue_at(20).b < 20);
    CHECK((near(at(*image, 0, 30), {253, 253, 255}) || near(at(*image, 0, 30), white)));
    const pixel blue = at(*image, 59, 30);
    CHECK(blue.b > 250);
    CHECK(blue.r < 10);
    CHECK(blue.g < 10);
    const pixel bottom = at(*image, 30, 89);
    CHECK(bottom.r < 8);
    CHECK(bottom.g < 8);
    CHECK(bottom.b < 8);
    CHECK(near(at(*image, 2, 92), white));
    CHECK(near(at(*image, 7, 92), {0, 0, 0}));
    CHECK(near(at(*image, 7, 97), white));
    CHECK(at(*image, 25, 90).r > 240);
    CHECK(at(*image, 25, 99).g > 240);
}

TEST_CASE("gfx.texture_lifetime", "[display][vulkan][gfx]") {
    const auto device = test_device(aqr::graphics_backend::vulkan);
    const aqr::canvas empty(device.atlas(), 1);
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    const std::size_t before = aqr::detail::texture_count(device);
    {
        aqr::canvas frame(device.atlas(), 1);
        const auto shown = gfx_solid_image(2, 2, {255, 0, 0, 255});
        frame.draw_image({0, 0, 10, 10}, shown);
        frame.draw_image({10, 0, 10, 10}, shown);
        CHECK(device.render_to_image(frame, 20, 10).has_value());
        CHECK(aqr::detail::texture_count(device) == before + 1);
        CHECK(device.render_to_image(frame, 20, 10).has_value());
        CHECK(aqr::detail::texture_count(device) == before + 1);
    }
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    CHECK(aqr::detail::texture_count(device) == before);
}

TEST_CASE("gfx.staging_returns_after_large_upload", "[display][vulkan][gfx]") {
    const auto device = test_device(aqr::graphics_backend::vulkan);
    {
        aqr::canvas frame(device.atlas(), 1);
        frame.draw_image({0, 0, 10, 10}, gfx_solid_image(1024, 1024, {255, 0, 0, 255}));
        CHECK(device.render_to_image(frame, 10, 10).has_value());
        CHECK(aqr::detail::staging_size(device) >= std::size_t{4} << 20);
    }
    const aqr::canvas empty(device.atlas(), 1);

    for (int index = 0; index < 4; ++index) {
        CHECK(device.render_to_image(empty, 1, 1).has_value());
    }

    CHECK(aqr::detail::staging_size(device) <= std::size_t{2} << 20);
}

TEST_CASE("gfx.render_clips", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 2);
    frame.clear(aqr::rgb(0xffffff));
    frame.push_clip({5, 5, 15, 15});
    frame.fill_rounded_rect({0, 0, 30, 30}, 0, aqr::rgb(0xff0000));
    frame.push_clip({10, 0, 30, 10});
    frame.fill_rounded_rect({0, 0, 30, 30}, 0, aqr::rgb(0x0000ff));
    frame.push_clip({25, 25, 5, 5});
    frame.fill_rounded_rect({0, 0, 30, 30}, 0, aqr::rgb(0x000000));
    frame.pop_clip();
    frame.pop_clip();
    frame.fill_rounded_rect({5, 15, 15, 5}, 0, aqr::rgb(0x00ff00));
    frame.pop_clip();
    frame.push_clip({-5, -5, 10, 10});
    frame.fill_rounded_rect({0, 0, 30, 30}, 0, aqr::rgb(0x000000));
    frame.pop_clip();
    frame.push_clip({100, 100, 10, 10});
    frame.fill_rounded_rect({0, 0, 30, 30}, 0, aqr::rgb(0x000000));
    frame.pop_clip();
    frame.fill_rounded_rect({25, 25, 2, 2}, 0, aqr::rgb(0x00ffff));

    const auto image = device.render_to_image(frame, 60, 60);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 9, 15), white));
    CHECK(near(at(*image, 10, 20), red));
    CHECK(near(at(*image, 25, 15), {0, 0, 255}));
    CHECK(near(at(*image, 15, 15), red));
    CHECK(near(at(*image, 25, 35), {0, 255, 0}));
    CHECK(near(at(*image, 40, 20), white));
    CHECK(near(at(*image, 0, 0), {0, 0, 0}));
    CHECK(near(at(*image, 9, 9), {0, 0, 0}));
    CHECK(near(at(*image, 10, 9), white));
    CHECK(near(at(*image, 51, 51), {0, 255, 255}));
    CHECK(near(at(*image, 59, 59), white));
}

void draw_layer_sample(aqr::canvas& frame) {
    frame.fill_rounded_rect({2, 2, 20, 20}, 4, aqr::rgb(0xff0000));
    frame.stroke_rounded_rect({24, 2, 20, 20}, 0, 3, aqr::rgb(0x0000ff));
    frame.fill_gradient({2, 24, 20, 20}, 0, aqr::rgb(0x00ff00), aqr::rgb(0x000000).with_alpha(0.5f), aqr::gradient_direction::horizontal);
    frame.draw_image({24, 24, 20, 20}, gfx_solid_image(2, 2, {255, 255, 255, 255}), {.colorize = aqr::rgb(0xff00ff)});
    frame.fill_path(aqr::path{}.move_to({46, 2}).line_to({58, 2}).line_to({52, 20}).close(), aqr::rgb(0x008080));
}

bool same_image(const aqr::pixel_image& left, const aqr::pixel_image& right) {
    return left.width == right.width && left.height == right.height &&
           std::ranges::equal(left.rgba, right.rgba, [](std::uint8_t a, std::uint8_t b) { return std::abs(a - b) <= 1; });
}

TEST_CASE("gfx.render_layers", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas baked(device.atlas(), 1);
    baked.clear(aqr::rgb(0xffffff));
    baked.push_opacity(0.25f);
    draw_layer_sample(baked);
    baked.pop_opacity();

    aqr::canvas layered(device.atlas(), 1);
    layered.clear(aqr::rgb(0xffffff));
    const std::size_t outer = layered.push_layer(1);
    const std::size_t inner = layered.push_layer(1);
    CHECK(layered.opacity() == 1);
    draw_layer_sample(layered);
    layered.pop_layer();
    layered.pop_layer();
    const std::size_t recorded = layered.instances().size();
    layered.set_layer_opacity(outer, 0.5f);
    layered.set_layer_opacity(inner, 0.5f);
    CHECK(layered.instances().size() == recorded);
    CHECK(std::get<2>(layered.layer_table()[inner].offset) == 0.25f);

    const auto expected = device.render_to_image(baked, 60, 46);
    const auto faded = device.render_to_image(layered, 60, 46);
    CHECK(expected.has_value());
    CHECK(faded.has_value());

    if (!expected || !faded) {
        return;
    }

    CHECK(same_image(*expected, *faded));
    CHECK(!near(at(*faded, 10, 10), red));
    CHECK(!near(at(*faded, 10, 10), white));
}

TEST_CASE("gfx.render_layer_transforms", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas baked(device.atlas(), 2);
    baked.clear(aqr::rgb(0xffffff));
    baked.push_clip({0, 0, 40, 40});
    baked.push_clip({10, 10, 15, 15});
    baked.fill_rounded_rect({10, 10, 20, 20}, 0, aqr::rgb(0xff0000));
    baked.pop_clip();
    baked.fill_rounded_rect({30, 30, 20, 20}, 0, aqr::rgb(0x0000ff));
    baked.pop_clip();

    aqr::canvas layered(device.atlas(), 2);
    layered.clear(aqr::rgb(0xffffff));
    layered.push_clip({0, 0, 40, 40});
    const std::size_t moved = layered.push_layer(1);
    layered.push_clip({0, 30, 15, 15});
    layered.fill_rounded_rect({0, 30, 20, 20}, 0, aqr::rgb(0xff0000));
    layered.pop_clip();
    layered.fill_rounded_rect({20, 50, 20, 20}, 0, aqr::rgb(0x0000ff));
    layered.pop_layer();
    layered.pop_clip();
    CHECK(layered.instances().size() == 2);
    layered.set_layer_transform(moved, aqr::transform{}.translate(5, 5));
    layered.set_layer_transform(moved, aqr::transform{}.translate(10, -20));

    const auto expected = device.render_to_image(baked, 100, 100);
    const auto shown = device.render_to_image(layered, 100, 100);
    CHECK(expected.has_value());
    CHECK(shown.has_value());

    if (!expected || !shown) {
        return;
    }

    CHECK(near(at(*shown, 40, 40), red));
    CHECK(near(at(*shown, 60, 70), {0, 0, 255}));
    CHECK(near(at(*shown, 85, 85), white));
    CHECK(same_image(*expected, *shown));
}

TEST_CASE("gfx.render_turned_layers", "[display][gfx]") {
    const auto device = test_device();
    const auto turned = aqr::transform{}.translate(30, 30).rotate(0.5f).scale(1.5f, 1.5f).translate(-30, -30);
    const auto draw = [](aqr::canvas& frame) {
        frame.push_clip({15, 15, 40, 25});
        frame.fill_rounded_rect({10, 10, 40, 40}, 6, aqr::rgb(0xff0000));
        frame.pop_clip();
        frame.stroke_rounded_rect({20, 20, 20, 20}, 0, 2, aqr::rgb(0x0000ff));
    };

    aqr::canvas baked(device.atlas(), 2);
    baked.clear(aqr::rgb(0xffffff));
    baked.push_transform(turned);
    draw(baked);
    baked.pop_transform();

    aqr::canvas layered(device.atlas(), 2);
    layered.clear(aqr::rgb(0xffffff));
    const std::size_t layer = layered.push_layer(1);
    draw(layered);
    layered.pop_layer();
    layered.set_layer_transform(layer, turned);

    const auto expected = device.render_to_image(baked, 120, 120);
    const auto shown = device.render_to_image(layered, 120, 120);
    CHECK(expected.has_value());
    CHECK(shown.has_value());

    if (!expected || !shown) {
        return;
    }

    CHECK(same_image(*expected, *shown));

    aqr::canvas upright(device.atlas(), 2);
    upright.clear(aqr::rgb(0xffffff));
    draw(upright);
    const auto unturned = device.render_to_image(upright, 120, 120);
    CHECK((unturned.has_value() && !same_image(*shown, *unturned)));
}

TEST_CASE("gfx.shapes", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.fill_rounded_rect({10, 10, 40, 40}, 10, aqr::rgb(0xff0000));
    frame.stroke_rounded_rect({60, 10, 30, 30}, 0, 2, aqr::rgb(0xff0000));
    frame.draw_line({10, 80}, {90, 80}, 4, aqr::rgb(0xff0000));

    const auto image = device.render_to_image(frame, 100, 100);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(image->width == 100);
    CHECK(image->rgba.size() == 40000);

    CHECK(near(at(*image, 0, 0), white));
    CHECK(near(at(*image, 30, 30), red));
    CHECK(near(at(*image, 11, 11), white));
    CHECK(near(at(*image, 60, 25), red));
    CHECK(near(at(*image, 75, 25), white));
    CHECK(near(at(*image, 50, 80), red));
    CHECK(near(at(*image, 50, 70), white));
}

TEST_CASE("gfx.canvas_arcs", "[display][gfx]") {
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    constexpr float pi = std::numbers::pi_v<float>;
    frame.stroke_arc({20, 30}, 10, pi / 2, -pi, 4, aqr::rgb(0xff0000));
    frame.stroke_arc({20, 30}, 10, 0, 3 * pi, 4, aqr::rgb(0xff0000));
    CHECK(frame.instances().size() == 2);

    if (frame.instances().size() != 2) {
        return;
    }

    const auto& arc = frame.instances()[0];
    CHECK(arc.rect == std::array{16.0f, 36.0f, 48.0f, 48.0f});
    CHECK(arc.data == std::array{40.0f, 60.0f, 0.0f, pi / 2});
    CHECK(arc.shape == std::array{4.0f, 0.0f, aqr::detail::kind_arc, 20.0f});
    CHECK(frame.instances()[1].data[3] == pi);
    CHECK_ABORTS(frame.stroke_arc({0, 0}, 1, std::numeric_limits<float>::infinity(), 1, 1, aqr::rgb(0)));
}

TEST_CASE("gfx.arcs", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    constexpr float pi = std::numbers::pi_v<float>;
    frame.stroke_arc({50, 50}, 30, 0, pi, 8, aqr::rgb(0xff0000));
    frame.stroke_arc({50, 50}, 10, 0, 2 * pi, 4, aqr::rgb(0xff0000));
    const auto image = device.render_to_image(frame, 100, 100);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 80, 50), red));
    CHECK(near(at(*image, 71, 29), red));
    CHECK(near(at(*image, 50, 50), white));
    CHECK(near(at(*image, 20, 50), white));
    CHECK(near(at(*image, 86, 50), white));
    CHECK(near(at(*image, 48, 20), red));
    CHECK(near(at(*image, 44, 20), white));
    CHECK(near(at(*image, 48, 80), red));
    CHECK(near(at(*image, 40, 50), red));
    CHECK(near(at(*image, 50, 60), red));
    CHECK(near(at(*image, 50, 55), white));
}

TEST_CASE("gfx.scale", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 2);
    frame.clear(aqr::rgb(0xffffff));
    frame.fill_rounded_rect({10, 10, 10, 10}, 0, aqr::rgb(0xff0000));

    const auto image = device.render_to_image(frame, 60, 60);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 25, 25), red));
    CHECK(near(at(*image, 19, 19), white));
    CHECK(near(at(*image, 41, 41), white));
}

TEST_CASE("gfx.text", "[display][gfx]") {
    const auto device = test_device();
    const auto face = aqr::font::find("sans-serif");

    if (!face) {
        std::println("Skipping text drawing tests: {}", face.error());
        return;
    }

    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.draw_text({5, 30}, aqr::shape(*face, "Hello", 24), aqr::rgb(0x000000));

    const auto image = device.render_to_image(frame, 100, 40);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    int dark = 0;

    for (int y = 0; y < image->height; ++y) {
        for (int x = 0; x < image->width; ++x) {
            dark += at(*image, x, y).r < 64;
        }
    }

    CHECK(dark > 50);
    CHECK(near(at(*image, 99, 39), white));
}

TEST_CASE("gfx.text_colors", "[display][gfx]") {
    const auto face = aqr::font::find("sans-serif");

    if (!face) {
        return;
    }

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    const aqr::color black = aqr::rgb(0x000000);
    const aqr::color red_text = aqr::rgb(0xff0000);
    const aqr::color blue = aqr::rgb(0x0000ff);
    const std::array ranges{aqr::text_color{1, 4, red_text}, aqr::text_color{3, 4, blue}};
    frame.draw_text({0, 20}, aqr::shape(*face, "Hello", 20), black, ranges);
    const auto instances = frame.instances();
    CHECK(instances.size() == 5);

    if (instances.size() != 5) {
        return;
    }

    const auto is = [&](std::size_t index, aqr::color fill) {
        const auto& color = instances[index].color;
        return color[0] == fill.r && color[1] == fill.g && color[2] == fill.b;
    };
    CHECK(is(0, black));
    CHECK(is(1, red_text));
    CHECK(is(2, red_text));
    CHECK(is(3, blue));
    CHECK(is(4, black));
}

TEST_CASE("gfx.atlas_growth", "[display][gfx]") {
    const auto face = aqr::font::find("sans-serif");

    if (!face) {
        return;
    }

    aqr::glyph_atlas atlas({.initial_size = 16, .max_size = 1024, .padding = 1});
    const auto first = atlas.find(*face, aqr::shape(*face, "A", 40).runs.front().glyphs.front().id, 40);
    CHECK(first.has_value());
    CHECK(atlas.size() > 16);
    CHECK(atlas.take_dirty().has_value());
    CHECK(!atlas.take_dirty().has_value());

    const auto again = atlas.find(*face, aqr::shape(*face, "A", 40).runs.front().glyphs.front().id, 40);
    CHECK((again.has_value() && again->x == first->x && again->y == first->y));
    CHECK(!atlas.take_dirty().has_value());
}

TEST_CASE("gfx.atlas_capacity", "[display][gfx]") {
    const auto face = aqr::font::find("sans-serif");

    if (!face) {
        return;
    }

    aqr::glyph_atlas tiny({.initial_size = 4, .max_size = 4, .padding = 1});
    CHECK(!tiny.find(*face, aqr::shape(*face, "A", 40).runs.front().glyphs.front().id, 40).has_value());
}

TEST_CASE("gfx.layer_rasterizes_magnified_glyphs", "[gfx]") {
    const auto face = test_font();
    const auto device = test_device();
    auto text = aqr::shape(face, "A", 14);
    REQUIRE(text.runs.size() == 1);
    REQUIRE(text.runs.front().glyphs.size() == 1);
    text.runs.front().glyphs.front().x = 0;
    text.runs.front().glyphs.front().y = 0;
    const auto ink = aqr::rgb(0);
    const auto paper = aqr::rgb(0xffffff);
    constexpr aqr::point pen{24, 30};

    aqr::canvas layered(device.atlas(), 1);
    layered.clear(paper);
    layered.draw_text({6, 22}, text, ink);
    const auto outer = layered.push_layer(1);
    const auto inner = layered.push_layer(1);
    layered.draw_text(pen, text, ink);
    layered.pop_layer();
    layered.pop_layer();
    REQUIRE(layered.instances().size() == 2);
    const auto recorded = layered.instances().back();
    const auto original = device.render_to_image(layered, 96, 80);
    REQUIRE(original.has_value());

    layered.set_layer_transform(outer, aqr::transform{}.scale(1.25f));

    for (const float scale : {2.f, 1.5f, 2.f}) {
        CAPTURE(scale);
        layered.set_layer_transform(inner, aqr::transform{}.scale(scale / 1.25f));
        const auto magnified = device.render_to_image(layered, 96, 80);
        REQUIRE(magnified.has_value());
        CHECK(layered.instances().back().rect == recorded.rect);
        CHECK(layered.instances().back().data == recorded.data);

        auto enlarged = text;
        enlarged.runs.front().pixel_size *= scale;
        aqr::canvas reference(device.atlas(), 1);
        reference.clear(paper);
        reference.draw_text({6, 22}, text, ink);
        reference.draw_text({pen.x * scale, pen.y * scale}, enlarged, ink);
        const auto expected = device.render_to_image(reference, 96, 80);
        REQUIRE(expected.has_value());
        CHECK(magnified->rgba == expected->rgba);
    }

    layered.set_layer_transform(outer, {});
    layered.set_layer_transform(inner, {});
    const auto restored = device.render_to_image(layered, 96, 80);
    REQUIRE(restored.has_value());
    CHECK(restored->rgba == original->rgba);
}

bool dispatch_until(const aqr::native_display& display, const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        if (!display.dispatch()) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return done();
}

TEST_CASE("gfx.popup", "[display][presentation][gfx]") {
    const auto device = test_device();
    const auto display = test_display();
    auto window = aqr::native_window::create(display, {.title = "AquariTK popup test", .app_id = "aqr.test", .size = {320, 240}});
    CHECK(window.has_value());

    if (!window) {
        return;
    }

    CHECK(dispatch_until(display, [&] { return window->configured(); }));
    auto window_surface = aqr::window_surface::create(device, *window);
    CHECK(window_surface.has_value());

    if (!window_surface) {
        return;
    }

    aqr::canvas window_frame(device.atlas(), static_cast<float>(window->scale()));
    window_frame.clear(aqr::rgb(0x336699));
    CHECK(window_surface->present(*window, window_frame) == aqr::presentation_result::presented);

    aqr::size resized;
    auto popup = aqr::native_popup::create(*window, {
                                                        .anchor = {20, 30, 0, 0},
                                                        .side = aqr::popup_side::below,
                                                        .size = {80, 24},
                                                        .grab = false,
                                                        .pointer = false,
                                                        .on_resize = [&](aqr::size size) { resized = size; },
                                                        .on_scale = {},
                                                        .on_close = {},
                                                        .on_frame = {},
                                                        .on_mouse = {},
                                                        .on_key = {},
                                                        .on_focus = {},
                                                    });
    CHECK(popup.has_value());

    if (!popup) {
        return;
    }

    CHECK(dispatch_until(display, [&] { return popup->configured(); }));
    CHECK(popup->size().width == 80);
    CHECK(popup->size().height == 24);
    CHECK(resized.width == 80);
    CHECK(popup->scale() >= 1);

    auto popup_surface = aqr::window_surface::create(device, *popup, aqr::surface_alpha::transparent);
    CHECK(popup_surface.has_value());

    if (!popup_surface) {
        return;
    }

    aqr::canvas popup_frame(device.atlas(), static_cast<float>(popup->scale()));
    popup_frame.clear(aqr::color{}.with_alpha(0));
    popup_frame.fill_rounded_rect({0, 0, 80, 24}, 4, aqr::rgb(0xffffff));
    CHECK(popup_surface->present(*popup, popup_frame) == aqr::presentation_result::presented);
    popup->set_text_input(aqr::text_input_state{.surrounding_text = "ab", .cursor = 1, .anchor = 1, .caret = {10, 10, 1, 12}});
    CHECK(display.dispatch().has_value());
    popup->set_text_input(std::nullopt);

    popup->reposition({40, 50, 0, 0}, {120, 30});
    CHECK(dispatch_until(display, [&] { return popup->size().width == 120; }));
    CHECK(resized.width == 120);
    CHECK(resized.height == 30);
    aqr::canvas larger(device.atlas(), static_cast<float>(popup->scale()));
    larger.clear(aqr::color{}.with_alpha(0));
    CHECK(popup_surface->present(*popup, larger) == aqr::presentation_result::presented);
}

TEST_CASE("gfx.canvas_transforms", "[display][gfx]") {
    const auto turned = aqr::transform{}.translate(10, 0).rotate(std::numbers::pi_v<float> / 2).scale(2);
    const aqr::point moved = turned.apply({1, 0});
    CHECK(std::abs(moved.x - 10) < 1e-5f);
    CHECK(std::abs(moved.y - 2) < 1e-5f);
    CHECK(std::abs(turned.length_scale() - 2) < 1e-5f);
    CHECK(aqr::transform{}.translate(1, 2) * aqr::transform{}.translate(3, 4) == aqr::transform{}.translate(4, 6));

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 2);
    frame.fill_rounded_rect({0, 0, 4, 4}, 0, aqr::rgb(0));
    frame.push_transform(aqr::transform{}.translate(5, 6).scale(3));
    frame.fill_rounded_rect({0, 0, 4, 4}, 0, aqr::rgb(0));
    frame.push_transform(aqr::transform{}.translate(1, 0));
    CHECK(frame.current_transform() == aqr::transform{}.translate(5, 6).scale(3).translate(1, 0));
    frame.pop_transform();
    frame.pop_transform();
    frame.fill_rounded_rect({0, 0, 4, 4}, 0, aqr::rgb(0));
    CHECK(frame.instances().size() == 3);

    if (frame.instances().size() == 3) {
        const auto& plain = frame.instances()[0];
        const auto& shown = frame.instances()[1];
        CHECK(((plain.axes == std::array{1.0f, 0.0f, 0.0f, 1.0f}) && (plain.offset == std::array{0.0f, 0.0f, 0.0f, 0.0f})));
        CHECK((shown.rect == plain.rect));
        CHECK(((shown.axes == std::array{3.0f, 0.0f, 0.0f, 3.0f}) && (shown.offset == std::array{10.0f, 12.0f, 0.0f, 0.0f})));
        CHECK((frame.instances()[2].axes == plain.axes));
    }

    frame.push_transform(aqr::transform{}.translate(10, 10).rotate(std::numbers::pi_v<float> / 4));
    frame.push_clip({-1, -1, 2, 2});
    const auto clip = frame.clip();
    CHECK((clip && std::abs(clip->x - (10 - std::numbers::sqrt2_v<float>)) < 1e-4f && std::abs(clip->width - 2 * std::numbers::sqrt2_v<float>) < 1e-4f));
    frame.pop_clip();
    frame.pop_transform();
    CHECK_ABORTS({ aqr::glyph_atlas inner;
        aqr::canvas broken(inner, 1);
        broken.push_transform({.a = std::numeric_limits<float>::infinity()}); });
}

TEST_CASE("gfx.render_transforms", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.push_transform(aqr::transform{}.translate(20, 20).rotate(std::numbers::pi_v<float> / 4));
    frame.fill_rounded_rect({-10, -10, 20, 20}, 0, aqr::rgb(0xff0000));
    frame.pop_transform();
    frame.push_transform(aqr::transform{}.translate(60, 20).scale(2));
    frame.fill_rounded_rect({-5, -5, 10, 10}, 0, aqr::rgb(0xff0000));
    frame.pop_transform();

    const auto image = device.render_to_image(frame, 80, 40);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    CHECK(near(at(*image, 20, 20), red));
    CHECK(near(at(*image, 20, 8), red));
    CHECK(near(at(*image, 29, 11), white));
    CHECK(near(at(*image, 10, 10), white));
    CHECK(near(at(*image, 68, 20), red));
    CHECK(near(at(*image, 69, 20), red));
    CHECK(near(at(*image, 70, 20), white));
}

TEST_CASE("gfx.render_paths", "[display][gfx]") {
    const auto device = test_device();
    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.fill_path(rect_path({0, 0, 10.5f, 10}), aqr::rgb(0xff0000));
    const auto ring = [](float left) { return aqr::path{}.move_to({left, 0}).line_to({left + 20, 0}).line_to({left + 20, 20}).line_to({left, 20}).close().move_to({left + 5, 5}).line_to({left + 15, 5}).line_to({left + 15, 15}).line_to({left + 5, 15}).close(); };
    frame.fill_path(ring(20), aqr::rgb(0), aqr::fill_rule::even_odd);
    frame.fill_path(ring(40), aqr::rgb(0));
    frame.stroke_path(aqr::path{}.move_to({0, 30}).line_to({60, 30}), {.width = 4}, aqr::rgb(0x0000ff));
    frame.stroke_path(aqr::path{}.move_to({0, 40}).line_to({60, 40}), {.width = 2, .dashes = {10, 10}}, aqr::rgb(0));
    frame.fill_path(rect_path({0, 50, 60, 10}), aqr::gradient::linear({0, 0}, {60, 0}, {{0, aqr::rgb(0xff0000)}, {1, aqr::rgb(0x0000ff)}}));
    frame.fill_path(rect_path({20, 62, 20, 16}), aqr::gradient::radial({30, 70}, 10, {{0, aqr::rgb(0xff0000)}, {1, aqr::rgb(0x0000ff)}}));
    frame.fill_path(aqr::path{}.move_to({0, 80}).line_to({10, 80}).line_to({0, 90}).close(), aqr::rgb(0));

    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="#00f"/></svg>)");

    if (document) {
        frame.draw_svg({20, 80, 10, 10}, *document);
        frame.draw_svg({40, 80, 10, 10}, *document, aqr::rgb(0xff0000));
    }

    const auto image = device.render_to_image(frame, 60, 100);
    CHECK(image.has_value());

    if (!image) {
        return;
    }

    constexpr pixel black = {0, 0, 0};
    constexpr pixel blue = {0, 0, 255};
    CHECK(near(at(*image, 5, 5), red));
    const pixel edge = at(*image, 10, 5);
    CHECK(edge.r == 255);
    CHECK(std::abs(edge.g - 128) <= 2);
    CHECK(near(at(*image, 11, 5), white));
    CHECK(near(at(*image, 22, 10), black));
    CHECK(near(at(*image, 30, 10), white));
    CHECK(near(at(*image, 42, 10), black));
    CHECK(near(at(*image, 50, 10), black));
    CHECK(near(at(*image, 30, 28), blue));
    CHECK(near(at(*image, 30, 31), blue));
    CHECK(near(at(*image, 30, 27), white));
    CHECK(near(at(*image, 30, 32), white));
    CHECK(near(at(*image, 5, 39), black));
    CHECK(near(at(*image, 15, 39), white));
    CHECK(near(at(*image, 25, 40), black));
    const pixel middle = at(*image, 30, 55);
    CHECK(std::abs(middle.r - 125) <= 3);
    CHECK(middle.g == 0);
    CHECK(std::abs(middle.b - 130) <= 3);
    const pixel center = at(*image, 30, 70);
    CHECK(center.r > 230);
    CHECK(center.b < 25);
    CHECK(near(at(*image, 39, 63), blue));
    CHECK(std::abs(at(*image, 4, 85).r - 128) <= 3);
    CHECK(near(at(*image, 2, 85), black));
    CHECK(near(at(*image, 6, 85), white));

    if (document) {
        CHECK(near(at(*image, 25, 85), blue));
        CHECK(near(at(*image, 45, 85), red));
        CHECK(near(at(*image, 35, 85), white));
    }
}

aqr::shm_frame gfx_external_frame(int width, int height, aqr::pixel_format format, std::function<std::array<std::uint8_t, 4>(int, int)> bytes_at, int* released = nullptr) {
    auto pixels = std::make_shared<std::vector<std::byte>>();
    const std::size_t stride = static_cast<std::size_t>(width) * 4 + 8;
    pixels->resize(stride * static_cast<std::size_t>(height), std::byte{0x5a});

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto value = bytes_at(x, y);
            std::ranges::transform(value, pixels->begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4), [](std::uint8_t byte) { return std::byte{byte}; });
        }
    }

    return {
        .width = width,
        .height = height,
        .stride = stride,
        .format = format,
        .pixels = *pixels,
        .release = [pixels, released] {
            if (released) {
                ++*released;
            }
        },
    };
}

aqr::shm_frame gfx_solid_external(int width, int height, aqr::pixel_format format, std::array<std::uint8_t, 4> bytes, int* released = nullptr) {
    return gfx_external_frame(width, height, format, [bytes](int, int) { return bytes; }, released);
}

TEST_CASE("gfx.canvas_externals", "[gfx]") {
    aqr::glyph_atlas atlas;
    const aqr::external_image shown;
    aqr::canvas frame(atlas, 2);
    frame.draw_external({0, 0, 10, 10}, shown);
    CHECK(frame.instances().empty());

    shown.update(gfx_solid_external(4, 2, aqr::pixel_format::bgra8_premultiplied, {0, 0, 255, 255}));
    CHECK(shown.width() == 4);
    CHECK(shown.height() == 2);
    frame.draw_external({0, 0, 10, 10}, shown, {.source = aqr::rect{2, 0, 2, 2}});
    frame.draw_external({10, 0, 10, 10}, shown);
    REQUIRE(frame.instances().size() == 2);
    REQUIRE(frame.externals().size() == 1);
    CHECK(frame.images().empty());
    const auto& first = frame.instances()[0];
    CHECK(first.shape[2] == aqr::detail::kind_image);
    CHECK((static_cast<unsigned>(first.shape[1]) & aqr::detail::image_external) != 0);
    CHECK(first.shape[3] == 0);
    CHECK(first.data == std::array<float, 4>{0.5f, 0, 0.5f, 1});
    CHECK(first.rect == std::array<float, 4>{0, 0, 20, 20});

    CHECK_ABORTS(frame.draw_external({0, 0, 10, 10}, shown, {.source = aqr::rect{2, 0, 4, 2}}));
    CHECK_ABORTS(shown.update(aqr::shm_frame{.width = 2, .height = 2}));
    CHECK_ABORTS(shown.update(aqr::shm_frame{.width = 2, .height = 1, .stride = 4, .pixels = std::span<const std::byte>{}}));
}

TEST_CASE("gfx.render_externals", "[display][gfx]") {
    const auto device = test_device();
    const aqr::external_image rgba;
    const aqr::external_image bgra;
    const aqr::external_image bgrx;
    const aqr::external_image halves;
    rgba.update(gfx_solid_external(2, 2, aqr::pixel_format::rgba8_premultiplied, {255, 0, 0, 255}));
    bgra.update(gfx_solid_external(2, 2, aqr::pixel_format::bgra8_premultiplied, {128, 0, 0, 128}));
    bgrx.update(gfx_solid_external(2, 2, aqr::pixel_format::bgrx8, {0, 255, 0, 0}));
    halves.update(gfx_external_frame(2, 1, aqr::pixel_format::bgra8_premultiplied, [](int x, int) { return x == 0 ? std::array<std::uint8_t, 4>{0, 0, 0, 255} : std::array<std::uint8_t, 4>{255, 255, 255, 255}; }));

    aqr::canvas frame(device.atlas(), 1);
    frame.clear(aqr::rgb(0xffffff));
    frame.draw_external({0, 0, 20, 20}, rgba, {.corner_radius = 10});
    frame.draw_external({20, 0, 20, 20}, bgra);
    frame.draw_external({40, 0, 20, 20}, bgrx);
    frame.draw_external({0, 20, 20, 10}, halves, {.sampling = aqr::image_sampling::nearest});
    frame.push_opacity(0.5f);
    frame.draw_external({20, 20, 20, 10}, rgba);
    frame.pop_opacity();

    const auto image = device.render_to_image(frame, 60, 40);
    REQUIRE(image.has_value());
    CHECK(near(at(*image, 10, 10), red));
    CHECK(near(at(*image, 0, 0), white));
    CHECK(near(at(*image, 30, 10), {127, 127, 255}));
    CHECK(near(at(*image, 50, 10), {0, 255, 0}));
    CHECK(near(at(*image, 9, 25), {0, 0, 0}));
    CHECK(near(at(*image, 10, 25), white));
    CHECK(near(at(*image, 30, 25), {255, 127, 127}));
}

TEST_CASE("gfx.external_updates", "[display][gfx]") {
    const auto device = test_device();
    const aqr::external_image shown;
    int released = 0;
    shown.update(gfx_solid_external(4, 4, aqr::pixel_format::bgra8_premultiplied, {0, 0, 255, 255}, &released));

    auto first = std::make_optional<aqr::canvas>(device.atlas(), 1);
    first->draw_external({0, 0, 4, 4}, shown, {.sampling = aqr::image_sampling::nearest});
    const auto before = device.render_to_image(*first, 4, 4);
    REQUIRE(before.has_value());
    CHECK(near(at(*before, 3, 3), red));

    auto next = gfx_external_frame(4, 4, aqr::pixel_format::bgra8_premultiplied, [](int x, int) { return x < 2 ? std::array<std::uint8_t, 4>{255, 0, 0, 255} : std::array<std::uint8_t, 4>{0, 0, 255, 255}; });
    next.damage = {{0, 0, 2, 4}, {-5, -5, 2, 2}};
    shown.update(std::move(next));
    CHECK(released == 0);

    aqr::canvas second(device.atlas(), 1);
    second.draw_external({0, 0, 4, 4}, shown, {.sampling = aqr::image_sampling::nearest});
    const auto after = device.render_to_image(second, 4, 4);
    REQUIRE(after.has_value());
    CHECK(near(at(*after, 0, 0), {0, 0, 255}));
    CHECK(near(at(*after, 3, 3), red));

    const auto kept = device.render_to_image(*first, 4, 4);
    REQUIRE(kept.has_value());
    CHECK(near(at(*kept, 0, 0), red));
    CHECK(released == 0);

    first.reset();
    CHECK(released == 1);
}

TEST_CASE("gfx.external_damage_uploads_regions", "[display][vulkan][gfx]") {
    const auto device = test_device(aqr::graphics_backend::vulkan);
    const aqr::external_image shown;
    shown.update(gfx_solid_external(4, 4, aqr::pixel_format::rgba8_premultiplied, {255, 0, 0, 255}));
    aqr::canvas first(device.atlas(), 1);
    first.draw_external({0, 0, 4, 4}, shown, {.sampling = aqr::image_sampling::nearest});
    REQUIRE(device.render_to_image(first, 4, 4).has_value());

    auto next = gfx_solid_external(4, 4, aqr::pixel_format::rgba8_premultiplied, {0, 0, 255, 255});
    next.damage = {{0, 0, 1, 1}};
    shown.update(std::move(next));
    aqr::canvas second(device.atlas(), 1);
    second.draw_external({0, 0, 4, 4}, shown, {.sampling = aqr::image_sampling::nearest});
    const auto image = device.render_to_image(second, 4, 4);
    REQUIRE(image.has_value());
    CHECK(near(at(*image, 0, 0), {0, 0, 255}));
    CHECK(near(at(*image, 3, 3), red));
}

TEST_CASE("gfx.external_texture_reuse", "[display][vulkan][gfx]") {
    const auto device = test_device(aqr::graphics_backend::vulkan);
    const aqr::canvas empty(device.atlas(), 1);
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    const std::size_t before = aqr::detail::texture_count(device);
    int released = 0;
    {
        const aqr::external_image shown;

        for (int index = 0; index < 20; ++index) {
            shown.update(gfx_solid_external(8, 8, aqr::pixel_format::bgra8_premultiplied, {0, 0, static_cast<std::uint8_t>(index * 10), 255}, &released));
            aqr::canvas frame(device.atlas(), 1);
            frame.draw_external({0, 0, 8, 8}, shown);
            CHECK(device.render_to_image(frame, 8, 8).has_value());
            CHECK(aqr::detail::texture_count(device) == before + 1);
        }

        CHECK(released == 19);
    }
    CHECK(released == 20);
    CHECK(device.render_to_image(empty, 1, 1).has_value());
    CHECK(aqr::detail::texture_count(device) == before);
}
