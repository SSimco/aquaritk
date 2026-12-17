import aqr;
import std;

#include "pages.hpp"

namespace {

namespace example {

struct material_slider_style {
    float length = 280;
    float track_height = 16;
    float handle_height = 44;
    float corner_radius = 8;
    std::optional<aqr::color> active_track;
    std::optional<aqr::color> inactive_track;
    std::optional<aqr::color> handle;
    std::optional<aqr::color> indicator;
    std::optional<aqr::color> indicator_text;

    bool operator==(const material_slider_style&) const = default;
    static constexpr auto paint_fields() {
        return std::tuple{&material_slider_style::active_track, &material_slider_style::inactive_track, &material_slider_style::handle, &material_slider_style::indicator, &material_slider_style::indicator_text};
    }
};

material_slider_style resolve_style(material_slider_style style, const aqr::theme& source) {
    style.active_track = style.active_track.value_or(source.colors.accent);
    style.inactive_track = style.inactive_track.value_or(source.colors.track);
    style.handle = style.handle.value_or(source.colors.accent);
    style.indicator = style.indicator.value_or(source.colors.text);
    style.indicator_text = style.indicator_text.value_or(source.colors.surface);
    return style;
}

class material_slider_node : public aqr::styled_widget_node<material_slider_style> {
public:
    material_slider_node(aqr::binding<float> first, std::optional<aqr::binding<float>> second, float min, float max)
        : sources_{std::move(first), second}, min_(min), max_(max), range_(second.has_value()) {
        if (!std::isfinite(min) || !std::isfinite(max) || min >= max) {
            throw std::invalid_argument("Slider limits must be finite. The minimum must be less than the maximum.");
        }

        add_effect([this] {
            sources_[0].value()();

            if (range_) {
                sources_[1].value()();
            }

            invalidate_paint();
            invalidate_accessibility();
        });
        add_effect([this] {
            const auto current = state_signal()();

            if (current.disabled) {
                dragging_ = false;
            }
        });
    }

    void inspect(aqr::diagnostics& into) const override { into.kind(range_ ? "material_range_slider" : "material_slider"); }

    void set_steps(std::size_t count) {
        steps_ = count;
        invalidate_paint();
        invalidate_accessibility();
    }

    void set_vertical(bool value) {
        vertical_ = value;
        invalidate_layout();
        invalidate_accessibility();
    }

    void set_centered(bool value) {
        centered_ = value && !range_;
        invalidate_paint();
    }

    void set_show_value(bool value) {
        show_value_ = value;
        invalidate_layout();
    }

    void set_formatter(std::function<std::string(float)> format) {
        format_ = std::move(format);
        invalidate_paint();
        invalidate_accessibility();
    }

    std::function<void(float, float)> on_change;

protected:
    aqr::axis_constraints measure_width(float) override {
        return vertical_ ? aqr::axis_constraints{.min = cross_size(), .preferred = cross_size(), .max = cross_size()}
                         : aqr::axis_constraints{.min = 48, .preferred = std::max(48.f, style().length)};
    }

    aqr::axis_constraints measure_height(float, float) override {
        return vertical_ ? aqr::axis_constraints{.min = 48, .preferred = std::max(48.f, style().length)}
                         : aqr::axis_constraints{.min = cross_size(), .preferred = cross_size(), .max = cross_size()};
    }

