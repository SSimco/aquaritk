#include <catch2/catch_test_macros.hpp>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "aqr_sd_bus.h"

import std;
import aqr.platform;

#include "private_bus.hpp"

namespace {

using aqr::detail::tray_entry_kind;
using aqr::detail::tray_menu_entry;
using aqr::detail::tray_request;
using aqr::detail::tray_request_kind;

sd_bus* open_test_bus(const std::string& address) {
    sd_bus* bus = nullptr;
    REQUIRE(sd_bus_new(&bus) >= 0);
    REQUIRE(sd_bus_set_address(bus, address.c_str()) >= 0);
    REQUIRE(sd_bus_set_bus_client(bus, 1) >= 0);
    REQUIRE(sd_bus_start(bus) >= 0);
    return bus;
}

class fake_watcher {
public:
    explicit fake_watcher(const std::string& address) : bus_(open_test_bus(address)) {
        REQUIRE(sd_bus_add_object(bus_, &object_, "/StatusNotifierWatcher", handle, this) >= 0);
        REQUIRE(sd_bus_request_name(bus_, "org.kde.StatusNotifierWatcher", 0) >= 0);
    }

    fake_watcher(const fake_watcher&) = delete;
    fake_watcher& operator=(const fake_watcher&) = delete;

    ~fake_watcher() {
        sd_bus_slot_unref(object_);
        sd_bus_flush_close_unref(bus_);
    }

    sd_bus* bus() const { return bus_; }
    const std::vector<std::string>& registered() const { return registered_; }

private:
    static int handle(sd_bus_message* call, void* data, sd_bus_error*) {
        auto& self = *static_cast<fake_watcher*>(data);

        if (sd_bus_message_is_method_call(call, "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem")) {
            const char* service = nullptr;
            sd_bus_message_read(call, "s", &service);
            self.registered_.emplace_back(service);
            sd_bus_reply_method_return(call, "");
            return 1;
        }

        if (sd_bus_message_is_method_call(call, "org.freedesktop.DBus.Properties", "Get")) {
            sd_bus_reply_method_return(call, "v", "b", 1);
            return 1;
        }

        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* object_ = nullptr;
    std::vector<std::string> registered_;
};

struct read_property_update {
    std::int32_t id = 0;
    std::map<std::string, std::string> properties;
};

struct read_items_update {
    std::vector<read_property_update> updated;
    std::map<std::int32_t, std::vector<std::string>> removed;
};

std::map<std::string, std::string> read_menu_properties(sd_bus_message* message);

class sni_client {
public:
    explicit sni_client(const std::string& address) : bus_(open_test_bus(address)) {
        REQUIRE(sd_bus_match_signal(bus_, &layout_match_, nullptr, "/MenuBar", "com.canonical.dbusmenu", "LayoutUpdated", count_layout, this) >= 0);
        REQUIRE(sd_bus_match_signal(bus_, &icon_match_, nullptr, "/StatusNotifierItem", "org.kde.StatusNotifierItem", nullptr, count_item, this) >= 0);
        REQUIRE(sd_bus_match_signal(bus_, &properties_match_, nullptr, "/MenuBar", "com.canonical.dbusmenu", "ItemsPropertiesUpdated", store_properties, this) >= 0);
    }

    sni_client(const sni_client&) = delete;
    sni_client& operator=(const sni_client&) = delete;

    ~sni_client() {
        sd_bus_message_unref(reply_);
        sd_bus_slot_unref(layout_match_);
        sd_bus_slot_unref(icon_match_);
        sd_bus_slot_unref(properties_match_);
        sd_bus_flush_close_unref(bus_);
    }

    sd_bus* bus() const { return bus_; }
    int layout_updates() const { return layout_updates_; }
    const std::vector<read_items_update>& property_updates() const { return property_updates_; }
    const std::vector<std::string>& item_signals() const { return item_signals_; }

    template <class... Values>
    void call(const std::string& service, const char* path, const char* interface, const char* member, const char* types, Values... values) {
        reply_ = sd_bus_message_unref(reply_);
        REQUIRE(sd_bus_call_method_async(bus_, nullptr, service.c_str(), path, interface, member, store_reply, this, types, values...) >= 0);
    }

    sd_bus_message* reply() const { return reply_; }

private:
    static int store_reply(sd_bus_message* reply, void* data, sd_bus_error*) {
        static_cast<sni_client*>(data)->reply_ = sd_bus_message_ref(reply);
        return 0;
    }

