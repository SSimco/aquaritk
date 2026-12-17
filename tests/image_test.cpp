#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.image;
import std;
import aqr.core;

std::vector<std::byte> read_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::byte> bytes;

    for (auto it = std::istreambuf_iterator<char>(file); it != std::istreambuf_iterator<char>(); ++it) {
        bytes.push_back(static_cast<std::byte>(*it));
    }

    return bytes;
}

std::array<int, 4> pixel_at(const aqr::image& image, int x, int y) {
    const auto rgba = image.rgba().subspan((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width()) + static_cast<std::size_t>(x)) * 4, 4);
    return {rgba[0], rgba[1], rgba[2], rgba[3]};
}

TEST_CASE("image.pixels") {
    const aqr::image empty;
    CHECK((empty.empty() && empty.width() == 0 && empty.rgba().empty()));

    const auto straight = aqr::image::from_rgba(2, 1, {255, 255, 255, 255, 200, 100, 50, 128});
    CHECK((!straight.empty() && straight.width() == 2 && straight.height() == 1));
    CHECK((pixel_at(straight, 0, 0) == std::array{255, 255, 255, 255}));
    CHECK((pixel_at(straight, 1, 0) == std::array{100, 50, 25, 128}));

    const auto premultiplied = aqr::image::from_premultiplied_rgba(1, 1, {10, 20, 30, 40});
    CHECK((pixel_at(premultiplied, 0, 0) == std::array{10, 20, 30, 40}));

    const auto doubled = straight.with_scale(2);
    CHECK(doubled.state() == straight.state());
    CHECK(doubled.size().width == 1);
    CHECK(doubled.size().height == 0.5f);
    CHECK(straight.scale() == 1);

    CHECK_ABORTS(std::ignore = aqr::image::from_rgba(2, 2, {0, 0, 0, 0}));
    CHECK_ABORTS(std::ignore = aqr::image::from_rgba(0, 1, {}));
    CHECK_ABORTS(std::ignore = aqr::image::from_rgba(1, 1, {0, 0, 0, 0}).with_scale(0));
}

TEST_CASE("image.png") {
    if constexpr (!AQR_WITH_PNG) {
        const auto skipped = aqr::load_image("rgba.png");
        CHECK((!skipped && skipped.error().contains("without PNG support")));
        return;
    }

    const auto rgba = aqr::load_image("rgba.png");
    CHECK(rgba.has_value());

    if (rgba) {
        CHECK(rgba->width() == 2);
        CHECK(rgba->height() == 1);
        CHECK((pixel_at(*rgba, 0, 0) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*rgba, 1, 0) == std::array{0, 0, 128, 128}));
    }

    const auto gray = aqr::load_image("gray.png");
    CHECK(gray.has_value());

    if (gray) {
        CHECK(gray->width() == 1);
        CHECK(gray->height() == 2);
        CHECK((pixel_at(*gray, 0, 0) == std::array{0, 0, 0, 255}));
        CHECK((pixel_at(*gray, 0, 1) == std::array{255, 255, 255, 255}));
    }

    const auto bytes = read_bytes("rgba.png");
    const auto truncated = aqr::decode_image(std::span(bytes).first(bytes.size() / 2));
    CHECK(!truncated.has_value());
}

TEST_CASE("image.png_encoding") {
    const auto source = aqr::image::from_rgba(2, 1, {255, 0, 0, 255, 0, 0, 255, 128});
    const auto encoded = aqr::encode_png(source);
    CHECK_ABORTS(std::ignore = aqr::encode_png({}));

    if constexpr (!AQR_WITH_PNG) {
        CHECK((!encoded && encoded.error().contains("without PNG support")));
        CHECK(!std::ranges::contains(aqr::decodable_mime_types(), "image/png"));
        return;
    }

    CHECK(std::ranges::contains(aqr::decodable_mime_types(), "image/png"));
    CHECK(encoded.has_value());

    if (!encoded) {
        return;
    }

    const auto decoded = aqr::decode_image(*encoded);
    CHECK((decoded && decoded->width() == 2 && decoded->height() == 1));

    if (decoded) {
        CHECK((pixel_at(*decoded, 0, 0) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*decoded, 1, 0) == std::array{0, 0, 128, 128}));
    }
}

