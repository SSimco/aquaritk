export module aqr.controls:radio;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance and size defaults for radio options. */
export struct radio_style {
    using theme_type = control_metrics;

    std::optional<float> circle_size{};
    std::optional<float> border_width{};
    std::optional<float> dot_size{};
    std::optional<color> background{};
    std::optional<color> border{};
    std::optional<color> checked_background{};
    std::optional<color> dot{};
    text_style text{};
    std::optional<float> spacing{};
    std::optional<color> hover_background{};
    std::optional<color> checked_hover_background{};
    std::optional<color> disabled{};
    focus_ring_style focus_ring{};

    bool operator==(const radio_style&) const = default;
    /** Lists the radio style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&radio_style::border_width, &radio_style::dot_size, &radio_style::background, &radio_style::border, &radio_style::checked_background, &radio_style::dot, &radio_style::hover_background, &radio_style::checked_hover_background, &radio_style::disabled}, nested_paint_fields(&radio_style::text), nested_paint_fields(&radio_style::focus_ring)); }
};

/** Fills unset radio styles from the theme and control metrics. */
export radio_style resolve_style(radio_style style, const theme& source, const control_metrics& metrics) {
    const float circle = style.circle_size.value_or(metrics.radio_size);
    return {
        .circle_size = circle,
        .border_width = style.border_width.value_or(source.border_width),
        .dot_size = style.dot_size.value_or(std::round(circle * 0.4f)),
        .background = style.background.value_or(source.colors.surface),
        .border = style.border.value_or(source.colors.border),
        .checked_background = style.checked_background.value_or(source.colors.accent),
        .dot = style.dot.value_or(source.colors.on_accent),
        .text = resolve_style(std::move(style.text), source),
        .spacing = style.spacing.value_or(metrics.field_padding.start),
        .hover_background = style.hover_background.value_or(source.colors.control_hover),
        .checked_hover_background = style.checked_hover_background.value_or(source.colors.accent_hover),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .focus_ring = resolve_style(style.focus_ring, source),
    };
}

namespace detail {

void paint_radio(canvas& target, rect box, const radio_style& style, bool checked, float hover, std::optional<color> disabled = {}) {
    const float circle = box.width;
    const point middle{box.x + circle / 2, box.y + circle / 2};

    if (checked && !disabled) {
        target.fill_circle(middle, circle / 2, style.checked_background->mix(*style.checked_hover_background, hover));
        target.fill_circle(middle, *style.dot_size / 2, *style.dot);
        return;
    }

    target.fill_circle(middle, circle / 2, disabled ? *style.background : style.background->mix(*style.hover_background, hover));
    target.stroke_rounded_rect(box, circle / 2, *style.border_width, *style.border);

    if (checked) {
        target.fill_circle(middle, *style.dot_size / 2, *disabled);
    }
}

class radio_node : public styled_widget_node<radio_style> {
public:
    radio_node();

    using styled_widget_node::disabled;
    using styled_widget_node::focus;
    using styled_widget_node::has_focus;

    void bind(std::function<void()> choose, std::function<bool()> checked) {
        choose_ = std::move(choose);
        check_binding_.emplace([this, fn = std::move(checked)] {
            const auto alive = keep_alive();
            if (std::exchange(checked_, fn()) != checked_) {
                invalidate_paint();
            }
        });
    }

    void bind_text(std::function<std::string()> fn) {
        text_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            auto next = fn();

            if (next == text_) {
                return;
            }

            text_ = std::move(next);
            invalidate_layout();
        });
    }

    bool checked() const { return checked_; }

    void choose() {
        if (disabled() || !choose_) {
            return;
        }

        const auto run = choose_;
        run();
    }

    void inspect(diagnostics& into) const override { into.kind("radio").add("checked", checked_).flag("disabled", disabled()).add("text", text_); }

    aqr::size natural_size(float new_scale) override {
        const auto& style = this->style();
        scale_ = new_scale;
        shaped_ = shape_text(style.text, text_, scale_);
        const float circle = *style.circle_size;

        if (text_.empty()) {
            return {circle, circle};
        }

        return {circle + *style.spacing + shaped_.width / scale_, std::max(circle, (shaped_.ascent + shaped_.descent) / scale_)};
    }

