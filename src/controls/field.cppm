export module aqr.controls:field;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :control_metrics;
import :text_input;

namespace aqr {

/** Appearance and spacing of option lists shown in picker popups. */
export struct option_list_style {
    text_style text;
    insets padding = {4, 4, 4, 4};
    insets option_padding = {8, 4, 8, 4};
    std::size_t visible_options = 8;
    float corner_radius = 4;
    std::optional<color> highlight;
    std::optional<color> check;
    float check_size = 10;
    float check_width = 2;
    float check_spacing = 8;
    std::optional<color> scroll_bar;
    float scroll_bar_width = 3;
    std::optional<color> disabled_text;
    std::chrono::milliseconds typeahead_interval{1000};

    bool operator==(const option_list_style&) const = default;
};

/** Fills unset option list styles from the theme. */
export option_list_style resolve_style(option_list_style style, const theme& source) {
    style.text = resolve_style(std::move(style.text), source);
    style.highlight = style.highlight.value_or(source.colors.control_hover);
    style.check = style.check.value_or(source.colors.accent);
    style.scroll_bar = style.scroll_bar.value_or(source.colors.track);
    style.disabled_text = style.disabled_text.value_or(source.colors.disabled);
    return style;
}

/** Appearance and spacing of the calendar grid. */
export struct calendar_style {
    text_style text;
    insets padding = {8, 8, 8, 8};
    float day_size = 32;
    float corner_radius = 4;
    std::optional<color> highlight;
    std::optional<color> pressed;
    std::optional<color> selected;
    std::optional<color> selected_text;
    std::optional<color> muted_text;
    std::optional<color> arrow;
    float arrow_size = 8;
    float arrow_width = 1.5f;

    bool operator==(const calendar_style&) const = default;
};

/** Fills unset calendar styles from the theme. */
export calendar_style resolve_style(calendar_style style, const theme& source) {
    style.text = resolve_style(std::move(style.text), source);
    style.highlight = style.highlight.value_or(source.colors.control_hover);
    style.pressed = style.pressed.value_or(source.colors.control_pressed);
    style.selected = style.selected.value_or(source.colors.accent);
    style.selected_text = style.selected_text.value_or(source.colors.on_accent);
    style.muted_text = style.muted_text.value_or(source.colors.muted_text);
    style.arrow = style.arrow.value_or(source.colors.text);
    return style;
}

/** Sizing and appearance of the color editor and its palette. */
export struct color_editor_style {
    float width = 256;
    float spectrum_height = 160;
    float strip_height = 12;
    float spacing = 8;
    float corner_radius = 4;
    float thumb_radius = 8;
    float thumb_width = 2;
    std::optional<color> thumb{};
    std::optional<color> thumb_shadow{};
    float checker_size = 4;
    std::optional<color> checker_light{};
    std::optional<color> checker_dark{};
    float preview_size = 32;
    float swatch_size = 20;
    float swatch_spacing = 6;
    std::optional<color> swatch_border{};
    std::optional<color> selected{};
    focus_ring_style focus_ring{};
    insets popup_padding = {8, 8, 8, 8};

    bool operator==(const color_editor_style&) const = default;
    /** Lists the color editor fields that can change without relayout. */
    static constexpr auto paint_fields() {
        return std::tuple_cat(
            std::tuple{&color_editor_style::corner_radius, &color_editor_style::thumb_width, &color_editor_style::thumb, &color_editor_style::thumb_shadow, &color_editor_style::checker_size, &color_editor_style::checker_light, &color_editor_style::checker_dark, &color_editor_style::swatch_border, &color_editor_style::selected},
            nested_paint_fields(&color_editor_style::focus_ring)
        );
    }
};

/** Fills unset color editor styles from the theme. */
export color_editor_style resolve_style(color_editor_style style, const theme& source) {
    style.thumb = style.thumb.value_or(rgb(0xffffff));
    style.thumb_shadow = style.thumb_shadow.value_or(color{0, 0, 0, 0.4f});
    style.checker_light = style.checker_light.value_or(rgb(0xffffff));
    style.checker_dark = style.checker_dark.value_or(rgb(0xcccccc));
    style.swatch_border = style.swatch_border.value_or(source.colors.border);
    style.selected = style.selected.value_or(source.colors.accent);
    style.focus_ring = resolve_style(std::move(style.focus_ring), source);
    return style;
}

/** Appearance and sizing shared by fields and picker controls. */
export struct field_style {
    using theme_type = control_metrics;

