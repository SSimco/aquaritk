export module aqr.controls:text_area;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance, scrolling, and line limits for multiline text editors. */
export struct text_area_style {
    using theme_type = control_metrics;

    text_style text{};
    std::optional<insets> padding{};
    std::optional<float> width{};
    std::optional<std::size_t> min_rows{};
    std::optional<std::size_t> max_rows;
    std::optional<float> tab_size{};
    std::optional<float> corner_radius{};
    std::optional<float> border_width{};
    std::optional<color> background{};
    std::optional<color> border{};
    std::optional<color> focus_border{};
    std::optional<color> placeholder{};
    std::optional<color> disabled{};
    std::optional<color> selection{};
    std::optional<color> selected_text{};
    std::optional<color> caret{};
    std::optional<float> caret_width{};
    std::optional<float> bar_width{};
    std::optional<float> active_bar_width{};
    std::optional<float> min_thumb_length{};
    std::optional<color> bar{};
    std::optional<color> hover_bar{};
    std::optional<color> pressed_bar{};
    std::optional<color> bar_track{};
    std::optional<std::chrono::milliseconds> undo_group_interval{};
    std::optional<std::size_t> undo_limit{};

    bool operator==(const text_area_style&) const = default;
    /** Lists the text area style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&text_area_style::corner_radius, &text_area_style::border_width, &text_area_style::background, &text_area_style::border, &text_area_style::focus_border, &text_area_style::placeholder, &text_area_style::disabled, &text_area_style::selection, &text_area_style::selected_text, &text_area_style::caret, &text_area_style::caret_width, &text_area_style::bar_width, &text_area_style::active_bar_width, &text_area_style::min_thumb_length, &text_area_style::bar, &text_area_style::hover_bar, &text_area_style::pressed_bar, &text_area_style::bar_track, &text_area_style::undo_group_interval, &text_area_style::undo_limit}, nested_paint_fields(&text_area_style::text)); }
};

/** Fills unset text area styles from the theme and control metrics. */
export text_area_style resolve_style(text_area_style style, const theme& source, const control_metrics& metrics) {
    return {
        .text = resolve_style(std::move(style.text), source),
        .padding = style.padding.value_or(metrics.field_padding),
        .width = style.width.value_or(metrics.field_width),
        .min_rows = style.min_rows.value_or(metrics.text_area_min_rows),
        .max_rows = style.max_rows.value_or(metrics.text_area_max_rows),
        .tab_size = style.tab_size.value_or(metrics.tab_size),
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .border_width = style.border_width.value_or(source.border_width),
        .background = style.background.value_or(source.colors.surface),
        .border = style.border.value_or(source.colors.border),
        .focus_border = style.focus_border.value_or(source.colors.accent),
        .placeholder = style.placeholder.value_or(source.colors.muted_text),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .selection = style.selection.value_or(source.colors.selection),
        .selected_text = style.selected_text.value_or(source.colors.selected_text),
        .caret = style.caret.value_or(source.colors.text),
        .caret_width = style.caret_width.value_or(source.caret_width),
        .bar_width = style.bar_width.value_or(source.scroll_idle_bar_width),
        .active_bar_width = style.active_bar_width.value_or(source.scroll_bar_width),
        .min_thumb_length = style.min_thumb_length.value_or(source.scroll_min_thumb_length),
        .bar = style.bar.value_or(source.colors.track),
        .hover_bar = style.hover_bar.value_or(source.colors.accent_hover),
        .pressed_bar = style.pressed_bar.value_or(source.colors.accent),
        .bar_track = style.bar_track.value_or(source.colors.control),
        .undo_group_interval = style.undo_group_interval.value_or(source.undo_group_interval),
        .undo_limit = style.undo_limit.value_or(source.undo_limit),
    };
}

namespace detail {

export struct text_area_node : text_editor_node<text_area_style> {
    explicit text_area_node(aqr::binding<std::string> source) : text_editor_node(std::move(source)) {
        bind_value();
    }

    using text_editor_node::text_bounds;

    paragraph layout;
    paragraph placeholder_layout;
    bool wraps = true;
    std::optional<effect> wrap_binding;

