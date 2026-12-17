export module aqr.controls:group_box;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance and spacing of a titled group box. */
export struct group_box_style {
    using theme_type = control_metrics;

    text_style title{};
    std::optional<color> border{};
    std::optional<float> border_width{};
    std::optional<float> corner_radius{};
    std::optional<insets> padding{};
    std::optional<float> title_spacing{};

    bool operator==(const group_box_style&) const = default;
    /** Lists the group box style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&group_box_style::border, &group_box_style::corner_radius}, nested_paint_fields(&group_box_style::title)); }
};

/** Fills unset group box styles from the theme and control metrics. */
export group_box_style resolve_style(group_box_style style, const theme& source, const control_metrics& metrics) {
    return {
        .title = resolve_style(std::move(style.title), source),
        .border = style.border.value_or(source.colors.border),
        .border_width = style.border_width.value_or(source.border_width),
        .corner_radius = style.corner_radius.value_or(source.corner_radius),
        .padding = style.padding.value_or(metrics.group_box_padding),
        .title_spacing = style.title_spacing.value_or(metrics.group_box_title_spacing),
    };
}

namespace detail {

struct group_box_node : styled_widget_node<group_box_style> {
    explicit group_box_node(element content) : content(std::move(content)) {}

    element content;
    std::string title;
    std::optional<effect> title_binding;
    shaped_text shaped;
    float scale = 1;

    invalidation style_invalidation(const group_box_style& next) const override {
        detail::require(std::isfinite(*next.border_width) && *next.border_width >= 0, "Group box border width must be finite and nonnegative.");
        return styled_widget_node::style_invalidation(next);
    }

    void bind_title(std::function<std::string()> fn) {
        title_binding.reset();
        title_binding.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            auto next = fn();

            if (next == title) {
                return;
            }

            title = std::move(next);
            invalidate_layout();
        });
    }

    void replace_content(element value) {
        detach_child(std::exchange(content, std::move(value)));
        attach_child(content);
    }

    float title_height() const {
        if (title.empty()) {
            return 0;
        }

        return (shaped.ascent + shaped.descent) / scale + *style().title_spacing;
    }

    insets frame_insets() const {
        const insets& padding = *style().padding;
        const float border = *style().border_width;
        return {padding.start + border, padding.top + border + title_height(), padding.end + border, padding.bottom + border};
    }

    rect frame() const {
        const rect area = content_bounds();
        const float top = title_height();
        return {area.x, area.y + top, area.width, std::max(area.height - top, 0.0f)};
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

    void inspect(diagnostics& into) const override { into.kind("group_box").add("title", title).child(content); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::group;
        into.name = title;
        return true;
    }

    axis_constraints measure_width(float new_scale) override {
        scale = new_scale;
        shaped = shape_text(style().title, title, scale);
        const auto around = frame_insets();
        auto measured = grown_by(content.measure_width(scale), around.start + around.end);
        const float title_width = shaped.width / scale;
        measured.min = std::max(measured.min, title_width);
        measured.preferred = std::max(measured.preferred, title_width);
        measured.max = std::max(measured.max, title_width);
        return measured;
    }

    axis_constraints measure_height(float width, float) override {
        const auto around = frame_insets();
        const float inner = std::max(width - around.start - around.end, 0.0f);
        return grown_by(content.measure_height(inner, scale), around.top + around.bottom);
    }

    void arrange(rect) override {
        const rect inner = shrunk_by(content_bounds(), frame_insets(), layout_direction());
        arrange_child(content, {inner.x, inner.y, std::max(inner.width, 0.0f), std::max(inner.height, 0.0f)});
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        const rect area = content_bounds();

        if (!title.empty()) {
            target.draw_text({area.x, area.y + shaped.ascent / scale}, shaped, *style.title.fill);
        }

        if (*style.border_width > 0) {
            target.stroke_rounded_rect(frame(), *style.corner_radius, *style.border_width, *style.border);
        }

        content.paint(target);
    }
};
}

/** Frames a child element beneath a title. */
export class group_box : public styled_widget<group_box, group_box_style> {
public:
    /** Creates a box around a child with a title above it. */
    group_box(value_source<std::string> auto title, element content)
        : styled_widget(std::make_shared<detail::group_box_node>(std::move(content))) {
        node_as<detail::group_box_node>().bind_title(as_value_factory<std::string>(std::move(title)));
    }

    /** Sets the title source. */
    group_box title(value_source<std::string> auto source) const {
        auto result = *this;
        node_as<detail::group_box_node>().bind_title(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Returns the title currently shown by the box. */
    std::string title() const { return node_as<detail::group_box_node>().title; }

    /** Replaces the content shown inside the frame. */
    group_box content(element value) const {
        auto result = *this;
        node_as<detail::group_box_node>().replace_content(std::move(value));
        return result;
    }
};

}
