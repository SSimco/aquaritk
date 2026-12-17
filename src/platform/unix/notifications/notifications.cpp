module;

#include <errno.h>
#include <poll.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

constexpr const char* server_service = "org.freedesktop.Notifications";
constexpr const char* server_path = "/org/freedesktop/Notifications";
constexpr const char* server_interface = "org.freedesktop.Notifications";
constexpr const char* portal_service = "org.freedesktop.portal.Desktop";
constexpr const char* portal_path = "/org/freedesktop/portal/desktop";
constexpr const char* portal_interface = "org.freedesktop.portal.Notification";
constexpr const char* application_interface = "org.freedesktop.Application";
// The protocol uses the same key for a click on the notification itself across replacements.
constexpr std::string_view default_key = "default";
constexpr std::string_view app_prefix = "app.";
constexpr log_category notification_log{"aqr.platform.notifications"};
constexpr std::chrono::seconds exit_delivery_wait{1};

std::string error_text(int status) { return std::generic_category().message(-status); }

std::expected<sd_bus*, std::string> open_bus(const std::string& address) {
    sd_bus* bus = nullptr;
    int status = 0;

    if (address.empty()) {
        status = sd_bus_open_user(&bus);
    } else {
        status = sd_bus_new(&bus);

        if (status >= 0) {
            status = sd_bus_set_address(bus, address.c_str());
        }

        if (status >= 0) {
            status = sd_bus_set_bus_client(bus, 1);
        }

        if (status >= 0) {
            status = sd_bus_start(bus);
        }
    }

    if (status < 0) {
        sd_bus_flush_close_unref(bus);
        return std::unexpected(std::format("Can't connect to the session bus: {}", error_text(status)));
    }

    return bus;
}

class bus_pump {
public:
    explicit bus_pump(sd_bus* bus) : bus_(bus) {}
    bus_pump(const bus_pump&) = delete;
    bus_pump& operator=(const bus_pump&) = delete;
    ~bus_pump() { sd_bus_flush_close_unref(bus_); }

    sd_bus* bus() const { return bus_; }
    bool broken() const { return broken_; }