    std::optional<float> baseline(aqr::size content) override {
        if (text_.empty()) {
            return std::nullopt;
        }

        return ((content.height - ((shaped_.ascent + shaped_.descent) / scale_)) / 2) + (shaped_.ascent / scale_);
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        const rect area = content_bounds();
        const float circle = *style.circle_size;
        const rect box = directed({area.x, area.y + (area.height - circle) / 2, circle, circle}, area, layout_direction());
        paint_radio(target, box, style, checked_, hover_fade_(), disabled() ? style.disabled : std::nullopt);

        if (focus_visible()) {
            paint_focus_ring(target, box, circle / 2, style.focus_ring);
        }

        if (!text_.empty()) {
            const float text_y = area.y + (area.height - (shaped_.ascent + shaped_.descent) / scale_) / 2;
            const rect line = directed({area.x + circle + *style.spacing, 0, shaped_.width / scale_, 0}, area, layout_direction());
            target.draw_text({line.x, text_y + shaped_.ascent / scale_}, shaped_, disabled() ? *style.disabled : *style.text.fill);
        }
    }

    bool focusable() const override { return !disabled(); }

    void on_focus_change(bool) override { invalidate_paint(); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::radio_button;
        into.name = text_;
        into.checked = checked_ ? a11y::checked_state::checked : a11y::checked_state::unchecked;
        into.actions = {a11y::action::click};
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return false;
        }

        choose();
        return true;
    }

    bool on_key(const key_event& event) override {
        if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        if (event.key != key::space || disabled()) {
            return false;
        }

        choose();
        return true;
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
            return update_hover(true);
        case mouse_event_type::leave:
            return update_hover(false);
        case mouse_event_type::press:
            if (disabled() || event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            return !std::exchange(pressed_, true);
        case mouse_event_type::release:
            if (event.button != mouse_button::left || !std::exchange(pressed_, false)) {
                return false;
            }

            if (contains(event.position)) {
                choose();
            }

            return true;
        case mouse_event_type::cancel:
            pressed_ = false;
            return update_hover(false);
        default:
            return false;
        }
    }

private:
    bool update_hover(bool next) {
        if (std::exchange(hovered_, next) == next) {
            return false;
        }

        hover_fade_.set(next, transition());

        invalidate_paint();
        return true;
    }

    std::function<void()> choose_;
    std::string text_;
    std::optional<effect> text_binding_;
    std::optional<effect> check_binding_;
    bool checked_ = false;
    bool hovered_ = false;
    state_fade hover_fade_;
    bool pressed_ = false;
    shaped_text shaped_;
    float scale_ = 1;
};

radio_node::radio_node() : hover_fade_([this] { invalidate_paint(); }) {}

export class radio_group_node : public widget_node {
public:
    node_property<axis, invalidation::layout> direction{axis::vertical};
    node_property<float, invalidation::layout> spacing{6};

    radio_node& option(std::size_t index) const { return *children_[index].widget_node_as<radio_node>(); }

    bool horizontal() const { return *direction == axis::horizontal; }

    void set_children(std::vector<element> next) {
        children_ = std::move(next);

        for (const auto& child : children_) {
            attach_child(child);
        }
    }

