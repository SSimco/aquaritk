module;

#include <errno.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include "xkb_protocol.h"
#include <xcb/present.h>
#include <xcb/randr.h>
#include <xcb/shape.h>
#include <xcb/shm.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>
#include <xcb/xfixes.h>
#include <xcb/xinput.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

int x11_poll_timeout(std::optional<std::chrono::steady_clock::time_point> deadline) {
    if (!deadline) {
        return -1;
    }

    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*deadline - std::chrono::steady_clock::now());
    return static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(remaining.count(), 0, std::numeric_limits<int>::max()));
}

std::string connection_failure(int code) {
    switch (code) {
    case XCB_CONN_CLOSED_EXT_NOTSUPPORTED:
        return "the X server lacks a required extension";
    case XCB_CONN_CLOSED_MEM_INSUFFICIENT:
        return "out of memory";
    case XCB_CONN_CLOSED_REQ_LEN_EXCEED:
        return "a request exceeded the X server's maximum length";
    case XCB_CONN_CLOSED_PARSE_ERR:
        return "the display name is invalid";
    case XCB_CONN_CLOSED_INVALID_SCREEN:
        return "the display has no such screen";
    case XCB_CONN_CLOSED_FDPASSING_FAILED:
        return "passing a file descriptor failed";
    default:
        return "the connection failed";
    }
}

x11_extension query_extension(xcb_connection_t* connection, xcb_extension_t* extension) {
    const auto* data = xcb_get_extension_data(connection, extension);

    if (!data || !data->present) {
        return {};
    }

    return {.present = true, .opcode = data->major_opcode, .first_event = data->first_event};
}

}

x11_display::~x11_display() {
    hand_over_clipboard();
    input_method.reset();
    drag_source.reset();
    drops.clear();
    drop.reset();
    file_transfers.reset();
    save_placements();

    for (auto* event : queued) {
        std::free(event);
    }

    for (const auto& pending : replies) {
        std::free(pending.reply);
        std::free(pending.error);
    }

    if (compose_state) {
        xkb_compose_state_unref(compose_state);
    }

    if (compose_table) {
        xkb_compose_table_unref(compose_table);
    }

    if (key_state) {
        xkb_state_unref(key_state);
    }

    if (keymap) {
        xkb_keymap_unref(keymap);
    }

    if (keyboard_context) {
        xkb_context_unref(keyboard_context);
    }

    if (active_keyboard_layout() == &layout) {
        active_keyboard_layout() = nullptr;
    }

    release_cursors();

    if (connection) {
        if (helper) {
            xcb_destroy_window(connection, helper);
        }

        if (argb_colormap) {
            xcb_free_colormap(connection, argb_colormap);
        }

        xcb_disconnect(connection);
    }
}

std::string x11_display::connection_error() const {
    return std::format("X11 connection lost: {}", connection_failure(xcb_connection_has_error(connection)));
}

void x11_display::expect(unsigned int sequence, x11_reply_handler handler) {
    replies.push_back({.sequence = sequence, .handler = std::move(handler)});
}

void x11_display::expect_checked(unsigned int sequence, std::function<void(xcb_generic_error_t*)> handler) {
    barrier_needed = true;
    expect(sequence, [handler = std::move(handler)](void*, xcb_generic_error_t* error) { handler(error); });
}

void x11_display::flush() {
    // A checked request without a reply completes once a later reply arrives.
    if (barrier_needed) {
        barrier_needed = false;
        expect(xcb_get_input_focus(connection).sequence, [](void*, xcb_generic_error_t*) {});
    }

    xcb_flush(connection);
}

void x11_display::collect() {
    while (auto* event = xcb_poll_for_event(connection)) {
        queued.push_back(event);
    }
}

