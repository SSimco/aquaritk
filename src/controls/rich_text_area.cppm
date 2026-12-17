export module aqr.controls:rich_text_area;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :text_area;

namespace aqr {

namespace detail {

using format_change = std::function<void(span_style&, const text_style&)>;

struct rich_text_link {
    signal<span_style> format{span_style{}};
    std::function<void(const format_change&)> apply;
};

struct copied_format {
    std::string text;
    styled_text content;
};

copied_format& copied(bool primary) {
    static copied_format clipboard;
    static copied_format selection;
    return primary ? selection : clipboard;
}

format_change bold_change(bool on) {
    return [on](span_style& span, const text_style& base) {
        if (on) {
            span.weight = font_weight::bold;
        } else {
            span.weight = *base.weight >= font_weight::bold ? std::optional(font_weight::normal) : std::nullopt;
        }
    };
}

format_change italic_change(bool on) {
    return [on](span_style& span, const text_style& base) {
        span.italic = on == *base.italic ? std::nullopt : std::optional(on);
    };
}

format_change underline_change(bool on) {
    return [on](span_style& span, const text_style&) { span.underline = on; };
}

format_change strikethrough_change(bool on) {
    return [on](span_style& span, const text_style&) { span.strikethrough = on; };
}

bool is_bold(const span_style& format) {
    return format.weight.value_or(font_weight::normal) >= font_weight::semi_bold;
}

struct rich_text_area_node : text_area_node {
    explicit rich_text_area_node(aqr::binding<styled_text> outer)
        : text_area_node(aqr::binding<std::string>(signal<std::string>(untracked(outer).text))), outer(std::move(outer)) {
        outer_binding.emplace([this] { take_styled(this->outer()); });
    }

    aqr::binding<styled_text> outer;
    std::optional<effect> outer_binding;
    std::optional<span_style> typing_style;
    std::shared_ptr<rich_text_link> link;
    std::optional<styled_text> pasted;

    void inspect(diagnostics& into) const override {
        into.kind("rich_text_area")
            .add("text", value)
            .add("styles", styles.size(), std::format("{} styles", styles.size()))
            .flag("read only", read_only)
            .flag("disabled", disabled());
    }

    void take_styled(styled_text next) {
        if (next.text == value && next.ranges == styles) {
            return;
        }

        styles = std::move(next.ranges);
        typing_style.reset();

        if (next.text != value) {
            source.set(next.text);
            take_value(std::move(next.text));
        } else {
            refresh_text();
            invalidate_paint();
        }

        publish_format();
    }

    span_style style_at(std::size_t offset) const {
        const auto found = std::ranges::find_if(styles, [&](const styled_range& range) { return offset >= range.start && offset < range.end; });
        return found == styles.end() ? span_style{} : found->style;
    }

    span_style inserted_style(std::size_t start, std::size_t end) const {
        if (typing_style) {
            return *typing_style;
        }

        return style_at(end > start || start == 0 ? start : start - 1);
    }

    span_style current_format() const {
        const auto [start, end] = selection();
        span_style result = typing_style.value_or(inserted_style(start, end));
        result.weight = result.weight.value_or(*style().text.weight);
        result.italic = result.italic.value_or(*style().text.italic);
        return result;
    }

    void attach(std::shared_ptr<rich_text_link> next) {
        link = std::move(next);
        link->apply = [weak = std::weak_ptr(std::static_pointer_cast<rich_text_area_node>(keep_alive()))](const format_change& change) {
            if (const auto self = weak.lock()) {
                self->apply_format(change);
            }
        };
        publish_format();
    }

    void publish_format() {
        if (!link) {
            return;
        }

        if (span_style next = current_format(); untracked(link->format) != next) {
            link->format.set(std::move(next));
        }
    }

    void replace_value(std::size_t start, std::size_t end, std::string_view text) override {
        const span_style inserted = inserted_style(start, end);
        styled_text document{.text = std::move(value), .ranges = std::move(styles)};

        if (pasted && pasted->text == text) {
            document.replace(start, end, *pasted);
        } else {
            document.replace(start, end, text, inserted);
        }

        value = std::move(document.text);
        styles = std::move(document.ranges);
    }

    void paste_text(text_client_range range, std::string_view text) override {
        for (const bool primary : {false, true}) {
            const copied_format& memory = copied(primary);

            if (!memory.text.empty() && memory.text == text && accepted_text(text) == text) {
                pasted = memory.content;
                break;
            }
        }

        replace_text(range, text);
        pasted.reset();
    }