    void inspect(diagnostics& into) const override { into.kind("radio_group").add("spacing", *spacing).flag("horizontal", horizontal()).children(children_); }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        for (const auto& child : children_) {
            visit(child);
        }
    }

    axis_constraints measure_width(float scale) override {
        const auto widths = widths_of(scale);
        return horizontal() ? combine_along(widths, *spacing, main_alignment::start) : combine_across(widths);
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto places = across_or_along(widths_of(scale), width);
        std::vector<axis_constraints> heights;
        heights.reserve(children_.size());

        for (const auto& [child, place] : std::views::zip(children_, places)) {
            heights.push_back(child.measure_height(place.length, scale));
        }

        return horizontal() ? combine_across(heights) : combine_along(heights, *spacing, main_alignment::start);
    }

    void arrange(rect content) override {
        const auto columns = across_or_along(widths_of(scale()), content.width);
        std::vector<axis_constraints> heights;
        heights.reserve(children_.size());

        for (const auto& [child, column] : std::views::zip(children_, columns)) {
            heights.push_back(child.measure_height(column.length, scale()));
        }

        std::vector<span> rows;

        if (horizontal()) {
            for (const auto& height : heights) {
                rows.push_back(arrange_across(height, cross_alignment::start, content.height));
            }
        } else {
            rows = arrange_along(heights, *spacing, main_alignment::start, content.height);
        }

        for (const auto& [child, column, row] : std::views::zip(children_, columns, rows)) {
            arrange_child(child, directed({content.x + column.start, content.y + row.start, column.length, row.length}, content, layout_direction()));
        }
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::radio_group;
        into.orientation = horizontal() ? a11y::orientation::horizontal : a11y::orientation::vertical;
        return true;
    }

    void for_each_focus_child(const std::function<void(const element&)>& visit) const override {
        const auto indices = std::views::iota(std::size_t{0}, children_.size());
        auto found = std::ranges::find_if(indices, [this](std::size_t index) { return children_[index].contains_focus(); });

        if (found == indices.end()) {
            found = std::ranges::find_if(indices, [this](std::size_t index) { return option(index).checked() && !option(index).disabled(); });
        }

        if (found == indices.end()) {
            found = std::ranges::find_if(indices, [this](std::size_t index) { return !option(index).disabled(); });
        }

        if (found != indices.end()) {
            visit(children_[*found]);
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const key pressed = directed_key(event.key, layout_direction());
        const bool forward = pressed == key::down || pressed == key::right;

        if (!forward && pressed != key::up && pressed != key::left) {
            return false;
        }

        const std::size_t count = children_.size();
        std::size_t current = 0;
        while (current < count && !children_[current].contains_focus()) {
            ++current;
        }

        if (current == count) {
            return false;
        }

        for (std::size_t step = 1; step < count; ++step) {
            const std::size_t index = forward ? (current + step) % count : (current + count - step) % count;
            auto& next = option(index);

            if (next.disabled()) {
                continue;
            }

            next.focus();
            next.choose();
            return true;
        }

        return true;
    }

private:
    std::vector<axis_constraints> widths_of(float scale) const {
        return children_ | std::views::transform([scale](const element& child) { return child.measure_width(scale); }) | std::ranges::to<std::vector>();
    }

    std::vector<span> across_or_along(std::span<const axis_constraints> widths, float width) const {
        if (horizontal()) {
            return arrange_along(widths, *spacing, main_alignment::start, width);
        }

        return widths | std::views::transform([width](const axis_constraints& item) { return arrange_across(item, cross_alignment::stretch, width); }) |
               std::ranges::to<std::vector>();
    }

    std::vector<element> children_;
};

template <class Value>
using radio_handler = std::shared_ptr<std::function<void(const Value&)>>;

template <class Value>
class radio_value_node : public radio_node {
public:
    explicit radio_value_node(Value value) : value(std::move(value)) {}

    const Value value;
    std::optional<signal<Value>> source;
    bool in_group = false;
    radio_handler<Value> on_change;
};

template <class Value>
void choose_radio_value(const std::type_identity_t<binding<Value>>& source, const Value& value, radio_handler<Value> option_handler, radio_handler<Value> group_handler = {}) {
    if (untracked([&] { return source() == value; })) {
        return;
    }

    source.set(value);

    if (option_handler && *option_handler) {
        (*option_handler)(value);
    }

    if (group_handler && *group_handler) {
        (*group_handler)(value);
    }
}
}

export template <std::equality_comparable Value>
class radio_group;

/** A radio option with a value and a display label for use in a radio group. */
export template <std::equality_comparable Value>
class radio_option : public styled_widget<radio_option<Value>, radio_style> {
    using base = styled_widget<radio_option<Value>, radio_style>;

public:
    /** Creates an option for the specified value. */
    explicit radio_option(Value value) : base(std::make_shared<detail::radio_value_node<Value>>(std::move(value))) {
        if constexpr (std::formattable<Value, char>) {
            option().bind_text([text = std::format("{}", option().value)] { return text; });
        }
    }

    /** Creates an option that selects its value in the supplied signal. */
    radio_option(signal<Value> source, Value value) : radio_option(std::move(value)) {
        auto& state = option();
        state.source = source;
        const auto choose = [node = &state, source, value = state.value] { detail::choose_radio_value(source, value, node->on_change); };
        state.bind(choose, [source, value = state.value] { return source() == value; });
    }