    text_style text{};
    std::optional<insets> padding{};
    std::optional<float> width{};
    std::optional<float> corner_radius{};
    std::optional<float> border_width{};
    std::optional<color> background{};
    std::optional<color> hover_background{};
    std::optional<color> pressed_background{};
    std::optional<color> border{};
    std::optional<color> focus_border{};
    std::optional<color> error_border{};
    std::optional<color> placeholder{};
    std::optional<color> indicator{};
    std::optional<color> affix{};
    std::optional<color> disabled;
    float indicator_size = 8;
    float indicator_width = 1.5f;
    float indicator_spacing = 8;
    float affix_spacing = 4;
    float step_chevron_size = 10;
    std::chrono::milliseconds step_repeat_delay{400};
    std::chrono::milliseconds step_repeat_interval{50};
    float scroll_per_step = 10;
    option_list_style options{};
    calendar_style calendar{};
    color_editor_style color_editor{};

    bool operator==(const field_style&) const = default;
    /** Lists the field style members that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&field_style::corner_radius, &field_style::border_width, &field_style::background, &field_style::hover_background, &field_style::pressed_background, &field_style::border, &field_style::focus_border, &field_style::error_border, &field_style::placeholder, &field_style::indicator, &field_style::affix, &field_style::disabled, &field_style::indicator_size, &field_style::indicator_width, &field_style::indicator_spacing, &field_style::affix_spacing, &field_style::step_chevron_size, &field_style::step_repeat_delay, &field_style::step_repeat_interval, &field_style::scroll_per_step, &field_style::options, &field_style::calendar, &field_style::color_editor}, nested_paint_fields(&field_style::text)); }
};

/** Fills unset field styles from the theme and control metrics. */
export field_style resolve_style(field_style style, const theme& source, const control_metrics& metrics) {
    return {
        .text = resolve_style(std::move(style.text), source),
        .padding = style.padding.value_or(metrics.field_padding),
        .width = style.width.value_or(metrics.field_width),
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .border_width = style.border_width.value_or(source.border_width),
        .background = style.background.value_or(source.colors.surface),
        .hover_background = style.hover_background.value_or(source.colors.control),
        .pressed_background = style.pressed_background.value_or(source.colors.control_pressed),
        .border = style.border.value_or(source.colors.border),
        .focus_border = style.focus_border.value_or(source.colors.accent),
        .error_border = style.error_border.value_or(source.colors.error),
        .placeholder = style.placeholder.value_or(source.colors.muted_text),
        .indicator = style.indicator.value_or(source.colors.muted_text),
        .affix = style.affix.value_or(source.colors.muted_text),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .indicator_size = style.indicator_size,
        .indicator_width = style.indicator_width,
        .indicator_spacing = style.indicator_spacing,
        .affix_spacing = style.affix_spacing,
        .step_chevron_size = style.step_chevron_size,
        .step_repeat_delay = style.step_repeat_delay,
        .step_repeat_interval = style.step_repeat_interval,
        .scroll_per_step = style.scroll_per_step,
        .options = resolve_style(std::move(style.options), source),
        .calendar = resolve_style(std::move(style.calendar), source),
        .color_editor = resolve_style(std::move(style.color_editor), source),
    };
}

namespace detail {

void paint_chevron(canvas& target, rect area, float width, color stroke, bool up = false) {
    const point center{area.x + area.width / 2, area.y + area.height / 2};
    const float half = area.width / 2;
    const float drop = (up ? -1.0f : 1.0f) * area.height / 4;
    target.draw_line({center.x - half, center.y - drop}, {center.x, center.y + drop}, width, stroke);
    target.draw_line({center.x, center.y + drop}, {center.x + half, center.y - drop}, width, stroke);
}

void paint_side_chevron(canvas& target, rect area, float width, color stroke, bool right) {
    const point center{area.x + area.width / 2, area.y + area.height / 2};
    const float half = area.height / 2;
    const float drop = (right ? 1.0f : -1.0f) * area.width / 4;
    target.draw_line({center.x - drop, center.y - half}, {center.x + drop, center.y}, width, stroke);
    target.draw_line({center.x + drop, center.y}, {center.x - drop, center.y + half}, width, stroke);
}

void paint_check(canvas& target, rect area, float width, color stroke) {
    const point corner{area.x + area.width * 0.4f, area.y + area.height * 0.85f};
    target.draw_line({area.x, area.y + area.height * 0.5f}, corner, width, stroke);
    target.draw_line(corner, {area.x + area.width, area.y + area.height * 0.15f}, width, stroke);
}

std::string ascii_lowercase(std::string_view text) {
    std::string lower(text);

    for (char& character : lower) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }

    return lower;
}

struct option_list_source {
    std::function<std::vector<std::string>()> labels;
    std::function<bool(std::size_t)> selected;
    std::function<bool(std::size_t)> enabled;
    std::function<void(std::size_t)> choose;
    std::function<const option_list_style&()> style;
    std::function<float()> min_width;
    bool typeahead = true;
    std::function<std::string(std::size_t)> locale{};
};

export class option_list_node : public widget_node {
public:
    explicit option_list_node(option_list_source source) : source_(std::move(source)) {
        add_effect([this] {
            const auto alive = keep_alive();
            auto next = source_.labels();
            std::vector<bool> selection;
            std::vector<bool> enabled;
            std::vector<std::string> locales;
            selection.reserve(next.size());
            enabled.reserve(next.size());

            for (std::size_t index = 0; index < next.size(); ++index) {
                selection.push_back(source_.selected(index));
                enabled.push_back(!source_.enabled || source_.enabled(index));

                if (source_.locale) {
                    locales.push_back(source_.locale(index));
                }
            }

            const bool labels_changed = next != labels_;

            if (labels_changed) {
                labels_ = std::move(next);
                shaped_.clear();
                invalidate_layout();
            }

            if (selection != selection_ || enabled != enabled_) {
                selection_ = std::move(selection);
                enabled_ = std::move(enabled);
                invalidate_paint();
            }

            if (locales != locales_) {
                locales_ = std::move(locales);
                invalidate_accessibility();
            }

            if (labels_changed) {
                start_highlight();
            }
        });
    }

    void on_mount() override {
        start_highlight();
        scroll_ = 0;
        typed_.clear();
    }

    void inspect(diagnostics& into) const override { into.kind("options").add("count", labels_.size()); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::list_box;

        if (highlight_) {
            into.active_descendant = option_id(*highlight_);
        }

        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        const rect area = list_area();
        const float height = row_height();

        for (std::size_t index = 0; index < labels_.size(); ++index) {
            a11y::node option;
            option.role = a11y::role::option;
            option.name = labels_[index];
            option.selected = index < selection_.size() && selection_[index];
            option.disabled = disabled() || !enabled(index);
            option.bounds = {area.x, area.y + static_cast<float>(index) * height - scroll_, area.width, height};
            option.actions = {a11y::action::click};

            if (index < locales_.size()) {
                option.locale = locales_[index];
            }

            into.children.push_back(option_id(index));
            parts.emplace_back(option_id(index), std::move(option));
        }
    }

    std::optional<a11y::node_id> accessibility_focus() const override {
        return highlight_ ? std::optional(option_id(*highlight_)) : std::nullopt;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return false;
        }

        const auto found = std::ranges::find(option_ids_, request.target);

        if (found == option_ids_.end()) {
            return false;
        }

        const auto index = static_cast<std::size_t>(found - option_ids_.begin());

        if (index >= labels_.size() || !enabled(index)) {
            return false;
        }

        set_highlight(index);
        source_.choose(index);
        return true;
    }

    std::optional<std::size_t> highlighted() const { return highlight_; }
    float scroll_offset() const { return scroll_; }

