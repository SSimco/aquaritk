export module aqr.controls:text_input;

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

/** Appearance and spacing of single-line text editors. */
export struct text_input_style {
    using theme_type = control_metrics;

    text_style text{};
    std::optional<insets> padding{};
    std::optional<float> width{};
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
    std::optional<std::chrono::milliseconds> undo_group_interval{};
    std::optional<std::size_t> undo_limit{};

    bool operator==(const text_input_style&) const = default;
    /** Lists the text input style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&text_input_style::corner_radius, &text_input_style::border_width, &text_input_style::background, &text_input_style::border, &text_input_style::focus_border, &text_input_style::placeholder, &text_input_style::disabled, &text_input_style::selection, &text_input_style::selected_text, &text_input_style::caret, &text_input_style::caret_width, &text_input_style::undo_group_interval, &text_input_style::undo_limit}, nested_paint_fields(&text_input_style::text)); }
};

/** Fills unset text input styles from the theme and control metrics. */
export text_input_style resolve_style(text_input_style style, const theme& source, const control_metrics& metrics) {
    return {
        .text = resolve_style(std::move(style.text), source),
        .padding = style.padding.value_or(metrics.field_padding),
        .width = style.width.value_or(metrics.field_width),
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
        .undo_group_interval = style.undo_group_interval.value_or(source.undo_group_interval),
        .undo_limit = style.undo_limit.value_or(source.undo_limit),
    };
}

namespace detail {

export struct text_input_node : text_editor_node<text_input_style> {
    explicit text_input_node(aqr::binding<std::string> source, bool password = false) : text_editor_node(std::move(source), password) {
        bind_value();
    }

    using text_editor_node::display_text;
    using text_editor_node::preedit;
    using text_editor_node::text_bounds;
    using text_editor_node::visible_caret;

    shaped_text shaped;
    shaped_text shaped_placeholder;
    std::size_t shaped_size = 0;
    float scroll = 0;
    std::optional<effect> reveal_binding;

    void inspect(diagnostics& into) const override {
        if (password) {
            into.kind("password_input").add("revealed", revealed, revealed ? "revealed" : "hidden");
        } else {
            into.kind("text_input").add("text", value);
        }

        into.flag("read only", read_only).flag("disabled", disabled());
    }

    void bind_reveal(std::function<bool()> fn) {
        reveal_binding.reset();
        reveal_binding.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            const bool next = fn();

            if (std::exchange(revealed, next) != next) {
                refresh_text();
                invalidate(invalidation::layout);
            }
        });
    }

    float line_height() const { return (shaped.ascent + shaped.descent) / scale; }

    bool has_carets() const { return shaped.carets.size() == shaped_size + 1; }

    float display_x(std::size_t offset, bool upstream = false) const {
        return offset <= shaped_size && has_carets() ? shaped.caret({offset, upstream}) / scale : 0;
    }

    float caret_x(std::size_t offset) const { return display_x(display_offset(offset)); }

    float text_left(const shaped_text& text) const {
        const rect area = text_bounds();
        const float extra = area.width - *style().caret_width - text.width / scale;
        return area.x - scroll + (text.right_to_left && extra > 0 ? extra : 0);
    }

    std::vector<std::size_t> display_stops() const {
        return segments().boundaries() | std::views::transform([this](std::size_t offset) { return display_offset(offset); }) | std::ranges::to<std::vector>();
    }

    text_position position_at(point target) const override {
        if (!has_carets()) {
            return {};
        }

        const text_position found = nearest_caret(shaped, display_stops(), (target.x - text_left(shaped)) * scale);
        return {value_offset(found.offset), preedit().empty() && found.upstream};
    }

    float shown_caret_x() const { return display_x(visible_caret().value_or(display_offset(caret())), preedit().empty() && upstream()); }

    rect caret_rect() const override {
        const rect area = text_bounds();
        return {text_left(shaped) + shown_caret_x(), area.y, *style().caret_width, line_height()};
    }

    std::optional<text_place<std::size_t>> visual_place(text_place<std::size_t> from, bool right) const override {
        if (!preedit().empty() || !has_carets()) {
            return std::nullopt;
        }

        const auto next = visual_neighbor(shaped, display_stops(), {display_offset(from.position), from.upstream}, right);
        return next ? text_place<std::size_t>{value_offset(next->offset), next->upstream} : from;
    }

    bool right_to_left_at(text_place<std::size_t>) const override { return shaped.right_to_left; }

    bool multi_line() const override { return false; }

