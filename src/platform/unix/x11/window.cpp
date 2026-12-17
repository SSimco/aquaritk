module;

#include <unistd.h>

#include <xcb/present.h>
#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>
#include <xcb/xinput.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

constexpr std::uint32_t xdnd_version = 5;
// Present can stop reporting frames for windows that no CRTC shows.
constexpr auto frame_watchdog = std::chrono::milliseconds(250);
constexpr std::uint32_t motif_decorations_flag = 2;
constexpr std::uint32_t moveresize_move = 8;
constexpr std::uint32_t source_application = 1;
constexpr int grab_attempts = 20;

template <class Options>
void deliver(const Options& options, const auto& event) {
    using event_type = std::remove_cvref_t<decltype(event)>;

    if constexpr (std::same_as<event_type, mouse_event>) {
        if (options.on_mouse) {
            invoke_callback(options.on_mouse, event);
        }
    } else if constexpr (std::same_as<event_type, key_event>) {
        if (options.on_key) {
            invoke_callback(options.on_key, event);
        }
    } else if constexpr (std::same_as<event_type, text_input_event>) {
        if (options.on_text_input) {
            invoke_callback(options.on_text_input, event);
        }
    } else if constexpr (std::same_as<event_type, touch_event>) {
        if (options.on_touch) {
            invoke_callback(options.on_touch, event);
        }
    } else if constexpr (std::same_as<event_type, pan_event>) {
        if (options.on_pan) {
            invoke_callback(options.on_pan, event);
        }
    } else {
        if (options.on_pinch) {
            invoke_callback(options.on_pinch, event);
        }
    }
}

std::chrono::steady_clock::duration refresh_interval(const x11_display& display, const x11_surface& surface) {
    float rate = 0;

    if (surface.monitor && *surface.monitor < display.monitor_list.size()) {
        rate = display.monitor_list[*surface.monitor].info.refresh_rate;
    }

    if (!(rate >= 1)) {
        rate = 60;
    }

    return std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / rate));
}

int to_pixels(float logical, float scale) {
    return std::max(1, static_cast<int>(std::lround(logical * scale)));
}

std::vector<std::string> monitors_under(const x11_display& display, rect area) {
    std::vector<std::string> names;

    for (const auto& monitor : display.monitor_list) {
        const bool overlaps = area.x < static_cast<float>(monitor.x + monitor.width) && area.x + area.width > static_cast<float>(monitor.x) &&
                              area.y < static_cast<float>(monitor.y + monitor.height) && area.y + area.height > static_cast<float>(monitor.y);

        if (overlaps) {
            names.push_back(monitor.info.name);
        }
    }

    return names;
}

std::vector<std::byte> latin1_bytes(std::string_view text) {
    const std::string converted = utf8_to_latin1(text);
    const auto bytes = std::as_bytes(std::span(converted));
    return {bytes.begin(), bytes.end()};
}

}

void x11_surface::request_frame_at(std::chrono::steady_clock::time_point) {
    if (frame_requested) {
        return;
    }

    frame_requested = true;
    schedule_frame();
}

void x11_surface::schedule_frame() {
    if (!frame_requested || !mapped || frame_pending || frame_due) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();

    if (display->present.present) {
        xcb_present_notify_msc(display->connection, window, ++present_serial, 0, 1, 0);
        frame_pending = true;
        frame_due = now + frame_watchdog;
    } else {
        frame_due = std::max(now, last_frame + refresh_interval(*display, *this));
    }
}

void x11_surface::deliver_frame() {
    frame_requested = false;
    frame_pending = false;
    frame_due.reset();
    last_frame = std::chrono::steady_clock::now();
    send_frame();
}

void x11_surface::map_changed(bool now_mapped) {
    mapped = now_mapped;

    if (!mapped) {
        frame_pending = false;
        frame_due.reset();
        return;
    }

    if (!is_configured) {
        is_configured = true;
        became_configured();
    }

    schedule_frame();
}

void x11_surface::moved(int x, int y) {
    root_x = x;
    root_y = y;
}

void x11_surface::set_cursor_shape(cursor_shape shape) {
    if (std::exchange(cursor, shape) == shape) {
        return;
    }

    const std::uint32_t value = display->cursor(shape);
    xcb_change_window_attributes(display->connection, window, XCB_CW_CURSOR, &value);
    display->flush();
}

void x11_surface::set_text_input_state(std::optional<text_input_state> state) {
    if (state == text_input) {
        return;
    }

    text_input = std::move(state);
    display->text_input_changed(*this);
    changed_by_input_method = false;
}

void x11_surface::track_root_position() {
    const auto cookie = xcb_translate_coordinates(display->connection, window, display->root, 0, 0);
    display->expect(cookie.sequence, [connection = display.get(), id = window](void* data, xcb_generic_error_t*) {
        const auto* reply = static_cast<const xcb_translate_coordinates_reply_t*>(data);

        if (auto* surface = connection->find(id); surface && reply) {
            surface->moved(reply->dst_x, reply->dst_y);
        }
    });
}

std::expected<std::unique_ptr<software_surface_backend>, std::string> x11_surface::software_surface(bool alpha) {
    return std::make_unique<x11_software_surface>(display, *this, alpha);
}

void x11_surface::forget() {
    if (software) {
        software->detach();
        software = nullptr;
    }

    display->forget(*this);
}

x11_window::~x11_window() {
    if (!display) {
        return;
    }

    remember_placement();

    if (placements) {
        placements->live.erase(options.session_name);
    }

    if (display->drag_source && display->drag_source->carried == window) {
        display->drag_source->carried = XCB_NONE;
    }

    forget();
    xcb_destroy_window(display->connection, window);
    display->flush();
}

void x11_window::set_title(const std::string& title) {
    options.title = title;
    display->set_text(window, display->atom(x11_atom::net_wm_name), title);
    display->set_property(window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, latin1_bytes(title));
    display->flush();
}

void x11_window::set_size_limits(aqr::size min, aqr::size max) {
    min_size = min;
    max_size = max;
    apply_size_hints();
    display->flush();
}

void x11_window::apply_size_hints() {
    xcb_size_hints_t hints{};

    if (user_position) {
        xcb_icccm_size_hints_set_position(&hints, 1, root_x, root_y);
        xcb_icccm_size_hints_set_win_gravity(&hints, XCB_GRAVITY_STATIC);
    }

    if (min_size.width > 0 || min_size.height > 0) {
        xcb_icccm_size_hints_set_min_size(
            &hints, static_cast<std::int32_t>(std::ceil(min_size.width * current_scale)), static_cast<std::int32_t>(std::ceil(min_size.height * current_scale))
        );
    }

    if (max_size.width > 0 || max_size.height > 0) {
        const auto limit = [&](float value) {
            return value > 0 ? std::max(1, static_cast<std::int32_t>(std::floor(value * current_scale))) : std::numeric_limits<std::int16_t>::max();
        };
        xcb_icccm_size_hints_set_max_size(&hints, limit(max_size.width), limit(max_size.height));
    }

    xcb_icccm_set_wm_normal_hints(display->connection, window, &hints);
}