    std::optional<wait_source> source() const {
        if (broken_) {
            return std::nullopt;
        }

        const int fd = sd_bus_get_fd(bus_);
        const int events = sd_bus_get_events(bus_);

        if (fd < 0 || events < 0) {
            return std::nullopt;
        }

        return posix_wait_source{.fd = fd, .read = (events & POLLIN) != 0, .write = (events & POLLOUT) != 0};
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const {
        std::uint64_t timeout = 0;

        if (broken_ || sd_bus_get_timeout(bus_, &timeout) < 0 || timeout == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }

        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    void process() {
        if (broken_) {
            return;
        }

        int status = 0;

        while ((status = sd_bus_process(bus_, nullptr)) > 0) {
        }

        if (status < 0) {
            broken_ = true;
        }
    }

    void flush() {
        if (!broken_ && sd_bus_flush(bus_) < 0) {
            broken_ = true;
        }
    }

private:
    sd_bus* bus_ = nullptr;
    bool broken_ = false;
};

std::string read_parameter(sd_bus_message* message) {
    std::string parameter;

    if (sd_bus_message_enter_container(message, 'a', "v") <= 0) {
        return parameter;
    }

    const char* contents = nullptr;

    if (sd_bus_message_peek_type(message, nullptr, &contents) > 0 && contents && std::string_view(contents) == "s") {
        const char* text = nullptr;

        if (sd_bus_message_enter_container(message, 'v', "s") > 0) {
            if (sd_bus_message_read(message, "s", &text) > 0 && text) {
                parameter = text;
            }

            sd_bus_message_exit_container(message);
        }
    }

    return parameter;
}

template <class Append>
int append_entry(sd_bus_message* message, const char* key, const char* signature, Append append_value) {
    int status = sd_bus_message_open_container(message, 'e', "sv");

    if (status >= 0) {
        status = sd_bus_message_append(message, "s", key);
    }

    if (status >= 0) {
        status = sd_bus_message_open_container(message, 'v', signature);
    }

    if (status >= 0) {
        status = append_value();
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    if (status >= 0) {
        status = sd_bus_message_close_container(message);
    }

    return status;
}

int append_string_entry(sd_bus_message* message, const char* key, const std::string& value) {
    return append_entry(message, key, "s", [&] { return sd_bus_message_append(message, "s", value.c_str()); });
}

std::uint8_t urgency(notification_priority priority) {
    switch (priority) {
    case notification_priority::low:
        return 0;
    case notification_priority::normal:
    case notification_priority::high:
        return 1;
    case notification_priority::urgent:
        return 2;
    }

    return 1;
}

const char* priority_name(notification_priority priority) {
    switch (priority) {
    case notification_priority::low:
        return "low";
    case notification_priority::normal:
        return "normal";
    case notification_priority::high:
        return "high";
    case notification_priority::urgent:
        return "urgent";
    }

    return "normal";
}

void log_refusal(sd_bus_message* reply) {
    const sd_bus_error* error = sd_bus_message_get_error(reply);
    log_warning(notification_log, "The desktop refused a notification: {}", error && error->message ? error->message : "no reason given");
}

class server_notifications final : public notification_backend {
public:
    server_notifications(sd_bus* bus, notification_connection_options options) : pump_(bus), options_(std::move(options)) {}

    server_notifications(const server_notifications&) = delete;
    server_notifications& operator=(const server_notifications&) = delete;

    ~server_notifications() override {
        deliver_before_exit();

        for (auto& [id, entry] : shown_) {
            sd_bus_slot_unref(entry->call);
        }

        sd_bus_slot_unref(signals_);
        sd_bus_slot_unref(owner_match_);
        sd_bus_slot_unref(capabilities_call_);
    }

    std::expected<void, std::string> start() {
        if (const int status = sd_bus_match_signal(pump_.bus(), &signals_, server_service, server_path, server_interface, nullptr, handle_signal, this);
            status < 0) {
            return std::unexpected(std::format("Can't watch the notification server: {}", error_text(status)));
        }

        const auto owner_rule = std::format(
            "type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',"
            "member='NameOwnerChanged',arg0='{}'",
            server_service
        );

        if (const int status = sd_bus_add_match(pump_.bus(), &owner_match_, owner_rule.c_str(), handle_owner, this); status < 0) {
            return std::unexpected(std::format("Can't watch the notification server: {}", error_text(status)));
        }

        if (const int status = query_capabilities(); status < 0) {
            return std::unexpected(std::format("Can't ask the notification server: {}", error_text(status)));
        }

        pump_.flush();
        return {};
    }

    void show(const std::string& id, const notification_content& content) override {
        auto& entry = shown_[id];

        if (!entry) {
            entry = std::make_unique<shown>(this, id);
        }

        entry->unsent = content;
        entry->closing = false;
        settle(*entry);
        pump_.flush();
    }

    void close(const std::string& id) override {
        const auto found = shown_.find(id);

        if (found == shown_.end()) {
            return;
        }

        auto& entry = *found->second;
        entry.unsent.reset();
        entry.closing = true;

        if (entry.call) {
            return;
        }

        if (entry.on_server) {
            close_on_server(*entry.on_server);
            pump_.flush();
        } else {
            shown_.erase(found);
        }
    }

    std::optional<wait_source> source() const override { return pump_.source(); }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return pump_.deadline(); }

    std::vector<notification_event> dispatch() override {
        pump_.process();
        pump_.flush();
        return std::exchange(events_, {});
    }

private:
    struct server_id {
        std::string server;
        std::uint32_t number = 0;

        auto operator<=>(const server_id&) const = default;
    };

    struct generation_content {
        std::uint64_t generation = 0;
        notification_content content;
    };

    struct shown {
        server_notifications* owner = nullptr;
        std::string id;
        std::optional<server_id> on_server;
        std::optional<generation_content> displayed;
        std::optional<generation_content> sending;
        std::optional<notification_content> unsent;
        sd_bus_slot* call = nullptr;
        bool closing = false;
    };

    struct held_action {
        server_id from;
        std::string key;
    };

    void deliver_before_exit() {
        const auto until = std::chrono::steady_clock::now() + exit_delivery_wait;

        const auto waiting = [](const auto& each) { return each.second->unsent.has_value() || (each.second->closing && each.second->call); };

        while (!pump_.broken() && std::ranges::any_of(shown_, waiting)) {
            const auto left = std::chrono::duration_cast<std::chrono::microseconds>(until - std::chrono::steady_clock::now());

            if (left <= std::chrono::microseconds::zero() || sd_bus_wait(pump_.bus(), static_cast<std::uint64_t>(left.count())) < 0) {
                break;
            }

            pump_.process();
        }

        pump_.flush();
    }

    void send(shown& entry) {
        if (entry.call || !entry.unsent || pump_.broken()) {
            return;
        }

        if (!capabilities_known_) {
            if (!capabilities_call_) {
                query_capabilities();
            }

            return;
        }

        entry.sending = generation_content{.generation = ++generations_, .content = *std::exchange(entry.unsent, std::nullopt)};
        const char* destination = entry.on_server ? entry.on_server->server.c_str() : server_service;
        sd_bus_message* message = nullptr;
        int status = sd_bus_message_new_method_call(pump_.bus(), &message, destination, server_path, server_interface, "Notify");

        if (status >= 0) {
            status = append_notify(message, entry.on_server ? entry.on_server->number : 0, *entry.sending);
        }

        if (status >= 0) {
            status = sd_bus_call_async(pump_.bus(), &entry.call, message, handle_notified, &entry, 0);
        }

        sd_bus_message_unref(message);

        if (status < 0) {
            log_warning(notification_log, "Can't send a notification: {}", error_text(status));
            entry.sending.reset();
        }
    }

    int append_notify(sd_bus_message* message, std::uint32_t replaces, const generation_content& sent) const {
        const auto& content = sent.content;
        const std::string body = markup_ ? escape_notification_markup(content.body) : content.body;
        int status = sd_bus_message_append(message, "susss", options_.app_id.c_str(), replaces, content.icon_name.c_str(), content.title.c_str(), body.c_str());

        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'a', "s");
        }

        if (status >= 0 && actions_ && content.activate) {
            status = sd_bus_message_append(message, "ss", std::string(default_key).c_str(), "");
        }

        for (std::size_t index = 0; status >= 0 && actions_ && index < content.buttons.size(); ++index) {
            status = sd_bus_message_append(message, "ss", button_key(sent.generation, index).c_str(), content.buttons[index].label.c_str());
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'a', "{sv}");
        }

