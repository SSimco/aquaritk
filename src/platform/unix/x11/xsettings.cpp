module;

#include <xcb/xcb.h>

module aqr.platform;

import std;
import :x11;

namespace aqr::detail {

std::unique_ptr<x11_preference_reader> x11_preference_reader::connect() {
    // Desktops such as GNOME start Xwayland when a client connects, which Wayland clients mustn't
    // cause.
    const char* backend = std::getenv("AQR_BACKEND");
    const bool x11 = backend && std::string_view(backend) == "x11";

    if (!std::getenv("DISPLAY") || (std::getenv("WAYLAND_DISPLAY") && !x11)) {
        return nullptr;
    }

    int screen = 0;
    xcb_connection_t* connection = xcb_connect(nullptr, &screen);

    if (xcb_connection_has_error(connection)) {
        xcb_disconnect(connection);
        return nullptr;
    }

    auto reader = std::make_unique<x11_preference_reader>();
    reader->connection_ = connection;

    for (auto roots = xcb_setup_roots_iterator(xcb_get_setup(connection)); roots.rem > 0; xcb_screen_next(&roots), --screen) {
        if (screen == 0) {
            reader->root_ = roots.data->root;
            break;
        }
    }

    const auto intern = [connection](std::string_view name) {
        auto* reply = xcb_intern_atom_reply(connection, xcb_intern_atom(connection, 0, static_cast<std::uint16_t>(name.size()), name.data()), nullptr);
        const xcb_atom_t value = reply ? reply->atom : XCB_NONE;
        std::free(reply);
        return value;
    };
    int number = 0;

    if (const char* display = std::getenv("DISPLAY")) {
        const std::string_view name = display;

        if (const auto dot = name.rfind('.'); dot != std::string_view::npos && dot > name.rfind(':')) {
            std::from_chars(name.data() + dot + 1, name.data() + name.size(), number);
        }
    }

    reader->selection_ = intern(std::format("_XSETTINGS_S{}", number));
    reader->property_ = intern("_XSETTINGS_SETTINGS");
    reader->manager_ = intern("MANAGER");
    // A new settings manager announces itself with a MANAGER message to the root window.
    const std::uint32_t events = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_change_window_attributes(connection, reader->root_, XCB_CW_EVENT_MASK, &events);
    reader->find_owner();
    xcb_flush(connection);
    return reader;
}

x11_preference_reader::~x11_preference_reader() {
    if (connection_) {
        xcb_disconnect(connection_);
    }
}

wait_source x11_preference_reader::source() const {
    return posix_wait_source{.fd = xcb_get_file_descriptor(connection_)};
}

void x11_preference_reader::find_owner() {
    auto* reply = xcb_get_selection_owner_reply(connection_, xcb_get_selection_owner(connection_, selection_), nullptr);
    owner_ = reply ? reply->owner : XCB_NONE;
    std::free(reply);

    if (owner_ != XCB_NONE) {
        const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
        xcb_change_window_attributes(connection_, owner_, XCB_CW_EVENT_MASK, &events);
    }

    read();
}

void x11_preference_reader::read() {
    current_ = {};

    if (owner_ == XCB_NONE) {
        return;
    }

    auto* reply = xcb_get_property_reply(connection_, xcb_get_property(connection_, 0, owner_, property_, property_, 0, 65536), nullptr);

    if (reply && reply->type == property_) {
        current_ = parse_xsettings({static_cast<const std::byte*>(xcb_get_property_value(reply)), static_cast<std::size_t>(xcb_get_property_value_length(reply))});
    }

    std::free(reply);
}

bool x11_preference_reader::dispatch() {
    const desktop_preferences before = current_;

    while (auto* event = xcb_poll_for_event(connection_)) {
        const std::uint8_t type = event->response_type & 0x7f;

        if (type == XCB_CLIENT_MESSAGE) {
            const auto& message = *reinterpret_cast<const xcb_client_message_event_t*>(event);

            if (message.type == manager_ && message.data.data32[1] == selection_) {
                find_owner();
            }
        } else if (type == XCB_PROPERTY_NOTIFY) {
            const auto& property = *reinterpret_cast<const xcb_property_notify_event_t*>(event);

            if (property.window == owner_ && property.atom == property_) {
                read();
            }
        } else if (type == XCB_DESTROY_NOTIFY && reinterpret_cast<const xcb_destroy_notify_event_t*>(event)->window == owner_) {
            owner_ = XCB_NONE;
            find_owner();
        }

        std::free(event);
    }

    xcb_flush(connection_);
    return current_ != before;
}

}