    std::vector<a11y::text_line> accessibility_lines() const override {
        const rect area = text_bounds();
        const float origin = text_left(shaped);
        const std::size_t length = accessibility_offset(value.size());
        a11y::text_line line{.start = 0, .end = length, .bounds = {}, .carets = {}, .trailing = {}};
        line.carets.reserve(length + 1);
        line.trailing.reserve(length + 1);

        for (std::size_t offset = 0; offset <= length; ++offset) {
            const std::size_t document = accessibility_value_offset(offset);
            const std::size_t shown = display_offset(document);
            line.carets.push_back(origin + display_x(shown));
            line.trailing.push_back(password ? origin + display_x(display_offset(segments().next(document)), true) : origin + (has_carets() ? shaped.trailing[shown] / scale : 0));
        }

        line.bounds = {origin, area.y, shaped.width / scale, line_height()};
        return {std::move(line)};
    }

    std::string accepted_text(std::string_view text) const override {
        std::string result;
        result.reserve(text.size());

        for (std::size_t index = 0; index < text.size(); ++index) {
            if (text[index] == '\r' && index + 1 < text.size() && text[index + 1] == '\n') {
                continue;
            }

            result.push_back(text[index] == '\n' || text[index] == '\r' ? ' ' : text[index]);
        }

        return result;
    }

    void reshape() override {
        const std::string shown = display_text();
        shaped_size = shown.size();
        shaped = shape_text(style().text, shown, scale, *this->direction);
        shaped_placeholder = shape_text(style().text, placeholder_text, scale, *this->direction);
    }

    void keep_caret_visible() override {
        const float width = text_bounds().width;
        const float x = shown_caret_x();

        if (x - scroll < 0) {
            scroll = x;
        } else if (x - scroll > width - *style().caret_width) {
            scroll = x - width + *style().caret_width;
        }

        scroll = std::clamp(scroll, 0.0f, std::max(shaped.width / scale + *style().caret_width - width, 0.0f));
    }

    aqr::size natural_size(float new_scale) override {
        scale = new_scale;
        reshape();
        return {*style().width, grown_by({0, line_height()}, *style().padding).height};
    }

    std::optional<float> baseline(aqr::size) override { return style().padding->top + shaped.ascent / scale; }

    void arrange(rect) override { keep_caret_visible(); }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        target.fill_rounded_rect(bounds(), *style.corner_radius, *style.background);
        target.stroke_rounded_rect(bounds(), *style.corner_radius, *style.border_width, focused ? *style.focus_border : *style.border);
        const rect area = text_bounds();
        const rect inside = content_bounds();
        target.push_clip({area.x, inside.y, area.width, inside.height});
        const float origin = text_left(shaped);
        const auto [start, end] = selection();
        const auto spans = [&](std::size_t from, std::size_t to) {
            return shaped.extents(from, to) | std::views::transform([&](const std::pair<float, float>& span) {
                       return rect{origin + span.first / scale, area.y, (span.second - span.first) / scale, line_height()};
                   }) |
                   std::ranges::to<std::vector>();
        };
        const auto selected = focused && start != end && preedit().empty() ? spans(display_offset(start), display_offset(end)) : std::vector<rect>{};

        for (const rect& part : selected) {
            target.fill_rounded_rect(part, 0, *style.selection);
        }

        if (value.empty() && preedit().empty()) {
            target.draw_text({text_left(shaped_placeholder), area.y + shaped_placeholder.ascent / scale}, shaped_placeholder, *style.placeholder);
        } else {
            const point baseline{origin, area.y + shaped.ascent / scale};
            target.draw_text(baseline, shaped, disabled() ? *style.disabled : *style.text.fill);

            if (*style.selected_text != *style.text.fill) {
                for (const rect& part : selected) {
                    target.push_clip(part);
                    target.draw_text(baseline, shaped, *style.selected_text);
                    target.pop_clip();
                }
            }
        }

        if (!preedit().empty()) {
            const float y = area.y + line_height() - *style.caret_width / 2;

            for (const rect& part : spans(display_offset(caret()), display_offset(caret()) + preedit_display_size())) {
                target.draw_line({part.x, y}, {part.x + part.width, y}, *style.caret_width, *style.text.fill);
            }
        }

        if (focused && caret_shown() && visible_caret() && (start == end || !preedit().empty())) {
            target.fill_rounded_rect(caret_rect(), 0, *style.caret);
        }

        target.pop_clip();
    }
};
}

/** A single-line editor with keyboard, pointer, and input-method editing. */
export class text_input : public text_editor_widget<text_input, text_input_style> {
public:
    /** Creates a single-line editor with its own initial text. */
    explicit text_input(std::string value)
        : text_input(signal<std::string>(std::move(value))) {}

    /** Creates a single-line editor that reads and writes a text binding. */
    explicit text_input(aqr::binding<std::string> value)
        : text_editor_widget(std::make_shared<detail::text_input_node>(std::move(value))) {}
};
}