bool x11_window::resize(aqr::size size) {
    if (!is_configured || current_state.maximized || current_state.fullscreen) {
        return false;
    }

    pixel_width = to_pixels(size.width, current_scale);
    pixel_height = to_pixels(size.height, current_scale);
    normal_size = size;
    const std::uint32_t values[] = {static_cast<std::uint32_t>(pixel_width), static_cast<std::uint32_t>(pixel_height)};
    xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values);
    display->flush();
    return true;
}

void x11_window::activate() {
    if (display->supports(x11_atom::net_active_window)) {
        const auto* active = display->focused_window;
        display->send_root_message(window, x11_atom::net_active_window, {source_application, display->user_time, active ? active->window : xcb_window_t{XCB_NONE}, 0, 0});
    } else {
        const std::uint32_t above = XCB_STACK_MODE_ABOVE;
        xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_STACK_MODE, &above);
        xcb_set_input_focus(display->connection, XCB_INPUT_FOCUS_PARENT, window, display->current_time());
    }

    display->flush();
}

void x11_window::set_decorations(bool decorations) {
    if (decorations == options.decorations) {
        return;
    }

    options.decorations = decorations;
    apply_decorations();
    display->flush();
}

void x11_window::apply_decorations() {
    const std::array<std::uint32_t, 5> hints = {motif_decorations_flag, 0, options.decorations ? 1u : 0u, 0, 0};
    const xcb_atom_t property = display->atom(x11_atom::motif_wm_hints);
    display->set_property(window, property, property, 32, std::as_bytes(std::span(hints)));
}

void x11_window::change_state(bool add, x11_atom first, std::optional<x11_atom> second) {
    display->send_root_message(window, x11_atom::net_wm_state, {add ? 1u : 0u, display->atom(first), second ? display->atom(*second) : 0u, source_application, 0});
    display->flush();
}

void x11_window::set_maximized(bool maximized) {
    change_state(maximized, x11_atom::net_wm_state_maximized_vert, x11_atom::net_wm_state_maximized_horz);
}

void x11_window::set_fullscreen(bool fullscreen, const std::string& name) {
    if (fullscreen && !name.empty()) {
        const auto found = std::ranges::find(display->monitor_list, name, [](const x11_monitor& monitor) { return monitor.info.name; });

        if (found != display->monitor_list.end()) {
            if (found->xinerama && display->supports(x11_atom::net_wm_fullscreen_monitors)) {
                const std::uint32_t index = *found->xinerama;
                display->send_root_message(window, x11_atom::net_wm_fullscreen_monitors, {index, index, index, index, source_application});
            } else {
                // Window managers make a window fullscreen on the monitor that shows it.
                const std::uint32_t values[] = {static_cast<std::uint32_t>(found->x), static_cast<std::uint32_t>(found->y)};
                xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, values);
            }
        }
    }

    change_state(fullscreen, x11_atom::net_wm_state_fullscreen);
}

void x11_window::minimize() {
    xcb_client_message_event_t message{};
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = window;
    message.type = display->atom(x11_atom::wm_change_state);
    message.data.data32[0] = XCB_ICCCM_WM_STATE_ICONIC;
    xcb_send_event(
        display->connection, 0, display->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
        reinterpret_cast<const char*>(&message)
    );
    display->flush();
}

void x11_window::begin_move() {
    if (!display->supports(x11_atom::net_wm_moveresize)) {
        return;
    }

    // The window manager can't grab the pointer while the application holds it.
    display->ungrab_pointer();
    display->send_root_message(
        window, x11_atom::net_wm_moveresize,
        {static_cast<std::uint32_t>(display->pointer_root_x), static_cast<std::uint32_t>(display->pointer_root_y), moveresize_move, 1, source_application}
    );
    display->flush();
}

void x11_window::begin_resize(window_edge edge) {
    static constexpr std::array<std::uint32_t, 8> directions = {1, 5, 7, 3, 0, 2, 6, 4};

    if (!display->supports(x11_atom::net_wm_moveresize)) {
        return;
    }

    display->ungrab_pointer();
    display->send_root_message(
        window, x11_atom::net_wm_moveresize,
        {static_cast<std::uint32_t>(display->pointer_root_x), static_cast<std::uint32_t>(display->pointer_root_y),
         directions[static_cast<std::size_t>(edge)], 1, source_application}
    );
    display->flush();
}

void x11_window::show_window_menu(point position) {
    if (!display->supports(x11_atom::gtk_show_window_menu)) {
        return;
    }

    const rect place = to_desktop({position.x, position.y, 0, 0});
    display->ungrab_pointer();
    display->send_root_message(
        window, x11_atom::gtk_show_window_menu,
        {display->pointer_device, static_cast<std::uint32_t>(std::lround(place.x)), static_cast<std::uint32_t>(std::lround(place.y)), 0, 0}
    );
    display->flush();
}

void x11_window::set_icon(int width, int height, std::span<const std::uint8_t> rgba) {
    const xcb_atom_t property = display->atom(x11_atom::net_wm_icon);

    if (rgba.empty()) {
        xcb_delete_property(display->connection, window, property);
        display->flush();
        return;
    }

    // _NET_WM_ICON holds unpremultiplied ARGB, one pixel in each 32-bit value.
    std::vector<std::uint32_t> values = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    values.reserve(values.size() + static_cast<std::size_t>(width) * static_cast<std::size_t>(height));

    for (std::size_t index = 0; index + 3 < rgba.size(); index += 4) {
        const std::uint32_t alpha = rgba[index + 3];
        const auto straight = [alpha](std::uint8_t component) -> std::uint32_t {
            return alpha == 0 ? 0 : std::min<std::uint32_t>(255, (component * 255u + alpha / 2) / alpha);
        };
        values.push_back(alpha << 24 | straight(rgba[index]) << 16 | straight(rgba[index + 1]) << 8 | straight(rgba[index + 2]));
    }

    display->set_cardinals(window, property, values);
    display->flush();
}

rect x11_surface::to_root(rect logical) const {
    return {
        static_cast<float>(root_x) + logical.x * current_scale,
        static_cast<float>(root_y) + logical.y * current_scale,
        logical.width * current_scale,
        logical.height * current_scale,
    };
}

