export module aqr.widgets:label;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.gui;
import :theme;
import :source;
import :widget;
import :inherited;
import :text_selector;
import :icon;
import :rich_text;

namespace aqr {

/** Controls which parts of text are visible when a line is wider than its box. */
export enum class text_overflow {
    clip,
    visible,
    ellipsis,
    start_ellipsis,
    middle_ellipsis,
};

/** A link's context menu: the link, the text of an item that copies it, and the copy action. */
export struct link_menu_request {
    std::string uri;
    std::string copy_text;
    std::function<void()> copy;
};

/**
    Builds the context menu of links in labels. Labels find the nearest builder that `aqr::provide`
    gives, and show no menu on links without one. `aqr::link_menu()` returns the bundled menu.
*/
export struct link_menu_builder {
    std::function<element(const link_menu_request&)> build;
};

/** Text, overflow, and link appearance for labels. */
export struct label_style {
    text_style text{};
    float min_width = 0;
    text_alignment alignment = text_alignment::start;
    text_overflow overflow = text_overflow::clip;
    bool marquee = false;
    float marquee_speed = 30;
    std::chrono::milliseconds marquee_delay{750};
    std::optional<color> link{};
    std::optional<color> link_hover{};
    focus_ring_style focus_ring{};
    std::string copy_link_text = "Copy Link";
    std::optional<color> selection{};
    std::optional<color> selected_text{};
    std::optional<color> caret{};
    std::optional<float> caret_width{};

    bool operator==(const label_style&) const = default;
    /** Lists label style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&label_style::alignment, &label_style::link, &label_style::link_hover, &label_style::copy_link_text, &label_style::selection, &label_style::selected_text, &label_style::caret, &label_style::caret_width}, nested_paint_fields(&label_style::text), nested_paint_fields(&label_style::focus_ring)); }
};

/** Fills unset label styles from the theme. */
export label_style resolve_style(label_style style, const theme& source) {
    detail::require(std::isfinite(style.marquee_speed) && style.marquee_speed > 0, "The marquee speed must be finite and positive.");
    detail::require(style.marquee_delay.count() >= 0, "The marquee delay must not be negative.");
    return {
        .text = resolve_style(std::move(style.text), source),
        .min_width = style.min_width,
        .alignment = style.alignment,
        .overflow = style.overflow,
        .marquee = style.marquee,
        .marquee_speed = style.marquee_speed,
        .marquee_delay = style.marquee_delay,
        .link = style.link.value_or(source.colors.link),
        .link_hover = style.link_hover.value_or(source.colors.link_hover),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
        .copy_link_text = std::move(style.copy_link_text),
        .selection = style.selection.value_or(source.colors.selection),
        .selected_text = style.selected_text.value_or(source.colors.selected_text),
        .caret = style.caret.value_or(source.colors.text),
        .caret_width = style.caret_width.value_or(source.caret_width),
    };
}

/** Shows plain or rich text with optional wrapping, selection, and links. */
export class label : public styled_widget<label, label_style> {
public:
    /** Creates a label that follows a plain text source. */
    explicit label(value_source<std::string> auto text)
        : label([fn = as_value_factory<std::string>(std::move(text))] { return rich_text(fn()); }) {}

    /** Creates a label that follows a source of styled spans and links. */
    explicit label(value_source<rich_text> auto text)
        : styled_widget(std::make_shared<state>([]() { return label_style{}; })) {
        node_as<state>().bind_text(as_value_factory<rich_text>(std::move(text)));
    }

    /** Creates a rich label from individual spans. */
    template <class... Parts>
        requires(sizeof...(Parts) > 1 || (std::same_as<std::remove_cvref_t<Parts>, text_span> || ...)) && std::constructible_from<rich_text, Parts...>
    explicit label(Parts&&... parts) : label(rich_text(std::forward<Parts>(parts)...)) {}

    /** Replaces the contents with a plain text source. */
    label text(value_source<std::string> auto source) const {
        return bind([fn = as_value_factory<std::string>(std::move(source))] { return rich_text(fn()); });
    }

    /** Replaces the contents with a source of rich text. */
    label text(value_source<rich_text> auto source) const { return bind(as_value_factory<rich_text>(std::move(source))); }

    /** Returns the label's plain text. */
    std::string text() const { return node_as<state>().text; }

    /** Enables wrapping between lines. */
    label wrap() const { return wrap(true); }

    /** Makes wrapping follow a boolean source. */
    label wrap(value_source<bool> auto enabled) const {
        auto result = *this;
        auto& state = node_as<label::state>();
        state.wrap_binding.reset();
        state.wrap_binding.emplace([node = &state, fn = as_value_factory<bool>(std::move(enabled))] {
            const auto keep_alive = node->shared_from_this();
            const bool next = fn();

            if (node->wraps == next) {
                return;
            }

            node->wraps = next;
            node->invalidate_layout();
        });
        return result;
    }

    /** Places lines horizontally within the label. */
    label alignment(value_source<text_alignment> auto source) const {
        return bind_setting(&state::alignment_binding, as_value_factory<text_alignment>(std::move(source)), [](state& node, text_alignment next) {
            const text_alignment previous = node.placed_alignment();
            node.alignment = next;

            if (state::justifies(previous) != state::justifies(next)) {
                node.invalidate_layout();
            } else if (previous != next) {
                node.invalidate_paint();
            }
        });
    }

    /** Sets the reading direction or lets the text choose it automatically. */
    label direction(value_source<text_direction> auto source) const {
        return bind_setting(&state::direction_binding, as_value_factory<text_direction>(std::move(source)), [](state& node, text_direction next) {
            if (std::exchange(node.direction, next) != next) {
                node.invalidate_layout();
            }
        });
    }

    /** Controls how text that exceeds the label width is shown. */
    label overflow(value_source<text_overflow> auto source) const {
        return bind_setting(&state::overflow_binding, as_value_factory<text_overflow>(std::move(source)), [](state& node, text_overflow next) {
            if (std::exchange(node.overflow, next) != next) {
                node.invalidate_layout();
            }
        });
    }

    /** Limits the number of lines shown. Zero leaves the line count unlimited. */
    label max_lines(value_source<std::size_t> auto source) const {
        return bind_setting(&state::max_lines_binding, as_value_factory<std::size_t>(std::move(source)), [](state& node, std::size_t next) {
            if (std::exchange(node.max_lines, next) != next) {
                node.invalidate_layout();
            }
        });
    }

    /** Scrolls overflowing single-line text on hover or focus when using ellipsis overflow. */
    label marquee() const { return marquee(true); }

    /** Controls when the marquee behavior is enabled. */
    label marquee(value_source<bool> auto enabled) const {
        return bind_setting(&state::marquee_binding, as_value_factory<bool>(std::move(enabled)), [](state& node, bool next) {
            if (std::exchange(node.marquee, next) != next) {
                node.stop_marquee();
                node.invalidate_layout();
            }
        });
    }

    /** Enables text selection and copying. */
    label selectable() const { return selectable(true); }

    /** Makes text selection availability follow a boolean source. */
    label selectable(value_source<bool> auto enabled) const {
        return bind_setting(&state::selectable_binding, as_value_factory<bool>(std::move(enabled)), [](state& node, bool next) { node.set_selectable(next); });
    }

private:
    struct state;

    template <class T, class Apply>
    label bind_setting(std::optional<effect> state::* binding, std::function<T()> fn, Apply apply) const {
        auto result = *this;
        auto& node = node_as<state>();
        (node.*binding).reset();
        (node.*binding).emplace([target = &node, fn = std::move(fn), apply] {
            const auto keep_alive = target->shared_from_this();
            apply(*target, fn());
        });
        return result;
    }

    label bind(std::function<rich_text()> fn) const {
        auto result = *this;
        auto& state = node_as<label::state>();
        state.binding.reset();
        state.bind_text(std::move(fn));
        return result;
    }

