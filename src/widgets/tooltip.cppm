export module aqr.widgets:tooltip;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :theme;
import :source;
import :widget;
import :label;

namespace aqr::detail {

export struct tooltip_style {
    insets padding = {9, 6, 9, 6};
    std::optional<float> corner_radius;
    std::optional<float> border_width;
    std::optional<color> background;
    std::optional<color> border;

    bool operator==(const tooltip_style&) const = default;
    static constexpr auto paint_fields() { return std::tuple{&tooltip_style::corner_radius, &tooltip_style::border_width, &tooltip_style::background, &tooltip_style::border}; }
};

export tooltip_style resolve_style(tooltip_style style, const theme& source) {
    return {
        .padding = style.padding,
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .border_width = style.border_width.value_or(source.border_width),
        .background = style.background.value_or(source.colors.control),
        .border = style.border.value_or(source.colors.border),
    };
}

class popup_frame : public styled_widget<popup_frame, tooltip_style> {
public:
    popup_frame(element content, bool padded, std::string_view name)
        : styled_widget(std::make_shared<state>(std::move(content), padded, name)) {}

private:
    struct state : styled_node<tooltip_style> {
        state(element content, bool padded, std::string_view name)
            : styled_node([]() { return tooltip_style{}; }),
              content(std::move(content)), padded(padded), name(name) {}

        element content;
        bool padded;
        std::string_view name;

        insets inner() const { return padded ? style.padding : insets{}; }

        void mount(const mount_context& context) override {
            styled_node::mount(context);
            element_access::mount(content, child_context());
        }

        void unmount() override {
            element_access::unmount(content);
            styled_node::unmount();
        }

        void prepare() override { element_access::prepare(content); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind(std::string(name)).child(content); }

        axis_constraints measure_width(float scale) override {
            const insets space = inner();
            return grown_by(content.measure_width(scale), space.start + space.end);
        }

        axis_constraints measure_height(float width, float scale) override {
            const insets space = inner();
            return grown_by(content.measure_height(std::max(width - space.start - space.end, 0.0f), scale), space.top + space.bottom);
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            element_access::arrange(content, shrunk_by(content_bounds(), inner(), layout_direction()));
        }

        std::shared_ptr<node> hit_test(point position) override {
            if (!contains(position)) {
                return nullptr;
            }

            if (auto target = content.hit_test(position)) {
                return target;
            }

            return shared_from_this();
        }

        bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
            if (!contains(position)) {
                return false;
            }

            path.push_back(shared_from_this());
            content.hit_path(position, path);
            return true;
        }

        void paint(canvas& target) const override {
            target.fill_rounded_rect(bounds_, *style.corner_radius, *style.background);
            content.paint(target);
            target.stroke_rounded_rect(bounds_, *style.corner_radius, *style.border_width, *style.border);
        }
    };
};

export element tooltip_content(tooltip_source& source) {
    if (!element_access::node_of(source.framed)) {
        if (source.text) {
            source.framed = popup_frame(label(source.text), true, "tooltip");
        } else {
            source.framed = popup_frame(source.content, false, "tooltip");
        }
    }

    return source.framed;
}

export element popup_content(popup_source& source) {
    if (!element_access::node_of(source.framed)) {
        source.framed = popup_frame(source.content, false, "popup");
    }

    return source.framed;
}

}
