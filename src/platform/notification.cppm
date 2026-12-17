export module aqr.platform:notification;

import std;
import aqr.core;
import :wait;

namespace aqr {

/**
    How urgently a desktop notification asks for attention. Desktops may show urgent notifications
    over fullscreen windows and keep them until the user dismisses them.
*/
export enum class notification_priority : std::uint8_t {
    low,
    normal,
    high,
    urgent,
};

/**
    An action of the application, named for the desktop, which can start the application to run it.
    The handler registered for its name with `aqr::handle_app_action` receives its parameter.
*/
export struct app_action {
    std::string name;
    std::string parameter{};

    bool operator==(const app_action&) const = default;
};

}

namespace aqr::detail {

// The notification server uses straight-alpha RGBA. The portal takes PNG.
export struct notification_image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    std::vector<std::byte> png;

    bool operator==(const notification_image&) const = default;
};

export struct notification_button {
    std::string label;
    app_action action;

    bool operator==(const notification_button&) const = default;
};

export struct notification_content {
    std::string title;
    std::string body;
    std::string icon_name;
    notification_image image;
    notification_priority priority = notification_priority::normal;
    // With no activation action, the desktop handles a click on the notification.
    std::optional<app_action> activate;
    std::vector<notification_button> buttons;

    bool operator==(const notification_content&) const = default;
};

export struct notification_event {
    std::string id;
    app_action action;

    bool operator==(const notification_event&) const = default;
};

export class notification_backend {
public:
    virtual ~notification_backend() = default;

    virtual void show(const std::string& id, const notification_content& content) = 0;
    virtual void close(const std::string& id) = 0;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;
    // The desktop can deliver an action from a notification posted by an earlier application run.
    virtual std::vector<notification_event> dispatch() = 0;
};

struct notification_connection_options {
    // Desktop entries are identified here without the .desktop suffix.
    std::string app_id{};
    std::string bus_address{};
    bool portal = false;
};

export std::expected<std::unique_ptr<notification_backend>, std::string> connect_notifications(const notification_connection_options& options);

// The desktop can start the application to deliver an action.
export class app_action_backend {
public:
    virtual ~app_action_backend() = default;

    virtual std::optional<wait_source> source() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;
    virtual std::vector<app_action> dispatch() = 0;
};

export std::expected<std::unique_ptr<app_action_backend>, std::string> serve_app_actions(const std::string& app_id, const std::string& bus_address = {});

// Desktop file IDs used for D-Bus activation follow the bus name rules.
export bool valid_app_id(std::string_view id) {
    if (id.empty() || id.size() > 255 || !id.contains('.')) {
        return false;
    }

    for (const auto part : id | std::views::split('.')) {
        const std::string_view element(part.begin(), part.end());

        if (element.empty() || (element.front() >= '0' && element.front() <= '9')) {
            return false;
        }

        const bool allowed = std::ranges::all_of(element, [](char character) {
            return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') ||
                   character == '_' || character == '-';
        });

        if (!allowed) {
            return false;
        }
    }

    return true;
}

// org.freedesktop.Application derives its object path from the app ID.
export std::string app_object_path(std::string_view id) {
    std::string path = "/";

    for (const char character : id) {
        path += character == '.' ? '/' : character == '-' ? '_'
                                                          : character;
    }

    return path;
}

// Notification servers can interpret plain body text as markup.
export std::string escape_notification_markup(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());

    for (const char character : text) {
        switch (character) {
        case '&':
            escaped += "&amp;";
            break;
        case '<':
            escaped += "&lt;";
            break;
        case '>':
            escaped += "&gt;";
            break;
        default:
            escaped += character;
        }
    }

    return escaped;
}

}