    struct state : detail::styled_node<label_style> {
        explicit state(std::function<label_style()> style) : styled_node(std::move(style)) {}

        struct link_range {
            a11y::node_id id = 0;
            std::size_t start = 0;
            std::size_t end = 0;
            std::string uri;
            std::shared_ptr<std::function<void()>> on_click;
        };

        struct painted_range {
            std::size_t start = 0;
            std::size_t end = 0;
            span_style style;
            std::optional<std::size_t> link;
        };

        struct shown_line;

        struct link_box {
            rect bounds;
            const paragraph_line* line = nullptr;
            const shown_line* part = nullptr;
        };

        struct styled_box {
            rect bounds;
            const shown_line* part = nullptr;
            font_metrics metrics;
        };

        struct line_piece {
            std::size_t start = 0;
            std::size_t end = 0;
            float x = 0;
            float source_x = 0;
            float width = 0;
        };

        struct shown_line {
            const paragraph_line* line = nullptr;
            std::optional<shaped_text> cut;
            std::vector<line_piece> pieces;

            const shaped_text& glyphs() const { return cut ? *cut : line->text; }
        };

        rich_text content;
        std::string text;
        std::vector<link_range> links;
        std::vector<span_style> resolved;
        std::optional<effect> span_binding;
        std::vector<painted_range> styled;
        std::optional<effect> binding;
        paragraph lines;
        bool wraps = false;
        std::optional<effect> wrap_binding;
        std::optional<text_alignment> alignment;
        std::optional<effect> alignment_binding;
        text_direction direction = text_direction::automatic;
        std::optional<effect> direction_binding;
        std::optional<text_overflow> overflow;
        std::optional<effect> overflow_binding;
        std::optional<bool> marquee;
        std::optional<effect> marquee_binding;
        bool hovered = false;
        bool marquee_pressed = false;

        struct marquee_state {
            explicit marquee_state(state& owner) : ticker([&owner](auto now) { return owner.advance_marquee(now); }) {}

            aqr::ticker ticker;
            std::optional<effect> preferences_binding;
            std::optional<std::chrono::steady_clock::time_point> first_frame;
            float offset = 0;
            bool active = false;
            mutable bool painted = false;
        };

        std::unique_ptr<marquee_state> scrolling;
        std::size_t max_lines = 0;
        std::optional<effect> max_lines_binding;
        std::vector<std::size_t> graphemes;
        shaped_text ellipsis;
        std::vector<shown_line> shown;
        float scale = 1;
        std::optional<std::size_t> hovered_link;
        std::optional<std::size_t> pressed_link;
        std::optional<std::size_t> focused_link;

        struct selection_state {
            explicit selection_state(state& owner)
                : selector(detail::selectable_text<std::size_t>{
                      .end = [&owner] { return owner.text.size(); },
                      .next = [&owner](std::size_t offset) { return owner.segments().next(offset); },
                      .previous = [&owner](std::size_t offset) { return owner.segments().previous(offset); },
                      .next_word_end = [&owner](std::size_t offset) { return owner.segments().next_word_end(offset); },
                      .previous_word_start = [&owner](std::size_t offset) { return owner.segments().previous_word_start(offset); },
                      .word_at = [&owner](std::size_t offset) { return owner.segments().word_at(offset); },
                      .line_at = [&owner](std::size_t offset) { return owner.paragraph_at(offset); },
                      .text_between = [&owner](std::size_t start, std::size_t end) { return owner.text.substr(start, end - start); },
                      .place_at = [&owner](point target) { return owner.place_at(target); },
                      .line_edge = [&owner](place from, bool end) { return owner.line_edge(from, end); },
                      .caret_x = [&owner](place from) { return owner.caret_bounds(from).x; },
                      .move_visually = [&owner](place from, bool right) { return owner.visual_place(from, right); },
                      .right_to_left = [&owner](place from) { return owner.lines.right_to_left({from.position, from.upstream}); },
                      .move_vertically = [&owner](text_edit_command command, place from, float x) { return owner.vertical_place(command, from, x); },
                      .changed = [&owner](bool) {
                              owner.selection->blink.restart(owner.has_focus());
                              owner.invalidate_paint();
                              owner.invalidate_accessibility(); },
                      .offer = [&owner](std::string text, bool primary) {
                              const auto services = owner.updates_->services;

                              if (!services) {
                                  return;
                              }

                              const auto& offer = primary ? services->set_primary_selection_text : services->set_clipboard_text;

                              if (offer) {
                                  offer(std::move(text));
                              } },
                  }),
                  blink([&owner] { owner.invalidate_paint(); }) {}

            detail::text_selector<std::size_t> selector;
            detail::caret_blink blink;
            std::optional<text_segments> segments;
            std::optional<mouse_event> link_press;
        };

        using place = text_place<std::size_t>;

        std::unique_ptr<selection_state> selection;
        std::optional<effect> selectable_binding;

        void inspect(diagnostics& into) const override {
            std::string parts;
            const auto spans = content.spans();
            const auto settings_of = [&](std::size_t index) { return index < resolved.size() ? resolved[index] : spans[index].style; };
            const auto plain = [&](std::size_t index) { return !spans[index].is_link() && !spans[index].image && settings_of(index) == span_style{}; };

            if (std::ranges::all_of(std::views::iota(std::size_t{0}, spans.size()), plain)) {
                parts = std::format("{:?}", text);
            } else {
                for (std::size_t index = 0; index < spans.size(); ++index) {
                    const text_span& span = spans[index];

                    if (!parts.empty()) {
                        parts += ", ";
                    }

                    const std::string settings = describe_span(settings_of(index));

                    if (plain(index)) {
                        parts += std::format("{:?}", span.text);
                    } else if (span.image) {
                        parts += describe_image(*span.image, settings);
                    } else if (!span.is_link()) {
                        parts += std::format("text({:?}{})", span.text, settings);
                    } else if (span.uri.empty()) {
                        parts += std::format("link({:?}{})", span.text, settings);
                    } else {
                        parts += std::format("link({:?}, {:?}{})", span.text, span.uri, settings);
                    }
                }
            }

            std::string_view aligned;

            if (placed_alignment() == text_alignment::center) {
                aligned = "aligned center";
            } else if (placed_alignment() == text_alignment::end) {
                aligned = "aligned end";
            } else if (placed_alignment() == text_alignment::justify) {
                aligned = "justified";
            }

            std::string_view overflowing;

            switch (placed_overflow()) {
            case text_overflow::clip:
                break;
            case text_overflow::visible:
                overflowing = "overflow visible";
                break;
            case text_overflow::ellipsis:
                overflowing = "ellipsis";
                break;
            case text_overflow::start_ellipsis:
                overflowing = "start ellipsis";
                break;
            case text_overflow::middle_ellipsis:
                overflowing = "middle ellipsis";
                break;
            }

            const auto unless_empty = [](std::string_view outline) { return outline.empty() ? std::nullopt : std::optional<std::string>(outline); };
            into.kind("label")
                .add("text", text, parts)
                .flag("wraps", wraps)
                .add("alignment", diagnostic_symbol{aligned.empty() ? "start" : std::string(aligned)}, unless_empty(aligned))
                .add("overflow", diagnostic_symbol{overflowing.empty() ? "clip" : std::string(overflowing)}, unless_empty(overflowing))
                .flag("marquee", placed_marquee())
                .add("max lines", max_lines, max_lines == 0 ? std::nullopt : std::optional(std::format("max lines {}", max_lines)))
                .flag("selectable", selection != nullptr);
        }

        static std::string describe_image(const inline_image& image, const std::string& settings) {
            std::string parts = image.size ? std::format("{}x{}", image.size->width, image.size->height) : std::string();

            if (image.alignment == inline_alignment::baseline) {
                parts += ", baseline";
            }

            parts += settings;

            if (parts.starts_with(", ")) {
                parts.erase(0, 2);
            }

            return std::format("{}({})", image.size ? "inline_picture" : "inline_icon", parts);
        }

