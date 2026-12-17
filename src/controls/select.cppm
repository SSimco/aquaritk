export module aqr.controls:select;

import std;
import aqr.core;
import aqr.platform;
import aqr.widgets;
import :field;
import :text_input;

namespace aqr {

namespace detail {

template <class Value>
std::function<std::string(const Value&)> format_label() {
    return [](const Value& value) { return std::format("{}", value); };
}

}

/** A field that selects one value from a popup list. */
export template <std::equality_comparable Value>
class select : public styled_widget<select<Value>, field_style> {
    using base = styled_widget<select<Value>, field_style>;

public:
    /** Formats a value for display in the field and option list. */
    using label_function = std::type_identity_t<std::function<std::string(const Value&)>>;

    /** Uses `std::format` to label options. */
    select(binding_source<Value> auto value, value_source<std::vector<Value>> auto options)
        requires std::formattable<Value, char>
        : select(std::move(value), std::move(options), detail::format_label<Value>()) {}

    /** Creates a select field with a custom option label function. */
    select(binding_source<Value> auto value, value_source<std::vector<Value>> auto options, label_function label)
        : base(std::make_shared<select_node>(as_binding<Value>(std::move(value)), as_value_factory<std::vector<Value>>(std::move(options)), std::move(label))) {
        this->template node_as<select_node>().bind();
    }

    /** Sets the hint shown when the selected value has no displayable option. */
    select placeholder(value_source<std::string> auto source) const {
        auto result = *this;
        this->template node_as<select_node>().bind_placeholder(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Disables options for which the predicate returns true. */
    select option_disabled(std::function<bool(const Value&)> predicate) const {
        auto result = *this;
        this->template node_as<select_node>().option_disabled = std::move(predicate);
        return result;
    }

    /** Supplies a locale for assistive technology to read each option, such as `fr_FR` or `fr-FR`. */
    select option_locale(label_function source) const {
        auto result = *this;
        this->template node_as<select_node>().option_locale.set(std::make_shared<const label_function>(std::move(source)));
        return result;
    }

    /** Calls the handler after the field selects a value. */
    select on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        this->template node_as<select_node>().on_change = std::make_shared<std::function<void(const Value&)>>(std::move(handler));
        return result;
    }

    /** Requests that the options popup open or close. */
    void set_open(bool shown) const { detail::set_picker_open(this->template node_as<select_node>(), shown); }
    /** Returns whether the options popup is open. */
    bool is_open() const {
        return untracked([&] { return this->template node_as<select_node>().open(); });
    }

    /** Chooses the option at the given zero-based index. */
    void choose(std::size_t index) const { this->template node_as<select_node>().choose(index); }

private:
    struct select_node : detail::picker_node {
        select_node(binding<Value> value, std::function<std::vector<Value>()> options, label_function label)
            : value(std::move(value)), options(std::move(options)), label(std::move(label)) {}

        binding<Value> value;
        std::function<std::vector<Value>()> options;
        label_function label;
        std::vector<Value> shown;
        std::shared_ptr<std::function<void(const Value&)>> on_change;
        std::function<bool(const Value&)> option_disabled;
        signal<std::shared_ptr<const label_function>> option_locale{nullptr};

        void bind() {
            bind_text([this]() -> std::optional<std::string> {
                const Value current = value();
                const auto choices = options();

                if (std::ranges::find(choices, current) == choices.end()) {
                    return std::nullopt;
                }

                return label(current);
            });
            set_popup_content(widget(std::make_shared<detail::option_list_node>(detail::option_list_source{
                .labels = [this] {
                    shown = options();
                    std::vector<std::string> labels;
                    labels.reserve(shown.size());

                    for (const auto& option : shown) {
                        labels.push_back(label(option));
                    }

                    return labels; },
                .selected = [this](std::size_t index) { return index < shown.size() && value() == shown[index]; },
                .enabled = [this](std::size_t index) { return index < shown.size() && !(option_disabled && option_disabled(shown[index])); },
                .choose = [this](std::size_t index) { choose(index); },
                .style = [this]() -> const option_list_style& { return this->style().options; },
                .min_width = [this] { return this->bounds().width; },
                .typeahead = true,
                .locale = [this](std::size_t index) {
                    const auto source = option_locale();
                    return source && *source && index < shown.size() ? (*source)(shown[index]) : std::string{}; },
            })));
        }

        void choose(std::size_t index) {
            const auto choices = untracked([&] { return options(); });
            detail::require(index < choices.size(), "An option index must be less than the number of options.");

            if (this->disabled()) {
                return;
            }

            if (option_disabled && untracked([&] { return option_disabled(choices[index]); })) {
                return;
            }

            open.set(false);
            value.set(choices[index]);
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, choices[index]);
            }
        }

