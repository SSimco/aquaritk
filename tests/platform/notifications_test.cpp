#include <catch2/catch_test_macros.hpp>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "aqr_sd_bus.h"
#include "harness/harness.hpp"

import std;
import aqr.platform;
import aqr.widgets;

#include "private_bus.hpp"

namespace {

using aqr::detail::notification_content;
using aqr::detail::notification_event;

sd_bus* open_notify_test_bus(const std::string& address) {
    sd_bus* bus = nullptr;
    REQUIRE(sd_bus_new(&bus) >= 0);
    REQUIRE(sd_bus_set_address(bus, address.c_str()) >= 0);
    REQUIRE(sd_bus_set_bus_client(bus, 1) >= 0);
    REQUIRE(sd_bus_start(bus) >= 0);
    return bus;
}

std::map<std::string, std::string> read_notify_options(sd_bus_message* message) {
    std::map<std::string, std::string> options;
    REQUIRE(sd_bus_message_enter_container(message, 'a', "{sv}") > 0);

    while (sd_bus_message_enter_container(message, 'e', "sv") > 0) {
        const char* name = nullptr;
        REQUIRE(sd_bus_message_read(message, "s", &name) > 0);
        const char* contents = nullptr;
        REQUIRE(sd_bus_message_peek_type(message, nullptr, &contents) > 0);
        const std::string type = contents;
        std::string value;

        if (type == "s") {
            const char* text = nullptr;
            REQUIRE(sd_bus_message_read(message, "v", "s", &text) > 0);
            value = text;
        } else if (type == "y") {
            std::uint8_t number = 0;
            REQUIRE(sd_bus_message_read(message, "v", "y", &number) > 0);
            value = std::to_string(number);
        } else {
            REQUIRE(sd_bus_message_skip(message, "v") >= 0);
            value = type;
        }

        options.emplace(name, value);
        REQUIRE(sd_bus_message_exit_container(message) >= 0);
    }

    REQUIRE(sd_bus_message_exit_container(message) >= 0);
    return options;
}

struct received_notify {
    std::string app_name;
    std::uint32_t replaces = 0;
    std::string icon;
    std::string summary;
    std::string body;
    std::vector<std::string> actions;
    std::map<std::string, std::string> hints;
};

class fake_notification_server {
public:
    explicit fake_notification_server(const std::string& address, bool markup = true) : bus_(open_notify_test_bus(address)), markup_(markup) {
        REQUIRE(sd_bus_add_object(bus_, &object_, "/org/freedesktop/Notifications", handle, this) >= 0);
        REQUIRE(sd_bus_request_name(bus_, "org.freedesktop.Notifications", 0) >= 0);
    }

    fake_notification_server(const fake_notification_server&) = delete;
    fake_notification_server& operator=(const fake_notification_server&) = delete;

    ~fake_notification_server() {
        for (const auto& [call, replaces] : held_) {
            sd_bus_message_unref(call);
        }

        sd_bus_slot_unref(object_);
        sd_bus_flush_close_unref(bus_);
    }

    sd_bus* bus() const { return bus_; }
    const std::vector<received_notify>& notified() const { return notified_; }
    const std::vector<std::uint32_t>& closed() const { return closed_; }
    int capability_queries() const { return capability_queries_; }
    // Gives up the server's name but stays connected, as a server that hands over does.
    void release_name() { REQUIRE(sd_bus_release_name(bus_, "org.freedesktop.Notifications") >= 0); }
    void refuse(bool value) { refuse_ = value; }
    int refused() const { return refused_; }
    void hold(bool value) { hold_ = value; }

    void release() {
        for (const auto& [call, replaces] : std::exchange(held_, {})) {
            sd_bus_reply_method_return(call, "u", id_for(replaces));
            sd_bus_message_unref(call);
        }
    }

    void expire(std::uint32_t id) {
        gone_.insert(id);
        emit("NotificationClosed", "uu", id, 1u);
    }

    void emit(const char* member, const char* types, auto... values) {
        REQUIRE(sd_bus_emit_signal(bus_, "/org/freedesktop/Notifications", "org.freedesktop.Notifications", member, types, values...) >= 0);
    }

private:
    std::uint32_t id_for(std::uint32_t replaces) { return replaces != 0 && !gone_.contains(replaces) ? replaces : ++next_; }