        static std::string describe_span(const span_style& span) {
            std::string result;

            if (span.family) {
                result += std::format(", family {:?}", *span.family);
            }

            if (span.weight == font_weight::bold) {
                result += ", bold";
            } else if (span.weight) {
                result += std::format(", weight {}", span.weight->value);
            }

            if (span.italic) {
                result += *span.italic ? ", italic" : ", upright";
            }

            if (span.scale) {
                result += std::format(", scale {}", *span.scale);
            }

            const std::array flags{
                std::pair{span.fill.has_value(), ", fill"},
                std::pair{span.background.has_value(), ", background"},
                std::pair{span.underline, ", underline"},
                std::pair{span.strikethrough, ", strikethrough"},
            };

            for (const auto& [set, name] : flags) {
                if (set) {
                    result += name;
                }
            }

            return result;
        }

        text_alignment placed_alignment() const { return alignment.value_or(style.alignment); }

        static bool justifies(text_alignment value) { return value == text_alignment::justify; }

        invalidation style_invalidation(const label_style& next) const override {
            if (justifies(placed_alignment()) != justifies(alignment.value_or(next.alignment))) {
                return invalidation::layout;
            }

            return styled_node::style_invalidation(next);
        }
        text_overflow placed_overflow() const { return overflow.value_or(style.overflow); }
        bool placed_marquee() const { return marquee.value_or(style.marquee); }

        bool can_marquee() const {
            return scrolling && placed_marquee() && elides() && !wraps && lines.lines().size() == 1 &&
                   content_bounds().width > 0 && lines.width() / scale > content_bounds().width &&
                   (hovered || focus_visible()) && !disabled() && !hidden() && !inert() &&
                   !untracked(system_preferences().reduced_motion);
        }

        bool marquee_paused() const { return marquee_pressed || (selection && (selection->selector.dragging() || !selection->selector.empty())); }

        void reset_marquee() {
            if (scrolling) {
                scrolling->ticker.stop();
                scrolling->first_frame.reset();
                scrolling->offset = 0;
                scrolling->active = false;
                scrolling->painted = false;
            }
        }

        void stop_marquee() {
            const bool active = scrolling && scrolling->active;
            reset_marquee();

            if (active) {
                cut_lines(wrap_pixels(content_bounds().width, scale));
                invalidate_paint();
                invalidate_accessibility();
            }
        }

        bool advance_marquee(std::chrono::steady_clock::time_point now) {
            if (!std::exchange(scrolling->painted, false) || !can_marquee()) {
                stop_marquee();
                return false;
            }

            if (marquee_paused()) {
                scrolling->first_frame.reset();
                return false;
            }

            if (!scrolling->first_frame) {
                scrolling->first_frame = now;
            }

            const double elapsed = std::chrono::duration<double>(now - *scrolling->first_frame).count();
            const double delay = std::chrono::duration<double>(style.marquee_delay).count();

            if (elapsed >= delay) {
                const float distance = lines.width() / scale - content_bounds().width;
                const double travel = static_cast<double>(distance) / style.marquee_speed;
                const double phase = std::fmod(elapsed - delay, 2 * (travel + delay));
                scrolling->offset = static_cast<float>(phase < travel + delay ? std::min(phase, travel) * style.marquee_speed : std::max(2 * travel + delay - phase, 0.0) * style.marquee_speed);
                if (!std::exchange(scrolling->active, true)) {
                    cut_lines(wrap_pixels(content_bounds().width, scale));
                }

                invalidate_accessibility();
            }

            invalidate_paint();
            return true;
        }

        bool elides() const {
            const text_overflow mode = placed_overflow();
            return mode != text_overflow::clip && mode != text_overflow::visible;
        }

        void bind_text(std::function<rich_text()> fn) {
            binding.emplace([this, fn = std::move(fn)] {
                const auto keep_alive = shared_from_this();
                auto next = fn();
                std::vector<link_range> next_links;
                std::size_t offset = 0;

                for (const text_span& span : next.spans()) {
                    if (span.is_link() && !span.text.empty()) {
                        const auto index = next_links.size();
                        const auto* previous = index < links.size() ? &links[index] : nullptr;
                        const bool same_link = previous && previous->uri == span.uri &&
                                               std::string_view(text).substr(previous->start, previous->end - previous->start) == span.text;
                        next_links.push_back({
                            .id = same_link ? previous->id : a11y::new_node_id(),
                            .start = offset,
                            .end = offset + span.text.size(),
                            .uri = span.uri,
                            .on_click = span.on_click ? std::make_shared<std::function<void()>>(span.on_click) : nullptr,
                        });
                    }

                    offset += span.text.size();
                }

                const bool same = next == content;
                links = std::move(next_links);

                if (same) {
                    return;
                }

                const auto has_images = [](const rich_text& value) { return std::ranges::any_of(value.spans(), [](const text_span& span) { return span.image.has_value(); }); };
                const bool images_changed = has_images(content) || has_images(next);
                content = std::move(next);
                hovered_link.reset();
                pressed_link.reset();
                focused_link.reset();

                if (auto joined = content.text(); joined != text) {
                    text = std::move(joined);
                    keep_selection_in_text();
                    invalidate_layout();
                } else if (images_changed) {
                    invalidate_layout();
                } else {
                    invalidate_paint();
                }

                bind_spans();
            });
        }

        void bind_spans() {
            span_binding.reset();
            const bool bound = std::ranges::any_of(content.spans(), [](const text_span& span) { return span.bindings != nullptr; });

            if (!bound) {
                apply_spans(untracked([&] { return resolve_spans(); }));
                return;
            }

            if (!context_) {
                const detail::theme_scope scope{read_only_signal<aqr::theme>([]() -> const aqr::theme& { return default_theme(); })};
                apply_spans(untracked([&] { return resolve_spans(); }));
                return;
            }

            span_binding.emplace([this, values = context_->inherited, source = detail::effective_theme_source(context_->theme_source(), updates_->window_active)] {
                const auto keep_alive = shared_from_this();
                const detail::theme_scope scope(source);
                const detail::inherited_scope inherited(values);
                apply_spans(resolve_spans());
            });
        }

        std::vector<span_style> resolve_spans() const {
            std::vector<span_style> result;
            result.reserve(content.spans().size());

            for (const text_span& span : content.spans()) {
                span_style& next = result.emplace_back(span.style);

                if (!span.bindings) {
                    continue;
                }

                const detail::span_bindings& bound = *span.bindings;
                const auto apply = [&](const auto& function, auto& field) {
                    if (function) {
                        field = function();
                    }
                };
                apply(bound.weight, next.weight);
                apply(bound.family, next.family);
                apply(bound.italic, next.italic);
                apply(bound.scale, next.scale);
                apply(bound.fill, next.fill);
                apply(bound.background, next.background);
                apply(bound.underline, next.underline);
                apply(bound.strikethrough, next.strikethrough);

                if (next.weight) {
                    detail::require_weight(*next.weight);
                }

                if (next.scale) {
                    detail::require_scale(*next.scale);
                }
            }

            return result;
        }

        void apply_spans(std::vector<span_style> next) {
            const auto same_shape = [](const span_style& left, const span_style& right) {
                return left.family == right.family && left.weight == right.weight && left.italic == right.italic && left.scale == right.scale;
            };
            const bool reshape = !std::ranges::equal(resolved, next, same_shape);
            const bool repaint = resolved != next;
            resolved = std::move(next);
            styled.clear();
            std::size_t offset = 0;
            std::size_t link_count = 0;

            for (std::size_t index = 0; index < resolved.size(); ++index) {
                const text_span& span = content.spans()[index];
                const std::size_t start = std::exchange(offset, offset + span.text.size());

                if (span.text.empty()) {
                    continue;
                }

                const auto link = span.is_link() ? std::optional(link_count++) : std::nullopt;

                if (link || resolved[index] != span_style{}) {
                    styled.push_back({.start = start, .end = offset, .style = resolved[index], .link = link});
                }
            }

            if (reshape) {
                invalidate_layout();
            } else if (repaint) {
                invalidate_paint();
            }
        }