std::optional<std::chrono::steady_clock::time_point> x11_display::next_deadline() const {
    std::optional<std::chrono::steady_clock::time_point> next;
    const auto consider = [&](std::optional<std::chrono::steady_clock::time_point> due) {
        if (due && (!next || *due < *next)) {
            next = due;
        }
    };

    for (const auto& [window, surface] : surfaces) {
        consider(surface->frame_due);
    }

    for (const auto& transfer : outgoing) {
        consider(transfer.deadline);
    }

    for (const auto& transfer : incoming) {
        consider(transfer.deadline);
    }

    if (drop && !drop->listed && drop->listing) {
        consider(drop->listing_deadline);
    }

    if (drag_source) {
        consider(drag_source->finish_deadline);
    }

    for (const auto& [app_id, store] : placement_stores) {
        consider(store.save_at);
    }

    if (input_method) {
        consider(input_method->deadline());
    }

    if (file_transfers) {
        consider(file_transfers->deadline());
    }

    return next;
}

void x11_display::wait(std::optional<std::chrono::steady_clock::time_point> deadline, std::span<const wait_source> sources) {
    flush();
    collect();

    if (!queued.empty() || xcb_connection_has_error(connection)) {
        return;
    }

    // Replies that a blocking call has already read leave the descriptor quiet.
    if (collect_replies()) {
        return;
    }

    std::vector<pollfd> waiting = {{.fd = xcb_get_file_descriptor(connection), .events = POLLIN, .revents = 0}};
    const auto wait_for = [&](const wait_source& source) {
        const auto* native = std::get_if<posix_wait_source>(&source);
        detail::require(native != nullptr, "X11 can only wait on POSIX descriptors");
        const auto events = static_cast<short>((native->read ? POLLIN : 0) | (native->write ? POLLOUT : 0));
        waiting.push_back({.fd = native->fd, .events = events, .revents = 0});
    };

    for (const auto& source : sources) {
        wait_for(source);
    }

    if (input_method) {
        if (const auto source = input_method->source()) {
            wait_for(*source);
        }
    }

    if (file_transfers) {
        if (const auto source = file_transfers->source()) {
            wait_for(*source);
        }
    }

    if (const auto due = next_deadline(); due && (!deadline || *due < *deadline)) {
        deadline = due;
    }

    while (poll(waiting.data(), waiting.size(), x11_poll_timeout(deadline)) < 0 && errno == EINTR) {
    }
}

bool x11_display::collect_replies() {
    bool any = false;

    for (auto& pending : replies) {
        if (!pending.ready) {
            pending.ready = xcb_poll_for_reply(connection, pending.sequence, &pending.reply, &pending.error) != 0;
        }

        any = any || pending.ready;
    }

    return any;
}

bool x11_display::handle_reply(std::optional<std::uint16_t> before) {
    // Replies come in request order, so the first unanswered request holds back those after it.
    if (replies.empty()) {
        return false;
    }

    auto& first = replies.front();

    if (!first.ready) {
        first.ready = xcb_poll_for_reply(connection, first.sequence, &first.reply, &first.error) != 0;
    }

    // Events carry the low 16 bits of the last request that the server had handled.
    if (!first.ready || (before && static_cast<std::uint16_t>(*before - static_cast<std::uint16_t>(first.sequence)) >= 0x8000)) {
        return false;
    }

    const auto found = replies.begin();

    auto handled = std::move(*found);
    replies.erase(found);
    struct free_on_exit {
        void* reply;
        xcb_generic_error_t* error;
        ~free_on_exit() {
            std::free(reply);
            std::free(error);
        }
    } owned{handled.reply, handled.error};
    handled.handler(handled.reply, handled.error);
    return true;
}

std::expected<void, std::string> x11_display::dispatch() {
    if (xcb_connection_has_error(connection)) {
        return std::unexpected(connection_error());
    }

    for (bool progressed = true; progressed;) {
        progressed = false;
        collect();

        while (!queued.empty()) {
            auto* event = queued.front();
            queued.pop_front();
            struct free_on_exit {
                xcb_generic_event_t* event;
                ~free_on_exit() { std::free(event); }
            } owned{event};

            // Replies to earlier requests describe the state before the event.
            while (handle_reply(event->sequence)) {
            }

            handle_event(event);
            progressed = true;
        }

        while (handle_reply()) {
            progressed = true;
        }
    }

    if (input_method) {
        input_method->dispatch();
    }

    if (file_transfers) {
        file_transfers->dispatch();
    }

    run_timers();
    flush();

    if (xcb_connection_has_error(connection)) {
        return std::unexpected(connection_error());
    }

    return {};
}

