export module aqr.controls:progress;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Chooses a progress bar or circular indicator. */
export enum class progress_shape {
    bar,
    circle,
};

/** Appearance, size, and motion of progress indicators. */
export struct progress_style {
    using theme_type = control_metrics;

    std::optional<float> length;
    std::optional<float> diameter;
    std::optional<float> thickness;
    std::optional<color> track;
    std::optional<color> fill;
    std::optional<aqr::motion> motion;
    std::optional<std::chrono::milliseconds> period;

    bool operator==(const progress_style&) const = default;
    /** Lists the progress style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&progress_style::track, &progress_style::fill, &progress_style::motion, &progress_style::period}; }
};

/** Fills unset progress styles from the theme and control metrics. */
export progress_style resolve_style(progress_style style, const theme& source, const control_metrics& metrics) {
    return {
        .length = style.length.value_or(metrics.field_width),
        .diameter = style.diameter.value_or(metrics.progress_diameter),
        .thickness = style.thickness.value_or(metrics.track_height),
        .track = style.track.value_or(source.colors.track),
        .fill = style.fill.value_or(source.colors.accent),
        .motion = std::move(style.motion).value_or(metrics.progress_motion),
        .period = style.period.value_or(metrics.progress_period),
    };
}

/** Displays a fraction completed or an indeterminate animation when the total work is unknown. */
export class progress_indicator : public styled_widget<progress_indicator, progress_style> {
public:
    /** Starts an indeterminate indicator without a progress value. */
    progress_indicator() : styled_widget(std::make_shared<state>([] { return 0.0f; }, true)) {}

    /** Shows determinate progress from a value source. */
    explicit progress_indicator(value_source<float> auto value)
        : styled_widget(std::make_shared<state>(as_value_factory<float>(std::move(value)), false)) {}

    /** Switches between determinate progress and indeterminate animation. */
    progress_indicator indeterminate(value_source<bool> auto source) const {
        auto result = *this;
        auto& state = node_as<progress_indicator::state>();
        state.indeterminate.bind(state, as_value_factory<bool>(std::move(source)));
        return result;
    }

    /** Returns whether the indicator is in indeterminate mode. */
    bool indeterminate() const { return *node_as<state>().indeterminate; }

    /** Makes the indicator shape follow the supplied source. */
    progress_indicator shape(value_source<progress_shape> auto source) const {
        auto result = *this;
        auto& state = node_as<progress_indicator::state>();
        state.shape.bind(state, as_value_factory<progress_shape>(std::move(source)));
        return result;
    }

    /** Returns whether the indicator is drawn as a bar or a circle. */
    progress_shape shape() const { return *node_as<state>().shape; }

    /** Returns the current progress fraction, bounded to 0–1. */
    float value() const { return *node_as<state>().value; }

private:
    struct state : styled_widget_node<progress_style> {
        state(std::function<float()> source, bool indeterminate)
            : source(std::move(source)),
              value(clamped(untracked(this->source))),
              shown(*value),
              indeterminate(indeterminate) {
            value.bind(*this, [this] { return clamped(this->source()); }, [this](float next) { shown.animate_to(next, *style().motion); });
            shown_binding.emplace([this] {
                shown();
                invalidate_paint();
            });
            reduced_motion.bind(*this, [] { return system_preferences().reduced_motion(); });
        }

        std::function<float()> source;
        node_property<float, invalidation::paint> value;
        animated<float> shown;
        std::optional<effect> shown_binding;
        node_property<bool, invalidation::paint> indeterminate;
        node_property<bool, invalidation::paint> reduced_motion;
        node_property<progress_shape, invalidation::layout> shape{progress_shape::bar};
        std::optional<std::chrono::steady_clock::time_point> first_frame;
        std::chrono::duration<float> elapsed{};
        mutable bool painted = false;
        aqr::ticker ticker{[this](std::chrono::steady_clock::time_point now) {
            if (!std::exchange(painted, false) || !*indeterminate) {
                return false;
            }

            if (!first_frame) {
                first_frame = now;
            }

            elapsed = now - *first_frame;
            invalidate_paint();
            return true;
        }};

        static float clamped(float next) {
            detail::require(!std::isnan(next), "Progress must be a number.");
            return std::clamp(next, 0.0f, 1.0f);
        }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::progress_bar;

            if (!*indeterminate) {
                into.value = a11y::range_value{.current = *value, .min = 0, .max = 1, .step = 0};
            }

            return true;
        }

        void inspect(diagnostics& into) const override {
            into.kind("progress_indicator");

            if (*indeterminate) {
                into.add("value", diagnostic_symbol{"indeterminate"});
            } else {
                into.add("value", *value);
            }

            into.flag("circle", *shape == progress_shape::circle);
        }

        void on_unmount() override { ticker.stop(); }

        aqr::size natural_size(float) override {
            const auto& style = this->style();

            if (*shape == progress_shape::circle) {
                return {*style.diameter, *style.diameter};
            }

            return {*style.length, *style.thickness};
        }

        float cycle(float periods) const {
            const float period = std::chrono::duration<float>(*style().period).count() * periods;

            if (period <= 0) {
                return 0;
            }

            return std::fmod(elapsed.count(), period) / period;
        }

        void paint(canvas& target) const override {
            const bool moving = *indeterminate && !*reduced_motion;

            if (moving) {
                painted = true;
                ticker.start();
            }

            if (*shape == progress_shape::circle) {
                paint_circle(target, moving);
            } else {
                paint_bar(target, moving);
            }
        }

        void paint_bar(canvas& target, bool moving) const {
            const auto& style = this->style();
            const rect area = content_bounds();
            const float thickness = std::min(*style.thickness, area.height);
            const rect track{area.x, area.y + (area.height - thickness) / 2, area.width, thickness};
            target.fill_rounded_rect(track, thickness / 2, *style.track);

            float from = 0;
            float to = shown();

            if (*indeterminate) {
                constexpr float segment = 0.4f;
                from = moving ? ease_in_out(cycle(1)) * (1 + segment) - segment : (1 - segment) / 2;
                to = from + segment;
            }

            from = std::max(from, 0.0f);
            to = std::min(to, 1.0f);

            if (to <= from) {
                return;
            }

            const rect fill = directed({track.x + track.width * from, track.y, track.width * (to - from), thickness}, track, layout_direction());
            target.fill_rounded_rect(fill, thickness / 2, *style.fill);
        }

        void paint_circle(canvas& target, bool moving) const {
            const auto& style = this->style();
            constexpr float turn = 2 * std::numbers::pi_v<float>;
            const rect area = content_bounds();
            const float diameter = std::min(area.width, area.height);
            const float thickness = std::min(*style.thickness, diameter / 2);
            const point center{area.x + area.width / 2, area.y + area.height / 2};
            const float radius = (diameter - thickness) / 2;
            target.stroke_arc(center, radius, 0, turn, thickness, *style.track);

            if (!*indeterminate) {
                if (shown() > 0) {
                    target.stroke_arc(center, radius, 0, turn * shown(), thickness, *style.fill);
                }

                return;
            }

            if (!moving) {
                target.stroke_arc(center, radius, -turn / 8, turn / 4, thickness, *style.fill);
                return;
            }

            const float sweep = 0.1f + 0.6f * (0.5f - 0.5f * std::cos(turn * cycle(2)));
            target.stroke_arc(center, radius, turn * cycle(1), turn * sweep, thickness, *style.fill);
        }
    };
};

}
