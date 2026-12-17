export module aqr.widgets:decorated;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :theme;
import :widget;

namespace aqr {

/** Background, border, and clip styling for a decorated element. */
export struct decoration_style {
    float corner_radius = 0;
    aqr::border_width border_width = 0;
    std::optional<color> border{};
    std::optional<color> background{};
    bool clip = true;

    bool operator==(const decoration_style&) const = default;
    /** Lists the decoration style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&decoration_style::corner_radius, &decoration_style::border_width, &decoration_style::border, &decoration_style::background, &decoration_style::clip}; }
};

/** Fills the unset border color from the theme. */
export decoration_style resolve_style(decoration_style style, const theme& source) {
    style.border = style.border.value_or(source.colors.border);
    return style;
}

/** Adds a background, border, and optional rounded clip around a child. */
export class decorated : public styled_widget<decorated, decoration_style> {
public:
    /** Creates a decoration around the given content. */
    explicit decorated(element content) : styled_widget(std::make_shared<state>(std::move(content))) {}

    /** Replaces the element drawn inside the decoration. */
    decorated content(element value) const {
        node_as<state>().replace_content(std::move(value));
        return *this;
    }

private:
    struct state : detail::styled_node<decoration_style> {
        explicit state(element content) : styled_node([] { return decoration_style{}; }), content(std::move(content)) {}
        ~state() override { detail::element_access::unmount(content); }

        element content;
        std::size_t version = 0;

        invalidation style_invalidation(const decoration_style& next) const override {
            detail::require(std::isfinite(next.corner_radius) && next.corner_radius >= 0, "Decoration radius must be finite and nonnegative.");
            detail::require(std::isfinite(next.border_width.logical()) && next.border_width.logical() >= 0, "Border width must be finite and nonnegative.");
            return styled_node::style_invalidation(next);
        }

        void replace_content(element value) {
            if (detail::element_access::node_of(value) == detail::element_access::node_of(content)) {
                return;
            }

            const auto previous = std::exchange(content, std::move(value));
            const auto current_version = ++version;
            invalidate_layout();
            detail::element_access::unmount(previous);

            if (context_ && version == current_version) {
                const auto current = content;
                detail::element_access::mount(current, child_context());
            }
        }

        void inspect(diagnostics& into) const override { into.kind("decorated").child(content); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void mount(const detail::mount_context& context) override {
            const auto current_context = context;
            const auto generation = mount_generation();
            styled_node::mount(current_context);

            if (mount_generation() != generation || !context_ || context_->updates != current_context.updates || context_->inherited != current_context.inherited) {
                return;
            }

            const auto current = content;
            detail::element_access::mount(current, child_context());
        }

        void prepare() override {
            const auto current = content;
            detail::element_access::prepare(current);
        }

        void unmount() override {
            ++version;
            const auto current = content;
            detail::element_access::unmount(current);
            styled_node::unmount();
        }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }
        axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            detail::element_access::arrange(content, content_bounds());
        }

        void paint(canvas& target) const override {
            if (bounds_.width <= 0 || bounds_.height <= 0) {
                return;
            }

            if (style.background) {
                target.fill_rounded_rect(bounds_, style.corner_radius, *style.background);
            }

            {
                if (style.clip) {
                    target.push_rounded_clip(bounds_, style.corner_radius);
                }

                struct restore {
                    canvas& target;
                    bool clip;
                    ~restore() {
                        if (clip) {
                            target.pop_clip();
                        }
                    }
                } restore_clip{target, style.clip};
                const auto current = content;
                current.paint(target);
            }

            target.stroke_rounded_rect(bounds_, style.corner_radius, style.border_width, *style.border);
        }

        bool inside(point position) const {
            if (!contains(position)) {
                return false;
            }

            const float radius = std::min(style.corner_radius, std::min(bounds_.width, bounds_.height) / 2);
            return detail::rounded_distance(bounds_, radius, position) <= 0;
        }

        std::shared_ptr<detail::node> hit_test(point position) override {
            if (style.clip && !inside(position)) {
                return nullptr;
            }

            if (auto target = content.hit_test(position)) {
                return target;
            }

            return contains(position) ? shared_from_this() : nullptr;
        }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            if (style.clip && !inside(position)) {
                return false;
            }

            if (!contains(position)) {
                return content.hit_path(position, path);
            }

            path.push_back(shared_from_this());
            content.hit_path(position, path);
            return true;
        }
    };
};

}
