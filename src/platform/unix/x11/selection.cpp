module;

#include <poll.h>

#include <xcb/xcb.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

namespace {

constexpr auto transfer_timeout = std::chrono::seconds(5);
constexpr auto manager_timeout = std::chrono::seconds(2);
constexpr std::size_t largest_incremental_chunk = 256 * 1024;

constexpr std::array<std::string_view, 5> text_targets = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "STRING", "TEXT"};
constexpr std::array<std::string_view, 4> text_reads = {"UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING"};
constexpr std::array<std::string_view, 8> meta_targets = {"TARGETS", "MULTIPLE", "TIMESTAMP", "SAVE_TARGETS", "DELETE", "INSERT_SELECTION", "INSERT_PROPERTY", "NULL"};

bool is_text_target(std::string_view name) {
    return std::ranges::contains(text_targets, name);
}

std::vector<std::string> offer_names(const std::vector<clipboard_format>& formats) {
    std::vector<std::string> names;
    const auto add = [&](std::string_view name) {
        if (!std::ranges::contains(names, name)) {
            names.emplace_back(name);
        }
    };

    for (const auto& format : formats) {
        if (format.mime_type != text_mime_type) {
            add(format.mime_type);
            continue;
        }

        for (const auto name : text_targets) {
            add(name);
        }
    }

    return names;
}

const clipboard_format* format_for(const std::vector<clipboard_format>& formats, std::string_view name) {
    const auto found = std::ranges::find(formats, name, &clipboard_format::mime_type);

    if (found != formats.end()) {
        return &*found;
    }

    if (!is_text_target(name)) {
        return nullptr;
    }

    const auto text = std::ranges::find(formats, text_mime_type, &clipboard_format::mime_type);
    return text != formats.end() ? &*text : nullptr;
}