        void bind_inherited() override {
            styled_node::bind_inherited();
            bind_spans();
        }

        axis_constraints measure_width(float new_scale) override {
            scale = new_scale;
            const std::vector<text_run> runs = shaping_runs();
            lines = runs.empty() ? paragraph() : paragraph(runs, text, {.direction = direction, .fallback = text_fallback(layout_direction()), .justify = justifies(placed_alignment())});
            graphemes = text_segments(text).boundaries();
            ellipsis = detail::shape_with(style.text, "\u2026", scale);
            show_lines();
            const float width = std::max(lines.width() / scale, style.min_width);

            if (wraps) {
                return {.min = std::max(lines.min_width() / scale, style.min_width), .preferred = width};
            }

            if (elides()) {
                return {.min = std::max(ellipsis.width / scale, style.min_width), .preferred = width};
            }

            return content_sized(width);
        }

        std::vector<text_run> shaping_runs() const {
            const auto base = font::find(detail::font_of(style.text));

            if (!base) {
                return {};
            }

            const float size = *style.text.size * scale;
            std::vector<text_run> result{{.font = *base, .pixel_size = size, .end = 0}};
            std::size_t offset = 0;

            for (std::size_t index = 0; index < resolved.size(); ++index) {
                const span_style& settings = resolved[index];
                offset += content.spans()[index].text.size();
                text_style chosen = style.text;
                chosen.family = settings.family.value_or(*chosen.family);
                chosen.weight = settings.weight.value_or(*chosen.weight);
                chosen.italic = settings.italic.value_or(*chosen.italic);
                const auto face = font::find(detail::font_of(chosen));
                const float span_size = size * settings.scale.value_or(1);
                text_run run{.font = face ? *face : *base, .pixel_size = span_size, .end = offset, .box = std::nullopt};

                if (const auto& image = content.spans()[index].image) {
                    const aqr::size box_size = image->size ? aqr::size{image->size->width * scale, image->size->height * scale} : aqr::size{span_size, span_size};
                    run.box = inline_box{.width = box_size.width, .height = box_size.height, .alignment = image->alignment};
                }

                text_run& last = result.back();

                if (!last.box && !run.box && &last.font.state() == &run.font.state() && last.pixel_size == run.pixel_size) {
                    last.end = offset;
                } else {
                    result.push_back(run);
                }
            }

            return result;
        }

        std::size_t shown_count() const { return max_lines == 0 ? lines.lines().size() : std::min(max_lines, lines.lines().size()); }

        float shown_height() const {
            const std::size_t count = shown_count();
            return count == 0 ? 0 : lines.lines()[count - 1].top + lines.lines()[count - 1].height();
        }

        axis_constraints measure_height(float width, float) override {
            lines.wrap(wraps ? std::optional(wrap_pixels(width, scale)) : std::nullopt);
            show_lines();
            return content_sized(shown_height() / scale);
        }

        std::optional<float> baseline(aqr::size) override {
            if (lines.lines().empty()) {
                return std::nullopt;
            }

            return lines.lines().front().baseline() / scale;
        }

        void arrange(rect bounds) override {
            const float previous_width = content_bounds().width;
            styled_node::arrange(bounds);

            if (wraps) {
                lines.wrap(wrap_pixels(content_bounds().width, scale));
            }

            if (previous_width != content_bounds().width) {
                reset_marquee();
            }

            cut_lines(wrap_pixels(content_bounds().width, scale));
        }

        void show_lines() {
            reset_marquee();

            if (placed_marquee() && !scrolling) {
                scrolling = std::make_unique<marquee_state>(*this);
                scrolling->preferences_binding.emplace([this] {
                    const auto keep_alive = shared_from_this();

                    if (system_preferences().reduced_motion()) {
                        stop_marquee();
                    }

                    invalidate_paint();
                });
            } else if (!placed_marquee()) {
                scrolling.reset();
            }

            cut_lines(wrap_pixels(content_bounds().width, scale));
        }

        void cut_lines(float available) {
            shown.clear();
            const std::size_t count = shown_count();
            const bool more = count < lines.lines().size();

            for (std::size_t index = 0; index < count; ++index) {
                const paragraph_line& line = lines.lines()[index];
                const bool last = more && index + 1 == count;

                if ((scrolling && scrolling->active) || !elides() || (!last && line.text.width <= available)) {
                    shown.push_back({.line = &line, .cut = std::nullopt, .pieces = {{line.start, line.end, 0}}});
                    continue;
                }

                shown.push_back(cut_line(line, available, last ? text_overflow::ellipsis : placed_overflow()));
            }
        }

        shown_line cut_line(const paragraph_line& line, float available, text_overflow mode) const {
            if (line.text.right_to_left || line.text.mixed_direction) {
                return cut_visual_line(line, available, mode);
            }

            const auto x = [&](std::size_t offset) { return line.text.carets[offset - line.start]; };
            std::size_t visible_end = line.end;
            while (visible_end > line.start && (text[visible_end - 1] == ' ' || text[visible_end - 1] == '\t')) {
                --visible_end;
            }
            std::vector<std::size_t> ends{line.start};

            for (auto at = std::ranges::upper_bound(graphemes, line.start); at != graphemes.end() && *at < visible_end; ++at) {
                ends.push_back(*at);
            }

            if (visible_end > line.start) {
                ends.push_back(visible_end);
            }

            const float room = std::max(available - ellipsis.width, 0.0f);
            const auto head_end = [&](float space) {
                std::size_t result = line.start;

                for (const std::size_t end : ends) {
                    if (x(end) - x(line.start) > space) {
                        break;
                    }

                    result = end;
                }

                return result;
            };
            const auto tail_start = [&](std::size_t from, float space) {
                for (const std::size_t start : ends) {
                    if (start >= from && x(visible_end) - x(start) <= space) {
                        return start;
                    }
                }

                return visible_end;
            };
            std::vector<line_piece> pieces;
            float ellipsis_x = 0;

            if (mode == text_overflow::start_ellipsis) {
                const std::size_t start = tail_start(line.start, room);
                pieces.push_back({start, visible_end, ellipsis.width});
            } else if (mode == text_overflow::middle_ellipsis) {
                const std::size_t head = head_end(room / 2);
                ellipsis_x = x(head) - x(line.start);
                pieces.push_back({line.start, head, 0});
                pieces.push_back({tail_start(head, room - ellipsis_x), visible_end, ellipsis_x + ellipsis.width});
            } else {
                const std::size_t head = head_end(room);
                ellipsis_x = x(head) - x(line.start);
                pieces.push_back({line.start, head, 0});
            }

            for (auto& piece : pieces) {
                piece.source_x = x(piece.start);
                piece.width = x(piece.end) - piece.source_x;
            }

            return render_cut(line, std::move(pieces), ellipsis_x);
        }