    void bind_wrap(std::function<bool()> fn) {
        wrap_binding.reset();
        wrap_binding.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            const bool next = fn();

            if (wraps == next) {
                return;
            }

            wraps = next;
            scroll.x = 0;
            invalidate_layout();
        });
    }

    bool takes_tab = true;
    point scroll;
    float wrap_width = 0;
    float row_height = 0;
    std::optional<float> measured_height;

    enum class bar_axis {
        none,
        horizontal,
        vertical,
    };
    struct bar_geometry {
        rect track;
        rect thumb;
        float maximum = 0;
    };
    bar_axis hovered_bar = bar_axis::none;
    bar_axis pressed_bar = bar_axis::none;
    bool dragging_bar = false;
    float bar_grab = 0;
    rect arranged_text_;

    void inspect(diagnostics& into) const override {
        into.kind("text_area")
            .add("text", value)
            .add("wraps", wraps, wraps ? std::nullopt : std::optional<std::string>("no wrap"))
            .flag("read only", read_only)
            .flag("disabled", disabled());
    }

    bool uses_tab() const override { return takes_tab && !read_only; }

    void on_keyboard_focus(bool) override {}

    std::optional<float> wrap_pixels() const {
        return wraps ? std::optional(aqr::wrap_pixels(wrap_width, scale)) : std::nullopt;
    }

    void reshape() override {
        const paragraph_options options{.max_width = wrap_pixels(), .tab_size = *style().tab_size, .direction = *this->direction, .fallback = text_fallback(layout_direction()), .alignment = text_alignment::start};
        const std::vector<text_run> runs = display_runs();
        layout = runs.empty() ? layout_text(style().text, display_text(), scale, options, layout) : paragraph(runs, display_text(), options, layout);
        placeholder_layout = layout_text(style().text, placeholder_text, scale, options);
    }

    virtual std::vector<text_run> display_runs() const { return {}; }

    virtual void paint_backgrounds(canvas&, point) const {}

    virtual void paint_line(canvas& target, point origin, const paragraph_line& line, color fill, bool) const {
        target.draw_text({origin.x + line.left / scale, origin.y + line.baseline() / scale}, line.text, fill);
    }

    float text_height() const { return layout.height() / scale; }
    float text_width() const { return layout.width() / scale; }

    float fitted_height(float height) const {
        const auto rows = [&](std::size_t count) { return static_cast<float>(count) * row_height; };
        return std::clamp(height, rows(*style().min_rows), rows(std::max(*style().min_rows, *style().max_rows)));
    }

    void text_changed() override {
        reshape();

        if (measured_height && fitted_height(text_height()) != *measured_height) {
            invalidate_layout();
        }

        keep_caret_visible();
    }

    text_position shown_caret() const {
        return {visible_caret().value_or(display_offset(caret())), preedit().empty() && upstream()};
    }

    rect caret_in_text() const {
        if (layout.lines().empty()) {
            return {0, 0, *style().caret_width, row_height};
        }

        const text_position position = shown_caret();
        const point place = layout.caret(position);
        return {place.x / scale, place.y / scale, *style().caret_width, layout.lines()[layout.line_index(position)].height() / scale};
    }

    point text_origin() const {
        const rect area = text_bounds();
        return {area.x - scroll.x, area.y - scroll.y};
    }

    rect caret_rect() const override {
        const rect place = caret_in_text();
        const point origin = text_origin();
        return {origin.x + place.x, origin.y + place.y, place.width, place.height};
    }

    point scroll_limit() const {
        const rect area = text_bounds();
        const float width = wraps ? 0 : std::max(text_width(), caret_in_text().x) + *style().caret_width;
        return {std::max(width - area.width, 0.0f), std::max(text_height() - area.height, 0.0f)};
    }

    void keep_caret_visible() override {
        const rect area = text_bounds();
        const rect place = caret_in_text();

        if (place.y < scroll.y) {
            scroll.y = place.y;
        } else if (place.y + place.height > scroll.y + area.height) {
            scroll.y = place.y + place.height - area.height;
        }

        if (place.x < scroll.x) {
            scroll.x = place.x;
        } else if (place.x + place.width > scroll.x + area.width) {
            scroll.x = place.x + place.width - area.width;
        }

        const point limit = scroll_limit();
        scroll = {std::clamp(scroll.x, 0.0f, limit.x), std::clamp(scroll.y, 0.0f, limit.y)};
    }