        if (status >= 0) {
            status = append_entry(message, "urgency", "y", [&] { return sd_bus_message_append(message, "y", urgency(content.priority)); });
        }

        if (status >= 0 && !options_.app_id.empty()) {
            status = append_string_entry(message, "desktop-entry", options_.app_id);
        }

        if (status >= 0 && !content.image.rgba.empty()) {
            status = append_entry(message, "image-data", "(iiibiiay)", [&] {
                const auto& image = content.image;
                int appended = sd_bus_message_open_container(message, 'r', "iiibiiay");

                if (appended >= 0) {
                    appended = sd_bus_message_append(message, "iiibii", image.width, image.height, image.width * 4, 1, 8, 4);
                }

                if (appended >= 0) {
                    appended = sd_bus_message_append_array(message, 'y', image.rgba.data(), image.rgba.size());
                }

                if (appended >= 0) {
                    appended = sd_bus_message_close_container(message);
                }

                return appended;
            });
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        if (status >= 0) {
            status = sd_bus_message_append(message, "i", -1);
        }

        return status;
    }

    static std::string button_key(std::uint64_t generation, std::size_t index) { return std::format("{}.{}", generation, index); }

    void close_on_server(const server_id& id) {
        if (!pump_.broken()) {
            sd_bus_call_method_async(pump_.bus(), nullptr, id.server.c_str(), server_path, server_interface, "CloseNotification", nullptr, nullptr, "u", id.number);
        }
    }