    /** Sets the option's display label. */
    radio_option text(value_source<std::string> auto source) const {
        auto result = *this;
        option().bind_text(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Calls the handler when the option selects its value. */
    radio_option on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        option().on_change = std::make_shared<std::function<void(const Value&)>>(std::move(handler));
        return result;
    }

    /** Returns the value selected by this option. */
    const Value& value() const { return option().value; }

private:
    friend class radio_group<Value>;

    detail::radio_value_node<Value>& option() const { return this->template node_as<detail::radio_value_node<Value>>(); }
};

/** Selects one value from a group of radio options. */
export template <std::equality_comparable Value>
class radio_group : public widget {
public:
    /** Maps an option value to the label shown to the user. */
    using label_function = std::type_identity_t<std::function<std::string(const Value&)>>;

    /** Creates a group from individual radio option arguments. */
    radio_group(binding_source<Value> auto value, std::same_as<radio_option<Value>> auto... options)
        : radio_group(std::move(value), std::vector<radio_option<Value>>{std::move(options)...}) {}

    /** Creates options from a fixed vector of values. */
    radio_group(binding_source<Value> auto value, std::vector<Value> options)
        requires std::formattable<Value, char>
        : radio_group(std::move(value), as_value_factory<std::vector<Value>>(std::move(options)), {}) {}

    /** Creates options from fixed values using a custom label function. */
    radio_group(binding_source<Value> auto value, std::vector<Value> options, label_function label)
        : radio_group(std::move(value), as_value_factory<std::vector<Value>>(std::move(options)), std::move(label)) {}

    /** Creates options from a changing list of values. */
    radio_group(binding_source<Value> auto value, value_source<std::vector<Value>> auto options)
        requires std::formattable<Value, char>
        : radio_group(std::move(value), std::move(options), {}) {}

    /** Creates options from a changing list using a custom label function. */
    radio_group(binding_source<Value> auto value, value_source<std::vector<Value>> auto options, label_function label)
        : widget(std::make_shared<group_node>(as_binding<Value>(std::move(value)))) {
        group().bind_values(as_value_factory<std::vector<Value>>(std::move(options)), std::move(label));
    }

    /** Creates a group from a vector of configured options. */
    radio_group(binding_source<Value> auto value, std::vector<radio_option<Value>> options)
        : widget(std::make_shared<group_node>(as_binding<Value>(std::move(value)))) {
        auto& state = group();

        for (std::size_t index = 0; index < options.size(); ++index) {
            for (std::size_t earlier = 0; earlier < index; ++earlier) {
                detail::require(!(options[earlier].value() == options[index].value()), "The options of a radio group need different values.");
            }

            state.join(options[index]);
        }

        state.show(std::move(options));
    }

    /** Calls the handler after the group selects a value. */
    radio_group on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        group().shared->on_change = std::make_shared<std::function<void(const Value&)>>(std::move(handler));
        return result;
    }

    /** Disables options for which the predicate returns true. */
    radio_group option_disabled(std::function<bool(const Value&)> predicate) const {
        auto result = *this;
        auto& state = group();
        state.option_disabled = std::move(predicate);

        for (const auto& option : state.options) {
            state.apply_disabled(option);
        }

        return result;
    }

    /** Places the options in a row. */
    radio_group horizontal() const { return horizontal(true); }

    /** Switches between horizontal and vertical arrangement. */
    radio_group horizontal(value_source<bool> auto enabled) const {
        auto result = *this;
        auto& state = group();
        std::function<axis()> direction = [fn = as_value_factory<bool>(std::move(enabled))] { return fn() ? axis::horizontal : axis::vertical; };
        state.direction.bind(state, std::move(direction));
        return result;
    }

