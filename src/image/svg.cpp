module;

#if AQR_WITH_SVG
#include <nanosvg.h>
#include <nanosvgrast.h>
#endif

module aqr.image;

import std;

namespace aqr {

namespace detail {

constexpr std::size_t kept_rasterizations = 4;

struct svg_state {
#if AQR_WITH_SVG
    explicit svg_state(NSVGimage* parsed) : parsed(parsed) {}
    svg_state(const svg_state&) = delete;
    svg_state& operator=(const svg_state&) = delete;
    ~svg_state() { nsvgDelete(parsed); }

    NSVGimage* parsed;
#endif
    std::vector<svg_shape> shapes;
    std::mutex lock;
    std::vector<image> recent;
};

#if AQR_WITH_SVG

// nanosvg packs colors as ABGR, with straight alpha.
color unpack(unsigned int packed, float opacity) {
    const auto channel = [&](int shift) { return static_cast<float>((packed >> shift) & 0xffu) / 255.0f; };
    return {channel(0), channel(8), channel(16), channel(24) * opacity};
}

std::optional<brush> convert(const NSVGpaint& paint, float opacity) {
    if (paint.type == NSVG_PAINT_COLOR) {
        return unpack(paint.color, opacity);
    }

    if (paint.type != NSVG_PAINT_LINEAR_GRADIENT && paint.type != NSVG_PAINT_RADIAL_GRADIENT) {
        return std::nullopt;
    }

    const NSVGgradient& source = *paint.gradient;

    if (source.nstops < 1) {
        return std::nullopt;
    }

    gradient made;
    made.shape = paint.type == NSVG_PAINT_RADIAL_GRADIENT ? gradient_shape::radial : gradient_shape::linear;
    made.spread = source.spread == NSVG_SPREAD_REFLECT ? gradient_spread::reflect : source.spread == NSVG_SPREAD_REPEAT ? gradient_spread::repeat
                                                                                                                        : gradient_spread::pad;
    // NanoSVG's unit gradients run along the y-axis.
    const float* unit = source.xform;
    const transform placement = transform{.a = unit[0], .b = unit[1], .c = unit[2], .d = unit[3], .e = unit[4], .f = unit[5]}.inverse().value_or(transform{.a = 0, .d = 0});
    made.placement = made.shape == gradient_shape::linear ? placement * transform{.a = 0, .b = 1, .c = 1, .d = 0} : placement;

    for (int index = 0; index < source.nstops; ++index) {
        made.stops.push_back({.offset = source.stops[index].offset, .fill = unpack(source.stops[index].color, opacity)});
    }

    return made;
}

std::optional<path> convert(const NSVGpath* first) {
    path made;

    for (const NSVGpath* part = first; part; part = part->next) {
        if (part->npts < 1) {
            continue;
        }

        const std::span<const float> numbers(part->pts, static_cast<std::size_t>(part->npts) * 2);

        if (!std::ranges::all_of(numbers, [](float value) { return std::isfinite(value); })) {
            return std::nullopt;
        }

        const auto at = [&](int index) { return point{numbers[static_cast<std::size_t>(index) * 2], numbers[static_cast<std::size_t>(index) * 2 + 1]}; };
        made.move_to(at(0));

        for (int index = 0; index + 3 < part->npts; index += 3) {
            made.cubic_to(at(index + 1), at(index + 2), at(index + 3));
        }

        if (part->closed) {
            made.close();
        }
    }

    return made;
}

aqr::stroke_style convert_stroke(const NSVGshape& shape) {
    aqr::stroke_style style{
        .width = shape.strokeWidth,
        .cap = shape.strokeLineCap == NSVG_CAP_ROUND ? line_cap::round : shape.strokeLineCap == NSVG_CAP_SQUARE ? line_cap::square
                                                                                                                : line_cap::butt,
        .join = shape.strokeLineJoin == NSVG_JOIN_ROUND ? line_join::round : shape.strokeLineJoin == NSVG_JOIN_BEVEL ? line_join::bevel
                                                                                                                     : line_join::miter,
        .miter_limit = std::isfinite(shape.miterLimit) ? std::max(shape.miterLimit, 1.0f) : 4.0f,
        .dashes = {shape.strokeDashArray, shape.strokeDashArray + std::clamp(static_cast<int>(shape.strokeDashCount), 0, 8)},
        .dash_offset = std::isfinite(shape.strokeDashOffset) ? shape.strokeDashOffset : 0.0f,
    };

    // Invalid dashes draw a solid line, as in SVG.
    if (!std::ranges::all_of(style.dashes, [](float length) { return std::isfinite(length) && length >= 0; })) {
        style.dashes.clear();
    }

    return style;
}

std::vector<svg_shape> convert(const NSVGimage& document) {
    std::vector<svg_shape> result;

    for (const NSVGshape* shape = document.shapes; shape; shape = shape->next) {
        if ((shape->flags & NSVG_FLAGS_VISIBLE) == 0) {
            continue;
        }

        auto outline = convert(shape->paths);

        if (!outline || outline->empty()) {
            continue;
        }

        svg_shape made{
            .outline = *std::move(outline),
            .fill = convert(shape->fill, shape->opacity),
            .rule = shape->fillRule == NSVG_FILLRULE_EVENODD ? fill_rule::even_odd : fill_rule::nonzero,
            .stroke = convert(shape->stroke, shape->opacity),
            .stroke_style = convert_stroke(*shape),
        };

        if (!(std::isfinite(made.stroke_style.width) && made.stroke_style.width > 0)) {
            made.stroke.reset();
        }

        if (made.fill || made.stroke) {
            result.push_back(std::move(made));
        }
    }

    return result;
}

#endif

}

std::expected<svg_document, std::string> svg_document::parse(std::string_view text) {
#if AQR_WITH_SVG
    // nanosvg writes into its input, which must end with a null character.
    std::string copy(text);
    NSVGimage* parsed = nsvgParse(copy.data(), "px", 96);

    if (!parsed) {
        return std::unexpected("Can't parse the SVG document");
    }

    auto state = std::make_shared<detail::svg_state>(parsed);

    if (!(parsed->width > 0 && parsed->height > 0)) {
        return std::unexpected("The SVG document has no size");
    }

    state->shapes = detail::convert(*parsed);

    return svg_document(std::move(state), {parsed->width, parsed->height});
#else
    std::ignore = text;
    return std::unexpected("AquariTK was built without SVG support");
#endif
}

std::expected<image, std::string> svg_document::rasterize(int width, int height) const {
    detail::require(width > 0 && height > 0, "An SVG document must be rasterized at a positive size.");

    if (!state_) {
        return std::unexpected("The SVG document is empty");
    }

    if (width > max_decoded_size || height > max_decoded_size) {
        return std::unexpected(std::format("Can't rasterize an SVG document at {}x{}", width, height));
    }

    detail::svg_state& state = *state_;
    const std::scoped_lock held(state.lock);
    const auto found = std::ranges::find_if(state.recent, [&](const image& kept) { return kept.width() == width && kept.height() == height; });

    if (found != state.recent.end()) {
        std::rotate(state.recent.begin(), found, found + 1);
        return state.recent.front();
    }

#if AQR_WITH_SVG
    NSVGrasterizer* rasterizer = nsvgCreateRasterizer();

    if (!rasterizer) {
        return std::unexpected("Can't start the SVG rasterizer");
    }

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    nsvgRasterizeXY(rasterizer, state.parsed, 0, 0, static_cast<float>(width) / size_.width, static_cast<float>(height) / size_.height, rgba.data(), width, height, width * 4);
    nsvgDeleteRasterizer(rasterizer);

    auto made = image::from_rgba(width, height, std::move(rgba));

    if (state.recent.size() == detail::kept_rasterizations) {
        state.recent.pop_back();
    }

    state.recent.insert(state.recent.begin(), made);
    return made;
#else
    return std::unexpected("AquariTK was built without SVG support");
#endif
}

std::span<const svg_shape> svg_document::shapes() const {
    if (!state_) {
        return {};
    }

    return state_->shapes;
}

std::expected<svg_document, std::string> load_svg(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        return std::unexpected(std::format("Can't open {}", path.string()));
    }

    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    auto parsed = svg_document::parse(text);

    if (!parsed) {
        return std::unexpected(std::format("{}: {}", path.string(), parsed.error()));
    }

    return parsed;
}

}
