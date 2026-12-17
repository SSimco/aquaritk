export module aqr.controls:color_picker;

import std;
import aqr.core;
import aqr.gfx;
import aqr.image;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :field;
import :button;
import :text_input;
import :number_input;

namespace aqr {

namespace detail {

struct color_part_source {
    std::function<hsv()> value;
    std::function<void(hsv)> set;
    std::function<const color_editor_style&()> style;
};

bool same_bytes(color left, color right) {
    return to_byte(left.r) == to_byte(right.r) && to_byte(left.g) == to_byte(right.g) && to_byte(left.b) == to_byte(right.b) &&
           to_byte(left.a) == to_byte(right.a);
}

void paint_swatch(canvas& target, rect area, float radius, color fill, const color_editor_style& style) {
    if (fill.a < 1) {
        target.fill_checkerboard(area, radius, style.checker_size, *style.checker_light, *style.checker_dark);
    }

    target.fill_rounded_rect(area, radius, fill);
    target.stroke_rounded_rect(area, radius, 1, *style.swatch_border);
}

void paint_color_thumb(canvas& target, point center, color fill, const color_editor_style& style) {
    target.fill_circle(center, style.thumb_radius + 1, *style.thumb_shadow);
    target.fill_circle(center, style.thumb_radius, *style.thumb);
    target.fill_circle(center, std::max(style.thumb_radius - style.thumb_width, 0.0f), fill);
}

class color_part_node : public widget_node {
public:
    explicit color_part_node(color_part_source source) : source_(std::move(source)) {
        add_effect([this] {
            const auto alive = keep_alive();
            const hsv next = source_.value();

            if (std::exchange(value_, next) != next) {
                invalidate_paint();
            }
        });
    }

    hsv value() const { return value_; }

    bool focusable() const override { return true; }

    void on_focus_change(bool) override { invalidate_paint(); }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::press:
            if (event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            dragging_ = true;
            set(at(event.position));
            return true;
        case mouse_event_type::move:
            return dragging_ && set(at(event.position));
        case mouse_event_type::release:
            if (event.button != mouse_button::left || !std::exchange(dragging_, false)) {
                return false;
            }

            set(at(event.position));
            return true;
        case mouse_event_type::cancel:
            dragging_ = false;
            return false;
        default:
            return false;
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        constexpr float step = 0.01f;
        switch (event.key) {
        case key::left:
            set(moved(value_, -step, 0));
            return true;
        case key::right:
            set(moved(value_, step, 0));
            return true;
        case key::up:
            set(moved(value_, 0, step));
            return true;
        case key::down:
            set(moved(value_, 0, -step));
            return true;
        case key::page_up:
            set(moved(value_, 0, step * 10));
            return true;
        case key::page_down:
            set(moved(value_, 0, -step * 10));
            return true;
        case key::home:
            set(moved(value_, -1, -1));
            return true;
        case key::end:
            set(moved(value_, 1, 1));
            return true;
        default:
            return false;
        }
    }

protected:
    const color_editor_style& style() const { return source_.style(); }

    virtual hsv at(point position) const = 0;

    virtual hsv moved(hsv from, float across, float up) const = 0;

    void paint_focus(canvas& target, point center) const {
        const float radius = style().thumb_radius;

        if (focus_visible()) {
            paint_focus_ring(target, {center.x - radius, center.y - radius, radius * 2, radius * 2}, radius, style().focus_ring);
        }
    }

    bool set(hsv next) {
        if (next == value_) {
            return false;
        }

        value_ = next;
        invalidate_paint();
        source_.set(next);
        return true;
    }

private:
    color_part_source source_;
    hsv value_;
    bool dragging_ = false;
};

class color_spectrum_node : public color_part_node {
public:
    using color_part_node::color_part_node;

    void inspect(diagnostics& into) const override { into.kind("color_spectrum"); }