    void offered(std::string_view text, bool primary) override {
        const auto [start, end] = selection();
        copied_format& memory = copied(primary);
        memory.text = text;
        memory.content = styled_text{.text = value, .ranges = styles}.slice(start, end);
    }

    void committed() override {
        outer.set(styled_text{.text = value, .ranges = styles});
        publish_format();
    }

    void selection_changed() override {
        typing_style.reset();
        publish_format();
    }

    void apply_format(const format_change& change) {
        if (read_only || disabled()) {
            return;
        }

        const auto [start, end] = selection();

        if (start == end) {
            span_style next = typing_style.value_or(inserted_style(start, end));
            change(next, style().text);
            typing_style = std::move(next);
            publish_format();
            return;
        }

        apply_edit([&] {
            styled_text document{.text = std::move(value), .ranges = std::move(styles)};
            document.restyle(start, end, [&](span_style& next) { change(next, style().text); });
            value = std::move(document.text);
            styles = std::move(document.ranges);
        });
    }

    bool handle_shortcut(const key_event& event) override {
        const key_modifiers& held = event.modifiers;

        if (event.type != key_event_type::press || !held.control || held.shift || held.alt || held.super) {
            return false;
        }

        const span_style format = current_format();

        switch (event.key) {
        case key::b:
            apply_format(bold_change(!is_bold(format)));
            return true;
        case key::i:
            apply_format(italic_change(!*format.italic));
            return true;
        case key::u:
            apply_format(underline_change(!format.underline));
            return true;
        default:
            return false;
        }
    }

    std::vector<styled_range> display_styles() const {
        if (preedit().empty()) {
            return styles;
        }

        styled_text document{.text = value, .ranges = styles};
        document.replace(caret(), caret(), preedit(), inserted_style(caret(), caret()));
        return document.ranges;
    }

    std::vector<text_run> display_runs() const override {
        const auto base = styled_run(style().text, {}, scale, 0);

        if (!base) {
            return {};
        }

        std::vector<text_run> result{*base};
        const std::size_t size = value.size() + preedit().size();
        std::size_t offset = 0;
        const auto add = [&](std::size_t end, const span_style& span) {
            if (end > offset) {
                add_run(result, styled_run(style().text, span, scale, end).value_or(text_run{.font = base->font, .pixel_size = base->pixel_size, .end = end, .box = std::nullopt}));
                offset = end;
            }
        };

        for (const styled_range& range : display_styles()) {
            add(range.start, {});
            add(range.end, range.style);
        }

        add(size, {});
        return result;
    }

    void for_each_part(const paragraph_line& line, const styled_range& range, const auto& visit) const {
        for (const shaped_style& part : line.text.styles) {
            const std::size_t from = std::max(range.start, line.start + part.start);
            const std::size_t to = std::min(range.end, line.start + part.end);

            if (from >= to) {
                continue;
            }

            for (const auto [left, right] : line.text.extents(from - line.start, to - line.start)) {
                visit(line.left + left, right - left, part.metrics);
            }
        }
    }

    void paint_backgrounds(canvas& target, point origin) const override {
        const auto shown = display_styles();

        for (const styled_range& range : shown) {
            if (!range.style.background) {
                continue;
            }

            for (const paragraph_line& line : layout.lines()) {
                for_each_part(line, range, [&](float left, float width, const font_metrics& metrics) {
                    const float top = line.baseline() - metrics.ascent;
                    const rect box{origin.x + left / scale, origin.y + top / scale, width / scale, (metrics.ascent + metrics.descent) / scale};
                    target.fill_rounded_rect(box, 0, *range.style.background);
                });
            }
        }
    }

    void paint_line(canvas& target, point origin, const paragraph_line& line, color fill, bool selected) const override {
        const point pen{origin.x + line.left / scale, origin.y + line.baseline() / scale};

        if (selected || fill != *style().text.fill) {
            target.draw_text(pen, line.text, fill);
            return;
        }

        const auto shown = display_styles();
        std::vector<text_color> colors;

        for (const styled_range& range : shown) {
            const std::size_t from = std::max(range.start, line.start);
            const std::size_t to = std::min(range.end, line.end);

            if (range.style.fill && from < to) {
                colors.push_back({from - line.start, to - line.start, *range.style.fill});
            }
        }

        target.draw_text(pen, line.text, fill, colors);

        for (const styled_range& range : shown) {
            const color rule_fill = range.style.fill.value_or(fill);
            const auto rule = [&](float left, float width, float offset, float thickness) {
                const float height = std::max(1.0f, std::round(thickness));
                const float top = std::round(line.baseline() + offset - height / 2);
                target.fill_rounded_rect({origin.x + left / scale, origin.y + top / scale, width / scale, height / scale}, 0, rule_fill);
            };

            for_each_part(line, range, [&](float left, float width, const font_metrics& metrics) {
                if (range.style.underline) {
                    rule(left, width, metrics.underline_offset, metrics.underline_thickness);
                }

                if (range.style.strikethrough) {
                    rule(left, width, metrics.strikeout_offset, metrics.strikeout_thickness);
                }
            });
        }
    }

