module;

#include "xkb_protocol.h"
#include <xcb/xcb.h>
#include <xcb/xcb_cursor.h>
#include <xcb/xinput.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon-x11.h>
#include <xkbcommon/xkbcommon.h>

module aqr.platform;

import std;
import :x11;
import :xkb;

namespace aqr::detail {

namespace {

// One wheel notch, in logical units, as Wayland compositors report it.
constexpr float wheel_notch = 15;

double fixed1616(std::int32_t value) {
    return static_cast<double>(value) / 65536.0;
}

double fixed3232(const xcb_input_fp3232_t& value) {
    return static_cast<double>(value.integral) + static_cast<double>(value.frac) / 4294967296.0;
}

mouse_button button_of(std::uint32_t button) {
    switch (button) {
    case 1:
        return mouse_button::left;
    case 2:
        return mouse_button::middle;
    case 3:
        return mouse_button::right;
    case 8:
        return mouse_button::back;
    case 9:
        return mouse_button::forward;
    default:
        return mouse_button::other;
    }
}

std::optional<point> wheel_step(std::uint32_t button) {
    switch (button) {
    case 4:
        return point{0, -wheel_notch};
    case 5:
        return point{0, wheel_notch};
    case 6:
        return point{-wheel_notch, 0};
    case 7:
        return point{wheel_notch, 0};
    default:
        return std::nullopt;
    }
}

struct x11_cursor_name {
    const char* legacy;
    const char* standard;
};

x11_cursor_name cursor_name(cursor_shape shape) {
    switch (shape) {
    case cursor_shape::text:
        return {"xterm", "text"};
    case cursor_shape::pointer:
        return {"hand2", "pointer"};
    case cursor_shape::resize_top:
        return {"top_side", "n-resize"};
    case cursor_shape::resize_bottom:
        return {"bottom_side", "s-resize"};
    case cursor_shape::resize_left:
        return {"left_side", "w-resize"};
    case cursor_shape::resize_right:
        return {"right_side", "e-resize"};
    case cursor_shape::resize_top_left:
        return {"top_left_corner", "nw-resize"};
    case cursor_shape::resize_top_right:
        return {"top_right_corner", "ne-resize"};
    case cursor_shape::resize_bottom_left:
        return {"bottom_left_corner", "sw-resize"};
    case cursor_shape::resize_bottom_right:
        return {"bottom_right_corner", "se-resize"};
    case cursor_shape::resize_column:
        return {"sb_h_double_arrow", "col-resize"};
    case cursor_shape::resize_row:
        return {"sb_v_double_arrow", "row-resize"};
    case cursor_shape::move:
        return {"fleur", "move"};
    case cursor_shape::grab:
        return {"hand1", "grab"};
    case cursor_shape::grabbing:
        return {"fleur", "grabbing"};
    case cursor_shape::arrow:
    case cursor_shape::hidden:
        break;
    }

    return {"left_ptr", "default"};
}

}

std::string x11_layout::label(physical_key value) const {
    if (!display || !display->keymap || !display->key_state || value == physical_key::unidentified) {
        return {};
    }

    for (xkb_keycode_t keycode = xkb_keymap_min_keycode(display->keymap); keycode <= xkb_keymap_max_keycode(display->keymap); ++keycode) {
        const char* name = xkb_keymap_key_get_name(display->keymap, keycode);

        if (name && physical_key_from_evdev(evdev_code_from_xkb_name(name)) == value) {
            return xkb_key_label(display->keymap, display->key_state, keycode);
        }
    }

    return {};
}

std::expected<void, std::string> x11_display::start_keyboard() {
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint8_t first_event = 0;
    std::uint8_t first_error = 0;

    if (!xkb_x11_setup_xkb_extension(
            connection, XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION, XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS, &major, &minor, &first_event,
            &first_error
        )) {
        return std::unexpected("The X server has no usable XKB extension");
    }

    xkb.present = true;
    xkb.first_event = first_event;
    keyboard_device = xkb_x11_get_core_keyboard_device_id(connection);

    if (keyboard_device < 0) {
        return std::unexpected("The X server has no core keyboard");
    }

    reload_keymap();

    if (!keymap) {
        return std::unexpected("Can't read the X server's keymap");
    }

    constexpr std::uint16_t events = XCB_XKB_EVENT_TYPE_NEW_KEYBOARD_NOTIFY | XCB_XKB_EVENT_TYPE_MAP_NOTIFY | XCB_XKB_EVENT_TYPE_STATE_NOTIFY;
    constexpr std::uint16_t map_parts = XCB_XKB_MAP_PART_KEY_TYPES | XCB_XKB_MAP_PART_KEY_SYMS | XCB_XKB_MAP_PART_MODIFIER_MAP |
                                        XCB_XKB_MAP_PART_EXPLICIT_COMPONENTS | XCB_XKB_MAP_PART_KEY_ACTIONS | XCB_XKB_MAP_PART_VIRTUAL_MODS |
                                        XCB_XKB_MAP_PART_VIRTUAL_MOD_MAP;
    constexpr std::uint16_t state_parts = XCB_XKB_STATE_PART_MODIFIER_BASE | XCB_XKB_STATE_PART_MODIFIER_LATCH | XCB_XKB_STATE_PART_MODIFIER_LOCK |
                                          XCB_XKB_STATE_PART_GROUP_BASE | XCB_XKB_STATE_PART_GROUP_LATCH | XCB_XKB_STATE_PART_GROUP_LOCK;
    xcb_xkb_select_events_details_t details{};
    details.affectNewKeyboard = XCB_XKB_NKN_DETAIL_KEYCODES;
    details.newKeyboardDetails = XCB_XKB_NKN_DETAIL_KEYCODES;
    details.affectState = state_parts;
    details.stateDetails = state_parts;
    xcb_xkb_select_events_aux(connection, static_cast<xcb_xkb_device_spec_t>(keyboard_device), events, 0, 0, map_parts, map_parts, &details);

    const auto repeat = xcb_xkb_per_client_flags(
        connection, static_cast<xcb_xkb_device_spec_t>(keyboard_device), XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT,
        XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT, 0, 0, 0
    );

    if (auto* reply = xcb_xkb_per_client_flags_reply(connection, repeat, nullptr)) {
        detectable_repeat = (reply->value & XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT) != 0;
        std::free(reply);
    }

    return {};
}

void x11_display::reload_keymap() {
    xkb_keymap* loaded = xkb_x11_keymap_new_from_device(keyboard_context, connection, keyboard_device, XKB_KEYMAP_COMPILE_NO_FLAGS);

    if (!loaded) {
        return;
    }

    xkb_state* state = xkb_x11_state_new_from_device(loaded, connection, keyboard_device);

    if (!state) {
        xkb_keymap_unref(loaded);
        return;
    }

    if (key_state) {
        xkb_state_unref(key_state);
    }

    if (keymap) {
        xkb_keymap_unref(keymap);
    }

    keymap = loaded;
    key_state = state;
    held_keys.clear();
    update_key_locks();
    active_keyboard_layout() = &layout;

    if (!compose_table) {
        compose_table = load_compose_table(keyboard_context);
    }

    if (compose_table && !compose_state) {
        compose_state = xkb_compose_state_new(compose_table, XKB_COMPOSE_STATE_NO_FLAGS);
    }
}

void x11_display::handle_xkb(xcb_generic_event_t* event) {
    struct xkb_any {
        std::uint8_t response_type;
        std::uint8_t xkb_type;
        std::uint16_t sequence;
        xcb_timestamp_t time;
        std::uint8_t device;
    };
    const auto& any = *reinterpret_cast<const xkb_any*>(event);

    if (any.device != keyboard_device) {
        return;
    }

    switch (any.xkb_type) {
    case XCB_XKB_NEW_KEYBOARD_NOTIFY: {
        const auto& notify = *reinterpret_cast<const xcb_xkb_new_keyboard_notify_event_t*>(event);

        if ((notify.changed & XCB_XKB_NKN_DETAIL_KEYCODES) != 0) {
            reload_keymap();
        }

        break;
    }
    case XCB_XKB_MAP_NOTIFY:
        reload_keymap();
        break;
    case XCB_XKB_STATE_NOTIFY: {
        const auto& state = *reinterpret_cast<const xcb_xkb_state_notify_event_t*>(event);

        if (key_state) {
            xkb_state_update_mask(
                key_state, state.baseMods, state.latchedMods, state.lockedMods, static_cast<xkb_layout_index_t>(state.baseGroup),
                static_cast<xkb_layout_index_t>(state.latchedGroup), state.lockedGroup
            );
            update_key_locks();
        }

        break;
    }
    default:
        break;
    }
}

void x11_display::update_key_locks() {
    if (const auto current = xkb_locks(key_state); current != locks) {
        locks = current;

        if (on_key_locks) {
            invoke_callback(on_key_locks);
        }
    }
}

key_modifiers x11_display::xkb_modifiers_now() const {
    return xkb_modifiers(key_state);
}

key_event x11_display::make_key_event(xcb_keycode_t keycode, key_event_type type, bool compose) {
    const char* name = xkb_keymap_key_get_name(keymap, keycode);
    const std::uint32_t native = name ? evdev_code_from_xkb_name(name) : 0;
    const physical_key place = native ? physical_key_from_evdev(native) : physical_key::unidentified;
    return xkb_key_event(keymap, key_state, compose ? compose_state : nullptr, keycode, type, place, native);
}

void x11_display::handle_key(const xcb_key_press_event_t& event) {
    update_time(event.time);

    if (!keymap || !key_state) {
        return;
    }

    const bool pressed = (event.response_type & 0x7f) == XCB_KEY_PRESS;
    key_event_type type = key_event_type::release;

    if (pressed) {
        user_time = event.time;
        type = held_keys.insert(event.detail).second ? key_event_type::press : key_event_type::repeat;

        if (focused_window) {
            set_cardinals(focused_window->window, atom(x11_atom::net_wm_user_time), std::span(&user_time, 1));
        }
    } else {
        // Without detectable repeat, a repeat comes as a release and a press with the same time.
        if (!detectable_repeat) {
            collect();

            if (!queued.empty() && (queued.front()->response_type & 0x7f) == XCB_KEY_PRESS) {
                const auto& next = *reinterpret_cast<const xcb_key_press_event_t*>(queued.front());

                if (next.detail == event.detail && next.time == event.time) {
                    return;
                }
            }
        }

        held_keys.erase(event.detail);
    }

    if (drag_source) {
        drag_key(make_key_event(event.detail, type, false));
        return;
    }

    x11_surface* target = keyboard_target;

    if (!target) {
        return;
    }

    const bool composing = target->text_input && input_method && (!target->text_input->password || input_method->handles_password());

    if (composing) {
        const std::uint64_t serial = ++key_serial;
        const key_event translated = make_key_event(event.detail, type, false);

        if (input_method->process_key(event, serial)) {
            if (input_method->answers_keys()) {
                keys_waiting.push_back({.serial = serial, .target = target->window, .event = translated});
            }

            return;
        }
    }

    const key_event translated = make_key_event(event.detail, type, true);

    if (!keys_waiting.empty()) {
        keys_waiting.push_back({.serial = ++key_serial, .target = target->window, .event = translated, .answered = true, .used = false});
        flush_keys();
        return;
    }

    deliver_key(target->window, translated);
}

void x11_display::key_answered(std::uint64_t serial, bool used) {
    const auto found = std::ranges::find(keys_waiting, serial, &key_waiting::serial);

    if (found == keys_waiting.end()) {
        return;
    }

    found->answered = true;
    found->used = used;
    flush_keys();
}

void x11_display::flush_keys() {
    while (!keys_waiting.empty() && keys_waiting.front().answered) {
        const auto waiting = std::move(keys_waiting.front());
        keys_waiting.pop_front();

        if (!waiting.used) {
            deliver_key(waiting.target, waiting.event);
        }
    }
}

void x11_display::deliver_key(xcb_window_t target, const key_event& event) {
    if (auto* surface = find(target)) {
        surface->send(event);
    }
}

void x11_display::handle_focus(const xcb_focus_in_event_t& event, bool focused) {
    // Keyboard grabs move focus to the popup that holds the grab.
    if (event.mode == XCB_NOTIFY_MODE_GRAB || event.mode == XCB_NOTIFY_MODE_UNGRAB) {
        return;
    }

    if (event.detail == XCB_NOTIFY_DETAIL_POINTER || event.detail == XCB_NOTIFY_DETAIL_POINTER_ROOT || event.detail == XCB_NOTIFY_DETAIL_NONE) {
        return;
    }

    auto* window = find(event.event);

    if (!window || window->popup()) {
        return;
    }

    // Focus that moves into a child window stays with the window.
    if (!focused && event.detail == XCB_NOTIFY_DETAIL_INFERIOR) {
        return;
    }

    if (focused) {
        focused_window = window;
    } else if (focused_window == window) {
        focused_window = nullptr;
    }

    update_keyboard_target();
}

void x11_display::update_keyboard_target() {
    x11_surface* next = !grabs.empty() ? static_cast<x11_surface*>(grabs.back()) : focused_window;

    if (next == keyboard_target) {
        return;
    }

    x11_surface* previous = std::exchange(keyboard_target, next);
    held_keys.clear();
    ++input_generation;

    if (compose_state) {
        xkb_compose_state_reset(compose_state);
    }

    if (input_method && previous) {
        input_method->focus(previous->window, false);
    }

    if (previous) {
        previous->send_focus(false);
    }

    if (keyboard_target != next) {
        return;
    }

    if (next) {
        if (input_method) {
            input_method->focus(next->window, true);
        }

        next->send_focus(true);
    }

    if (keyboard_target == next && next) {
        text_input_changed(*next);
    } else if (input_method && !next) {
        input_method->update(std::nullopt, {}, false);
    }
}

x11_surface* x11_display::text_input_target() const {
    return keyboard_target && keyboard_target->text_input ? keyboard_target : nullptr;
}

void x11_display::text_input_changed(x11_surface& surface) {
    if (&surface != keyboard_target || !input_method) {
        return;
    }

    rect caret;

    if (surface.text_input) {
        const rect local = surface.text_input->caret;
        const float scale = surface.current_scale;
        caret = {
            static_cast<float>(surface.root_x) + local.x * scale,
            static_cast<float>(surface.root_y) + local.y * scale,
            local.width * scale,
            local.height * scale,
        };
    }

    input_method->update(surface.text_input, caret, false);
}

void x11_display::deliver_text_input(text_input_event event, xcb_window_t window) {
    x11_surface* target = window != XCB_NONE ? find(window) : text_input_target();

    if (!target || !target->text_input) {
        return;
    }

    if (target->text_input->password) {
        event.delete_range.reset();
        event.delete_before = 0;
        event.delete_after = 0;
    }

    target->changed_by_input_method = true;
    target->send(event);
}

std::uint32_t x11_display::core_event_mask(bool pointer) const {
    std::uint32_t mask = XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE | XCB_EVENT_MASK_FOCUS_CHANGE | XCB_EVENT_MASK_EXPOSURE |
                         XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;

    if (pointer && !xinput.present) {
        mask |= x11_core_pointer_events;
    }

    return mask;
}

std::array<std::uint32_t, 2> x11_display::xi_pointer_mask(bool touch) const {
    const auto bit = [](unsigned event) { return std::uint64_t{1} << event; };
    std::uint64_t mask =
        bit(XCB_INPUT_MOTION) | bit(XCB_INPUT_BUTTON_PRESS) | bit(XCB_INPUT_BUTTON_RELEASE) | bit(XCB_INPUT_ENTER) | bit(XCB_INPUT_LEAVE);

    if (touch && xinput_minor >= 2) {
        mask |= bit(XCB_INPUT_TOUCH_BEGIN) | bit(XCB_INPUT_TOUCH_UPDATE) | bit(XCB_INPUT_TOUCH_END);
    }

    if (xinput_minor >= 4) {
        mask |= bit(XCB_INPUT_GESTURE_PINCH_BEGIN) | bit(XCB_INPUT_GESTURE_PINCH_UPDATE) | bit(XCB_INPUT_GESTURE_PINCH_END) |
                bit(XCB_INPUT_GESTURE_SWIPE_BEGIN) | bit(XCB_INPUT_GESTURE_SWIPE_UPDATE) | bit(XCB_INPUT_GESTURE_SWIPE_END);
    }

    return {static_cast<std::uint32_t>(mask), static_cast<std::uint32_t>(mask >> 32)};
}

void x11_display::select_input(xcb_window_t window, bool pointer, bool touch) {
    if (!xinput.present || !pointer) {
        return;
    }

    struct {
        xcb_input_event_mask_t head;
        std::array<std::uint32_t, 2> mask;
    } selection{{XCB_INPUT_DEVICE_ALL_MASTER, 2}, xi_pointer_mask(touch)};
    xcb_input_xi_select_events(connection, window, 1, &selection.head);
}

void x11_display::start_pointer() {
    if (!xinput.present) {
        return;
    }

    auto* reply = xcb_input_xi_query_device_reply(connection, xcb_input_xi_query_device(connection, XCB_INPUT_DEVICE_ALL_MASTER), nullptr);

    if (reply) {
        for (auto devices = xcb_input_xi_query_device_infos_iterator(reply); devices.rem > 0; xcb_input_xi_device_info_next(&devices)) {
            if (devices.data->type == XCB_INPUT_DEVICE_TYPE_MASTER_POINTER && pointer_device == 0) {
                pointer_device = devices.data->deviceid;
                keyboard_device_xi = devices.data->attachment;
            }
        }

        std::free(reply);
    }

    if (pointer_device != 0) {
        query_scroll_axes(pointer_device);
    }

    struct {
        xcb_input_event_mask_t head;
        std::uint32_t mask;
    } selection{{XCB_INPUT_DEVICE_ALL, 1}, (1u << XCB_INPUT_HIERARCHY) | (1u << XCB_INPUT_DEVICE_CHANGED)};
    xcb_input_xi_select_events(connection, root, 1, &selection.head);
}

void x11_display::query_scroll_axes(std::uint16_t device) {
    const auto cookie = xcb_input_xi_query_device(connection, device);
    expect(cookie.sequence, [this, device](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_input_xi_query_device_reply_t*>(data);
        auto& axes = scroll_axes[device];
        axes.clear();

        if (!reply) {
            return;
        }

        for (auto devices = xcb_input_xi_query_device_infos_iterator(reply); devices.rem > 0; xcb_input_xi_device_info_next(&devices)) {
            for (auto classes = xcb_input_xi_device_info_classes_iterator(devices.data); classes.rem > 0; xcb_input_device_class_next(&classes)) {
                if (classes.data->type != XCB_INPUT_DEVICE_CLASS_TYPE_SCROLL) {
                    continue;
                }

                const auto& scroll = *reinterpret_cast<const xcb_input_scroll_class_t*>(classes.data);
                const double increment = fixed3232(scroll.increment);
                axes.push_back({
                    .number = scroll.number,
                    .horizontal = scroll.scroll_type == XCB_INPUT_SCROLL_TYPE_HORIZONTAL,
                    .increment = increment != 0 ? increment : 1,
                    .last = std::nullopt,
                });
            }
        }
    });
}

void x11_display::pointer_moved(x11_surface* target, point position, int root_x, int root_y) {
    pointer_root_x = root_x;
    pointer_root_y = root_y;
    pointer_position = position;

    if (pointer_target != target) {
        if (auto* previous = std::exchange(pointer_target, target)) {
            previous->send(mouse_event{.type = mouse_event_type::leave, .position = position, .modifiers = xkb_modifiers(key_state)});
        }

        target->send(mouse_event{.type = mouse_event_type::enter, .position = position, .modifiers = xkb_modifiers(key_state)});
        return;
    }

    target->send(mouse_event{.type = mouse_event_type::move, .position = position, .modifiers = xkb_modifiers(key_state)});
}

void x11_display::pointer_left(x11_surface* target) {
    if (pointer_target != target || !target) {
        return;
    }

    held_buttons = 0;
    pointer_target = nullptr;
    target->send(mouse_event{.type = mouse_event_type::leave, .position = pointer_position, .modifiers = xkb_modifiers(key_state)});
}

void x11_display::pointer_button(x11_surface* target, std::uint32_t button, bool pressed, xcb_timestamp_t time) {
    if (pressed) {
        ++held_buttons;
        press_time = time;
        user_time = time;

        if (focused_window) {
            set_cardinals(focused_window->window, atom(x11_atom::net_wm_user_time), std::span(&user_time, 1));
        }
    } else {
        held_buttons = std::max(0, held_buttons - 1);
    }

    target->send(mouse_event{
        .type = pressed ? mouse_event_type::press : mouse_event_type::release,
        .position = pointer_position,
        .button = button_of(button),
        .modifiers = xkb_modifiers(key_state),
    });
}

void x11_display::scroll(x11_surface* target, point delta) {
    target->send(mouse_event{.type = mouse_event_type::scroll, .position = pointer_position, .scroll = delta, .modifiers = xkb_modifiers(key_state)});
}

void x11_display::handle_xi2(xcb_generic_event_t* event) {
    const auto& generic = *reinterpret_cast<const xcb_ge_generic_event_t*>(event);

    switch (generic.event_type) {
    case XCB_INPUT_MOTION:
    case XCB_INPUT_BUTTON_PRESS:
    case XCB_INPUT_BUTTON_RELEASE: {
        auto* pointer = reinterpret_cast<xcb_input_button_press_event_t*>(event);
        update_time(pointer->time);

        // Touchscreens emulate the pointer, and smooth scrolling emulates wheel buttons.
        if ((pointer->flags & XCB_INPUT_POINTER_EVENT_FLAGS_POINTER_EMULATED) != 0) {
            return;
        }

        const int root_x = static_cast<int>(std::lround(fixed1616(pointer->root_x)));
        const int root_y = static_cast<int>(std::lround(fixed1616(pointer->root_y)));
        pointer_root_x = root_x;
        pointer_root_y = root_y;

        if (drag_source) {
            if (generic.event_type == XCB_INPUT_MOTION) {
                drag_motion(root_x, root_y, pointer->time, xkb_modifiers(key_state));
            } else if (generic.event_type == XCB_INPUT_BUTTON_RELEASE && pointer->detail <= 3) {
                drag_released(pointer->time);
            }

            return;
        }

        auto* target = find(pointer->event);

        if (!target || !target->takes_pointer()) {
            return;
        }

        const point position = target->to_logical(fixed1616(pointer->event_x), fixed1616(pointer->event_y));

        if (generic.event_type == XCB_INPUT_BUTTON_PRESS && grab_click(pointer->event, position)) {
            dismiss_grabs();
            return;
        }

        if (generic.event_type == XCB_INPUT_MOTION) {
            const bool moved = pointer_target != target || position.x != pointer_position.x || position.y != pointer_position.y;
            point delta;

            if (const auto found = scroll_axes.find(pointer->deviceid); found != scroll_axes.end() && !found->second.empty()) {
                const auto* mask = xcb_input_button_press_valuator_mask(pointer);
                const int words = xcb_input_button_press_valuator_mask_length(pointer);
                const auto* values = xcb_input_button_press_axisvalues(pointer);
                int index = 0;

                for (int bit = 0; bit < words * 32; ++bit) {
                    if ((mask[bit / 32] & (1u << (bit % 32))) == 0) {
                        continue;
                    }

                    const double value = fixed3232(values[index++]);

                    for (auto& axis : found->second) {
                        if (axis.number != bit) {
                            continue;
                        }

                        if (axis.last) {
                            const auto distance = static_cast<float>((value - *axis.last) / axis.increment * wheel_notch);
                            (axis.horizontal ? delta.x : delta.y) += distance;
                        }

                        axis.last = value;
                    }
                }
            }

            if (moved) {
                pointer_moved(target, position, root_x, root_y);
            }

            if (delta.x != 0 || delta.y != 0) {
                scroll(target, delta);
            }

            return;
        }

        if (pointer_target != target) {
            pointer_moved(target, position, root_x, root_y);
        }

        pointer_position = position;

        if (const auto step = wheel_step(pointer->detail)) {
            if (generic.event_type == XCB_INPUT_BUTTON_PRESS) {
                scroll(target, *step);
            }

            return;
        }

        pointer_button(target, pointer->detail, generic.event_type == XCB_INPUT_BUTTON_PRESS, pointer->time);
        return;
    }
    case XCB_INPUT_ENTER:
    case XCB_INPUT_LEAVE: {
        const auto& crossing = *reinterpret_cast<const xcb_input_enter_event_t*>(event);
        update_time(crossing.time);

        if (crossing.detail == XCB_INPUT_NOTIFY_DETAIL_INFERIOR) {
            return;
        }

        // The application's own grabs keep the pointer with the windows it is over.
        const bool grab_change = crossing.mode == XCB_INPUT_NOTIFY_MODE_GRAB || crossing.mode == XCB_INPUT_NOTIFY_MODE_UNGRAB;

        if (grab_change && (!grabs.empty() || drag_source)) {
            return;
        }

        auto* target = find(crossing.event);

        if (!target || !target->takes_pointer()) {
            return;
        }

        if (auto found = scroll_axes.find(crossing.deviceid); found != scroll_axes.end()) {
            for (auto& axis : found->second) {
                axis.last.reset();
            }
        }

        if (generic.event_type == XCB_INPUT_LEAVE) {
            pointer_left(target);
        } else {
            pointer_moved(
                target, target->to_logical(fixed1616(crossing.event_x), fixed1616(crossing.event_y)), static_cast<int>(fixed1616(crossing.root_x)),
                static_cast<int>(fixed1616(crossing.root_y))
            );
        }

        return;
    }
    case XCB_INPUT_TOUCH_BEGIN:
    case XCB_INPUT_TOUCH_UPDATE:
    case XCB_INPUT_TOUCH_END: {
        const auto& touch = *reinterpret_cast<const xcb_input_touch_begin_event_t*>(event);
        update_time(touch.time);

        if (generic.event_type == XCB_INPUT_TOUCH_BEGIN) {
            auto* target = find(touch.event);

            if (!target || !target->takes_pointer()) {
                return;
            }

            const point position = target->to_logical(fixed1616(touch.event_x), fixed1616(touch.event_y));
            user_time = touch.time;
            contacts[touch.detail] = {.window = touch.event, .position = position};
            target->send(touch_event{.type = touch_event_type::down, .id = static_cast<std::int32_t>(touch.detail), .position = position});
            return;
        }

        const auto found = contacts.find(touch.detail);

        if (found == contacts.end()) {
            return;
        }

        auto* target = find(found->second.window);

        if (!target) {
            contacts.erase(found);
            return;
        }

        if (touch.event == found->second.window) {
            found->second.position = target->to_logical(fixed1616(touch.event_x), fixed1616(touch.event_y));
        }

        const auto contact = found->second;

        if (generic.event_type == XCB_INPUT_TOUCH_END) {
            contacts.erase(found);
            target->send(touch_event{.type = touch_event_type::up, .id = static_cast<std::int32_t>(touch.detail), .position = contact.position});
        } else {
            target->send(touch_event{.type = touch_event_type::move, .id = static_cast<std::int32_t>(touch.detail), .position = contact.position});
        }

        return;
    }
    case XCB_INPUT_GESTURE_PINCH_BEGIN:
    case XCB_INPUT_GESTURE_PINCH_UPDATE:
    case XCB_INPUT_GESTURE_PINCH_END: {
        const auto& pinch = *reinterpret_cast<const xcb_input_gesture_pinch_begin_event_t*>(event);
        update_time(pinch.time);

        if (generic.event_type == XCB_INPUT_GESTURE_PINCH_BEGIN) {
            cancel_gestures();
            auto* target = find(pinch.event);

            if (!target || !target->takes_pointer()) {
                return;
            }

            pinch_window = pinch.event;
            pinch_fingers = pinch.detail;
            pinch_scale = 1;
            target->send(pinch_event{.phase = gesture_phase::begin, .position = pointer_position, .delta = {}, .scale = 1, .rotation = 0, .fingers = pinch_fingers});
            return;
        }

        auto* target = find(pinch_window);

        if (!target || pinch.event != pinch_window) {
            return;
        }

        if (generic.event_type == XCB_INPUT_GESTURE_PINCH_END) {
            const bool cancelled = (pinch.flags & XCB_INPUT_GESTURE_PINCH_EVENT_FLAGS_GESTURE_PINCH_CANCELLED) != 0;
            pinch_window = XCB_NONE;
            target->send(pinch_event{.phase = cancelled ? gesture_phase::cancel : gesture_phase::end, .position = pointer_position, .delta = {}, .scale = pinch_scale, .rotation = 0, .fingers = pinch_fingers});
            return;
        }

        pinch_scale = static_cast<float>(fixed1616(pinch.scale));
        target->send(pinch_event{
            .phase = gesture_phase::update,
            .position = target->to_logical(fixed1616(pinch.event_x), fixed1616(pinch.event_y)),
            .delta = target->to_logical(fixed1616(pinch.delta_x), fixed1616(pinch.delta_y)),
            .scale = pinch_scale,
            .rotation = static_cast<float>(fixed1616(pinch.delta_angle)),
            .fingers = pinch_fingers,
        });
        return;
    }
    case XCB_INPUT_GESTURE_SWIPE_BEGIN:
    case XCB_INPUT_GESTURE_SWIPE_UPDATE:
    case XCB_INPUT_GESTURE_SWIPE_END: {
        const auto& swipe = *reinterpret_cast<const xcb_input_gesture_swipe_begin_event_t*>(event);
        update_time(swipe.time);

        if (generic.event_type == XCB_INPUT_GESTURE_SWIPE_BEGIN) {
            cancel_gestures();
            auto* target = find(swipe.event);

            if (!target || !target->takes_pointer()) {
                return;
            }

            swipe_window = swipe.event;
            swipe_fingers = swipe.detail;
            swipe_translation = {};
            target->send(pan_event{.phase = gesture_phase::begin, .position = pointer_position, .delta = {}, .translation = {}, .fingers = swipe_fingers});
            return;
        }

        auto* target = find(swipe_window);

        if (!target || swipe.event != swipe_window) {
            return;
        }

        if (generic.event_type == XCB_INPUT_GESTURE_SWIPE_END) {
            const bool cancelled = (swipe.flags & XCB_INPUT_GESTURE_SWIPE_EVENT_FLAGS_GESTURE_SWIPE_CANCELLED) != 0;
            swipe_window = XCB_NONE;
            target->send(pan_event{.phase = cancelled ? gesture_phase::cancel : gesture_phase::end, .position = pointer_position, .delta = {}, .translation = swipe_translation, .fingers = swipe_fingers});
            return;
        }

        const point delta = target->to_logical(fixed1616(swipe.delta_x), fixed1616(swipe.delta_y));
        swipe_translation = {swipe_translation.x + delta.x, swipe_translation.y + delta.y};
        target->send(pan_event{.phase = gesture_phase::update, .position = pointer_position, .delta = delta, .translation = swipe_translation, .fingers = swipe_fingers});
        return;
    }
    case XCB_INPUT_DEVICE_CHANGED: {
        const auto& changed = *reinterpret_cast<const xcb_input_device_changed_event_t*>(event);

        if (scroll_axes.contains(changed.deviceid)) {
            query_scroll_axes(changed.deviceid);
        }

        return;
    }
    case XCB_INPUT_HIERARCHY: {
        const auto& hierarchy = *reinterpret_cast<const xcb_input_hierarchy_event_t*>(event);

        if ((hierarchy.flags & (XCB_INPUT_HIERARCHY_MASK_SLAVE_REMOVED | XCB_INPUT_HIERARCHY_MASK_DEVICE_DISABLED | XCB_INPUT_HIERARCHY_MASK_MASTER_REMOVED)) != 0) {
            cancel_contacts();
            cancel_gestures();
        }

        return;
    }
    default:
        return;
    }
}

void x11_display::handle_core_pointer(xcb_generic_event_t* event) {
    const std::uint8_t type = event->response_type & 0x7f;

    if (type == XCB_ENTER_NOTIFY || type == XCB_LEAVE_NOTIFY) {
        const auto& crossing = *reinterpret_cast<const xcb_enter_notify_event_t*>(event);
        update_time(crossing.time);
        const bool grab_change = crossing.mode == XCB_NOTIFY_MODE_GRAB || crossing.mode == XCB_NOTIFY_MODE_UNGRAB;

        if (crossing.detail == XCB_NOTIFY_DETAIL_INFERIOR || (grab_change && (!grabs.empty() || drag_source))) {
            return;
        }

        auto* target = find(crossing.event);

        if (!target || !target->takes_pointer()) {
            return;
        }

        if (type == XCB_LEAVE_NOTIFY) {
            pointer_left(target);
        } else {
            pointer_moved(target, target->to_logical(crossing.event_x, crossing.event_y), crossing.root_x, crossing.root_y);
        }

        return;
    }

    // Motion and button events share the layout.
    const auto& pointer = *reinterpret_cast<const xcb_button_press_event_t*>(event);
    update_time(pointer.time);
    pointer_root_x = pointer.root_x;
    pointer_root_y = pointer.root_y;

    if (drag_source) {
        if (type == XCB_MOTION_NOTIFY) {
            drag_motion(pointer.root_x, pointer.root_y, pointer.time, xkb_modifiers(key_state));
        } else if (type == XCB_BUTTON_RELEASE && pointer.detail <= 3) {
            drag_released(pointer.time);
        }

        return;
    }

    auto* target = find(pointer.event);

    if (!target || !target->takes_pointer()) {
        return;
    }

    const point position = target->to_logical(pointer.event_x, pointer.event_y);

    if (type == XCB_BUTTON_PRESS && grab_click(pointer.event, position)) {
        dismiss_grabs();
        return;
    }

    if (type == XCB_MOTION_NOTIFY) {
        pointer_moved(target, position, pointer.root_x, pointer.root_y);
        return;
    }

    if (pointer_target != target) {
        pointer_moved(target, position, pointer.root_x, pointer.root_y);
    }

    pointer_position = position;

    if (const auto step = wheel_step(pointer.detail)) {
        if (type == XCB_BUTTON_PRESS) {
            scroll(target, *step);
        }

        return;
    }

    pointer_button(target, pointer.detail, type == XCB_BUTTON_PRESS, pointer.time);
}

void x11_display::cancel_contacts() {
    const auto cancelled = std::exchange(contacts, {});

    for (const auto& [id, contact] : cancelled) {
        if (auto* target = find(contact.window)) {
            target->send(touch_event{.type = touch_event_type::cancel, .id = static_cast<std::int32_t>(id), .position = contact.position});
        }
    }
}

void x11_display::cancel_gestures() {
    if (auto* target = find(std::exchange(swipe_window, XCB_NONE))) {
        target->send(pan_event{.phase = gesture_phase::cancel, .position = pointer_position, .delta = {}, .translation = swipe_translation, .fingers = swipe_fingers});
    }

    if (auto* target = find(std::exchange(pinch_window, XCB_NONE))) {
        target->send(pinch_event{.phase = gesture_phase::cancel, .position = pointer_position, .delta = {}, .scale = pinch_scale, .rotation = 0, .fingers = pinch_fingers});
    }
}

void x11_display::forget(x11_surface& surface) {
    surfaces.erase(surface.window);
    std::erase_if(contacts, [&](const auto& contact) { return contact.second.window == surface.window; });

    if (pointer_target == &surface) {
        pointer_target = nullptr;
        held_buttons = 0;
    }

    if (focused_window == &surface) {
        focused_window = nullptr;
    }

    if (keyboard_target == &surface) {
        keyboard_target = nullptr;

        if (input_method) {
            input_method->focus(surface.window, false);
            input_method->update(std::nullopt, {}, false);
        }
    }

    if (swipe_window == surface.window) {
        swipe_window = XCB_NONE;
    }

    if (pinch_window == surface.window) {
        pinch_window = XCB_NONE;
    }

    if (drop && drop->target == surface.window) {
        drop->target = XCB_NONE;
    }

    for (const auto& pending : drops) {
        if (pending->target == surface.window) {
            pending->target = XCB_NONE;
        }
    }
}

std::uint32_t x11_display::cursor(cursor_shape shape) {
    const int key = static_cast<int>(shape);

    if (const auto found = cursors.find(key); found != cursors.end()) {
        return found->second;
    }

    xcb_cursor_t made = XCB_NONE;

    if (shape == cursor_shape::hidden) {
        const xcb_pixmap_t blank = xcb_generate_id(connection);
        xcb_create_pixmap(connection, 1, blank, root, 1, 1);
        const xcb_gcontext_t gc = xcb_generate_id(connection);
        const std::uint32_t clear = 0;
        xcb_create_gc(connection, gc, blank, XCB_GC_FOREGROUND, &clear);
        const xcb_rectangle_t whole{0, 0, 1, 1};
        xcb_poly_fill_rectangle(connection, blank, gc, 1, &whole);
        xcb_free_gc(connection, gc);
        made = xcb_generate_id(connection);
        xcb_create_cursor(connection, made, blank, blank, 0, 0, 0, 0, 0, 0, 0, 0);
        xcb_free_pixmap(connection, blank);
    } else {
        if (!cursor_context) {
            xcb_cursor_context_t* context = nullptr;

            if (xcb_cursor_context_new(connection, screen, &context) >= 0) {
                cursor_context = context;
            }
        }

        if (cursor_context) {
            auto* context = static_cast<xcb_cursor_context_t*>(cursor_context);
            const auto names = cursor_name(shape);
            made = xcb_cursor_load_cursor(context, names.legacy);

            if (made == XCB_NONE) {
                made = xcb_cursor_load_cursor(context, names.standard);
            }
        }
    }

    cursors.emplace(key, made);
    return made;
}

void x11_display::release_cursors() {
    for (const auto& [shape, made] : cursors) {
        if (made != XCB_NONE) {
            xcb_free_cursor(connection, made);
        }
    }

    cursors.clear();

    if (cursor_context) {
        xcb_cursor_context_free(static_cast<xcb_cursor_context_t*>(cursor_context));
        cursor_context = nullptr;
    }
}

void x11_display::ungrab_pointer() {
    if (xinput.present && pointer_device != 0) {
        xcb_input_xi_ungrab_device(connection, current_time(), pointer_device);
    }

    xcb_ungrab_pointer(connection, current_time());
    held_buttons = 0;
}

}