    void paint(aqr::canvas& target) const override {
        const float length = travel();

        if (length <= 0 || track_area().width <= 0 || track_area().height <= 0) {
            return;
        }

        const auto values = current_values();
        const float first = length * fraction(values[0]);
        const float last = range_ ? length * fraction(values[1]) : first;
        const float gap = handle_width() / 2 + 6;

        if (range_) {
            paint_segment(target, 0, first - gap, false, true, false);
            paint_segment(target, first + gap, last - gap, true, false, false);
            paint_segment(target, last + gap, length, false, false, true);
        } else if (centered_) {
            const float middle = length / 2;
            paint_segment(target, 0, std::min(first - gap, middle), false, true, false);

            if (first > middle) {
                paint_segment(target, middle, first - gap, true, false, false);
            } else {
                paint_segment(target, first + gap, middle, true, false, false);
            }

            paint_segment(target, std::max(first + gap, middle), length, false, false, true);
        } else {
            paint_segment(target, 0, first - gap, true, true, false);
            paint_segment(target, first + gap, length, false, false, true);
        }

        paint_stops(target, first, last, gap);

        for (std::size_t index = 0; index < handle_count(); ++index) {
            const auto box = handle_bounds(index);
            const auto fill = disabled() ? theme().colors.text.with_alpha(0.38f) : *style().handle;
            target.fill_rounded_rect(box, handle_width() / 2, fill);

            if (index == active_ && focus_visible() && !disabled()) {
                paint_focus_ring(target, box, handle_width() / 2);
            }
        }

        if (show_value_ && !disabled() && (dragging_ || focus_visible())) {
            paint_value(target, values[active_]);
        }
    }

    bool focusable() const override { return true; }
    aqr::cursor_shape cursor() const override { return disabled() ? aqr::cursor_shape::arrow : aqr::cursor_shape::pointer; }

    void on_focus_change(bool focused) override {
        if (!focused) {
            dragging_ = false;
        }

        invalidate_paint();
    }

    void on_keyboard_focus(bool backward) override { select_handle(backward ? handle_count() - 1 : 0); }

    bool on_mouse(const aqr::mouse_event& event) override {
        if (event.type == aqr::mouse_event_type::cancel) {
            dragging_ = false;
            invalidate_paint();
            return true;
        }

        if (disabled() || travel() <= 0) {
            return false;
        }

        const auto alive = keep_alive();

        if (event.type == aqr::mouse_event_type::press) {
            if (event.button != aqr::mouse_button::left || !aqr::contains(track_area(), event.position)) {
                return false;
            }

            const float at = position_on_track(event.position);
            const auto values = current_values();

            if (range_) {
                const float lower = fraction(values[0]) * travel();
                const float upper = fraction(values[1]) * travel();
                const float first_distance = std::abs(at - lower);
                const float last_distance = std::abs(at - upper);

                if (first_distance == last_distance) {
                    select_handle(at < lower ? 0 : 1);
                } else {
                    select_handle(first_distance < last_distance ? 0 : 1);
                }
            }

            dragging_ = true;
            const float center = fraction(values[active_]) * travel();
            drag_offset_ = std::abs(at - center) <= 12 ? at - center : 0;
            set_fraction((at - drag_offset_) / travel());
            invalidate_paint();
            return true;
        }

        if (event.type == aqr::mouse_event_type::move && dragging_) {
            set_fraction((position_on_track(event.position) - drag_offset_) / travel());
            return true;
        }

        if (event.type == aqr::mouse_event_type::release && event.button == aqr::mouse_button::left && dragging_) {
            dragging_ = false;
            set_fraction((position_on_track(event.position) - drag_offset_) / travel());
            invalidate_paint();
            return true;
        }

        return false;
    }

