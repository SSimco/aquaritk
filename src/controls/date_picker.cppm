export module aqr.controls:date_picker;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :field;
import :text_input;

namespace aqr {

namespace detail {

export std::chrono::year_month_day add_months(std::chrono::year_month_day date, std::chrono::months count) {
    const std::chrono::year_month month = std::chrono::year_month{date.year(), date.month()} + count;
    const std::chrono::year_month_day moved = month / date.day();
    return moved.ok() ? moved : std::chrono::year_month_day{month / std::chrono::last};
}

export std::chrono::year_month_day add_days(std::chrono::year_month_day date, int count) {
    return std::chrono::year_month_day{std::chrono::sys_days{date} + std::chrono::days{count}};
}

export std::chrono::year_month_day today() {
    return std::chrono::year_month_day{std::chrono::floor<std::chrono::days>(to_local(std::chrono::system_clock::now()))};
}

struct calendar_source {
    std::function<std::optional<std::chrono::year_month_day>()> value;
    std::function<bool(const std::chrono::year_month_day&)> enabled;
    std::function<void(const std::chrono::year_month_day&)> choose;
    std::function<std::chrono::weekday()> first_weekday;
    std::function<std::string(const std::chrono::year_month&)> month_title;
    std::function<std::string(const std::chrono::weekday&)> weekday_label;
    std::function<const calendar_style&()> style;
};

export class calendar_node : public widget_node {
public:
    static constexpr std::size_t day_count = 42;

    explicit calendar_node(calendar_source source) : source_(std::move(source)) {
        show_value();
        add_effect([this] {
            const auto alive = keep_alive();
            const auto month = month_();
            const std::chrono::year_month_day first = month / 1;
            const auto start_weekday = source_.first_weekday();
            const auto offset = (std::chrono::weekday{std::chrono::sys_days{first}} - start_weekday).count();
            const auto start = std::chrono::sys_days{first} - std::chrono::days{offset};
            visible_state next;
            next.value = source_.value();
            next.title = source_.month_title(month);
            next.conventions = current_locale();
            next.previous_month = translate_builtin("previous_month", "Previous month");
            next.next_month = translate_builtin("next_month", "Next month");

            for (std::size_t index = 0; index < day_count; ++index) {
                const std::chrono::year_month_day day{start + std::chrono::days{static_cast<int>(index)}};
                next.days.at(index) = day;
                next.enabled.at(index) = source_.enabled(day);
            }

            for (std::size_t index = 0; index < next.weekdays.size(); ++index) {
                next.weekdays.at(index) = source_.weekday_label(start_weekday + std::chrono::days{static_cast<int>(index)});
            }

            if (next == visible_) {
                return;
            }

            std::array<a11y::node_id, day_count> ids{};

            for (std::size_t index = 0; index < ids.size(); ++index) {
                const auto found = std::ranges::find(visible_.days, next.days.at(index));
                ids.at(index) = found == visible_.days.end() ? a11y::new_node_id() : day_ids_.at(found - visible_.days.begin());
            }

            day_ids_ = ids;
            visible_ = std::move(next);
            shaped_scale_ = 0;
            invalidate_paint();
        });
    }

    void on_mount() override { show_value(); }

    void inspect(diagnostics& into) const override { into.kind("calendar").add("month", visible_.title, visible_.title); }

    std::chrono::year_month month() const {
        return untracked([&] { return month_(); });
    }
    std::chrono::year_month_day focused_day() const { return focus_; }
    const std::array<std::chrono::year_month_day, day_count>& days() const { return visible_.days; }
    const std::array<std::string, 7>& weekdays() const { return visible_.weekdays; }

    enum class month_button {
        previous,
        next,
    };

    std::optional<month_button> hovered_button() const { return hovered_button_; }