TEST_CASE("image.jpeg") {
    if constexpr (!AQR_WITH_JPEG) {
        const auto skipped = aqr::load_image("blue.jpg");
        CHECK((!skipped && skipped.error().contains("without JPEG support")));
        return;
    }

    const auto blue = aqr::load_image("blue.jpg");
    CHECK(blue.has_value());

    if (blue) {
        CHECK(blue->width() == 8);
        CHECK(blue->height() == 8);
        const auto found = pixel_at(*blue, 3, 4);
        CHECK(found[0] <= 4);
        CHECK(found[1] <= 4);
        CHECK(found[2] >= 250);
        CHECK(found[3] == 255);
    }

    // The file stores red beside blue; EXIF orientation 6 requires red above blue.
    const auto turned = aqr::load_image("turned.jpg");
    CHECK(turned.has_value());

    if (turned) {
        CHECK(turned->width() == 8);
        CHECK(turned->height() == 16);
        const auto top = pixel_at(*turned, 4, 2);
        const auto bottom = pixel_at(*turned, 4, 13);
        CHECK(top[0] >= 240);
        CHECK(top[2] <= 16);
        CHECK(bottom[2] >= 240);
        CHECK(bottom[0] <= 16);
    }

    const auto bytes = read_bytes("blue.jpg");
    const auto header_only = aqr::decode_image(std::span(bytes).first(20));
    CHECK(!header_only.has_value());
}

constexpr std::string_view half_red = R"(<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10">
    <rect width="10" height="10" fill="#ff0000"/>
</svg>)";

TEST_CASE("image.svg") {
    if constexpr (!AQR_WITH_SVG) {
        const auto skipped = aqr::svg_document::parse(half_red);
        CHECK((!skipped && skipped.error().contains("without SVG support")));
        return;
    }

    const auto document = aqr::svg_document::parse(half_red);
    CHECK(document.has_value());

    if (!document) {
        return;
    }

    CHECK(!document->empty());
    CHECK(document->size().width == 20);
    CHECK(document->size().height == 10);

    const auto exact = document->rasterize(20, 10);
    CHECK(exact.has_value());

    if (exact) {
        CHECK((pixel_at(*exact, 5, 5) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*exact, 15, 5) == std::array{0, 0, 0, 0}));
    }

    const auto doubled = document->rasterize(40, 20);
    CHECK((doubled && (pixel_at(*doubled, 18, 10) == std::array{255, 0, 0, 255}) && pixel_at(*doubled, 22, 10)[3] == 0));

    const auto again = document->rasterize(20, 10);
    CHECK((exact && again && again->state() == exact->state()));

    for (int width = 1; width <= 4; ++width) {
        std::ignore = document->rasterize(width, 1);
    }

    const auto evicted = document->rasterize(20, 10);
    CHECK((exact && evicted && evicted->state() != exact->state()));

    const auto shapes = document->shapes();
    CHECK(shapes.size() == 1);
    CHECK(shapes[0].fill);
    CHECK(!shapes[0].stroke);
    CHECK(shapes[0].rule == aqr::fill_rule::nonzero);

    if (shapes.size() == 1 && shapes[0].fill) {
        CHECK(std::get<aqr::color>(*shapes[0].fill) == aqr::rgb(0xff0000));
        CHECK(shapes[0].outline.verbs().front() == aqr::path_verb::move);
        CHECK(shapes[0].outline.verbs().back() == aqr::path_verb::close);
    }

    const auto quarters = aqr::svg_document::parse(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">
        <linearGradient id="split" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="10">
            <stop offset="0" stop-color="#ff0000"/><stop offset="0.5" stop-color="#ff0000"/>
            <stop offset="0.5" stop-color="#0000ff"/><stop offset="1" stop-color="#0000ff"/>
        </linearGradient>
        <rect width="5" height="10" fill="url(#split)"/>
    </svg>)svg");
    REQUIRE(quarters.has_value());

    for (const auto& [width, height] : {std::pair{10, 40}, std::pair{40, 10}, std::pair{20, 20}}) {
        const auto stretched = quarters->rasterize(width, height);
        REQUIRE(stretched.has_value());
        CHECK((pixel_at(*stretched, width / 4, height / 4) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*stretched, width / 4, height * 3 / 4) == std::array{0, 0, 255, 255}));
        CHECK((pixel_at(*stretched, width / 4, height - 1) == std::array{0, 0, 255, 255}));
        CHECK(pixel_at(*stretched, width * 3 / 4, height / 2)[3] == 0);
    }

    const auto painted = aqr::svg_document::parse(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">
        <defs><linearGradient id="fade" x1="0%" x2="100%" spreadMethod="repeat"><stop offset="0" stop-color="#f00"/><stop offset="1" stop-color="#00f"/></linearGradient></defs>
        <rect width="10" height="10" fill="url(#fade)" fill-rule="evenodd" stroke="#00f" stroke-width="2" stroke-dasharray="1 2" stroke-linecap="round" stroke-linejoin="bevel" opacity="0.5"/>
        <rect width="10" height="10" fill="none" stroke="none"/>
        <rect width="10" height="10" display="none"/>
    </svg>)svg");
    CHECK((painted && painted->shapes().size() == 1));

    if (painted && painted->shapes().size() == 1) {
        const aqr::svg_shape& shape = painted->shapes()[0];
        const auto* fade = shape.fill ? std::get_if<aqr::gradient>(&*shape.fill) : nullptr;
        CHECK((fade && fade->shape == aqr::gradient_shape::linear && fade->spread == aqr::gradient_spread::repeat && fade->stops.size() == 2));

        if (fade) {
            const aqr::point middle = fade->placement.apply({0.5f, 0});
            CHECK(std::abs(middle.x - 5) < 1e-3f);
            CHECK(fade->stops[1].fill == aqr::color{0, 0, 1, 0.5f});
        }

        CHECK((shape.rule == aqr::fill_rule::even_odd && shape.stroke && std::get<aqr::color>(*shape.stroke) == aqr::color{0, 0, 1, 0.5f}));
        const aqr::stroke_style& line = shape.stroke_style;
        CHECK(line.width == 2);
        CHECK(line.cap == aqr::line_cap::round);
        CHECK(line.join == aqr::line_join::bevel);
        CHECK(std::ranges::equal(line.dashes, std::array{1.0f, 2.0f}));
    }

    CHECK(aqr::svg_document{}.shapes().empty());

    const auto viewbox = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 16"/>)");
    CHECK((viewbox && viewbox->size().width == 24 && viewbox->size().height == 16));

    CHECK(!aqr::svg_document::parse("not svg").has_value());
    CHECK(!aqr::svg_document::parse("").has_value());
    CHECK(!aqr::load_svg("missing.svg").has_value());
    CHECK(!aqr::svg_document{}.rasterize(1, 1).has_value());
    CHECK_ABORTS(std::ignore = document->rasterize(0, 1));
}