    bool focusable() const override { return true; }

    bool step(int count) {
        if (labels_.empty()) {
            return true;
        }

        std::optional<std::size_t> target = highlight_;

        if (!target) {
            return move_highlight(first_enabled(count > 0 ? 0 : labels_.size() - 1, count > 0 ? 1 : -1));
        }

        for (int moved = 0; moved < std::abs(count); ++moved) {
            const auto next = next_enabled(*target, count > 0 ? 1 : -1);

            if (!next) {
                break;
            }

            target = next;
        }

        return move_highlight(target);
    }

    void choose_highlighted() {
        if (highlight_ && enabled(*highlight_)) {
            source_.choose(*highlight_);
        }
    }

    axis_constraints measure_width(float scale) override {
        shape(scale);
        const auto& style = source_.style();
        float widest = 0;

        for (const auto& text : shaped_) {
            widest = std::max(widest, text.width / scale);
        }

        const float width = widest + style.check_size + style.check_spacing + style.option_padding.start + style.option_padding.end +
                            style.padding.start + style.padding.end;
        return content_sized(std::max(width, source_.min_width ? source_.min_width() : 0.0f));
    }

    axis_constraints measure_height(float, float scale) override {
        shape(scale);
        const auto& style = source_.style();
        const std::size_t rows = std::min(labels_.size(), style.visible_options);
        return content_sized(static_cast<float>(rows) * row_height() + style.padding.top + style.padding.bottom);
    }

    void arrange(rect) override {
        if (std::exchange(reveal_highlight_, false) && highlight_) {
            reveal(*highlight_);
        }

        scroll_ = std::clamp(scroll_, 0.0f, max_scroll());
    }

    void paint(canvas& target) const override {
        const auto& style = source_.style();
        const rect area = list_area();
        const float height = row_height();

        if (height <= 0) {
            return;
        }

        target.push_clip(area);
        const auto first = static_cast<std::size_t>(std::max(scroll_ / height, 0.0f));

        for (std::size_t index = first; index < shaped_.size(); ++index) {
            const rect row{area.x, area.y + static_cast<float>(index) * height - scroll_, area.width, height};

            if (row.y >= area.y + area.height) {
                break;
            }

            if (highlight_ == index) {
                target.fill_rounded_rect(row, style.corner_radius, *style.highlight);
            }

            const rect inner = shrunk_by(row, style.option_padding, layout_direction());

            if (index < selection_.size() && selection_[index]) {
                const rect mark = directed({inner.x, inner.y + (inner.height - style.check_size) / 2, style.check_size, style.check_size}, inner, layout_direction());
                paint_check(target, mark, style.check_width, *style.check);
            }

            const auto& text = shaped_[index];
            const color fill = enabled(index) ? *style.text.fill : *style.disabled_text;
            const rect line = directed({inner.x + style.check_size + style.check_spacing, 0, text.width / scale_, 0}, inner, layout_direction());
            target.draw_text({line.x, inner.y + text.ascent / scale_}, text, fill);
        }

        target.pop_clip();

        if (const float maximum = max_scroll(); maximum > 0) {
            const float content = area.height + maximum;
            const float length = area.height * area.height / content;
            const float top = area.y + (area.height - length) * scroll_ / maximum;
            target.fill_rounded_rect(
                directed({bounds().x + bounds().width - style.scroll_bar_width - 1, top, style.scroll_bar_width, length}, bounds(), layout_direction()),
                style.scroll_bar_width / 2, *style.scroll_bar
            );
        }
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move:
            if (const auto row = row_at(event.position); row && enabled(*row)) {
                return set_highlight(*row);
            }

            return false;
        case mouse_event_type::press:
            return event.button == mouse_button::left && contains(event.position);
        case mouse_event_type::release:
            if (event.button != mouse_button::left) {
                return false;
            }

            if (const auto row = row_at(event.position); row && enabled(*row)) {
                source_.choose(*row);
            }

            return true;
        case mouse_event_type::scroll:
            return scroll_to(scroll_ + event.scroll.y);
        default:
            return false;
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const int page = static_cast<int>(std::max<std::size_t>(source_.style().visible_options, 1));
        switch (event.key) {
        case key::down:
            return step(1);
        case key::up:
            return step(-1);
        case key::home:
            return labels_.empty() || move_highlight(first_enabled(0, 1));
        case key::end:
            return labels_.empty() || move_highlight(first_enabled(labels_.size() - 1, -1));
        case key::page_down:
            return step(page);
        case key::page_up:
            return step(-page);
        case key::enter:
            if (event.type == key_event_type::press) {
                choose_highlighted();
            }

            return true;
        case key::space:
            if (!searching()) {
                if (event.type == key_event_type::press) {
                    choose_highlighted();
                }

                return true;
            }

            break;
        default:
            break;
        }

        if (event.text.empty() || !source_.typeahead) {
            return false;
        }

        return search(event.text);
    }

private:
    bool enabled(std::size_t index) const { return index < enabled_.size() && enabled_[index]; }