        shown_line cut_visual_line(const paragraph_line& line, float available, text_overflow mode) const {
            std::size_t visible_end = line.end;

            while (visible_end > line.start && (text[visible_end - 1] == ' ' || text[visible_end - 1] == '\t')) {
                --visible_end;
            }

            std::vector<std::size_t> boundaries{line.start, visible_end};

            for (const auto& run : line.text.runs) {
                for (const auto& glyph : run.glyphs) {
                    const std::size_t offset = line.start + glyph.cluster;

                    if (offset > line.start && offset < visible_end && std::ranges::binary_search(graphemes, offset)) {
                        boundaries.push_back(offset);
                    }
                }
            }

            for (const auto& box : line.text.boxes) {
                const std::size_t offset = line.start + box.offset;

                if (offset > line.start && offset < visible_end) {
                    boundaries.push_back(offset);
                }
            }

            std::ranges::sort(boundaries);
            boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
            std::vector<line_piece> units;

            for (std::size_t index = 1; index < boundaries.size(); ++index) {
                const auto start = boundaries[index - 1];
                const auto end = boundaries[index];
                float left = line.text.width;
                float right = 0;

                for (const auto& [a, b] : line.text.extents(start - line.start, end - line.start)) {
                    left = std::min(left, a);
                    right = std::max(right, b);
                }

                if (right >= left) {
                    units.push_back({start, end, 0, left, right - left});
                }
            }

            std::ranges::stable_sort(units, {}, &line_piece::source_x);
            const float room = std::max(available - ellipsis.width, 0.0f);
            const bool keep_right = line.text.right_to_left != (mode == text_overflow::start_ellipsis);
            const bool middle = mode == text_overflow::middle_ellipsis;
            std::size_t left_end = 0;
            std::size_t right_start = units.size();
            float left_width = 0;
            float right_width = 0;
            const float left_room = middle ? room / 2 : keep_right ? 0
                                                                   : room;

            while (left_end < right_start && left_width + units[left_end].width <= left_room) {
                left_width += units[left_end++].width;
            }

            const float right_room = middle ? room - left_width : keep_right ? room
                                                                             : 0;

            while (right_start > left_end && right_width + units[right_start - 1].width <= right_room) {
                right_width += units[--right_start].width;
            }

            std::vector<line_piece> pieces;
            float pen = 0;

            for (std::size_t index = 0; index < left_end; ++index) {
                auto piece = units[index];
                piece.x = pen;
                pen += piece.width;
                pieces.push_back(piece);
            }

            const float ellipsis_x = pen;
            pen += ellipsis.width;

            for (std::size_t index = right_start; index < units.size(); ++index) {
                auto piece = units[index];
                piece.x = pen;
                pen += piece.width;
                pieces.push_back(piece);
            }

            if (pieces.empty()) {
                pieces.push_back({line.start, line.start, 0, line.text.carets.front(), 0});
            }

            return render_cut(line, std::move(pieces), ellipsis_x);
        }

        shown_line render_cut(const paragraph_line& line, std::vector<line_piece> pieces, float ellipsis_x) const {
            shaped_text cut = line.text;
            cut.runs.clear();
            cut.boxes.clear();
            cut.carets = {0};
            cut.width = 0;

            for (const line_piece& piece : pieces) {
                const auto first = static_cast<std::uint32_t>(piece.start - line.start);
                const auto last = static_cast<std::uint32_t>(piece.end - line.start);

                for (const shaped_run& run : line.text.runs) {
                    shaped_run part{.font = run.font, .pixel_size = run.pixel_size, .glyphs = {}};

                    for (const shaped_glyph& glyph : run.glyphs) {
                        if (glyph.cluster >= first && glyph.cluster < last) {
                            part.glyphs.push_back({glyph.id, glyph.x - piece.source_x + piece.x, glyph.y, glyph.cluster});
                        }
                    }

                    if (!part.glyphs.empty()) {
                        cut.runs.push_back(std::move(part));
                    }
                }

                for (shaped_box box : line.text.boxes) {
                    if (box.offset >= first && box.offset < last) {
                        box.x += piece.x - piece.source_x;
                        cut.boxes.push_back(box);
                    }
                }

                cut.width = std::max(cut.width, piece.x + piece.width);
            }

            const auto past = static_cast<std::uint32_t>(line.end - line.start);

            for (const shaped_run& run : ellipsis.runs) {
                shaped_run part{.font = run.font, .pixel_size = run.pixel_size, .glyphs = {}};

                for (const shaped_glyph& glyph : run.glyphs) {
                    part.glyphs.push_back({glyph.id, glyph.x + ellipsis_x, glyph.y, past});
                }

                cut.runs.push_back(std::move(part));
            }

            cut.width = std::max(cut.width, ellipsis_x + ellipsis.width);
            return {.line = &line, .cut = std::move(cut), .pieces = std::move(pieces)};
        }

        float line_offset(const shown_line& line) const {
            const float extra = content_bounds().width - line.glyphs().width / scale;

            if (scrolling && scrolling->active) {
                return line.line->text.right_to_left ? extra + scrolling->offset : -scrolling->offset;
            }

            if (extra <= 0) {
                return 0;
            }

            text_alignment placed = justifies(placed_alignment()) ? text_alignment::start : placed_alignment();

            if (line.line->text.right_to_left && placed != text_alignment::center) {
                placed = placed == text_alignment::start ? text_alignment::end : text_alignment::start;
            }

            switch (placed) {
            case text_alignment::start:
                return 0;
            case text_alignment::center:
                return std::round(extra * scale / 2) / scale;
            case text_alignment::end:
                return std::min(std::round(extra * scale) / scale, extra);
            case text_alignment::justify:
                break;
            }

            return 0;
        }

        std::vector<link_box> boxes(std::size_t start, std::size_t end) const {
            std::vector<link_box> result;

            for (const shown_line& shown_part : shown) {
                add_boxes(shown_part, start, end, result);
            }

            return result;
        }

        void add_boxes(const shown_line& shown_part, std::size_t start, std::size_t end, std::vector<link_box>& result) const {
            const rect area = content_bounds();
            const paragraph_line& line = *shown_part.line;
            for (const line_piece& piece : shown_part.pieces) {
                const std::size_t from = std::max(start, piece.start);
                const std::size_t to = std::min(end, piece.end);

                if (from >= to) {
                    continue;
                }

                const float offset = area.x + line_offset(shown_part);

                if (!shown_part.cut) {
                    for (auto [left, right] : line.text.extents(from - line.start, to - line.start)) {
                        left = std::clamp(left, 0.0f, line.text.width);
                        right = std::clamp(right, 0.0f, line.text.width);

                        if (right > left) {
                            result.push_back({{offset + left / scale, area.y + line.top / scale, (right - left) / scale, line.height() / scale}, &line, &shown_part});
                        }
                    }

                    continue;
                }

                for (auto [left, right] : line.text.extents(from - line.start, to - line.start)) {
                    left = std::clamp(left - piece.source_x, 0.0f, piece.width);
                    right = std::clamp(right - piece.source_x, 0.0f, piece.width);

                    if (right > left) {
                        result.push_back({{offset + (piece.x + left) / scale, area.y + line.top / scale, (right - left) / scale, line.height() / scale}, &line, &shown_part});
                    }
                }
            }
        }

        std::vector<styled_box> styled_boxes(std::size_t start, std::size_t end) const {
            std::vector<styled_box> result;
            std::vector<link_box> found;

            for (const shown_line& shown_part : shown) {
                const paragraph_line& line = *shown_part.line;

                for (const shaped_style& part : line.text.styles) {
                    found.clear();
                    add_boxes(shown_part, std::max(start, line.start + part.start), std::min(end, line.start + part.end), found);

                    for (const link_box& box : found) {
                        result.push_back({.bounds = box.bounds, .part = &shown_part, .metrics = part.metrics});
                    }
                }
            }

            return result;
        }

        std::optional<std::size_t> link_at(point position) const {
            if (scrolling && scrolling->active && !aqr::contains(content_bounds(), position)) {
                return std::nullopt;
            }

            for (std::size_t index = 0; index < links.size(); ++index) {
                for (const link_box& box : boxes(links[index].start, links[index].end)) {
                    if (aqr::contains(box.bounds, position)) {
                        return index;
                    }
                }
            }

            return std::nullopt;
        }

        color link_color(std::size_t index) const { return hovered_link == index ? *style.link_hover : *style.link; }

