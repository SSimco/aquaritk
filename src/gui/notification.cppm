export module aqr.gui:notification;

import std;
import aqr.core;
import aqr.image;
import aqr.platform;

namespace aqr::detail {
struct notification_access;
}

namespace aqr {

/** A desktop notification service is unavailable. */
export enum class notification_error : std::uint8_t {
    unavailable,
};

/**
    A notification that the desktop shows outside the application's windows, and keeps in its list
    of notifications. Send it with `aqr::notify`.
*/
export class notification {
public:
    /** Creates a notification with the given title. */
    explicit notification(std::string title) : title_(std::move(title)) {}

    /** Plain text, which may have several lines. */
    notification body(std::string text) const {
        auto result = *this;
        result.body_ = std::move(text);
        return result;
    }

    /** Names an icon from the desktop's icon theme, which shows when the notification has no image. */
    notification icon_name(std::string name) const {
        auto result = *this;
        result.icon_name_ = std::move(name);
        return result;
    }

    /** Supplies an image to display beside the notification. */
    notification icon(image_content content) const {
        auto result = *this;
        result.icon_ = std::move(content);
        return result;
    }

    /** Sets the urgency reported to the desktop. */
    notification priority(notification_priority value) const {
        auto result = *this;
        result.priority_ = value;
        return result;
    }

    /**
        Sets the action for a click on the notification itself. With the Linux notification server,
        AquariTK can ignore a click while an update changes this action.
    */
    notification on_activate(app_action action) const {
        auto result = *this;
        result.activate_ = checked(std::move(action));
        return result;
    }

    /** Adds a button. Desktops show a few at most, in the order added. */
    notification action(std::string label, app_action action) const {
        auto result = *this;
        result.buttons_.push_back({.label = std::move(label), .action = checked(std::move(action))});
        return result;
    }

private:
    friend struct detail::notification_access;

    static app_action checked(app_action action) {
        detail::require(!action.name.empty(), "An app action needs a name");
        return action;
    }

    std::string title_;
    std::string body_;
    std::string icon_name_;
    std::optional<image_content> icon_;
    notification_priority priority_ = notification_priority::normal;
    std::optional<app_action> activate_;
    std::vector<detail::notification_button> buttons_;
};

/**
    Refers to a notification that `aqr::notify` sent. Copies refer to the same notification, which
    stays when they are destroyed.
*/
export class notification_handle {
public:
    /** Creates an empty handle that refers to no notification. */
    notification_handle() = default;

    /**
        Replaces the notification's content and actions, in place where the desktop can. A closed
        notification shows again.
    */
    void update(const notification& replacement) const;

    /**
        Withdraws the notification. Its actions don't run afterwards, except one that the portal has
        already sent through org.freedesktop.Application, which doesn't say which notification it
        came from.
    */
    void close() const;

private:
    friend struct detail::notification_access;

    explicit notification_handle(std::string id) : id_(std::move(id)) {}

    std::string id_;
};

}

namespace aqr::detail {

constexpr log_category notification_log{"aqr.gui.notification"};

constexpr int notification_image_longest_side = 128;

struct app_action_handlers {
    std::map<std::string, std::shared_ptr<std::function<void(const std::string&)>>, std::less<>> named;
    std::shared_ptr<std::function<void(const app_action&)>> unknown;

