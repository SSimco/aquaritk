export module aqr.controls:time_picker;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :control_metrics;
import :field;

namespace aqr {

/** Appearance and spacing of the segmented time picker. */
export struct time_picker_style {
    using theme_type = control_metrics;

    text_style text;
    std::optional<insets> padding;
    std::optional<float> corner_radius;
    std::optional<float> border_width;
    std::optional<color> background;
    std::optional<color> border;
    std::optional<color> focus_border;
    std::optional<color> segment;
    std::optional<color> segment_text;
    std::optional<color> disabled;
    float segment_padding = 2;

    bool operator==(const time_picker_style&) const = default;
    /** Lists the time picker style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&time_picker_style::corner_radius, &time_picker_style::border_width, &time_picker_style::background, &time_picker_style::border, &time_picker_style::focus_border, &time_picker_style::segment, &time_picker_style::segment_text, &time_picker_style::disabled}, nested_paint_fields(&time_picker_style::text)); }
};

/** Fills unset time picker styles from the theme and control metrics. */
export time_picker_style resolve_style(time_picker_style style, const theme& source, const control_metrics& metrics) {
    style.text = resolve_style(std::move(style.text), source);
    style.padding = style.padding.value_or(metrics.field_padding);
    style.corner_radius = style.corner_radius.value_or(source.small_corner_radius);
    style.border_width = style.border_width.value_or(source.border_width);
    style.background = style.background.value_or(source.colors.surface);
    style.border = style.border.value_or(source.colors.border);
    style.focus_border = style.focus_border.value_or(source.colors.accent);
    style.segment = style.segment.value_or(source.colors.selection);
    style.segment_text = style.segment_text.value_or(source.colors.selected_text);
    style.disabled = style.disabled.value_or(source.colors.disabled);
    return style;
}

/** Edits a time in separate keyboard-selectable segments. */
export class time_picker : public styled_widget<time_picker, time_picker_style> {
public:
    /** Identifies a part of the displayed time that can be edited separately. */
    enum class segment {
        hours,
        minutes,
        period,
    };

    /** Creates a picker with its own initial time, in minutes since midnight. */
    explicit time_picker(std::chrono::minutes value) : time_picker(signal<std::chrono::minutes>(value)) {}

    /** Creates a picker that reads and writes a time in minutes since midnight. */
    explicit time_picker(binding<std::chrono::minutes> value)
        : styled_widget(std::make_shared<state>(std::move(value))) {}

    /** Overrides the locale's 12-hour or 24-hour notation. */
    time_picker hour_cycle(value_source<aqr::hour_cycle> auto source) const {
        auto result = *this;
        auto& current = node_as<state>();
        current.cycle_override = as_value_factory<aqr::hour_cycle>(std::move(source));
        current.bind_display();
        return result;
    }

    /** Overrides the locale's AM and PM labels. */
    time_picker period_names(value_source<std::string> auto am, value_source<std::string> auto pm) const {
        auto result = *this;
        auto& current = node_as<state>();
        current.am_override = as_value_factory<std::string>(std::move(am));
        current.pm_override = as_value_factory<std::string>(std::move(pm));
        current.bind_display();
        return result;
    }

    /** Calls the handler after the picker changes the time. */
    time_picker on_change(std::function<void(std::chrono::minutes)> handler) const {
        auto result = *this;
        node_as<state>().on_change = std::make_shared<std::function<void(std::chrono::minutes)>>(std::move(handler));
        return result;
    }

    /** Returns the segment currently selected for editing. */
    segment active_segment() const { return node_as<state>().active; }

    /** Returns the bounds of the requested segment, if it is displayed. */
    std::optional<rect> segment_bounds(segment part) const { return node_as<state>().segment_bounds(part); }

private:
    struct state : styled_widget_node<time_picker_style> {
        explicit state(binding<std::chrono::minutes> value)
            : value(std::move(value)) {
            bind_display();
            add_effect([this] {
                std::array names{translate_builtin("time_hours", "Hours"), translate_builtin("time_minutes", "Minutes"), translate_builtin("time_period", "AM or PM")};

                if (segment_names != names) {
                    segment_names = std::move(names);
                    invalidate_accessibility();
                }
            });
        }

