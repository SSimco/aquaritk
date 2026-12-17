export module aqr.platform:input;

import std;
import aqr.core;

namespace aqr {

/** The mouse button associated with a press or release. */
export enum class mouse_button {
    none,
    left,
    middle,
    right,
    back,
    forward,
    other,
};

/** The kind of pointer input delivered to a surface. */
export enum class mouse_event_type {
    enter,
    leave,
    move,
    press,
    release,
    scroll,
    cancel,
};

/** Modifier keys held when input was generated. */
export struct key_modifiers {
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool super = false;

    bool operator==(const key_modifiers&) const = default;
};

/** The keyboard's lock states. On Linux a keymap can leave Scroll Lock unbound, so that state stays false. */
export struct key_locks {
    bool caps_lock = false;
    bool num_lock = false;
    bool scroll_lock = false;

    bool operator==(const key_locks&) const = default;
};

/** Pointer input in surface coordinates. */
export struct mouse_event {
    mouse_event_type type = mouse_event_type::move;
    /** Coordinates use logical surface units, with the origin at the top left. */
    point position{};
    mouse_button button = mouse_button::none;
    /** Positive values scroll right or down, in logical surface units. */
    point scroll{};
    key_modifiers modifiers{};
    bool from_touch = false;
};

/** The stage of a touch contact. */
export enum class touch_event_type {
    down,
    move,
    up,
    /** The system takes the contact for a system gesture. No up event follows. */
    cancel,
};

/** Input for one touch contact. */
export struct touch_event {
    touch_event_type type = touch_event_type::down;
    /** Identifies a contact until up or cancel. Later contacts can reuse the ID. */
    std::int32_t id = 0;
    /** In logical surface units, with the origin at the top left. */
    point position;
};

/** The stage of a pan or pinch gesture. */
export enum class gesture_phase {
    begin,
    update,
    end,
    cancel,
};

/** A pan gesture with the latest delta and total translation, in logical surface units. */
export struct pan_event {
    gesture_phase phase = gesture_phase::begin;
    /** Where the pan is now, in logical surface units. A touchpad pan stays at the pointer. */
    point position;
    point delta;
    point translation;
    std::uint32_t fingers = 1;
};

/** A pinch gesture with position, motion, scale, and rotation. */
export struct pinch_event {
    gesture_phase phase = gesture_phase::begin;
    /** At the pointer, in logical surface units. */
    point position;
    point delta;
    /** The finger distance divided by its value at begin. Values above 1 indicate separation. */
    float scale = 1;
    /** Degrees clockwise since the last event. */
    float rotation = 0;
    std::uint32_t fingers = 2;
};

/** The stage of a drag as it enters, moves over, leaves, or drops onto a target. */
export enum class drop_phase {
    enter,
    move,
    leave,
    drop,
};

/**
    A drag offering local paths. `paths` is valid only during the callback.
    Hover paths can be empty for document portal transfers. Drop paths can differ while retaining the file names.
*/
export struct file_drop_event {
    drop_phase phase = drop_phase::enter;
    /** In logical surface units, with the origin at the top left. */
    point position;
    std::span<const std::filesystem::path> paths;
};

/** A set of actions, combined with `|`. Wayland has no link action. */
export enum class drop_action : std::uint8_t {
    none = 0,
    copy = 1,
    move = 2,
    link = 4,
};

/** Combines two sets of accepted drag actions. */
export constexpr drop_action operator|(drop_action a, drop_action b) {
    return static_cast<drop_action>(std::to_underlying(a) | std::to_underlying(b));
}

/** Keeps only drag actions present in both sets. */
export constexpr drop_action operator&(drop_action a, drop_action b) {
    return static_cast<drop_action>(std::to_underlying(a) & std::to_underlying(b));
}

/** How the application's own drag ended. */
export struct drag_result {
    /** The action the target took, or none. */
    drop_action action = drop_action::none;
    /**
        Whether the user released the drag, as opposed to cancelling it, as with Escape. A release
        where no target takes the drop has no action.
    */
    bool dropped = false;
};

/** Reads one offered type. The callback gets no data when the drag doesn't offer the type. */
export using drop_request = std::function<void(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data)>;

/** Data offered by a drag source at the pointer. The spans are valid only during the callback. */
export struct drop_event {
    drop_phase phase = drop_phase::enter;
    /** In logical surface units, with the origin at the top left. */
    point position;
    /** In the order the source offered them. */
    std::span<const std::string> mime_types{};
    /** Whether the drag offers files. Their paths follow file_drop_event's rules. */
    bool files = false;
    std::span<const std::filesystem::path> paths{};
    /** The actions the source allows. */
    drop_action actions = drop_action::copy;
    /** The action from the last answer and the held modifiers. At drop, the action to perform. */
    drop_action action = drop_action::none;
    /** Set only at drop, and callable only during the callback. */
    drop_request request{};
};

/**
    The actions a target takes at the pointer's position. The preferred one applies unless held
    modifiers choose another.
*/
export struct drop_answer {
    drop_action actions = drop_action::copy;
    drop_action preferred = drop_action::copy;
};

/**
    Shortcuts follow keyboard layout symbols. Shift is omitted when it selects a digit or punctuation
    symbol.
*/
export enum class key {
    unknown,
    backspace,
    del,
    enter,
    escape,
    tab,
    space,
    left,
    right,
    up,
    down,
    home,
    end,
    page_up,
    page_down,
    insert,
    menu,
    shift,
    control,
    alt,
    super,
    caps_lock,
    num_lock,
    scroll_lock,
    print_screen,
    pause,
    f1,
    f2,
    f3,
    f4,
    f5,
    f6,
    f7,
    f8,
    f9,
    f10,
    f11,
    f12,
    f13,
    f14,
    f15,
    f16,
    f17,
    f18,
    f19,
    f20,
    f21,
    f22,
    f23,
    f24,
    a,
    b,
    c,
    d,
    e,
    f,
    g,
    h,
    i,
    j,
    k,
    l,
    m,
    n,
    o,
    p,
    q,
    r,
    s,
    t,
    u,
    v,
    w,
    x,
    y,
    z,
    digit_0,
    digit_1,
    digit_2,
    digit_3,
    digit_4,
    digit_5,
    digit_6,
    digit_7,
    digit_8,
    digit_9,
    exclamation,
    quote,
    hash,
    dollar,
    percent,
    ampersand,
    apostrophe,
    paren_left,
    paren_right,
    asterisk,
    plus,
    comma,
    minus,
    period,
    slash,
    colon,
    semicolon,
    less,
    equal,
    greater,
    question,
    at,
    bracket_left,
    backslash,
    bracket_right,
    caret,
    underscore,
    grave,
    brace_left,
    bar,
    brace_right,
    tilde,
};

namespace detail {

constexpr std::string_view punctuation_characters = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";

}

/** Returns the ASCII digit or punctuation character represented by a key, if any. */
export std::optional<char> key_character(key value) {
    const auto index = std::to_underlying(value);

    if (value >= key::digit_0 && value <= key::digit_9) {
        return static_cast<char>('0' + (index - std::to_underlying(key::digit_0)));
    }

    if (value >= key::exclamation && value <= key::tilde) {
        return detail::punctuation_characters.at(index - std::to_underlying(key::exclamation));
    }

    return std::nullopt;
}

/** Finds the key for an ASCII digit or punctuation character, or returns `key::unknown`. */
export key key_for_character(char value) {
    if (value >= '0' && value <= '9') {
        return static_cast<key>(std::to_underlying(key::digit_0) + (value - '0'));
    }

    const auto found = detail::punctuation_characters.find(value);

    if (found == std::string_view::npos) {
        return key::unknown;
    }

    return static_cast<key>(std::to_underlying(key::exclamation) + found);
}

/**
    Physical keys follow KeyboardEvent.code so bindings can stay at the same location across keyboard
    layouts.
*/
export enum class physical_key {
    unidentified,
    backquote,
    backslash,
    bracket_left,
    bracket_right,
    comma,
    digit_0,
    digit_1,
    digit_2,
    digit_3,
    digit_4,
    digit_5,
    digit_6,
    digit_7,
    digit_8,
    digit_9,
    equal,
    intl_backslash,
    intl_ro,
    intl_yen,
    key_a,
    key_b,
    key_c,
    key_d,
    key_e,
    key_f,
    key_g,
    key_h,
    key_i,
    key_j,
    key_k,
    key_l,
    key_m,
    key_n,
    key_o,
    key_p,
    key_q,
    key_r,
    key_s,
    key_t,
    key_u,
    key_v,
    key_w,
    key_x,
    key_y,
    key_z,
    minus,
    period,
    quote,
    semicolon,
    slash,
    alt_left,
    alt_right,
    backspace,
    caps_lock,
    context_menu,
    control_left,
    control_right,
    enter,
    meta_left,
    meta_right,
    shift_left,
    shift_right,
    space,
    tab,
    convert,
    kana_mode,
    lang_1,
    lang_2,
    non_convert,
    del,
    end,
    home,
    insert,
    page_down,
    page_up,
    arrow_down,
    arrow_left,
    arrow_right,
    arrow_up,
    num_lock,
    numpad_0,
    numpad_1,
    numpad_2,
    numpad_3,
    numpad_4,
    numpad_5,
    numpad_6,
    numpad_7,
    numpad_8,
    numpad_9,
    numpad_add,
    numpad_comma,
    numpad_decimal,
    numpad_divide,
    numpad_enter,
    numpad_equal,
    numpad_multiply,
    numpad_subtract,
    escape,
    f1,
    f2,
    f3,
    f4,
    f5,
    f6,
    f7,
    f8,
    f9,
    f10,
    f11,
    f12,
    f13,
    f14,
    f15,
    f16,
    f17,
    f18,
    f19,
    f20,
    f21,
    f22,
    f23,
    f24,
    print_screen,
    scroll_lock,
    pause,
    audio_volume_down,
    audio_volume_mute,
    audio_volume_up,
    media_play_pause,
    media_stop,
    media_track_next,
    media_track_previous,
};

/** Distinguishes left and right modifiers and number pad keys from standard keys. */
export enum class key_location {
    standard,
    left,
    right,
    numpad,
};

/** Reports the location of a physical key. */
export key_location location_of(physical_key value) {
    switch (value) {
    case physical_key::alt_left:
    case physical_key::control_left:
    case physical_key::meta_left:
    case physical_key::shift_left:
        return key_location::left;
    case physical_key::alt_right:
    case physical_key::control_right:
    case physical_key::meta_right:
    case physical_key::shift_right:
        return key_location::right;
    default:
        break;
    }

    if (value >= physical_key::numpad_0 && value <= physical_key::numpad_subtract) {
        return key_location::numpad;
    }

    return key_location::standard;
}

/** Returns a display name for a physical key, independent of the active layout. */
export std::string_view physical_key_name(physical_key value) {
    const auto offset = [value](physical_key first) { return static_cast<std::size_t>(std::to_underlying(value) - std::to_underlying(first)); };

    if (value >= physical_key::key_a && value <= physical_key::key_z) {
        return std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZ").substr(offset(physical_key::key_a), 1);
    }

    if (value >= physical_key::digit_0 && value <= physical_key::digit_9) {
        return std::string_view("0123456789").substr(offset(physical_key::digit_0), 1);
    }

    if (value >= physical_key::numpad_0 && value <= physical_key::numpad_9) {
        static constexpr std::array<std::string_view, 10> digits{
            "Numpad 0", "Numpad 1", "Numpad 2", "Numpad 3", "Numpad 4", "Numpad 5", "Numpad 6", "Numpad 7", "Numpad 8", "Numpad 9"
        };
        return digits.at(offset(physical_key::numpad_0));
    }

    if (value >= physical_key::f1 && value <= physical_key::f24) {
        static constexpr std::array<std::string_view, 24> functions{
            "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
            "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24"
        };
        return functions.at(offset(physical_key::f1));
    }

    switch (value) {
    case physical_key::backquote:
        return "`";
    case physical_key::backslash:
    case physical_key::intl_backslash:
        return "\\";
    case physical_key::bracket_left:
        return "[";
    case physical_key::bracket_right:
        return "]";
    case physical_key::comma:
        return ",";
    case physical_key::equal:
        return "=";
    case physical_key::intl_ro:
        return "Ro";
    case physical_key::intl_yen:
        return "Yen";
    case physical_key::minus:
        return "-";
    case physical_key::period:
        return ".";
    case physical_key::quote:
        return "'";
    case physical_key::semicolon:
        return ";";
    case physical_key::slash:
        return "/";
    case physical_key::alt_left:
        return "Left Alt";
    case physical_key::alt_right:
        return "Right Alt";
    case physical_key::backspace:
        return "Backspace";
    case physical_key::caps_lock:
        return "Caps Lock";
    case physical_key::context_menu:
        return "Menu";
    case physical_key::control_left:
        return "Left Ctrl";
    case physical_key::control_right:
        return "Right Ctrl";
    case physical_key::enter:
        return "Enter";
    case physical_key::meta_left:
        return "Left Super";
    case physical_key::meta_right:
        return "Right Super";
    case physical_key::shift_left:
        return "Left Shift";
    case physical_key::shift_right:
        return "Right Shift";
    case physical_key::space:
        return "Space";
    case physical_key::tab:
        return "Tab";
    case physical_key::convert:
        return "Convert";
    case physical_key::kana_mode:
        return "Kana";
    case physical_key::lang_1:
        return "Lang 1";
    case physical_key::lang_2:
        return "Lang 2";
    case physical_key::non_convert:
        return "Non-Convert";
    case physical_key::del:
        return "Delete";
    case physical_key::end:
        return "End";
    case physical_key::home:
        return "Home";
    case physical_key::insert:
        return "Insert";
    case physical_key::page_down:
        return "Page Down";
    case physical_key::page_up:
        return "Page Up";
    case physical_key::arrow_down:
        return "Down";
    case physical_key::arrow_left:
        return "Left";
    case physical_key::arrow_right:
        return "Right";
    case physical_key::arrow_up:
        return "Up";
    case physical_key::num_lock:
        return "Num Lock";
    case physical_key::numpad_add:
        return "Numpad +";
    case physical_key::numpad_comma:
        return "Numpad ,";
    case physical_key::numpad_decimal:
        return "Numpad .";
    case physical_key::numpad_divide:
        return "Numpad /";
    case physical_key::numpad_enter:
        return "Numpad Enter";
    case physical_key::numpad_equal:
        return "Numpad =";
    case physical_key::numpad_multiply:
        return "Numpad *";
    case physical_key::numpad_subtract:
        return "Numpad -";
    case physical_key::escape:
        return "Escape";
    case physical_key::print_screen:
        return "Print Screen";
    case physical_key::scroll_lock:
        return "Scroll Lock";
    case physical_key::pause:
        return "Pause";
    case physical_key::audio_volume_down:
        return "Volume Down";
    case physical_key::audio_volume_mute:
        return "Mute";
    case physical_key::audio_volume_up:
        return "Volume Up";
    case physical_key::media_play_pause:
        return "Play/Pause";
    case physical_key::media_stop:
        return "Stop";
    case physical_key::media_track_next:
        return "Next Track";
    case physical_key::media_track_previous:
        return "Previous Track";
    default:
        return "";
    }
}

namespace detail {

// The installed native layout is used only on the UI thread.
export class keyboard_layout {
public:
    virtual std::string label(physical_key value) const = 0;

protected:
    ~keyboard_layout() = default;
};

export const keyboard_layout*& active_keyboard_layout() {
    static const keyboard_layout* current = nullptr;
    return current;
}

}

/** Returns the label of a physical key on the current layout, falling back to its standard name. */
export std::string key_label(physical_key value) {
    const bool types = value >= physical_key::backquote && value <= physical_key::slash;

    if (const auto* layout = detail::active_keyboard_layout(); layout && types) {
        if (auto text = layout->label(value); !text.empty()) {
            return text;
        }
    }

    return std::string(physical_key_name(value));
}

/** Distinguishes an initial press, a repeated press, and a release. */
export enum class key_event_type {
    press,
    repeat,
    release,
};

/** A key event with a layout-dependent symbol, a physical key code, and any generated text. */
export struct key_event {
    key_event_type type = key_event_type::press;
    aqr::key key = key::unknown;
    key_modifiers modifiers{};
    /** UTF-8 input text, including compose results. Control characters produce empty text. */
    std::string text{};
    physical_key code = physical_key::unidentified;
    /** The platform's own code for the key: the evdev code on Linux. 0 if unknown. */
    std::uint32_t native_code = 0;
    key_location location = key_location::standard;
};

/** The editing context sent by a text widget to the input method. */
export struct text_input_state {
    /** Document text excludes preedit text. */
    std::string surrounding_text{};
    /** Document UTF-8 byte offsets within the surrounding text range. Unequal offsets select text. */
    std::size_t cursor = 0;
    std::size_t anchor = 0;
    /** The caret in logical window coordinates, so that the input method can place its window beside it. */
    rect caret{};
    /** Increment the count to reset input method composition after a local commit. */
    std::size_t resets = 0;
    /** The document's UTF-8 byte offset at the start of surrounding_text. */
    std::size_t context_offset = 0;
    /** Password input does not share surrounding text with input methods. */
    bool password = false;