    rect previous_button() const {
        const rect header = header_area();
        return directed({header.x, header.y, cell(), header.height}, header, layout_direction());
    }
    rect next_button() const {
        const rect header = header_area();
        return directed({header.x + header.width - cell(), header.y, cell(), header.height}, header, layout_direction());
    }
    rect day_area(std::size_t index) const {
        const rect area = inner();
        const float size = cell();
        return directed({area.x + static_cast<float>(index % 7) * size, area.y + size + weekday_height() + static_cast<float>(index / 7) * size, size, size}, area, layout_direction());
    }

    bool focusable() const override { return true; }

    void on_focus_change(bool) override { invalidate_paint(); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::calendar;
        into.name = visible_.title;
        into.active_descendant = accessibility_focus();
        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        const auto add = [&](a11y::node_id id, a11y::node part) {
            into.children.push_back(id);
            parts.emplace_back(id, std::move(part));
        };
        add(previous_month_id_, {.role = a11y::role::button, .name = visible_.previous_month, .disabled = disabled(), .bounds = previous_button(), .actions = {a11y::action::click}});
        add(next_month_id_, {.role = a11y::role::button, .name = visible_.next_month, .disabled = disabled(), .bounds = next_button(), .actions = {a11y::action::click}});

        for (std::size_t index = 0; index < day_count; ++index) {
            if (!day_ids_.at(index)) {
                continue;
            }

            const auto date = visible_.days.at(index);
            const bool enabled = !disabled() && visible_.enabled.at(index);
            a11y::node day{
                .role = a11y::role::button,
                .name = format_date(date, visible_.conventions, date_style::long_date),
                .focusable = enabled,
                .disabled = !enabled,
                .bounds = day_area(index),
                .actions = {a11y::action::click},
                .selected = date == visible_.value,
            };
            add(day_ids_.at(index), std::move(day));
        }
    }

    std::optional<a11y::node_id> accessibility_focus() const override {
        if (const auto found = std::ranges::find(visible_.days, focus_); found != visible_.days.end()) {
            if (const auto id = day_ids_.at(found - visible_.days.begin())) {
                return id;
            }
        }

        return std::nullopt;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action == a11y::action::click && (request.target == previous_month_id_ || request.target == next_month_id_)) {
            return move_focus(add_months(focus_, std::chrono::months{request.target == previous_month_id_ ? -1 : 1}));
        }

        const auto found = std::ranges::find(day_ids_, request.target);

        if (found == day_ids_.end() || !visible_.enabled.at(found - day_ids_.begin())) {
            return false;
        }

        const auto day = visible_.days.at(found - day_ids_.begin());

        if (request.action == a11y::action::focus) {
            move_focus(day);
            focus();
            return true;
        }

        if (request.action == a11y::action::click) {
            source_.choose(day);
            return true;
        }

        return false;
    }

    axis_constraints measure_width(float) override {
        const auto& style = source_.style();
        return content_sized(style.padding.start + style.padding.end + 7 * style.day_size);
    }

    axis_constraints measure_height(float, float) override {
        const auto& style = source_.style();
        return content_sized(style.padding.top + style.padding.bottom + 7 * style.day_size + weekday_height());
    }