        color span_color(const painted_range& range) const {
            if (range.style.fill) {
                return *range.style.fill;
            }

            return range.link ? link_color(*range.link) : *style.text.fill;
        }

        bool overflows() const {
            const rect area = content_bounds();

            if (area.y < bounds_.y || area.y + shown_height() / scale > bounds_.y + bounds_.height) {
                return true;
            }

            return std::ranges::any_of(shown, [&](const shown_line& line) {
                const float left = area.x + line_offset(line);
                return left < bounds_.x || left + (line.glyphs().width - wrap_slack) / scale > bounds_.x + bounds_.width;
            });
        }

        void paint(canvas& target) const override {
            if (can_marquee() && !marquee_paused()) {
                scrolling->painted = true;
                scrolling->ticker.start();
            }

            const bool moving = scrolling && scrolling->active;
            const bool clips = moving || (placed_overflow() != text_overflow::visible && overflows());

            if (clips) {
                target.push_clip(moving ? content_bounds() : bounds_);
            }

            paint_text(target);

            if (clips) {
                target.pop_clip();
            }

            if (focus_visible() && placed_marquee() && links.empty() && !selection) {
                detail::paint_focus_ring(target, bounds_, 0, style.focus_ring);
            }
        }

        void paint_text(canvas& target) const {
            const rect area = content_bounds();
            std::vector<text_color> colors;
            const bool focused = selection && has_focus();
            const auto [start, end] = selection ? selection->selector.range() : std::pair<std::size_t, std::size_t>{};
            const auto selected = focused && start != end ? boxes(start, end) : std::vector<link_box>{};

            for (const painted_range& range : styled) {
                if (!range.style.background) {
                    continue;
                }

                for (const styled_box& box : styled_boxes(range.start, range.end)) {
                    const float top = box.part->line->baseline() - box.metrics.ascent;
                    const float height = box.metrics.ascent + box.metrics.descent;
                    target.fill_rounded_rect({box.bounds.x, area.y + top / scale, box.bounds.width, height / scale}, 0, *range.style.background);
                }
            }

            for (const link_box& box : selected) {
                target.fill_rounded_rect(box.bounds, 0, *style.selection);
            }

            for (const shown_line& shown_part : shown) {
                const paragraph_line& line = *shown_part.line;
                colors.clear();

                for (const painted_range& range : styled) {
                    const std::size_t from = std::max(range.start, line.start);
                    const std::size_t to = std::min(range.end, line.end);

                    if (from < to && (range.link || range.style.fill)) {
                        colors.push_back({from - line.start, to - line.start, span_color(range)});
                    }
                }

                target.draw_text({area.x + line_offset(shown_part), area.y + line.baseline() / scale}, shown_part.glyphs(), *style.text.fill, colors);
            }

            paint_images(target);

            if (*style.selected_text != *style.text.fill) {
                for (const link_box& box : selected) {
                    target.push_clip(box.bounds);
                    target.draw_text({area.x + line_offset(*box.part), area.y + box.line->baseline() / scale}, box.part->glyphs(), *style.selected_text);
                    target.pop_clip();
                }
            }

            for (const painted_range& range : styled) {
                const bool underline = range.style.underline || range.link;

                if (!underline && !range.style.strikethrough) {
                    continue;
                }

                const color fill = span_color(range);

                for (const styled_box& box : styled_boxes(range.start, range.end)) {
                    if (underline) {
                        paint_rule(target, box, box.metrics.underline_offset, box.metrics.underline_thickness, fill);
                    }

                    if (range.style.strikethrough) {
                        paint_rule(target, box, box.metrics.strikeout_offset, box.metrics.strikeout_thickness, fill);
                    }
                }
            }

            if (focused && start == end && selection->blink.shown()) {
                target.fill_rounded_rect(caret_bounds({selection->selector.caret(), selection->selector.upstream()}), 0, *style.caret);
            }

            if (focus_visible() && focused_link && *focused_link < links.size()) {
                for (const link_box& box : boxes(links[*focused_link].start, links[*focused_link].end)) {
                    detail::paint_focus_ring(target, box.bounds, 0, style.focus_ring);
                }
            }
        }

        void paint_images(canvas& target) const {
            const rect area = content_bounds();
            std::size_t offset = 0;
            std::vector<std::pair<std::size_t, const text_span*>> images;

            for (const text_span& span : content.spans()) {
                if (span.image) {
                    images.emplace_back(offset, &span);
                }

                offset += span.text.size();
            }

            if (images.empty()) {
                return;
            }

            for (const shown_line& shown_part : shown) {
                const paragraph_line& line = *shown_part.line;

                for (const shaped_box& box : shown_part.glyphs().boxes) {
                    const auto found = std::ranges::find(images, line.start + box.offset, &std::pair<std::size_t, const text_span*>::first);

                    if (found == images.end()) {
                        continue;
                    }

                    const rect bounds{area.x + line_offset(shown_part) + box.x / scale, area.y + (line.baseline() - box.ascent) / scale, box.width / scale, box.height / scale};
                    const inline_image& image = *found->second->image;

                    if (!image.size) {
                        const icon_style tint{.fill = color_at(found->first), .size = bounds.width, .tinted = true};
                        paint_icon(target, {bounds.x, bounds.y}, image.content, tint);
                    } else if (const auto* document = std::get_if<svg_document>(&image.content)) {
                        target.draw_svg(bounds, *document, std::nullopt);
                    } else {
                        target.draw_image(bounds, std::get<aqr::image>(image.content));
                    }
                }
            }
        }

        color color_at(std::size_t offset) const {
            const auto found = std::ranges::find_if(styled, [&](const painted_range& range) { return offset >= range.start && offset < range.end; });
            return found == styled.end() ? *style.text.fill : span_color(*found);
        }

        void paint_rule(canvas& target, const styled_box& box, float offset, float thickness, color fill) const {
            const float height = std::max(1.0f, std::round(thickness));
            const float top = std::round(box.part->line->baseline() + offset - height / 2);
            target.fill_rounded_rect({box.bounds.x, content_bounds().y + top / scale, box.bounds.width, height / scale}, 0, fill);
        }

        void activate(std::size_t index) {
            const auto keep_alive = shared_from_this();
            const auto handler = links[index].on_click;
            const auto uri = links[index].uri;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler);
            } else {
                open_uri(uri);
            }
        }

        bool set_hovered(std::optional<std::size_t> index) { return std::exchange(hovered_link, index) != index; }

        bool on_mouse(const mouse_event& event) override {
            const auto keep_alive = shared_from_this();

            if (event.type == mouse_event_type::enter || event.type == mouse_event_type::move) {
                const bool inside = contains(event.position);

                if (std::exchange(hovered, inside) != inside && placed_marquee()) {
                    invalidate_paint();
                }

                if (!inside && !focus_visible()) {
                    stop_marquee();
                }
            } else if (event.type == mouse_event_type::leave) {
                hovered = false;

                if (!focus_visible()) {
                    stop_marquee();
                }
            }

            if (event.type == mouse_event_type::press && event.button == mouse_button::left) {
                marquee_pressed = true;

                if (scrolling) {
                    scrolling->ticker.stop();
                    scrolling->first_frame.reset();
                }
            }

            const bool handled = handle_mouse(event);

            if ((event.type == mouse_event_type::release && event.button == mouse_button::left) || event.type == mouse_event_type::cancel) {
                marquee_pressed = false;

                if (!marquee_paused()) {
                    stop_marquee();
                }

                if (placed_marquee()) {
                    invalidate_paint();
                }
            }

            return handled;
        }

