module;

#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xinput.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

constexpr std::uint32_t xdnd_version = 5;
// XdndEnter needs version 3 for its type list.
constexpr std::uint32_t oldest_xdnd_version = 3;
constexpr auto listing_time = std::chrono::seconds(1);
constexpr auto finish_timeout = std::chrono::seconds(5);
constexpr int deepest_target = 6;
// _NET_MOVERESIZE_WINDOW flags: static gravity, x and y, from an application.
constexpr std::uint32_t move_flags = 10 | 1 << 8 | 1 << 9 | 1 << 12;

std::uint32_t pack_position(int x, int y) {
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(x)) << 16 | static_cast<std::uint16_t>(y);
}

}

drop_action x11_drop_action(const x11_display& display, xcb_atom_t value) {
    if (value == display.atom(x11_atom::xdnd_action_copy)) {
        return drop_action::copy;
    }

    if (value == display.atom(x11_atom::xdnd_action_move)) {
        return drop_action::move;
    }

    if (value == display.atom(x11_atom::xdnd_action_link)) {
        return drop_action::link;
    }

    return drop_action::none;
}

xcb_atom_t x11_action_atom(const x11_display& display, drop_action action) {
    switch (action) {
    case drop_action::copy:
        return display.atom(x11_atom::xdnd_action_copy);
    case drop_action::move:
        return display.atom(x11_atom::xdnd_action_move);
    case drop_action::link:
        return display.atom(x11_atom::xdnd_action_link);
    default:
        return XCB_NONE;
    }
}

void x11_display::handle_xdnd(const xcb_client_message_event_t& event) {
    if (event.format != 32) {
        return;
    }

    if (event.type == atom(x11_atom::xdnd_enter)) {
        drop_enter(event);
    } else if (event.type == atom(x11_atom::xdnd_position)) {
        drop_position(event);
    } else if (event.type == atom(x11_atom::xdnd_leave)) {
        if (drop && drop->source == event.data.data32[0]) {
            drop_leave();
        }
    } else if (event.type == atom(x11_atom::xdnd_drop)) {
        drop_drop(event);
    } else if (event.type == atom(x11_atom::xdnd_status)) {
        drag_status(event);
    } else if (event.type == atom(x11_atom::xdnd_finished)) {
        drag_finished(event);
    }
}

void x11_display::drop_enter(const xcb_client_message_event_t& event) {
    const auto& data = event.data.data32;
    const std::uint32_t version = data[1] >> 24;

    if (drop) {
        drop_leave();
    }

    if (!find_window(event.window) || version < oldest_xdnd_version) {
        return;
    }

    auto entered = std::make_shared<x11_drop>();
    entered->source = data[0];
    entered->version = std::min(version, xdnd_version);
    entered->target = event.window;
    drop = entered;
    const auto known = [this, weak = std::weak_ptr(entered)](std::vector<xcb_atom_t> types) {
        const auto current = weak.lock();

        if (!current || current != drop) {
            return;
        }

        current->types = std::move(types);
        std::vector<xcb_get_atom_name_cookie_t> cookies;

        for (const auto type : current->types) {
            cookies.push_back(xcb_get_atom_name(connection, type));
        }

        for (const auto cookie : cookies) {
            if (auto* reply = xcb_get_atom_name_reply(connection, cookie, nullptr)) {
                current->mime_types.emplace_back(xcb_get_atom_name_name(reply), static_cast<std::size_t>(xcb_get_atom_name_name_length(reply)));
                std::free(reply);
            }
        }

        current->types_known = true;
        current->files = std::ranges::contains(current->types, atom(x11_atom::text_uri_list)) || std::ranges::contains(current->types, atom(x11_atom::portal_files));

        if (std::ranges::contains(current->types, atom(x11_atom::text_uri_list))) {
            current->listing = true;
            current->listing_deadline = std::chrono::steady_clock::now() + listing_time;
            convert(atom(x11_atom::xdnd_selection), atom(x11_atom::text_uri_list), helper, XCB_CURRENT_TIME, [this, weak](std::optional<std::vector<std::byte>> list, xcb_atom_t) {
                const auto read = weak.lock();

                if (!read) {
                    return;
                }

                read->listing = false;
                read->paths = list ? paths_from_uri_list({reinterpret_cast<const char*>(list->data()), list->size()}) : std::vector<std::filesystem::path>();

                if (read->dropped) {
                    finish_drop(*read, std::move(read->paths));
                } else if (!read->listed && read == drop && read->positioned) {
                    list_drop(*read);
                }
            });
        }
    };

    // Version 2 and later list every action the source allows.
    const auto actions = xcb_get_property(connection, 0, entered->source, atom(x11_atom::xdnd_action_list), XCB_ATOM_ATOM, 0, 16);
    expect(actions.sequence, [this, weak = std::weak_ptr(entered)](void* data, xcb_generic_error_t*) {
        const auto current = weak.lock();
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (!current || !reply || reply->type != XCB_ATOM_ATOM) {
            return;
        }

        const std::span values(static_cast<const xcb_atom_t*>(xcb_get_property_value(reply)), static_cast<std::size_t>(xcb_get_property_value_length(reply)) / 4);

        for (const auto value : values) {
            current->source_actions = current->source_actions | x11_drop_action(*this, value);
        }
    });

    if ((data[1] & 1) == 0) {
        std::vector<xcb_atom_t> types;

        for (std::size_t index = 2; index < 5; ++index) {
            if (data[index] != XCB_NONE) {
                types.push_back(data[index]);
            }
        }

        known(std::move(types));
        return;
    }

    const auto listed = xcb_get_property(connection, 0, entered->source, atom(x11_atom::xdnd_type_list), XCB_ATOM_ATOM, 0, 1024);
    expect(listed.sequence, [known](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);
        std::vector<xcb_atom_t> types;

        if (reply && reply->type == XCB_ATOM_ATOM) {
            const auto* values = static_cast<const xcb_atom_t*>(xcb_get_property_value(reply));
            types.assign(values, values + xcb_get_property_value_length(reply) / 4);
        }

        known(std::move(types));
    });
}

