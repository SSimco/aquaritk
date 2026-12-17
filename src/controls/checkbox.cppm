export module aqr.controls:checkbox;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.platform;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance and sizing defaults for checkboxes. */
export struct checkbox_style {
    using theme_type = control_metrics;

    std::optional<float> box_size{};
    std::optional<float> corner_radius{};
    std::optional<float> border_width{};
    std::optional<float> mark_width{};
    std::optional<color> background{};
    std::optional<color> border{};
    std::optional<color> checked_background{};
    std::optional<color> mark{};
    text_style text{};
    std::optional<float> spacing{};
    std::optional<color> hover_background{};
    std::optional<color> checked_hover_background{};
    std::optional<color> disabled{};
    focus_ring_style focus_ring{};

    bool operator==(const checkbox_style&) const = default;
    /** Lists the checkbox style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&checkbox_style::corner_radius, &checkbox_style::border_width, &checkbox_style::mark_width, &checkbox_style::background, &checkbox_style::border, &checkbox_style::checked_background, &checkbox_style::mark, &checkbox_style::hover_background, &checkbox_style::checked_hover_background, &checkbox_style::disabled}, nested_paint_fields(&checkbox_style::text), nested_paint_fields(&checkbox_style::focus_ring)); }
};

/** Fills unset checkbox styles from the theme and control metrics. */
export checkbox_style resolve_style(checkbox_style style, const theme& source, const control_metrics& metrics) {
    return {
        .box_size = style.box_size.value_or(metrics.checkbox_size),
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .border_width = style.border_width.value_or(source.border_width),
        .mark_width = style.mark_width.value_or(metrics.mark_width),
        .background = style.background.value_or(source.colors.surface),
        .border = style.border.value_or(source.colors.border),
        .checked_background = style.checked_background.value_or(source.colors.accent),
        .mark = style.mark.value_or(source.colors.on_accent),
        .text = resolve_style(std::move(style.text), source),
        .spacing = style.spacing.value_or(metrics.field_padding.start),
        .hover_background = style.hover_background.value_or(source.colors.control_hover),
        .checked_hover_background = style.checked_hover_background.value_or(source.colors.accent_hover),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

namespace detail {

enum class check_mark {
    none,
    check,
    dash,
};

void paint_checkbox(canvas& target, rect box, const checkbox_style& style, check_mark mark, float hover, std::optional<color> disabled = {}) {
    if (mark == check_mark::none || disabled) {
        target.fill_rounded_rect(box, *style.corner_radius, disabled ? *style.background : style.background->mix(*style.hover_background, hover));
        target.stroke_rounded_rect(box, *style.corner_radius, *style.border_width, *style.border);

        if (mark == check_mark::none) {
            return;
        }
    } else {
        target.fill_rounded_rect(box, *style.corner_radius, style.checked_background->mix(*style.checked_hover_background, hover));
    }

    const auto at = [&](float x, float y) {
        return point{box.x + box.width * x, box.y + box.height * y};
    };
    const color fill = disabled.value_or(*style.mark);

    if (mark == check_mark::dash) {
        target.draw_line(at(0.28f, 0.5f), at(0.72f, 0.5f), *style.mark_width, fill);
        return;
    }

    target.draw_line(at(0.25f, 0.52f), at(0.43f, 0.70f), *style.mark_width, fill);
    target.draw_line(at(0.43f, 0.70f), at(0.75f, 0.32f), *style.mark_width, fill);
}
}

/** A checkbox bound to a boolean value. It can display an indeterminate mark. */
export class checkbox : public styled_widget<checkbox, checkbox_style> {
public:
    /** Creates a checkbox with its own initial boolean value. */
    explicit checkbox(bool value)
        : checkbox(signal<bool>(value)) {}

    /** Creates a checkbox that reads and writes the supplied binding. */
    explicit checkbox(aqr::binding<bool> value)
        : styled_widget(std::make_shared<state>(std::move(value))) {}

    /** Sets the text shown beside the checkbox. */
    checkbox text(value_source<std::string> auto source) const {
        auto result = *this;
        auto& state = node_as<checkbox::state>();
        state.binding.reset();
        state.bind_text(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Returns the displayed label text. */
    std::string text() const { return node_as<state>().text; }

    /** Controls when the checkbox displays an indeterminate mark. */
    checkbox indeterminate(value_source<bool> auto source) const {
        auto result = *this;
        auto& state = node_as<checkbox::state>();
        state.bind_indeterminate(as_value_factory<bool>(std::move(source)));
        return result;
    }

    /** Returns whether the box is currently indeterminate. */
    bool indeterminate() const { return *node_as<state>().indeterminate; }

    /** Calls the handler after the user changes the checkbox value. */
    checkbox on_change(std::function<void(bool)> handler) const {
        auto result = *this;
        node_as<state>().on_change = std::make_shared<std::function<void(bool)>>(std::move(handler));
        return result;
    }

private:
    struct state : styled_widget_node<checkbox_style> {
        explicit state(aqr::binding<bool> source)
            : source(std::move(source)) {
            value.bind(*this, [this] { return this->source(); });
        }

        aqr::binding<bool> source;
        node_property<bool, invalidation::paint> value;
        node_property<bool, invalidation::paint> indeterminate;
        std::shared_ptr<std::function<void(bool)>> on_change;
        bool pressed = false;
        bool hovered = false;
        state_fade hover_fade{[this] { invalidate_paint(); }};
        std::string text;
        std::optional<effect> binding;
        shaped_text shaped;
        float scale = 1;

        void inspect(diagnostics& into) const override {
            into.kind("checkbox");

            if (*indeterminate) {
                into.add("value", diagnostic_symbol{"indeterminate"});
            } else {
                into.add("value", *value);
            }

            into.flag("disabled", disabled());

            if (!text.empty()) {
                into.add("text", text);
            }
        }

        void bind_text(std::function<std::string()> fn) {
            binding.emplace([this, fn = std::move(fn)] {
                const auto alive = keep_alive();
                auto next = fn();

                if (next == text) {
                    return;
                }

                text = std::move(next);
                invalidate_layout();
            });
        }

        void bind_indeterminate(std::function<bool()> fn) { indeterminate.bind(*this, std::move(fn)); }

        aqr::size natural_size(float new_scale) override {
            const auto& style = this->style();
            scale = new_scale;
            shaped = shape_text(style.text, text, scale);

            if (text.empty()) {
                return {*style.box_size, *style.box_size};
            }

            return {*style.box_size + *style.spacing + shaped.width / scale, std::max(*style.box_size, (shaped.ascent + shaped.descent) / scale)};
        }

        std::optional<float> baseline(aqr::size content) override {
            if (text.empty()) {
                return std::nullopt;
            }

            return ((content.height - ((shaped.ascent + shaped.descent) / scale)) / 2) + (shaped.ascent / scale);
        }

        detail::check_mark mark() const {
            if (*indeterminate) {
                return detail::check_mark::dash;
            }

            return *value ? detail::check_mark::check : detail::check_mark::none;
        }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const rect area = content_bounds();
            const rect box = directed({area.x, area.y + (area.height - *style.box_size) / 2, *style.box_size, *style.box_size}, area, layout_direction());
            detail::paint_checkbox(target, box, style, mark(), hover_fade(), disabled() ? style.disabled : std::nullopt);

            if (focus_visible()) {
                paint_focus_ring(target, box, *style.corner_radius, style.focus_ring);
            }

            if (!text.empty()) {
                const float text_y = area.y + (area.height - (shaped.ascent + shaped.descent) / scale) / 2;
                const float text_width = shaped.width / scale;
                const rect line = directed({area.x + *style.box_size + *style.spacing, 0, text_width, 0}, area, layout_direction());
                target.draw_text({line.x, text_y + shaped.ascent / scale}, shaped, disabled() ? *style.disabled : *style.text.fill);
            }
        }

        void toggle() {
            if (disabled()) {
                return;
            }

            const bool cleared = indeterminate.set(*this, false);
            source.set(cleared || !*value);
            const bool changed = value.set(*this, untracked(source)) || cleared;
            invalidate_paint();

            if (!changed) {
                return;
            }

            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, *value);
            }
        }

        bool focusable() const override { return true; }

        void on_focus_change(bool) override { invalidate_paint(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::checkbox;
            into.name = text;
            into.checked = *indeterminate ? a11y::checked_state::mixed : *value ? a11y::checked_state::checked
                                                                                : a11y::checked_state::unchecked;
            into.actions = {a11y::action::click};
            return true;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (request.action != a11y::action::click) {
                return false;
            }

            toggle();
            return true;
        }

        bool on_key(const key_event& event) override {
            if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            if (event.key != key::space) {
                return false;
            }

            toggle();
            return true;
        }

        bool update_hover(bool next) {
            if (std::exchange(hovered, next) == next) {
                return false;
            }

            hover_fade.set(next, transition());

            invalidate_paint();
            return true;
        }

        bool on_mouse(const mouse_event& event) override {
            switch (event.type) {
            case mouse_event_type::enter:
                return update_hover(true);
            case mouse_event_type::leave:
                return update_hover(false);
            case mouse_event_type::press:
                if (event.button != mouse_button::left || !contains(event.position)) {
                    return false;
                }

                return !std::exchange(pressed, true);
            case mouse_event_type::release: {
                if (event.button != mouse_button::left || !std::exchange(pressed, false)) {
                    return false;
                }

                if (!contains(event.position)) {
                    return false;
                }

                toggle();
                return true;
            }
            case mouse_event_type::cancel:
                pressed = false;
                return update_hover(false);
            default:
                return false;
            }
        }
    };
};

}