    void settle(shown& entry) {
        if (entry.closing && entry.on_server) {
            close_on_server(*entry.on_server);
            return;
        }

        send(entry);

        if (!entry.call && !entry.unsent && !entry.on_server) {
            forget(entry.id);
        }
    }

    void lose(shown& entry) {
        if (entry.on_server) {
            ids_.erase(*entry.on_server);
        }

        entry.on_server.reset();
        entry.displayed.reset();
    }

    void forget(const std::string& id) {
        const auto found = shown_.find(id);

        if (found == shown_.end()) {
            return;
        }

        sd_bus_slot_unref(found->second->call);

        if (found->second->on_server) {
            ids_.erase(*found->second->on_server);
        }

        shown_.erase(found);
    }

    void settle_all() {
        const auto known = std::views::keys(shown_) | std::ranges::to<std::vector>();

        for (const auto& id : known) {
            if (const auto found = shown_.find(id); found != shown_.end()) {
                settle(*found->second);
            }
        }
    }

    int query_capabilities() {
        capabilities_call_ = sd_bus_slot_unref(capabilities_call_);
        capabilities_known_ = false;
        return sd_bus_call_method_async(
            pump_.bus(), &capabilities_call_, server_service, server_path, server_interface, "GetCapabilities", handle_capabilities, this, ""
        );
    }

    std::optional<app_action> chosen_action(const shown& entry, std::string_view key) const {
        if (key == default_key) {
            const auto shown_action = entry.displayed ? entry.displayed->content.activate : std::nullopt;
            const auto sent_action = entry.sending ? entry.sending->content.activate : std::nullopt;

            if (entry.displayed && entry.sending && shown_action != sent_action) {
                log_warning(notification_log, "Ignored a click on a notification while it was replaced");
                return std::nullopt;
            }

            return entry.sending ? sent_action : shown_action;
        }

        const auto dot = key.find('.');
        std::uint64_t generation = 0;
        std::size_t index = 0;

        if (dot == std::string_view::npos ||
            std::from_chars(key.data(), key.data() + dot, generation).ec != std::errc{} ||
            std::from_chars(key.data() + dot + 1, key.data() + key.size(), index).ec != std::errc{}) {
            return std::nullopt;
        }

        for (const auto& candidate : {entry.displayed, entry.sending}) {
            if (candidate && candidate->generation == generation && index < candidate->content.buttons.size()) {
                return candidate->content.buttons[index].action;
            }
        }

        return std::nullopt;
    }

    void report(const shown& entry, std::string_view key) {
        if (entry.closing) {
            return;
        }

        if (const auto chosen = chosen_action(entry, key)) {
            events_.push_back({.id = entry.id, .action = *chosen});
        }
    }

    static int handle_capabilities(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& self = *static_cast<server_notifications*>(data);
        self.capabilities_call_ = sd_bus_slot_unref(self.capabilities_call_);
        self.capabilities_known_ = true;
        self.markup_ = false;
        self.actions_ = false;
        char** capabilities = nullptr;

        if (!sd_bus_message_is_method_error(reply, nullptr) && sd_bus_message_read_strv(reply, &capabilities) >= 0) {
            for (char** each = capabilities; each && *each; ++each) {
                const std::string_view capability = *each;
                self.markup_ = self.markup_ || capability == "body-markup";
                self.actions_ = self.actions_ || capability == "actions";
                std::free(*each);
            }

            std::free(capabilities);
        } else {
            // Servers ignore the actions that they don't support.
            self.actions_ = true;
        }

        self.settle_all();
        return 0;
    }