void x11_display::drop_position(const xcb_client_message_event_t& event) {
    const auto& data = event.data.data32;

    if (!drop || drop->source != data[0]) {
        return;
    }

    auto* window = find_window(drop->target);
    const int root_x = static_cast<std::int16_t>(data[2] >> 16);
    const int root_y = static_cast<std::int16_t>(data[2] & 0xffff);
    drop->time = data[3] != XCB_CURRENT_TIME ? data[3] : current_time();
    drop->positioned = true;
    drop->proposed = drop->version >= 2 ? x11_drop_action(*this, data[4]) : drop_action::copy;

    if (drop->proposed == drop_action::none) {
        drop->proposed = drop_action::copy;
    }

    if (!window) {
        answer_drop(*drop, std::nullopt);
        return;
    }

    drop->position = window->from_desktop({static_cast<float>(root_x), static_cast<float>(root_y)});

    if (!drop->listed) {
        if (!drop->types_known || drop->listing) {
            answer_drop(*drop, std::nullopt);
            return;
        }

        list_drop(*drop);
        return;
    }

    send_drop_event(*drop, drop_phase::move);
}

void x11_display::list_drop(x11_drop& entered) {
    entered.listed = true;
    send_drop_event(entered, drop_phase::enter);
}

void x11_display::list_late_drops() {
    if (drop && drop->listing && !drop->listed && drop->positioned && drop->listing_deadline <= std::chrono::steady_clock::now()) {
        list_drop(*drop);
    }
}

drop_event x11_drop_event(const x11_drop& drop, drop_phase phase) {
    return {
        .phase = phase,
        .position = drop.position,
        .mime_types = drop.mime_types,
        .files = drop.files,
        .paths = drop.paths,
        .actions = drop.source_actions != drop_action::none ? drop.source_actions : drop.proposed,
        .action = drop.accepted ? drop.action : drop_action::none,
        .request = {},
    };
}

void x11_display::send_drop_event(x11_drop& entered, drop_phase phase) {
    auto* window = find_window(entered.target);
    answer_drop(entered, window ? window->send_drop(x11_drop_event(entered, phase)) : std::nullopt);
}