void x11_display::run_timers() {
    const auto now = std::chrono::steady_clock::now();
    std::vector<xcb_window_t> due;

    for (const auto& [window, surface] : surfaces) {
        if (surface->frame_due && *surface->frame_due <= now) {
            due.push_back(window);
        }
    }

    for (const auto window : due) {
        if (auto* surface = find(window)) {
            surface->deliver_frame();
        }
    }

    expire_transfers();
    list_late_drops();

    if (drag_source && drag_source->finish_deadline && *drag_source->finish_deadline <= now) {
        end_drag(drag_source->dropped && drag_source->accepted, drop_action::none);
    }

    for (const auto& [app_id, store] : placement_stores) {
        if (store.save_at && *store.save_at <= now) {
            save_placements();
            break;
        }
    }
}

x11_surface* x11_display::find(xcb_window_t window) const {
    const auto found = surfaces.find(window);
    return found != surfaces.end() ? found->second : nullptr;
}

x11_window* x11_display::find_window(xcb_window_t window) const {
    return dynamic_cast<x11_window*>(find(window));
}

void x11_display::update_time(xcb_timestamp_t time) {
    if (time != XCB_CURRENT_TIME) {
        last_time = time;
    }
}

void x11_display::handle_event(xcb_generic_event_t* event) {
    if (input_method && input_method->filter_event(event)) {
        return;
    }

    const std::uint8_t type = event->response_type & 0x7f;

    if (type == 0) {
        // Errors for requests on windows that other clients destroyed are expected.
        return;
    }

    if (xkb.present && type == xkb.first_event) {
        handle_xkb(event);
        return;
    }

    if (xfixes.present && type == xfixes.first_event + XCB_XFIXES_SELECTION_NOTIFY) {
        const auto& notify = *reinterpret_cast<const xcb_xfixes_selection_notify_event_t*>(event);
        update_time(notify.timestamp);

        if (notify.selection == compositing_selection) {
            composited = notify.owner != XCB_NONE;
        } else {
            handle_owner_change(notify.selection, notify.owner);
        }

        return;
    }

    if (randr.present && type == randr.first_event + XCB_RANDR_SCREEN_CHANGE_NOTIFY) {
        const auto& change = *reinterpret_cast<const xcb_randr_screen_change_notify_event_t*>(event);
        const bool turned = (change.rotation & (XCB_RANDR_ROTATION_ROTATE_90 | XCB_RANDR_ROTATION_ROTATE_270)) != 0;
        const int width = turned ? change.height : change.width;
        const int height = turned ? change.width : change.height;
        const bool resized = width != root_width || height != root_height;
        root_width = width;
        root_height = height;
        root_physical_size = {static_cast<float>(turned ? change.mheight : change.mwidth), static_cast<float>(turned ? change.mwidth : change.mheight)};
        refresh_monitors(resized);
        return;
    }

    if (randr.present && type == randr.first_event + XCB_RANDR_NOTIFY) {
        refresh_monitors();
        return;
    }

    if (shm.present && type == shm.first_event + XCB_SHM_COMPLETION) {
        const auto& completion = *reinterpret_cast<const xcb_shm_completion_event_t*>(event);

        for (const auto& [window, surface] : surfaces) {
            if (surface->software) {
                surface->software->uploaded(completion.shmseg);
            }
        }

        return;
    }

    switch (type) {
    case XCB_GE_GENERIC:
        handle_generic_event(event);
        break;
    case XCB_KEY_PRESS:
    case XCB_KEY_RELEASE:
        handle_key(*reinterpret_cast<const xcb_key_press_event_t*>(event));
        break;
    case XCB_BUTTON_PRESS:
    case XCB_BUTTON_RELEASE:
    case XCB_MOTION_NOTIFY:
    case XCB_ENTER_NOTIFY:
    case XCB_LEAVE_NOTIFY:
        handle_core_pointer(event);
        break;
    case XCB_FOCUS_IN:
    case XCB_FOCUS_OUT:
        handle_focus(*reinterpret_cast<const xcb_focus_in_event_t*>(event), type == XCB_FOCUS_IN);
        break;
    case XCB_EXPOSE: {
        const auto& expose = *reinterpret_cast<const xcb_expose_event_t*>(event);

        if (auto* surface = find(expose.window); surface && surface->software) {
            surface->software->expose(expose.x, expose.y, expose.width, expose.height);
        }

        break;
    }
    case XCB_CONFIGURE_NOTIFY: {
        const auto& configure = *reinterpret_cast<const xcb_configure_notify_event_t*>(event);

        if (configure.event == root) {
            restack(*event);
        } else if (auto* surface = find(configure.window)) {
            const bool synthetic = (event->response_type & 0x80) != 0;
            surface->configured(configure.x, configure.y, configure.width, configure.height, synthetic || !surface->reparented);
        }

        break;
    }
    case XCB_MAP_NOTIFY:
    case XCB_UNMAP_NOTIFY: {
        const auto& map = *reinterpret_cast<const xcb_map_notify_event_t*>(event);

        if (map.event == root) {
            restack(*event);
        } else if (auto* surface = find(map.window); surface && map.event == map.window) {
            surface->map_changed(type == XCB_MAP_NOTIFY);
        }

        break;
    }
    case XCB_REPARENT_NOTIFY: {
        const auto& reparent = *reinterpret_cast<const xcb_reparent_notify_event_t*>(event);

        if (reparent.event == root) {
            restack(*event);
        } else if (auto* surface = find(reparent.window); surface && reparent.event == reparent.window) {
            surface->reparented = reparent.parent != root;
            surface->track_root_position();
        }

        break;
    }
    case XCB_CIRCULATE_NOTIFY:
    case XCB_CREATE_NOTIFY:
        restack(*event);
        break;
    case XCB_DESTROY_NOTIFY: {
        const auto& destroyed = *reinterpret_cast<const xcb_destroy_notify_event_t*>(event);
        std::erase_if(outgoing, [&](const x11_outgoing_transfer& transfer) { return transfer.requestor == destroyed.window; });

        if (destroyed.event == root) {
            restack(*event);
        }

        break;
    }
    case XCB_PROPERTY_NOTIFY:
        handle_property(*reinterpret_cast<const xcb_property_notify_event_t*>(event));
        break;
    case XCB_CLIENT_MESSAGE:
        handle_client_message(*reinterpret_cast<const xcb_client_message_event_t*>(event));
        break;
    case XCB_SELECTION_REQUEST:
        handle_selection_request(*reinterpret_cast<const xcb_selection_request_event_t*>(event));
        break;
    case XCB_SELECTION_NOTIFY:
        handle_selection_notify(*reinterpret_cast<const xcb_selection_notify_event_t*>(event));
        break;
    case XCB_SELECTION_CLEAR:
        handle_selection_clear(*reinterpret_cast<const xcb_selection_clear_event_t*>(event));
        break;
    default:
        break;
    }
}

