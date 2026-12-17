export module aqr.controls:number_input;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :field;
import :text_input;

namespace aqr {

namespace detail {

bool all_digits(std::string_view text) {
    return std::ranges::all_of(text, [](char character) { return character >= '0' && character <= '9'; });
}

std::string ungrouped(std::string_view text, std::string_view group) {
    if (group.empty()) {
        return std::string(text);
    }

    std::string result;

    for (std::size_t at = 0; at < text.size();) {
        if (text.substr(at).starts_with(group)) {
            at += group.size();
        } else {
            result.push_back(text[at]);
            ++at;
        }
    }

    return result;
}

template <class Value>
struct number_traits {
    using type = Value;
    static constexpr bool optional = false;
};

template <class Value>
struct number_traits<std::optional<Value>> {
    using type = Value;
    static constexpr bool optional = true;
};

export bool partial_number(std::string_view text, std::string_view separator, bool negative, std::optional<int> decimals, std::string_view group = {}) {
    if (negative && text.starts_with('-')) {
        text.remove_prefix(1);
    }

    const auto point = separator.empty() ? std::string_view::npos : text.find(separator);

    if (point == std::string_view::npos) {
        return all_digits(ungrouped(text, group));
    }

    if (decimals == 0) {
        return false;
    }

    const auto fraction = text.substr(point + separator.size());
    return all_digits(ungrouped(text.substr(0, point), group)) && all_digits(fraction) &&
           (!decimals || fraction.size() <= static_cast<std::size_t>(*decimals));
}

export template <class Value>
std::optional<Value> parse_number(std::string_view text, std::string_view separator, std::string_view group = {}) {
    const bool negative = text.starts_with('-');
    const auto unsigned_part = text.substr(negative ? 1 : 0);
    const auto point = separator.empty() ? std::string_view::npos : unsigned_part.find(separator);
    const std::string whole = ungrouped(unsigned_part.substr(0, point), group);
    const auto fraction = point == std::string_view::npos ? std::string_view{} : unsigned_part.substr(point + separator.size());

    if (!all_digits(whole) || !all_digits(fraction) || whole.size() + fraction.size() == 0) {
        return std::nullopt;
    }

    if constexpr (std::integral<Value>) {
        if (point != std::string_view::npos) {
            return std::nullopt;
        }
    }

    std::string plain = std::string(negative ? "-" : "") + whole;

    if (point != std::string_view::npos) {
        plain += "." + std::string(fraction);
    }

    Value result{};
    std::from_chars_result read;

    if constexpr (std::floating_point<Value>) {
        read = std::from_chars(plain.data(), plain.data() + plain.size(), result, std::chars_format::fixed);
    } else {
        read = std::from_chars(plain.data(), plain.data() + plain.size(), result);
    }

    if (read.ec == std::errc::result_out_of_range) {
        if constexpr (std::floating_point<Value>) {
            if (whole.find_first_not_of('0') == std::string::npos) {
                return Value{};
            }
        }

        return negative ? std::numeric_limits<Value>::lowest() : std::numeric_limits<Value>::max();
    }

    if (read.ec != std::errc{} || read.ptr != plain.data() + plain.size()) {
        return std::nullopt;
    }

    return result;
}

template <std::floating_point Value>
int decimals_of(Value value) {
    const std::string text = format_number(value, std::nullopt, ".");
    const auto point = text.find('.');
    return point == std::string::npos ? 0 : static_cast<int>(text.size() - point - 1);
}

template <std::floating_point Value>
Value round_to(Value value, int decimals) {
    const std::string text = format_number(value, decimals, ".");
    Value result = value;

    if (std::from_chars(text.data(), text.data() + text.size(), result, std::chars_format::fixed).ec != std::errc{}) {
        return value;
    }

    return result;
}

}

/** An editable numeric field with range limits and stepping. Bind an optional number to allow an empty value. */
export template <class Value>
    requires detail::plain_number<typename detail::number_traits<Value>::type>
class number_input : public styled_widget<number_input<Value>, field_style> {
    using base = styled_widget<number_input<Value>, field_style>;
    using number = typename detail::number_traits<Value>::type;

public:
    /** Creates a numeric field bound to a value. */
    explicit number_input(binding_source<Value> auto value) : base(std::make_shared<state>(as_binding<Value>(std::move(value)))) { this->template node_as<state>().bind(); }