    static int handle_notified(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& entry = *static_cast<shown*>(data);
        auto& self = *entry.owner;
        entry.call = sd_bus_slot_unref(entry.call);
        std::uint32_t number = 0;
        const char* sender = sd_bus_message_get_sender(reply);

        if (sd_bus_message_is_method_error(reply, nullptr) || !sender || sd_bus_message_read(reply, "u", &number) < 0) {
            // A replacement for a server that has gone shows as a new notification.
            if (entry.on_server && server_gone(reply)) {
                self.lose(entry);

                if (!entry.unsent && !entry.closing) {
                    entry.unsent = std::move(entry.sending->content);
                }
            } else {
                log_refusal(reply);
            }
        } else {
            if (entry.on_server) {
                self.ids_.erase(*entry.on_server);
            }

            entry.on_server = server_id{.server = sender, .number = number};
            entry.displayed = std::exchange(entry.sending, std::nullopt);
            self.ids_[*entry.on_server] = entry.id;
            self.run_held(entry);
        }

        entry.sending.reset();

        if (std::ranges::none_of(self.shown_, [](const auto& each) { return each.second->call != nullptr; })) {
            self.held_.clear();
        }

        self.settle(entry);
        return 0;
    }

    static bool server_gone(sd_bus_message* reply) {
        const sd_bus_error* error = sd_bus_message_get_error(reply);
        return error && (sd_bus_error_has_name(error, SD_BUS_ERROR_SERVICE_UNKNOWN) || sd_bus_error_has_name(error, SD_BUS_ERROR_NAME_HAS_NO_OWNER) ||
                         sd_bus_error_has_name(error, SD_BUS_ERROR_NO_REPLY) || sd_bus_error_has_name(error, SD_BUS_ERROR_DISCONNECTED));
    }

    void run_held(const shown& entry) {
        const auto matched = std::ranges::stable_partition(held_, [&](const held_action& each) { return each.from != *entry.on_server; });

        for (const auto& each : matched) {
            report(entry, each.key);
        }

        held_.erase(matched.begin(), matched.end());
    }

    static int handle_signal(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<server_notifications*>(data);
        const std::string_view member = sd_bus_message_get_member(message);
        const char* sender = sd_bus_message_get_sender(message);
        std::uint32_t number = 0;

        if (!sender) {
            return 0;
        }

        if (member == "ActionInvoked") {
            const char* key = nullptr;

            if (sd_bus_message_read(message, "us", &number, &key) < 0 || !key) {
                return 0;
            }

            const server_id from{.server = sender, .number = number};

            if (const auto id = self.ids_.find(from); id != self.ids_.end()) {
                self.report(*self.shown_.at(id->second), key);
            } else if (std::ranges::any_of(self.shown_, [](const auto& each) { return each.second->call != nullptr; })) {
                self.held_.push_back({.from = from, .key = key});
            }
        } else if (member == "NotificationClosed") {
            if (sd_bus_message_read(message, "u", &number) < 0) {
                return 0;
            }

            const auto id = self.ids_.find({.server = sender, .number = number});

            if (id == self.ids_.end()) {
                return 0;
            }

            auto& entry = *self.shown_.at(id->second);
            self.ids_.erase(id);
            entry.on_server.reset();
            entry.displayed.reset();

            // A replacement in flight shows the notification again, and its reply carries the id
            // that a pending close needs.
            if (!entry.call) {
                self.forget(entry.id);
            }
        }

        return 0;
    }