    void paint(canvas& target) const override {
        const auto& style = source_.style();
        shape(target.scale());
        const rect header = header_area();
        draw_centered(target, header, title_, *style.text.fill);
        const float arrow = style.arrow_size;
        const auto arrow_area = [&](rect button) {
            return rect{button.x + (button.width - arrow / 2) / 2, button.y + (button.height - arrow) / 2, arrow / 2, arrow};
        };

        if (hovered_button_) {
            const rect button = *hovered_button_ == month_button::previous ? previous_button() : next_button();
            const color fill = pressed_button_ == hovered_button_ ? *style.pressed : *style.highlight;
            target.fill_rounded_rect(shrunk_by(button, insets::uniform(1), layout_direction()), style.corner_radius, fill);
        }

        paint_side_chevron(target, arrow_area(previous_button()), style.arrow_width, *style.arrow, right_to_left());
        paint_side_chevron(target, arrow_area(next_button()), style.arrow_width, *style.arrow, !right_to_left());

        const rect area = inner();

        for (std::size_t index = 0; index < weekdays_.size(); ++index) {
            const rect label = directed({area.x + static_cast<float>(index) * cell(), header.y + header.height, cell(), weekday_height()}, area, layout_direction());
            draw_centered(target, label, weekdays_.at(index), *style.muted_text);
        }

        const auto shown = month();

        for (std::size_t index = 0; index < day_count; ++index) {
            const auto& day = visible_.days.at(index);
            const rect box = shrunk_by(day_area(index), insets::uniform(1), layout_direction());
            const bool selected = day == visible_.value;
            const bool enabled = visible_.enabled.at(index);

            if (selected) {
                target.fill_rounded_rect(box, style.corner_radius, *style.selected);
            } else if (enabled && hovered_ == index && pressed_ == index) {
                target.fill_rounded_rect(box, style.corner_radius, *style.pressed);
            } else if (enabled && (hovered_ == index || (day == focus_ && focus_visible()))) {
                target.fill_rounded_rect(box, style.corner_radius, *style.highlight);
            }

            if (day == focus_ && focus_visible()) {
                target.stroke_rounded_rect(box, style.corner_radius, 1, *style.selected);
            }

            const bool in_month = std::chrono::year_month{day.year(), day.month()} == shown;
            const color fill = selected ? *style.selected_text : (enabled && in_month ? *style.text.fill : *style.muted_text);
            draw_centered(target, box, numbers_.at(static_cast<unsigned>(day.day()) - 1), fill);
        }
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move: {
            const auto next = day_at(event.position);
            const auto button = button_at(event.position);

            if (next == hovered_ && button == hovered_button_) {
                return false;
            }

            hovered_ = next;
            hovered_button_ = button;
            invalidate_paint();
            return true;
        }
        case mouse_event_type::leave:
            if (!hovered_ && !hovered_button_) {
                return false;
            }

            hovered_.reset();
            hovered_button_.reset();
            invalidate_paint();
            return true;
        case mouse_event_type::press:
            if (event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            hovered_ = pressed_ = day_at(event.position);
            hovered_button_ = pressed_button_ = button_at(event.position);
            invalidate_paint();
            return true;
        case mouse_event_type::cancel:
            if (!pressed_ && !pressed_button_) {
                return false;
            }

            pressed_.reset();
            pressed_button_.reset();
            invalidate_paint();
            return true;
        case mouse_event_type::release:
            if (event.button != mouse_button::left) {
                return false;
            }

            if (pressed_ || pressed_button_) {
                invalidate_paint();
            }

            pressed_.reset();
            pressed_button_.reset();

            if (const auto button = button_at(event.position)) {
                return move_focus(add_months(focus_, std::chrono::months{*button == month_button::previous ? -1 : 1}));
            }

            if (const auto index = day_at(event.position); index && visible_.enabled.at(*index)) {
                const auto day = visible_.days.at(*index);
                focus_ = day;
                source_.choose(day);
            }

            return true;
        default:
            return false;
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const auto weekday_index = (std::chrono::weekday{std::chrono::sys_days{focus_}} - untracked([&] { return source_.first_weekday(); })).count();
        switch (directed_key(event.key, layout_direction())) {
        case key::left:
            return move_focus(add_days(focus_, -1));
        case key::right:
            return move_focus(add_days(focus_, 1));
        case key::up:
            return move_focus(add_days(focus_, -7));
        case key::down:
            return move_focus(add_days(focus_, 7));
        case key::home:
            return move_focus(add_days(focus_, -static_cast<int>(weekday_index)));
        case key::end:
            return move_focus(add_days(focus_, 6 - static_cast<int>(weekday_index)));
        case key::page_up:
            return move_focus(add_months(focus_, std::chrono::months{event.modifiers.shift ? -12 : -1}));
        case key::page_down:
            return move_focus(add_months(focus_, std::chrono::months{event.modifiers.shift ? 12 : 1}));
        case key::enter:
        case key::space:
            if (event.type == key_event_type::press && untracked([&] { return source_.enabled(focus_); })) {
                source_.choose(focus_);
            }

            return true;
        default:
            return false;
        }
    }

private:
    struct visible_state {
        std::optional<std::chrono::year_month_day> value;
        std::string title;
        std::array<std::chrono::year_month_day, day_count> days{};
        std::array<bool, day_count> enabled{};
        std::array<std::string, 7> weekdays;
        aqr::locale conventions;
        std::string previous_month;
        std::string next_month;

        bool operator==(const visible_state&) const = default;
    };

    void show_value() {
        const auto shown = untracked(source_.value);
        const auto value = shown ? *shown : today();
        focus_ = value;
        month_.set({value.year(), value.month()});
        hovered_.reset();
        hovered_button_.reset();
        pressed_.reset();
        pressed_button_.reset();
    }

    float cell() const { return source_.style().day_size; }
    float weekday_height() const { return cell() * 0.75f; }
    rect inner() const { return shrunk_by(content_bounds(), source_.style().padding, layout_direction()); }
    rect header_area() const {
        const rect area = inner();
        return {area.x, area.y, area.width, cell()};
    }

    std::optional<std::size_t> day_at(point position) const {
        for (std::size_t index = 0; index < day_count; ++index) {
            if (aqr::contains(day_area(index), position)) {
                return index;
            }
        }

        return std::nullopt;
    }

    std::optional<month_button> button_at(point position) const {
        if (aqr::contains(previous_button(), position)) {
            return month_button::previous;
        }

        if (aqr::contains(next_button(), position)) {
            return month_button::next;
        }

        return std::nullopt;
    }

    bool move_focus(std::chrono::year_month_day day) {
        if (!day.ok()) {
            return true;
        }

        focus_ = day;
        const std::chrono::year_month month{day.year(), day.month()};

        if (untracked([&] { return month_(); }) != month) {
            month_.set(month);
        }

        invalidate_paint();
        return true;
    }

    void shape(float scale) const {
        if (shaped_scale_ == scale) {
            return;
        }

        shaped_scale_ = scale;
        const auto& text = source_.style().text;
        title_ = shape_text(text, visible_.title, scale);

        for (std::size_t index = 0; index < weekdays_.size(); ++index) {
            weekdays_.at(index) = shape_text(text, visible_.weekdays.at(index), scale);
        }

        for (std::size_t index = 0; index < numbers_.size(); ++index) {
            numbers_.at(index) = shape_text(text, localize_digits(std::to_string(index + 1), calendar_digits(visible_.conventions)), scale);
        }
    }

    void draw_centered(canvas& target, rect area, const shaped_text& text, color fill) const {
        const float scale = shaped_scale_;
        const float height = (text.ascent + text.descent) / scale;
        target.draw_text({area.x + (area.width - text.width / scale) / 2, area.y + (area.height - height) / 2 + text.ascent / scale}, text, fill);
    }

    calendar_source source_;
    signal<std::chrono::year_month> month_ = signal<std::chrono::year_month>(std::chrono::year_month{});
    std::chrono::year_month_day focus_{};
    visible_state visible_;
    std::array<a11y::node_id, day_count> day_ids_{};
    const a11y::node_id previous_month_id_ = a11y::new_node_id();
    const a11y::node_id next_month_id_ = a11y::new_node_id();
    std::optional<std::size_t> hovered_;
    std::optional<month_button> hovered_button_;
    std::optional<std::size_t> pressed_;
    std::optional<month_button> pressed_button_;
    mutable float shaped_scale_ = 0;
    mutable shaped_text title_;
    mutable std::array<shaped_text, 7> weekdays_;
    mutable std::array<shaped_text, 31> numbers_;
};
}

/** An editable date field with a calendar popup. Bind an optional date to allow an empty value. */
export template <class Value>
    requires(std::same_as<Value, std::chrono::year_month_day> || std::same_as<Value, std::optional<std::chrono::year_month_day>>)
class date_picker : public styled_widget<date_picker<Value>, field_style> {
    using base = styled_widget<date_picker<Value>, field_style>;

public:
    /** The calendar date type used for limits, disabled days, and selection. */
    using date = std::chrono::year_month_day;

