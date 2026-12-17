export module aqr.controls:password_input;

import std;
import aqr.core;
import aqr.widgets;
import :text_input;

namespace aqr {

/** A single-line password editor. Reveal changes only the displayed text. */
export class password_input : public text_editor_widget<password_input, text_input_style> {
public:
    /** Creates a password field with its own initial text. */
    explicit password_input(std::string value)
        : password_input(signal<std::string>(std::move(value))) {}

    /** Creates a password field that reads and writes an existing binding. */
    explicit password_input(aqr::binding<std::string> value)
        : text_editor_widget(std::make_shared<detail::text_input_node>(std::move(value), true)) {}

    /** Displays the value without masking. */
    password_input reveal() const { return reveal(true); }

    /** Controls when the value is visible instead of masked. */
    password_input reveal(value_source<bool> auto source) const {
        auto result = *this;
        this->template node_as<detail::text_input_node>().bind_reveal(as_value_factory<bool>(std::move(source)));
        return result;
    }
};
}