    static int count_layout(sd_bus_message*, void* data, sd_bus_error*) {
        ++static_cast<sni_client*>(data)->layout_updates_;
        return 0;
    }

    static int store_properties(sd_bus_message* message, void* data, sd_bus_error*) {
        read_items_update update;
        REQUIRE(sd_bus_message_enter_container(message, 'a', "(ia{sv})") > 0);

        while (sd_bus_message_enter_container(message, 'r', "ia{sv}") > 0) {
            read_property_update item;
            REQUIRE(sd_bus_message_read(message, "i", &item.id) > 0);
            item.properties = read_menu_properties(message);
            update.updated.push_back(std::move(item));
            REQUIRE(sd_bus_message_exit_container(message) >= 0);
        }

        REQUIRE(sd_bus_message_exit_container(message) >= 0);
        REQUIRE(sd_bus_message_enter_container(message, 'a', "(ias)") > 0);

        while (sd_bus_message_enter_container(message, 'r', "ias") > 0) {
            std::int32_t id = 0;
            REQUIRE(sd_bus_message_read(message, "i", &id) > 0);
            char** names = nullptr;
            REQUIRE(sd_bus_message_read_strv(message, &names) >= 0);

            for (char** each = names; each && *each; ++each) {
                update.removed[id].emplace_back(*each);
                std::free(*each);
            }

            std::free(static_cast<void*>(names));
            REQUIRE(sd_bus_message_exit_container(message) >= 0);
        }

        static_cast<sni_client*>(data)->property_updates_.push_back(std::move(update));
        return 0;
    }

    static int count_item(sd_bus_message* message, void* data, sd_bus_error*) {
        static_cast<sni_client*>(data)->item_signals_.emplace_back(sd_bus_message_get_member(message));
        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* layout_match_ = nullptr;
    sd_bus_slot* icon_match_ = nullptr;
    sd_bus_slot* properties_match_ = nullptr;
    sd_bus_message* reply_ = nullptr;
    int layout_updates_ = 0;
    std::vector<read_items_update> property_updates_;
    std::vector<std::string> item_signals_;
};

bool sni_pump(
    std::initializer_list<sd_bus*> buses, aqr::detail::tray_backend& tray, std::vector<tray_request>& requests, const std::function<bool()>& done,
    std::chrono::milliseconds timeout = std::chrono::seconds(5)
) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    while (std::chrono::steady_clock::now() < deadline) {
        for (sd_bus* bus : buses) {
            while (sd_bus_process(bus, nullptr) > 0) {
            }
        }

        std::ranges::move(tray.dispatch(), std::back_inserter(requests));

        if (done()) {
            return true;
        }

        std::vector<pollfd> waiting;

        for (sd_bus* bus : buses) {
            waiting.push_back({.fd = sd_bus_get_fd(bus), .events = static_cast<short>(sd_bus_get_events(bus)), .revents = 0});
        }

        if (const auto source = tray.source()) {
            const auto& posix = std::get<aqr::posix_wait_source>(*source);
            waiting.push_back({.fd = posix.fd, .events = static_cast<short>((posix.read ? POLLIN : 0) | (posix.write ? POLLOUT : 0)), .revents = 0});
        }

        poll(waiting.data(), waiting.size(), 10);
    }

    return false;
}

struct read_menu_item {
    std::int32_t id = 0;
    std::map<std::string, std::string> properties;
    std::vector<read_menu_item> children;
};

std::map<std::string, std::string> read_menu_properties(sd_bus_message* message) {
    std::map<std::string, std::string> properties;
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
        } else if (type == "b" || type == "i") {
            std::int32_t number = 0;
            REQUIRE(sd_bus_message_read(message, "v", type.c_str(), &number) > 0);
            value = std::to_string(number);
        } else {
            REQUIRE(sd_bus_message_skip(message, "v") >= 0);
            value = type;
        }

        properties.emplace(name, value);
        REQUIRE(sd_bus_message_exit_container(message) >= 0);
    }

    REQUIRE(sd_bus_message_exit_container(message) >= 0);
    return properties;
}

read_menu_item read_layout(sd_bus_message* message) {
    read_menu_item item;
    REQUIRE(sd_bus_message_enter_container(message, 'r', "ia{sv}av") > 0);
    REQUIRE(sd_bus_message_read(message, "i", &item.id) > 0);
    item.properties = read_menu_properties(message);
    REQUIRE(sd_bus_message_enter_container(message, 'a', "v") > 0);

    while (sd_bus_message_enter_container(message, 'v', "(ia{sv}av)") > 0) {
        item.children.push_back(read_layout(message));
        REQUIRE(sd_bus_message_exit_container(message) >= 0);
    }

    REQUIRE(sd_bus_message_exit_container(message) >= 0);
    REQUIRE(sd_bus_message_exit_container(message) >= 0);
    return item;
}