TEST_CASE("image.errors") {
    const auto missing = aqr::load_image("missing.png");
    CHECK((!missing && missing.error().contains("missing.png")));

    const std::array<std::byte, 4> unknown{std::byte{'G'}, std::byte{'I'}, std::byte{'F'}, std::byte{'8'}};
    const auto unrecognized = aqr::decode_image(unknown);
    CHECK((!unrecognized && unrecognized.error().contains("isn't a PNG, JPEG, WebP or GIF")));
    CHECK(!aqr::decode_image({}).has_value());
}

std::vector<std::byte> image_bytes_of(std::initializer_list<unsigned> values) {
    std::vector<std::byte> bytes;

    for (const unsigned value : values) {
        bytes.push_back(static_cast<std::byte>(value));
    }

    return bytes;
}

TEST_CASE("image.exif_orientation") {
    const auto big = image_bytes_of({0xff, 0xd8, 0xff, 0xe0, 0x00, 0x04, 0x00, 0x00, 0xff, 0xe1, 0x00, 0x1e, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0x00, 0x2a, 0x00, 0x00, 0x00, 0x08, 0x00, 0x01, 0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x00, 0xff, 0xda});
    CHECK(aqr::detail::jpeg_orientation(big) == 6);
    const auto little = image_bytes_of({0xff, 0xd8, 0xff, 0xe1, 0x00, 0x1e, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00, 0x01, 0x00, 0x12, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00});
    CHECK(aqr::detail::jpeg_orientation(little) == 8);
    CHECK(aqr::detail::jpeg_orientation(image_bytes_of({0xff, 0xd8, 0xff, 0xda})) == 1);
    CHECK(aqr::detail::jpeg_orientation(std::span(big).first(30)) == 1);

    std::vector<std::uint8_t> pixels;

    for (std::uint8_t index = 0; index < 6; ++index) {
        pixels.insert(pixels.end(), {index, 0, 0, 255});
    }

    const auto reds = [](const std::vector<std::uint8_t>& rgba) {
        std::vector<int> found;

        for (std::size_t index = 0; index < rgba.size(); index += 4) {
            found.push_back(rgba[index]);
        }

        return found;
    };
    int width = 3;
    int height = 2;
    const auto turned = aqr::detail::apply_orientation(pixels, width, height, 6);
    CHECK(width == 2);
    CHECK(height == 3);
    CHECK(reds(turned) == std::vector{3, 0, 4, 1, 5, 2});
    width = 3;
    height = 2;
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 8)) == std::vector{2, 5, 1, 4, 0, 3});
    width = 3;
    height = 2;
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 2)) == std::vector{2, 1, 0, 5, 4, 3});
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 3)) == std::vector{5, 4, 3, 2, 1, 0});
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 5)) == std::vector{0, 3, 1, 4, 2, 5});
    width = 3;
    height = 2;
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 7)) == std::vector{5, 2, 4, 1, 3, 0});
    width = 3;
    height = 2;
    CHECK(reds(aqr::detail::apply_orientation(pixels, width, height, 1)) == std::vector{0, 1, 2, 3, 4, 5});
}