void x11_display::handle_generic_event(xcb_generic_event_t* event) {
    const auto& generic = *reinterpret_cast<const xcb_ge_generic_event_t*>(event);

    if (xinput.present && generic.extension == xinput.opcode) {
        handle_xi2(event);
        return;
    }

    if (!present.present || generic.extension != present.opcode) {
        return;
    }

    if (generic.event_type == XCB_PRESENT_EVENT_COMPLETE_NOTIFY) {
        const auto& complete = *reinterpret_cast<const xcb_present_complete_notify_event_t*>(event);

        if (auto* surface = find(complete.window);
            surface && complete.kind == XCB_PRESENT_COMPLETE_KIND_NOTIFY_MSC && surface->frame_pending && complete.serial == surface->present_serial) {
            surface->deliver_frame();
        }
    } else if (generic.event_type == XCB_PRESENT_EVENT_IDLE_NOTIFY) {
        const auto& idle = *reinterpret_cast<const xcb_present_idle_notify_event_t*>(event);

        if (auto* surface = find(idle.window); surface && surface->software) {
            surface->software->idle(idle.pixmap);
        }
    }
}

void x11_display::handle_client_message(const xcb_client_message_event_t& event) {
    if (event.type == atom(x11_atom::wm_protocols) && event.format == 32) {
        const xcb_atom_t protocol = event.data.data32[0];

        if (protocol == atom(x11_atom::wm_delete_window)) {
            update_time(event.data.data32[1]);

            if (auto* surface = find(event.window)) {
                surface->closed();
            }
        } else if (protocol == atom(x11_atom::net_wm_ping)) {
            auto reply = event;
            reply.response_type = XCB_CLIENT_MESSAGE;
            reply.window = root;
            xcb_send_event(
                connection, 0, root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, reinterpret_cast<const char*>(&reply)
            );
        }

        return;
    }

    handle_xdnd(event);
}