    static int handle(sd_bus_message* call, void* data, sd_bus_error*) {
        auto& self = *static_cast<fake_notification_server*>(data);

        if (sd_bus_message_is_method_call(call, "org.freedesktop.Notifications", "GetCapabilities")) {
            ++self.capability_queries_;

            if (self.markup_) {
                sd_bus_reply_method_return(call, "as", 3, "actions", "body", "body-markup");
            } else {
                sd_bus_reply_method_return(call, "as", 2, "actions", "body");
            }

            return 1;
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.Notifications", "Notify") && self.refuse_) {
            ++self.refused_;
            sd_bus_reply_method_errorf(call, SD_BUS_ERROR_ACCESS_DENIED, "Refused");
            return 1;
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.Notifications", "Notify")) {
            received_notify notify;
            const char* app_name = nullptr;
            const char* icon = nullptr;
            const char* summary = nullptr;
            const char* body = nullptr;
            REQUIRE(sd_bus_message_read(call, "susss", &app_name, &notify.replaces, &icon, &summary, &body) > 0);
            notify.app_name = app_name;
            notify.icon = icon;
            notify.summary = summary;
            notify.body = body;
            char** actions = nullptr;
            REQUIRE(sd_bus_message_read_strv(call, &actions) >= 0);

            for (char** each = actions; each && *each; ++each) {
                notify.actions.emplace_back(*each);
                std::free(*each);
            }

            std::free(actions);
            notify.hints = read_notify_options(call);
            const std::uint32_t replaces = notify.replaces;
            self.notified_.push_back(std::move(notify));

            if (self.hold_) {
                self.held_.emplace_back(sd_bus_message_ref(call), replaces);
                return 1;
            }

            sd_bus_reply_method_return(call, "u", self.id_for(replaces));
            return 1;
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.Notifications", "CloseNotification")) {
            std::uint32_t id = 0;
            REQUIRE(sd_bus_message_read(call, "u", &id) > 0);
            self.closed_.push_back(id);
            self.gone_.insert(id);
            sd_bus_reply_method_return(call, "");
            self.emit("NotificationClosed", "uu", id, 3u);
            return 1;
        }

        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* object_ = nullptr;
    std::uint32_t next_ = 6;
    std::vector<received_notify> notified_;
    std::vector<std::uint32_t> closed_;
    bool markup_ = true;
    int capability_queries_ = 0;
    bool refuse_ = false;
    int refused_ = 0;
    bool hold_ = false;
    std::vector<std::pair<sd_bus_message*, std::uint32_t>> held_;
    std::set<std::uint32_t> gone_;
};

struct received_portal_notification {
    std::string id;
    std::map<std::string, std::string> options;
};

class fake_notification_portal {
public:
    explicit fake_notification_portal(const std::string& address) : bus_(open_notify_test_bus(address)) {
        REQUIRE(sd_bus_add_object(bus_, &object_, "/org/freedesktop/portal/desktop", handle, this) >= 0);
        REQUIRE(sd_bus_request_name(bus_, "org.freedesktop.portal.Desktop", 0) >= 0);
    }

    fake_notification_portal(const fake_notification_portal&) = delete;
    fake_notification_portal& operator=(const fake_notification_portal&) = delete;

    ~fake_notification_portal() {
        sd_bus_slot_unref(object_);
        sd_bus_flush_close_unref(bus_);
    }

    sd_bus* bus() const { return bus_; }
    const std::vector<received_portal_notification>& added() const { return added_; }
    const std::vector<std::string>& removed() const { return removed_; }