        binding<std::chrono::minutes> value;
        std::function<aqr::hour_cycle()> cycle_override;
        std::function<std::string()> am_override;
        std::function<std::string()> pm_override;
        std::shared_ptr<std::function<void(std::chrono::minutes)>> on_change;
        std::optional<effect> display_binding;
        int hours = 0;
        int minutes = 0;
        aqr::hour_cycle cycle = aqr::hour_cycle::h24;
        std::string am = default_locale().am;
        std::string pm = default_locale().pm;
        aqr::locale conventions = default_locale();
        detail::clock_text displayed_time = detail::format_clock_text(std::chrono::minutes{0}, cycle, am, pm, conventions);
        segment active = segment::hours;
        std::optional<int> pending;
        std::array<shaped_text, 3> shaped;
        shaped_text separator;
        shaped_text space;
        float digits_width = 0;
        float period_width = 0;
        float line_height = 0;
        float scale = 1;
        std::array<std::string, 3> segment_names;
        const std::array<a11y::node_id, 3> segment_ids{a11y::new_node_id(), a11y::new_node_id(), a11y::new_node_id()};

        void inspect(diagnostics& into) const override { into.kind("time_picker").add("text", display_text()).flag("disabled", disabled()); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::group;
            into.value_text = display_text();
            into.active_descendant = accessibility_focus();
            return true;
        }

        std::optional<a11y::node_id> accessibility_focus() const override { return segment_ids.at(std::to_underlying(active)); }

        a11y::range_value segment_range(segment part) const {
            switch (part) {
            case segment::hours:
                if (cycle == aqr::hour_cycle::h12) {
                    return {static_cast<double>(hours % 12 == 0 ? 12 : hours % 12), 1, 12, 1};
                }

                return {static_cast<double>(hours), 0, 23, 1};
            case segment::minutes:
                return {static_cast<double>(minutes), 0, 59, 1};
            case segment::period:
                return {hours < 12 ? 0.0 : 1.0, 0, 1, 1};
            }
            return {};
        }

        void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
            const auto order = segment_order();

            for (const auto part : std::span(order).first(segment_count())) {
                const auto index = std::to_underlying(part);
                const auto& name = segment_names.at(index);
                a11y::node child{
                    .role = a11y::role::spin_button,
                    .name = into.name.empty() ? name : std::format("{}, {}", into.name, name),
                    .value = segment_range(part),
                    .value_text = segment_text(part),
                    .focusable = !disabled(),
                    .disabled = disabled(),
                    .bounds = segment_bounds(part).value_or(rect{}),
                    .actions = {a11y::action::set_value},
                };
                const auto id = segment_ids.at(index);
                into.children.push_back(id);
                parts.emplace_back(id, std::move(child));
            }
        }

        bool accessibility_action(const a11y::action_request& request) override {
            const auto ids = std::span(segment_ids).first(segment_count());
            const auto found = std::ranges::find(ids, request.target);

            if (found == ids.end()) {
                return false;
            }

            const auto part = static_cast<segment>(found - ids.begin());

            if (request.action == a11y::action::focus) {
                focus();
                return select(part);
            }

            if (request.action != a11y::action::set_value || !std::isfinite(request.value)) {
                return false;
            }

            const auto range = segment_range(part);
            const auto next = static_cast<int>(std::round(std::clamp(request.value, range.min, range.max)));
            switch (part) {
            case segment::hours:
                return set_time(cycle == aqr::hour_cycle::h24 ? next : next % 12 + hours / 12 * 12, minutes);
            case segment::minutes:
                return set_time(hours, next);
            case segment::period:
                return set_time(hours % 12 + next * 12, minutes);
            }
            return false;
        }

        std::string display_text() const { return displayed_time.text(conventions); }