    text_position position_at(point target) const override {
        const point origin = text_origin();
        const text_position found = layout.position_at({(target.x - origin.x) * scale, (target.y - origin.y) * scale});
        return {value_offset(found.offset), preedit().empty() && found.upstream};
    }

    bool multi_line() const override { return true; }

    std::vector<a11y::text_line> accessibility_lines() const override {
        const point origin = text_origin();
        std::vector<a11y::text_line> result;

        if (layout.lines().empty()) {
            if (value.empty()) {
                result.push_back({.start = 0, .end = 0, .bounds = {origin.x, origin.y, 0, row_height}, .carets = {origin.x}, .trailing = {origin.x}});
            }

            return result;
        }

        for (const paragraph_line& shown : layout.lines()) {
            a11y::text_line line{.start = value_offset(shown.start), .end = value_offset(shown.end), .bounds = {}, .carets = {}, .trailing = {}};
            const float left = origin.x + shown.left / scale;
            line.bounds = {left, origin.y + shown.top / scale, shown.text.width / scale, shown.height() / scale};
            line.carets.reserve(line.end - line.start + 1);
            line.trailing.reserve(line.end - line.start + 1);

            for (std::size_t offset = line.start; offset <= line.end; ++offset) {
                const std::size_t index = std::clamp(display_offset(offset), shown.start, shown.end) - shown.start;
                const bool placed = index < shown.text.carets.size();
                line.carets.push_back(left + (placed ? shown.text.carets[index] : 0) / scale);
                line.trailing.push_back(left + (placed ? shown.text.trailing[index] : 0) / scale);
            }

            result.push_back(std::move(line));
        }

        return result;
    }

    std::string accepted_text(std::string_view text) const override {
        std::string result;
        result.reserve(text.size());

        for (std::size_t index = 0; index < text.size(); ++index) {
            if (text[index] == '\r' && index + 1 < text.size() && text[index + 1] == '\n') {
                continue;
            }

            result.push_back(text[index] == '\r' ? '\n' : text[index]);
        }

        return result;
    }

    std::pair<std::size_t, std::size_t> line_range(std::size_t offset) const override {
        const std::size_t before = offset == 0 ? std::string::npos : value.rfind('\n', offset - 1);
        const std::size_t after = value.find('\n', offset);
        return {before == std::string::npos ? 0 : before + 1, after == std::string::npos ? value.size() : after};
    }

    bool has_lines() const { return preedit().empty() && !layout.lines().empty(); }

    std::optional<text_place<std::size_t>> line_edge(text_place<std::size_t> from, bool end) const override {
        if (!has_lines()) {
            return std::nullopt;
        }

        const paragraph_line& line = layout.lines()[layout.line_index({from.position, from.upstream})];
        return end ? text_place<std::size_t>{line.end, line.wrapped} : text_place<std::size_t>{line.start};
    }

    float vertical_x(text_place<std::size_t> from) const override { return layout.caret({from.position, from.upstream}).x / scale; }

    std::optional<text_place<std::size_t>> visual_place(text_place<std::size_t> from, bool right) const override {
        if (!has_lines()) {
            return std::nullopt;
        }

        const text_position next = layout.move_visually({from.position, from.upstream}, right);
        return text_place<std::size_t>{next.offset, next.upstream};
    }

    bool right_to_left_at(text_place<std::size_t> from) const override { return has_lines() && layout.right_to_left({from.position, from.upstream}); }