        bool handle_mouse(const mouse_event& event) {
            switch (event.type) {
            case mouse_event_type::enter:
            case mouse_event_type::move: {
                const bool hover_changed = set_hovered(link_at(event.position));
                return (selection && drag_selection(event)) || hover_changed;
            }
            case mouse_event_type::leave:
                return set_hovered(std::nullopt);
            case mouse_event_type::press: {
                if (event.button != mouse_button::left) {
                    return false;
                }

                const auto index = link_at(event.position);
                focused_link = index;

                if (index && !(selection && event.modifiers.shift)) {
                    pressed_link = index;

                    if (selection) {
                        selection->link_press = event;
                    }

                    return true;
                }

                return selection && selection->selector.on_mouse(event);
            }
            case mouse_event_type::release: {
                if (event.button != mouse_button::left) {
                    return false;
                }

                if (!pressed_link) {
                    return selection && selection->selector.on_mouse(event);
                }

                const auto index = std::exchange(pressed_link, std::nullopt);

                if (selection) {
                    selection->link_press.reset();
                }

                if (link_at(event.position) == index) {
                    activate(*index);
                }

                return true;
            }
            case mouse_event_type::cancel:
                if (selection) {
                    selection->link_press.reset();
                    selection->selector.on_mouse(event);
                }

                return std::exchange(pressed_link, std::nullopt).has_value();
            default:
                return false;
            }
        }

        bool drag_selection(const mouse_event& event) {
            if (const auto& press = selection->link_press) {
                const float dx = event.position.x - press->position.x;
                const float dy = event.position.y - press->position.y;
                const float threshold = untracked(system_preferences().input).drag_threshold;

                if (dx * dx + dy * dy < threshold * threshold) {
                    return false;
                }

                pressed_link.reset();
                selection->selector.on_mouse(*std::exchange(selection->link_press, std::nullopt));
            }

            return selection->selector.on_mouse(event);
        }

        cursor_shape cursor() const override {
            if (hovered_link) {
                return cursor_shape::pointer;
            }

            return selection ? cursor_shape::text : cursor_shape::arrow;
        }

        bool accepts_focus() const override { return !links.empty() || selection || placed_marquee() || focus_opted_in(); }

        bool tab_stop() const override { return !links.empty() || placed_marquee() || focus_opted_in(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::label;
            into.name.clear();

            for (const text_span& span : content.spans()) {
                into.name += span.image ? span.image->alternative_text : span.text;
            }

            if (selection) {
                const auto [start, end] = selection->selector.range();
                into.text = a11y::text_content{
                    .value = text,
                    .caret = selection->selector.caret(),
                    .selection_start = start,
                    .selection_end = end,
                    .multi_line = true,
                    .lines = accessibility_lines(),
                    .words = segments().words(),
                    .sentences = segments().sentences(),
                };
                into.read_only = true;
                into.actions = {a11y::action::set_selection, a11y::action::copy_text};
            } else {
                const text_segments split(text);
                into.text = a11y::text_content{
                    .value = text,
                    .caret = 0,
                    .selection_start = 0,
                    .selection_end = 0,
                    .multi_line = true,
                    .lines = accessibility_lines(),
                    .words = split.words(),
                    .sentences = split.sentences(),
                };
            }

            into.text->default_attributes = default_attributes();
            into.text->attribute_runs = attribute_runs();
            into.active_descendant = accessibility_focus();
            return true;
        }

        std::optional<a11y::node_id> accessibility_focus() const override {
            if (focused_link && *focused_link < links.size()) {
                return links[*focused_link].id;
            }

            return std::nullopt;
        }

        void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
            for (const auto& link : links) {
                const auto fragments = boxes(link.start, link.end);
                rect bounds = fragments.empty() ? rect{} : fragments.front().bounds;

                for (const auto& fragment : fragments) {
                    const auto area = fragment.bounds;
                    const float left = std::min(bounds.x, area.x);
                    const float top = std::min(bounds.y, area.y);
                    bounds = {left, top, std::max(bounds.x + bounds.width, area.x + area.width) - left, std::max(bounds.y + bounds.height, area.y + area.height) - top};
                }

                into.children.push_back(link.id);
                parts.emplace_back(link.id, a11y::node{
                                                .role = a11y::role::link,
                                                .name = text.substr(link.start, link.end - link.start),
                                                .focusable = !disabled(),
                                                .disabled = disabled(),
                                                .bounds = bounds,
                                                .actions = {a11y::action::click},
                                                .hyperlink = a11y::hyperlink_range{.start = link.start, .end = link.end, .uri = link.uri},
                                            });
            }
        }

        a11y::text_attributes default_attributes() const { return detail::default_text_attributes(style.text); }

        std::vector<a11y::text_attribute_run> attribute_runs() const {
            std::vector<a11y::text_attribute_run> result;

            for (const painted_range& range : styled) {
                if (auto set = detail::span_attributes(range.style, style.text, range.link ? style.link : std::nullopt); !set.empty()) {
                    result.push_back({.start = range.start, .end = range.end, .attributes = std::move(set)});
                }
            }

            return result;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (request.target && request.target != accessibility_id()) {
                const auto found = std::ranges::find(links, request.target, &link_range::id);

                if (found == links.end()) {
                    return false;
                }

                const auto index = static_cast<std::size_t>(found - links.begin());

                if (request.action == a11y::action::focus) {
                    focus();
                    focused_link = index;
                    invalidate_paint();
                    return true;
                }

                if (request.action == a11y::action::click) {
                    activate(index);
                    return true;
                }

                return false;
            }

            if (!selection) {
                return false;
            }

            const auto clamp = [&](std::size_t offset) { return segments().floor(std::min(offset, text.size())); };
            switch (request.action) {
            case a11y::action::set_selection:
                selection->selector.select(clamp(request.anchor), {clamp(request.caret)});
                selection->selector.publish();
                return true;
            case a11y::action::copy_text: {
                const std::size_t from = clamp(request.anchor);
                const std::size_t to = clamp(request.caret);
                const auto [start, end] = std::minmax(from, to);
                const auto services = updates_->services;

                if (start != end && services && services->set_clipboard_text) {
                    services->set_clipboard_text(text.substr(start, end - start));
                }

                return true;
            }
            default:
                return false;
            }
        }

        std::vector<a11y::text_line> accessibility_lines() const {
            std::vector<a11y::text_line> result;
            const rect area = content_bounds();

            for (const shown_line& part : shown) {
                const paragraph_line& line = *part.line;
                const float left = area.x + line_offset(part);
                a11y::text_line placed{
                    .start = line.start,
                    .end = line.end,
                    .bounds = {left, area.y + line.top / scale, part.glyphs().width / scale, line.height() / scale},
                    .carets = {},
                    .trailing = {},
                };
                placed.carets.reserve(line.end - line.start + 1);

                for (std::size_t offset = line.start; offset <= line.end; ++offset) {
                    placed.carets.push_back(left + x_in(part, offset) / scale);
                }

                if (!part.cut) {
                    placed.trailing = line.text.trailing | std::views::transform([&](float x) { return left + x / scale; }) | std::ranges::to<std::vector>();
                }

                result.push_back(std::move(placed));
            }

            return result;
        }

        void set_selectable(bool next) {
            if (next == static_cast<bool>(selection)) {
                return;
            }

            if (next) {
                selection = std::make_unique<selection_state>(*this);
            } else {
                selection.reset();
            }

            invalidate_paint();
            invalidate_accessibility();
        }

        const text_segments& segments() const {
            if (!selection->segments) {
                selection->segments.emplace(text);
            }

            return *selection->segments;
        }

        void keep_selection_in_text() {
            if (!selection) {
                return;
            }

            selection->segments.reset();
            const auto clamp = [&](std::size_t offset) { return segments().floor(std::min(offset, text.size())); };
            selection->selector.assign(clamp(selection->selector.anchor()), clamp(selection->selector.caret()));
        }