TEST_CASE("image.webp") {
    if constexpr (!AQR_WITH_WEBP) {
        const auto skipped = aqr::load_image("rgba.webp");
        CHECK((!skipped && skipped.error().contains("without WebP support")));
        CHECK(!std::ranges::contains(aqr::decodable_mime_types(), "image/webp"));
        return;
    }

    CHECK(std::ranges::contains(aqr::decodable_mime_types(), "image/webp"));
    const auto rgba = aqr::load_image("rgba.webp");
    CHECK((rgba && rgba->width() == 2 && rgba->height() == 1));

    if (rgba) {
        CHECK((pixel_at(*rgba, 0, 0) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*rgba, 1, 0) == std::array{0, 0, 128, 128}));
    }

    const auto animated = aqr::load_image("animated.webp");
    CHECK((animated && animated->width() == 2 && animated->height() == 1));

    if (animated) {
        CHECK((pixel_at(*animated, 0, 0) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*animated, 1, 0) == std::array{0, 0, 128, 128}));
    }

    const auto bytes = read_bytes("rgba.webp");
    CHECK(!aqr::decode_image(std::span(bytes).first(bytes.size() / 2)).has_value());
}

TEST_CASE("image.gif") {
    if constexpr (!AQR_WITH_GIF) {
        const auto skipped = aqr::load_image("animated.gif");
        CHECK((!skipped && skipped.error().contains("without GIF support")));
        CHECK(!std::ranges::contains(aqr::decodable_mime_types(), "image/gif"));
        return;
    }

    CHECK(std::ranges::contains(aqr::decodable_mime_types(), "image/gif"));
    const auto animated = aqr::load_image("animated.gif");
    CHECK((animated && animated->width() == 3 && animated->height() == 2));

    if (animated) {
        CHECK((pixel_at(*animated, 0, 0) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*animated, 1, 1) == std::array{255, 0, 0, 255}));
        CHECK((pixel_at(*animated, 2, 1) == std::array{0, 0, 0, 0}));
    }

    const auto interlaced = aqr::load_image("interlaced.gif");
    CHECK((interlaced && interlaced->width() == 16 && interlaced->height() == 20));

    if (interlaced) {
        bool rows_in_place = true;

        for (int row = 0; row < 20; ++row) {
            rows_in_place = rows_in_place && pixel_at(*interlaced, 5, row) == std::array{row * 12, 0, 0, 255};
        }

        CHECK(rows_in_place);
    }

    const auto bytes = read_bytes("interlaced.gif");
    CHECK(!aqr::decode_image(std::span(bytes).first(bytes.size() / 2)).has_value());
}

TEST_CASE("image.animated_image") {
    using namespace std::chrono_literals;
    const auto red = aqr::image::from_rgba(2, 1, {255, 0, 0, 255, 255, 0, 0, 255});
    const auto green = aqr::image::from_rgba(2, 1, {0, 255, 0, 255, 0, 255, 0, 255});
    const aqr::animated_image empty;
    CHECK(empty.empty());
    CHECK(empty.frames().empty());
    CHECK(empty.size().width == 0);

    const auto clip = aqr::animated_image::from_frames({{red, 100ms}, {green, 50ms}}, 3);
    CHECK(!clip.empty());
    CHECK(clip.frames().size() == 2);
    CHECK(clip.plays() == 3);
    CHECK(clip.width() == 2);
    CHECK(clip.height() == 1);
    CHECK(clip.frames()[1].picture.state() == green.state());
    CHECK(aqr::animated_image::from_frames({{red, 0ms}}).plays() == 0);

    CHECK_ABORTS(std::ignore = aqr::animated_image::from_frames({}));
    CHECK_ABORTS(std::ignore = aqr::animated_image::from_frames({{red, 100ms}, {green, 0ms}}));
    CHECK_ABORTS(std::ignore = aqr::animated_image::from_frames({{red, 100ms}, {green.with_scale(2), 100ms}}));
    CHECK_ABORTS(std::ignore = aqr::animated_image::from_frames({{red, 100ms}, {aqr::image::from_rgba(1, 1, {0, 0, 0, 255}), 100ms}}));
    CHECK_ABORTS(std::ignore = aqr::animated_image::from_frames({{red, 100ms}}, -1));

    CHECK(aqr::detail::frame_duration(0ms) == 100ms);
    CHECK(aqr::detail::frame_duration(10ms) == 100ms);
    CHECK(aqr::detail::frame_duration(20ms) == 20ms);

    if constexpr (AQR_WITH_PNG) {
        const auto still = aqr::load_animation("rgba.png");
        CHECK((still && still->frames().size() == 1 && still->plays() == 1));
    }
}