    aqr::size natural_size(float) override { return {style().width, style().spectrum_height}; }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::group;
        into.active_descendant = accessibility_focus();
        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        const auto add = [&](a11y::node_id id, const std::string& name, float fraction, a11y::orientation orientation) {
            const double percentage = std::round(fraction * 100);
            into.children.push_back(id);
            parts.emplace_back(id, a11y::node{
                                       .role = a11y::role::slider,
                                       .name = name,
                                       .value = a11y::range_value{.current = percentage, .min = 0, .max = 100, .step = 1},
                                       .value_text = std::format("{:.0f}%", percentage),
                                       .orientation = orientation,
                                       .focusable = !disabled(),
                                       .disabled = disabled(),
                                       .bounds = content_bounds(),
                                       .actions = {a11y::action::set_value},
                                   });
        };
        add(saturation_id_, translate_builtin("color_saturation", "Saturation"), value().s, a11y::orientation::horizontal);
        add(brightness_id_, translate_builtin("color_brightness", "Brightness"), value().v, a11y::orientation::vertical);
    }

    std::optional<a11y::node_id> accessibility_focus() const override { return brightness_ ? brightness_id_ : saturation_id_; }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.target != saturation_id_ && request.target != brightness_id_) {
            return false;
        }

        const bool brightness = request.target == brightness_id_;

        if (request.action == a11y::action::focus) {
            focus();
            select_axis(brightness);
            return true;
        }

        if (request.action != a11y::action::set_value || !std::isfinite(request.value)) {
            return false;
        }

        auto next = value();
        (brightness ? next.v : next.s) = static_cast<float>(std::clamp(request.value, 0.0, 100.0) / 100);
        set(next);
        return true;
    }

    void on_keyboard_focus(bool backward) override { select_axis(backward); }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::press && event.key == key::tab && !event.modifiers.control && !event.modifiers.alt && !event.modifiers.super &&
            brightness_ == event.modifiers.shift) {
            select_axis(!brightness_);
            return true;
        }

        return color_part_node::on_key(event);
    }

    point thumb_center() const {
        const rect area = content_bounds();
        return {area.x + value().s * area.width, area.y + (1 - value().v) * area.height};
    }

    void paint(canvas& target) const override {
        const hsv shown = value();
        target.fill_saturation_value(content_bounds(), style().corner_radius, shown.h);
        const point center = thumb_center();
        paint_color_thumb(target, center, to_rgb({shown.h, shown.s, shown.v, 1}), style());
        paint_focus(target, center);
    }

protected:
    hsv at(point position) const override {
        const rect area = content_bounds();
        hsv next = value();

        if (area.width > 0) {
            next.s = std::clamp((position.x - area.x) / area.width, 0.0f, 1.0f);
        }

        if (area.height > 0) {
            next.v = std::clamp(1 - (position.y - area.y) / area.height, 0.0f, 1.0f);
        }

        return next;
    }

    hsv moved(hsv from, float across, float up) const override {
        auto& active = brightness_ ? from.v : from.s;
        active = std::clamp(active + across + up, 0.0f, 1.0f);
        return from;
    }

private:
    void select_axis(bool brightness) {
        if (std::exchange(brightness_, brightness) != brightness) {
            invalidate_paint();
        }
    }

    const a11y::node_id saturation_id_ = a11y::new_node_id();
    const a11y::node_id brightness_id_ = a11y::new_node_id();
    bool brightness_ = false;
};

enum class color_channel {
    hue,
    alpha,
};

class color_strip_node : public color_part_node {
public:
    color_strip_node(color_part_source source, color_channel channel) : color_part_node(std::move(source)), channel_(channel) {}

    void inspect(diagnostics& into) const override { into.kind(channel_ == color_channel::hue ? "hue_strip" : "alpha_strip"); }

    bool describe_accessibility(a11y::node& into) const override {
        const bool hue = channel_ == color_channel::hue;
        const double units = hue ? 360 : 100;
        const double shown = std::round(fraction(value()) * units);
        into.role = a11y::role::slider;
        into.name = hue ? translate_builtin("color_hue", "Hue") : translate_builtin("color_opacity", "Opacity");
        into.value = a11y::range_value{.current = shown, .min = 0, .max = units, .step = units / 100};
        into.value_text = std::format("{:.0f}{}", shown, hue ? "\u00b0" : "%");
        into.orientation = a11y::orientation::horizontal;
        into.actions = {a11y::action::set_value};
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::set_value || !std::isfinite(request.value)) {
            return false;
        }