void x11_display::handle_property(const xcb_property_notify_event_t& event) {
    update_time(event.time);

    if (event.window == root) {
        if (event.atom == atom(x11_atom::net_supported) || event.atom == atom(x11_atom::net_supporting_wm_check)) {
            read_supported();
        } else if (event.atom == atom(x11_atom::net_workarea)) {
            read_work_area();
        } else if (event.atom == XCB_ATOM_RESOURCE_MANAGER) {
            read_resources();
            update_window_scales();
        }

        return;
    }

    if (event.window == helper && event.atom == atom(x11_atom::aqr_timestamp)) {
        if (auto handler = std::exchange(on_timestamp, nullptr)) {
            handler();
        }

        return;
    }

    if (handle_transfer_property(event)) {
        return;
    }

    auto* window = find_window(event.window);

    if (!window || event.state != XCB_PROPERTY_NEW_VALUE) {
        if (window && event.atom == atom(x11_atom::net_wm_state)) {
            window->read_state();
        }

        return;
    }

    if (event.atom == atom(x11_atom::net_wm_state) || event.atom == atom(x11_atom::wm_state)) {
        window->read_state();
    } else if (event.atom == atom(x11_atom::net_frame_extents)) {
        window->read_frame_extents();
    } else if (event.atom == atom(x11_atom::net_wm_allowed_actions)) {
        window->read_allowed_actions();
    }
}

void x11_display::send_root_message(xcb_window_t window, x11_atom type, std::array<std::uint32_t, 5> data) {
    xcb_client_message_event_t message{};
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = window;
    message.type = atom(type);

    for (std::size_t index = 0; index < data.size(); ++index) {
        message.data.data32[index] = data[index];
    }

    xcb_send_event(
        connection, 0, root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, reinterpret_cast<const char*>(&message)
    );
}

void x11_display::set_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, std::uint8_t format, std::span<const std::byte> data) {
    const auto unit = static_cast<std::size_t>(format / 8);
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, window, property, type, format, static_cast<std::uint32_t>(data.size() / unit), data.data());
}

void x11_display::set_atoms(xcb_window_t window, xcb_atom_t property, std::span<const xcb_atom_t> values) {
    set_property(window, property, XCB_ATOM_ATOM, 32, std::as_bytes(values));
}

void x11_display::set_cardinals(xcb_window_t window, xcb_atom_t property, std::span<const std::uint32_t> values) {
    set_property(window, property, XCB_ATOM_CARDINAL, 32, std::as_bytes(values));
}

void x11_display::set_text(xcb_window_t window, xcb_atom_t property, std::string_view text) {
    set_property(window, property, atom(x11_atom::utf8_string), 8, std::as_bytes(std::span(text)));
}

std::string x11_display::atom_name(xcb_atom_t value) {
    if (value == XCB_NONE) {
        return {};
    }

    auto* reply = xcb_get_atom_name_reply(connection, xcb_get_atom_name(connection, value), nullptr);

    if (!reply) {
        return {};
    }

    std::string name(xcb_get_atom_name_name(reply), static_cast<std::size_t>(xcb_get_atom_name_name_length(reply)));
    std::free(reply);
    return name;
}