std::vector<std::byte> bytes_of(std::string_view text) {
    const auto bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

std::string text_of(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Selection owners can change their supported targets after a client reads TARGETS.
struct selection_read : std::enable_shared_from_this<selection_read> {
    x11_display* display = nullptr;
    xcb_atom_t selection = XCB_NONE;
    std::vector<std::string> candidates;
    std::function<void(std::optional<std::vector<std::byte>>)> on_data;

    void attempt(std::size_t index) {
        if (index >= candidates.size()) {
            on_data(std::nullopt);
            return;
        }

        display->convert(
            selection, display->intern(candidates[index]), display->helper, display->current_time(),
            [self = shared_from_this(), index](std::optional<std::vector<std::byte>> data, xcb_atom_t type) {
                if (!data) {
                    self->attempt(index + 1);
                    return;
                }

                if (type == XCB_ATOM_STRING && self->candidates[index] == "STRING") {
                    self->on_data(bytes_of(latin1_to_utf8(text_of(*data))));
                    return;
                }

                self->on_data(std::move(data));
            }
        );
    }
};

}

xcb_atom_t x11_display::take_property() {
    if (!free_properties.empty()) {
        const xcb_atom_t property = free_properties.back();
        free_properties.pop_back();
        return property;
    }

    return intern(std::format("_AQR_SELECTION_{}", properties_made++));
}

void x11_display::release_property(xcb_atom_t property) {
    xcb_delete_property(connection, helper, property);
    free_properties.push_back(property);
}

void x11_display::own_selection(xcb_atom_t selection, std::vector<clipboard_format> formats) {
    if (formats.empty()) {
        disown_selection(selection);
        return;
    }

    auto& stored = owned[selection];
    stored.time = current_time();
    stored.formats = std::move(formats);
    offered_types[selection] = offer_names(stored.formats);
    xcb_set_selection_owner(connection, helper, selection, stored.time);

    // Another client with a later timestamp can keep the selection.
    const auto cookie = xcb_get_selection_owner(connection, selection);
    expect(cookie.sequence, [this, selection](void* data, xcb_generic_error_t*) {
        const auto* reply = static_cast<const xcb_get_selection_owner_reply_t*>(data);

        if (reply && reply->owner != helper) {
            owned.erase(selection);
        }
    });
    flush();
}

void x11_display::disown_selection(xcb_atom_t selection) {
    if (const auto found = owned.find(selection); found != owned.end()) {
        xcb_set_selection_owner(connection, XCB_NONE, selection, found->second.time);
        owned.erase(found);
        offered_types[selection].clear();
        flush();
    }
}

std::vector<std::string> x11_display::selection_types(xcb_atom_t selection) const {
    if (const auto found = owned.find(selection); found != owned.end()) {
        return offer_names(found->second.formats);
    }

    const auto found = offered_types.find(selection);
    return found != offered_types.end() ? found->second : std::vector<std::string>();
}

void x11_display::handle_selection_clear(const xcb_selection_clear_event_t& event) {
    update_time(event.time);
    const auto found = owned.find(event.selection);

    if (found == owned.end() || event.owner != helper) {
        return;
    }

    owned.erase(found);
}

void x11_display::handle_owner_change(xcb_atom_t selection, xcb_window_t owner) {
    if (owner == helper) {
        return;
    }

    owned.erase(selection);
    offered_types[selection].clear();

    if (owner != XCB_NONE && selection != atom(x11_atom::xdnd_selection)) {
        read_targets(selection);
    }
}

void x11_display::read_targets(xcb_atom_t selection) {
    convert(selection, atom(x11_atom::targets), helper, current_time(), [this, selection](std::optional<std::vector<std::byte>> data, xcb_atom_t type) {
        if (!data || type != XCB_ATOM_ATOM || owned.contains(selection)) {
            return;
        }

        std::vector<xcb_atom_t> atoms(data->size() / 4);
        std::memcpy(atoms.data(), data->data(), atoms.size() * 4);
        std::vector<xcb_get_atom_name_cookie_t> cookies;

        for (const xcb_atom_t value : atoms) {
            cookies.push_back(xcb_get_atom_name(connection, value));
        }

        std::vector<std::string> names;

        for (const auto cookie : cookies) {
            auto* reply = xcb_get_atom_name_reply(connection, cookie, nullptr);

            if (!reply) {
                continue;
            }

            std::string name(xcb_get_atom_name_name(reply), static_cast<std::size_t>(xcb_get_atom_name_name_length(reply)));
            std::free(reply);

            if (!std::ranges::contains(meta_targets, name) && !std::ranges::contains(names, name)) {
                names.push_back(std::move(name));
            }
        }

        offered_types[selection] = std::move(names);
    });
}

void x11_display::convert(
    xcb_atom_t selection, xcb_atom_t target, xcb_window_t requestor, xcb_timestamp_t time,
    std::function<void(std::optional<std::vector<std::byte>>, xcb_atom_t)> on_done
) {
    const xcb_atom_t property = take_property();
    xcb_delete_property(connection, requestor, property);
    xcb_convert_selection(connection, requestor, selection, target, property, time);
    incoming.push_back({
        .selection = selection,
        .target = target,
        .property = property,
        .deadline = std::chrono::steady_clock::now() + transfer_timeout,
        .on_done = std::move(on_done),
    });
    flush();
}

void x11_display::request_selection(xcb_atom_t selection, std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
    if (const auto found = owned.find(selection); found != owned.end()) {
        const auto* format = format_for(found->second.formats, mime_type);

        if (!format) {
            on_data(std::nullopt);
            return;
        }

        const auto data = format->data;
        on_data(data());
        return;
    }

    const auto offered = offered_types[selection];
    std::vector<std::string> candidates;

    if (mime_type == text_mime_type) {
        for (const auto name : text_reads) {
            if (offered.empty() || std::ranges::contains(offered, name)) {
                candidates.emplace_back(name);
            }
        }
    } else if (offered.empty() || std::ranges::contains(offered, mime_type)) {
        candidates.emplace_back(mime_type);
    }

    if (candidates.empty()) {
        on_data(std::nullopt);
        return;
    }

    auto read = std::make_shared<selection_read>();
    read->display = this;
    read->selection = selection;
    read->candidates = std::move(candidates);
    read->on_data = std::move(on_data);
    read->attempt(0);
}

void x11_display::handle_selection_notify(const xcb_selection_notify_event_t& event) {
    update_time(event.time);
    const auto found = std::ranges::find_if(incoming, [&](const x11_incoming_transfer& transfer) {
        return transfer.selection == event.selection && transfer.target == event.target && !transfer.incremental && transfer.type == XCB_NONE;
    });

    if (found == incoming.end()) {
        return;
    }

    if (event.property == XCB_NONE) {
        auto failed = std::move(*found);
        incoming.erase(found);
        release_property(failed.property);
        failed.on_done(std::nullopt, XCB_NONE);
        return;
    }

    const xcb_atom_t property = found->property;
    found->type = XCB_ATOM_ANY;
    const auto cookie = xcb_get_property(connection, 1, event.requestor, property, XCB_GET_PROPERTY_TYPE_ANY, 0, maximum_request_bytes / 4);
    expect(cookie.sequence, [this, property](void* data, xcb_generic_error_t*) {
        const auto transfer = std::ranges::find(incoming, property, &x11_incoming_transfer::property);

        if (transfer == incoming.end()) {
            return;
        }

        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (!reply) {
            auto failed = std::move(*transfer);
            incoming.erase(transfer);
            release_property(failed.property);
            failed.on_done(std::nullopt, XCB_NONE);
            return;
        }

        if (reply->type == atom(x11_atom::incr)) {
            transfer->incremental = true;
            transfer->deadline = std::chrono::steady_clock::now() + transfer_timeout;
            return;
        }

        const auto* value = static_cast<const std::byte*>(xcb_get_property_value(reply));
        const auto length = static_cast<std::size_t>(xcb_get_property_value_length(reply));
        auto done = std::move(*transfer);
        incoming.erase(transfer);
        release_property(done.property);
        done.on_done(std::vector<std::byte>(value, value + length), reply->type);
    });
}

// ICCCM INCR transfers start with a size hint. The requestor deletes the property to
// advance each chunk, and the owner writes a zero-length chunk to end the transfer.
bool x11_display::handle_transfer_property(const xcb_property_notify_event_t& event) {
    if (event.state == XCB_PROPERTY_DELETE) {
        const auto found = std::ranges::find_if(outgoing, [&](const x11_outgoing_transfer& transfer) {
            return transfer.requestor == event.window && transfer.property == event.atom;
        });

        if (found == outgoing.end()) {
            return false;
        }

        const std::size_t chunk = std::min(largest_incremental_chunk, static_cast<std::size_t>(maximum_request_bytes / 2));
        const std::size_t count = std::min(chunk, found->data.size() - found->sent);
        xcb_change_property(
            connection, XCB_PROP_MODE_REPLACE, found->requestor, found->property, found->type, 8, static_cast<std::uint32_t>(count),
            found->data.data() + found->sent
        );
        found->sent += count;
        found->deadline = std::chrono::steady_clock::now() + transfer_timeout;

        if (count == 0) {
            outgoing.erase(found);
        }

        flush();
        return true;
    }

    if (event.window != helper || event.state != XCB_PROPERTY_NEW_VALUE) {
        return false;
    }

    const auto found = std::ranges::find_if(incoming, [&](const x11_incoming_transfer& transfer) { return transfer.incremental && transfer.property == event.atom; });

    if (found == incoming.end()) {
        return false;
    }

    const xcb_atom_t property = found->property;
    const auto cookie = xcb_get_property(connection, 1, helper, property, XCB_GET_PROPERTY_TYPE_ANY, 0, maximum_request_bytes / 4);
    expect(cookie.sequence, [this, property](void* data, xcb_generic_error_t*) {
        const auto transfer = std::ranges::find(incoming, property, &x11_incoming_transfer::property);
        auto* reply = static_cast<xcb_get_property_reply_t*>(data);

        if (transfer == incoming.end() || !reply) {
            return;
        }

        const auto* value = static_cast<const std::byte*>(xcb_get_property_value(reply));
        const auto length = static_cast<std::size_t>(xcb_get_property_value_length(reply));
        transfer->deadline = std::chrono::steady_clock::now() + transfer_timeout;

        if (length > 0) {
            transfer->type = reply->type;
            transfer->data.insert(transfer->data.end(), value, value + length);
            return;
        }

        auto done = std::move(*transfer);
        incoming.erase(transfer);
        release_property(done.property);
        done.on_done(std::move(done.data), done.type);
    });
    return true;
}

void x11_display::expire_transfers() {
    const auto now = std::chrono::steady_clock::now();
    std::erase_if(outgoing, [now](const x11_outgoing_transfer& transfer) { return transfer.deadline <= now; });
    std::vector<x11_incoming_transfer> expired;

    for (auto transfer = incoming.begin(); transfer != incoming.end();) {
        if (transfer->deadline > now) {
            ++transfer;
            continue;
        }

        expired.push_back(std::move(*transfer));
        transfer = incoming.erase(transfer);
    }

    for (auto& transfer : expired) {
        release_property(transfer.property);
        transfer.on_done(std::nullopt, XCB_NONE);
    }
}

void x11_display::handle_selection_request(const xcb_selection_request_event_t& event) {
    update_time(event.time);
    xcb_selection_notify_event_t notify{};
    notify.response_type = XCB_SELECTION_NOTIFY;
    notify.time = event.time;
    notify.requestor = event.requestor;
    notify.selection = event.selection;
    notify.target = event.target;
    notify.property = XCB_NONE;
    // ICCCM compatibility allows a requestor to omit the property and use the target atom as its name.
    const xcb_atom_t property = event.property != XCB_NONE ? event.property : event.target;
    const auto found = owned.find(event.selection);
    const auto send = [&] {
        xcb_send_event(connection, 0, event.requestor, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char*>(&notify));
        flush();
    };

    if (found == owned.end() || (event.time != XCB_CURRENT_TIME && event.time < found->second.time && found->second.time != XCB_CURRENT_TIME)) {
        send();
        return;
    }

    const auto& formats = found->second.formats;
    const auto write = [&](xcb_atom_t target, xcb_atom_t destination) {
        if (target == atom(x11_atom::targets)) {
            std::vector<xcb_atom_t> targets = {atom(x11_atom::targets), atom(x11_atom::multiple), atom(x11_atom::timestamp)};

            for (const auto& name : offer_names(formats)) {
                targets.push_back(intern(name));
            }

            set_atoms(event.requestor, destination, targets);
            return true;
        }

        if (target == atom(x11_atom::timestamp)) {
            const std::uint32_t time = found->second.time;
            set_property(event.requestor, destination, XCB_ATOM_INTEGER, 32, std::as_bytes(std::span(&time, 1)));
            return true;
        }

        const std::string name = atom_name(target);
        const auto* format = format_for(formats, name);

        if (!format) {
            return false;
        }

        auto data = invoke_callback(format->data);
        xcb_atom_t type = target;

        if (name == "STRING") {
            data = bytes_of(utf8_to_latin1(text_of(data)));
        } else if (name == "TEXT") {
            type = atom(x11_atom::utf8_string);
        }

        if (data.size() <= std::min(largest_incremental_chunk, static_cast<std::size_t>(maximum_request_bytes / 2))) {
            set_property(event.requestor, destination, type, 8, data);
            return true;
        }

        if (!find(event.requestor) && event.requestor != helper) {
            const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
            xcb_change_window_attributes(connection, event.requestor, XCB_CW_EVENT_MASK, &events);
        }

        const auto size = static_cast<std::uint32_t>(std::min<std::size_t>(data.size(), std::numeric_limits<std::uint32_t>::max()));
        set_property(event.requestor, destination, atom(x11_atom::incr), 32, std::as_bytes(std::span(&size, 1)));
        outgoing.push_back({
            .requestor = event.requestor,
            .property = destination,
            .type = type,
            .data = std::move(data),
            .deadline = std::chrono::steady_clock::now() + transfer_timeout,
        });
        return true;
    };

    if (event.target == atom(x11_atom::multiple)) {
        if (event.property == XCB_NONE) {
            send();
            return;
        }

        auto* reply = xcb_get_property_reply(
            connection, xcb_get_property(connection, 0, event.requestor, event.property, atom(x11_atom::atom_pair), 0, 1024), nullptr
        );

        if (!reply) {
            send();
            return;
        }

        const auto* values = static_cast<const xcb_atom_t*>(xcb_get_property_value(reply));
        std::vector<xcb_atom_t> pairs(values, values + xcb_get_property_value_length(reply) / 4);
        std::free(reply);

        for (std::size_t index = 0; index + 1 < pairs.size(); index += 2) {
            if (pairs[index + 1] == XCB_NONE || !write(pairs[index], pairs[index + 1])) {
                pairs[index + 1] = XCB_NONE;
            }
        }

        set_property(event.requestor, event.property, atom(x11_atom::atom_pair), 32, std::as_bytes(std::span(pairs)));
        notify.property = event.property;
        send();
        return;
    }

    if (write(event.target, property)) {
        notify.property = property;
    }

    send();
}

void x11_display::hand_over_clipboard() {
    const xcb_atom_t clipboard = atom(x11_atom::clipboard);

    if (!connection || xcb_connection_has_error(connection) || !owned.contains(clipboard)) {
        return;
    }

    auto* owner = xcb_get_selection_owner_reply(connection, xcb_get_selection_owner(connection, atom(x11_atom::clipboard_manager)), nullptr);
    const bool managed = owner && owner->owner != XCB_NONE;
    std::free(owner);

    if (!managed) {
        return;
    }

    // The manager converts each target that SAVE_TARGETS lists while this client waits.
    std::vector<xcb_atom_t> targets;

    for (const auto& name : offer_names(owned[clipboard].formats)) {
        targets.push_back(intern(name));
    }

    const xcb_atom_t property = take_property();
    set_atoms(helper, property, targets);
    const xcb_atom_t save = atom(x11_atom::save_targets);
    xcb_convert_selection(connection, helper, atom(x11_atom::clipboard_manager), save, property, current_time());
    xcb_flush(connection);
    const auto deadline = std::chrono::steady_clock::now() + manager_timeout;

    while (std::chrono::steady_clock::now() < deadline && !xcb_connection_has_error(connection)) {
        auto* event = xcb_poll_for_event(connection);

        if (!event) {
            pollfd waiting{.fd = xcb_get_file_descriptor(connection), .events = POLLIN, .revents = 0};
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            poll(&waiting, 1, static_cast<int>(std::max<std::chrono::milliseconds::rep>(remaining.count(), 0)));
            continue;
        }

        const std::uint8_t type = event->response_type & 0x7f;
        bool finished = false;

        if (type == XCB_SELECTION_REQUEST) {
            handle_selection_request(*reinterpret_cast<const xcb_selection_request_event_t*>(event));
        } else if (type == XCB_PROPERTY_NOTIFY) {
            handle_transfer_property(*reinterpret_cast<const xcb_property_notify_event_t*>(event));
        } else if (type == XCB_SELECTION_NOTIFY) {
            const auto& notify = *reinterpret_cast<const xcb_selection_notify_event_t*>(event);
            finished = notify.selection == atom(x11_atom::clipboard_manager) && notify.target == save;
        }

        std::free(event);

        if (finished && outgoing.empty()) {
            break;
        }
    }
}

void x11_window::set_clipboard(std::vector<clipboard_format> formats) {
    display->own_selection(display->atom(x11_atom::clipboard), std::move(formats));
}

std::vector<std::string> x11_window::clipboard_mime_types() const {
    return display->selection_types(display->atom(x11_atom::clipboard));
}

void x11_window::request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
    display->request_selection(display->atom(x11_atom::clipboard), mime_type, std::move(on_data));
}