        const double units = channel_ == color_channel::hue ? 360 : 100;
        set(with_fraction(value(), static_cast<float>(std::clamp(request.value, 0.0, units) / units)));
        return true;
    }

    aqr::size natural_size(float) override {
        const auto& current = style();
        return {std::max(current.width - current.preview_size - current.spacing, 0.0f), std::max(current.strip_height, current.thumb_radius * 2)};
    }

    rect track() const {
        const rect area = content_bounds();
        const float height = std::min(style().strip_height, area.height);
        return {area.x, area.y + (area.height - height) / 2, area.width, height};
    }

    point thumb_center() const {
        const rect strip = track();
        return {strip.x + strip.height / 2 + fraction(value()) * std::max(strip.width - strip.height, 0.0f), strip.y + strip.height / 2};
    }

    void paint(canvas& target) const override {
        const auto& current = style();
        const rect strip = track();
        const float radius = strip.height / 2;
        const hsv shown = value();
        const color opaque = to_rgb({shown.h, shown.s, shown.v, 1});
        color thumb = to_rgb({shown.h, 1, 1, 1});

        if (channel_ == color_channel::hue) {
            target.fill_hue_spectrum(strip, radius, gradient_direction::horizontal);
        } else {
            target.fill_checkerboard(strip, radius, current.checker_size, *current.checker_light, *current.checker_dark);
            target.fill_gradient(strip, radius, opaque.with_alpha(0), opaque, gradient_direction::horizontal);
            thumb = opaque.with_alpha(shown.a);
        }

        const point center = thumb_center();
        paint_color_thumb(target, center, thumb, current);
        paint_focus(target, center);
    }

protected:
    hsv at(point position) const override {
        const rect strip = track();
        const float travel = strip.width - strip.height;

        if (travel <= 0) {
            return value();
        }

        return with_fraction(value(), (position.x - strip.x - strip.height / 2) / travel);
    }

    hsv moved(hsv from, float across, float up) const override { return with_fraction(from, fraction(from) + across + up); }

private:
    float fraction(hsv from) const { return channel_ == color_channel::hue ? from.h : from.a; }

    hsv with_fraction(hsv from, float fraction) const {
        (channel_ == color_channel::hue ? from.h : from.a) = std::clamp(fraction, 0.0f, 1.0f);
        return from;
    }

    color_channel channel_;
};

class color_preview_node : public widget_node {
public:
    color_preview_node(std::function<color()> value, std::function<const color_editor_style&()> style)
        : value_(std::move(value)), style_(std::move(style)) {
        add_effect([this] {
            const auto alive = keep_alive();
            const color next = value_();

            if (std::exchange(shown_, next) != next) {
                invalidate_paint();
            }
        });
    }

    void inspect(diagnostics& into) const override { into.kind("color_preview").add("color", shown_, to_hex(shown_, shown_.a < 1)); }

    aqr::size natural_size(float) override { return {style_().preview_size, style_().preview_size}; }

    void paint(canvas& target) const override { paint_swatch(target, content_bounds(), style_().corner_radius, shown_, style_()); }

private:
    std::function<color()> value_;
    std::function<const color_editor_style&()> style_;
    color shown_;
};

struct color_palette_source {
    std::function<std::vector<color>()> colors;
    std::function<color()> current;
    std::function<void(color)> choose;
    std::function<const color_editor_style&()> style;
};

export class color_palette_node : public widget_node {
public:
    explicit color_palette_node(color_palette_source source) : source_(std::move(source)) {
        add_effect([this] {
            const auto alive = keep_alive();
            auto next = source_.colors();
            const color current = source_.current();
            std::optional<std::size_t> selected;

            for (std::size_t index = 0; index < next.size() && !selected; ++index) {
                if (same_bytes(next[index], current)) {
                    selected = index;
                }
            }

            if (next != colors_) {
                swatch_ids_.resize(next.size());

                for (std::size_t index = 0; index < next.size(); ++index) {
                    if (index >= colors_.size() || !same_bytes(next[index], colors_[index])) {
                        swatch_ids_[index] = a11y::new_node_id();
                    }
                }

                colors_ = std::move(next);
                focused_.reset();
                pressed_.reset();
                invalidate_layout();
            }

            if (selected != selected_) {
                selected_ = selected;
                invalidate_paint();
            }
        });
    }

    void inspect(diagnostics& into) const override { into.kind("color_palette").add("count", colors_.size()); }

    std::optional<std::size_t> selected() const { return selected_; }