    void invoke(const char* id, const char* action, const char* parameter) {
        REQUIRE(
            sd_bus_emit_signal(
                bus_, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Notification", "ActionInvoked", "ssav", id, action, 1, "s", parameter
            ) >= 0
        );
    }

private:
    static int handle(sd_bus_message* call, void* data, sd_bus_error*) {
        auto& self = *static_cast<fake_notification_portal*>(data);

        if (sd_bus_message_is_method_call(call, "org.freedesktop.portal.Notification", "AddNotification")) {
            const char* id = nullptr;
            REQUIRE(sd_bus_message_read(call, "s", &id) > 0);
            self.added_.push_back({.id = id, .options = read_notify_options(call)});
            sd_bus_reply_method_return(call, "");
            return 1;
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.portal.Notification", "RemoveNotification")) {
            const char* id = nullptr;
            REQUIRE(sd_bus_message_read(call, "s", &id) > 0);
            self.removed_.emplace_back(id);
            sd_bus_reply_method_return(call, "");
            return 1;
        }

        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* object_ = nullptr;
    std::vector<received_portal_notification> added_;
    std::vector<std::string> removed_;
};

bool notify_pump(
    std::initializer_list<sd_bus*> buses, const std::function<void()>& step, const std::function<bool()>& done,
    std::chrono::milliseconds timeout = std::chrono::seconds(5)
) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    while (std::chrono::steady_clock::now() < deadline) {
        for (sd_bus* bus : buses) {
            while (sd_bus_process(bus, nullptr) > 0) {
            }

            sd_bus_flush(bus);
        }

        step();

        if (done()) {
            return true;
        }

        std::vector<pollfd> waiting;

        for (sd_bus* bus : buses) {
            waiting.push_back({.fd = sd_bus_get_fd(bus), .events = static_cast<short>(sd_bus_get_events(bus)), .revents = 0});
        }

        poll(waiting.data(), waiting.size(), 10);
    }

    return false;
}

notification_content notify_test_content() {
    return {
        .title = "Download finished",
        .body = "a < b & c",
        .icon_name = "folder-download",
        .image = {},
        .priority = aqr::notification_priority::urgent,
        .activate = aqr::app_action{.name = "show", .parameter = {}},
        .buttons = {{.label = "Open", .action = {.name = "open", .parameter = "42"}}},
    };
}

}

TEST_CASE("notifications.app_ids") {
    CHECK(aqr::detail::valid_app_id("org.example.App"));
    CHECK(aqr::detail::valid_app_id("org.example.my-app_2"));
    CHECK_FALSE(aqr::detail::valid_app_id("example"));
    CHECK_FALSE(aqr::detail::valid_app_id("org..example"));
    CHECK_FALSE(aqr::detail::valid_app_id("org.2example"));
    CHECK_FALSE(aqr::detail::valid_app_id("org.example/app"));
    CHECK(aqr::detail::app_object_path("org.example.my-app") == "/org/example/my_app");
    CHECK(aqr::detail::escape_notification_markup("<b>a & b</b>") == "&lt;b&gt;a &amp; b&lt;/b&gt;");
}

TEST_CASE("notifications.server_shows_replaces_and_reports") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = "org.example.App", .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));

    const auto& shown = server.notified().front();
    CHECK(shown.app_name == "org.example.App");
    CHECK(shown.replaces == 0);
    CHECK(shown.icon == "folder-download");
    CHECK(shown.summary == "Download finished");
    CHECK(shown.body == "a &lt; b &amp; c");
    CHECK(shown.actions == std::vector<std::string>{"default", "", "1.0", "Open"});
    CHECK(shown.hints.at("urgency") == "2");
    CHECK(shown.hints.at("desktop-entry") == "org.example.App");

    server.emit("ActionInvoked", "us", 7u, "1.0");
    server.emit("ActionInvoked", "us", 7u, "default");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return events.size() == 2; }));
    CHECK(events[0] == notification_event{.id = "first", .action = {.name = "open", .parameter = "42"}});
    CHECK(events[1] == notification_event{.id = "first", .action = {.name = "show", .parameter = {}}});

    auto replacement = notify_test_content();
    replacement.title = "Opened";
    replacement.buttons = {{.label = "Archive", .action = {.name = "archive", .parameter = "9"}}};
    (*backend)->show("first", replacement);
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 2; }));
    CHECK(server.notified().back().replaces == 7);
    CHECK(server.notified().back().summary == "Opened");

    server.emit("NotificationClosed", "uu", 7u, 2u);
    (*backend)->show("second", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 3; }));
    CHECK(server.notified().back().replaces == 0);
    (*backend)->close("second");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.closed().size() == 1; }));
    CHECK(server.closed().front() == 8);
    CHECK(events.size() == 2);
}