    /** Creates a field that reads and writes the supplied date or optional date binding. */
    explicit date_picker(binding_source<Value> auto value) : base(std::make_shared<state>(as_binding<Value>(std::move(value)))) { this->template node_as<state>().bind(); }

    /** Sets the earliest selectable date. */
    date_picker min(value_source<date> auto source) const {
        auto result = *this;
        this->template node_as<state>().min = as_value_factory<date>(std::move(source));
        return result;
    }
    /** Sets the latest selectable date. */
    date_picker max(value_source<date> auto source) const {
        auto result = *this;
        this->template node_as<state>().max = as_value_factory<date>(std::move(source));
        return result;
    }

    /** Prevents selection of dates for which the predicate returns true. */
    date_picker disabled_days(std::function<bool(const date&)> predicate) const {
        auto result = *this;
        this->template node_as<state>().day_disabled = std::move(predicate);
        return result;
    }

    /** Overrides the locale's first weekday in the popup calendar. */
    date_picker first_weekday(value_source<std::chrono::weekday> auto source) const {
        auto result = *this;
        this->template node_as<state>().first_weekday = as_value_factory<std::chrono::weekday>(std::move(source));
        return result;
    }

    /** Sets the date field pattern. It accepts `%F`, `%Y`, `%m`, `%o`, `%d`, `%e`, `%b`, `%B`, `%%` and literal text. */
    date_picker format(value_source<std::string> auto source) const {
        auto result = *this;
        auto& current = this->template node_as<state>();
        current.format_override = as_value_factory<std::string>(std::move(source));
        current.bind_text();
        return result;
    }