    std::optional<text_place<std::size_t>> vertical_place(text_edit_command command, text_place<std::size_t> from, float x) const override {
        if (!has_lines()) {
            return std::nullopt;
        }

        using enum text_edit_command;
        const auto page = static_cast<std::ptrdiff_t>(std::max(1.0f, std::floor(text_bounds().height / row_height)));
        std::ptrdiff_t count = command == move_up || command == move_page_up ? -1 : 1;

        if (command == move_page_up || command == move_page_down) {
            count *= page;
        }

        const auto target = static_cast<std::ptrdiff_t>(layout.line_index({from.position, from.upstream})) + count;

        if (target < 0) {
            return text_place<std::size_t>{0};
        }

        if (target >= std::ssize(layout.lines())) {
            return text_place<std::size_t>{value.size()};
        }

        const text_position found = layout.position_in_line(static_cast<std::size_t>(target), x * scale);
        return text_place<std::size_t>{found.offset, found.upstream};
    }

    bool scroll_to(point next) {
        const point limit = scroll_limit();
        next = {std::clamp(next.x, 0.0f, limit.x), std::clamp(next.y, 0.0f, limit.y)};

        if (next.x == scroll.x && next.y == scroll.y) {
            return false;
        }

        scroll = next;
        invalidate_paint();
        return true;
    }

    bool handle_wheel(const mouse_event& event) override { return scroll_to({scroll.x + event.scroll.x, scroll.y + event.scroll.y}); }

    bar_geometry bar(bar_axis axis) const {
        const point limit = scroll_limit();
        const bool horizontal = axis == bar_axis::horizontal;
        const float maximum = horizontal ? limit.x : limit.y;

        if (axis == bar_axis::none || maximum <= 0) {
            return {};
        }

        const rect inside = shrunk_by(content_bounds(), insets::uniform(*style().border_width), layout_direction());
        const rect area = text_bounds();
        const float thickness = *style().active_bar_width;
        const rect placed = horizontal ? rect{inside.x, inside.y + inside.height - thickness, inside.width - (limit.y > 0 ? thickness : 0), thickness}
                                       : rect{inside.x + inside.width - thickness, inside.y, thickness, inside.height - (limit.x > 0 ? thickness : 0)};
        const rect track = directed(placed, inside, layout_direction());
        const float length = horizontal ? track.width : track.height;
        const float shown = horizontal ? area.width / (area.width + limit.x) : area.height / text_height();
        const float thumb_length = std::min(length, std::max(*style().min_thumb_length, length * shown));
        const float position = (horizontal ? scroll.x : scroll.y) / maximum * (length - thumb_length);
        const rect thumb = horizontal ? rect{track.x + position, track.y, thumb_length, thickness}
                                      : rect{track.x, track.y + position, thickness, thumb_length};
        return {track, thumb, maximum};
    }

    bar_axis bar_at(point position) const {
        for (const bar_axis axis : {bar_axis::vertical, bar_axis::horizontal}) {
            const auto geometry = bar(axis);

            if (geometry.maximum > 0 && aqr::contains(geometry.track, position)) {
                return axis;
            }
        }

        return bar_axis::none;
    }

    bool update_bar_hover(point position) {
        const auto next = selecting() ? bar_axis::none : bar_at(position);

        if (std::exchange(hovered_bar, next) == next) {
            return false;
        }

        invalidate_paint();
        return true;
    }

    bool drag_bar_to(point position) {
        const auto geometry = bar(pressed_bar);

        if (!dragging_bar || geometry.maximum <= 0) {
            return false;
        }

        const bool horizontal = pressed_bar == bar_axis::horizontal;
        const float travel = horizontal ? geometry.track.width - geometry.thumb.width : geometry.track.height - geometry.thumb.height;

        if (travel <= 0) {
            return false;
        }

        const float coordinate = horizontal ? position.x - geometry.track.x : position.y - geometry.track.y;
        const float offset = std::clamp((coordinate - bar_grab) / travel, 0.0f, 1.0f) * geometry.maximum;
        return scroll_to(horizontal ? point{offset, scroll.y} : point{scroll.x, offset});
    }