TEST_CASE("notifications.server_reads_a_click_from_the_content_it_showed") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    auto replacement = notify_test_content();
    replacement.buttons = {{.label = "Archive", .action = {.name = "archive", .parameter = "9"}}};
    server.hold(true);
    (*backend)->show("first", replacement);
    server.emit("ActionInvoked", "us", 7u, "1.0");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 2 && !events.empty(); }));
    CHECK(server.notified().back().actions == std::vector<std::string>{"default", "", "2.0", "Archive"});
    server.emit("ActionInvoked", "us", 7u, "2.0");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return events.size() == 2; }));
    server.release();
    server.emit("ActionInvoked", "us", 7u, "1.0");
    server.emit("ActionInvoked", "us", 7u, "2.0");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return events.size() == 3; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    CHECK(events.size() == 3);
    CHECK(events[0].action == aqr::app_action{.name = "open", .parameter = "42"});
    CHECK(events[1].action == aqr::app_action{.name = "archive", .parameter = "9"});
    CHECK(events[2].action == aqr::app_action{.name = "archive", .parameter = "9"});
}

TEST_CASE("notifications.server_drops_actions_after_close") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("unsent", notify_test_content());
    (*backend)->close("unsent");
    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    CHECK_FALSE(server.notified().front().hints.contains("desktop-entry"));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    (*backend)->close("first");
    server.emit("ActionInvoked", "us", 7u, "1.0");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.closed().size() == 1; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    CHECK(events.empty());

    (*backend)->show("early", notify_test_content());
    (*backend)->close("early");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.closed().size() == 2; }));
    CHECK(server.notified().size() == 2);
    CHECK(server.closed().back() == 8);
}

TEST_CASE("notifications.server_forgets_a_refused_notification") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    server.refuse(true);
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("lost", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.refused() == 1; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    server.refuse(false);
    (*backend)->show("lost", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    CHECK(server.notified().front().replaces == 0);
    CHECK(events.empty());
}

TEST_CASE("notifications.server_sends_before_the_application_exits") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);

    // The backend needs the server's capability reply before it can send Notify.
    (*backend)->show("last", notify_test_content());
    std::thread exiting([owned = *std::move(backend)]() mutable { owned.reset(); });
    const bool delivered = notify_pump({server.bus()}, [] {}, [&] { return server.notified().size() == 1; });
    exiting.join();
    CHECK(delivered);
}

TEST_CASE("notifications.server_forgets_ids_when_it_restarts") {
    private_bus daemon;
    std::vector<notification_event> events;
    auto server = std::make_unique<fake_notification_server>(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server->bus()}, step, [&] { return server->notified().size() == 1; }));
    notify_pump({server->bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    // The restarted server numbers its notifications from the start, and 7 is another
    // application's. The backend used to run the first notification's action for its click.
    server.reset();
    server = std::make_unique<fake_notification_server>(daemon.address());
    notify_pump({server->bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    server->emit("ActionInvoked", "us", 7u, "1.0");
    (*backend)->close("first");
    notify_pump({server->bus()}, step, [] { return false; }, std::chrono::milliseconds(200));
    CHECK(events.empty());
    CHECK(server->closed().empty());

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server->bus()}, step, [&] { return server->notified().size() == 1; }));
    CHECK(server->notified().front().replaces == 0);
}

TEST_CASE("notifications.server_closes_a_replacement_after_the_old_one_expires") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    server.hold(true);
    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 2; }));
    (*backend)->close("first");
    server.expire(7);
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    server.release();
    REQUIRE(notify_pump({server.bus()}, step, [&] { return !server.closed().empty(); }));
    CHECK(server.closed() == std::vector<std::uint32_t>{8});
}

