export module aqr.gui:shortcut;

import std;
import aqr.platform;
import aqr.i18n;

namespace aqr {

/** A shortcut expressed as a layout-dependent key and a set of modifiers. */
export struct shortcut {
    aqr::key key = key::unknown;
    key_modifiers modifiers{};

    /** Matches an initial key press with exactly the same key and modifiers. */
    bool matches(const key_event& event) const {
        return event.type == key_event_type::press && event.key == key && event.modifiers.shift == modifiers.shift &&
               event.modifiers.control == modifiers.control && event.modifiers.alt == modifiers.alt && event.modifiers.super == modifiers.super;
    }
};

/** Selects whether a shortcut belongs to the active window or to the application. */
export enum class shortcut_scope {
    window,
    application,
};

namespace detail {

std::string key_name(key value, const translation_overrides& overrides) {
    switch (value) {
    case key::unknown:
        return "";
    case key::backspace:
        return library_tr("shortcut.backspace", "Backspace", overrides);
    case key::del:
        return library_tr("shortcut.del", "Delete", overrides);
    case key::enter:
        return library_tr("shortcut.enter", "Enter", overrides);
    case key::escape:
        return library_tr("shortcut.escape", "Escape", overrides);
    case key::tab:
        return library_tr("shortcut.tab", "Tab", overrides);
    case key::space:
        return library_tr("shortcut.space", "Space", overrides);
    case key::left:
        return library_tr("shortcut.left", "Left", overrides);
    case key::right:
        return library_tr("shortcut.right", "Right", overrides);
    case key::up:
        return library_tr("shortcut.up", "Up", overrides);
    case key::down:
        return library_tr("shortcut.down", "Down", overrides);
    case key::home:
        return library_tr("shortcut.home", "Home", overrides);
    case key::end:
        return library_tr("shortcut.end", "End", overrides);
    case key::page_up:
        return library_tr("shortcut.page_up", "Page Up", overrides);
    case key::page_down:
        return library_tr("shortcut.page_down", "Page Down", overrides);
    case key::insert:
        return library_tr("shortcut.insert", "Insert", overrides);
    case key::menu:
        return library_tr("shortcut.menu", "Menu", overrides);
    case key::shift:
        return library_tr("shortcut.shift", "Shift", overrides);
    case key::control:
        return library_tr("shortcut.control", "Ctrl", overrides);
    case key::alt:
        return library_tr("shortcut.alt", "Alt", overrides);
    case key::super:
        return library_tr("shortcut.super", "Super", overrides);
    case key::caps_lock:
        return library_tr("shortcut.caps_lock", "Caps Lock", overrides);
    case key::num_lock:
        return library_tr("shortcut.num_lock", "Num Lock", overrides);
    case key::scroll_lock:
        return library_tr("shortcut.scroll_lock", "Scroll Lock", overrides);
    case key::print_screen:
        return library_tr("shortcut.print_screen", "Print Screen", overrides);
    case key::pause:
        return library_tr("shortcut.pause", "Pause", overrides);
    default:
        break;
    }
    static constexpr std::array<std::string_view, 24> functions{
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
        "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24"
    };

    if (value >= key::f1 && value <= key::f24) {
        return std::string(functions.at(std::to_underlying(value) - std::to_underlying(key::f1)));
    }

    if (const auto character = key_character(value)) {
        return std::string(1, *character);
    }

    static constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    return std::string(letters.substr(std::to_underlying(value) - std::to_underlying(key::a), 1));
}

}

/** Formats a shortcut in the selected UI language, with optional wording overrides. */
export std::string shortcut_text(const shortcut& value, const translation_overrides& overrides = {}) {
    std::string text;

    if (value.modifiers.shift) {
        text += detail::key_name(key::shift, overrides) + "+";
    }

    if (value.modifiers.control) {
        text += detail::key_name(key::control, overrides) + "+";
    }

    if (value.modifiers.alt) {
        text += detail::key_name(key::alt, overrides) + "+";
    }

    if (value.modifiers.super) {
        text += detail::key_name(key::super, overrides) + "+";
    }

    return text + detail::key_name(value.key, overrides);
}

}
