export module aqr.controls:slider;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.platform;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance and sizing defaults for sliders. */
export struct slider_style {
    using theme_type = control_metrics;

    std::optional<float> width{};
    std::optional<float> height{};
    std::optional<float> track_height{};
    std::optional<float> thumb_radius{};
    std::optional<color> track{};
    std::optional<color> filled_track{};
    std::optional<color> thumb{};
    std::optional<float> stop_indicator_radius{};
    std::optional<color> stop_indicator{};
    std::optional<color> filled_stop_indicator{};
    std::optional<color> hover_thumb{};
    std::optional<color> disabled{};
    focus_ring_style focus_ring{};

    bool operator==(const slider_style&) const = default;
    /** Lists the slider style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&slider_style::track_height, &slider_style::thumb_radius, &slider_style::track, &slider_style::filled_track, &slider_style::thumb, &slider_style::stop_indicator_radius, &slider_style::stop_indicator, &slider_style::filled_stop_indicator, &slider_style::hover_thumb, &slider_style::disabled}, nested_paint_fields(&slider_style::focus_ring)); }
};

/** Fills unset slider styles from the theme and control metrics. */
export slider_style resolve_style(slider_style style, const theme& source, const control_metrics& metrics) {
    return {
        .width = style.width.value_or(metrics.field_width),
        .height = style.height.value_or(metrics.slider_height),
        .track_height = style.track_height.value_or(metrics.track_height),
        .thumb_radius = style.thumb_radius.value_or(metrics.thumb_radius),
        .track = style.track.value_or(source.colors.track),
        .filled_track = style.filled_track.value_or(source.colors.accent),
        .thumb = style.thumb.value_or(source.colors.accent),
        .stop_indicator_radius = style.stop_indicator_radius.value_or(metrics.track_height / 4),
        .stop_indicator = style.stop_indicator.value_or(source.colors.accent),
        .filled_stop_indicator = style.filled_stop_indicator.value_or(source.colors.on_accent),
        .hover_thumb = style.hover_thumb.value_or(source.colors.accent_hover),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

/** Adjusts an integer or floating-point value within a range using a draggable thumb. */
export template <class Value>
    requires(std::integral<Value> || std::floating_point<Value>)
class slider : public styled_widget<slider<Value>, slider_style> {
    using base = styled_widget<slider<Value>, slider_style>;

public:
    /** Creates a slider bound to a value and lower and upper bounds. */
    slider(binding_source<Value> auto value, value_source<Value> auto min, value_source<Value> auto max)
        : base(std::make_shared<slider_node>(as_binding<Value>(std::move(value)))) {
        auto& state = this->template node_as<slider_node>();
        state.min.bind(state, as_value_factory<Value>(std::move(min)));
        state.max.bind(state, as_value_factory<Value>(std::move(max)));
    }

    /** Calls the handler after the slider changes its value. */
    slider on_change(std::function<void(Value)> handler) const {
        auto result = *this;
        this->template node_as<slider_node>().on_change = std::make_shared<std::function<void(Value)>>(std::move(handler));
        return result;
    }

    /** Divides the range into steps. Zero leaves floating-point values continuous and integers one unit apart. */
    slider steps(value_source<std::size_t> auto count) const {
        auto result = *this;
        auto& state = this->template node_as<slider_node>();
        state.step_count.bind(state, as_value_factory<std::size_t>(std::move(count)));
        return result;
    }

private:
    struct slider_node : styled_widget_node<slider_style> {
        explicit slider_node(binding<Value> source) : source(std::move(source)) {
            value.bind(*this, [this] { return this->source(); });
        }

        binding<Value> source;
        node_property<Value, invalidation::paint> value;
        node_property<Value, invalidation::paint> min;
        node_property<Value, invalidation::paint> max;
        std::shared_ptr<std::function<void(Value)>> on_change;
        node_property<std::size_t, invalidation::paint> step_count{0};
        bool dragging = false;
        bool hovered = false;
        state_fade hover_fade{[this] { invalidate_paint(); }};

        void inspect(diagnostics& into) const override {
            into.kind("slider")
                .add("value", +*value)
                .add("min", +*min, std::format("{}..{}", +*min, +*max))
                .add("max", +*max, std::nullopt)
                .flag("disabled", this->disabled());
        }

        aqr::size natural_size(float) override { return {*style().width, *style().height}; }

        float thumb_travel() const { return content_bounds().width - *style().thumb_radius * 2; }

        float x_at(long double fraction) const {
            const auto& style = this->style();
            const rect area = content_bounds();
            const float along = *style.thumb_radius + static_cast<float>(thumb_travel() * fraction);
            return right_to_left() ? area.x + area.width - along : area.x + along;
        }

        point thumb_center() const {
            const rect area = content_bounds();
            return {x_at(value_fraction(*value)), area.y + area.height / 2};
        }

        bool update_hover(bool next) {
            if (std::exchange(hovered, next) == next) {
                return false;
            }

            hover_fade.set(next, transition());
            invalidate_paint();
            return true;
        }

        bool update_hover(point position) {
            const auto& style = this->style();
            const auto center = thumb_center();
            const float dx = position.x - center.x;
            const float dy = position.y - center.y;
            return update_hover(*max > *min && thumb_travel() > 0 && contains(position) && dx * dx + dy * dy <= *style.thumb_radius * *style.thumb_radius);
        }

        float value_fraction(Value current_value) const {
            auto lower = static_cast<long double>(*min);
            auto upper = static_cast<long double>(*max);
            auto current = static_cast<long double>(current_value);

            if (!std::isfinite(upper - lower)) {
                lower /= 2;
                upper /= 2;
                current /= 2;
            }

            const long double span = upper - lower;
            return span > 0 ? static_cast<float>(std::clamp((current - lower) / span, 0.0L, 1.0L)) : 0.0f;
        }

        long double step_intervals() const {
            if constexpr (std::integral<Value>) {
                return std::min(static_cast<long double>(*step_count), static_cast<long double>(*max) - *min);
            } else {
                return static_cast<long double>(*step_count);
            }
        }

        void paint_steps(canvas& target, float center_y) const {
            const auto& style = this->style();
            const float travel = thumb_travel();
            const float radius = std::min(*style.stop_indicator_radius, *style.track_height / 2);

            if (*step_count == 0 || *max <= *min || travel <= 0 || radius <= 0) {
                return;
            }

            const long double count = step_intervals();
            const bool off = this->disabled();
            const long double spacing = std::max(4.0L * radius, 1.0L / target.scale());
            const auto intervals = static_cast<std::size_t>(std::clamp(std::floor(travel / spacing), 1.0L, 4095.0L));
            const long double stride = std::ceil(count / intervals);
            const auto draw = [&](long double index) {
                const Value stop = value_at(index / count);
                const point center{x_at(value_fraction(stop)), center_y};
                const color fill = stop <= *value ? *style.filled_stop_indicator : (off ? *style.disabled : *style.stop_indicator);
                target.draw_line(center, center, radius * 2, fill);
            };

            for (std::size_t index = 0; index < intervals; ++index) {
                const long double stop = index * stride;

                if (stop >= count || (index > 0 && count - stop < count / intervals)) {
                    break;
                }

                draw(stop);
            }

            draw(count);
        }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const auto [thumb_x, center_y] = thumb_center();
            const float track_y = center_y - *style.track_height / 2;
            const float track_radius = *style.track_height / 2;
            const rect area = content_bounds();

            target.fill_rounded_rect({area.x, track_y, area.width, *style.track_height}, track_radius, *style.track);
            const bool off = this->disabled();
            const rect filled = right_to_left() ? rect{thumb_x, track_y, area.x + area.width - thumb_x, *style.track_height} : rect{area.x, track_y, thumb_x - area.x, *style.track_height};
            target.fill_rounded_rect(filled, track_radius, off ? *style.disabled : *style.filled_track);
            paint_steps(target, center_y);
            const rect thumb{thumb_x - *style.thumb_radius, center_y - *style.thumb_radius, *style.thumb_radius * 2, *style.thumb_radius * 2};
            target.fill_rounded_rect(thumb, *style.thumb_radius, off ? *style.disabled : style.thumb->mix(*style.hover_thumb, hover_fade()));

            if (focus_visible()) {
                paint_focus_ring(target, thumb, *style.thumb_radius, style.focus_ring);
            }
        }

        Value value_at(long double fraction) const
            requires std::integral<Value>
        {
            const long double next = std::round(std::lerp(static_cast<long double>(*min), static_cast<long double>(*max), fraction));

            if (next <= static_cast<long double>(*min)) {
                return *min;
            }

            if (next >= static_cast<long double>(*max)) {
                return *max;
            }

            return static_cast<Value>(next);
        }

        Value value_at(long double fraction) const
            requires std::floating_point<Value>
        {
            return std::lerp(*min, *max, static_cast<Value>(fraction));
        }

        bool update_value(float x) {
            const auto& style = this->style();
            const float travel = thumb_travel();

            if (*max <= *min || travel <= 0) {
                return false;
            }

            const rect area = content_bounds();
            const long double along = right_to_left() ? static_cast<long double>(area.x) + area.width - x : static_cast<long double>(x) - area.x;
            return set_fraction((along - *style.thumb_radius) / travel);
        }

        bool set_fraction(long double fraction) {
            fraction = std::clamp(fraction, 0.0L, 1.0L);

            if (*step_count > 0) {
                const long double count = step_intervals();
                fraction = std::round(fraction * count) / count;
            }

            const Value next = value_at(fraction);

            if (*value == next) {
                return false;
            }

            source.set(next);

            if (!value.set(*this, untracked(source))) {
                return false;
            }

            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, *value);
            }

            return true;
        }

        bool focusable() const override { return true; }

        void on_focus_change(bool) override { invalidate_paint(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::slider;
            into.orientation = a11y::orientation::horizontal;
            const auto lower = static_cast<double>(*min);
            const auto upper = static_cast<double>(*max);
            double step = 0;

            if (*step_count > 0) {
                step = (upper - lower) / static_cast<double>(step_intervals());
            } else if constexpr (std::integral<Value>) {
                step = 1;
            }

            into.value = a11y::range_value{.current = static_cast<double>(*value), .min = lower, .max = upper, .step = step};
            into.actions = {a11y::action::set_value};
            return true;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (request.action != a11y::action::set_value || *max <= *min || std::isnan(request.value)) {
                return false;
            }

            const auto lower = static_cast<long double>(*min);
            const auto upper = static_cast<long double>(*max);
            set_fraction((request.value - lower) / (upper - lower));
            return true;
        }

        bool on_key(const key_event& event) override {
            if (event.type == key_event_type::release || *max <= *min || event.modifiers.control || event.modifiers.alt ||
                event.modifiers.super) {
                return false;
            }

            long double step = 0.01L;

            if (*step_count > 0) {
                step = 1 / step_intervals();
            } else if constexpr (std::integral<Value>) {
                step = 1 / (static_cast<long double>(*max) - *min);
            }

            const long double current = value_fraction(*value);
            switch (directed_key(event.key, layout_direction())) {
            case key::left:
            case key::down:
                set_fraction(current - step);
                return true;
            case key::right:
            case key::up:
                set_fraction(current + step);
                return true;
            case key::page_down:
                set_fraction(current - step * 10);
                return true;
            case key::page_up:
                set_fraction(current + step * 10);
                return true;
            case key::home:
                set_fraction(0);
                return true;
            case key::end:
                set_fraction(1);
                return true;
            default:
                return false;
            }
        }

        bool on_mouse(const mouse_event& event) override {
            switch (event.type) {
            case mouse_event_type::enter:
                return update_hover(event.position);
            case mouse_event_type::leave:
                return update_hover(false);
            case mouse_event_type::press:
                if (event.button != mouse_button::left || !contains(event.position) || *max <= *min || thumb_travel() <= 0) {
                    return false;
                }

                dragging = true;
                update_value(event.position.x);
                update_hover(event.position);
                return true;
            case mouse_event_type::move: {
                const bool changed = dragging && update_value(event.position.x);
                return update_hover(event.position) || changed;
            }
            case mouse_event_type::release: {
                if (event.button != mouse_button::left || !std::exchange(dragging, false)) {
                    return false;
                }

                const bool changed = update_value(event.position.x);
                return update_hover(event.position) || changed;
            }
            case mouse_event_type::cancel:
                dragging = false;
                return update_hover(false);
            default:
                return false;
            }
        }
    };
};
/** Deduces the slider value type from a signal. */
export template <class Value, class... Rest>
slider(signal<Value>, Rest...) -> slider<Value>;
/** Deduces the slider value type from a binding. */
export template <class Value, class... Rest>
slider(binding<Value>, Rest...) -> slider<Value>;
/** Deduces the slider value type from its plain initial value. */
export template <class Value, class... Rest>
slider(Value, Rest...) -> slider<Value>;

}