void x11_display::answer_drop(x11_drop& entered, std::optional<drop_answer> answer) {
    const drop_action allowed = entered.source_actions != drop_action::none ? entered.source_actions | entered.proposed : entered.proposed;
    const drop_action action = answer ? chosen_action(answer->actions & allowed, answer->preferred, entered.proposed) : drop_action::none;
    entered.accepted = action != drop_action::none;
    entered.action = action;

    if (!find(entered.target) && entered.target != XCB_NONE) {
        entered.accepted = false;
    }

    xcb_client_message_event_t status{};
    status.response_type = XCB_CLIENT_MESSAGE;
    status.format = 32;
    status.window = entered.source;
    status.type = atom(x11_atom::xdnd_status);
    status.data.data32[0] = entered.target;
    // Bit 1 asks for positions everywhere, since an empty rectangle follows.
    status.data.data32[1] = (entered.accepted ? 1u : 0u) | 2u;
    status.data.data32[4] = entered.accepted ? x11_action_atom(*this, action) : XCB_NONE;
    xcb_send_event(connection, 0, entered.source, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char*>(&status));
    flush();
}

void x11_display::drop_leave() {
    const auto left = std::exchange(drop, nullptr);

    if (left && left->listed) {
        if (auto* window = find_window(left->target)) {
            window->send_drop(x11_drop_event(*left, drop_phase::leave));
        }
    }
}

void x11_display::drop_drop(const xcb_client_message_event_t& event) {
    const auto& data = event.data.data32;

    if (!drop || drop->source != data[0]) {
        return;
    }

    auto dropped = std::exchange(drop, nullptr);
    dropped->time = data[2] != XCB_CURRENT_TIME ? data[2] : dropped->time;

    if (!dropped->accepted || !find_window(dropped->target)) {
        dropped->taken = false;
        drops.push_back(dropped);
        settle_drop(*dropped);
        return;
    }

    drops.push_back(dropped);
    const bool portal = std::ranges::contains(dropped->types, atom(x11_atom::portal_files));
    const bool listed = std::ranges::contains(dropped->types, atom(x11_atom::text_uri_list));

    if (portal && (sandboxed() || !listed)) {
        retrieve_portal_files(dropped);
    } else if (dropped->listing) {
        dropped->dropped = true;
    } else {
        finish_drop(*dropped, std::move(dropped->paths));
    }
}

void x11_display::retrieve_portal_files(const std::shared_ptr<x11_drop>& dropped) {
    convert(atom(x11_atom::xdnd_selection), atom(x11_atom::portal_files), helper, dropped->time, [this, weak = std::weak_ptr(dropped)](std::optional<std::vector<std::byte>> data, xcb_atom_t) {
        const auto read = weak.lock();

        if (!read) {
            return;
        }

        std::string key = data ? std::string(reinterpret_cast<const char*>(data->data()), data->size()) : std::string();

        while (key.ends_with('\0')) {
            key.pop_back();
        }

        auto* portal = transfers();

        if (key.empty() || !portal) {
            finish_drop(*read, std::move(read->paths));
            return;
        }

        portal->retrieve_files(key, [this, weak](std::vector<std::filesystem::path> paths) {
            if (const auto retrieved = weak.lock()) {
                finish_drop(*retrieved, paths.empty() ? std::move(retrieved->paths) : std::move(paths));
            }
        });
    });
}

void x11_display::finish_drop(x11_drop& dropped, std::vector<std::filesystem::path> paths) {
    const auto found = std::ranges::find_if(drops, [&](const auto& entry) { return entry.get() == &dropped; });

    if (found == drops.end()) {
        return;
    }

    const auto kept = *found;
    dropped.paths = std::move(paths);
    auto* window = find_window(dropped.target);

    if (!window) {
        settle_drop(dropped);
        return;
    }

    auto event = x11_drop_event(dropped, drop_phase::drop);
    const auto open = std::make_shared<bool>(true);
    event.request = [this, weak = std::weak_ptr(kept), open](std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
        detail::require(*open, "Drop data must be requested during the drop callback");
        detail::require(static_cast<bool>(on_data), "A drop request needs a callback");
        const auto requested = weak.lock();

        if (!requested) {
            return;
        }

        std::string target(mime_type);

        if (mime_type == text_mime_type) {
            target.clear();

            for (const auto name : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"}) {
                if (std::ranges::contains(requested->mime_types, name)) {
                    target = name;
                    break;
                }
            }
        }

        if (target.empty() || !std::ranges::contains(requested->mime_types, target)) {
            invoke_callback(on_data, std::nullopt);
            return;
        }

        ++requested->pending_requests;
        convert(atom(x11_atom::xdnd_selection), intern(target), helper, requested->time, [this, weak, on_data = std::move(on_data)](std::optional<std::vector<std::byte>> data, xcb_atom_t) {
            if (const auto answered = weak.lock()) {
                --answered->pending_requests;
                settle_drop(*answered);
            }

            invoke_callback(on_data, std::move(data));
        });
    };

    dropped.delivering = true;

    dropped.taken = window->send_drop(event).has_value();

    *open = false;
    dropped.delivering = false;
    settle_drop(dropped);
}