point x11_surface::from_root(point desktop) const {
    return {(desktop.x - static_cast<float>(root_x)) / current_scale, (desktop.y - static_cast<float>(root_y)) / current_scale};
}

rect x11_window::to_desktop(rect logical) const {
    return to_root(logical);
}

point x11_window::from_desktop(point desktop) const {
    return from_root(desktop);
}

void x11_window::send(const mouse_event& event) {
    deliver(options, event);
}

void x11_window::send(const key_event& event) {
    deliver(options, event);
}

void x11_window::send(const text_input_event& event) {
    deliver(options, event);
}

void x11_window::send(const touch_event& event) {
    deliver(options, event);
}

void x11_window::send(const pan_event& event) {
    deliver(options, event);
}

void x11_window::send(const pinch_event& event) {
    deliver(options, event);
}

void x11_window::send_focus(bool focused) {
    if (options.on_focus) {
        invoke_callback(options.on_focus, focused);
    }
}

void x11_window::send_frame() {
    if (options.on_frame) {
        invoke_callback(options.on_frame);
    }
}

void x11_window::closed() {
    if (options.on_close) {
        invoke_callback(options.on_close);
    }
}

void x11_window::became_configured() {
    track_root_position();

    if (options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }

    if (options.on_actions) {
        invoke_callback(options.on_actions, offered_actions);
    }

    read_state();
    read_frame_extents();
    report_monitors();
}

void x11_window::configured(int x, int y, int width, int height, bool root_position) {
    const bool resized = width != pixel_width || height != pixel_height;
    pixel_width = std::max(1, width);
    pixel_height = std::max(1, height);

    if (root_position) {
        moved(x, y);
    } else {
        track_root_position();
    }

    if (!current_state.maximized && !current_state.fullscreen) {
        normal_size = logical_size();
    }

    if (resized && is_configured && options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }

    remember_placement();
}

void x11_window::moved(int x, int y) {
    root_x = x;
    root_y = y;

    if (!current_state.maximized && !current_state.fullscreen) {
        normal_x = x;
        normal_y = y;
    }

    if (const auto best = display->monitor_for(root_rect(), monitor)) {
        monitor = best;
        const float wanted = display->monitor_list[*best].info.scale;

        if (wanted != current_scale) {
            scale_changed(wanted);
        }
    }

    report_monitors();
    remember_placement();
}

void x11_window::scale_changed(float scale) {
    const aqr::size logical = logical_size();
    current_scale = scale;

    if (options.on_scale) {
        invoke_callback(options.on_scale, scale);
    }

    apply_size_hints();

    if (!current_state.maximized && !current_state.fullscreen) {
        const int width = to_pixels(logical.width, scale);
        const int height = to_pixels(logical.height, scale);

        if (width != pixel_width || height != pixel_height) {
            pixel_width = width;
            pixel_height = height;
            const std::uint32_t values[] = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
            xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values);
        }
    }

    for (const auto& [id, surface] : display->surfaces) {
        if (surface->parent_surface() == this) {
            surface->scale_changed(scale);
        }
    }

    if (text_input) {
        display->text_input_changed(*this);
    }

    display->flush();
}

void x11_window::read_state() {
    const auto cookie = xcb_get_property(display->connection, 0, window, display->atom(x11_atom::net_wm_state), XCB_ATOM_ATOM, 0, 64);
    display->expect(cookie.sequence, [connection = display.get(), id = window](void* data, xcb_generic_error_t*) {
        auto* window = connection->find_window(id);
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (!window) {
            return;
        }

        std::span<const xcb_atom_t> values;

        if (reply && reply->type == XCB_ATOM_ATOM) {
            values = {static_cast<const xcb_atom_t*>(xcb_get_property_value(reply)), static_cast<std::size_t>(xcb_get_property_value_length(reply)) / 4};
        }

        const auto has = [&](x11_atom name) { return std::ranges::contains(values, connection->atom(name)); };
        window_state state = window->current_state;
        state.maximized = has(x11_atom::net_wm_state_maximized_vert) && has(x11_atom::net_wm_state_maximized_horz);
        state.fullscreen = has(x11_atom::net_wm_state_fullscreen);
        window->hidden = has(x11_atom::net_wm_state_hidden);

        if (state == window->current_state) {
            return;
        }

        window->current_state = state;
        window->remember_placement();

        if (window->options.on_state) {
            invoke_callback(window->options.on_state, state);
        }
    });
}

void x11_window::read_frame_extents() {
    const auto cookie = xcb_get_property(display->connection, 0, window, display->atom(x11_atom::net_frame_extents), XCB_ATOM_CARDINAL, 0, 4);
    display->expect(cookie.sequence, [connection = display.get(), id = window](void* data, xcb_generic_error_t*) {
        auto* window = connection->find_window(id);
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (!window) {
            return;
        }

        window->frame_extents = {};

        if (reply && reply->type == XCB_ATOM_CARDINAL && xcb_get_property_value_length(reply) >= 16) {
            std::memcpy(window->frame_extents.data(), xcb_get_property_value(reply), 16);
        }

        window_state state = window->current_state;
        state.server_decorated = window->options.decorations && connection->window_manager() &&
                                 std::ranges::any_of(window->frame_extents, [](std::uint32_t extent) { return extent > 0; });

        if (state == window->current_state) {
            return;
        }

        window->current_state = state;

        if (window->options.on_state) {
            invoke_callback(window->options.on_state, state);
        }
    });
}

void x11_window::read_allowed_actions() {
    const auto defaults = [](const x11_display& connection) {
        return window_actions{
            .maximize = connection.supports(x11_atom::net_wm_state_maximized_vert) && connection.supports(x11_atom::net_wm_state_maximized_horz),
            .minimize = connection.window_manager(),
            .fullscreen = connection.supports(x11_atom::net_wm_state_fullscreen),
            .window_menu = connection.supports(x11_atom::gtk_show_window_menu),
        };
    };

    if (!display->supports(x11_atom::net_wm_allowed_actions)) {
        update_actions(defaults(*display));
        return;
    }

    const auto cookie = xcb_get_property(display->connection, 0, window, display->atom(x11_atom::net_wm_allowed_actions), XCB_ATOM_ATOM, 0, 64);
    display->expect(cookie.sequence, [connection = display.get(), id = window, defaults](void* data, xcb_generic_error_t*) {
        auto* window = connection->find_window(id);
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (!window) {
            return;
        }

        window_actions actions = defaults(*connection);

        // Window managers set the property once they manage the window.
        if (reply && reply->type == XCB_ATOM_ATOM) {
            const std::span<const xcb_atom_t> values{
                static_cast<const xcb_atom_t*>(xcb_get_property_value(reply)), static_cast<std::size_t>(xcb_get_property_value_length(reply)) / 4
            };
            const auto has = [&](x11_atom name) { return std::ranges::contains(values, connection->atom(name)); };
            actions.maximize = has(x11_atom::net_wm_action_maximize_horz) && has(x11_atom::net_wm_action_maximize_vert);
            actions.minimize = has(x11_atom::net_wm_action_minimize);
            actions.fullscreen = has(x11_atom::net_wm_action_fullscreen);
        }

        window->update_actions(actions);
    });
}