        void bind_display() {
            display_binding.reset();
            display_binding.emplace([this] {
                const auto current = value();
                detail::require(current >= std::chrono::minutes{0} && current < std::chrono::hours{24}, "A time of day must be from midnight to before the next one.");
                const auto& next_conventions = current_locale();
                const auto next_cycle = cycle_override ? cycle_override() : next_conventions.hour_cycle;
                auto next_am = am_override ? am_override() : next_conventions.am;
                auto next_pm = pm_override ? pm_override() : next_conventions.pm;
                const int next_hours = static_cast<int>(current.count() / 60);
                const int next_minutes = static_cast<int>(current.count() % 60);
                const bool layout = next_cycle != cycle || next_am != am || next_pm != pm || next_conventions != conventions;

                if (next_hours == hours && next_minutes == minutes && !layout) {
                    return;
                }

                displayed_time = detail::format_clock_text(current, next_cycle, next_am, next_pm, next_conventions);
                conventions = next_conventions;
                hours = next_hours;
                minutes = next_minutes;
                cycle = next_cycle;
                am = std::move(next_am);
                pm = std::move(next_pm);

                if (cycle == aqr::hour_cycle::h24 && active == segment::period) {
                    active = segment::minutes;
                }

                if (layout) {
                    invalidate_layout();
                } else {
                    invalidate_paint();
                }
            });
        }

        std::size_t segment_count() const { return cycle == aqr::hour_cycle::h12 ? 3 : 2; }

        std::array<segment, 3> segment_order() const {
            return segment_count() == 3 && conventions.day_period_first
                       ? std::array{segment::period, segment::hours, segment::minutes}
                       : std::array{segment::hours, segment::minutes, segment::period};
        }

        std::string segment_text(segment part) const {
            switch (part) {
            case segment::hours:
                return displayed_time.hours;
            case segment::minutes:
                return displayed_time.minutes;
            case segment::period:
                return displayed_time.period.value_or("");
            }
            return {};
        }

        aqr::size natural_size(float new_scale) override {
            const auto& style = this->style();
            scale = new_scale;
            separator = shape_text(style.text, conventions.time_separator, scale);
            space = shape_text(style.text, conventions.day_period_separator, scale);
            const auto zeros = shape_text(style.text, detail::localize_digits("00", detail::calendar_digits(conventions)), scale);
            digits_width = zeros.width / scale + style.segment_padding * 2;
            period_width = std::max(shape_text(style.text, am, scale).width, shape_text(style.text, pm, scale).width) / scale +
                           style.segment_padding * 2;
            float width = digits_width * 2 + separator.width / scale;

            if (cycle == aqr::hour_cycle::h12) {
                width += space.width / scale + period_width;
            }

            line_height = (zeros.ascent + zeros.descent) / scale;
            return grown_by({width, line_height}, *style.padding);
        }

        std::optional<rect> segment_bounds(segment part) const {
            const rect area = shrunk_by(content_bounds(), *style().padding, layout_direction());
            float x = area.x;
            const auto order = segment_order();

            for (std::size_t index = 0; index < segment_count(); ++index) {
                const auto current = order.at(index);
                const float width = current == segment::period ? period_width : digits_width;

                if (current == part) {
                    return rect{x, area.y, width, area.height};
                }

                x += width;

                if (index + 1 < segment_count()) {
                    const bool period_gap = current == segment::period || order.at(index + 1) == segment::period;
                    x += (period_gap ? space.width : separator.width) / scale;
                }
            }

            return std::nullopt;
        }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const bool focused = has_focus();
            target.fill_rounded_rect(bounds(), *style.corner_radius, *style.background);
            target.stroke_rounded_rect(bounds(), *style.corner_radius, *style.border_width, focused ? *style.focus_border : *style.border);
            const color fill = disabled() ? *style.disabled : *style.text.fill;
            const auto draw = [&](rect box, const std::string& text, color ink) {
                const auto shape = shape_text(style.text, text, scale);
                target.draw_text({box.x + (box.width - shape.width / scale) / 2, box.y + (box.height - line_height) / 2 + shape.ascent / scale}, shape, ink);
            };

            for (std::size_t index = 0; index < segment_count(); ++index) {
                const auto part = static_cast<segment>(index);
                const rect box = *segment_bounds(part);

                const bool current = focused && part == active;

                if (current) {
                    target.fill_rounded_rect(box, *style.corner_radius / 2, *style.segment);
                }

                draw(box, segment_text(part), current ? *style.segment_text : fill);
            }