    bool describe_accessibility(a11y::node& into) const override {
        if (colors_.empty()) {
            return false;
        }

        into.role = a11y::role::radio_group;
        into.name = translate_builtin("color_palette", "Color palette");
        into.active_descendant = accessibility_focus();
        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        for (std::size_t index = 0; index < colors_.size(); ++index) {
            const auto id = swatch_ids_.at(index);
            const auto color = colors_.at(index);
            into.children.push_back(id);
            parts.emplace_back(id, a11y::node{
                                       .role = a11y::role::radio_button,
                                       .name = to_hex(color, color.a < 1),
                                       .checked = selected_ == index ? a11y::checked_state::checked : a11y::checked_state::unchecked,
                                       .focusable = !disabled(),
                                       .disabled = disabled(),
                                       .bounds = swatch(index),
                                       .actions = {a11y::action::click},
                                   });
        }
    }

    std::optional<a11y::node_id> accessibility_focus() const override {
        return colors_.empty() ? std::nullopt : std::optional(swatch_ids_.at(focus_index()));
    }

    bool accessibility_action(const a11y::action_request& request) override {
        const auto found = std::ranges::find(swatch_ids_, request.target);

        if (found == swatch_ids_.end()) {
            return false;
        }

        const auto index = static_cast<std::size_t>(found - swatch_ids_.begin());

        if (request.action == a11y::action::focus) {
            focus();
            focused_ = index;
            invalidate_paint();
            return true;
        }

        if (request.action == a11y::action::click) {
            choose(index);
            return true;
        }

        return false;
    }

    aqr::size natural_size(float) override {
        const auto& style = source_.style();
        const std::size_t rows = (colors_.size() + columns() - 1) / columns();
        const float height = rows == 0 ? 0 : static_cast<float>(rows) * (style.swatch_size + style.swatch_spacing) - style.swatch_spacing;
        return {style.width, height};
    }

    rect swatch(std::size_t index) const {
        const auto& style = source_.style();
        const rect area = content_bounds();
        const float pitch = style.swatch_size + style.swatch_spacing;
        const rect place{
            area.x + static_cast<float>(index % columns()) * pitch,
            area.y + static_cast<float>(index / columns()) * pitch,
            style.swatch_size,
            style.swatch_size,
        };
        return directed(place, area, layout_direction());
    }

    void paint(canvas& target) const override {
        const auto& style = source_.style();

        for (std::size_t index = 0; index < colors_.size(); ++index) {
            const rect area = swatch(index);
            paint_swatch(target, area, style.corner_radius, colors_[index], style);

            if (selected_ == index) {
                constexpr float gap = 2;
                const float ring = style.thumb_width;
                const float spread = gap + ring;
                target.stroke_rounded_rect(
                    {area.x - spread, area.y - spread, area.width + spread * 2, area.height + spread * 2}, style.corner_radius + spread, ring, *style.selected
                );
            }
        }

        if (focus_visible() && !colors_.empty()) {
            const rect area = swatch(focus_index());
            paint_focus_ring(target, area, style.corner_radius, style.focus_ring);
        }
    }

    bool focusable() const override { return !colors_.empty(); }

    void on_focus_change(bool focus) override {
        if (!focus) {
            focused_.reset();
        }

        invalidate_paint();
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::press:
            if (event.button != mouse_button::left) {
                return false;
            }

            pressed_ = swatch_at(event.position);
            return pressed_.has_value();
        case mouse_event_type::release: {
            if (event.button != mouse_button::left) {
                return false;
            }

            const auto pressed = std::exchange(pressed_, std::nullopt);

            if (!pressed) {
                return false;
            }

            if (swatch_at(event.position) == pressed) {
                choose(*pressed);
            }

            return true;
        }
        case mouse_event_type::cancel:
            pressed_.reset();
            return false;
        default:
            return false;
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || colors_.empty() || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const auto count = static_cast<std::ptrdiff_t>(colors_.size());
        const auto row = static_cast<std::ptrdiff_t>(columns());
        const auto from = static_cast<std::ptrdiff_t>(focus_index());
        std::ptrdiff_t next = 0;
        switch (directed_key(event.key, layout_direction())) {
        case key::left:
            next = from - 1;
            break;
        case key::right:
            next = from + 1;
            break;
        case key::up:
            next = from - row;
            break;
        case key::down:
            next = from + row;
            break;
        case key::home:
            next = 0;
            break;
        case key::end:
            next = count - 1;
            break;
        case key::space:
        case key::enter:
            if (event.type == key_event_type::press) {
                choose(static_cast<std::size_t>(from));
            }

            return true;
        default:
            return false;
        }

        if (next >= 0 && next < count && (next != from || !selected_)) {
            choose(static_cast<std::size_t>(next));
        }

        return true;
    }

private:
    std::size_t focus_index() const { return focused_.value_or(selected_.value_or(0)); }