    bool on_key(const aqr::key_event& event) override {
        if (disabled() || event.type == aqr::key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        if (event.key == aqr::key::tab && range_) {
            if ((!event.modifiers.shift && active_ == 0) || (event.modifiers.shift && active_ == 1)) {
                select_handle(1 - active_);
                return true;
            }

            return false;
        }

        const double step = steps_ ? 1.0 / static_cast<double>(steps_) : 0.01;
        const double current = fraction(current_values()[active_]);
        switch (event.key) {
        case aqr::key::left:
        case aqr::key::down:
            set_fraction(current - step);
            return true;
        case aqr::key::right:
        case aqr::key::up:
            set_fraction(current + step);
            return true;
        case aqr::key::page_down:
            set_fraction(current - step * 10);
            return true;
        case aqr::key::page_up:
            set_fraction(current + step * 10);
            return true;
        case aqr::key::home:
            set_fraction(0);
            return true;
        case aqr::key::end:
            set_fraction(1);
            return true;
        default:
            return false;
        }
    }

    bool describe_accessibility(aqr::a11y::node& into) const override {
        if (range_) {
            into.role = aqr::a11y::role::group;
        } else {
            describe_handle(into, 0);
        }

        return true;
    }

    void add_accessibility_parts(aqr::a11y::node& into, std::vector<std::pair<aqr::a11y::node_id, aqr::a11y::node>>& parts) const override {
        if (!range_) {
            return;
        }

        for (std::size_t index = 0; index < 2; ++index) {
            aqr::a11y::node part;
            describe_handle(part, index);
            part.name = index == 0 ? "Minimum" : "Maximum";
            into.children.push_back(handle_ids_[index]);
            parts.emplace_back(handle_ids_[index], std::move(part));
        }
    }

    std::optional<aqr::a11y::node_id> accessibility_focus() const override {
        return range_ ? std::optional(handle_ids_[active_]) : std::nullopt;
    }

    bool accessibility_action(const aqr::a11y::action_request& request) override {
        if (disabled()) {
            return false;
        }

        const auto alive = keep_alive();

        if (range_) {
            const auto found = std::ranges::find(handle_ids_, request.target);

            if (found == handle_ids_.end()) {
                return false;
            }

            select_handle(static_cast<std::size_t>(found - handle_ids_.begin()));
        }

        if (request.action == aqr::a11y::action::focus) {
            focus();
            return true;
        }

        if (request.action != aqr::a11y::action::set_value || !std::isfinite(request.value)) {
            return false;
        }

        set_fraction((request.value - min_) / (static_cast<double>(max_) - min_));
        return true;
    }

private:
    float target_size() const { return std::max({48.f, style().handle_height, style().track_height}); }
    float cross_size() const { return target_size(); }
    std::size_t handle_count() const { return range_ ? 2 : 1; }
    float handle_width() const { return !disabled() && (dragging_ || focus_visible()) ? 2.f : 4.f; }

    aqr::rect track_area() const { return content_bounds(); }

    float travel() const {
        const auto area = track_area();
        return std::max(0.f, (vertical_ ? area.height : area.width) - 4);
    }

    aqr::point point_at(float along, float across = 0) const {
        const auto area = track_area();
        return vertical_ ? aqr::point{area.x + area.width / 2 + across, area.y + area.height - 2 - along}
                         : aqr::point{area.x + 2 + along, area.y + area.height / 2 + across};
    }

    float position_on_track(aqr::point position) const {
        const auto start = point_at(0);
        return vertical_ ? start.y - position.y : position.x - start.x;
    }

    std::array<float, 2> current_values() const {
        const auto read = [this](std::size_t index) {
            const float value = aqr::untracked(*sources_[index]);
            return std::isfinite(value) ? std::clamp(value, min_, max_) : min_;
        };
        const float last = range_ ? read(1) : max_;
        return {std::min(read(0), last), last};
    }

    float fraction(float value) const { return static_cast<float>((static_cast<double>(value) - min_) / (static_cast<double>(max_) - min_)); }

    aqr::rect handle_bounds(std::size_t index) const {
        const auto center = point_at(travel() * fraction(current_values()[index]));
        const float width = handle_width();
        const float height = std::max(0.f, style().handle_height);
        return vertical_ ? aqr::rect{center.x - height / 2, center.y - width / 2, height, width}
                         : aqr::rect{center.x - width / 2, center.y - height / 2, width, height};
    }

    void select_handle(std::size_t index) {
        active_ = index;
        invalidate_paint();
        invalidate_accessibility();
    }

    void set_fraction(double value) {
        const auto alive = keep_alive();
        value = std::clamp(value, 0.0, 1.0);

        if (steps_) {
            const auto count = static_cast<double>(steps_);
            value = std::round(value * count) / count;
        }

        const auto before = current_values();
        float next = static_cast<float>(std::lerp(static_cast<double>(min_), static_cast<double>(max_), value));

        if (range_) {
            next = active_ == 0 ? std::min(next, before[1]) : std::max(next, before[0]);
        }

        if (before[active_] == next) {
            return;
        }

        sources_[active_]->set(next);
        const auto after = current_values();
        invalidate_paint();
        invalidate_accessibility();
        const auto notify = on_change;

        if (notify && before != after) {
            notify(after[0], range_ ? after[1] : after[0]);
        }
    }

    bool active_at(float at, float first, float last) const {
        if (range_) {
            return at >= first && at <= last;
        }

        return centered_ ? at >= std::min(first, travel() / 2) && at <= std::max(first, travel() / 2) : at <= first;
    }

    void paint_segment(aqr::canvas& target, float start, float end, bool active, bool outer_start, bool outer_end) const {
        start = std::clamp(start, 0.f, travel());
        end = std::clamp(end, 0.f, travel());
        const float height = std::max(0.f, style().track_height);

        if (end <= start || height <= 0) {
            return;
        }

        const float half = height / 2;
        const float limit = std::min(half, (end - start) / 2);
        const float left = std::clamp(outer_start ? style().corner_radius : 2.f, 0.f, limit);
        const float right = std::clamp(outer_end ? style().corner_radius : 2.f, 0.f, limit);
        const auto at = [this](float x, float y) { return point_at(x, y); };
        constexpr float k = 0.55228475f;
        const auto shape = aqr::path{}
                               .move_to(at(start + left, -half))
                               .line_to(at(end - right, -half))
                               .cubic_to(at(end - right + k * right, -half), at(end, -half + right - k * right), at(end, -half + right))
                               .line_to(at(end, half - right))
                               .cubic_to(at(end, half - right + k * right), at(end - right + k * right, half), at(end - right, half))
                               .line_to(at(start + left, half))
                               .cubic_to(at(start + left - k * left, half), at(start, half - left + k * left), at(start, half - left))
                               .line_to(at(start, -half + left))
                               .cubic_to(at(start, -half + left - k * left), at(start + left - k * left, -half), at(start + left, -half))
                               .close();
        const auto fill = disabled() ? theme().colors.text.with_alpha(active ? 0.38f : 0.12f)
                                     : (active ? *style().active_track : *style().inactive_track);
        target.fill_path(shape, fill);
    }

    void paint_stops(aqr::canvas& target, float first, float last, float gap) const {
        const auto stop = [&](float at) {
            if (std::abs(at - first) < gap + 2 || (range_ && std::abs(at - last) < gap + 2)) {
                return;
            }

            const bool active = active_at(at, first, last);
            const auto fill = disabled() ? theme().colors.text.with_alpha(active ? 0.12f : 0.38f)
                                         : (active ? *style().inactive_track : *style().active_track);
            target.fill_circle(point_at(at), 2, fill);
        };

        if (steps_) {
            const auto count = static_cast<std::size_t>(std::clamp(std::floor(travel() / 8), 1.f, 1024.f));
            const auto visible = std::min(steps_, count);
            const float inset = std::min(8.f, travel() / 2);

            for (std::size_t index = 0; index <= visible; ++index) {
                const double step = std::round(static_cast<double>(index) / static_cast<double>(visible) * static_cast<double>(steps_));
                stop(std::clamp(static_cast<float>(step / static_cast<double>(steps_)) * travel(), inset, travel() - inset));
            }
        } else {
            const float inset = std::min(8.f, travel() / 2);

            if (range_ || centered_) {
                stop(inset);
            }

            stop(travel() - inset);
        }
    }

    std::string value_text(float value) const { return format_ ? format_(value) : std::format("{:.0f}", value); }

    void paint_value(aqr::canvas& target, float value) const {
        const auto text = shape_text({.size = 14}, value_text(value), target.scale());
        const float width = std::max(48.f, text.width / target.scale() + 24);
        const auto handle = handle_bounds(active_);
        const auto area = content_bounds();
        aqr::rect box;

        if (vertical_) {
            const float y = std::clamp(handle.y + handle.height / 2 - 22, area.y, area.y + std::max(0.f, area.height - 44));
            box = {handle.x - 12 - width, y, width, 44};
        } else {
            const float x = std::clamp(handle.x + handle.width / 2 - width / 2, area.x, area.x + std::max(0.f, area.width - width));
            box = {x, handle.y - 56, width, 44};
        }

        target.fill_rounded_rect(box, 22, *style().indicator);
        const float height = (text.ascent + text.descent) / target.scale();
        target.draw_text({box.x + (width - text.width / target.scale()) / 2, box.y + (44 - height) / 2 + text.ascent / target.scale()}, text, *style().indicator_text);
    }

    void describe_handle(aqr::a11y::node& into, std::size_t index) const {
        const auto values = current_values();
        into.role = aqr::a11y::role::slider;
        into.orientation = vertical_ ? aqr::a11y::orientation::vertical : aqr::a11y::orientation::horizontal;
        into.value = aqr::a11y::range_value{
            .current = values[index],
            .min = range_ && index == 1 ? values[0] : min_,
            .max = range_ && index == 0 ? values[1] : max_,
            .step = steps_ ? (static_cast<double>(max_) - min_) / static_cast<double>(steps_) : 0
        };
        into.value_text = value_text(values[index]);
        into.focusable = true;
        into.disabled = disabled();
        into.bounds = handle_bounds(index);
        into.actions = {aqr::a11y::action::set_value, aqr::a11y::action::focus};
    }

    std::array<std::optional<aqr::binding<float>>, 2> sources_;
    float min_;
    float max_;
    bool range_;
    bool vertical_ = false;
    bool centered_ = false;
    bool show_value_ = true;
    bool dragging_ = false;
    float drag_offset_ = 0;
    std::size_t steps_ = 0;
    std::size_t active_ = 0;
    std::function<std::string(float)> format_;
    const std::array<aqr::a11y::node_id, 2> handle_ids_{aqr::a11y::new_node_id(), aqr::a11y::new_node_id()};
};

class material_slider : public aqr::styled_widget<material_slider, material_slider_style> {
public:
    material_slider(aqr::binding<float> value, float min, float max)
        : styled_widget(std::make_shared<material_slider_node>(std::move(value), std::nullopt, min, max)) {}