    /** Returns the cursor byte offset relative to the start of `surrounding_text`. */
    std::size_t cursor_in_context() const { return offset_in_context(cursor); }
    /** Returns the selection anchor byte offset relative to the start of `surrounding_text`. */
    std::size_t anchor_in_context() const { return offset_in_context(anchor); }

private:
    std::size_t offset_in_context(std::size_t offset) const {
        detail::require(offset >= context_offset && offset - context_offset <= surrounding_text.size(), "A text offset must be inside the context");
        return offset - context_offset;
    }
};

/** Compares the document context, selection, caret geometry, and input method flags. */
export bool operator==(const text_input_state& left, const text_input_state& right) {
    return left.surrounding_text == right.surrounding_text && left.cursor == right.cursor && left.anchor == right.anchor &&
           left.caret.x == right.caret.x && left.caret.y == right.caret.y && left.caret.width == right.caret.width &&
           left.caret.height == right.caret.height && left.resets == right.resets && left.context_offset == right.context_offset &&
           left.password == right.password;
}

/**
    The editor applies a document edit or deletion, then commits text at the resulting selection
    and updates preedit. In password fields, only the commit and preedit apply.
*/
export struct text_input_event {
    /**
        A half-open range of document UTF-8 byte offsets to remove, which need not touch the cursor.
        When present, it replaces delete_before and delete_after.
    */
    std::optional<std::pair<std::size_t, std::size_t>> delete_range{};
    /** UTF-8 bytes to remove before and after the document cursor. */
    std::size_t delete_before = 0;
    std::size_t delete_after = 0;
    std::string commit{};
    std::string preedit{};
    /** The cursor's start and end in the preedit text, in bytes. Empty hides the cursor. */
    std::optional<std::pair<std::size_t, std::size_t>> preedit_cursor{};

    /** Takes precedence over the deletion fields. Selection offsets refer to the text after replacement. */
    struct document_edit {
        std::pair<std::size_t, std::size_t> range;
        std::string text;
        std::pair<std::size_t, std::size_t> selection;
    };

    std::optional<document_edit> edit{};
};

/** The pointer appearance requested by a window or widget. */
export enum class cursor_shape {
    arrow,
    text,
    pointer,
    resize_top,
    resize_bottom,
    resize_left,
    resize_right,
    resize_top_left,
    resize_top_right,
    resize_bottom_left,
    resize_bottom_right,
    resize_column,
    resize_row,
    /** Something that moves in any direction. */
    move,
    /** Something that can be grabbed and dragged. */
    grab,
    /** Something being dragged. */
    grabbing,
    hidden,
};
}