TEST_CASE("image.gif_animation") {
    if constexpr (!AQR_WITH_GIF) {
        const auto skipped = aqr::load_animation("animated.gif");
        CHECK((!skipped && skipped.error().contains("without GIF support")));
        return;
    }

    using namespace std::chrono_literals;
    const auto looping = aqr::load_animation("animated.gif");
    REQUIRE(looping);
    REQUIRE(looping->frames().size() == 2);
    CHECK(looping->plays() == 0);
    CHECK(looping->frames()[0].duration == 100ms);
    CHECK(looping->frames()[1].duration == 200ms);
    CHECK((pixel_at(looping->frames()[0].picture, 2, 1) == std::array{0, 0, 0, 0}));
    CHECK((pixel_at(looping->frames()[1].picture, 2, 1) == std::array{0, 0, 255, 255}));

    const auto disposal = aqr::load_animation("disposal.gif");
    REQUIRE(disposal);
    REQUIRE(disposal->frames().size() == 4);
    CHECK(disposal->plays() == 3);
    const auto colors = [&](std::size_t index) {
        const auto& shown = disposal->frames()[index].picture;
        return std::array{pixel_at(shown, 0, 0), pixel_at(shown, 1, 0), pixel_at(shown, 2, 0)};
    };
    constexpr std::array red{255, 0, 0, 255};
    constexpr std::array green{0, 255, 0, 255};
    constexpr std::array blue{0, 0, 255, 255};
    constexpr std::array clear{0, 0, 0, 0};
    CHECK(colors(0) == std::array{red, red, red});
    CHECK(colors(1) == std::array{red, green, red});
    CHECK(colors(2) == std::array{red, red, blue});
    CHECK(colors(3) == std::array{red, red, clear});
    CHECK(disposal->frames()[0].duration == 50ms);
    CHECK(disposal->frames()[1].duration == 100ms);
    CHECK(disposal->frames()[2].duration == 20ms);
    CHECK(disposal->frames()[3].duration == 100ms);

    const auto first = aqr::load_image("disposal.gif");
    CHECK((first && pixel_at(*first, 2, 0) == red));

    const auto reduced = aqr::load_animation("disposal.gif", {.source_size = {1, 0}});
    REQUIRE(reduced);
    CHECK(reduced->width() == 1);
    CHECK(std::ranges::all_of(reduced->frames(), [](const aqr::animation_frame& frame) { return frame.picture.width() == 1; }));

    const auto bytes = read_bytes("disposal.gif");
    CHECK(!aqr::decode_animation(std::span(bytes).first(bytes.size() - 12)).has_value());
}

TEST_CASE("image.webp_animation") {
    if constexpr (!AQR_WITH_WEBP) {
        const auto skipped = aqr::load_animation("animated.webp");
        CHECK((!skipped && skipped.error().contains("without WebP support")));
        return;
    }

    using namespace std::chrono_literals;
    const auto animated = aqr::load_animation("animated.webp");
    REQUIRE(animated);
    REQUIRE(animated->frames().size() == 2);
    CHECK(animated->plays() == 0);
    CHECK(animated->frames()[0].duration == 100ms);
    CHECK(animated->frames()[1].duration == 200ms);
    CHECK((pixel_at(animated->frames()[0].picture, 1, 0) == std::array{0, 0, 128, 128}));
    CHECK((pixel_at(animated->frames()[1].picture, 1, 0) == std::array{0, 255, 0, 255}));

    const auto still = aqr::load_animation("rgba.webp");
    CHECK((still && still->frames().size() == 1));
}