        std::pair<std::size_t, std::size_t> paragraph_at(std::size_t offset) const {
            const std::size_t before = offset == 0 ? std::string::npos : text.rfind('\n', offset - 1);
            const std::size_t after = text.find('\n', offset);
            return {before == std::string::npos ? 0 : before + 1, after == std::string::npos ? text.size() : after};
        }

        std::optional<std::size_t> shown_index(place at) const {
            if (shown.empty()) {
                return std::nullopt;
            }

            return std::min(lines.line_index({at.position, at.upstream}), shown.size() - 1);
        }

        float x_in(const shown_line& part, std::size_t offset) const {
            const paragraph_line& line = *part.line;
            const auto x = [&](std::size_t at) { return line.text.carets[std::clamp(at, line.start, line.end) - line.start]; };

            if (!part.cut) {
                return x(offset);
            }

            float result = part.pieces.front().x;
            std::size_t distance = std::numeric_limits<std::size_t>::max();

            for (const line_piece& piece : part.pieces) {
                const auto nearest = std::clamp(offset, piece.start, piece.end);
                const auto next = offset > nearest ? offset - nearest : nearest - offset;

                if (next < distance) {
                    distance = next;
                    const float source = nearest == piece.end && piece.end > piece.start
                                             ? line.text.trailing[nearest - line.start - 1]
                                             : x(nearest);
                    result = piece.x + std::clamp(source - piece.source_x, 0.0f, piece.width);
                }
            }

            return result;
        }

        rect caret_bounds(place at) const {
            const rect area = content_bounds();
            const auto index = shown_index(at);

            if (!index) {
                return {area.x, area.y, *style.caret_width, (ellipsis.ascent + ellipsis.descent) / scale};
            }

            const shown_line& part = shown[*index];
            const paragraph_line& line = *part.line;
            float x = 0;

            if (lines.line_index({at.position, at.upstream}) > *index) {
                x = x_in(part, line.end);
            } else if (part.cut) {
                x = x_in(part, at.position);
            } else {
                x = lines.caret({at.position, at.upstream}).x;
            }

            return {area.x + line_offset(part) + x / scale, area.y + line.top / scale, *style.caret_width, line.height() / scale};
        }

        place place_in(std::size_t index, float x) const {
            const shown_line& part = shown[index];
            const paragraph_line& line = *part.line;

            if (!part.cut) {
                const text_position found = lines.position_in_line(index, x);
                return {found.offset, found.upstream};
            }

            std::size_t nearest = part.pieces.front().start;
            float distance = std::numeric_limits<float>::infinity();
            const auto consider = [&](std::size_t offset) {
                if (const float next = std::abs(x_in(part, offset) - x); next < distance) {
                    distance = next;
                    nearest = offset;
                }
            };

            for (const line_piece& piece : part.pieces) {
                consider(piece.start);

                for (auto at = std::ranges::upper_bound(graphemes, piece.start); at != graphemes.end() && *at < piece.end; ++at) {
                    consider(*at);
                }

                consider(piece.end);
            }

            return {nearest, line.wrapped && nearest == line.end};
        }

        place place_at(point target) const {
            if (shown.empty()) {
                return {};
            }

            const rect area = content_bounds();
            const float y = (target.y - area.y) * scale;
            std::size_t index = 0;

            while (index + 1 < shown.size() && shown[index + 1].line->top <= y) {
                ++index;
            }

            return place_in(index, (target.x - area.x - line_offset(shown[index])) * scale);
        }

        std::optional<place> visual_place(place from, bool right) const {
            const auto index = shown_index(from);

            if (!index || shown[*index].cut) {
                return std::nullopt;
            }

            const text_position next = lines.move_visually({from.position, from.upstream}, right);
            return place{next.offset, next.upstream};
        }

        std::optional<place> line_edge(place from, bool end) const {
            const auto index = shown_index(from);

            if (!index) {
                return place{};
            }

            const paragraph_line& line = *shown[*index].line;
            return end ? place{line.end, line.wrapped} : place{line.start};
        }

        std::optional<place> vertical_place(text_edit_command command, place from, float x) const {
            using enum text_edit_command;
            const auto index = shown_index(from);

            if ((command != move_up && command != move_down) || !index) {
                return std::nullopt;
            }

            if (command == move_up && *index == 0) {
                return place{};
            }

            if (command == move_down && *index + 1 >= shown.size()) {
                return place{shown.back().line->end};
            }

            const std::size_t target = command == move_up ? *index - 1 : *index + 1;
            return place_in(target, (x - content_bounds().x - line_offset(shown[target])) * scale);
        }

        void unmount() override {
            stop_marquee();

            if (selection) {
                selection->blink.stop();
                selection->link_press.reset();
                selection->selector.on_mouse({.type = mouse_event_type::cancel});
            }

            span_binding.reset();
            styled_node::unmount();
            scrolling.reset();
        }

        void on_focus_change(bool now) override {
            if (!now && !hovered) {
                stop_marquee();
            }

            if (selection) {
                selection->blink.restart(now);
            }

            invalidate_paint();
        }

        void on_keyboard_focus(bool backward) override {
            if (links.empty()) {
                return;
            }

            focused_link = backward ? links.size() - 1 : 0;
            invalidate_paint();
        }

        bool on_key(const key_event& event) override {
            if (link_key(event)) {
                return true;
            }

            if (!selection) {
                return false;
            }

            const auto action = detail::text_edit_action_for_key(event, true, false);
            return action && selection->selector.on_action(*action);
        }

        bool link_key(const key_event& event) {
            if (event.type != key_event_type::press || links.empty() || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            if (event.key == key::enter && !event.modifiers.shift && focused_link && *focused_link < links.size()) {
                activate(*focused_link);
                return true;
            }

            if (event.key != key::tab) {
                return false;
            }

            std::optional<std::size_t> next;

            if (event.modifiers.shift) {
                if (focused_link && *focused_link > 0) {
                    next = *focused_link - 1;
                }
            } else {
                next = focused_link ? *focused_link + 1 : 0;
            }

            if (!next || *next >= links.size()) {
                return false;
            }

            focused_link = next;
            invalidate_paint();
            return true;
        }

        bool open_default_context_menu(std::optional<point> position) override {
            const auto services = updates_->services;

            if (!selection || !services || !services->show_edit_menu) {
                return false;
            }

            const auto [start, end] = selection->selector.range();
            const auto copy = [weak = weak_from_this()] {
                if (const auto self = std::static_pointer_cast<state>(weak.lock()); self && self->selection && !self->disabled()) {
                    self->selection->selector.copy();
                }
            };
            const rect local = position ? rect{position->x, position->y, 0, 0} : bounds();
            const rect anchor = to_window(local);
            return services->show_edit_menu({anchor.x, anchor.y + anchor.height}, {{translate_builtin("edit_copy", "Copy"), start != end, copy}});
        }

        std::shared_ptr<detail::popup_source> context_menu_at(std::optional<point> position) override {
            const auto index = position ? link_at(*position) : (has_focus() ? focused_link : std::nullopt);

            if (!index || *index >= links.size() || links[*index].uri.empty()) {
                return node::context_menu_at(position);
            }

            const auto* builder = inherited() ? inherited()->find<link_menu_builder>() : nullptr;
            const auto build = builder ? untracked(*builder).build : nullptr;

            if (!build) {
                return node::context_menu_at(position);
            }

            const std::string& uri = links[*index].uri;
            auto menu = build({
                .uri = uri,
                .copy_text = style.copy_link_text,
                .copy = [updates = updates_, uri] {
                    if (updates->services && updates->services->set_clipboard_text) {
                        updates->services->set_clipboard_text(uri);
                    }
                },
            });
            set_part_menu(std::make_shared<detail::popup_source>(detail::popup_source{
                .open = signal<bool>(false),
                .content = std::move(menu),
                .side = popup_side::below,
                .framed = {},
                .anchor = {},
                .grab = true,
            }));
            return part_menu();
        }
    };
};

}