    std::optional<std::size_t> first_enabled(std::size_t from, int direction) const {
        for (std::size_t index = from; index < labels_.size(); index += static_cast<std::size_t>(direction)) {
            if (enabled(index)) {
                return index;
            }
        }

        return std::nullopt;
    }

    std::optional<std::size_t> next_enabled(std::size_t from, int direction) const {
        if (direction < 0 && from == 0) {
            return std::nullopt;
        }

        return first_enabled(from + static_cast<std::size_t>(direction), direction);
    }

    void start_highlight() {
        const auto first = std::ranges::find(selection_, true);
        highlight_ = first != selection_.end() ? std::optional{static_cast<std::size_t>(first - selection_.begin())} : first_enabled(0, 1);
        reveal_highlight_ = true;
        invalidate_paint();
    }

    rect list_area() const { return shrunk_by(content_bounds(), source_.style().padding, layout_direction()); }

    float row_height() const {
        const auto& style = source_.style();
        return line_height_ + style.option_padding.top + style.option_padding.bottom;
    }

    float max_scroll() const {
        return std::max(static_cast<float>(labels_.size()) * row_height() - list_area().height, 0.0f);
    }

    void shape(float scale) {
        if (scale == scale_ && shaped_.size() == labels_.size()) {
            return;
        }

        scale_ = scale;
        const auto& style = source_.style().text;
        shaped_.clear();

        for (const auto& label : labels_) {
            shaped_.push_back(shape_text(style, label, scale));
        }

        const auto sample = shaped_.empty() ? shape_text(style, " ", scale) : shaped_.front();
        line_height_ = (sample.ascent + sample.descent) / scale;
    }

    std::optional<std::size_t> row_at(point position) const {
        const rect area = list_area();
        const float height = row_height();

        if (!aqr::contains(area, position) || height <= 0) {
            return std::nullopt;
        }

        const auto row = static_cast<std::size_t>((position.y - area.y + scroll_) / height);

        if (row >= labels_.size()) {
            return std::nullopt;
        }

        return row;
    }

    a11y::node_id option_id(std::size_t index) const {
        while (option_ids_.size() <= index) {
            option_ids_.push_back(a11y::new_node_id());
        }
        return option_ids_[index];
    }

    bool set_highlight(std::size_t index) {
        if (highlight_ == index) {
            return false;
        }

        highlight_ = index;
        invalidate_paint();
        return true;
    }

    bool move_highlight(std::optional<std::size_t> index) {
        typed_.clear();

        if (!index) {
            return true;
        }

        set_highlight(*index);
        reveal(*index);
        return true;
    }

    bool reveal(std::size_t index) {
        const float height = row_height();
        const float top = static_cast<float>(index) * height;
        const float view = list_area().height;

        if (top < scroll_) {
            return scroll_to(top);
        }

        if (top + height > scroll_ + view) {
            return scroll_to(top + height - view);
        }

        return false;
    }

    bool scroll_to(float offset) {
        const float next = std::clamp(offset, 0.0f, max_scroll());

        if (next == scroll_) {
            return false;
        }

        scroll_ = next;
        invalidate_paint();
        return true;
    }