xcb_atom_t x11_display::intern(std::string_view name) {
    auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, static_cast<std::uint16_t>(name.size()), name.data()), nullptr);

    if (!reply) {
        return XCB_NONE;
    }

    const xcb_atom_t value = reply->atom;
    std::free(reply);
    return value;
}

void x11_display::read_supported() {
    const auto check = xcb_get_property(connection, 0, root, atom(x11_atom::net_supporting_wm_check), XCB_ATOM_WINDOW, 0, 1);
    expect(check.sequence, [this](void* data, xcb_generic_error_t*) {
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);
        xcb_window_t candidate = XCB_NONE;

        if (reply && reply->type == XCB_ATOM_WINDOW && xcb_get_property_value_length(reply) >= 4) {
            candidate = *static_cast<const xcb_window_t*>(xcb_get_property_value(reply));
        }

        if (candidate == XCB_NONE) {
            wm_check = XCB_NONE;
            supported.clear();
            return;
        }

        // A stale property can name a window that a previous window manager left behind.
        const auto own = xcb_get_property(connection, 0, candidate, atom(x11_atom::net_supporting_wm_check), XCB_ATOM_WINDOW, 0, 1);
        expect(own.sequence, [this, candidate](void* data, xcb_generic_error_t*) {
            auto* reply = static_cast<xcb_get_property_reply_t*>(data);
            const bool alive = reply && reply->type == XCB_ATOM_WINDOW && xcb_get_property_value_length(reply) >= 4 &&
                               *static_cast<const xcb_window_t*>(xcb_get_property_value(reply)) == candidate;
            wm_check = alive ? candidate : XCB_NONE;

            if (!alive) {
                supported.clear();
                return;
            }

            const auto listed = xcb_get_property(connection, 0, root, atom(x11_atom::net_supported), XCB_ATOM_ATOM, 0, 4096);
            expect(listed.sequence, [this](void* data, xcb_generic_error_t*) {
                auto* reply = static_cast<xcb_get_property_reply_t*>(data);
                supported.clear();

                if (reply && reply->type == XCB_ATOM_ATOM) {
                    const auto* values = static_cast<const xcb_atom_t*>(xcb_get_property_value(reply));
                    supported.assign(values, values + xcb_get_property_value_length(reply) / 4);
                }

                for (const auto& [window, surface] : surfaces) {
                    if (auto* top = dynamic_cast<x11_window*>(surface)) {
                        top->read_allowed_actions();
                    }
                }
            });
        });
    });
}

void x11_display::read_compositing() {
    const auto owner = xcb_get_selection_owner(connection, compositing_selection);
    auto* reply = xcb_get_selection_owner_reply(connection, owner, nullptr);
    composited = reply && reply->owner != XCB_NONE;
    std::free(reply);
}