aqr::detail::tray_appearance sni_test_appearance() {
    return {
        .id = "aqr-test",
        .title = "Test",
        .status = aqr::tray_status::active,
        .icon_name = "",
        .icon = {{.width = 1, .height = 1, .argb = {255, 255, 0, 0}}},
        .tooltip = "Hello",
    };
}

std::vector<tray_menu_entry> sni_test_menu() {
    return {
        {.id = 1, .label = "Open_File", .shortcut = aqr::key::o, .shortcut_modifiers = {.control = true}},
        {.id = 2, .kind = tray_entry_kind::check, .label = "Mute", .checked = true},
        {.id = 3, .kind = tray_entry_kind::separator},
        {.id = 4, .kind = tray_entry_kind::submenu, .label = "More", .children = {{.id = 5, .label = "Inner", .enabled = false}}},
    };
}

}

TEST_CASE("sni.registers_and_serves_properties") {
    private_bus daemon;
    fake_watcher watcher(daemon.address());
    sni_client client(daemon.address());
    auto tray = aqr::detail::connect_tray(sni_test_appearance(), daemon.address());
    REQUIRE(tray);
    std::vector<tray_request> requests;

    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return (*tray)->available(); }));
    REQUIRE(watcher.registered().size() == 1);
    CHECK(watcher.registered()[0].starts_with("org.kde.StatusNotifierItem-"));
    CHECK(std::ranges::contains(requests, tray_request{.kind = tray_request_kind::availability}));
    const auto service = watcher.registered()[0];

    client.call(service, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "ss", "org.kde.StatusNotifierItem", "Title");
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    const char* title = nullptr;
    REQUIRE(sd_bus_message_read(client.reply(), "v", "s", &title) > 0);
    CHECK(std::string_view(title) == "Test");

    client.call(service, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "ss", "org.kde.StatusNotifierItem", "Menu");
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    const char* menu = nullptr;
    REQUIRE(sd_bus_message_read(client.reply(), "v", "o", &menu) > 0);
    CHECK(std::string_view(menu) == "/MenuBar");

    client.call(service, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", "s", "org.kde.StatusNotifierItem");
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    CHECK_FALSE(sd_bus_message_is_method_error(client.reply(), nullptr));

    auto changed = sni_test_appearance();
    changed.tooltip = "Changed";
    changed.status = aqr::tray_status::needs_attention;
    (*tray)->set_appearance(changed);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.item_signals().size() >= 2; }));
    CHECK(std::ranges::contains(client.item_signals(), "NewToolTip"));
    CHECK(std::ranges::contains(client.item_signals(), "NewStatus"));
}