    bool searching() const {
        return !typed_.empty() && timer_clock::now() - last_typed_ < source_.style().typeahead_interval;
    }

    bool search(std::string_view text) {
        if (!searching()) {
            typed_.clear();
        }

        last_typed_ = timer_clock::now();
        typed_ += ascii_lowercase(text);

        if (labels_.empty()) {
            return true;
        }

        const bool repeated = std::ranges::all_of(typed_, [&](char character) { return character == typed_.front(); });
        const std::string_view prefix = repeated ? std::string_view(typed_).substr(0, 1) : std::string_view(typed_);
        const std::size_t current = highlight_.value_or(labels_.size() - 1);
        const std::size_t start = repeated ? current + 1 : current;

        for (std::size_t step = 0; step < labels_.size(); ++step) {
            const std::size_t index = (start + step) % labels_.size();

            if (enabled(index) && ascii_lowercase(labels_[index]).starts_with(prefix)) {
                set_highlight(index);
                reveal(index);
                return true;
            }
        }

        return true;
    }

    option_list_source source_;
    std::vector<std::string> labels_;
    std::vector<bool> selection_;
    std::vector<bool> enabled_;
    std::vector<std::string> locales_;
    std::vector<shaped_text> shaped_;
    float scale_ = 0;
    float line_height_ = 0;
    std::optional<std::size_t> highlight_;
    mutable std::vector<a11y::node_id> option_ids_;
    float scroll_ = 0;
    bool reveal_highlight_ = false;
    std::string typed_;
    timer_clock::time_point last_typed_;
};

export class field_node : public styled_widget_node<field_style> {
public:
    field_node();

    using styled_widget_node::disabled;
    using styled_widget_node::keep_alive;

    void bind_text(std::function<std::optional<std::string>()> fn) {
        text_function_ = std::move(fn);
        rebind_text();
    }

    void bind_placeholder(std::function<std::string()> fn) {
        placeholder_function_ = std::move(fn);
        rebind_text();
    }

    void bind_prefix(std::function<std::string()> fn) {
        prefix_function_ = std::move(fn);
        rebind_affixes();
    }

    void bind_suffix(std::function<std::string()> fn) {
        suffix_function_ = std::move(fn);
        rebind_affixes();
    }

    const std::string& prefix() const { return prefix_; }
    const std::string& suffix() const { return suffix_; }

    void set_editor(element editor) {
        detach_child(std::exchange(editor_, std::move(editor)));
        has_editor_ = true;
        attach_child(editor_);
    }

    const element& editor() const { return editor_; }

    std::optional<a11y::node_id> labelled_child() const override { return editor_.accessibility_id(); }

    std::function<void(bool)> editor_focus_handler(std::function<void(bool)> handler) {
        return [alive = std::weak_ptr(keep_alive()), handler = std::move(handler)](bool focused) {
            if (!alive.expired()) {
                detail::invoke_callback(handler, focused);
            }
        };
    }

    void set_editor_focused(bool focused) {
        if (std::exchange(editor_focused_, focused) != focused) {
            invalidate_paint();
        }
    }
    bool editor_focused() const { return editor_focused_; }

    void set_error(bool error) {
        if (std::exchange(error_, error) != error) {
            invalidate_paint();
        }
    }
    bool error() const { return error_; }

    const std::string& text() const { return text_; }
    bool placeholder_shown() const { return placeholder_shown_; }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        if (has_editor()) {
            visit(editor_);
        }
    }

    aqr::size natural_size(float scale) override {
        const auto& style = this->style();
        scale_ = scale;
        shaped_ = shape_text(style.text, text_.empty() ? " " : text_, scale);
        shaped_prefix_ = shape_text(style.text, prefix_, scale);
        shaped_suffix_ = shape_text(style.text, suffix_, scale);
        const float line = (shaped_.ascent + shaped_.descent) / scale;

        if (has_editor()) {
            const float width = bounded_preferred(editor_.measure_width(scale));
            editor_.measure_height(width, scale);
        }

        return {*style.width, line + style.padding->top + style.padding->bottom};
    }