void x11_window::set_primary_selection_text(std::string text) {
    auto bytes = std::make_shared<const std::vector<std::byte>>(bytes_of(text));
    display->own_selection(XCB_ATOM_PRIMARY, {{.mime_type = std::string(text_mime_type), .data = [bytes] { return *bytes; }}});
}

void x11_window::request_primary_selection_text(std::function<void(std::string)> on_text) {
    display->request_selection(XCB_ATOM_PRIMARY, text_mime_type, [on_text = std::move(on_text)](std::optional<std::vector<std::byte>> data) {
        on_text(data ? text_of(*data) : std::string());
    });
}

void x11_layer_surface::set_clipboard(std::vector<clipboard_format> formats) {
    display->own_selection(display->atom(x11_atom::clipboard), std::move(formats));
}

std::vector<std::string> x11_layer_surface::clipboard_mime_types() const {
    return display->selection_types(display->atom(x11_atom::clipboard));
}

void x11_layer_surface::request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
    display->request_selection(display->atom(x11_atom::clipboard), mime_type, std::move(on_data));
}

void x11_layer_surface::set_primary_selection_text(std::string text) {
    auto bytes = std::make_shared<const std::vector<std::byte>>(bytes_of(text));
    display->own_selection(XCB_ATOM_PRIMARY, {{.mime_type = std::string(text_mime_type), .data = [bytes] { return *bytes; }}});
}

void x11_layer_surface::request_primary_selection_text(std::function<void(std::string)> on_text) {
    display->request_selection(XCB_ATOM_PRIMARY, text_mime_type, [on_text = std::move(on_text)](std::optional<std::vector<std::byte>> data) {
        on_text(data ? text_of(*data) : std::string());
    });
}
}
