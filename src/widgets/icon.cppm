export module aqr.widgets:icon;

import std;
import aqr.core;
import aqr.gfx;
import :theme;
import :source;
import :widget;

namespace aqr {

/** Size and tint settings for icons. */
export struct icon_style {
    std::optional<color> fill{};
    std::optional<float> size{};
    bool tinted = true;

    bool operator==(const icon_style&) const = default;
    /** Lists icon style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&icon_style::fill, &icon_style::tinted}; }
};

/** Fills unset icon styles from the theme. */
export icon_style resolve_style(icon_style style, const theme& source) {
    return {
        .fill = style.fill.value_or(source.colors.text),
        .size = style.size.value_or(source.icon_size),
        .tinted = style.tinted,
    };
}

/**
    Draws the content fitted into a square of `style.size` at `origin`, on whole device pixels, and
    tinted with `style.fill` when `style.tinted` is set. The style must be resolved.
*/
export void paint_icon(canvas& target, point origin, const image_content& shown, const icon_style& style) {
    if (content_empty(shown)) {
        return;
    }

    const aqr::size natural = std::visit([](const auto& value) { return value.size(); }, shown);
    const float scale = target.scale();
    const float box = *style.size;
    const float fit = std::min(box / natural.width, box / natural.height);
    const float width = std::max(1.0f, std::round(natural.width * fit * scale));
    const float height = std::max(1.0f, std::round(natural.height * fit * scale));
    const float left = std::round((origin.x + (box - width / scale) / 2) * scale);
    const float top = std::round((origin.y + (box - height / scale) / 2) * scale);
    const rect destination{left / scale, top / scale, width / scale, height / scale};

    image_paint paint;

    if (style.tinted) {
        paint.colorize = style.fill;
    }

    if (const auto* document = std::get_if<svg_document>(&shown)) {
        target.draw_svg(destination, *document, paint.colorize);
    } else {
        target.draw_image(destination, std::get<image>(shown), paint);
    }
}

/** Displays raster or SVG content as an icon, optionally tinted with a theme color. */
export class icon : public styled_widget<icon, icon_style> {
public:
    /** Creates an icon from raster or SVG content supplied by a value source. */
    explicit icon(value_source<image_content> auto source)
        : styled_widget(std::make_shared<state>([]() { return icon_style{}; })) {
        node_as<state>().bind_content(as_value_factory<image_content>(std::move(source)));
    }

    /** Shows nothing until the load finishes, and after an error. */
    template <class T>
        requires std::same_as<T, image> || std::same_as<T, svg_document>
    explicit icon(loading<T> source)
        : icon([source] { return image_content(source.value_or_empty()); }) {}

private:
    struct state : detail::styled_node<icon_style> {
        explicit state(std::function<icon_style()> style) : styled_node(std::move(style)) {}

        image_content shown;
        std::optional<effect> content_binding;

        void inspect(diagnostics& into) const override { into.kind("icon").add("content", diagnostic_symbol{shown_outline()}); }

        std::string shown_outline() const {
            if (content_empty(shown)) {
                return "empty";
            }

            if (const auto* raster = std::get_if<image>(&shown)) {
                return std::format("{}x{}", raster->width(), raster->height());
            }

            const aqr::size natural = std::get<svg_document>(shown).size();
            return std::format("svg {}x{}", natural.width, natural.height);
        }

        void bind_content(std::function<image_content()> fn) {
            content_binding.emplace([this, fn = std::move(fn)] {
                const auto keep_alive = shared_from_this();
                auto next = fn();

                if (same_content(next, shown)) {
                    return;
                }

                shown = std::move(next);
                invalidate_paint();
            });
        }

        aqr::size natural_size(float) override { return {*style.size, *style.size}; }

        void paint(canvas& target) const override {
            const rect area = content_bounds();
            paint_icon(target, {area.x + (area.width - *style.size) / 2, area.y + (area.height - *style.size) / 2}, shown, style);
        }
    };
};

}