    bool empty() const { return named.empty() && !unknown; }
};

app_action_handlers& app_actions() {
    thread_local app_action_handlers handlers;
    return handlers;
}

struct notification_host {
    std::function<std::string()> app_id;
    std::string bus_address;
    std::optional<bool> portal;
    std::unique_ptr<notification_backend> backend;
    bool connect_failed = false;
    std::unique_ptr<app_action_backend> actions;
    bool actions_tried = false;
    std::deque<notification_event> events;
    std::deque<app_action> activations;
    std::string prefix;
    std::uint64_t sent = 0;
};

export notification_host& notifications() {
    thread_local notification_host host;
    return host;
}

export class notification_scope {
public:
    explicit notification_scope(std::function<std::string()> app_id) { notifications().app_id = std::move(app_id); }
    ~notification_scope() { notifications() = {}; }
    notification_scope(const notification_scope&) = delete;
    notification_scope& operator=(const notification_scope&) = delete;
};

void serve_app_actions_once(notification_host& host) {
    if (host.actions_tried || app_actions().empty() || !host.app_id) {
        return;
    }

    host.actions_tried = true;
    const auto app_id = host.app_id();

    if (app_id.empty()) {
        log_warning(notification_log, "Set the main window's app_id to receive app actions from the desktop");
        return;
    }

    auto served = serve_app_actions(app_id, host.bus_address);

    if (served) {
        host.actions = *std::move(served);
    } else {
        log_warning(notification_log, "Can't receive app actions from the desktop: {}", served.error());
    }
}

export void wait_for_notifications(std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline) {
    auto& host = notifications();
    serve_app_actions_once(host);

    const auto add = [&](const auto& backend) {
        if (!backend) {
            return;
        }

        if (const auto source = backend->source()) {
            sources.push_back(*source);
        }

        if (const auto due = backend->deadline(); due && (!deadline || *due < *deadline)) {
            deadline = due;
        }
    };
    add(host.backend);
    add(host.actions);
}

export void run_app_action(const app_action& action) {
    const auto& handlers = app_actions();

    if (const auto found = handlers.named.find(action.name); found != handlers.named.end()) {
        const auto handler = found->second;
        aqr::detail::invoke_callback(*handler, action.parameter);
    } else if (handlers.unknown) {
        const auto handler = handlers.unknown;
        aqr::detail::invoke_callback(*handler, action);
    } else {
        log_warning(notification_log, "No handler runs the app action {}", action.name);
    }
}

export void dispatch_notifications() {
    auto& host = notifications();

    if (host.backend) {
        std::ranges::move(host.backend->dispatch(), std::back_inserter(host.events));
    }

    if (host.actions) {
        std::ranges::move(host.actions->dispatch(), std::back_inserter(host.activations));
    }

    while (!host.activations.empty()) {
        const auto action = std::move(host.activations.front());
        host.activations.pop_front();
        run_app_action(action);
    }

    while (!host.events.empty()) {
        const auto event = std::move(host.events.front());
        host.events.pop_front();
        run_app_action(event.action);
    }
}

notification_backend* notification_service() {
    auto& host = notifications();

    if (!host.app_id) {
        return nullptr;
    }

    if (!host.backend && !host.connect_failed) {
        auto connected = connect_notifications({
            .app_id = host.app_id(),
            .bus_address = host.bus_address,
            .portal = host.portal.value_or(sandboxed()),
        });

        if (connected) {
            host.backend = *std::move(connected);
        } else {
            host.connect_failed = true;
            log_warning(notification_log, "Can't show notifications: {}", connected.error());
        }
    }

    return host.backend.get();
}

std::optional<image> notification_picture(const image_content& content) {
    if (const auto* document = std::get_if<svg_document>(&content)) {
        const aqr::size natural = document->size();
        const float longest = std::max(natural.width, natural.height);

        if (document->empty() || !(longest > 0)) {
            return std::nullopt;
        }

        const auto side = [&](float length) {
            return std::max(1, static_cast<int>(std::lround(length * static_cast<float>(notification_image_longest_side) / longest)));
        };
        auto rasterized = document->rasterize(side(natural.width), side(natural.height));
        return rasterized ? std::optional(*std::move(rasterized)) : std::nullopt;
    }

    const auto& picture = std::get<image>(content);

    if (picture.empty()) {
        return std::nullopt;
    }

    const int longest = std::max(picture.width(), picture.height());

    if (longest <= notification_image_longest_side) {
        return picture;
    }

    return reduce_image(
        picture,
        {
            .width = std::max(1, picture.width() * notification_image_longest_side / longest),
            .height = std::max(1, picture.height() * notification_image_longest_side / longest),
        }
    );
}

notification_image notification_image_of(const image_content& content) {
    const auto picture = notification_picture(content);

    if (!picture) {
        return {};
    }

    notification_image result{.width = picture->width(), .height = picture->height(), .rgba = {}, .png = {}};
    const auto premultiplied = picture->rgba();
    result.rgba.resize(premultiplied.size());

    for (std::size_t index = 0; index < premultiplied.size(); index += 4) {
        const unsigned alpha = premultiplied[index + 3];

        for (std::size_t channel = 0; channel < 3; ++channel) {
            result.rgba[index + channel] =
                alpha == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(std::min(255u, (premultiplied[index + channel] * 255u + alpha / 2) / alpha));
        }

        result.rgba[index + 3] = static_cast<std::uint8_t>(alpha);
    }

    if (auto encoded = encode_png(*picture)) {
        result.png = *std::move(encoded);
    }

    return result;
}

struct notification_access {
    static notification_handle handle(std::string id) { return notification_handle(std::move(id)); }