    /** Sets the hint shown when the field has no text. */
    date_picker placeholder(value_source<std::string> auto source) const {
        auto result = *this;
        this->template node_as<state>().input.placeholder(std::move(source));
        return result;
    }

    /** Formats the popup calendar's month heading. */
    date_picker month_title(std::function<std::string(const std::chrono::year_month&)> formatter) const {
        auto result = *this;
        this->template node_as<state>().month_title = std::move(formatter);
        return result;
    }

    /** Formats each weekday heading. */
    date_picker weekday_label(std::function<std::string(const std::chrono::weekday&)> formatter) const {
        auto result = *this;
        this->template node_as<state>().weekday_label = std::move(formatter);
        return result;
    }

    /** Calls the handler after the picker changes the bound date. */
    date_picker on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        this->template node_as<state>().on_change = std::make_shared<std::function<void(const Value&)>>(std::move(handler));
        return result;
    }

    /** Requests that the calendar popup open or close. */
    void set_open(bool shown) const { detail::set_picker_open(this->template node_as<state>(), shown); }
    /** Returns whether the calendar popup is open. */
    bool is_open() const {
        return untracked([&] { return this->template node_as<state>().open(); });
    }

    /** Returns the date field's current text. */
    std::string text() const {
        return untracked([&] { return this->template node_as<state>().text(); });
    }

    /** Returns whether the date field contains invalid input. */
    bool invalid() const { return this->template node_as<state>().error(); }

    /** Selects a date through the same path as choosing it in the calendar. */
    void choose(const date& day) const { this->template node_as<state>().choose(day); }

private:
    struct state : detail::picker_node {
        explicit state(binding<Value> value)
            : value(std::move(value)) {}

        static constexpr bool optional = std::same_as<Value, std::optional<date>>;

        binding<Value> value;
        std::function<date()> min;
        std::function<date()> max;
        std::function<bool(const date&)> day_disabled;
        std::function<std::chrono::weekday()> first_weekday;
        std::function<std::string()> format_override;
        std::function<std::string(const std::chrono::year_month&)> month_title;
        std::function<std::string(const std::chrono::weekday&)> weekday_label;
        std::shared_ptr<std::function<void(const Value&)>> on_change;
        signal<std::string> text = signal<std::string>(std::string{});
        signal<bool> editing = signal<bool>(false);
        std::optional<effect> text_binding;
        text_input input = text_input(std::string{});