    std::optional<float> baseline(aqr::size content) override {
        const auto& style = this->style();
        const float inner = content.height - style.padding->top - style.padding->bottom;

        if (has_editor()) {
            const auto found = editor_.baseline({text_area().width, inner});
            return found ? std::optional(style.padding->top + *found) : std::nullopt;
        }

        return style.padding->top + ((inner - ((shaped_.ascent + shaped_.descent) / scale_)) / 2) + (shaped_.ascent / scale_);
    }

    void arrange(rect) override {
        if (has_editor()) {
            arrange_child(editor_, text_area());
        }
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        const bool focused = has_focus() || editor_focused_;
        const color border = error_ ? *style.error_border : (focused ? *style.focus_border : *style.border);
        const float hover = has_editor() ? 0.0f : hover_fade_();
        const rect box = bounds();
        target.fill_rounded_rect(box, *style.corner_radius, style.background->mix(*style.hover_background, hover));
        target.stroke_rounded_rect(box, *style.corner_radius, *style.border_width, border);
        const rect area = text_area();

        if (has_editor()) {
            editor_.paint(target);
        } else if (!text_.empty()) {
            target.push_clip({area.x, box.y, area.width, box.height});
            const float line = (shaped_.ascent + shaped_.descent) / scale_;
            target.draw_text(
                {directed({area.x, 0, shaped_.width / scale_, 0}, area, layout_direction()).x, area.y + (area.height - line) / 2 + shaped_.ascent / scale_}, shaped_,
                placeholder_shown_ ? *style.placeholder : (disabled() ? *style.disabled : *style.text.fill)
            );
            target.pop_clip();
        }

        const rect inner = shrunk_by(content_bounds(), *style.padding, layout_direction());
        const color affix = disabled() ? *style.disabled : *style.affix;
        const float baseline = area.y + (area.height - (shaped_.ascent + shaped_.descent) / scale_) / 2 + shaped_.ascent / scale_;

        if (!prefix_.empty()) {
            target.draw_text({directed({inner.x, 0, shaped_prefix_.width / scale_, 0}, inner, layout_direction()).x, baseline}, shaped_prefix_, affix);
        }

        if (!suffix_.empty()) {
            const float suffix_x = right_to_left() ? area.x - style.affix_spacing - shaped_suffix_.width / scale_ : area.x + area.width + style.affix_spacing;
            target.draw_text({suffix_x, baseline}, shaped_suffix_, affix);
        }

        if (has_indicator()) {
            paint_indicator(target, indicator_area());
        }
    }

    bool focusable() const override { return !has_editor(); }

    void on_focus_change(bool) override { invalidate_paint(); }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
            if (std::exchange(hovered_, true)) {
                return false;
            }

            hover_fade_.set(true, transition());

            invalidate_paint();
            return true;
        case mouse_event_type::leave:
            if (!std::exchange(hovered_, false)) {
                return false;
            }

            hover_fade_.set(false, transition());

            invalidate_paint();
            return true;
        default:
            return false;
        }
    }

protected:
    bool has_editor() const { return has_editor_; }

    virtual bool has_indicator() const { return false; }

    virtual float indicator_extent() const { return style().indicator_size; }

    virtual void paint_indicator(canvas&, rect) const {}

    rect text_area() const {
        const auto& style = this->style();
        const rect area = shrunk_by(content_bounds(), *style.padding, layout_direction());
        const float before = prefix_.empty() ? 0 : shaped_prefix_.width / scale_ + style.affix_spacing;
        float after = has_indicator() ? indicator_extent() + style.indicator_spacing : 0;

        if (!suffix_.empty()) {
            after += shaped_suffix_.width / scale_ + style.affix_spacing;
        }

        return directed({area.x + before, area.y, std::max(area.width - before - after, 0.0f), area.height}, area, layout_direction());
    }

    rect indicator_area() const {
        const rect area = shrunk_by(content_bounds(), *style().padding, layout_direction());
        const float extent = indicator_extent();
        return directed({area.x + area.width - extent, area.y, extent, area.height}, area, layout_direction());
    }