        void inspect(diagnostics& into) const override { into.kind("select").add("text", text()).flag("disabled", this->disabled()); }
    };
};

/** Deduces the selected value type from the binding or value. */
export template <class Source, class Options>
select(
    Source,
    Options,
    typename select<source_value_t<Source>>::label_function = {}
) -> select<source_value_t<Source>>;

/** A field that selects multiple values from a popup list. */
export template <std::equality_comparable Value>
class multi_select : public styled_widget<multi_select<Value>, field_style> {
    using base = styled_widget<multi_select<Value>, field_style>;

public:
    /** Formats a value for the popup option list. */
    using label_function = std::type_identity_t<std::function<std::string(const Value&)>>;
    /** Formats the selected values as text in the field. */
    using summary_function = std::type_identity_t<std::function<std::string(const std::vector<Value>&)>>;

    /** Uses `std::format` to label options. */
    multi_select(binding_source<std::vector<Value>> auto values, value_source<std::vector<Value>> auto options, summary_function summary)
        requires std::formattable<Value, char>
        : multi_select(std::move(values), std::move(options), detail::format_label<Value>(), std::move(summary)) {}

    /** Creates a multiple-selection field with custom labels and a selection summary. */
    multi_select(
        binding_source<std::vector<Value>> auto values, value_source<std::vector<Value>> auto options, label_function label, summary_function summary
    )
        : base(std::make_shared<multi_select_node>(as_binding<std::vector<Value>>(std::move(values)), as_value_factory<std::vector<Value>>(std::move(options)), std::move(label), std::move(summary))) {
        detail::require(static_cast<bool>(this->template node_as<multi_select_node>().summary), "A multiple selection needs a summary function.");
        this->template node_as<multi_select_node>().bind();
    }

    /** Prevents the user from toggling options that match the predicate. */
    multi_select option_disabled(std::function<bool(const Value&)> predicate) const {
        auto result = *this;
        this->template node_as<multi_select_node>().option_disabled = std::move(predicate);
        return result;
    }

    /** Calls the handler after the selected values change through the field. */
    multi_select on_change(std::function<void(const std::vector<Value>&)> handler) const {
        auto result = *this;
        this->template node_as<multi_select_node>().on_change =
            std::make_shared<std::function<void(const std::vector<Value>&)>>(std::move(handler));
        return result;
    }

    /** Requests that the options popup open or close. */
    void set_open(bool shown) const { detail::set_picker_open(this->template node_as<multi_select_node>(), shown); }
    /** Returns whether the options popup is open. */
    bool is_open() const {
        return untracked([&] { return this->template node_as<multi_select_node>().open(); });
    }

    /** Toggles the option at the given zero-based index. */
    void toggle(std::size_t index) const { this->template node_as<multi_select_node>().toggle(index); }

private:
    struct multi_select_node : detail::picker_node {
        multi_select_node(binding<std::vector<Value>> values, std::function<std::vector<Value>()> options, label_function label, summary_function summary)
            : values(std::move(values)), options(std::move(options)), label(std::move(label)), summary(std::move(summary)) {}

        binding<std::vector<Value>> values;
        std::function<std::vector<Value>()> options;
        label_function label;
        summary_function summary;
        std::vector<Value> shown;
        std::shared_ptr<std::function<void(const std::vector<Value>&)>> on_change;
        std::function<bool(const Value&)> option_disabled;

        void bind() {
            bind_text([this]() -> std::optional<std::string> { return summary(values()); });
            set_popup_content(widget(std::make_shared<detail::option_list_node>(detail::option_list_source{
                .labels = [this] {
                    shown = options();
                    std::vector<std::string> labels;
                    labels.reserve(shown.size());

                    for (const auto& option : shown){
                        labels.push_back(label(option));
}

                    return labels; },
                .selected = [this](std::size_t index) { return index < shown.size() && std::ranges::contains(values(), shown[index]); },
                .enabled = [this](std::size_t index) { return index < shown.size() && !(option_disabled && option_disabled(shown[index])); },
                .choose = [this](std::size_t index) { toggle(index); },
                .style = [this]() -> const option_list_style& { return this->style().options; },
                .min_width = [this] { return this->bounds().width; },
                .typeahead = true,
            })));
        }