    std::size_t columns() const {
        const auto& style = source_.style();
        const float pitch = style.swatch_size + style.swatch_spacing;
        return pitch > 0 ? std::max<std::size_t>(static_cast<std::size_t>((style.width + style.swatch_spacing) / pitch), 1) : 1;
    }

    std::optional<std::size_t> swatch_at(point position) const {
        for (std::size_t index = 0; index < colors_.size(); ++index) {
            if (aqr::contains(swatch(index), position)) {
                return index;
            }
        }

        return std::nullopt;
    }

    void choose(std::size_t index) {
        if (index >= colors_.size()) {
            return;
        }

        selected_ = index;
        focused_ = index;
        invalidate_paint();
        source_.choose(colors_[index]);
    }

    color_palette_source source_;
    std::vector<color> colors_;
    std::vector<a11y::node_id> swatch_ids_;
    std::optional<std::size_t> selected_;
    std::optional<std::size_t> focused_;
    std::optional<std::size_t> pressed_;
};

struct hex_entry {
    signal<std::string> text = signal<std::string>(std::string{});
    signal<bool> editing = signal<bool>(false);
    std::optional<effect> binding;

    void bind(std::function<color()> current, std::function<bool()> alpha) {
        binding.emplace([this, current = std::move(current), alpha = std::move(alpha)] {
            const std::string written = to_hex(current(), alpha());

            if (editing()) {
                return;
            }

            text.set(written);
        });
    }

    std::optional<color> typed() const {
        return parse_hex(untracked([&] { return text(); }));
    }

    bool is_editing() const {
        return untracked([&] { return editing(); });
    }

    void stop() const {
        if (is_editing()) {
            editing.set(false);
        }
    }
};