void x11_window::update_actions(window_actions actions) {
    if (std::exchange(offered_actions, actions) == actions) {
        return;
    }

    if (is_configured && options.on_actions) {
        invoke_callback(options.on_actions, actions);
    }
}

void x11_window::report_monitors() {
    std::vector<std::string> names = monitors_under(*display, root_rect());

    if (names == shown_on) {
        return;
    }

    shown_on = names;

    if (is_configured && options.on_monitors) {
        invoke_callback(options.on_monitors, std::move(names));
    }
}

x11_popup::~x11_popup() {
    if (!display) {
        return;
    }

    const bool top = !display->grabs.empty() && display->grabs.back() == this;
    std::erase(display->grabs, this);
    forget();
    xcb_destroy_window(display->connection, window);

    if (grabbing && top) {
        if (!display->grabs.empty()) {
            display->grabs.back()->grab();
        } else {
            display->ungrab_pointer();
            xcb_ungrab_keyboard(display->connection, display->current_time());
        }
    }

    display->update_keyboard_target();
    display->flush();
}

void x11_popup::place(rect anchor, aqr::size size) {
    const float scale = parent->current_scale;
    const rect root_anchor{
        static_cast<float>(parent->root_x) + anchor.x * scale,
        static_cast<float>(parent->root_y) + anchor.y * scale,
        anchor.width * scale,
        anchor.height * scale,
    };
    const aqr::size pixels{static_cast<float>(to_pixels(size.width, scale)), static_cast<float>(to_pixels(size.height, scale))};
    const point center{root_anchor.x + root_anchor.width / 2, root_anchor.y + root_anchor.height / 2};
    rect bounds{0, 0, static_cast<float>(display->screen->width_in_pixels), static_cast<float>(display->screen->height_in_pixels)};

    for (const auto& monitor : display->monitor_list) {
        const rect area{static_cast<float>(monitor.x), static_cast<float>(monitor.y), static_cast<float>(monitor.width), static_cast<float>(monitor.height)};

        if (contains(area, center)) {
            bounds = area;
            break;
        }
    }

    const auto placed_at = place_popup(root_anchor, pixels, {options.offset.x * scale, options.offset.y * scale}, options.side, options.direction, bounds);
    root_x = placed_at.x;
    root_y = placed_at.y;
    pixel_width = static_cast<int>(pixels.width);
    pixel_height = static_cast<int>(pixels.height);
    placed = {static_cast<float>(root_x - parent->root_x) / scale, static_cast<float>(root_y - parent->root_y) / scale};
}

void x11_popup::reposition(rect anchor, point offset, aqr::size size) {
    const aqr::size before = logical_size();
    options.offset = offset;
    options.anchor = anchor;
    place(anchor, size);
    const std::uint32_t values[] = {
        static_cast<std::uint32_t>(root_x), static_cast<std::uint32_t>(root_y), static_cast<std::uint32_t>(pixel_width), static_cast<std::uint32_t>(pixel_height)
    };
    xcb_configure_window(
        display->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values
    );
    display->flush();
    const aqr::size after = logical_size();

    if ((after.width != before.width || after.height != before.height) && options.on_resize) {
        invoke_callback(options.on_resize, after);
    }
}