    bool describe_accessibility(a11y::node& into) const override {
        text_area_node::describe_accessibility(into);
        into.text->default_attributes = default_text_attributes(style().text);
        into.text->attribute_runs = attribute_runs(styles, style().text);
        return true;
    }
};
}

/** Formats the text of the rich text area it's attached to. Copies share the same state. */
export class rich_text_controller {
public:
    /** Creates an unattached controller ready to bind to an editor. */
    rich_text_controller() : link_(std::make_shared<detail::rich_text_link>()) {}

    /**
        Returns the format at the caret or selection start, with weight and slant set. Reads track
        format changes in an effect.
    */
    span_style format() const { return link_->format(); }
    /** Returns whether the active formatting uses a bold weight. */
    bool bold() const { return detail::is_bold(format()); }
    /** Returns whether the active formatting is italic. */
    bool italic() const { return format().italic.value_or(false); }
    /** Returns whether the active formatting is underlined. */
    bool underline() const { return format().underline; }
    /** Returns whether the active formatting has a strikethrough. */
    bool strikethrough() const { return format().strikethrough; }

    /** Toggles bold on the selection, or for subsequently typed text. */
    void toggle_bold() const {
        apply(detail::bold_change(!untracked([this] { return bold(); })));
    }

    /** Toggles italic on the selection, or for subsequently typed text. */
    void toggle_italic() const {
        apply(detail::italic_change(!untracked([this] { return italic(); })));
    }

    /** Toggles underline on the selection, or for subsequently typed text. */
    void toggle_underline() const {
        apply(detail::underline_change(!untracked([this] { return underline(); })));
    }

    /** Toggles strikethrough on the selection, or for subsequently typed text. */
    void toggle_strikethrough() const {
        apply(detail::strikethrough_change(!untracked([this] { return strikethrough(); })));
    }

    /** Sets the font family. An empty value restores the widget's style. */
    void set_family(std::optional<std::string> family) const {
        apply([family](span_style& span, const text_style&) { span.family = family; });
    }

    /** Sets the font weight for the selection or for subsequently typed text. */
    void set_weight(font_weight value) const {
        detail::require_weight(value);
        apply([value](span_style& span, const text_style&) { span.weight = value; });
    }

    /** Sets the size multiplier. An empty value restores the widget's style. */
    void set_scale(std::optional<float> factor) const {
        if (factor) {
            detail::require_scale(*factor);
        }

        apply([factor](span_style& span, const text_style&) { span.scale = factor == 1.0f ? std::nullopt : factor; });
    }

    /** Sets or clears the text color override. */
    void set_fill(std::optional<color> value) const {
        apply([value](span_style& span, const text_style&) { span.fill = value; });
    }

    /** Sets or clears the background color override. */
    void set_background(std::optional<color> value) const {
        apply([value](span_style& span, const text_style&) { span.background = value; });
    }

    /** Clears formatting overrides on the selection or for subsequently typed text. */
    void clear_formatting() const {
        apply([](span_style& span, const text_style&) { span = {}; });
    }

    void apply(const detail::format_change& change) const {
        if (link_->apply) {
            link_->apply(change);
        }
    }

private:
    friend class rich_text_area;

    std::shared_ptr<detail::rich_text_link> link_;
};

/** An editable multiline field with per-span text formatting. */
export class rich_text_area : public detail::text_area_widget<rich_text_area> {
public:
    /** Creates an editor with its own initial styled text. */
    explicit rich_text_area(styled_text value)
        : rich_text_area(aqr::binding<styled_text>(signal<styled_text>(std::move(value)))) {}

    /** Creates an editor that reads and writes the styled text binding. */
    explicit rich_text_area(aqr::binding<styled_text> value)
        : text_area_widget(std::make_shared<detail::rich_text_area_node>(std::move(value))) {}

    /** One controller formats one area. Attaching it to another area moves it. */
    rich_text_area controller(const rich_text_controller& target) const {
        auto result = *this;
        this->node_as<detail::rich_text_area_node>().attach(target.link_);
        return result;
    }
};

}