bool hex_prefix(std::string_view text) {
    if (text.starts_with('#')) {
        text.remove_prefix(1);
    }

    return text.size() <= 8 && std::ranges::all_of(text, [](char digit) {
               return (digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f') || (digit >= 'A' && digit <= 'F');
           });
}

std::optional<svg_document> eyedropper_icon() {
    static const auto icon = svg_document::parse(
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16">)"
        R"(<circle cx="12.3" cy="3.7" r="2" fill="#000"/>)"
        R"(<path d="M 8.8 3.8 L 12.2 7.2" fill="none" stroke="#000" stroke-width="2" stroke-linecap="round"/>)"
        R"(<path d="M 10 5 L 3.5 11.5 L 3 13 L 4.5 12.5 L 11 6" fill="none" stroke="#000" stroke-width="1.3" stroke-linejoin="round"/>)"
        R"(</svg>)"
    );
    return icon ? std::optional(*icon) : std::nullopt;
}

class color_editor_node : public styled_widget_node<color_editor_style> {
public:
    explicit color_editor_node(binding<color> value) : value(std::move(value)) {
        sync.emplace([this] {
            const color current = this->value();
            const hsv previous = untracked([&] { return shown(); });

            if (to_rgb(previous) == current) {
                return;
            }

            shown.set(to_hsv(current, previous));
        });
        hex.bind([this] { return this->value(); }, [this] { return alpha(); });
        content = build();
        attach_child(content);
    }

    binding<color> value;
    signal<hsv> shown = signal<hsv>(hsv{});
    signal<bool> alpha = signal<bool>(false);
    signal<std::vector<color>> palette = signal<std::vector<color>>(std::vector<color>{});
    std::shared_ptr<std::function<void(color)>> on_change;
    bool in_popup = false;
    hex_entry hex;
    element content;
    std::optional<effect> alpha_binding;
    std::optional<effect> palette_binding;

    void bind_alpha(std::function<bool()> source) {
        alpha_binding.reset();
        alpha_binding.emplace([this, source = std::move(source)] {
            const bool next = source();

            if (untracked([&] { return alpha(); }) != next) {
                alpha.set(next);
            }
        });
    }

    void bind_palette(std::function<std::vector<color>()> source) {
        palette_binding.reset();
        palette_binding.emplace([this, source = std::move(source)] {
            auto next = source();

            if (untracked([&] { return palette(); }) != next) {
                palette.set(std::move(next));
            }
        });
    }

    void set_hsv(hsv next) {
        if (!untracked([&] { return alpha(); })) {
            next.a = 1;
        }

        shown.set(next);
        write(to_rgb(next));
    }

    void set_color(color next) {
        if (!untracked([&] { return alpha(); })) {
            next.a = 1;
        }

        shown.set(to_hsv(next, untracked([&] { return shown(); })));
        write(next);
    }

    void take_hex(bool leaving) {
        if (!hex.is_editing()) {
            return;
        }

        if (const auto typed = hex.typed()) {
            set_color(*typed);
        } else if (!leaving) {
            return;
        }

        hex.stop();
    }

    void inspect(diagnostics& into) const override {
        const auto hex_text = untracked([&] { return hex.text(); });
        into.kind("color_editor").add("hex", hex_text, hex_text).child(content);
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

    axis_constraints measure_width(float scale) override {
        const insets around = padding();
        return grown_by(content.measure_width(scale), around.start + around.end);
    }

    axis_constraints measure_height(float width, float scale) override {
        const insets around = padding();
        return grown_by(content.measure_height(std::max(width - around.start - around.end, 0.0f), scale), around.top + around.bottom);
    }

    void arrange(rect) override {
        const rect inner = shrunk_by(content_bounds(), padding(), layout_direction());
        arrange_child(content, {inner.x, inner.y, std::max(inner.width, 0.0f), std::max(inner.height, 0.0f)});
    }

    void paint(canvas& target) const override {
        const bool faded = disabled();

        if (faded) {
            target.push_opacity(0.5f);
        }

        content.paint(target);

        if (faded) {
            target.pop_opacity();
        }
    }

protected:
    invalidation style_invalidation(const color_editor_style& next) const override {
        spacing.set(next.spacing);
        return styled_widget_node::style_invalidation(next);
    }

private:
    signal<float> spacing = signal<float>(color_editor_style{}.spacing);
    std::optional<effect> sync;

    insets padding() const { return in_popup ? style().popup_padding : insets{}; }

    color_part_source part() {
        return {
            .value = [this] { return shown(); },
            .set = [this](hsv next) { set_hsv(next); },
            .style = [this]() -> const color_editor_style& { return style(); },
        };
    }

    void write(color next) {
        if (untracked([&] { return value(); }) == next) {
            return;
        }

        value.set(next);
        const auto handler = on_change;

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler, next);
        }
    }

    number_input<int> component_input(std::string name, std::function<std::string()> accessible_name, float color::* component) {
        return number_input<int>(binding<int>(
                                     [this, component] { return to_byte(value().*component); },
                                     [this, component](int typed) {
                                         color next = untracked([&] { return value(); });
                                         next.*component = static_cast<float>(typed) / 255.0f;
                                         set_color(next);
                                     }
                                 ))
            .min(0)
            .max(255)
            .prefix(std::move(name))
            .accessible_name(std::move(accessible_name))
            .min_width(0)
            .preferred_width(0);
    }

    element eyedropper() {
        const auto description = [this] { return translate_builtin("pick_color_description", "Pick a color from the screen"); };
        const auto pick = [this, description] {
            pick_color_options options = {
                .title = untracked(description),
            };
            pick_color(options, [weak = std::weak_ptr(keep_alive())](const pick_color_result& result) {
                const auto self = std::static_pointer_cast<color_editor_node>(weak.lock());

                if (!self || !result || !*result) {
                    return;
                }

                self->set_color((*result)->with_alpha(untracked([&] { return self->shown(); }).a));
            });
        };

        if (const auto icon = eyedropper_icon()) {
            return icon_button(*icon, description).on_click(pick);
        }

        return button([this] { return translate_builtin("pick_color_button", "Pick"); }).tooltip(description).on_click(pick);
    }

    element swatches() {
        return widget(std::make_shared<color_palette_node>(color_palette_source{
            .colors = [this] { return palette(); },
            .current = [this] { return value(); },
            .choose = [this](color chosen) { set_color(chosen); },
            .style = [this]() -> const color_editor_style& { return style(); },
        }));
    }

    element build() {
        const auto style_of = [this]() -> const color_editor_style& { return style(); };
        auto strips =
            column()
                .spacing([this] { return spacing(); })
                .alignment(main_alignment::center)
                .children(
                    widget(std::make_shared<color_strip_node>(part(), color_channel::hue)),
                    when([this] { return alpha(); }, [this] { return widget(std::make_shared<color_strip_node>(part(), color_channel::alpha)); })
                );
        auto hex_input =
            text_input(hex.text)
                .accessible_name([this] { return translate_builtin("color_hex", "Hex color"); })
                .filter(hex_prefix)
                .on_change([this](const std::string&) { hex.editing.set(true); })
                .on_submit([this](const std::string&) { take_hex(false); })
                .on_key([this](const key_event& event) {
                    if (event.type != key_event_type::press || event.key != key::escape || !hex.is_editing()) {
                        return false;
                    }

                    hex.stop();
                    return true;
                })
                .on_focus_change([this](bool focused) {
                    if (!focused) {
                        take_hex(true);
                    }
                })
                .min_width(0)
                .preferred_width(0);
        return column()
            .spacing([this] { return spacing(); })
            .children(
                widget(std::make_shared<color_spectrum_node>(part())),
                row()
                    .spacing([this] { return spacing(); })
                    .cross_alignment(cross_alignment::center)
                    .children(widget(std::make_shared<color_preview_node>([this] { return value(); }, style_of)), layout_item(strips).stretch(1)),
                row()
                    .spacing([this] { return spacing(); })
                    .cross_alignment(cross_alignment::center)
                    .children(layout_item(hex_input).stretch(1), when(can_pick_color, [this] { return eyedropper(); })),
                row()
                    .spacing([this] { return spacing(); })
                    .children(
                        layout_item(component_input("R", [this] { return translate_builtin("color_red", "Red"); }, &color::r)).stretch(1), layout_item(component_input("G", [this] { return translate_builtin("color_green", "Green"); }, &color::g)).stretch(1), layout_item(component_input("B", [this] { return translate_builtin("color_blue", "Blue"); }, &color::b)).stretch(1), layout_item(when([this] { return alpha(); }, [this] { return element(component_input("A", [this] { return translate_builtin("color_alpha", "Alpha"); }, &color::a)); })).stretch(1)
                    ),
                when([this] { return !palette().empty(); }, [this] { return swatches(); })
            );
    }
};
}