    static notification_content content(const notification& from) {
        return {
            .title = from.title_,
            .body = from.body_,
            .icon_name = from.icon_name_,
            .image = from.icon_ ? notification_image_of(*from.icon_) : notification_image{},
            .priority = from.priority_,
            .activate = from.activate_,
            .buttons = from.buttons_,
        };
    }

    static const std::string& id(const notification_handle& handle) { return handle.id_; }
};
}

namespace aqr {

/**
    Shows the notification on the desktop. Notifications need `aqr::run`, and are unavailable
    before it starts and after it returns.
*/
export std::expected<notification_handle, notification_error> notify(const notification& content) {
    auto* backend = detail::notification_service();

    if (!backend) {
        return std::unexpected(notification_error::unavailable);
    }

    auto& host = detail::notifications();

    if (host.prefix.empty()) {
        // Desktop notifications can keep their IDs after the sending process exits.
        host.prefix = std::format("aqr-{:08x}", std::random_device()());
    }

    const auto id = std::format("{}-{}", host.prefix, ++host.sent);
    backend->show(id, detail::notification_access::content(content));
    return detail::notification_access::handle(id);
}

void notification_handle::update(const notification& replacement) const {
    auto* backend = detail::notification_service();

    if (backend && !id_.empty()) {
        backend->show(id_, detail::notification_access::content(replacement));
    }
}

void notification_handle::close() const {
    auto& host = detail::notifications();

    if (id_.empty() || !host.backend) {
        return;
    }

    std::erase_if(host.events, [this](const detail::notification_event& event) { return event.id == id_; });
    host.backend->close(id_);
}

/**
    Registers or replaces the handler for a named app action. The handler receives the action's
    string parameter on the UI thread. Register it before `aqr::run` to receive startup actions.

    A portal notification can start the app through D-Bus after it exits. Its desktop file needs
    `DBusActivatable=true` and the main window's `app_id` or tray icon's `id` as its name. A D-Bus
    service file starts the app. Any program on the session bus can send an action, so treat names
    and parameters as untrusted input.
*/
export void handle_app_action(std::string name, std::function<void(const std::string& parameter)> handler) {
    detail::require(!name.empty(), "An app action needs a name");
    detail::require(static_cast<bool>(handler), "An app action needs a handler; remove one with aqr::remove_app_action");
    detail::app_actions().named.insert_or_assign(std::move(name), std::make_shared<std::function<void(const std::string&)>>(std::move(handler)));
}

/** Unregisters the handler for the given app action name. */
export void remove_app_action(std::string_view name) {
    auto& named = detail::app_actions().named;

    if (const auto found = named.find(name); found != named.end()) {
        named.erase(found);
    }
}

/**
    Runs the handler for app actions whose names have no handler, such as from notifications that an
    earlier version sent. An empty function removes it.
*/
export void handle_unknown_app_actions(std::function<void(const app_action&)> handler) {
    detail::app_actions().unknown = handler ? std::make_shared<std::function<void(const app_action&)>>(std::move(handler)) : nullptr;
}

}