void x11_popup::grab() {
    grabbing = true;
    auto attempt = std::make_shared<std::function<void(int)>>();
    *attempt = [connection = display.get(), id = window, attempt](int remaining) {
        auto* popup = dynamic_cast<x11_popup*>(connection->find(id));

        if (!popup || connection->grabs.empty() || connection->grabs.back() != popup) {
            return;
        }

        const auto retry = [connection, id, attempt, remaining](bool succeeded) {
            if (!succeeded && remaining > 1 && connection->find(id)) {
                (*attempt)(remaining - 1);
            }
        };

        if (connection->xinput.present) {
            const auto mask = connection->xi_pointer_mask(false);
            const auto cookie = xcb_input_xi_grab_device(
                connection->connection, id, connection->current_time(), XCB_NONE, connection->pointer_device, XCB_INPUT_GRAB_MODE_22_ASYNC,
                XCB_INPUT_GRAB_MODE_22_ASYNC, 1, static_cast<std::uint16_t>(mask.size()), mask.data()
            );
            connection->expect(cookie.sequence, [retry](void* data, xcb_generic_error_t*) {
                const auto* reply = static_cast<const xcb_input_xi_grab_device_reply_t*>(data);
                retry(reply && reply->status == XCB_GRAB_STATUS_SUCCESS);
            });
        } else {
            const auto cookie = xcb_grab_pointer(
                connection->connection, 1, id, static_cast<std::uint16_t>(x11_core_pointer_events), XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE,
                connection->current_time()
            );
            connection->expect(cookie.sequence, [retry](void* data, xcb_generic_error_t*) {
                const auto* reply = static_cast<const xcb_grab_pointer_reply_t*>(data);
                retry(reply && reply->status == XCB_GRAB_STATUS_SUCCESS);
            });
        }

        xcb_grab_keyboard(connection->connection, 1, id, connection->current_time(), XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
        connection->flush();
    };
    (*attempt)(grab_attempts);
}

void x11_popup::send(const mouse_event& event) {
    deliver(options, event);
}

void x11_popup::send(const key_event& event) {
    deliver(options, event);
}

void x11_popup::send(const text_input_event& event) {
    deliver(options, event);
}

void x11_popup::send(const touch_event& event) {
    deliver(options, event);
}

void x11_popup::send(const pan_event& event) {
    deliver(options, event);
}

void x11_popup::send(const pinch_event& event) {
    deliver(options, event);
}

void x11_popup::send_focus(bool focused) {
    if (options.on_focus) {
        invoke_callback(options.on_focus, focused);
    }
}

void x11_popup::send_frame() {
    if (options.on_frame) {
        invoke_callback(options.on_frame);
    }
}

void x11_popup::closed() {
    if (options.on_close) {
        invoke_callback(options.on_close);
    }
}

void x11_popup::became_configured() {
    if (options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }
}

void x11_popup::configured(int x, int y, int width, int height, bool) {
    const bool resized = width != pixel_width || height != pixel_height;
    pixel_width = std::max(1, width);
    pixel_height = std::max(1, height);
    moved(x, y);

    if (resized && is_configured && options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }
}

void x11_popup::scale_changed(float scale) {
    current_scale = scale;

    if (options.on_scale) {
        invoke_callback(options.on_scale, scale);
    }

    for (const auto& [id, surface] : display->surfaces) {
        if (surface->parent_surface() == this) {
            surface->scale_changed(scale);
        }
    }
}

void x11_display::dismiss_grabs() {
    std::vector<xcb_window_t> chain;

    for (auto* popup : grabs | std::views::reverse) {
        chain.push_back(popup->window);
    }

    for (const xcb_window_t id : chain) {
        if (auto* popup = dynamic_cast<x11_popup*>(find(id))) {
            popup->closed();
        }
    }
}

bool x11_display::grab_click(xcb_window_t window, point position) {
    if (grabs.empty()) {
        return false;
    }

    const auto* surface = find(window);

    for (auto* popup : grabs) {
        if (popup == surface) {
            const aqr::size size = popup->logical_size();
            return position.x < 0 || position.y < 0 || position.x >= size.width || position.y >= size.height;
        }
    }

    return true;
}

std::expected<std::unique_ptr<popup_backend>, std::string> x11_surface::make_popup(native_popup_options options) {
    if (xcb_connection_has_error(display->connection)) {
        return std::unexpected(display->connection_error());
    }

    auto popup = std::make_unique<x11_popup>();
    popup->display = display;
    popup->parent = this;
    popup->current_scale = current_scale;
    popup->monitor = monitor;
    popup->options = std::move(options);
    popup->place(popup->options.anchor, popup->options.size);

    xcb_connection_t* connection = display->connection;
    const bool alpha = display->composited && display->argb_visual;
    popup->visual = alpha ? display->argb_visual : display->screen->root_visual;
    popup->depth = alpha ? 32 : display->screen->root_depth;
    popup->window = xcb_generate_id(connection);
    const std::uint32_t values[] = {
        XCB_BACK_PIXMAP_NONE,
        0,
        1,
        display->core_event_mask(popup->takes_pointer()),
        alpha ? display->argb_colormap : display->screen->default_colormap,
    };
    xcb_create_window(
        connection, popup->depth, popup->window, display->root, static_cast<std::int16_t>(popup->root_x), static_cast<std::int16_t>(popup->root_y),
        static_cast<std::uint16_t>(popup->pixel_width), static_cast<std::uint16_t>(popup->pixel_height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, popup->visual,
        XCB_CW_BACK_PIXMAP | XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values
    );

    const xcb_atom_t type = display->atom(popup->takes_pointer() ? x11_atom::net_wm_window_type_popup_menu : x11_atom::net_wm_window_type_tooltip);
    display->set_atoms(popup->window, display->atom(x11_atom::net_wm_window_type), std::span(&type, 1));

    if (const auto* top = dynamic_cast<const x11_window*>(this)) {
        xcb_icccm_set_wm_transient_for(connection, popup->window, top->window);
    } else if (const auto* above = dynamic_cast<const x11_popup*>(this)) {
        xcb_icccm_set_wm_transient_for(connection, popup->window, above->window);
    }

    if (popup->takes_pointer()) {
        display->select_input(popup->window, true, true);
    } else if (display->shape.present) {
        xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, popup->window, 0, 0, 0, nullptr);
    }

    if (display->present.present) {
        popup->present_event = xcb_generate_id(connection);
        xcb_present_select_input(
            connection, popup->present_event, popup->window, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY
        );
    }

    display->surfaces.emplace(popup->window, popup.get());
    xcb_map_window(connection, popup->window);

    if (popup->options.grab) {
        display->grabs.push_back(popup.get());
        popup->grab();
        display->update_keyboard_target();
    }

    display->flush();
    return popup;
}

x11_child::~x11_child() {
    if (display) {
        xcb_destroy_window(display->connection, window);
        display->flush();
    }
}

void x11_child::place(rect bounds) {
    const float scale = parent->scale();
    const auto left = static_cast<int>(std::lround(bounds.x * scale));
    const auto top = static_cast<int>(std::lround(bounds.y * scale));
    const auto width = static_cast<int>(std::lround((bounds.x + bounds.width) * scale)) - left;
    const auto height = static_cast<int>(std::lround((bounds.y + bounds.height) * scale)) - top;

    if (width <= 0 || height <= 0) {
        hide();
        return;
    }

    const std::uint32_t values[] = {
        static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(top), static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)
    };
    xcb_configure_window(
        display->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values
    );

    if (!shown) {
        xcb_map_window(display->connection, window);
        shown = true;
    }

    display->flush();
}

void x11_child::hide() {
    if (!shown) {
        return;
    }

    xcb_unmap_window(display->connection, window);
    shown = false;
    display->flush();
}

std::expected<std::unique_ptr<child_surface_backend>, std::string> x11_surface::make_child(const surface_backend& backend) {
    if (xcb_connection_has_error(display->connection)) {
        return std::unexpected(display->connection_error());
    }

    auto child = std::make_unique<x11_child>();
    child->display = display;
    child->parent = &backend;
    child->window = xcb_generate_id(display->connection);
    // Pointer events pass to the parent, since the child selects none.
    const std::uint32_t values[] = {XCB_BACK_PIXMAP_NONE, 0};
    xcb_create_window(
        display->connection, XCB_COPY_FROM_PARENT, child->window, window, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
        XCB_CW_BACK_PIXMAP | XCB_CW_EVENT_MASK, values
    );
    display->flush();
    return child;
}