/** An inline editor for a bound color, with optional alpha, palette, and screen picking. */
export class color_editor : public styled_widget<color_editor, color_editor_style> {
public:
    /** Creates an editor that reads and writes a color binding. */
    explicit color_editor(binding_source<color> auto value) : styled_widget(std::make_shared<detail::color_editor_node>(as_binding<color>(std::move(value)))) {}

    /** Enables editing of the alpha channel. */
    color_editor alpha() const { return alpha(true); }

    /** Controls whether the editor shows its alpha controls. */
    color_editor alpha(value_source<bool> auto enabled) const {
        node_as<detail::color_editor_node>().bind_alpha(as_value_factory<bool>(std::move(enabled)));
        return *this;
    }

    /** Uses a fixed set of selectable palette colors. */
    color_editor palette(std::vector<color> colors) const { return palette<std::vector<color>>(std::move(colors)); }

    /** Follows a palette source that can change. */
    template <value_source<std::vector<color>> Source>
    color_editor palette(Source colors) const {
        node_as<detail::color_editor_node>().bind_palette(as_value_factory<std::vector<color>>(std::move(colors)));
        return *this;
    }

    /** Calls the handler when the editor changes the color. */
    color_editor on_change(std::function<void(color)> handler) const {
        node_as<detail::color_editor_node>().on_change = std::make_shared<std::function<void(color)>>(std::move(handler));
        return *this;
    }

    /** Returns the HSV color shown by the editor, including the retained hue for grays. */
    hsv shown() const {
        return untracked([&] { return node_as<detail::color_editor_node>().shown(); });
    }

    /** Applies a new color through the editor's binding. */
    void set(color value) const { node_as<detail::color_editor_node>().set_color(value); }
};

/** A color field with hexadecimal text, a swatch, and a popup color editor. */
export class color_picker : public styled_widget<color_picker, field_style> {
public:
    /** Creates a hexadecimal field and popup bound to the supplied color. */
    explicit color_picker(binding_source<color> auto value) : styled_widget(std::make_shared<state>(as_binding<color>(std::move(value)))) { node_as<state>().bind(); }

    /** Enables alpha editing in the field and popup. */
    color_picker alpha() const { return alpha(true); }

