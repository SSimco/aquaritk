export module aqr.controls:toggle_switch;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.platform;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance, geometry, and motion settings for toggle switches. */
export struct toggle_switch_style {
    using theme_type = control_metrics;

    std::optional<float> width;
    std::optional<float> height;
    std::optional<float> thumb_inset;
    std::optional<color> track{};
    std::optional<color> checked_track{};
    std::optional<color> hover_track{};
    std::optional<color> checked_hover_track{};
    std::optional<color> thumb{};
    std::optional<color> checked_thumb{};
    text_style text{};
    std::optional<float> spacing{};
    std::optional<color> disabled{};
    std::optional<aqr::motion> motion;
    focus_ring_style focus_ring{};

    bool operator==(const toggle_switch_style&) const = default;
    /** Lists the toggle switch style fields that can change without relayout. */
    static constexpr auto paint_fields() {
        return std::tuple_cat(
            std::tuple{&toggle_switch_style::thumb_inset, &toggle_switch_style::track, &toggle_switch_style::checked_track, &toggle_switch_style::hover_track, &toggle_switch_style::checked_hover_track, &toggle_switch_style::thumb, &toggle_switch_style::checked_thumb, &toggle_switch_style::disabled, &toggle_switch_style::motion},
            nested_paint_fields(&toggle_switch_style::text), nested_paint_fields(&toggle_switch_style::focus_ring)
        );
    }
};