std::expected<std::unique_ptr<window_backend>, std::string> x11_display::create_window(native_window_options options, const window_backend* parent) {
    if (xcb_connection_has_error(connection)) {
        return std::unexpected(connection_error());
    }

    auto window = std::make_unique<x11_window>();
    window->display = shared_from_this();
    window->options = std::move(options);
    window->options.parent = nullptr;
    const auto* parent_window = dynamic_cast<const x11_window*>(parent);
    window->parent_window = parent_window ? parent_window->window : XCB_NONE;
    window->current_scale = parent_window ? parent_window->current_scale : initial_scale();
    window->monitor = parent_window ? parent_window->monitor : std::nullopt;
    window->normal_size = window->options.size;

    if (!window->options.session_name.empty() && !window->options.app_id.empty()) {
        window->placements = placement_store(window->options.app_id);

        if (window->placements && !window->placements->live.insert(window->options.session_name).second) {
            window->placements = nullptr;
        }

        if (window->placements) {
            const auto found = window->placements->placements.find(window->options.session_name);

            if (found != window->placements->placements.end()) {
                window->restore_placement(found->second, parent_window);
            }
        }
    }

    window->pixel_width = to_pixels(window->normal_size.width, window->current_scale);
    window->pixel_height = to_pixels(window->normal_size.height, window->current_scale);

    if (!window->user_position && parent_window) {
        window->root_x = parent_window->root_x + (parent_window->pixel_width - window->pixel_width) / 2;
        window->root_y = parent_window->root_y + (parent_window->pixel_height - window->pixel_height) / 2;
    }

    window->normal_x = window->root_x;
    window->normal_y = window->root_y;
    const bool alpha = composited && argb_visual;
    window->visual = alpha ? argb_visual : screen->root_visual;
    window->depth = alpha ? 32 : screen->root_depth;
    window->window = xcb_generate_id(connection);
    const xcb_window_t id = window->window;
    const std::uint32_t values[] = {
        XCB_BACK_PIXMAP_NONE,
        0,
        XCB_GRAVITY_NORTH_WEST,
        core_event_mask(true),
        alpha ? argb_colormap : screen->default_colormap,
    };
    xcb_create_window(
        connection, window->depth, id, root, static_cast<std::int16_t>(window->root_x), static_cast<std::int16_t>(window->root_y),
        static_cast<std::uint16_t>(window->pixel_width), static_cast<std::uint16_t>(window->pixel_height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, window->visual,
        XCB_CW_BACK_PIXMAP | XCB_CW_BORDER_PIXEL | XCB_CW_BIT_GRAVITY | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values
    );

    window->set_title(window->options.title);
    const std::string program = window->options.app_id.empty() ? std::string("aquaritk") : window->options.app_id;
    const std::string wm_class = program + '\0' + program + '\0';
    xcb_icccm_set_wm_class(connection, id, static_cast<std::uint32_t>(wm_class.size()), wm_class.data());

    const std::array<xcb_atom_t, 2> protocols = {atom(x11_atom::wm_delete_window), atom(x11_atom::net_wm_ping)};
    set_atoms(id, atom(x11_atom::wm_protocols), protocols);
    const std::uint32_t pid = static_cast<std::uint32_t>(getpid());
    set_cardinals(id, atom(x11_atom::net_wm_pid), std::span(&pid, 1));
    std::array<char, 256> host{};

    if (gethostname(host.data(), host.size() - 1) == 0) {
        set_property(id, XCB_ATOM_WM_CLIENT_MACHINE, XCB_ATOM_STRING, 8, std::as_bytes(std::span(host.data(), std::strlen(host.data()))));
    }

    xcb_icccm_wm_hints_t hints{};
    xcb_icccm_wm_hints_set_input(&hints, 1);
    xcb_icccm_wm_hints_set_normal(&hints);
    xcb_icccm_set_wm_hints(connection, id, &hints);
    window->apply_size_hints();

    if (!window->options.tag.empty()) {
        set_property(id, atom(x11_atom::wm_window_role), XCB_ATOM_STRING, 8, std::as_bytes(std::span(window->options.tag)));
    }

    const xcb_atom_t type = atom(parent_window ? x11_atom::net_wm_window_type_dialog : x11_atom::net_wm_window_type_normal);
    set_atoms(id, atom(x11_atom::net_wm_window_type), std::span(&type, 1));

    if (parent_window) {
        xcb_icccm_set_wm_transient_for(connection, id, parent_window->window);
    }

    std::vector<xcb_atom_t> states;

    if (window->options.modal && parent_window) {
        states.push_back(atom(x11_atom::net_wm_state_modal));
    }

    if (window->start_maximized) {
        states.push_back(atom(x11_atom::net_wm_state_maximized_vert));
        states.push_back(atom(x11_atom::net_wm_state_maximized_horz));
    }

    if (window->start_fullscreen) {
        states.push_back(atom(x11_atom::net_wm_state_fullscreen));
    }

    if (!states.empty()) {
        set_atoms(id, atom(x11_atom::net_wm_state), states);
    }

    if (!window->options.decorations) {
        window->apply_decorations();
    }

    set_atoms(id, atom(x11_atom::xdnd_aware), std::span(&xdnd_version, 1));

    if (user_time != 0) {
        set_cardinals(id, atom(x11_atom::net_wm_user_time), std::span(&user_time, 1));
    }

    select_input(id, true, true);

    if (present.present) {
        window->present_event = xcb_generate_id(connection);
        xcb_present_select_input(connection, window->present_event, id, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);
    }

    if (supports(x11_atom::net_request_frame_extents)) {
        send_root_message(id, x11_atom::net_request_frame_extents, {});
    }

    window->offered_actions = {
        .maximize = window_manager() && supports(x11_atom::net_wm_state_maximized_vert),
        .minimize = window_manager(),
        .fullscreen = window_manager() && supports(x11_atom::net_wm_state_fullscreen),
        .window_menu = supports(x11_atom::gtk_show_window_menu),
    };
    surfaces.emplace(id, window.get());

    if (const auto offset = window->options.follow_drag; offset && drag_source && !drag_source->carried) {
        carry(*window, *offset);
    }

    xcb_map_window(connection, id);
    window->read_allowed_actions();
    flush();
    return window;
}

x11_layer_surface::~x11_layer_surface() {
    if (!display) {
        return;
    }

    forget();
    xcb_destroy_window(display->connection, window);
    display->flush();
}

void x11_layer_surface::activate() {
    if (options.settings.keyboard == layer_keyboard::none) {
        return;
    }

    xcb_set_input_focus(display->connection, XCB_INPUT_FOCUS_PARENT, window, display->current_time());
    display->flush();
}

rect x11_layer_surface::to_desktop(rect logical) const {
    return to_root(logical);
}

point x11_layer_surface::from_desktop(point desktop) const {
    return from_root(desktop);
}

void x11_layer_surface::set_settings(const layer_settings& settings) {
    const layer_settings previous = std::exchange(options.settings, settings);

    if (settings == previous) {
        return;
    }

    if (settings.layer != previous.layer) {
        apply_layer();
    }

    if (settings.keyboard != previous.keyboard) {
        apply_keyboard();
    }

    if (settings.click_through != previous.click_through) {
        apply_input_shape();
    }

    place();
    display->flush();
}

void x11_layer_surface::request_size(aqr::size size) {
    if (size.width == requested.width && size.height == requested.height) {
        return;
    }

    requested = size;
    place();
    display->flush();
}

const x11_monitor* x11_layer_surface::chosen_monitor() const {
    const auto& listed = display->monitor_list;

    if (const auto named = std::ranges::find(listed, options.monitor, [](const x11_monitor& shown) { return shown.info.name; });
        !options.monitor.empty() && named != listed.end()) {
        return &*named;
    }

    if (const auto primary = std::ranges::find_if(listed, &x11_monitor::primary); primary != listed.end()) {
        return &*primary;
    }

    return listed.empty() ? nullptr : &listed.front();
}

void x11_layer_surface::monitors_changed() {
    const auto& listed = display->monitor_list;
    const bool gone = !placed_on.empty() && std::ranges::none_of(listed, [this](const x11_monitor& shown) { return shown.info.name == placed_on; });

    if (gone && options.on_close) {
        invoke_callback(options.on_close);
        return;
    }

    place();
    display->flush();
}

void x11_layer_surface::place() {
    const x11_monitor* shown = chosen_monitor();
    const auto screen_width = static_cast<int>(display->screen->width_in_pixels);
    const auto screen_height = static_cast<int>(display->screen->height_in_pixels);
    const int area_x = shown ? shown->x : 0;
    const int area_y = shown ? shown->y : 0;
    const int area_width = shown ? shown->width : screen_width;
    const int area_height = shown ? shown->height : screen_height;
    const float scale = shown ? shown->info.scale : display->initial_scale();
    placed_on = shown ? shown->info.name : std::string();
    monitor = shown ? std::optional(static_cast<std::size_t>(shown - display->monitor_list.data())) : std::nullopt;

    if (scale != current_scale) {
        if (is_configured) {
            scale_changed(scale);
        } else {
            current_scale = scale;
        }
    }

    const auto& anchors = options.settings.anchors;
    const auto& margins = options.settings.margins;
    const auto pixels = [scale](float value) { return static_cast<int>(std::lround(value * scale)); };
    const int left = pixels(margins.left);
    const int right = pixels(margins.right);
    const int top = pixels(margins.top);
    const int bottom = pixels(margins.bottom);
    const int width = anchors.left && anchors.right ? std::max(1, area_width - left - right) : to_pixels(requested.width, scale);
    const int height = anchors.top && anchors.bottom ? std::max(1, area_height - top - bottom) : to_pixels(requested.height, scale);
    const auto along = [](bool start, bool end, int origin, int extent, int size, int before, int after) {
        if (start) {
            return origin + before;
        }

        if (end) {
            return origin + extent - size - after;
        }

        return origin + (extent - size) / 2;
    };
    const int x = along(anchors.left, anchors.right, area_x, area_width, width, left, right);
    const int y = along(anchors.top, anchors.bottom, area_y, area_height, height, top, bottom);
    const bool resized = width != pixel_width || height != pixel_height;
    pixel_width = width;
    pixel_height = height;
    root_x = x;
    root_y = y;

    // Window managers keep a dock where its size hints place it, at the size they fix.
    xcb_size_hints_t hints{};
    xcb_icccm_size_hints_set_position(&hints, 1, x, y);
    xcb_icccm_size_hints_set_size(&hints, 1, width, height);
    xcb_icccm_size_hints_set_min_size(&hints, width, height);
    xcb_icccm_size_hints_set_max_size(&hints, width, height);
    xcb_icccm_set_wm_normal_hints(display->connection, window, &hints);
    const std::uint32_t values[] = {static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values);
    apply_strut();

    if (resized && is_configured && options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }

    report_monitors();
}

void x11_layer_surface::apply_strut() {
    const auto& settings = options.settings;
    const auto& anchors = settings.anchors;
    const auto& margins = settings.margins;
    const bool vertical_edge = anchors.top != anchors.bottom && anchors.left == anchors.right;
    const bool horizontal_edge = anchors.left != anchors.right && anchors.top == anchors.bottom;
    float zone = settings.exclusive_zone;

    if (settings.auto_exclusive_zone) {
        const aqr::size size = logical_size();
        zone = vertical_edge ? size.height : horizontal_edge ? size.width
                                                             : 0;
    }

    const xcb_atom_t partial = display->atom(x11_atom::net_wm_strut_partial);
    const xcb_atom_t plain = display->atom(x11_atom::net_wm_strut);

    if (!(zone > 0) || (!vertical_edge && !horizontal_edge)) {
        xcb_delete_property(display->connection, window, partial);
        xcb_delete_property(display->connection, window, plain);
        return;
    }

    // Struts count from the root window's edges, and reserve the margin as compositors do.
    const auto pixels = [this](float value) { return static_cast<std::uint32_t>(std::lround(value * current_scale)); };
    const x11_monitor* shown = chosen_monitor();
    const auto screen_width = static_cast<std::uint32_t>(display->screen->width_in_pixels);
    const auto screen_height = static_cast<std::uint32_t>(display->screen->height_in_pixels);
    const auto area_x = static_cast<std::uint32_t>(shown ? shown->x : 0);
    const auto area_y = static_cast<std::uint32_t>(shown ? shown->y : 0);
    const auto area_right = shown ? static_cast<std::uint32_t>(shown->x + shown->width) : screen_width;
    const auto area_bottom = shown ? static_cast<std::uint32_t>(shown->y + shown->height) : screen_height;
    const auto first_x = static_cast<std::uint32_t>(root_x);
    const auto last_x = static_cast<std::uint32_t>(root_x + pixel_width - 1);
    const auto first_y = static_cast<std::uint32_t>(root_y);
    const auto last_y = static_cast<std::uint32_t>(root_y + pixel_height - 1);
    // Left, right, top and bottom widths, then the start and end of each along its edge.
    std::array<std::uint32_t, 12> strut{};

    if (anchors.top && vertical_edge) {
        strut[2] = area_y + pixels(zone + margins.top);
        strut[8] = first_x;
        strut[9] = last_x;
    } else if (anchors.bottom && vertical_edge) {
        strut[3] = screen_height - area_bottom + pixels(zone + margins.bottom);
        strut[10] = first_x;
        strut[11] = last_x;
    } else if (anchors.left) {
        strut[0] = area_x + pixels(zone + margins.left);
        strut[4] = first_y;
        strut[5] = last_y;
    } else {
        strut[1] = screen_width - area_right + pixels(zone + margins.right);
        strut[6] = first_y;
        strut[7] = last_y;
    }

    display->set_cardinals(window, partial, strut);
    display->set_cardinals(window, plain, std::span(strut).first(4));
}

void x11_layer_surface::apply_layer() {
    const auto value = options.settings.layer;
    const bool below = value == shell_layer::background || value == shell_layer::bottom;

    if (!mapped) {
        return;
    }

    if (!display->window_manager()) {
        const std::uint32_t mode = below ? XCB_STACK_MODE_BELOW : XCB_STACK_MODE_ABOVE;
        xcb_configure_window(display->connection, window, XCB_CONFIG_WINDOW_STACK_MODE, &mode);
        return;
    }

    const auto change = [this](bool add, x11_atom state) {
        display->send_root_message(window, x11_atom::net_wm_state, {add ? 1u : 0u, display->atom(state), 0, source_application, 0});
    };
    change(!below, x11_atom::net_wm_state_above);
    change(below, x11_atom::net_wm_state_below);
}

void x11_layer_surface::apply_keyboard() {
    xcb_icccm_wm_hints_t hints{};
    xcb_icccm_wm_hints_set_input(&hints, options.settings.keyboard == layer_keyboard::none ? 0 : 1);
    xcb_icccm_wm_hints_set_normal(&hints);
    xcb_icccm_set_wm_hints(display->connection, window, &hints);

    if (mapped && options.settings.keyboard == layer_keyboard::exclusive) {
        activate();
    }
}

void x11_layer_surface::apply_input_shape() {
    if (!display->shape.present) {
        return;
    }

    if (options.settings.click_through) {
        xcb_shape_rectangles(display->connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, window, 0, 0, 0, nullptr);
    } else {
        xcb_shape_mask(display->connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, window, 0, 0, XCB_NONE);
    }
}

void x11_layer_surface::report_monitors() {
    std::vector<std::string> names = monitors_under(*display, root_rect());

    if (names == shown_on) {
        return;
    }

    shown_on = names;

    if (is_configured && options.on_monitors) {
        invoke_callback(options.on_monitors, std::move(names));
    }
}

void x11_layer_surface::send(const mouse_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send(const key_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send(const text_input_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send(const touch_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send(const pan_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send(const pinch_event& event) {
    deliver(options, event);
}

void x11_layer_surface::send_focus(bool focused) {
    if (options.on_focus) {
        invoke_callback(options.on_focus, focused);
    }
}

void x11_layer_surface::send_frame() {
    if (options.on_frame) {
        invoke_callback(options.on_frame);
    }
}

void x11_layer_surface::became_configured() {
    track_root_position();

    if (options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }

    apply_layer();
    shown_on.clear();
    report_monitors();

    if (options.settings.keyboard == layer_keyboard::exclusive) {
        activate();
    }
}

void x11_layer_surface::configured(int x, int y, int width, int height, bool root_position) {
    const bool resized = width != pixel_width || height != pixel_height;
    pixel_width = std::max(1, width);
    pixel_height = std::max(1, height);

    if (root_position) {
        moved(x, y);
    } else {
        track_root_position();
    }

    if (resized && is_configured && options.on_resize) {
        invoke_callback(options.on_resize, logical_size());
    }

    report_monitors();
}

void x11_layer_surface::scale_changed(float scale) {
    current_scale = scale;

    if (options.on_scale) {
        invoke_callback(options.on_scale, scale);
    }

    for (const auto& [id, surface] : display->surfaces) {
        if (surface->parent_surface() == this) {
            surface->scale_changed(scale);
        }
    }

    if (text_input) {
        display->text_input_changed(*this);
    }
}

std::expected<std::unique_ptr<layer_surface_backend>, std::string> x11_display::create_layer_surface(native_layer_options options) {
    if (xcb_connection_has_error(connection)) {
        return std::unexpected(connection_error());
    }

    auto shown = std::make_unique<x11_layer_surface>();
    shown->display = shared_from_this();
    shown->options = std::move(options);
    shown->requested = shown->options.size;
    const x11_monitor* placed = shown->chosen_monitor();
    shown->current_scale = placed ? placed->info.scale : initial_scale();

    const bool alpha = composited && argb_visual;
    shown->visual = alpha ? argb_visual : screen->root_visual;
    shown->depth = alpha ? 32 : screen->root_depth;
    shown->window = xcb_generate_id(connection);
    const xcb_window_t id = shown->window;
    const std::uint32_t values[] = {
        XCB_BACK_PIXMAP_NONE,
        0,
        XCB_GRAVITY_NORTH_WEST,
        core_event_mask(true),
        alpha ? argb_colormap : screen->default_colormap,
    };
    xcb_create_window(
        connection, shown->depth, id, root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, shown->visual,
        XCB_CW_BACK_PIXMAP | XCB_CW_BORDER_PIXEL | XCB_CW_BIT_GRAVITY | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values
    );

    const std::string name = shown->options.layer_namespace.empty() ? std::string("aquaritk") : shown->options.layer_namespace;
    set_text(id, atom(x11_atom::net_wm_name), name);
    set_property(id, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, latin1_bytes(name));
    const std::string wm_class = name + '\0' + "aquaritk" + '\0';
    xcb_icccm_set_wm_class(connection, id, static_cast<std::uint32_t>(wm_class.size()), wm_class.data());
    const std::uint32_t pid = static_cast<std::uint32_t>(getpid());
    set_cardinals(id, atom(x11_atom::net_wm_pid), std::span(&pid, 1));

    const xcb_atom_t type = atom(shown->options.settings.layer == shell_layer::background ? x11_atom::net_wm_window_type_desktop : x11_atom::net_wm_window_type_dock);
    set_atoms(id, atom(x11_atom::net_wm_window_type), std::span(&type, 1));
    const bool below = shown->options.settings.layer == shell_layer::background || shown->options.settings.layer == shell_layer::bottom;
    const std::array<xcb_atom_t, 4> states = {
        atom(x11_atom::net_wm_state_sticky),
        atom(x11_atom::net_wm_state_skip_taskbar),
        atom(x11_atom::net_wm_state_skip_pager),
        atom(below ? x11_atom::net_wm_state_below : x11_atom::net_wm_state_above),
    };
    set_atoms(id, atom(x11_atom::net_wm_state), states);
    // EWMH uses 0xffffffff to place a window on all desktops.
    const std::uint32_t desktop = 0xffffffff;
    set_cardinals(id, atom(x11_atom::net_wm_desktop), std::span(&desktop, 1));
    const std::array<std::uint32_t, 5> motif = {motif_decorations_flag, 0, 0, 0, 0};
    set_property(id, atom(x11_atom::motif_wm_hints), atom(x11_atom::motif_wm_hints), 32, std::as_bytes(std::span(motif)));
    shown->apply_keyboard();
    select_input(id, true, true);

    if (present.present) {
        shown->present_event = xcb_generate_id(connection);
        xcb_present_select_input(connection, shown->present_event, id, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);
    }

    surfaces.emplace(id, shown.get());
    shown->place();
    shown->apply_input_shape();
    xcb_map_window(connection, id);
    flush();
    return shown;
}
}
