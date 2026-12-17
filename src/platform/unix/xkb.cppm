module;

#include "input_event_codes.h"

#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

module aqr.platform:xkb;

import std;
import aqr.core;
import :input;

namespace aqr::detail {

physical_key physical_key_from_evdev(std::uint32_t code);

// XKB keycode sets share names such as AC01 even on servers without evdev numbering.
std::uint32_t evdev_code_from_xkb_name(std::string_view name);

key translate_key(xkb_keysym_t symbol);

xkb_compose_table* load_compose_table(xkb_context* context);

key_modifiers xkb_modifiers(xkb_state* state);

key_locks xkb_locks(xkb_state* state);

std::string xkb_key_label(xkb_keymap* keymap, xkb_state* state, xkb_keycode_t keycode);

key_event xkb_key_event(
    xkb_keymap* keymap, xkb_state* state, xkb_compose_state* compose, xkb_keycode_t keycode, key_event_type type, physical_key place,
    std::uint32_t native_code
);

physical_key physical_key_from_evdev(std::uint32_t code) {
    constexpr std::array letters{KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z};
    constexpr std::array digits{KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
    constexpr std::array keypad{KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9};
    constexpr std::array functions{KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12, KEY_F13, KEY_F14, KEY_F15, KEY_F16, KEY_F17, KEY_F18, KEY_F19, KEY_F20, KEY_F21, KEY_F22, KEY_F23, KEY_F24};
    const auto in = [code](const auto& codes, physical_key first) -> std::optional<physical_key> {
        const auto found = std::ranges::find(codes, static_cast<int>(code));

        if (found == codes.end()) {
            return std::nullopt;
        }

        return static_cast<physical_key>(std::to_underlying(first) + (found - codes.begin()));
    };

    if (const auto found = in(letters, physical_key::key_a)) {
        return *found;
    }

    if (const auto found = in(digits, physical_key::digit_0)) {
        return *found;
    }

    if (const auto found = in(keypad, physical_key::numpad_0)) {
        return *found;
    }

    if (const auto found = in(functions, physical_key::f1)) {
        return *found;
    }

    switch (code) {
    case KEY_GRAVE:
        return physical_key::backquote;
    case KEY_BACKSLASH:
        return physical_key::backslash;
    case KEY_LEFTBRACE:
        return physical_key::bracket_left;
    case KEY_RIGHTBRACE:
        return physical_key::bracket_right;
    case KEY_COMMA:
        return physical_key::comma;
    case KEY_EQUAL:
        return physical_key::equal;
    case KEY_102ND:
        return physical_key::intl_backslash;
    case KEY_RO:
        return physical_key::intl_ro;
    case KEY_YEN:
        return physical_key::intl_yen;
    case KEY_MINUS:
        return physical_key::minus;
    case KEY_DOT:
        return physical_key::period;
    case KEY_APOSTROPHE:
        return physical_key::quote;
    case KEY_SEMICOLON:
        return physical_key::semicolon;
    case KEY_SLASH:
        return physical_key::slash;
    case KEY_LEFTALT:
        return physical_key::alt_left;
    case KEY_RIGHTALT:
        return physical_key::alt_right;
    case KEY_BACKSPACE:
        return physical_key::backspace;
    case KEY_CAPSLOCK:
        return physical_key::caps_lock;
    case KEY_COMPOSE:
        return physical_key::context_menu;
    case KEY_LEFTCTRL:
        return physical_key::control_left;
    case KEY_RIGHTCTRL:
        return physical_key::control_right;
    case KEY_ENTER:
        return physical_key::enter;
    case KEY_LEFTMETA:
        return physical_key::meta_left;
    case KEY_RIGHTMETA:
        return physical_key::meta_right;
    case KEY_LEFTSHIFT:
        return physical_key::shift_left;
    case KEY_RIGHTSHIFT:
        return physical_key::shift_right;
    case KEY_SPACE:
        return physical_key::space;
    case KEY_TAB:
        return physical_key::tab;
    case KEY_HENKAN:
        return physical_key::convert;
    case KEY_KATAKANAHIRAGANA:
        return physical_key::kana_mode;
    case KEY_HANGEUL:
        return physical_key::lang_1;
    case KEY_HANJA:
        return physical_key::lang_2;
    case KEY_MUHENKAN:
        return physical_key::non_convert;
    case KEY_DELETE:
        return physical_key::del;
    case KEY_END:
        return physical_key::end;
    case KEY_HOME:
        return physical_key::home;
    case KEY_INSERT:
        return physical_key::insert;
    case KEY_PAGEDOWN:
        return physical_key::page_down;
    case KEY_PAGEUP:
        return physical_key::page_up;
    case KEY_DOWN:
        return physical_key::arrow_down;
    case KEY_LEFT:
        return physical_key::arrow_left;
    case KEY_RIGHT:
        return physical_key::arrow_right;
    case KEY_UP:
        return physical_key::arrow_up;
    case KEY_NUMLOCK:
        return physical_key::num_lock;
    case KEY_KPPLUS:
        return physical_key::numpad_add;
    case KEY_KPCOMMA:
    case KEY_KPJPCOMMA:
        return physical_key::numpad_comma;
    case KEY_KPDOT:
        return physical_key::numpad_decimal;
    case KEY_KPSLASH:
        return physical_key::numpad_divide;
    case KEY_KPENTER:
        return physical_key::numpad_enter;
    case KEY_KPEQUAL:
        return physical_key::numpad_equal;
    case KEY_KPASTERISK:
        return physical_key::numpad_multiply;
    case KEY_KPMINUS:
        return physical_key::numpad_subtract;
    case KEY_ESC:
        return physical_key::escape;
    case KEY_SYSRQ:
        return physical_key::print_screen;
    case KEY_SCROLLLOCK:
        return physical_key::scroll_lock;
    case KEY_PAUSE:
        return physical_key::pause;
    case KEY_VOLUMEDOWN:
        return physical_key::audio_volume_down;
    case KEY_MUTE:
        return physical_key::audio_volume_mute;
    case KEY_VOLUMEUP:
        return physical_key::audio_volume_up;
    case KEY_PLAYPAUSE:
        return physical_key::media_play_pause;
    case KEY_STOPCD:
        return physical_key::media_stop;
    case KEY_NEXTSONG:
        return physical_key::media_track_next;
    case KEY_PREVIOUSSONG:
        return physical_key::media_track_previous;
    default:
        return physical_key::unidentified;
    }
}

std::uint32_t evdev_code_from_xkb_name(std::string_view name) {
    struct named_key {
        std::string_view name;
        std::uint32_t code;
    };

    // From xkeyboard-config's evdev keycodes, for the keys that physical_key_from_evdev knows.
    static constexpr std::array<named_key, 134> keys{{{"TLDE", KEY_GRAVE}, {"AE01", KEY_1}, {"AE02", KEY_2}, {"AE03", KEY_3}, {"AE04", KEY_4}, {"AE05", KEY_5}, {"AE06", KEY_6}, {"AE07", KEY_7}, {"AE08", KEY_8}, {"AE09", KEY_9}, {"AE10", KEY_0}, {"AE11", KEY_MINUS}, {"AE12", KEY_EQUAL}, {"BKSP", KEY_BACKSPACE}, {"TAB", KEY_TAB}, {"AD01", KEY_Q}, {"AD02", KEY_W}, {"AD03", KEY_E}, {"AD04", KEY_R}, {"AD05", KEY_T}, {"AD06", KEY_Y}, {"AD07", KEY_U}, {"AD08", KEY_I}, {"AD09", KEY_O}, {"AD10", KEY_P}, {"AD11", KEY_LEFTBRACE}, {"AD12", KEY_RIGHTBRACE}, {"BKSL", KEY_BACKSLASH}, {"RTRN", KEY_ENTER}, {"CAPS", KEY_CAPSLOCK}, {"AC01", KEY_A}, {"AC02", KEY_S}, {"AC03", KEY_D}, {"AC04", KEY_F}, {"AC05", KEY_G}, {"AC06", KEY_H}, {"AC07", KEY_J}, {"AC08", KEY_K}, {"AC09", KEY_L}, {"AC10", KEY_SEMICOLON}, {"AC11", KEY_APOSTROPHE}, {"LFSH", KEY_LEFTSHIFT}, {"LSGT", KEY_102ND}, {"AB01", KEY_Z}, {"AB02", KEY_X}, {"AB03", KEY_C}, {"AB04", KEY_V}, {"AB05", KEY_B}, {"AB06", KEY_N}, {"AB07", KEY_M}, {"AB08", KEY_COMMA}, {"AB09", KEY_DOT}, {"AB10", KEY_SLASH}, {"RTSH", KEY_RIGHTSHIFT}, {"LCTL", KEY_LEFTCTRL}, {"LWIN", KEY_LEFTMETA}, {"LALT", KEY_LEFTALT}, {"SPCE", KEY_SPACE}, {"RALT", KEY_RIGHTALT}, {"RWIN", KEY_RIGHTMETA}, {"COMP", KEY_COMPOSE}, {"RCTL", KEY_RIGHTCTRL}, {"ESC", KEY_ESC}, {"FK01", KEY_F1}, {"FK02", KEY_F2}, {"FK03", KEY_F3}, {"FK04", KEY_F4}, {"FK05", KEY_F5}, {"FK06", KEY_F6}, {"FK07", KEY_F7}, {"FK08", KEY_F8}, {"FK09", KEY_F9}, {"FK10", KEY_F10}, {"FK11", KEY_F11}, {"FK12", KEY_F12}, {"PRSC", KEY_SYSRQ}, {"SCLK", KEY_SCROLLLOCK}, {"PAUS", KEY_PAUSE}, {"INS", KEY_INSERT}, {"HOME", KEY_HOME}, {"PGUP", KEY_PAGEUP}, {"DELE", KEY_DELETE}, {"END", KEY_END}, {"PGDN", KEY_PAGEDOWN}, {"UP", KEY_UP}, {"LEFT", KEY_LEFT}, {"DOWN", KEY_DOWN}, {"RGHT", KEY_RIGHT}, {"NMLK", KEY_NUMLOCK}, {"KPDV", KEY_KPSLASH}, {"KPMU", KEY_KPASTERISK}, {"KPSU", KEY_KPMINUS}, {"KP7", KEY_KP7}, {"KP8", KEY_KP8}, {"KP9", KEY_KP9}, {"KPAD", KEY_KPPLUS}, {"KP4", KEY_KP4}, {"KP5", KEY_KP5}, {"KP6", KEY_KP6}, {"KP1", KEY_KP1}, {"KP2", KEY_KP2}, {"KP3", KEY_KP3}, {"KPEN", KEY_KPENTER}, {"KP0", KEY_KP0}, {"KPDL", KEY_KPDOT}, {"KPEQ", KEY_KPEQUAL}, {"FK13", KEY_F13}, {"FK14", KEY_F14}, {"FK15", KEY_F15}, {"FK16", KEY_F16}, {"FK17", KEY_F17}, {"FK18", KEY_F18}, {"FK19", KEY_F19}, {"FK20", KEY_F20}, {"FK21", KEY_F21}, {"FK22", KEY_F22}, {"FK23", KEY_F23}, {"FK24", KEY_F24}, {"HKTG", KEY_KATAKANAHIRAGANA}, {"AB11", KEY_RO}, {"HENK", KEY_HENKAN}, {"MUHE", KEY_MUHENKAN}, {"AE13", KEY_YEN}, {"JPCM", KEY_KPJPCOMMA}, {"HNGL", KEY_HANGEUL}, {"HJCV", KEY_HANJA}, {"MUTE", KEY_MUTE}, {"VOL-", KEY_VOLUMEDOWN}, {"VOL+", KEY_VOLUMEUP}, {"I129", KEY_KPCOMMA}, {"I171", KEY_NEXTSONG}, {"I172", KEY_PLAYPAUSE}, {"I173", KEY_PREVIOUSSONG}, {"I174", KEY_STOPCD}}};
    const auto found = std::ranges::find(keys, name, &named_key::name);
    return found != keys.end() ? found->code : 0;
}

key translate_key(xkb_keysym_t symbol) {
    switch (symbol) {
    case XKB_KEY_Shift_L:
    case XKB_KEY_Shift_R:
        return key::shift;
    case XKB_KEY_Control_L:
    case XKB_KEY_Control_R:
        return key::control;
    case XKB_KEY_Alt_L:
    case XKB_KEY_Alt_R:
    case XKB_KEY_Meta_L:
    case XKB_KEY_Meta_R:
        return key::alt;
    case XKB_KEY_Super_L:
    case XKB_KEY_Super_R:
        return key::super;
    case XKB_KEY_Caps_Lock:
        return key::caps_lock;
    case XKB_KEY_Num_Lock:
        return key::num_lock;
    case XKB_KEY_Scroll_Lock:
        return key::scroll_lock;
    case XKB_KEY_Print:
        return key::print_screen;
    case XKB_KEY_Pause:
        return key::pause;
    case XKB_KEY_BackSpace:
        return key::backspace;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete:
        return key::del;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        return key::enter;
    case XKB_KEY_Escape:
        return key::escape;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
        return key::tab;
    case XKB_KEY_space:
        return key::space;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left:
        return key::left;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right:
        return key::right;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
        return key::up;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
        return key::down;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home:
        return key::home;
    case XKB_KEY_End:
    case XKB_KEY_KP_End:
        return key::end;
    case XKB_KEY_Page_Up:
    case XKB_KEY_KP_Page_Up:
        return key::page_up;
    case XKB_KEY_Page_Down:
    case XKB_KEY_KP_Page_Down:
        return key::page_down;
    case XKB_KEY_Insert:
    case XKB_KEY_KP_Insert:
        return key::insert;
    case XKB_KEY_Menu:
        return key::menu;
    case XKB_KEY_KP_Add:
        return key::plus;
    case XKB_KEY_KP_Subtract:
        return key::minus;
    case XKB_KEY_KP_Multiply:
        return key::asterisk;
    case XKB_KEY_KP_Divide:
        return key::slash;
    case XKB_KEY_KP_Decimal:
        return key::period;
    case XKB_KEY_KP_Equal:
        return key::equal;
    default:
        break;
    }

    if (symbol >= XKB_KEY_KP_0 && symbol <= XKB_KEY_KP_9) {
        return static_cast<key>(std::to_underlying(key::digit_0) + (symbol - XKB_KEY_KP_0));
    }

    if (symbol >= XKB_KEY_exclam && symbol <= XKB_KEY_asciitilde && (symbol < XKB_KEY_A || symbol > XKB_KEY_Z) &&
        (symbol < XKB_KEY_a || symbol > XKB_KEY_z)) {
        return key_for_character(static_cast<char>(symbol));
    }

    if (symbol >= XKB_KEY_F1 && symbol <= XKB_KEY_F24) {
        return static_cast<key>(std::to_underlying(key::f1) + (symbol - XKB_KEY_F1));
    }

    if (symbol >= XKB_KEY_a && symbol <= XKB_KEY_z) {
        return static_cast<key>(std::to_underlying(key::a) + (symbol - XKB_KEY_a));
    }

    if (symbol >= XKB_KEY_A && symbol <= XKB_KEY_Z) {
        return static_cast<key>(std::to_underlying(key::a) + (symbol - XKB_KEY_A));
    }

    return key::unknown;
}

// xkbcommon can emit control characters for shortcuts such as Ctrl+A.
std::string typed_text(std::string text) {
    if (text.size() == 1 && (static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7f)) {
        return {};
    }

    return text;
}

xkb_compose_table* load_compose_table(xkb_context* context) {
    const char* locale = "C";

    for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const char* value = std::getenv(name);

        if (value && *value) {
            locale = value;
            break;
        }
    }

    return xkb_compose_table_new_from_locale(context, locale, XKB_COMPOSE_COMPILE_NO_FLAGS);
}

key_modifiers xkb_modifiers(xkb_state* state) {
    if (!state) {
        return {};
    }

    const auto active = [&](const char* name) { return xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0; };
    return {
        .shift = active(XKB_MOD_NAME_SHIFT),
        .control = active(XKB_MOD_NAME_CTRL),
        .alt = active(XKB_MOD_NAME_MOD1),
        .super = active(XKB_MOD_NAME_MOD4),
    };
}

key_locks xkb_locks(xkb_state* state) {
    if (!state) {
        return {};
    }

    // The keymap's indicators know which modifier each lock sets, which varies between keymaps.
    const auto lit = [&](const char* name) { return xkb_state_led_name_is_active(state, name) > 0; };
    return {
        .caps_lock = lit(XKB_LED_NAME_CAPS),
        .num_lock = lit(XKB_LED_NAME_NUM),
        .scroll_lock = lit(XKB_LED_NAME_SCROLL),
    };
}

std::string xkb_key_label(xkb_keymap* keymap, xkb_state* state, xkb_keycode_t keycode) {
    const xkb_layout_index_t layout = xkb_state_key_get_layout(state, keycode);

    if (layout == XKB_LAYOUT_INVALID) {
        return {};
    }

    const xkb_keysym_t* symbols = nullptr;

    if (xkb_keymap_key_get_syms_by_level(keymap, keycode, layout, 0, &symbols) != 1) {
        return {};
    }

    const xkb_keysym_t upper = xkb_keysym_to_upper(symbols[0]);
    const std::uint32_t character = xkb_keysym_to_utf32(upper);

    if (character <= 0x20 || character == 0x7f) {
        return {};
    }

    std::array<char, 8> text{};
    const int length = xkb_keysym_to_utf8(upper, text.data(), text.size());
    return length > 1 ? std::string(text.data(), static_cast<std::size_t>(length - 1)) : std::string();
}

key_event xkb_key_event(
    xkb_keymap* keymap, xkb_state* state, xkb_compose_state* compose, xkb_keycode_t keycode, key_event_type type, physical_key place,
    std::uint32_t native_code
) {
    const xkb_keysym_t symbol = xkb_state_key_get_one_sym(state, keycode);
    key_event event{
        .type = type,
        .key = translate_key(symbol),
        .modifiers = xkb_modifiers(state),
        .text = {},
        .code = place,
        .native_code = native_code,
        .location = location_of(place),
    };

    // xkbcommon marks Shift as consumed when Shift selects a symbol such as plus.
    if (key_character(event.key) && xkb_state_mod_index_is_consumed(state, keycode, xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_SHIFT)) > 0) {
        event.modifiers.shift = false;
    }

    if (type == key_event_type::release) {
        return event;
    }

    if (compose && xkb_compose_state_feed(compose, symbol) == XKB_COMPOSE_FEED_ACCEPTED) {
        switch (xkb_compose_state_get_status(compose)) {
        case XKB_COMPOSE_COMPOSING:
        case XKB_COMPOSE_CANCELLED:
            return event;
        case XKB_COMPOSE_COMPOSED: {
            std::string text(static_cast<std::size_t>(xkb_compose_state_get_utf8(compose, nullptr, 0)), '\0');
            xkb_compose_state_get_utf8(compose, text.data(), text.size() + 1);
            xkb_compose_state_reset(compose);
            event.text = typed_text(std::move(text));
            return event;
        }
        case XKB_COMPOSE_NOTHING:
            break;
        }
    }

    std::string text(static_cast<std::size_t>(xkb_state_key_get_utf8(state, keycode, nullptr, 0)), '\0');
    xkb_state_key_get_utf8(state, keycode, text.data(), text.size() + 1);
    event.text = typed_text(std::move(text));
    return event;
}

}