        void toggle(std::size_t index) {
            const auto choices = untracked([&] { return options(); });
            detail::require(index < choices.size(), "An option index must be less than the number of options.");

            if (this->disabled()) {
                return;
            }

            if (option_disabled && untracked([&] { return option_disabled(choices[index]); })) {
                return;
            }

            auto next = untracked([&] { return values(); });

            if (const auto found = std::ranges::find(next, choices[index]); found != next.end()) {
                next.erase(found);
            } else {
                next.push_back(choices[index]);
            }

            const auto order = [&](const Value& item) {
                return static_cast<std::size_t>(std::ranges::find(choices, item) - choices.begin());
            };
            std::ranges::stable_sort(next, [&](const Value& left, const Value& right) {
                const std::size_t left_order = order(left);
                const std::size_t right_order = order(right);
                const bool left_known = left_order < choices.size();
                const bool right_known = right_order < choices.size();

                if (left_known != right_known) {
                    return !left_known;
                }

                return left_known && left_order < right_order;
            });
            values.set(next);
            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, next);
            }
        }

        void inspect(diagnostics& into) const override { into.kind("multi_select").add("text", text()).flag("disabled", this->disabled()); }
    };
};

/** Deduces the option type from the values held by the selected source. */
export template <
    class Source,
    class Options,
    class LabelOrSummary = typename multi_select<source_element_t<Source>>::summary_function>
multi_select(
    Source,
    Options,
    LabelOrSummary,
    typename multi_select<source_element_t<Source>>::summary_function = {}
) -> multi_select<source_element_t<Source>>;

/** An editable field that finds or chooses options from a popup list. */
export template <std::equality_comparable Value>
class combobox : public styled_widget<combobox<Value>, field_style> {
    using base = styled_widget<combobox<Value>, field_style>;

public:
    /** Formats one option as text for the field and popup. */
    using display_function = std::type_identity_t<std::function<std::string(const Value&)>>;
    /** Tests whether an option matches the text in the field. */
    using search_function = std::type_identity_t<std::function<bool(std::string_view, const Value&)>>;

    /** Creates a combo box with the supplied value binding, options, and display function. */
    combobox(binding_source<Value> auto value, value_source<std::vector<Value>> auto options, display_function display)
        : base(std::make_shared<combobox_node>(as_binding<Value>(std::move(value)), as_value_factory<std::vector<Value>>(std::move(options)), std::move(display))) {
        detail::require(static_cast<bool>(this->template node_as<combobox_node>().display), "A combobox needs a display function.");
        this->template node_as<combobox_node>().bind();
    }

    /** Overrides how typed text filters options. */
    combobox search(search_function matches) const {
        auto result = *this;
        this->template node_as<combobox_node>().make_searchable(std::move(matches));
        return result;
    }

    /** Sets the hint for an empty text field. */
    combobox placeholder(value_source<std::string> auto source) const {
        auto result = *this;
        auto& state = this->template node_as<combobox_node>();
        state.placeholder_text = as_value_factory<std::string>(std::move(source));
        state.bind_placeholder(state.placeholder_text);
        return result;
    }

    /** Disables options for which the predicate returns true. */
    combobox option_disabled(std::function<bool(const Value&)> predicate) const {
        auto result = *this;
        this->template node_as<combobox_node>().option_disabled = std::move(predicate);
        return result;
    }

    /** Calls the handler after the field accepts a choice. */
    combobox on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        this->template node_as<combobox_node>().on_change = std::make_shared<std::function<void(const Value&)>>(std::move(handler));
        return result;
    }

    /** Requests that the options popup open or close. */
    void set_open(bool shown) const { detail::set_picker_open(this->template node_as<combobox_node>(), shown); }
    /** Returns whether the options popup is open. */
    bool is_open() const {
        return untracked([&] { return this->template node_as<combobox_node>().open(); });
    }

    /** Returns the text currently in the field. */
    std::string text() const {
        return untracked([&] { return this->template node_as<combobox_node>().text(); });
    }

    /** Chooses the option at the given zero-based index. */
    void choose(std::size_t index) const { this->template node_as<combobox_node>().choose(index); }