    material_slider(aqr::binding<float> lower, aqr::binding<float> upper, float min, float max)
        : styled_widget(std::make_shared<material_slider_node>(std::move(lower), std::move(upper), min, max)) {}

    material_slider steps(std::size_t count) const {
        node_as<material_slider_node>().set_steps(count);
        return *this;
    }

    material_slider vertical(bool value = true) const {
        node_as<material_slider_node>().set_vertical(value);
        return *this;
    }

    material_slider centered(bool value = true) const {
        node_as<material_slider_node>().set_centered(value);
        return *this;
    }

    material_slider show_value(bool value = true) const {
        node_as<material_slider_node>().set_show_value(value);
        return *this;
    }

    material_slider format_value(std::function<std::string(float)> format) const {
        node_as<material_slider_node>().set_formatter(std::move(format));
        return *this;
    }

    material_slider on_change(std::function<void(float)> handler) const {
        node_as<material_slider_node>().on_change = [handler = std::move(handler)](float value, float) {
            if (handler) {
                handler(value);
            }
        };
        return *this;
    }

    material_slider on_range_change(std::function<void(float, float)> handler) const {
        node_as<material_slider_node>().on_change = std::move(handler);
        return *this;
    }
};

}

struct preset_palette {
    aqr::color background;
    aqr::color surface;
    aqr::color control;
    aqr::color border;
    aqr::color text;
    aqr::color accent;
    aqr::color error;
};

aqr::theme_colors derive_colors(const preset_palette& palette, bool dark) {
    const auto white = aqr::rgb(0xffffff);
    const auto accent_hover = dark ? palette.accent.mix(white, 0.25f) : palette.accent.darker(0.2f);
    return {
        .text = palette.text,
        .control = palette.control,
        .control_hover = palette.control.mix(palette.text, 0.08f),
        .control_pressed = palette.control.mix(palette.text, 0.16f),
        .border = palette.border,
        .surface = palette.surface,
        .accent = palette.accent,
        .on_accent = dark ? palette.background : white,
        .track = palette.control.mix(palette.text, 0.2f),
        .background = palette.background,
        .accent_hover = accent_hover,
        .muted_text = palette.text.mix(palette.background, 0.35f),
        .disabled = palette.text.mix(palette.background, 0.6f),
        .selection = palette.accent.mix(palette.background, dark ? 0.6f : 0.75f),
        .error = palette.error,
        .selected_text = palette.text,
        .link = palette.accent,
        .link_hover = accent_hover,
    };
}

std::string_view preset_name(theme_preset preset) {
    switch (preset) {
    case theme_preset::standard:
        return "Standard";
    case theme_preset::ocean:
        return "Ocean";
    case theme_preset::forest:
        return "Forest";
    case theme_preset::ember:
        return "Ember";
    case theme_preset::paper:
        return "Paper";
    case theme_preset::high_contrast:
        return "High contrast";
    }

    return {};
}

aqr::element color_swatch(std::string name, aqr::color aqr::theme_colors::* field) {
    return aqr::column(
        aqr::draw(
            aqr::size{48, 32},
            [field](aqr::canvas& target, aqr::rect bounds, const aqr::theme& theme) {
                target.fill_rounded_rect(bounds, theme.small_corner_radius, theme.colors.*field);
                target.stroke_rounded_rect(bounds, theme.small_corner_radius, theme.border_width, theme.colors.border);
            }
        ),
        aqr::label(std::move(name)).style([] { return aqr::label_style{.text = {.fill = aqr::current_theme().colors.muted_text}}; })
    )
        .spacing(4);
}

aqr::element theme_swatches() {
    return aqr::flow(
        color_swatch("Background", &aqr::theme_colors::background),
        color_swatch("Surface", &aqr::theme_colors::surface),
        color_swatch("Control", &aqr::theme_colors::control),
        color_swatch("Border", &aqr::theme_colors::border),
        color_swatch("Text", &aqr::theme_colors::text),
        color_swatch("Accent", &aqr::theme_colors::accent),
        color_swatch("Selection", &aqr::theme_colors::selection),
        color_swatch("Error", &aqr::theme_colors::error)
    )
        .spacing(12);
}

aqr::theme material_theme(bool dark) {
    auto theme = dark ? aqr::dark_theme() : aqr::light_theme();
    theme.colors.accent = aqr::rgb(dark ? 0xd0bcff : 0x6750a4);
    theme.colors.track = aqr::rgb(dark ? 0x4a4458 : 0xe8def8);
    theme.colors.background = aqr::rgb(dark ? 0x141218 : 0xfef7ff);
    theme.colors.surface = theme.colors.background;
    theme.colors.text = aqr::rgb(dark ? 0xe6e0e9 : 0x1d1b20);
    return theme;
}

aqr::element theme_section(aqr::signal<theme_preset> preset, aqr::signal<bool> dark) {
    const aqr::signal volume = 50;
    const std::vector presets = {theme_preset::standard, theme_preset::ocean, theme_preset::forest, theme_preset::ember, theme_preset::paper, theme_preset::high_contrast};
    return aqr::column(
        aqr::radio_group(preset, presets, [](const theme_preset& value) { return std::string(preset_name(value)); }).horizontal().spacing(16),
        aqr::toggle_switch(dark).text("Dark mode"),
        aqr::label([preset, dark] {
            const auto theme = preset_theme(preset(), dark());
            return std::format("{} at {} px, corner radius {}, border width {}", theme.font_family, theme.font_size, theme.corner_radius, theme.border_width);
        }),
        theme_swatches(),
        aqr::label("Text in the theme's accent color").style([] { return aqr::label_style{.text = {.fill = aqr::current_theme().colors.accent}}; }),
        aqr::row(aqr::slider(volume, 0, 100).steps(10), aqr::label([volume] { return std::format("{}", volume()); })).spacing(8),
        aqr::text_input(std::string("Every window shares the theme"))
    )
        .spacing(12);
}

aqr::element local_theme_section(aqr::signal<theme_preset> preset, aqr::signal<bool> dark) {
    const aqr::signal alerting = false;
    return aqr::column(
        aqr::themed(
            [preset, dark] { return preset_theme(preset(), !dark()); },
            gallery_surface(
                aqr::column(aqr::label("This part uses the preset's opposite variant."), aqr::row(aqr::checkbox(true).text("Checked"), aqr::button("Button"), aqr::slider(30, 0, 100)).spacing(12))
                    .spacing(8)
            )
        ),
        aqr::button([alerting] { return alerting() ? std::string("Alert") : std::string("All clear"); })
            .style([alerting] {
                return alerting() ? aqr::button_style{.text = {.fill = aqr::rgb(0xffffff)}, .background = aqr::rgb(0xd93025), .border = aqr::rgb(0xa50e0e), .hover_background = aqr::rgb(0xb3261e)}
                                  : aqr::button_style{};
            })
            .on_click([alerting] { alerting.set(!alerting()); })
    )
        .spacing(12);
}

aqr::element custom_widget_section(aqr::signal<bool> dark) {
    using example::material_slider;
    const aqr::signal disabled = false;
    const aqr::signal continuous = 40.f;
    const aqr::signal discrete = 60.f;
    const aqr::signal centered = -25.f;
    const aqr::signal lower = 20.f;
    const aqr::signal upper = 80.f;
    const aqr::signal vertical = 50.f;
    const auto content =
        aqr::column(
            aqr::label("Drag a handle or select a value on the track. Use Tab and the arrow keys."),
            aqr::checkbox(disabled).text("Disable sliders"),
            aqr::row(
                aqr::column(
                    aqr::label("Standard"),
                    material_slider(continuous, 0, 100).accessible_name("Volume").format_value([](float value) { return std::format("{:.0f}%", value); }),
                    aqr::label("Discrete: 10 intervals"),
                    material_slider(discrete, 0, 100).steps(10).accessible_name("Level"),
                    aqr::label("Centered"),
                    material_slider(centered, -100, 100).centered().accessible_name("Balance"),
                    aqr::label("Range: 10 intervals"),
                    material_slider(lower, upper, 0, 100).steps(10).accessible_name("Selected range"),
                    aqr::label([=] {
                        return std::format("Volume: {:.0f}%   Level: {:.0f}   Balance: {:.0f}   Range: {:.0f}\u2013{:.0f}", continuous(), discrete(), centered(), lower(), upper());
                    })
                )
                    .spacing(4)
                    .min_width(460),
                aqr::column(
                    aqr::label("Vertical"),
                    material_slider(vertical, 0, 100).vertical().steps(10).height(240).accessible_name("Vertical level"),
                    aqr::label([=] { return std::format("{:.0f}", vertical()); })
                )
                    .spacing(12)
            )
                .spacing(36)
                .disabled(disabled)
        )
            .spacing(16);
    return aqr::themed([=] { return material_theme(dark()); }, gallery_surface(content));
}

}

aqr::theme preset_theme(theme_preset preset, bool dark) {
    auto theme = dark ? aqr::dark_theme() : aqr::light_theme();
    switch (preset) {
    case theme_preset::standard:
        break;
    case theme_preset::ocean:
        theme.colors = dark ? derive_colors({aqr::rgb(0x0b1a21), aqr::rgb(0x11252e), aqr::rgb(0x1a3540), aqr::rgb(0x3d6372), aqr::rgb(0xe0f2f7), aqr::rgb(0x5ec8e0), aqr::rgb(0xff8a80)}, true)
                            : derive_colors({aqr::rgb(0xf4f9fb), aqr::rgb(0xffffff), aqr::rgb(0xe3eff3), aqr::rgb(0xa9c4cf), aqr::rgb(0x0f2a36), aqr::rgb(0x0e7490), aqr::rgb(0xc0392b)}, false);
        theme.corner_radius = 12;
        theme.small_corner_radius = 8;
        break;
    case theme_preset::forest:
        theme.colors = dark ? derive_colors({aqr::rgb(0x141a13), aqr::rgb(0x1c241a), aqr::rgb(0x283326), aqr::rgb(0x4f5f4b), aqr::rgb(0xe4ecde), aqr::rgb(0x8fcf84), aqr::rgb(0xf2b8b5)}, true)
                            : derive_colors({aqr::rgb(0xf5f7f2), aqr::rgb(0xfcfdf9), aqr::rgb(0xe6ebdf), aqr::rgb(0xb3bfa6), aqr::rgb(0x1f2a1c), aqr::rgb(0x3f7d3a), aqr::rgb(0xb3261e)}, false);
        theme.corner_radius = 4;
        theme.small_corner_radius = 2;
        break;
    case theme_preset::ember:
        theme.colors = dark ? derive_colors({aqr::rgb(0x1c1410), aqr::rgb(0x261b15), aqr::rgb(0x35261d), aqr::rgb(0x6b4b3a), aqr::rgb(0xf7e6da), aqr::rgb(0xfb923c), aqr::rgb(0xfda4af)}, true)
                            : derive_colors({aqr::rgb(0xfff8f3), aqr::rgb(0xffffff), aqr::rgb(0xfbe9dd), aqr::rgb(0xe0b9a0), aqr::rgb(0x2d1a10), aqr::rgb(0xc2410c), aqr::rgb(0x9f1239)}, false);
        theme.corner_radius = 0;
        theme.small_corner_radius = 0;
        theme.border_width = 2;
        break;
    case theme_preset::paper:
        theme.colors = dark ? derive_colors({aqr::rgb(0x221e19), aqr::rgb(0x2b2620), aqr::rgb(0x38322a), aqr::rgb(0x5e5446), aqr::rgb(0xe8dfcf), aqr::rgb(0xd8a86a), aqr::rgb(0xf0a08f)}, true)
                            : derive_colors({aqr::rgb(0xf6f1e7), aqr::rgb(0xfbf8f1), aqr::rgb(0xece4d4), aqr::rgb(0xc9bba0), aqr::rgb(0x3b3226), aqr::rgb(0x8a5a2b), aqr::rgb(0xa23b2a)}, false);
        theme.font_family = "serif";
        theme.font_size = 15;
        theme.corner_radius = 3;
        theme.small_corner_radius = 2;
        break;
    case theme_preset::high_contrast:
        theme.colors = dark ? derive_colors({aqr::rgb(0x000000), aqr::rgb(0x000000), aqr::rgb(0x000000), aqr::rgb(0xffffff), aqr::rgb(0xffffff), aqr::rgb(0xffff00), aqr::rgb(0xff6060)}, true)
                            : derive_colors({aqr::rgb(0xffffff), aqr::rgb(0xffffff), aqr::rgb(0xffffff), aqr::rgb(0x000000), aqr::rgb(0x000000), aqr::rgb(0x0000c8), aqr::rgb(0xb00000)}, false);
        theme.colors.muted_text = theme.colors.text;
        theme.font_size = 16;
        theme.border_width = 2;
        theme.focus_ring_width = 3;
        break;
    }

    return theme;
}

aqr::element theming_page(aqr::signal<theme_preset> preset, aqr::signal<bool> dark) {
    return gallery_page({
        gallery_section("Application theme", theme_section(preset, dark)),
        gallery_section("Local themes and styles from signals", local_theme_section(preset, dark)),
        gallery_section("Material 3 slider, a custom widget", custom_widget_section(dark)),
    });
}