    static int handle_owner(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<server_notifications*>(data);
        const char* name = nullptr;
        const char* old_owner = nullptr;
        const char* new_owner = nullptr;

        if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) < 0 || std::string_view(name) != server_service) {
            return 0;
        }

        if (old_owner && *old_owner) {
            const auto known = std::views::keys(self.shown_) | std::ranges::to<std::vector>();

            for (const auto& id : known) {
                auto& entry = *self.shown_.at(id);

                if (entry.on_server && entry.on_server->server == old_owner && !entry.call) {
                    self.lose(entry);
                }
            }

            self.capabilities_known_ = false;
        }

        if (new_owner && *new_owner) {
            self.query_capabilities();
        }

        self.settle_all();
        return 0;
    }

    bus_pump pump_;
    notification_connection_options options_;
    std::map<std::string, std::unique_ptr<shown>> shown_;
    std::map<server_id, std::string> ids_;
    std::vector<held_action> held_;
    std::vector<notification_event> events_;
    std::uint64_t generations_ = 0;
    sd_bus_slot* signals_ = nullptr;
    sd_bus_slot* owner_match_ = nullptr;
    sd_bus_slot* capabilities_call_ = nullptr;
    bool capabilities_known_ = false;
    bool markup_ = false;
    bool actions_ = false;
};

// The portal strips the "app." prefix and delivers the action through ActivateAction.
std::string portal_action(const app_action& action) { return std::string(app_prefix) + action.name; }

int append_target(sd_bus_message* message, const char* key, const app_action& action) {
    if (action.parameter.empty()) {
        return 0;
    }

    return append_string_entry(message, key, action.parameter);
}

int append_icon(sd_bus_message* message, const notification_content& content) {
    if (!content.image.png.empty()) {
        return append_entry(message, "icon", "(sv)", [&] {
            int status = sd_bus_message_open_container(message, 'r', "sv");

            if (status >= 0) {
                status = sd_bus_message_append(message, "s", "bytes");
            }

            if (status >= 0) {
                status = sd_bus_message_open_container(message, 'v', "ay");
            }

            if (status >= 0) {
                status = sd_bus_message_append_array(message, 'y', content.image.png.data(), content.image.png.size());
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }

            return status;
        });
    }

    if (!content.icon_name.empty()) {
        return append_entry(message, "icon", "(sv)", [&] {
            return sd_bus_message_append(message, "(sv)", "themed", "as", 1, content.icon_name.c_str());
        });
    }

    return 0;
}