private:
    struct combobox_node : detail::picker_node {
        combobox_node(binding<Value> value, std::function<std::vector<Value>()> options, display_function display)
            : value(std::move(value)), options(std::move(options)), display(std::move(display)) {}

        binding<Value> value;
        std::function<std::vector<Value>()> options;
        display_function display;
        search_function matches;
        std::function<bool(const Value&)> option_disabled;
        std::function<std::string()> placeholder_text;
        std::shared_ptr<std::function<void(const Value&)>> on_change;
        signal<std::string> text = signal<std::string>(std::string{});
        signal<bool> editing = signal<bool>(false);
        std::optional<effect> text_binding;
        std::optional<text_input> input;
        bool caret_to_end = false;
        std::shared_ptr<detail::option_list_node> list;
        std::vector<Value> shown;

        std::optional<std::string> value_text() {
            const Value current = value();
            const auto choices = options();

            if (std::ranges::find(choices, current) == choices.end()) {
                return std::nullopt;
            }

            return display(current);
        }

        std::vector<Value> visible() {
            auto choices = options();

            if (!matches || !editing()) {
                return choices;
            }

            const std::string typed = text();
            std::erase_if(choices, [&](const Value& option) { return !matches(typed, option); });
            return choices;
        }

        std::shared_ptr<detail::option_list_node> make_list(bool typeahead) {
            return std::make_shared<detail::option_list_node>(detail::option_list_source{
                .labels = [this] {
                    shown = visible();
                    std::vector<std::string> labels;
                    labels.reserve(shown.size());

                    for (const auto& option : shown){
                        labels.push_back(display(option));
}

                    return labels; },
                .selected = [this](std::size_t index) { return index < shown.size() && value() == shown[index]; },
                .enabled = [this](std::size_t index) { return index < shown.size() && !(option_disabled && option_disabled(shown[index])); },
                .choose = [this](std::size_t index) { choose(index); },
                .style = [this]() -> const option_list_style& { return this->style().options; },
                .min_width = [this] { return this->bounds().width; },
                .typeahead = typeahead,
            });
        }

        void bind() {
            bind_text([this] { return value_text(); });
            list = make_list(true);
            set_popup_content(widget(list));
        }

        void make_searchable(search_function next) {
            matches = std::move(next);

            if (this->has_editor()) {
                return;
            }

            list = make_list(false);
            set_popup_content(widget(list), false);
            text_binding.emplace([this] {
                if (editing()) {
                    return;
                }

                text.set(value_text().value_or(std::string{}));
                caret_to_end = true;
            });
            input =
                text_input(text)
                    .style([this]() { return detail::editor_style(this->style()); })
                    .placeholder([this] { return placeholder_text ? placeholder_text() : std::string{}; })
                    .on_change([this](const std::string&) {
                        editing.set(true);
                        open.set(true);
                    })
                    .on_key([this](const key_event& event) { return editor_key(event); })
                    .on_focus_change(editor_focus_handler([this](bool focused) {
                        set_editor_focused(focused);

                        if (!focused) {
                            finish_editing();
                        }
                    }));
            set_editor(*input);
        }

        void move_caret_to_end() {
            if (!input || !std::exchange(caret_to_end, false)) {
                return;
            }

            const std::size_t end = untracked([&] { return text(); }).size();
            input->select(end, end);
        }

        void arrange(rect content) override {
            move_caret_to_end();
            picker_node::arrange(content);
        }

        bool editor_key(const key_event& event) {
            move_caret_to_end();

            if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.super) {
                return false;
            }

            const bool shown_now = untracked([&] { return open(); });
            const int page = static_cast<int>(std::max<std::size_t>(this->style().options.visible_options, 1));
            switch (event.key) {
            case key::down:
                if (!shown_now) {
                    open.set(true);
                } else {
                    list->step(1);
                }

                return true;
            case key::up:
                if (shown_now) {
                    list->step(-1);
                }

                return shown_now;
            case key::page_down:
                if (shown_now) {
                    list->step(page);
                }

                return shown_now;
            case key::page_up:
                if (shown_now) {
                    list->step(-page);
                }

                return shown_now;
            case key::enter:
                if (shown_now) {
                    list->choose_highlighted();
                }

                return shown_now;
            case key::escape:
                if (shown_now) {
                    open.set(false);
                    return true;
                }

                if (untracked([&] { return editing(); })) {
                    finish_editing();
                    return true;
                }

                return false;
            default:
                return false;
            }
        }

        void finish_editing() {
            if (untracked([&] { return open(); })) {
                open.set(false);
            }

            if (untracked([&] { return editing(); })) {
                editing.set(false);
            }
        }

        void choose(std::size_t index) {
            const auto choices = untracked([&] { return visible(); });
            detail::require(index < choices.size(), "An option index must be less than the number of options shown.");

            if (this->disabled()) {
                return;
            }

            if (option_disabled && untracked([&] { return option_disabled(choices[index]); })) {
                return;
            }

            const Value chosen = choices[index];
            open.set(false);
            value.set(chosen);

            if (untracked([&] { return editing(); })) {
                editing.set(false);
            }

            const auto handler = on_change;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler, chosen);
            }
        }

        void inspect(diagnostics& into) const override {
            const auto shown_text = this->has_editor() ? untracked([&] { return text(); }) : picker_node::text();
            into.kind("combobox").add("text", shown_text).flag("disabled", this->disabled());
        }
    };
};

/** Deduces the option type from the value binding. */
export template <class Source, class Options>
combobox(
    Source,
    Options,
    typename combobox<source_value_t<Source>>::display_function
) -> combobox<source_value_t<Source>>;

}