TEST_CASE("notifications.server_closes_before_the_application_exits") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);

    (*backend)->show("warm", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, [&] { (*backend)->dispatch(); }, [&] { return server.notified().size() == 1; }));
    notify_pump({server.bus()}, [&] { (*backend)->dispatch(); }, [] { return false; }, std::chrono::milliseconds(100));

    // Closing waits for Notify's reply, which arrives while the application exits.
    server.hold(true);
    (*backend)->show("last", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, [&] { (*backend)->dispatch(); }, [&] { return server.notified().size() == 2; }));
    (*backend)->close("last");
    std::thread exiting([owned = *std::move(backend)]() mutable { owned.reset(); });
    server.release();
    const bool closed = notify_pump({server.bus()}, [] {}, [&] { return !server.closed().empty(); });
    exiting.join();
    CHECK(closed);
    CHECK(server.closed() == std::vector<std::uint32_t>{8});
}

TEST_CASE("notifications.server_runs_actions_sent_before_the_reply") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    server.hold(true);
    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    server.emit("ActionInvoked", "us", 7u, "default");
    server.emit("ActionInvoked", "us", 7u, "1.0");
    server.emit("ActionInvoked", "us", 99u, "1.0");
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    CHECK(events.empty());
    server.release();
    REQUIRE(notify_pump({server.bus()}, step, [&] { return events.size() == 2; }));
    CHECK(events[0].action == aqr::app_action{.name = "show", .parameter = {}});
    CHECK(events[1].action == aqr::app_action{.name = "open", .parameter = "42"});
}

TEST_CASE("notifications.server_ignores_an_ambiguous_click_during_a_replacement") {
    private_bus daemon;
    fake_notification_server server(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    // The key of a click on the notification itself doesn't say which content it came from.
    server.hold(true);
    auto replacement = notify_test_content();
    replacement.activate = aqr::app_action{.name = "read"};
    (*backend)->show("first", replacement);
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 2; }));
    server.emit("ActionInvoked", "us", 7u, "default");
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    CHECK(events.empty());
    server.release();
    notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));

    (*backend)->show("first", replacement);
    REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 3; }));
    server.emit("ActionInvoked", "us", 7u, "default");
    REQUIRE(notify_pump({server.bus()}, step, [&] { return events.size() == 1; }));
    CHECK(events[0].action == aqr::app_action{.name = "read", .parameter = {}});
}

TEST_CASE("notifications.server_keeps_ids_with_the_server_that_issued_them") {
    private_bus daemon;
    auto old_server = std::make_unique<fake_notification_server>(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({old_server->bus()}, step, [&] { return old_server->notified().size() == 1; }));
    old_server->hold(true);
    (*backend)->show("second", notify_test_content());
    REQUIRE(notify_pump({old_server->bus()}, step, [&] { return old_server->notified().size() == 2; }));

    // The old server hands the name over, and the new one numbers another application's
    // notifications 7 and 8. The backend used to close the new server's 7, and after the old
    // server's late reply, to run its own action for the new server's 8.
    old_server->release_name();
    fake_notification_server new_server(daemon.address());
    (*backend)->close("first");
    old_server->release();
    REQUIRE(notify_pump({old_server->bus(), new_server.bus()}, step, [&] { return old_server->closed().size() == 1; }));
    new_server.emit("ActionInvoked", "us", 8u, "default");
    new_server.emit("ActionInvoked", "us", 8u, "2.0");
    notify_pump({old_server->bus(), new_server.bus()}, step, [] { return false; }, std::chrono::milliseconds(200));
    CHECK(old_server->closed() == std::vector<std::uint32_t>{7});
    CHECK(new_server.closed().empty());
    CHECK(events.empty());

    (*backend)->show("second", notify_test_content());
    REQUIRE(notify_pump({old_server->bus(), new_server.bus()}, step, [&] { return old_server->notified().size() == 3; }));
    CHECK(old_server->notified().back().replaces == 8);

    old_server.reset();
    REQUIRE(notify_pump({new_server.bus()}, step, [&] { return new_server.notified().size() == 1; }));
    CHECK(new_server.notified().front().replaces == 0);
}