private:
    void rebind_text() {
        text_binding_.reset();
        text_binding_.emplace([this] {
            auto value = text_function_ ? text_function_() : std::nullopt;
            const bool placeholder = !value;
            std::string next = placeholder ? (placeholder_function_ ? placeholder_function_() : std::string{}) : *std::move(value);

            if (next == text_ && placeholder == placeholder_shown_) {
                return;
            }

            text_ = std::move(next);
            placeholder_shown_ = placeholder;
            invalidate_layout();
        });
    }

    void rebind_affixes() {
        affix_binding_.reset();
        affix_binding_.emplace([this] {
            std::string prefix = prefix_function_ ? prefix_function_() : std::string{};
            std::string suffix = suffix_function_ ? suffix_function_() : std::string{};

            if (prefix == prefix_ && suffix == suffix_) {
                return;
            }

            prefix_ = std::move(prefix);
            suffix_ = std::move(suffix);
            invalidate_layout();
        });
    }

    std::function<std::optional<std::string>()> text_function_;
    std::function<std::string()> placeholder_function_;
    std::function<std::string()> prefix_function_;
    std::function<std::string()> suffix_function_;
    std::optional<effect> affix_binding_;
    std::string prefix_;
    std::string suffix_;
    shaped_text shaped_prefix_;
    shaped_text shaped_suffix_;
    std::optional<effect> text_binding_;
    std::string text_;
    bool placeholder_shown_ = true;
    shaped_text shaped_;
    float scale_ = 1;
    bool hovered_ = false;
    state_fade hover_fade_;
    element editor_;
    bool has_editor_ = false;
    bool editor_focused_ = false;
    bool error_ = false;
};

field_node::field_node() : hover_fade_([this] { invalidate_paint(); }) {}

export class picker_node : public field_node {
public:
    signal<bool> open = signal<bool>(false);

    void set_popup_content(element content, bool takes_keys = true) {
        set_popup({.open = open, .content = std::move(content), .takes_keys = takes_keys});
    }

    bool on_key(const key_event& event) override {
        if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.super) {
            return false;
        }

        if (event.key != key::space && event.key != key::enter && event.key != key::down && event.key != key::up) {
            return false;
        }

        open.set(true);
        return true;
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::combo_box;
        into.actions = {a11y::action::click};
        into.invalid_entry = error();

        if (placeholder_shown()) {
            into.name = text();
        } else if (!has_editor()) {
            into.value_text = text();
        }

        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click || request.target != accessibility_id() || disabled()) {
            return false;
        }

        open.set(!untracked([&] { return open(); }));
        return true;
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::press:
            if (event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            editor().focus();

            open.set(!untracked([&] { return open(); }));
            pressed_ = true;
            return true;
        case mouse_event_type::release:
            return event.button == mouse_button::left && std::exchange(pressed_, false);
        case mouse_event_type::cancel:
            return std::exchange(pressed_, false);
        default:
            return field_node::on_mouse(event);
        }
    }

protected:
    bool has_indicator() const override { return true; }

    void paint_indicator(canvas& target, rect area) const override {
        const auto& style = this->style();
        const rect chevron{area.x, area.y + (area.height - style.indicator_size) / 2, style.indicator_size, style.indicator_size};
        paint_chevron(target, chevron, style.indicator_width, disabled() ? *style.disabled : *style.indicator);
    }

private:
    bool pressed_ = false;
};

void set_picker_open(picker_node& field, bool shown) {
    if (!shown || !field.disabled()) {
        field.open.set(shown);
    }
}

text_input_style editor_style(const field_style& field) {
    return {
        .text = field.text,
        .padding = insets{},
        .width = 0.0f,
        .corner_radius = 0.0f,
        .border_width = 0.0f,
        .background = color{}.with_alpha(0),
        .border = color{}.with_alpha(0),
        .focus_border = color{}.with_alpha(0),
        .placeholder = field.placeholder,
        .disabled = field.disabled,
        .selection = {},
        .selected_text = {},
        .caret = {},
        .caret_width = {},
        .undo_group_interval = {},
        .undo_limit = {},
    };
}
}

}