void x11_display::settle_drop(x11_drop& dropped) {
    if (dropped.delivering || (dropped.taken && dropped.pending_requests > 0)) {
        return;
    }

    const auto found = std::ranges::find_if(drops, [&](const auto& entry) { return entry.get() == &dropped; });

    if (found == drops.end()) {
        return;
    }

    const auto kept = std::move(*found);
    drops.erase(found);
    xcb_client_message_event_t finished{};
    finished.response_type = XCB_CLIENT_MESSAGE;
    finished.format = 32;
    finished.window = dropped.source;
    finished.type = atom(x11_atom::xdnd_finished);
    finished.data.data32[0] = dropped.target;
    finished.data.data32[1] = dropped.taken ? 1 : 0;
    finished.data.data32[2] = dropped.taken ? x11_action_atom(*this, dropped.action) : XCB_NONE;
    xcb_send_event(connection, 0, dropped.source, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char*>(&finished));
    flush();
}

bool x11_window::start_drag(native_drag drag) {
    return display->start_drag(*this, std::move(drag));
}

bool x11_layer_surface::start_drag(native_drag drag) {
    return display->start_drag(*this, std::move(drag));
}

bool x11_window::carries_windows() const {
    return !display->window_manager() || display->supports(x11_atom::net_moveresize_window);
}