    /** Sets the gap between options in logical units. */
    radio_group spacing(value_source<float> auto source) const {
        auto result = *this;
        auto& state = group();
        state.spacing.bind(state, as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Sets the style source applied to the options. */
    radio_group style(value_source<radio_style> auto source) const {
        auto result = *this;
        auto& state = group();
        state.style = as_value_factory<radio_style>(std::move(source));

        for (const auto& option : state.options) {
            state.apply_style(option);
        }

        return result;
    }

    /** Returns the options in their displayed order. */
    std::vector<radio_option<Value>> options() const { return group().options; }

    /** Selects the option at the given zero-based index. */
    void choose(std::size_t index) const {
        const auto current = options();
        detail::require(index < current.size(), "An option index must be less than the number of options.");
        current[index].option().choose();
    }

private:
    struct group_state {
        explicit group_state(binding<Value> value) : value(std::move(value)) {}

        binding<Value> value;
        detail::radio_handler<Value> on_change;
    };

    struct group_node : detail::radio_group_node {
        explicit group_node(binding<Value> value) : shared(std::make_shared<group_state>(std::move(value))) {}

        std::shared_ptr<group_state> shared;
        std::vector<radio_option<Value>> options;
        std::optional<std::function<radio_style()>> style;
        std::function<bool(const Value&)> option_disabled;
        std::optional<effect> options_binding;

        void join(const radio_option<Value>& item) {
            auto& option = item.option();
            detail::require(!option.in_group, "A radio option can only be in one group.");
            detail::require(!option.source || shared->value.same_source(*option.source), "A radio option in a group must hold the group's signal.");
            option.in_group = true;
            const auto choose = [state = shared, node = &option, value = option.value] {
                detail::choose_radio_value(state->value, value, node->on_change, state->on_change);
            };
            option.bind(choose, [state = shared, value = option.value] { return state->value() == value; });
            apply_style(item);
            apply_disabled(item);
        }

        void apply_disabled(const radio_option<Value>& option) const {
            if (option_disabled) {
                option.disabled([predicate = option_disabled, value = option.value()] { return predicate(value); });
            }
        }

        void apply_style(const radio_option<Value>& option) const {
            if (style) {
                option.style(*style);
            }
        }

        void show(std::vector<radio_option<Value>> next) {
            options = std::move(next);
            set_children(options | std::views::transform([](const auto& option) { return element(option); }) | std::ranges::to<std::vector>());
        }

        void bind_values(std::function<std::vector<Value>()> source, label_function label) {
            options_binding.emplace([this, source = std::move(source), label = std::move(label)] {
                const auto alive = keep_alive();
                auto values = source();
                untracked([&] { update(values, label); });
            });
        }

        void update(const std::vector<Value>& values, const label_function& label) {
            for (std::size_t index = 0; index < values.size(); ++index) {
                for (std::size_t earlier = 0; earlier < index; ++earlier) {
                    detail::require(!(values[earlier] == values[index]), "The options of a radio group need different values.");
                }
            }

            std::vector<radio_option<Value>> next;
            next.reserve(values.size());

            for (auto&& item : values) {
                const Value value(item);
                const auto kept = std::ranges::find_if(options, [&](const auto& option) { return option.value() == value; });

                if (kept != options.end()) {
                    next.push_back(*kept);
                    continue;
                }

                auto option = radio_option<Value>(value);

                if (label) {
                    option = option.text([label, value] { return label(value); });
                }

                join(option);
                next.push_back(std::move(option));
            }

            const auto same_node = [](const auto& left, const auto& right) { return &left.option() == &right.option(); };

            if (std::ranges::equal(options, next, same_node)) {
                return;
            }

            auto previous = std::exchange(options, {});
            show(std::move(next));

            for (const auto& option : previous) {
                if (std::ranges::none_of(options, [&](const auto& current) { return same_node(option, current); })) {
                    detach_child(option);
                }
            }
        }
    };

    group_node& group() const { return node_as<group_node>(); }
};

/** Deduces the option value type from the group's selected source. */
export template <class Source, std::same_as<radio_option<source_value_t<Source>>>... Options>
radio_group(Source, Options...) -> radio_group<source_value_t<Source>>;

/** Deduces a group built from a fixed vector of values. */
export template <class Source>
radio_group(
    Source,
    std::vector<source_value_t<Source>>,
    typename radio_group<source_value_t<Source>>::label_function = {}
) -> radio_group<source_value_t<Source>>;

/** Deduces a group built from a value source for the options. */
export template <class Source, value_factory<std::vector<source_value_t<Source>>> Options>
radio_group(
    Source,
    Options,
    typename radio_group<source_value_t<Source>>::label_function = {}
) -> radio_group<source_value_t<Source>>;

/** Deduces a group built from a vector of configured options. */
export template <class Source>
radio_group(Source, std::vector<radio_option<source_value_t<Source>>>) -> radio_group<source_value_t<Source>>;

}