    bool press_bar(const mouse_event& event) {
        const auto axis = bar_at(event.position);

        if (axis == bar_axis::none) {
            return false;
        }

        pressed_bar = axis;
        const auto geometry = bar(axis);
        const bool horizontal = axis == bar_axis::horizontal;
        const float coordinate = horizontal ? event.position.x : event.position.y;
        const float thumb_start = horizontal ? geometry.thumb.x : geometry.thumb.y;

        if (aqr::contains(geometry.thumb, event.position)) {
            dragging_bar = true;
            bar_grab = coordinate - thumb_start;
        } else {
            const rect area = text_bounds();
            const float page = (horizontal ? area.width : area.height) * (coordinate < thumb_start ? -1.0f : 1.0f);
            scroll_to(horizontal ? point{scroll.x + page, scroll.y} : point{scroll.x, scroll.y + page});
        }

        invalidate_paint();
        return true;
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move: {
            if (pressed_bar != bar_axis::none) {
                const bool moved = drag_bar_to(event.position);
                return update_bar_hover(event.position) || moved;
            }

            const bool changed = update_bar_hover(event.position);
            return text_editor_node::on_mouse(event) || changed;
        }
        case mouse_event_type::leave: {
            const bool changed = std::exchange(hovered_bar, bar_axis::none) != bar_axis::none;

            if (changed) {
                invalidate_paint();
            }

            return text_editor_node::on_mouse(event) || changed;
        }
        case mouse_event_type::press:
            if (event.button == mouse_button::left && pressed_bar == bar_axis::none && press_bar(event)) {
                return true;
            }

            return text_editor_node::on_mouse(event);
        case mouse_event_type::release:
            if (event.button != mouse_button::left || pressed_bar == bar_axis::none) {
                return text_editor_node::on_mouse(event);
            }

            drag_bar_to(event.position);
            pressed_bar = bar_axis::none;
            dragging_bar = false;
            update_bar_hover(event.position);
            invalidate_paint();
            return true;
        case mouse_event_type::cancel:
            if (pressed_bar != bar_axis::none || hovered_bar != bar_axis::none) {
                invalidate_paint();
            }

            pressed_bar = hovered_bar = bar_axis::none;
            dragging_bar = false;
            return text_editor_node::on_mouse(event);
        default:
            return text_editor_node::on_mouse(event);
        }
    }

    cursor_shape cursor() const override {
        return hovered_bar != bar_axis::none || pressed_bar != bar_axis::none ? cursor_shape::arrow : text_editor_node::cursor();
    }

    axis_constraints measure_width(float new_scale) override {
        scale = new_scale;
        const shaped_text sample = shape_text(style().text, " ", scale);
        row_height = (sample.ascent + sample.descent) / scale;
        return content_sized(*style().width);
    }

    axis_constraints measure_height(float width, float) override {
        wrap_width = std::max(width - style().padding->start - style().padding->end, 0.0f);
        reshape();
        measured_height = fitted_height(text_height());
        return content_sized(*measured_height + style().padding->top + style().padding->bottom);
    }

    std::optional<float> baseline(aqr::size) override {
        const auto& lines = (value.empty() && preedit().empty() ? placeholder_layout : layout).lines();

        if (lines.empty()) {
            return std::nullopt;
        }

        return style().padding->top + lines.front().baseline() / scale;
    }

    void arrange(rect) override {
        const rect before = std::exchange(arranged_text_, text_bounds());
        const rect area = arranged_text_;

        if (area.width != wrap_width) {
            wrap_width = area.width;
            layout.wrap(wrap_pixels());
            placeholder_layout.wrap(wrap_pixels());
        }

        if (area.width != before.width || area.height != before.height) {
            keep_caret_visible();
        } else {
            const point limit = scroll_limit();
            scroll = {std::clamp(scroll.x, 0.0f, limit.x), std::clamp(scroll.y, 0.0f, limit.y)};
        }
    }

    void paint_bar(canvas& target, bar_axis axis) const {
        const auto geometry = bar(axis);

        if (geometry.maximum <= 0) {
            return;
        }

        const bool active = hovered_bar == axis || pressed_bar == axis;
        const float thickness = active ? *style().active_bar_width : std::min(*style().bar_width, *style().active_bar_width);
        rect thumb = geometry.thumb;

        if (axis == bar_axis::horizontal) {
            thumb.y += (thumb.height - thickness) / 2;
            thumb.height = thickness;
        } else {
            thumb.x += (thumb.width - thickness) / 2;
            thumb.width = thickness;
        }

        const color fill = pressed_bar == axis ? *style().pressed_bar : hovered_bar == axis ? *style().hover_bar
                                                                                            : *style().bar;

        if (active) {
            target.fill_rounded_rect(geometry.track, *style().active_bar_width / 2, *style().bar_track);
        }

        if (thickness > 0) {
            target.fill_rounded_rect(thumb, thickness / 2, fill);
        }
    }

    void paint(canvas& target) const override {
        target.fill_rounded_rect(bounds(), *style().corner_radius, *style().background);
        target.stroke_rounded_rect(bounds(), *style().corner_radius, *style().border_width, focused ? *style().focus_border : *style().border);
        const rect area = text_bounds();
        const rect inside = content_bounds();
        target.push_clip({area.x, inside.y, area.width, inside.height});
        const point origin = text_origin();
        const auto shifted = [&](const rect& part) {
            return rect{origin.x + part.x / scale, origin.y + part.y / scale, part.width / scale, part.height / scale};
        };
        const auto [start, end] = selection();

        if (!value.empty() || !preedit().empty()) {
            paint_backgrounds(target, origin);
        }

        if (focused && start != end && preedit().empty()) {
            for (const rect& part : layout.selection(start, end)) {
                target.fill_rounded_rect(shifted(part), 0, *style().selection);
            }
        }

        const bool empty = value.empty() && preedit().empty();
        const color fill = empty ? *style().placeholder : disabled() ? *style().disabled
                                                                     : *style().text.fill;

        for (const paragraph_line& line : (empty ? placeholder_layout : layout).lines()) {
            const float top = origin.y + line.top / scale;

            if (top + line.height() / scale < inside.y || top > inside.y + inside.height) {
                continue;
            }

            paint_line(target, origin, line, fill, false);
        }

        if (focused && start != end && preedit().empty() && *style().selected_text != *style().text.fill) {
            for (const rect& part : layout.selection(start, end)) {
                const rect place = shifted(part);
                target.push_clip(place);

                for (const paragraph_line& line : layout.lines()) {
                    const float top = origin.y + line.top / scale;

                    if (top + line.height() / scale < place.y || top > place.y + place.height) {
                        continue;
                    }

                    paint_line(target, origin, line, *style().selected_text, true);
                }

                target.pop_clip();
            }
        }

        for (const rect& part : layout.selection(caret(), caret() + preedit().size())) {
            const rect place = shifted(part);
            const float y = place.y + place.height - *style().caret_width / 2;
            target.draw_line({place.x, y}, {place.x + place.width, y}, *style().caret_width, *style().text.fill);
        }

        if (focused && caret_shown() && visible_caret() && (start == end || !preedit().empty())) {
            const rect place = caret_rect();
            target.fill_rounded_rect(place, 0, *style().caret);
        }

        target.pop_clip();
        paint_bar(target, bar_axis::vertical);
        paint_bar(target, bar_axis::horizontal);
    }
};

}

namespace detail {

template <class Derived>
class text_area_widget : public text_editor_widget<Derived, text_area_style> {
public:
    Derived wrap() const { return wrap(true); }

    Derived wrap(value_source<bool> auto enabled) const {
        auto result = this->self();
        this->template node_as<text_area_node>().bind_wrap(as_value_factory<bool>(std::move(enabled)));
        return result;
    }

    Derived accepts_tab(bool enabled = true) const {
        auto result = this->self();
        this->template node_as<text_area_node>().takes_tab = enabled;
        return result;
    }

protected:
    using text_editor_widget<Derived, text_area_style>::text_editor_widget;
};
}

/** An editable multiline text field with wrapping and scrolling. */
export class text_area : public detail::text_area_widget<text_area> {
public:
    /** Creates a multiline editor with its own initial text. */
    explicit text_area(std::string value)
        : text_area(signal<std::string>(std::move(value))) {}

    /** Creates a multiline editor that reads and writes a text binding. */
    explicit text_area(aqr::binding<std::string> value)
        : text_area_widget(std::make_shared<detail::text_area_node>(std::move(value))) {}
};

}