TEST_CASE("notifications.server_asks_a_new_server_for_its_capabilities") {
    private_bus daemon;
    auto server = std::make_unique<fake_notification_server>(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = false});
    REQUIRE(backend);
    const auto step = [&] { (*backend)->dispatch(); };

    (*backend)->show("first", notify_test_content());
    REQUIRE(notify_pump({server->bus()}, step, [&] { return server->notified().size() == 1; }));
    CHECK(server->notified().front().body == "a &lt; b &amp; c");

    // The name has no owner for a moment, between the old server's exit and the new one's start.
    // The backend used to keep the old server's markup capability.
    server.reset();
    notify_pump({}, step, [] { return false; }, std::chrono::milliseconds(100));
    server = std::make_unique<fake_notification_server>(daemon.address(), false);
    notify_pump({server->bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
    (*backend)->show("second", notify_test_content());
    REQUIRE(notify_pump({server->bus()}, step, [&] { return server->notified().size() == 1; }));
    CHECK(server->capability_queries() >= 1);
    CHECK(server->notified().front().body == "a < b & c");
}

TEST_CASE("notifications.portal_adds_removes_and_reports_actions") {
    private_bus daemon;
    fake_notification_portal portal(daemon.address());
    auto backend = aqr::detail::connect_notifications({.app_id = {}, .bus_address = daemon.address(), .portal = true});
    REQUIRE(backend);
    std::vector<notification_event> events;
    const auto step = [&] { std::ranges::move((*backend)->dispatch(), std::back_inserter(events)); };

    (*backend)->show("chat", notify_test_content());
    REQUIRE(notify_pump({portal.bus()}, step, [&] { return portal.added().size() == 1; }));

    const auto& added = portal.added().front();
    CHECK(added.id == "chat");
    CHECK(added.options.at("title") == "Download finished");
    CHECK(added.options.at("body") == "a < b & c");
    CHECK(added.options.at("priority") == "urgent");
    CHECK(added.options.at("icon") == "(sv)");
    CHECK(added.options.at("default-action") == "app.show");
    CHECK_FALSE(added.options.contains("default-action-target"));
    CHECK(added.options.at("buttons") == "aa{sv}");

    portal.invoke("old-run", "app.open", "42");
    portal.invoke("old-run", "aqr.button.0", "");
    REQUIRE(notify_pump({portal.bus()}, step, [&] { return events.size() == 1; }));
    CHECK(events[0] == notification_event{.id = "old-run", .action = {.name = "open", .parameter = "42"}});

    // The portal sends the click before it reads the removal.
    (*backend)->close("chat");
    portal.invoke("chat", "app.open", "42");
    REQUIRE(notify_pump({portal.bus()}, step, [&] { return portal.removed().size() == 1; }));
    portal.invoke("other", "app.open", "1");
    REQUIRE(notify_pump({portal.bus()}, step, [&] { return events.size() == 2; }));
    CHECK(events[1].id == "other");
    CHECK(portal.removed().front() == "chat");
}

TEST_CASE("notifications.app_actions_are_served") {
    private_bus daemon;
    CHECK_FALSE(aqr::detail::serve_app_actions("not-an-id", daemon.address()));

    auto served = aqr::detail::serve_app_actions("org.example.App", daemon.address());
    REQUIRE(served);
    CHECK_FALSE(aqr::detail::serve_app_actions("org.example.App", daemon.address()));

    sd_bus* client = open_notify_test_bus(daemon.address());
    std::vector<aqr::app_action> actions;
    const auto step = [&] { std::ranges::move((*served)->dispatch(), std::back_inserter(actions)); };

    REQUIRE(
        sd_bus_call_method_async(
            client, nullptr, "org.example.App", "/org/example/App", "org.freedesktop.Application", "ActivateAction", nullptr, nullptr, "sava{sv}",
            "open", 1, "s", "42", 0
        ) >= 0
    );
    REQUIRE(
        sd_bus_call_method_async(
            client, nullptr, "org.example.App", "/org/example/App", "org.freedesktop.Application", "ActivateAction", nullptr, nullptr, "sava{sv}",
            "quit", 0, 0
        ) >= 0
    );
    REQUIRE(notify_pump({client}, step, [&] { return actions.size() == 2; }));
    CHECK(actions[0] == aqr::app_action{.name = "open", .parameter = "42"});
    CHECK(actions[1] == aqr::app_action{.name = "quit", .parameter = {}});
    sd_bus_flush_close_unref(client);
}

TEST_CASE("notifications.notify_runs_app_action_handlers") {
    CHECK(aqr::notify(aqr::notification("Outside run")).error() == aqr::notification_error::unavailable);
    CHECK_ABORTS(aqr::handle_app_action("open", {}));
    CHECK_ABORTS(aqr::notification("Empty").action("Open", aqr::app_action{}));

    private_bus daemon;
    fake_notification_server server(daemon.address());
    std::vector<std::string> ran;
    aqr::handle_app_action("open", [&](const std::string& parameter) { ran.push_back("open:" + parameter); });
    aqr::handle_app_action("show", [&](const std::string&) { ran.emplace_back("show"); });
    aqr::handle_app_action("gone", [&](const std::string&) { ran.emplace_back("gone"); });
    aqr::remove_app_action("gone");
    aqr::handle_unknown_app_actions([&](const aqr::app_action& action) { ran.push_back("unknown " + action.name); });

    {
        const aqr::detail::notification_scope scope([] { return std::string("org.example.App"); });
        auto& host = aqr::detail::notifications();
        host.bus_address = daemon.address();
        host.portal = false;
        const auto step = [&] { aqr::detail::dispatch_notifications(); };

        const auto sent = aqr::notify(
            aqr::notification("Saved")
                .body("report.pdf")
                .on_activate({.name = "show"})
                .action("Open", {.name = "open", .parameter = "7"})
                .action("Remove", {.name = "gone"})
        );
        REQUIRE(sent);
        REQUIRE(notify_pump({server.bus()}, step, [&] { return server.notified().size() == 1; }));
        CHECK(server.notified().front().actions == std::vector<std::string>{"default", "", "1.0", "Open", "1.1", "Remove"});

        server.emit("ActionInvoked", "us", 7u, "1.0");
        server.emit("ActionInvoked", "us", 7u, "1.1");
        server.emit("ActionInvoked", "us", 7u, "default");
        REQUIRE(notify_pump({server.bus()}, step, [&] { return ran.size() == 3; }));
        CHECK(ran == std::vector<std::string>{"open:7", "unknown gone", "show"});

        aqr::handle_app_action("open", [&](const std::string&) {
            ran.emplace_back("closing");
            sent->close();
        });
        server.emit("ActionInvoked", "us", 7u, "1.0");
        server.emit("ActionInvoked", "us", 7u, "default");
        REQUIRE(notify_pump({server.bus()}, step, [&] { return server.closed().size() == 1; }));
        notify_pump({server.bus()}, step, [] { return false; }, std::chrono::milliseconds(100));
        CHECK(ran == std::vector<std::string>{"open:7", "unknown gone", "show", "closing"});
    }

    aqr::remove_app_action("open");
    aqr::remove_app_action("show");
    aqr::handle_unknown_app_actions({});
}

TEST_CASE("notifications.app_action_handlers_keep_their_state") {
    std::vector<int> counts;
    aqr::handle_app_action("count", [&counts, count = 0](const std::string&) mutable { counts.push_back(++count); });
    aqr::handle_unknown_app_actions([&counts, count = 10](const aqr::app_action&) mutable { counts.push_back(++count); });
    aqr::detail::run_app_action({.name = "count"});
    aqr::detail::run_app_action({.name = "count"});
    aqr::detail::run_app_action({.name = "other"});
    aqr::detail::run_app_action({.name = "other"});
    CHECK(counts == std::vector<int>{1, 2, 11, 12});

    // A handler that removes itself keeps its captures until it returns.
    aqr::handle_app_action("once", [&counts, kept = std::make_shared<int>(5)](const std::string&) {
        aqr::remove_app_action("once");
        counts.push_back(*kept);
    });
    aqr::detail::run_app_action({.name = "once"});
    aqr::detail::run_app_action({.name = "once"});
    CHECK(counts == std::vector<int>{1, 2, 11, 12, 5, 13});

    aqr::remove_app_action("count");
    aqr::handle_unknown_app_actions({});
}