bool x11_display::start_drag(x11_surface& window, native_drag drag) {
    if (pointer_target != &window || held_buttons == 0) {
        return false;
    }

    if (drag_source) {
        end_drag(false, drop_action::none);
    }

    auto source = std::make_unique<x11_drag_source>();
    source->origin = window.window;
    source->formats = std::move(drag.formats);
    source->actions = drag.actions;
    source->on_finished = std::move(drag.on_finished);
    source->root_x = pointer_root_x;
    source->root_y = pointer_root_y;
    source->time = current_time();
    source->modifiers = xkb_modifiers_now();

    owned[atom(x11_atom::xdnd_selection)] = {.time = source->time, .formats = source->formats};
    xcb_set_selection_owner(connection, helper, atom(x11_atom::xdnd_selection), source->time);
    std::vector<xcb_atom_t> types;

    for (const auto& name : selection_types(atom(x11_atom::xdnd_selection))) {
        types.push_back(intern(name));
    }

    set_atoms(helper, atom(x11_atom::xdnd_type_list), types);
    std::vector<xcb_atom_t> actions;

    for (const auto action : {drop_action::copy, drop_action::move, drop_action::link}) {
        if ((source->actions & action) != drop_action::none) {
            actions.push_back(x11_action_atom(*this, action));
        }
    }

    set_atoms(helper, atom(x11_atom::xdnd_action_list), actions);

    if (!drag.icon_pixels.empty()) {
        source->icon = make_drag_icon(drag);
        source->hotspot = {drag.hotspot.x * drag.icon_scale, drag.hotspot.y * drag.icon_scale};
    }

    const std::uint32_t root_events = XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_change_window_attributes(connection, root, XCB_CW_EVENT_MASK, &root_events);
    auto* tree = xcb_query_tree_reply(connection, xcb_query_tree(connection, root), nullptr);

    if (tree) {
        const std::span children(xcb_query_tree_children(tree), static_cast<std::size_t>(xcb_query_tree_children_length(tree)));
        std::vector<xcb_get_window_attributes_cookie_t> attributes;
        std::vector<xcb_get_geometry_cookie_t> geometries;

        for (const auto child : children) {
            attributes.push_back(xcb_get_window_attributes(connection, child));
            geometries.push_back(xcb_get_geometry(connection, child));
        }

        for (std::size_t index = 0; index < children.size(); ++index) {
            auto* attribute = xcb_get_window_attributes_reply(connection, attributes[index], nullptr);
            auto* geometry = xcb_get_geometry_reply(connection, geometries[index], nullptr);

            if (attribute && geometry) {
                const float border = geometry->border_width;
                source->stack.push_back({
                    .window = children[index],
                    .bounds = {static_cast<float>(geometry->x), static_cast<float>(geometry->y), geometry->width + 2 * border, geometry->height + 2 * border},
                    .viewable = attribute->map_state == XCB_MAP_STATE_VIEWABLE,
                });
            }

            std::free(attribute);
            std::free(geometry);
        }

        std::free(tree);
    }

    // The grab sends pointer and key events to the origin, wherever the pointer is.
    if (xinput.present) {
        const auto mask = xi_pointer_mask(false);
        xcb_input_xi_grab_device(
            connection, window.window, source->time, XCB_NONE, pointer_device, XCB_INPUT_GRAB_MODE_22_ASYNC, XCB_INPUT_GRAB_MODE_22_ASYNC, 0,
            static_cast<std::uint16_t>(mask.size()), mask.data()
        );
    } else {
        xcb_grab_pointer(
            connection, 0, window.window, static_cast<std::uint16_t>(x11_core_pointer_events), XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE,
            source->time
        );
    }

    xcb_grab_keyboard(connection, 0, window.window, source->time, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
    drag_source = std::move(source);

    if (auto* top = dynamic_cast<x11_window*>(&window); top && top->options.follow_drag) {
        carry(*top, *top->options.follow_drag);
    }

    pointer_left(&window);
    drag_motion(pointer_root_x, pointer_root_y, current_time(), xkb_modifiers_now());
    flush();
    return true;
}

xcb_window_t x11_display::make_drag_icon(const native_drag& drag) {
    const bool alpha = argb_visual != 0;
    const std::uint8_t depth = alpha ? 32 : screen->root_depth;
    const xcb_visualid_t visual = alpha ? argb_visual : screen->root_visual;
    const xcb_window_t icon = xcb_generate_id(connection);
    const std::uint32_t values[] = {0, 0, 1, alpha ? argb_colormap : screen->default_colormap};
    xcb_create_window(
        connection, depth, icon, root, static_cast<std::int16_t>(pointer_root_x), static_cast<std::int16_t>(pointer_root_y),
        static_cast<std::uint16_t>(drag.icon_width), static_cast<std::uint16_t>(drag.icon_height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual,
        XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_COLORMAP, values
    );
    const xcb_atom_t type = atom(x11_atom::net_wm_window_type_dnd);
    set_atoms(icon, atom(x11_atom::net_wm_window_type), std::span(&type, 1));

    if (shape.present) {
        xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, icon, 0, 0, 0, nullptr);
    }

    // Premultiplied RGBA becomes BGRA, which servers read as little-endian ARGB.
    std::vector<std::uint8_t> pixels(drag.icon_pixels.size());

    for (std::size_t index = 0; index + 3 < pixels.size(); index += 4) {
        pixels[index] = drag.icon_pixels[index + 2];
        pixels[index + 1] = drag.icon_pixels[index + 1];
        pixels[index + 2] = drag.icon_pixels[index];
        pixels[index + 3] = drag.icon_pixels[index + 3];
    }

    if (xcb_get_setup(connection)->image_byte_order == XCB_IMAGE_ORDER_MSB_FIRST) {
        for (std::size_t index = 0; index + 3 < pixels.size(); index += 4) {
            std::swap(pixels[index], pixels[index + 3]);
            std::swap(pixels[index + 1], pixels[index + 2]);
        }
    }

    const xcb_gcontext_t gc = xcb_generate_id(connection);
    xcb_create_gc(connection, gc, icon, 0, nullptr);
    const std::size_t stride = static_cast<std::size_t>(drag.icon_width) * 4;
    const std::size_t rows = std::max<std::size_t>(1, (maximum_request_bytes - 24) / stride);

    for (std::size_t top = 0; top < static_cast<std::size_t>(drag.icon_height); top += rows) {
        const std::size_t count = std::min(rows, static_cast<std::size_t>(drag.icon_height) - top);
        xcb_put_image(
            connection, XCB_IMAGE_FORMAT_Z_PIXMAP, icon, gc, static_cast<std::uint16_t>(drag.icon_width), static_cast<std::uint16_t>(count), 0,
            static_cast<std::int16_t>(top), 0, depth, static_cast<std::uint32_t>(count * stride), pixels.data() + top * stride
        );
    }

    xcb_free_gc(connection, gc);
    xcb_map_window(connection, icon);
    return icon;
}

void x11_display::carry(x11_window& window, point offset) {
    drag_source->carried = window.window;
    drag_source->carried_offset = {offset.x * window.current_scale, offset.y * window.current_scale};
    drag_source->carried_frame = window.window;

    for (xcb_window_t current = window.window;;) {
        auto* tree = xcb_query_tree_reply(connection, xcb_query_tree(connection, current), nullptr);

        if (!tree) {
            break;
        }

        const xcb_window_t parent = tree->parent;
        std::free(tree);

        if (parent == root || parent == XCB_NONE) {
            drag_source->carried_frame = current;
            break;
        }

        current = parent;
    }
}

void x11_display::drag_motion(int root_x, int root_y, xcb_timestamp_t time, key_modifiers modifiers) {
    auto& source = *drag_source;
    source.root_x = root_x;
    source.root_y = root_y;
    source.time = time;
    source.modifiers = modifiers;

    if (source.icon) {
        const std::uint32_t values[] = {
            static_cast<std::uint32_t>(root_x - static_cast<int>(std::lround(source.hotspot.x))),
            static_cast<std::uint32_t>(root_y - static_cast<int>(std::lround(source.hotspot.y))),
        };
        xcb_configure_window(connection, source.icon, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, values);
    }

    if (source.carried) {
        const auto x = static_cast<std::uint32_t>(root_x - static_cast<int>(std::lround(source.carried_offset.x)));
        const auto y = static_cast<std::uint32_t>(root_y - static_cast<int>(std::lround(source.carried_offset.y)));

        if (window_manager()) {
            send_root_message(source.carried, x11_atom::net_moveresize_window, {move_flags, x, y, 0, 0});
        } else {
            const std::uint32_t values[] = {x, y};
            xcb_configure_window(connection, source.carried, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, values);
        }
    }

    find_drag_target();
    flush();
}

void x11_display::restack(const xcb_generic_event_t& event) {
    if (!drag_source) {
        return;
    }

    auto& stack = drag_source->stack;
    const auto entry = [&](xcb_window_t window) { return std::ranges::find(stack, window, &x11_stacked_window::window); };

    switch (event.response_type & 0x7f) {
    case XCB_CREATE_NOTIFY: {
        const auto& created = reinterpret_cast<const xcb_create_notify_event_t&>(event);
        const float border = created.border_width;
        stack.push_back({.window = created.window, .bounds = {static_cast<float>(created.x), static_cast<float>(created.y), created.width + 2 * border, created.height + 2 * border}});
        break;
    }
    case XCB_DESTROY_NOTIFY: {
        const auto& destroyed = reinterpret_cast<const xcb_destroy_notify_event_t&>(event);
        std::erase_if(stack, [&](const x11_stacked_window& window) { return window.window == destroyed.window; });
        drag_source->targets.erase(destroyed.window);
        break;
    }
    case XCB_MAP_NOTIFY:
    case XCB_UNMAP_NOTIFY: {
        const auto& map = reinterpret_cast<const xcb_map_notify_event_t&>(event);

        if (const auto found = entry(map.window); found != stack.end()) {
            found->viewable = (event.response_type & 0x7f) == XCB_MAP_NOTIFY;
        }

        break;
    }
    case XCB_REPARENT_NOTIFY: {
        const auto& reparent = reinterpret_cast<const xcb_reparent_notify_event_t&>(event);
        std::erase_if(stack, [&](const x11_stacked_window& window) { return window.window == reparent.window; });

        if (reparent.parent == root) {
            stack.push_back({.window = reparent.window, .bounds = {static_cast<float>(reparent.x), static_cast<float>(reparent.y), 0, 0}});
        }

        break;
    }
    case XCB_CONFIGURE_NOTIFY: {
        const auto& configure = reinterpret_cast<const xcb_configure_notify_event_t&>(event);
        const auto found = entry(configure.window);

        if (found == stack.end()) {
            break;
        }

        auto moved = *found;
        const float border = configure.border_width;
        moved.bounds = {static_cast<float>(configure.x), static_cast<float>(configure.y), configure.width + 2 * border, configure.height + 2 * border};
        stack.erase(found);
        // The window sits just above its sibling, or at the bottom without one.
        const auto sibling = entry(configure.above_sibling);
        stack.insert(sibling == stack.end() ? stack.begin() : sibling + 1, moved);
        break;
    }
    case XCB_CIRCULATE_NOTIFY: {
        const auto& circulate = reinterpret_cast<const xcb_circulate_notify_event_t&>(event);
        const auto found = entry(circulate.window);

        if (found == stack.end()) {
            break;
        }

        const auto moved = *found;
        stack.erase(found);
        stack.insert(circulate.place == XCB_PLACE_ON_TOP ? stack.end() : stack.begin(), moved);
        break;
    }
    default:
        break;
    }
}

void x11_display::find_drag_target() {
    auto& source = *drag_source;
    const point at{static_cast<float>(source.root_x), static_cast<float>(source.root_y)};
    xcb_window_t over = XCB_NONE;

    for (const auto& window : source.stack | std::views::reverse) {
        if (window.viewable && window.window != source.icon && window.window != source.carried_frame && contains(window.bounds, at)) {
            over = window.window;
            break;
        }
    }

    if (over == source.over && source.targets.contains(over)) {
        send_drag_position();
        return;
    }

    source.over = over;

    if (over == XCB_NONE) {
        set_drag_target(std::nullopt);
        return;
    }

    if (const auto found = source.targets.find(over); found != source.targets.end()) {
        set_drag_target(found->second);
        return;
    }

    const std::uint64_t lookup = ++source.lookups;
    resolve_drag_target(over, over, 0, lookup);
}

void x11_display::resolve_drag_target(xcb_window_t top, xcb_window_t window, int depth, std::uint64_t lookup) {
    const auto aware = xcb_get_property(connection, 0, window, atom(x11_atom::xdnd_aware), XCB_ATOM_ATOM, 0, 1);
    const auto proxy = xcb_get_property(connection, 0, window, atom(x11_atom::xdnd_proxy), XCB_ATOM_WINDOW, 0, 1);
    const auto below = xcb_translate_coordinates(
        connection, root, window, static_cast<std::int16_t>(drag_source->root_x), static_cast<std::int16_t>(drag_source->root_y)
    );
    auto found = std::make_shared<x11_drag_target>();
    found->window = window;
    expect(proxy.sequence, [found](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (reply && reply->type == XCB_ATOM_WINDOW && xcb_get_property_value_length(reply) >= 4) {
            found->proxy = *static_cast<const xcb_window_t*>(xcb_get_property_value(reply));
        }
    });
    expect(aware.sequence, [found](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (reply && reply->type == XCB_ATOM_ATOM && xcb_get_property_value_length(reply) >= 4) {
            found->version = *static_cast<const std::uint32_t*>(xcb_get_property_value(reply));
        }
    });
    expect(below.sequence, [this, top, depth, lookup, found](void* data, xcb_generic_error_t*) {
        if (!drag_source || drag_source->lookups != lookup) {
            return;
        }

        const auto* reply = static_cast<const xcb_translate_coordinates_reply_t*>(data);

        if (found->version >= oldest_xdnd_version) {
            drag_source->targets[top] = *found;
            set_drag_target(*found);
            return;
        }

        if (!reply || reply->child == XCB_NONE || depth >= deepest_target) {
            drag_source->targets[top] = std::nullopt;
            set_drag_target(std::nullopt);
            return;
        }

        resolve_drag_target(top, reply->child, depth + 1, lookup);
    });
    flush();
}

void x11_display::send_xdnd(const x11_drag_target& target, x11_atom type, std::array<std::uint32_t, 4> data) {
    xcb_client_message_event_t message{};
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = target.window;
    message.type = atom(type);
    message.data.data32[0] = helper;

    for (std::size_t index = 0; index < data.size(); ++index) {
        message.data.data32[index + 1] = data[index];
    }

    const xcb_window_t destination = target.proxy != XCB_NONE ? target.proxy : target.window;
    xcb_send_event(connection, 0, destination, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char*>(&message));
}

void x11_display::set_drag_target(std::optional<x11_drag_target> target) {
    auto& source = *drag_source;

    if (source.target && target && source.target->window == target->window) {
        send_drag_position();
        return;
    }

    if (source.target) {
        send_xdnd(*source.target, x11_atom::xdnd_leave, {});
    }

    source.target = target;
    source.accepted = false;
    source.action = XCB_NONE;
    source.waiting_status = false;
    source.position_pending = false;

    if (!target) {
        flush();
        return;
    }

    const auto types = selection_types(atom(x11_atom::xdnd_selection));
    std::array<std::uint32_t, 4> enter{std::min(target->version, xdnd_version) << 24 | (types.size() > 3 ? 1u : 0u), 0, 0, 0};

    for (std::size_t index = 0; index < std::min<std::size_t>(3, types.size()); ++index) {
        enter[index + 1] = intern(types[index]);
    }

    send_xdnd(*target, x11_atom::xdnd_enter, enter);
    send_drag_position();
}

void x11_display::send_drag_position() {
    auto& source = *drag_source;

    if (!source.target) {
        return;
    }

    if (source.waiting_status) {
        source.position_pending = true;
        return;
    }

    // Ctrl copies, Shift moves and both link, as other toolkits choose.
    drop_action wanted = drop_action::none;

    if (source.modifiers.control && source.modifiers.shift) {
        wanted = drop_action::link;
    } else if (source.modifiers.control) {
        wanted = drop_action::copy;
    } else if (source.modifiers.shift) {
        wanted = drop_action::move;
    }

    const drop_action action = chosen_action(source.actions, wanted, drop_action::copy);
    send_xdnd(*source.target, x11_atom::xdnd_position, {0, pack_position(source.root_x, source.root_y), source.time, x11_action_atom(*this, action)});
    source.waiting_status = true;
    flush();
}

void x11_display::drag_status(const xcb_client_message_event_t& event) {
    if (!drag_source || !drag_source->target || drag_source->target->window != event.data.data32[0]) {
        return;
    }

    auto& source = *drag_source;
    source.waiting_status = false;
    source.accepted = (event.data.data32[1] & 1) != 0;
    source.action = source.accepted ? event.data.data32[4] : XCB_NONE;

    if (source.release_pending) {
        source.release_pending = false;
        drag_released(source.time);
        return;
    }

    if (source.position_pending) {
        source.position_pending = false;
        send_drag_position();
    }
}

void x11_display::drag_released(xcb_timestamp_t time) {
    auto& source = *drag_source;

    if (source.dropped) {
        return;
    }

    if (source.waiting_status) {
        source.release_pending = true;
        return;
    }

    ungrab_pointer();
    xcb_ungrab_keyboard(connection, time);

    if (!source.target || !source.accepted) {
        if (source.target) {
            send_xdnd(*source.target, x11_atom::xdnd_leave, {});
        }

        end_drag(false, drop_action::none);
        return;
    }

    source.dropped = true;
    source.finish_deadline = std::chrono::steady_clock::now() + finish_timeout;
    send_xdnd(*source.target, x11_atom::xdnd_drop, {0, time, 0, 0});
    flush();
}

void x11_display::drag_finished(const xcb_client_message_event_t& event) {
    if (!drag_source || !drag_source->target || drag_source->target->window != event.data.data32[0]) {
        return;
    }

    // Version 5 says whether the target took the drop and which action it performed.
    const bool taken = drag_source->target->version < 5 || (event.data.data32[1] & 1) != 0;
    const drop_action action = drag_source->target->version < 5 ? x11_drop_action(*this, drag_source->action) : x11_drop_action(*this, event.data.data32[2]);
    end_drag(taken, taken ? action : drop_action::none);
}

void x11_display::drag_key(const key_event& event) {
    if (event.type == key_event_type::press && event.key == key::escape) {
        if (drag_source->target && !drag_source->dropped) {
            send_xdnd(*drag_source->target, x11_atom::xdnd_leave, {});
        }

        end_drag(false, drop_action::none);
        return;
    }

    drag_source->modifiers = event.modifiers;

    if (event.key == key::shift || event.key == key::control) {
        drag_source->modifiers = xkb_modifiers_now();
        send_drag_position();
    }
}

void x11_display::end_drag(bool dropped, drop_action action) {
    auto ended = std::exchange(drag_source, nullptr);

    if (!ended) {
        return;
    }

    ungrab_pointer();
    xcb_ungrab_keyboard(connection, current_time());

    if (ended->icon) {
        xcb_destroy_window(connection, ended->icon);
    }

    disown_selection(atom(x11_atom::xdnd_selection));
    const std::uint32_t root_events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(connection, root, XCB_CW_EVENT_MASK, &root_events);

    if (auto* carried = find_window(ended->carried)) {
        carried->activate();
    }

    flush();

    if (ended->on_finished) {
        invoke_callback(ended->on_finished, drag_result{.action = action, .dropped = dropped});
    }
}

}