    /** Controls whether alpha is available in the field and popup. */
    color_picker alpha(value_source<bool> auto enabled) const {
        node_as<state>().editor_node().bind_alpha(as_value_factory<bool>(std::move(enabled)));
        return *this;
    }

    /** Provides fixed palette colors for the popup editor. */
    color_picker palette(std::vector<color> colors) const { return palette<std::vector<color>>(std::move(colors)); }

    /** Provides a reactive palette for the popup editor. */
    template <value_source<std::vector<color>> Source>
    color_picker palette(Source colors) const {
        node_as<state>().editor_node().bind_palette(as_value_factory<std::vector<color>>(std::move(colors)));
        return *this;
    }

    /** Calls the handler when the picker changes the color. */
    color_picker on_change(std::function<void(color)> handler) const {
        node_as<state>().on_change = std::make_shared<std::function<void(color)>>(std::move(handler));
        return *this;
    }

    /** Requests that the popup editor open or close. */
    void set_open(bool shown) const { detail::set_picker_open(node_as<state>(), shown); }
    /** Returns whether the popup is open. */
    bool is_open() const {
        return untracked([&] { return node_as<state>().open(); });
    }

    /** Returns the current text in the hexadecimal field. */
    std::string text() const {
        return untracked([&] { return node_as<state>().hex.text(); });
    }

    /** Returns whether the field contains invalid hexadecimal input. */
    bool invalid() const { return node_as<state>().error(); }

    /** Returns the editor shown inside the popup. */
    color_editor popup_editor() const { return node_as<state>().popup; }

private:
    struct state : detail::picker_node {
        explicit state(binding<color> value)
            : value(std::move(value)) {}

        binding<color> value;
        std::shared_ptr<std::function<void(color)>> on_change;
        detail::hex_entry hex;
        text_input input = text_input(std::string{});
        color_editor popup = color_editor(color{});
        node_property<color, invalidation::paint> swatch;

        detail::color_editor_node& editor_node() const {
            return *popup.widget_node_as<detail::color_editor_node>();
        }

        void bind() {
            popup = color_editor(binding<color>([this] { return value(); }, [this](color next) { write(next); }))
                        .style([this]() { return style().color_editor; });
            editor_node().in_popup = true;
            hex.bind([this] { return value(); }, [this] { return editor_node().alpha(); });
            swatch.bind(*this, [this] { return value(); });
            input =
                text_input(hex.text)
                    .style([this]() { return detail::editor_style(style()); })
                    .filter(detail::hex_prefix)
                    .on_change([this](const std::string& typed) {
                        hex.editing.set(true);
                        set_error(!parse_hex(typed));
                    })
                    .on_key([this](const key_event& event) { return editor_key(event); })
                    .on_focus_change(editor_focus_handler([this](bool focused) {
                        set_editor_focused(focused);

                        if (!focused) {
                            take_text(true);
                        }
                    }));
            set_editor(input);
            set_popup_content(popup);
        }

        bool editor_key(const key_event& event) {
            if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.super) {
                return false;
            }

            switch (event.key) {
            case key::down:
                open.set(true);
                return true;
            case key::enter:
                take_text(false);
                return true;
            case key::escape:
                if (!hex.is_editing()) {
                    return false;
                }

                stop_editing();
                return true;
            default:
                return false;
            }
        }

        void take_text(bool leaving) {
            if (!hex.is_editing()) {
                return;
            }

            const auto typed = hex.typed();

            if (!typed) {
                if (leaving) {
                    stop_editing();
                }

                return;
            }

            stop_editing();
            editor_node().set_color(*typed);
        }

        void stop_editing() {
            hex.stop();
            set_error(false);
        }

        void write(color next) {
            if (untracked([&] { return value(); }) == next) {
                return;
            }

            value.set(next);
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, next);
            }
        }

        void inspect(diagnostics& into) const override {
            into.kind("color_picker").add("hex", untracked([&] { return hex.text(); })).flag("disabled", disabled());
        }

    protected:
        float indicator_extent() const override { return style().color_editor.swatch_size * 1.5f; }

        void paint_indicator(canvas& target, rect area) const override {
            const float height = std::min(style().color_editor.swatch_size, area.height);
            const rect shown{area.x, area.y + (area.height - height) / 2, area.width, height};
            detail::paint_swatch(target, shown, *style().corner_radius, *swatch, style().color_editor);
        }
    };
};

}