int append_buttons(sd_bus_message* message, const std::vector<notification_button>& buttons) {
    if (buttons.empty()) {
        return 0;
    }

    return append_entry(message, "buttons", "aa{sv}", [&] {
        int status = sd_bus_message_open_container(message, 'a', "a{sv}");

        for (const auto& button : buttons) {
            if (status >= 0) {
                status = sd_bus_message_open_container(message, 'a', "{sv}");
            }

            if (status >= 0) {
                status = append_string_entry(message, "label", button.label);
            }

            if (status >= 0) {
                status = append_string_entry(message, "action", portal_action(button.action));
            }

            if (status >= 0) {
                status = append_target(message, "target", button.action);
            }

            if (status >= 0) {
                status = sd_bus_message_close_container(message);
            }
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        return status;
    });
}

// The desktop portal's notifications, which a sandboxed application has to use. The portal keys
// notifications by the application's own ids, and doesn't report when they close.
class portal_notifications final : public notification_backend {
public:
    explicit portal_notifications(sd_bus* bus) : pump_(bus) {}

    portal_notifications(const portal_notifications&) = delete;
    portal_notifications& operator=(const portal_notifications&) = delete;

    ~portal_notifications() override {
        for (auto& call : calls_) {
            sd_bus_slot_unref(call->slot);
        }

        sd_bus_slot_unref(signals_);
    }

    std::expected<void, std::string> start() {
        if (const int status = sd_bus_match_signal(pump_.bus(), &signals_, portal_service, portal_path, portal_interface, "ActionInvoked", handle_action, this);
            status < 0) {
            return std::unexpected(std::format("Can't watch the notification portal: {}", error_text(status)));
        }

        pump_.flush();
        return {};
    }

    void show(const std::string& id, const notification_content& content) override {
        sd_bus_message* message = nullptr;
        int status = pump_.broken() ? -ENOTCONN : sd_bus_message_new_method_call(pump_.bus(), &message, portal_service, portal_path, portal_interface, "AddNotification");

        if (status >= 0) {
            status = sd_bus_message_append(message, "s", id.c_str());
        }

        if (status >= 0) {
            status = sd_bus_message_open_container(message, 'a', "{sv}");
        }

        if (status >= 0) {
            status = append_string_entry(message, "title", content.title);
        }

        if (status >= 0 && !content.body.empty()) {
            status = append_string_entry(message, "body", content.body);
        }

        if (status >= 0) {
            status = append_string_entry(message, "priority", priority_name(content.priority));
        }

        if (status >= 0) {
            status = append_icon(message, content);
        }

        if (status >= 0 && content.activate) {
            status = append_string_entry(message, "default-action", portal_action(*content.activate));
        }

        if (status >= 0 && content.activate) {
            status = append_target(message, "default-action-target", *content.activate);
        }

        if (status >= 0) {
            status = append_buttons(message, content.buttons);
        }

        if (status >= 0) {
            status = sd_bus_message_close_container(message);
        }

        if (status >= 0) {
            status = call(message, id, false);
        }

        sd_bus_message_unref(message);

        if (status < 0) {
            log_warning(notification_log, "Can't send a notification: {}", error_text(status));
        }
    }

    void close(const std::string& id) override {
        sd_bus_message* message = nullptr;
        int status = pump_.broken() ? -ENOTCONN : sd_bus_message_new_method_call(pump_.bus(), &message, portal_service, portal_path, portal_interface, "RemoveNotification");

        if (status >= 0) {
            status = sd_bus_message_append(message, "s", id.c_str());
        }

        if (status >= 0) {
            call(message, id, true);
        }

        sd_bus_message_unref(message);
    }

    std::optional<wait_source> source() const override { return pump_.source(); }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return pump_.deadline(); }

    std::vector<notification_event> dispatch() override {
        pump_.process();
        pump_.flush();
        return std::exchange(events_, {});
    }

private:
    struct pending_call {
        portal_notifications* owner = nullptr;
        std::string id;
        bool removal = false;
        sd_bus_slot* slot = nullptr;
    };

    // Removals stay pending until the portal replies, since the actions that it sends before the
    // reply come from the notification being removed.
    int call(sd_bus_message* message, const std::string& id, bool removal) {
        auto pending = std::make_unique<pending_call>(this, id, removal);
        const int status = sd_bus_call_async(pump_.bus(), &pending->slot, message, handle_reply, pending.get(), 0);

        if (status >= 0) {
            calls_.push_back(std::move(pending));
            pump_.flush();
        }

        return status;
    }

    bool removing(std::string_view id) const {
        return std::ranges::any_of(calls_, [id](const auto& call) { return call->removal && call->id == id; });
    }

    static int handle_reply(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto* call = static_cast<pending_call*>(data);
        auto& self = *call->owner;

        if (sd_bus_message_is_method_error(reply, nullptr) && !call->removal) {
            log_refusal(reply);
        }

        sd_bus_slot_unref(call->slot);
        std::erase_if(self.calls_, [call](const auto& each) { return each.get() == call; });

        return 0;
    }

    static int handle_action(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& self = *static_cast<portal_notifications*>(data);
        const char* id = nullptr;
        const char* action = nullptr;

        if (sd_bus_message_read(message, "ss", &id, &action) < 0 || !id || !action) {
            return 0;
        }

        const std::string_view name = action;

        if (!name.starts_with(app_prefix) || self.removing(id)) {
            return 0;
        }

        self.events_.push_back({.id = id, .action = {.name = std::string(name.substr(app_prefix.size())), .parameter = read_parameter(message)}});
        return 0;
    }

    bus_pump pump_;
    std::vector<std::unique_ptr<pending_call>> calls_;
    std::vector<notification_event> events_;
    sd_bus_slot* signals_ = nullptr;
};