TEST_CASE("sni.menu_layout_and_clicks") {
    private_bus daemon;
    fake_watcher watcher(daemon.address());
    sni_client client(daemon.address());
    auto tray = aqr::detail::connect_tray(sni_test_appearance(), daemon.address());
    REQUIRE(tray);
    std::vector<tray_request> requests;
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return (*tray)->available(); }));
    const auto service = watcher.registered().at(0);

    (*tray)->set_menu(sni_test_menu());
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.layout_updates() == 1; }));

    client.call(service, "/MenuBar", "com.canonical.dbusmenu", "GetLayout", "iias", 0, -1, 0);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    REQUIRE_FALSE(sd_bus_message_is_method_error(client.reply(), nullptr));
    std::uint32_t revision = 0;
    REQUIRE(sd_bus_message_read(client.reply(), "u", &revision) > 0);
    CHECK(revision > 0);
    const auto root = read_layout(client.reply());

    CHECK(root.id == 0);
    CHECK(root.properties.at("children-display") == "submenu");
    REQUIRE(root.children.size() == 4);
    CHECK(root.children[0].properties.at("label") == "Open__File");
    CHECK(root.children[0].properties.at("shortcut") == "aas");
    CHECK(root.children[1].properties.at("toggle-type") == "checkmark");
    CHECK(root.children[1].properties.at("toggle-state") == "1");
    CHECK(root.children[2].properties.at("type") == "separator");
    CHECK(root.children[3].properties.at("children-display") == "submenu");
    REQUIRE(root.children[3].children.size() == 1);
    CHECK(root.children[3].children[0].properties.at("enabled") == "0");

    client.call(service, "/MenuBar", "com.canonical.dbusmenu", "Event", "isvu", 2, "clicked", "s", "", 0u);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    CHECK(std::ranges::contains(requests, tray_request{.kind = tray_request_kind::menu_click, .entry = 2}));

    requests.clear();
    client.call(service, "/MenuBar", "com.canonical.dbusmenu", "Event", "isvu", 5, "clicked", "s", "", 0u);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    client.call(service, "/MenuBar", "com.canonical.dbusmenu", "Event", "isvu", 4, "clicked", "s", "", 0u);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    CHECK(requests.empty());

    client.call(service, "/MenuBar", "com.canonical.dbusmenu", "GetProperty", "is", 1, "label");
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    const char* label = nullptr;
    REQUIRE(sd_bus_message_read(client.reply(), "v", "s", &label) > 0);
    CHECK(std::string_view(label) == "Open__File");

    (*tray)->set_menu(sni_test_menu());
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.property_updates().size() == 1; }));
    REQUIRE(client.property_updates()[0].updated.size() == 1);
    CHECK(client.property_updates()[0].updated[0].id == 2);
    CHECK(client.property_updates()[0].updated[0].properties.at("toggle-state") == "1");
    CHECK(client.property_updates()[0].updated[0].properties.at("enabled") == "1");

    (*tray)->set_menu(sni_test_menu());
    auto changed = sni_test_menu();
    changed[0].shortcut = aqr::key::unknown;
    changed[1].checked = false;
    changed[3].children[0].enabled = true;
    (*tray)->set_menu(changed);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.property_updates().size() == 2; }));
    const auto& update = client.property_updates()[1];
    REQUIRE(update.updated.size() == 3);
    CHECK(update.updated[0].id == 1);
    CHECK_FALSE(update.updated[0].properties.contains("shortcut"));
    CHECK(update.removed.at(1) == std::vector<std::string>{"shortcut"});
    CHECK(update.updated[1].id == 2);
    CHECK(update.updated[1].properties.at("toggle-state") == "0");
    CHECK(update.updated[2].id == 5);
    CHECK(update.updated[2].properties.at("enabled") == "1");
    CHECK_FALSE(update.removed.contains(5));
    CHECK(client.layout_updates() == 1);

    changed.push_back({.id = 6, .label = "Added"});
    (*tray)->set_menu(changed);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.layout_updates() == 2; }));
    CHECK(client.property_updates().size() == 2);
}

TEST_CASE("sni.activation") {
    private_bus daemon;
    fake_watcher watcher(daemon.address());
    sni_client client(daemon.address());
    auto tray = aqr::detail::connect_tray(sni_test_appearance(), daemon.address());
    REQUIRE(tray);
    std::vector<tray_request> requests;
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return (*tray)->available(); }));
    const auto service = watcher.registered().at(0);
    requests.clear();

    client.call(service, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate", "ii", 10, 20);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    client.call(service, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "SecondaryActivate", "ii", 10, 20);
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));
    client.call(service, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "Scroll", "is", -3, "horizontal");
    REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return client.reply() != nullptr; }));

    REQUIRE(requests.size() == 3);
    CHECK(requests[0].kind == tray_request_kind::activate);
    CHECK(requests[1].kind == tray_request_kind::secondary_activate);
    CHECK(requests[2] == tray_request{.kind = tray_request_kind::scroll, .entry = 0, .delta = -3, .horizontal = true});
}

TEST_CASE("sni.registers_again_when_the_watcher_returns") {
    private_bus daemon;
    sni_client client(daemon.address());
    auto tray = aqr::detail::connect_tray(sni_test_appearance(), daemon.address());
    REQUIRE(tray);
    std::vector<tray_request> requests;

    sni_pump({client.bus()}, **tray, requests, [] { return false; }, std::chrono::milliseconds(200));
    CHECK_FALSE((*tray)->available());

    {
        fake_watcher watcher(daemon.address());
        REQUIRE(sni_pump({watcher.bus(), client.bus()}, **tray, requests, [&] { return (*tray)->available(); }));
        CHECK(watcher.registered().size() == 1);
    }

    REQUIRE(sni_pump({client.bus()}, **tray, requests, [&] { return !(*tray)->available(); }));

    fake_watcher returned(daemon.address());
    REQUIRE(sni_pump({returned.bus(), client.bus()}, **tray, requests, [&] { return (*tray)->available(); }));
    CHECK(returned.registered().size() == 1);
}
