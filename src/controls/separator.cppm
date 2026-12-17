export module aqr.controls:separator;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.widgets;

namespace aqr {

/** Appearance of a separator, including its stroke and width. */
export struct separator_style {
    std::optional<color> stroke;
    float width = 1;

    bool operator==(const separator_style&) const = default;
    /** Lists the separator style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&separator_style::stroke}; }
};

/** Fills the unset stroke color from the theme. */
export separator_style resolve_style(separator_style style, const theme& source) {
    style.stroke = style.stroke.value_or(source.colors.border);
    return style;
}

/** Draws a line to separate neighboring widgets. */
export class separator : public styled_widget<separator, separator_style> {
public:
    /** Creates a separator along the given axis. */
    explicit separator(axis direction = axis::horizontal) : styled_widget(std::make_shared<state>(direction)) {}

private:
    struct state : styled_widget_node<separator_style> {
        explicit state(axis direction) : direction(direction) {}

        axis direction;

        void inspect(diagnostics& into) const override { into.kind("separator").flag("vertical", direction == axis::vertical); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::separator;
            into.orientation = direction == axis::horizontal ? a11y::orientation::horizontal : a11y::orientation::vertical;
            return true;
        }

        axis_constraints measure_width(float) override { return thickness_unless(axis::horizontal); }
        axis_constraints measure_height(float, float) override { return thickness_unless(axis::vertical); }

        axis_constraints thickness_unless(axis along) const {
            if (direction == along) {
                return {};
            }

            const float width = style().width;
            return {.min = width, .preferred = width, .max = width};
        }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const rect area = content_bounds();
            const rect line = direction == axis::horizontal ? rect{area.x, area.y + (area.height - style.width) / 2, area.width, style.width}
                                                            : rect{area.x + (area.width - style.width) / 2, area.y, style.width, area.height};
            target.fill_rounded_rect(line, 0, *style.stroke);
        }
    };
};

}