class application_actions final : public app_action_backend {
public:
    application_actions(sd_bus* bus, std::string app_id) : pump_(bus), app_id_(std::move(app_id)), path_(app_object_path(app_id_)) {}

    application_actions(const application_actions&) = delete;
    application_actions& operator=(const application_actions&) = delete;

    ~application_actions() override { sd_bus_slot_unref(object_); }

    std::expected<void, std::string> start() {
        if (const int status = sd_bus_add_object(pump_.bus(), &object_, path_.c_str(), handle_call, this); status < 0) {
            return std::unexpected(std::format("Can't serve the application's actions: {}", error_text(status)));
        }

        if (const int status = sd_bus_request_name(pump_.bus(), app_id_.c_str(), 0); status < 0) {
            return std::unexpected(std::format("Can't take the bus name {}: {}", app_id_, error_text(status)));
        }

        pump_.flush();
        return {};
    }

    std::optional<wait_source> source() const override { return pump_.source(); }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return pump_.deadline(); }

    std::vector<app_action> dispatch() override {
        pump_.process();
        pump_.flush();
        return std::exchange(actions_, {});
    }

private:
    static int handle_call(sd_bus_message* call, void* data, sd_bus_error* error) {
        auto& self = *static_cast<application_actions*>(data);

        if (sd_bus_message_is_method_call(call, application_interface, "Activate") || sd_bus_message_is_method_call(call, application_interface, "Open")) {
            return sd_bus_reply_method_return(call, "");
        }

        if (sd_bus_message_is_method_call(call, application_interface, "ActivateAction")) {
            const char* name = nullptr;

            if (const int status = sd_bus_message_read(call, "s", &name); status < 0 || !name) {
                return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS, "Expected an action name");
            }

            self.actions_.push_back({.name = name, .parameter = read_parameter(call)});
            return sd_bus_reply_method_return(call, "");
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.DBus.Introspectable", "Introspect")) {
            return sd_bus_reply_method_return(call, "s", introspection);
        }

        return 0;
    }

    static constexpr const char* introspection = R"xml(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
 <interface name="org.freedesktop.Application">
  <method name="Activate"><arg type="a{sv}" name="platform_data" direction="in"/></method>
  <method name="Open"><arg type="as" name="uris" direction="in"/><arg type="a{sv}" name="platform_data" direction="in"/></method>
  <method name="ActivateAction"><arg type="s" name="action_name" direction="in"/><arg type="av" name="parameter" direction="in"/><arg type="a{sv}" name="platform_data" direction="in"/></method>
 </interface>
 <interface name="org.freedesktop.DBus.Introspectable">
  <method name="Introspect"><arg type="s" direction="out"/></method>
 </interface>
</node>
)xml";

    bus_pump pump_;
    std::string app_id_;
    std::string path_;
    std::vector<app_action> actions_;
    sd_bus_slot* object_ = nullptr;
};

}

std::expected<std::unique_ptr<notification_backend>, std::string> connect_notifications(const notification_connection_options& options) {
    auto bus = open_bus(options.bus_address);

    if (!bus) {
        return std::unexpected(std::move(bus).error());
    }

    if (options.portal) {
        auto backend = std::make_unique<portal_notifications>(*bus);

        if (auto started = backend->start(); !started) {
            return std::unexpected(std::move(started).error());
        }

        return backend;
    }

    auto backend = std::make_unique<server_notifications>(*bus, options);

    if (auto started = backend->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return backend;
}

std::expected<std::unique_ptr<app_action_backend>, std::string> serve_app_actions(const std::string& app_id, const std::string& bus_address) {
    if (!valid_app_id(app_id)) {
        return std::unexpected(std::format("{} isn't a valid application id", app_id));
    }

    auto bus = open_bus(bus_address);

    if (!bus) {
        return std::unexpected(std::move(bus).error());
    }

    auto backend = std::make_unique<application_actions>(*bus, app_id);

    if (auto started = backend->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return backend;
}

}