/** Fills unset toggle switch styles from the theme and control metrics. */
export toggle_switch_style resolve_style(toggle_switch_style style, const theme& source, const control_metrics& metrics) {
    return {
        .width = style.width.value_or(metrics.switch_width),
        .height = style.height.value_or(metrics.switch_height),
        .thumb_inset = style.thumb_inset.value_or(metrics.switch_thumb_inset),
        .track = style.track.value_or(source.colors.track),
        .checked_track = style.checked_track.value_or(source.colors.accent),
        .hover_track = style.hover_track.value_or(source.colors.border),
        .checked_hover_track = style.checked_hover_track.value_or(source.colors.accent_hover),
        .thumb = style.thumb.value_or(source.colors.surface),
        .checked_thumb = style.checked_thumb.value_or(source.colors.on_accent),
        .text = resolve_style(std::move(style.text), source),
        .spacing = style.spacing.value_or(metrics.field_padding.start),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .motion = std::move(style.motion).value_or(metrics.switch_motion),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

/** A draggable switch that toggles a bound boolean value. */
export class toggle_switch : public styled_widget<toggle_switch, toggle_switch_style> {
public:
    /** Creates a switch with its own initial state. */
    explicit toggle_switch(bool value)
        : toggle_switch(signal<bool>(value)) {}

    /** Creates a switch that reads and writes a boolean binding. */
    explicit toggle_switch(aqr::binding<bool> value)
        : styled_widget(std::make_shared<state>(std::move(value))) {}

    /** Sets the label shown next to the switch. */
    toggle_switch text(value_source<std::string> auto source) const {
        auto result = *this;
        auto& state = node_as<toggle_switch::state>();
        state.binding.reset();
        state.bind_text(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Returns the displayed label text. */
    std::string text() const { return node_as<state>().text; }

    /** Calls the handler when the switch changes its value. */
    toggle_switch on_change(std::function<void(bool)> handler) const {
        auto result = *this;
        node_as<state>().on_change = std::make_shared<std::function<void(bool)>>(std::move(handler));
        return result;
    }

private:
    struct state : styled_widget_node<toggle_switch_style> {
        explicit state(aqr::binding<bool> source)
            : source(std::move(source)),
              value(untracked(this->source)),
              progress(value ? 1.f : 0.f) {
            value_binding.emplace([this] {
                const bool next = this->source();

                if (std::exchange(value, next) == next) {
                    return;
                }

                if (!dragging) {
                    progress.animate_to(next ? 1.f : 0.f, *style().motion);
                }

                invalidate_paint();
            });
            progress_binding.emplace([this] {
                progress();
                invalidate_paint();
            });
        }

        aqr::binding<bool> source;
        bool value;
        std::optional<effect> value_binding;
        animated<float> progress;
        std::optional<effect> progress_binding;
        std::shared_ptr<std::function<void(bool)>> on_change;
        bool pressed = false;
        bool dragging = false;
        float press_x = 0;
        float press_progress = 0;
        bool hovered = false;
        state_fade hover_fade{[this] { invalidate_paint(); }};
        std::string text;
        std::optional<effect> binding;
        shaped_text shaped;
        float scale = 1;

        void inspect(diagnostics& into) const override {
            into.kind("toggle_switch").add("value", value).flag("disabled", disabled());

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

        aqr::size natural_size(float new_scale) override {
            const auto& style = this->style();
            scale = new_scale;
            shaped = shape_text(style.text, text, scale);

            if (text.empty()) {
                return {*style.width, *style.height};
            }

            return {*style.width + *style.spacing + shaped.width / scale, std::max(*style.height, (shaped.ascent + shaped.descent) / scale)};
        }

        std::optional<float> baseline(aqr::size content) override {
            if (text.empty()) {
                return std::nullopt;
            }

            return ((content.height - ((shaped.ascent + shaped.descent) / scale)) / 2) + (shaped.ascent / scale);
        }

        rect track() const {
            const auto& style = this->style();
            const rect area = content_bounds();
            return directed({area.x, area.y + (area.height - *style.height) / 2, *style.width, *style.height}, area, layout_direction());
        }

        float thumb_travel() const { return *style().width - *style().height; }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const rect box = track();
            const float t = std::clamp(progress(), 0.f, 1.f);
            const float radius = box.height / 2;
            const bool off = disabled();
            const float hover = hover_fade();
            const color plain = off ? *style.track : style.track->mix(*style.hover_track, hover);
            const color checked = style.checked_track->mix(*style.checked_hover_track, hover);
            target.fill_rounded_rect(box, radius, off ? plain : plain.mix(checked, t));
            const float along = right_to_left() ? box.x + box.width - radius - thumb_travel() * t : box.x + radius + thumb_travel() * t;
            const point center{along, box.y + radius};
            const color thumb = off ? *style.disabled : style.thumb->mix(*style.checked_thumb, t);
            target.fill_circle(center, std::max(radius - *style.thumb_inset, 0.f), thumb);

            if (focus_visible()) {
                paint_focus_ring(target, box, radius, style.focus_ring);
            }

            if (!text.empty()) {
                const rect area = content_bounds();
                const float text_y = area.y + (area.height - (shaped.ascent + shaped.descent) / scale) / 2;
                const rect line = directed({area.x + *style.width + *style.spacing, 0, shaped.width / scale, 0}, area, layout_direction());
                target.draw_text({line.x, text_y + shaped.ascent / scale}, shaped, off ? *style.disabled : *style.text.fill);
            }
        }

        void set_value(bool next) {
            if (value != next) {
                source.set(next);
            }

            const bool written = std::exchange(value, untracked(source)) != value;
            progress.animate_to(value ? 1.f : 0.f, *style().motion);

            if (!written) {
                return;
            }

            invalidate_paint();
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, value);
            }
        }

        void toggle() {
            if (disabled()) {
                return;
            }

            set_value(!value);
        }

        bool focusable() const override { return true; }

        void on_focus_change(bool) override { invalidate_paint(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::toggle_switch;
            into.name = text;
            into.checked = value ? a11y::checked_state::checked : a11y::checked_state::unchecked;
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

        bool drag_to(float x) {
            const float travel = thumb_travel();

            if (!dragging && (travel <= 0 || std::abs(x - press_x) < untracked(system_preferences().input).drag_threshold)) {
                return false;
            }

            dragging = true;
            const float moved = right_to_left() ? press_x - x : x - press_x;
            progress.set(std::clamp(press_progress + moved / travel, 0.f, 1.f));
            return true;
        }

        bool on_mouse(const mouse_event& event) override {
            switch (event.type) {
            case mouse_event_type::enter:
                return update_hover(true);
            case mouse_event_type::leave:
                return update_hover(false);
            case mouse_event_type::press:
                if (event.button != mouse_button::left || !contains(event.position) || pressed) {
                    return false;
                }

                pressed = true;
                press_x = event.position.x;
                press_progress = untracked(progress);
                return true;
            case mouse_event_type::move:
                return pressed && drag_to(event.position.x);
            case mouse_event_type::release: {
                if (event.button != mouse_button::left || !std::exchange(pressed, false)) {
                    return false;
                }

                drag_to(event.position.x);

                if (std::exchange(dragging, false)) {
                    set_value(disabled() ? value : untracked(progress) >= 0.5f);
                    return true;
                }

                if (!contains(event.position)) {
                    return false;
                }

                toggle();
                return true;
            }
            case mouse_event_type::cancel:
                pressed = false;

                if (std::exchange(dragging, false)) {
                    progress.animate_to(value ? 1.f : 0.f, *style().motion);
                }

                return update_hover(false);
            default:
                return false;
            }
        }
    };
};

}