std::expected<std::shared_ptr<display_backend>, std::string> connect_x11(const std::string& name) {
    if (name.empty() && !std::getenv("DISPLAY")) {
        return std::unexpected("Can't connect to an X server: DISPLAY isn't set");
    }

    auto display = std::make_shared<x11_display>();
    int screen_number = 0;
    display->connection = xcb_connect(name.empty() ? nullptr : name.c_str(), &screen_number);

    if (const int failure = xcb_connection_has_error(display->connection)) {
        return std::unexpected(std::format("Can't connect to an X server: {}", connection_failure(failure)));
    }

    xcb_connection_t* connection = display->connection;
    display->display_name = name.empty() ? std::getenv("DISPLAY") : name;
    display->screen_number = screen_number;

    for (auto roots = xcb_setup_roots_iterator(xcb_get_setup(connection)); roots.rem > 0; xcb_screen_next(&roots), --screen_number) {
        if (screen_number == 0) {
            display->screen = roots.data;
            break;
        }
    }

    if (!display->screen) {
        return std::unexpected("The X server has no screen for the display name");
    }

    display->root = display->screen->root;
    display->root_width = display->screen->width_in_pixels;
    display->root_height = display->screen->height_in_pixels;
    display->root_physical_size = {static_cast<float>(display->screen->width_in_millimeters), static_cast<float>(display->screen->height_in_millimeters)};

    for (xcb_extension_t* extension : {&xcb_xkb_id, &xcb_input_id, &xcb_randr_id, &xcb_xfixes_id, &xcb_shape_id, &xcb_shm_id, &xcb_present_id}) {
        xcb_prefetch_extension_data(connection, extension);
    }

    std::array<xcb_intern_atom_cookie_t, static_cast<std::size_t>(x11_atom::count)> interned{};

    for (std::size_t index = 0; index < interned.size(); ++index) {
        const auto atom_name = x11_atom_names[index];
        interned[index] = xcb_intern_atom(connection, 0, static_cast<std::uint16_t>(atom_name.size()), atom_name.data());
    }

    const std::string compositing = std::format("_NET_WM_CM_S{}", display->screen_number);
    const auto compositing_cookie = xcb_intern_atom(connection, 0, static_cast<std::uint16_t>(compositing.size()), compositing.data());

    for (std::size_t index = 0; index < interned.size(); ++index) {
        auto* reply = xcb_intern_atom_reply(connection, interned[index], nullptr);
        display->atoms[index] = reply ? reply->atom : XCB_NONE;
        std::free(reply);
    }

    if (auto* reply = xcb_intern_atom_reply(connection, compositing_cookie, nullptr)) {
        display->compositing_selection = reply->atom;
        std::free(reply);
    }

    if (xcb_connection_has_error(connection)) {
        return std::unexpected(display->connection_error());
    }

    display->xkb = query_extension(connection, &xcb_xkb_id);
    display->xinput = query_extension(connection, &xcb_input_id);
    display->randr = query_extension(connection, &xcb_randr_id);
    display->xfixes = query_extension(connection, &xcb_xfixes_id);
    display->shape = query_extension(connection, &xcb_shape_id);
    display->shm = query_extension(connection, &xcb_shm_id);
    display->present = query_extension(connection, &xcb_present_id);
    display->maximum_request_bytes = xcb_get_maximum_request_length(connection) * 4;

    // Most extensions need a version request before use.
    const auto xinput_version = display->xinput.present ? xcb_input_xi_query_version(connection, 2, 4) : xcb_input_xi_query_version_cookie_t{};
    const auto randr_version = display->randr.present ? xcb_randr_query_version(connection, 1, 5) : xcb_randr_query_version_cookie_t{};
    const auto xfixes_version = display->xfixes.present ? xcb_xfixes_query_version(connection, 5, 0) : xcb_xfixes_query_version_cookie_t{};
    const auto shm_version = display->shm.present ? xcb_shm_query_version(connection) : xcb_shm_query_version_cookie_t{};
    const auto present_version = display->present.present ? xcb_present_query_version(connection, 1, 2) : xcb_present_query_version_cookie_t{};
    const auto shape_version = display->shape.present ? xcb_shape_query_version(connection) : xcb_shape_query_version_cookie_t{};

    if (display->xinput.present) {
        auto* reply = xcb_input_xi_query_version_reply(connection, xinput_version, nullptr);
        display->xinput.present = reply && reply->major_version >= 2;
        display->xinput_minor = reply ? reply->minor_version : 0;
        std::free(reply);
    }

    if (display->randr.present) {
        auto* reply = xcb_randr_query_version_reply(connection, randr_version, nullptr);
        // Outputs, CRTCs and the primary output need version 1.3.
        display->randr.present = reply && (reply->major_version > 1 || reply->minor_version >= 3);
        std::free(reply);
    }

    if (display->xfixes.present) {
        auto* reply = xcb_xfixes_query_version_reply(connection, xfixes_version, nullptr);
        display->xfixes.present = reply != nullptr;
        std::free(reply);
    }

    if (display->shm.present) {
        auto* reply = xcb_shm_query_version_reply(connection, shm_version, nullptr);
        display->shm_fd = reply && (reply->major_version > 1 || reply->minor_version >= 2);
        std::free(reply);
    }

    if (display->present.present) {
        auto* reply = xcb_present_query_version_reply(connection, present_version, nullptr);
        display->present.present = reply != nullptr;
        std::free(reply);
    }

    if (display->shape.present) {
        auto* reply = xcb_shape_query_version_reply(connection, shape_version, nullptr);
        display->shape.present = reply != nullptr;
        std::free(reply);
    }

    if (const char* disabled = std::getenv("AQR_X11_DISABLE")) {
        for (const auto part : std::views::split(std::string_view(disabled), ',')) {
            const std::string_view name(part.begin(), part.end());
            const std::array<std::pair<std::string_view, x11_extension*>, 6> extensions{{
                {"xinput", &display->xinput},
                {"randr", &display->randr},
                {"xfixes", &display->xfixes},
                {"shape", &display->shape},
                {"shm", &display->shm},
                {"present", &display->present},
            }};

            for (const auto& [known, extension] : extensions) {
                if (name == known) {
                    *extension = {};
                }
            }
        }

        display->shm_fd = display->shm_fd && display->shm.present;
    }

    // Passing a descriptor fails for remote connections and some sandboxes.
    if (display->shm_fd) {
        const int fd = memfd_create("aqr-shm-check", MFD_CLOEXEC);

        if (fd >= 0 && ftruncate(fd, 4096) == 0) {
            const xcb_shm_seg_t segment = xcb_generate_id(connection);
            xcb_generic_error_t* error = xcb_request_check(connection, xcb_shm_attach_fd_checked(connection, segment, fd, 0));
            display->shm_fd = error == nullptr;
            std::free(error);

            if (display->shm_fd) {
                xcb_shm_detach(connection, segment);
            }
        } else {
            display->shm_fd = false;

            if (fd >= 0) {
                close(fd);
            }
        }
    }

    for (auto depths = xcb_screen_allowed_depths_iterator(display->screen); depths.rem > 0 && !display->argb_visual; xcb_depth_next(&depths)) {
        if (depths.data->depth != 32) {
            continue;
        }

        for (auto visuals = xcb_depth_visuals_iterator(depths.data); visuals.rem > 0; xcb_visualtype_next(&visuals)) {
            if (visuals.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) {
                display->argb_visual = visuals.data->visual_id;
                break;
            }
        }
    }

    if (display->argb_visual) {
        display->argb_colormap = xcb_generate_id(connection);
        xcb_create_colormap(connection, XCB_COLORMAP_ALLOC_NONE, display->argb_colormap, display->root, display->argb_visual);
    }

    display->helper = xcb_generate_id(connection);
    const std::uint32_t helper_values[] = {1, XCB_EVENT_MASK_PROPERTY_CHANGE};
    xcb_create_window(
        connection, XCB_COPY_FROM_PARENT, display->helper, display->root, -100, -100, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT,
        XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, helper_values
    );

    const std::uint32_t root_events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(connection, display->root, XCB_CW_EVENT_MASK, &root_events);

    if (display->xfixes.present) {
        constexpr std::uint32_t owner_events = XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
                                               XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
                                               XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE;

        for (const xcb_atom_t selection : {display->atom(x11_atom::clipboard), static_cast<xcb_atom_t>(XCB_ATOM_PRIMARY), display->compositing_selection}) {
            xcb_xfixes_select_selection_input(connection, display->helper, selection, owner_events);
        }
    }

    if (display->randr.present) {
        xcb_randr_select_input(
            connection, display->root,
            XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE | XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE | XCB_RANDR_NOTIFY_MASK_OUTPUT_CHANGE
        );
    }

    display->layout.display = display.get();
    display->keyboard_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    if (!display->keyboard_context) {
        return std::unexpected("Can't create an xkbcommon context");
    }

    if (auto started = display->start_keyboard(); !started) {
        return std::unexpected(started.error());
    }

    display->read_compositing();
    display->read_resources();
    display->refresh_monitors();
    display->read_work_area();
    display->read_supported();
    display->start_pointer();
    display->input_method = create_input_method(*display);

    if (xcb_connection_has_error(connection)) {
        return std::unexpected(display->connection_error());
    }

    display->flush();
    return display;
}

}