    /** Sets the lower bound for entered and stepped values. */
    number_input min(value_source<number> auto source) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.min = as_value_factory<number>(std::move(source));
        current.bind_steps();
        return result;
    }
    /** Sets the upper bound for entered and stepped values. */
    number_input max(value_source<number> auto source) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.max = as_value_factory<number>(std::move(source));
        current.bind_steps();
        return result;
    }

    /** Sets the amount by which one step changes the value. */
    number_input step(value_source<number> auto size) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.step = as_value_factory<number>(std::move(size));
        untracked([&] { current.step_size(); });
        return result;
    }

    /** Sets the decimal precision used for formatting. */
    number_input precision(int decimals) const
        requires std::floating_point<number>
    {
        auto result = *this;
        detail::require(decimals >= 0, "A number input's precision can't be negative.");
        this->template node_as<state>().precision = decimals;
        return result;
    }

    /** Overrides the decimal separator used to show and parse numbers. */
    number_input decimal_separator(value_source<std::string> auto source) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.separator_override = as_value_factory<std::string>(std::move(source));
        current.bind_value_text();
        return result;
    }

    /** Enables grouping of digits. */
    number_input grouping() const { return grouping(true); }

    /** Makes digit grouping follow a boolean source. */
    number_input grouping(value_source<bool> auto enabled) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.grouping = as_value_factory<bool>(std::move(enabled));
        current.bind_value_text();
        return result;
    }

    /** Adds text before the value. */
    number_input prefix(value_source<std::string> auto source) const {
        auto result = *this;
        this->template node_as<state>().bind_prefix(as_value_factory<std::string>(std::move(source)));
        return result;
    }
    /** Adds text after the value, such as a unit. */
    number_input suffix(value_source<std::string> auto source) const {
        auto result = *this;
        this->template node_as<state>().bind_suffix(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Sets the hint shown when the input has no text. */
    number_input placeholder(value_source<std::string> auto source) const {
        auto result = *this;
        this->template node_as<state>().input.placeholder(std::move(source));
        return result;
    }

    /** Shows buttons for stepping the value. */
    number_input step_buttons() const { return step_buttons(true); }

    /** Controls when step buttons are shown. */
    number_input step_buttons(value_source<bool> auto enabled) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.buttons.bind(current, as_value_factory<bool>(std::move(enabled)));
        return result;
    }

    /** Calls the handler after an accepted change to the value. */
    number_input on_change(std::function<void(Value)> handler) const {
        auto result = *this;
        this->template node_as<state>().on_change = std::make_shared<std::function<void(Value)>>(std::move(handler));
        return result;
    }

    /** Returns the current text of the field. */
    std::string text() const {
        return untracked([&] { return this->template node_as<state>().text(); });
    }

    /** Returns whether the current text cannot be accepted. */
    bool invalid() const { return this->template node_as<state>().error(); }

    /** Steps the value by a signed number of steps. */
    void step_by(int count) const { this->template node_as<state>().step_by(count); }

private:
    struct state : detail::field_node {
        explicit state(binding<Value> value)
            : value(std::move(value)) {}

        static constexpr bool optional = detail::number_traits<Value>::optional;

        binding<Value> value;
        std::function<number()> min;
        std::function<number()> max;
        std::function<number()> step;
        std::optional<int> precision;
        std::function<std::string()> separator_override;
        std::function<bool()> grouping;
        node_property<bool, invalidation::layout> buttons;
        std::shared_ptr<std::function<void(Value)>> on_change;
        signal<std::string> text = signal<std::string>(std::string{});
        signal<bool> editing = signal<bool>(false);
        std::optional<effect> text_binding;
        text_input input = text_input(std::string{});
        int held = 0;
        int hovered_button = 0;
        detail::timer repeat;
        float scrolled = 0;
        std::pair<bool, bool> steps_allowed{true, true};
        std::optional<effect> steps_binding;

        std::optional<number> current() {
            const std::optional<number> shown = value();

            if constexpr (std::floating_point<number>) {
                if (shown) {
                    detail::require(std::isfinite(*shown), "A number input's value must be finite.");
                }
            }

            return shown;
        }

        std::string separator() const { return separator_override ? separator_override() : current_locale().decimal_separator; }

        std::string group() const {
            if (!grouping || !grouping()) {
                return {};
            }

            std::string next = current_locale().group_separator;
            return next == separator() ? std::string{} : next;
        }

        std::optional<int> decimals() const {
            if constexpr (std::floating_point<number>) {
                return precision;
            } else {
                return 0;
            }
        }

        number step_size() const {
            return untracked([&] {
                const number size = step ? step() : number{1};
                bool valid = size > 0;

                if constexpr (std::floating_point<number>) {
                    valid = valid && std::isfinite(size);
                }

                detail::require(valid, "A number input's step must be positive.");
                return size;
            });
        }

        std::pair<number, number> range() const {
            return untracked([&] {
                const number low = min ? min() : std::numeric_limits<number>::lowest();
                const number high = max ? max() : std::numeric_limits<number>::max();
                detail::require(low <= high, "A number input's minimum can't be above its maximum.");
                return std::pair{low, high};
            });
        }

        std::optional<number> typed() const {
            return untracked([&] { return detail::parse_number<number>(detail::normalize_number_text(text(), current_locale()), separator(), group()); });
        }

        bool acceptable() const {
            return typed() || (optional && untracked([&] { return text().empty(); }));
        }

        void bind() {
            bind_value_text();
            input =
                text_input(text)
                    .style([this]() { return detail::editor_style(style()); })
                    .filter([this](std::string_view next) {
                        return untracked([&] { return detail::partial_number(detail::normalize_number_text(next, current_locale()), separator(), range().first < 0, decimals(), group()); });
                    })
                    .on_change([this](const std::string&) {
                        editing.set(true);
                        set_error(!acceptable());
                    })
                    .on_key([this](const key_event& event) { return editor_key(event); })
                    .on_focus_change(editor_focus_handler([this](bool focused) {
                        set_editor_focused(focused);
                        scrolled = 0;

                        if (!focused) {
                            take_text(true);
                        }
                    }));
            set_editor(input);
            bind_steps();
        }

        void bind_steps() {
            steps_binding.reset();
            steps_binding.emplace([this] {
                static_cast<void>(value());
                static_cast<void>(editing());
                static_cast<void>(text());

                if (min) {
                    static_cast<void>(min());
                }

                if (max) {
                    static_cast<void>(max());
                }

                const std::pair next{can_step(-1), can_step(1)};

                if (std::exchange(steps_allowed, next) != next) {
                    invalidate_paint();
                }
            });
        }

        void bind_value_text() {
            text_binding.reset();
            text_binding.emplace([this] {
                const auto shown = current();
                const std::string written = shown ? detail::format_local_number(*shown, precision, separator(), group(), current_locale()) : std::string{};

                if (editing()) {
                    return;
                }

                text.set(written);
                set_error(false);
            });
        }

        bool editor_key(const key_event& event) {
            if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            switch (event.key) {
            case key::up:
                step_by(1);
                return true;
            case key::down:
                step_by(-1);
                return true;
            case key::page_up:
                step_by(10);
                return true;
            case key::page_down:
                step_by(-10);
                return true;
            case key::enter:
                take_text(false);
                return true;
            case key::escape:
                if (!untracked([&] { return editing(); })) {
                    return false;
                }

                stop_editing();
                return true;
            default:
                return false;
            }
        }

        void take_text(bool leaving) {
            if (!untracked([&] { return editing(); })) {
                return;
            }

            if (!acceptable()) {
                if (leaving) {
                    stop_editing();
                }

                return;
            }

            const auto [low, high] = range();

            if (const auto taken = typed()) {
                write(std::clamp(*taken, low, high));
            } else if constexpr (optional) {
                write(std::nullopt);
            }
        }

        void stop_editing() {
            if (untracked([&] { return editing(); })) {
                editing.set(false);
            }
        }

        void write(const Value& next) {
            stop_editing();

            if (untracked([&] { return value(); }) == next) {
                return;
            }

            value.set(next);
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, next);
            }
        }

        std::optional<number> step_origin() const {
            std::optional<number> from = untracked([&] { return value(); });

            if (untracked([&] { return editing(); })) {
                if (const auto taken = typed()) {
                    from = taken;
                }
            }

            return from;
        }

        void step_by(int count) {
            if (disabled() || count == 0) {
                return;
            }

            const auto [low, high] = range();
            write(stepped(step_origin().value_or(std::clamp(number{}, low, high)), count));
        }

        bool can_step(int direction) const {
            const auto from = step_origin();

            if (!from) {
                return true;
            }

            const auto [low, high] = range();
            return direction > 0 ? *from < high : *from > low;
        }

        number stepped(number from, int count) const {
            const auto [low, high] = range();
            const long double origin = min ? static_cast<long double>(low) : 0;
            const number increment = step_size();
            const long double size = increment;
            const long double position = (static_cast<long double>(from) - origin) / size;
            constexpr long double tolerance = 1e-6L;
            const long double index = count > 0 ? std::floor(position + tolerance) + count : std::ceil(position - tolerance) + count;
            const long double next = std::clamp(origin + index * size, static_cast<long double>(low), static_cast<long double>(high));

            if constexpr (std::floating_point<number>) {
                const int decimals = precision.value_or(std::max(detail::decimals_of(increment), min ? detail::decimals_of(low) : 0));
                return std::clamp(detail::round_to(static_cast<number>(next), decimals), low, high);
            } else {
                return static_cast<number>(next);
            }
        }

        bool has_indicator() const override { return *buttons; }

        float indicator_extent() const override { return 2 * line_height(); }

        float line_height() const { return shrunk_by(content_bounds(), *style().padding, layout_direction()).height; }

        void paint_indicator(canvas& target, rect area) const override {
            const float size = style().step_chevron_size;

            for (const int direction : {-1, 1}) {
                const rect button = directed({direction > 0 ? area.x + area.width / 2 : area.x, area.y, area.width / 2, area.height}, area, layout_direction());
                const bool enabled = !disabled() && can_step(direction);
                const bool pressed = held == direction;
                const bool active = enabled && (pressed || hovered_button == direction);

                if (active) {
                    target.fill_rounded_rect(button, *style().corner_radius, pressed ? *style().pressed_background : *style().hover_background);
                }

                const rect chevron{button.x + (button.width - size) / 2, button.y + (button.height - size) / 2, size, size};
                const color stroke = !enabled ? *style().disabled : (active ? *style().text.fill : *style().indicator);
                detail::paint_chevron(target, chevron, style().indicator_width, stroke, direction > 0);
            }
        }

        int button_at(point position) const {
            if (!*buttons || !contains(position)) {
                return 0;
            }

            const rect indicator = indicator_area();

            if (position.x < indicator.x || position.x >= indicator.x + indicator.width) {
                return 0;
            }

            return (position.x < indicator.x + indicator.width / 2) != right_to_left() ? -1 : 1;
        }

        void repeat_after(std::chrono::milliseconds delay) {
            repeat = detail::timer(detail::timer_now() + delay, [this] {
                if (held == 0) {
                    return;
                }

                step_by(held);

                if (!can_step(held)) {
                    held = 0;
                    invalidate_paint();
                    return;
                }

                repeat_after(style().step_repeat_interval);
            });
        }

        bool hover_button(int direction) {
            if (std::exchange(hovered_button, direction) == direction) {
                return false;
            }

            invalidate_paint();
            return true;
        }

        void release_button() {
            repeat.cancel();

            if (std::exchange(held, 0) != 0) {
                invalidate_paint();
            }
        }

        bool on_mouse(const mouse_event& event) override {
            switch (event.type) {
            case mouse_event_type::press:
                if (event.button != mouse_button::left || !contains(event.position)) {
                    return false;
                }

                editor().focus();

                if (const int direction = button_at(event.position); direction != 0 && !disabled() && can_step(direction)) {
                    step_by(direction);

                    if (can_step(direction)) {
                        held = direction;
                        repeat_after(style().step_repeat_delay);
                    }

                    invalidate_paint();
                }

                return true;
            case mouse_event_type::release:
                if (event.button != mouse_button::left) {
                    return false;
                }

                release_button();
                return true;
            case mouse_event_type::cancel:
                release_button();
                return false;
            case mouse_event_type::enter:
            case mouse_event_type::move: {
                const bool changed = field_node::on_mouse(event);
                return hover_button(button_at(event.position)) || changed;
            }
            case mouse_event_type::leave: {
                const bool changed = field_node::on_mouse(event);
                return hover_button(0) || changed;
            }
            default:
                return field_node::on_mouse(event);
            }
        }

        point on_scroll(const mouse_event& event) override {
            if (disabled() || !editor_focused() || !std::isfinite(event.scroll.y) || event.scroll.y == 0) {
                return event.scroll;
            }

            if ((scrolled < 0) != (event.scroll.y < 0)) {
                scrolled = 0;
            }

            scrolled += event.scroll.y;

            if (std::abs(scrolled) >= style().scroll_per_step) {
                step_by(scrolled > 0 ? -1 : 1);
                scrolled = 0;
            }

            return {event.scroll.x, 0};
        }

        void on_unmount() override { release_button(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::spin_button;
            into.invalid_entry = error();
            const auto [low, high] = range();

            if (const std::optional<number> shown = untracked([&] { return value(); })) {
                into.value = a11y::range_value{
                    .current = static_cast<double>(*shown),
                    .min = static_cast<double>(low),
                    .max = static_cast<double>(high),
                    .step = static_cast<double>(step_size()),
                };
            }

            into.value_text = prefix() + text() + suffix();
            into.actions = {a11y::action::set_value};
            return true;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (request.action != a11y::action::set_value || disabled() || !std::isfinite(request.value)) {
                return false;
            }

            const auto [low, high] = range();
            const double next = std::clamp(request.value, static_cast<double>(low), static_cast<double>(high));

            if constexpr (std::integral<number>) {
                write(std::clamp(static_cast<number>(std::llround(next)), low, high));
            } else {
                write(static_cast<number>(next));
            }

            return true;
        }

        void inspect(diagnostics& into) const override {
            into.kind("number_input").add("text", untracked([&] { return text(); }));

            if (!prefix().empty()) {
                into.add("prefix", prefix(), std::format("prefix {:?}", prefix()));
            }

            if (!suffix().empty()) {
                into.add("suffix", suffix(), std::format("suffix {:?}", suffix()));
            }

            into.flag("disabled", this->disabled());
        }
    };
};

/** Deduces the numeric value type from the source. */
export template <class Source>
number_input(Source) -> number_input<source_value_t<Source>>;

}