        std::optional<date> current() {
            const Value shown = value();

            if constexpr (optional) {
                if (shown) {
                    detail::require(shown->ok(), "A date picker's date must be valid.");
                }

                return shown;
            } else {
                detail::require(shown.ok(), "A date picker's date must be valid.");
                return shown;
            }
        }

        std::string pattern() const {
            auto result = format_override ? format_override() : current_locale().date_format;

            if (result.empty()) {
                return "%F";
            }

            detail::require(detail::valid_date_pattern(result), "A date format may use %F, %Y, %m, %o, %d, %e, %b, %B and %%.");
            return result;
        }

        void bind_text() {
            text_binding.reset();
            text_binding.emplace([this] {
                const auto shown = current();
                const auto format = pattern();
                const std::string written = shown ? detail::format_date_pattern(*shown, format, current_locale()) : std::string{};

                if (editing()) {
                    return;
                }

                text.set(written);
                set_error(false);
            });
        }

        void bind() {
            bind_text();
            input =
                text_input(text)
                    .style([this]() { return detail::editor_style(style()); })
                    .on_change([this](const std::string& typed) {
                        editing.set(true);
                        set_error(!acceptable(typed));
                    })
                    .on_key([this](const key_event& event) { return editor_key(event); })
                    .on_focus_change(editor_focus_handler([this](bool focused) {
                        set_editor_focused(focused);

                        if (!focused) {
                            take_text(true);
                        }
                    }));
            set_editor(input);
            set_popup_content(widget(std::make_shared<detail::calendar_node>(detail::calendar_source{
                .value = [this] { return current(); },
                .enabled = [this](const date& day) { return enabled(day); },
                .choose = [this](const date& day) { choose(day); },
                .first_weekday = [this] { return first_weekday ? first_weekday() : current_locale().first_weekday; },
                .month_title = [this](const std::chrono::year_month& month) {
                    if (month_title){ return month_title(month);
}

                    const auto& conventions = current_locale();
                    return std::format("{} {}", conventions.month_names.at(static_cast<unsigned>(month.month()) - 1), detail::localize_digits(std::to_string(static_cast<int>(month.year())), detail::calendar_digits(conventions))); },
                .weekday_label = [this](const std::chrono::weekday& day) { return weekday_label ? weekday_label(day) : current_locale().weekday_names.at(day.c_encoding()); },
                .style = [this]() -> const calendar_style& { return style().calendar; },
            })));
        }

        bool enabled(const date& day) const {
            if (min && day < min()) {
                return false;
            }

            if (max && day > max()) {
                return false;
            }

            return !day_disabled || !day_disabled(day);
        }

        bool acceptable(std::string_view typed) {
            if (typed.find_first_not_of(" \t") == std::string_view::npos) {
                return optional;
            }

            const auto day = untracked([&] { return detail::parse_date(typed, pattern(), current_locale()); });
            return day && untracked([&] { return enabled(*day); });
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

            const std::string typed = untracked([&] { return text(); });

            if (!acceptable(typed)) {
                if (leaving) {
                    stop_editing();
                }

                return;
            }

            const auto day = untracked([&] { return detail::parse_date(typed, pattern(), current_locale()); });

            if constexpr (optional) {
                write(day);
            } else {
                write(*day);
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

        void choose(const date& day) {
            if (this->disabled() || !day.ok() || !untracked([&] { return enabled(day); })) {
                return;
            }

            open.set(false);
            write(day);
        }

        void inspect(diagnostics& into) const override {
            into.kind("date_picker").add("text", untracked([&] { return text(); })).flag("disabled", this->disabled());
        }
    };
};

/** Deduces the date type from the supplied value or binding. */
export template <class Source>
date_picker(Source) -> date_picker<source_value_t<Source>>;

}