TEST_CASE("image.reduced_decoding") {
    using aqr::detail::covering_size;
    using size = aqr::detail::pixel_size;
    CHECK(covering_size({100, 50}, {20, 20}) == size{40, 20});
    CHECK(covering_size({100, 50}, {50, 0}) == size{50, 25});
    CHECK(covering_size({100, 50}, {0, 10}) == size{20, 10});
    CHECK(!covering_size({100, 50}, {}));
    CHECK(!covering_size({100, 50}, {200, 0}));
    CHECK(!covering_size({3, 1}, {1, 1}));

    const auto reds = aqr::image::from_premultiplied_rgba(3, 1, {0, 0, 0, 255, 90, 0, 0, 255, 180, 0, 0, 255});
    const auto halved = aqr::detail::reduce_image(reds, {2, 1});
    CHECK(halved.width() == 2);
    CHECK(halved.height() == 1);
    CHECK(((pixel_at(halved, 0, 0) == std::array{30, 0, 0, 255}) && (pixel_at(halved, 1, 0) == std::array{150, 0, 0, 255})));
    const auto edge = aqr::image::from_premultiplied_rgba(2, 1, {200, 0, 0, 200, 0, 0, 0, 0}).with_scale(2);
    const auto merged = aqr::detail::reduce_image(edge, {1, 1});
    CHECK(((pixel_at(merged, 0, 0) == std::array{100, 0, 0, 100}) && merged.scale() == 2));
    CHECK_ABORTS(std::ignore = aqr::detail::reduce_image(reds, {4, 1}));

    if constexpr (AQR_WITH_PNG) {
        const auto gray = aqr::load_image("gray.png", {.source_size = {0, 1}});
        CHECK((gray && gray->width() == 1 && gray->height() == 1));

        if (gray) {
            const auto mixed = pixel_at(*gray, 0, 0);
            CHECK(mixed[0] >= 127);
            CHECK(mixed[0] <= 128);
            CHECK(mixed[3] == 255);
        }
    }

    if constexpr (AQR_WITH_JPEG) {
        const auto blue = aqr::load_image("blue.jpg", {.source_size = {3, 3}});
        CHECK((blue && blue->width() == 3 && blue->height() == 3));

        if (blue) {
            const auto found = pixel_at(*blue, 1, 1);
            CHECK(found[2] >= 240);
            CHECK(found[0] <= 16);
        }

        const auto turned = aqr::load_image("turned.jpg", {.source_size = {4, 0}});
        CHECK((turned && turned->width() == 4 && turned->height() == 8));

        if (turned) {
            const auto top = pixel_at(*turned, 2, 1);
            const auto bottom = pixel_at(*turned, 2, 6);
            CHECK(top[0] >= 240);
            CHECK(top[2] <= 16);
            CHECK(bottom[2] >= 240);
            CHECK(bottom[0] <= 16);
        }

        const auto larger = aqr::load_image("blue.jpg", {.source_size = {64, 64}});
        CHECK((larger && larger->width() == 8));
    }
}

template <class T>
bool finish(const aqr::loading<T>& load) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (!load() && std::chrono::steady_clock::now() < until) {
        aqr::detail::run_posted();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return load().has_value();
}

TEST_CASE("image.async_loading") {
    const auto missing = aqr::load_image_async("missing.png");
    CHECK(!missing());
    CHECK(missing.value_or_empty().empty());
    CHECK((finish(missing) && !*missing() && missing.value_or_empty().empty()));

    const auto missing_svg = aqr::load_svg_async("missing.svg");
    CHECK(finish(missing_svg));
    CHECK(!*missing_svg());

    if constexpr (!AQR_WITH_PNG) {
        return;
    }

    const auto first = aqr::load_image_async("rgba.png");
    const auto shared = aqr::load_image_async("rgba.png");
    const auto reduced = aqr::load_image_async("rgba.png", {.source_size = {1, 0}});
    CHECK(first == shared);
    CHECK(first != reduced);
    CHECK((finish(first) && *first() && (*first())->width() == 2));
    CHECK(shared());
    CHECK(first.value_or_empty().state() == shared.value_or_empty().state());
    CHECK(finish(reduced));
    CHECK(reduced.value_or_empty().width() == 1);

    CHECK(aqr::load_image_async("rgba.png") == first);

    const auto animation = aqr::load_animation_async("rgba.png");
    CHECK(finish(animation));
    CHECK(animation.value_or_empty().frames().size() == 1);
}