            const rect hours_box = *segment_bounds(segment::hours);
            draw({hours_box.x + hours_box.width, hours_box.y, separator.width / scale, hours_box.height}, conventions.time_separator, fill);

            if (segment_count() == 3) {
                const auto before = *segment_bounds(conventions.day_period_first ? segment::period : segment::minutes);
                draw({before.x + before.width, before.y, space.width / scale, before.height}, conventions.day_period_separator, fill);
            }
        }

        bool focusable() const override { return true; }

        void on_focus_change(bool focused) override {
            pending.reset();

            if (!focused) {
                active = segment::hours;
            }

            invalidate_paint();
        }

        bool on_mouse(const mouse_event& event) override {
            if (event.type != mouse_event_type::press || event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            for (std::size_t index = 0; index < segment_count(); ++index) {
                const auto part = static_cast<segment>(index);

                if (aqr::contains(*segment_bounds(part), event.position)) {
                    select(part);
                }
            }

            return true;
        }

        bool on_key(const key_event& event) override {
            if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            const auto order = segment_order();
            const auto segments = std::span(order).first(segment_count());
            const auto selected = std::ranges::find(segments, active);
            switch (event.key) {
            case key::left:
                return selected != segments.end() && selected != segments.begin() && select(*std::prev(selected));
            case key::right:
                return selected != segments.end() && std::next(selected) != segments.end() && select(*std::next(selected));
            case key::up:
                return step(1);
            case key::down:
                return step(-1);
            default:
                break;
            }

            const auto text = detail::ascii_digits(event.text, detail::calendar_digits(conventions));

            if (text.size() == 1 && text.front() >= '0' && text.front() <= '9') {
                return type_digit(text.front() - '0');
            }

            if (active != segment::period) {
                return false;
            }

            const bool morning = starts_period(am, event.text);

            if (morning == starts_period(pm, event.text)) {
                return false;
            }

            return set_time(hours % 12 + (morning ? 0 : 12), minutes);
        }

        static bool starts_period(std::string_view word, std::string_view typed) {
            const auto lower = [](char letter) { return static_cast<char>(std::tolower(static_cast<unsigned char>(letter))); };

            if (typed.empty() || word.size() < typed.size()) {
                return false;
            }

            if (typed.size() == 1) {
                return lower(word.front()) == lower(typed.front());
            }

            return word.starts_with(typed);
        }

        bool select(segment part) {
            pending.reset();

            if (std::exchange(active, part) != part) {
                invalidate_paint();
            }

            return true;
        }

        bool step(int direction) {
            pending.reset();
            switch (active) {
            case segment::hours:
                return set_time((hours + direction + 24) % 24, minutes);
            case segment::minutes:
                return set_time(hours, (minutes + direction + 60) % 60);
            case segment::period:
                return set_time((hours + 12) % 24, minutes);
            }
            return true;
        }

        bool type_digit(int digit) {
            if (active == segment::period) {
                return true;
            }

            const bool twelve = cycle == aqr::hour_cycle::h12;
            const int limit = active == segment::minutes ? 59 : (twelve ? 12 : 23);
            const int first = std::exchange(pending, std::nullopt).value_or(-1);
            int typed = digit;
            bool complete = digit * 10 > limit;

            if (first >= 0 && first * 10 + digit <= limit && !(twelve && active == segment::hours && first * 10 + digit == 0)) {
                typed = first * 10 + digit;
                complete = true;
            }

            if (!complete) {
                pending = digit;
            }

            if (active == segment::minutes) {
                set_time(hours, typed);
            } else if (!twelve) {
                set_time(typed, minutes);
            } else if (typed != 0) {
                set_time(typed % 12 + (hours >= 12 ? 12 : 0), minutes);
            }

            const auto next_segment = std::to_underlying(active) + 1;

            if (complete && std::cmp_less(next_segment, segment_count())) {
                active = static_cast<segment>(next_segment);
            }

            invalidate_paint();
            return true;
        }

        bool set_time(int next_hours, int next_minutes) {
            const std::chrono::minutes next{next_hours * 60 + next_minutes};

            if (untracked([&] { return value(); }) == next) {
                return true;
            }

            value.set(next);
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, next);
            }

            return true;
        }
    };
};

}
