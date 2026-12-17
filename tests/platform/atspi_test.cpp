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
import aqr.a11y;
import aqr.platform;

#include "private_bus.hpp"

namespace {

constexpr const char* atspi_test_plug = "/plug/root";
constexpr const char* atspi_test_registry = "/org/a11y/atspi/accessible/root";

class atspi_peer {
public:
    explicit atspi_peer(const std::string& address) {
        REQUIRE(sd_bus_new(&bus_) >= 0);
        REQUIRE(sd_bus_set_address(bus_, address.c_str()) >= 0);
        REQUIRE(sd_bus_set_bus_client(bus_, 1) >= 0);
        REQUIRE(sd_bus_start(bus_) >= 0);
        const char* name = nullptr;
        REQUIRE(sd_bus_get_unique_name(bus_, &name) >= 0);
        name_ = name;
        REQUIRE(sd_bus_add_object(bus_, &registry_, atspi_test_registry, handle_registry, this) >= 0);
        REQUIRE(sd_bus_add_object(bus_, &plug_, atspi_test_plug, handle_plug, this) >= 0);
        REQUIRE(sd_bus_request_name(bus_, "org.a11y.atspi.Registry", 0) >= 0);
    }

    atspi_peer(const atspi_peer&) = delete;
    atspi_peer& operator=(const atspi_peer&) = delete;

    ~atspi_peer() {
        sd_bus_message_unref(reply_);
        sd_bus_slot_unref(selection_signals_);
        sd_bus_slot_unref(signals_);
        sd_bus_slot_unref(plug_);
        sd_bus_slot_unref(registry_);
        sd_bus_flush_close_unref(bus_);
    }

    sd_bus* bus() const { return bus_; }
    const std::string& name() const { return name_; }
    const std::string& application() const { return application_; }
    const std::vector<std::string>& embedded() const { return embedded_; }
    const std::vector<std::string>& changes() const { return changes_; }
    sd_bus_message* reply() const { return reply_; }

    void watch_selection(const std::string& path) {
        REQUIRE(sd_bus_match_signal(bus_, &selection_signals_, application_.c_str(), path.c_str(), "org.a11y.atspi.Event.Object", "SelectionChanged", count_selection, this) >= 0);
    }

    int selection_changes() const { return selection_changes_; }

    void watch_children(const std::string& path) {
        REQUIRE(sd_bus_match_signal(bus_, &signals_, application_.c_str(), path.c_str(), "org.a11y.atspi.Event.Object", "ChildrenChanged", record_change, this) >= 0);
    }

    template <class... Values>
    void call(const std::string& path, const char* interface, const char* member, const char* types, Values... values) {
        reply_ = sd_bus_message_unref(reply_);
        REQUIRE(sd_bus_call_method_async(bus_, nullptr, application_.c_str(), path.c_str(), interface, member, store_reply, this, types, values...) >= 0);
    }

private:
    static int handle_registry(sd_bus_message* call, void* data, sd_bus_error*) {
        if (!sd_bus_message_is_method_call(call, "org.a11y.atspi.Socket", "Embed")) {
            return 0;
        }

        auto& self = *static_cast<atspi_peer*>(data);
        self.application_ = sd_bus_message_get_sender(call);
        return sd_bus_reply_method_return(call, "(so)", self.name_.c_str(), atspi_test_registry);
    }

    static int handle_plug(sd_bus_message* call, void* data, sd_bus_error*) {
        if (!sd_bus_message_is_method_call(call, "org.a11y.atspi.Socket", "Embedded")) {
            return 0;
        }

        auto& self = *static_cast<atspi_peer*>(data);
        const char* holder = nullptr;
        REQUIRE(sd_bus_message_read(call, "s", &holder) > 0);
        self.embedded_.push_back(std::format("{} {}", sd_bus_message_get_sender(call), holder));
        return sd_bus_reply_method_return(call, "");
    }

    static int store_reply(sd_bus_message* message, void* data, sd_bus_error*) {
        static_cast<atspi_peer*>(data)->reply_ = sd_bus_message_ref(message);
        return 0;
    }

    static int count_selection(sd_bus_message*, void* data, sd_bus_error*) {
        ++static_cast<atspi_peer*>(data)->selection_changes_;
        return 0;
    }

    static int record_change(sd_bus_message* message, void* data, sd_bus_error*) {
        const char* detail = nullptr;
        std::int32_t index = 0;
        std::int32_t unused = 0;
        REQUIRE(sd_bus_message_read(message, "sii", &detail, &index, &unused) > 0);
        const char* name = nullptr;
        const char* path = nullptr;
        REQUIRE(sd_bus_message_read(message, "v", "(so)", &name, &path) > 0);
        static_cast<atspi_peer*>(data)->changes_.push_back(std::format("{} {} {} {}", detail, index, name, path));
        return 0;
    }

    sd_bus* bus_ = nullptr;
    sd_bus_slot* registry_ = nullptr;
    sd_bus_slot* plug_ = nullptr;
    sd_bus_slot* signals_ = nullptr;
    sd_bus_slot* selection_signals_ = nullptr;
    int selection_changes_ = 0;
    sd_bus_message* reply_ = nullptr;
    std::string name_;
    std::string application_;
    std::vector<std::string> embedded_;
    std::vector<std::string> changes_;
};

class atspi_test_environment {
public:
    explicit atspi_test_environment(const std::string& address) {
        if (const char* old = std::getenv("AT_SPI_BUS_ADDRESS")) {
            previous_ = old;
        }

        setenv("AT_SPI_BUS_ADDRESS", address.c_str(), 1);
    }

    atspi_test_environment(const atspi_test_environment&) = delete;
    atspi_test_environment& operator=(const atspi_test_environment&) = delete;

    ~atspi_test_environment() {
        if (previous_) {
            setenv("AT_SPI_BUS_ADDRESS", previous_->c_str(), 1);
        } else {
            unsetenv("AT_SPI_BUS_ADDRESS");
        }
    }

private:
    std::optional<std::string> previous_;
};

bool atspi_pump(atspi_peer& peer, aqr::detail::accessibility_backend& bridge, const std::function<bool()>& done, std::vector<aqr::a11y::action_request>* requests = nullptr) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (std::chrono::steady_clock::now() < deadline) {
        while (sd_bus_process(peer.bus(), nullptr) > 0) {
        }

        auto asked = bridge.dispatch();

        if (requests) {
            requests->append_range(std::move(asked));
        }

        if (done()) {
            return true;
        }

        std::vector<pollfd> waiting{{.fd = sd_bus_get_fd(peer.bus()), .events = static_cast<short>(sd_bus_get_events(peer.bus())), .revents = 0}};

        if (const auto source = bridge.source()) {
            const auto& posix = std::get<aqr::posix_wait_source>(*source);
            waiting.push_back({.fd = posix.fd, .events = static_cast<short>((posix.read ? POLLIN : 0) | (posix.write ? POLLOUT : 0)), .revents = 0});
        }

        poll(waiting.data(), waiting.size(), 10);
    }

    return false;
}

std::vector<std::string> atspi_references(sd_bus_message* reply) {
    std::vector<std::string> found;
    REQUIRE(sd_bus_message_enter_container(reply, 'a', "(so)") > 0);
    const char* name = nullptr;
    const char* path = nullptr;

    while (sd_bus_message_read(reply, "(so)", &name, &path) > 0) {
        found.push_back(std::format("{} {}", name, path));
    }

    REQUIRE(sd_bus_message_exit_container(reply) >= 0);
    return found;
}

}

TEST_CASE("atspi.embedded_trees") {
    private_bus daemon;
    atspi_peer peer(daemon.address());
    const atspi_test_environment environment(daemon.address());
    const auto root = aqr::a11y::new_node_id();
    const auto holder = aqr::a11y::new_node_id();
    const auto inner = aqr::a11y::new_node_id();
    std::optional<aqr::a11y::embedded_tree> embedded = aqr::a11y::embedded_tree{.bus_name = peer.name(), .path = atspi_test_plug};
    const auto build = [&] {
        aqr::a11y::tree_update update{.nodes = {}, .root = root, .focus = {}};
        update.nodes.push_back({root, {.role = aqr::a11y::role::application, .children = {holder}}});
        update.nodes.push_back({holder, {.role = aqr::a11y::role::group, .name = "Page", .children = {inner}, .embedded = embedded}});
        update.nodes.push_back({inner, {.role = aqr::a11y::role::label, .name = "Inside"}});
        return update;
    };
    auto connected = aqr::detail::connect_accessibility(build);
    REQUIRE(connected);
    auto& bridge = **connected;
    REQUIRE(atspi_pump(peer, bridge, [&] { return !peer.application().empty(); }));

    const auto holder_path = std::format("/org/a11y/atspi/accessible/{}", holder);
    const auto inner_reference = std::format("{} /org/a11y/atspi/accessible/{}", peer.application(), inner);
    const auto plug_reference = std::format("{} {}", peer.name(), atspi_test_plug);
    peer.watch_children(holder_path);

    peer.call(holder_path, "org.a11y.atspi.Accessible", "GetChildren", "");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() && !peer.embedded().empty(); }));
    CHECK(atspi_references(peer.reply()) == std::vector{inner_reference, plug_reference});
    CHECK(peer.embedded() == std::vector{std::format("{} {}", peer.application(), holder_path)});

    peer.call(holder_path, "org.a11y.atspi.Accessible", "GetChildAtIndex", "i", 1);
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    const char* name = nullptr;
    const char* path = nullptr;
    REQUIRE(sd_bus_message_read(peer.reply(), "(so)", &name, &path) > 0);
    CHECK(std::format("{} {}", name, path) == plug_reference);

    peer.call(holder_path, "org.freedesktop.DBus.Properties", "Get", "ss", "org.a11y.atspi.Accessible", "ChildCount");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    std::int32_t count = 0;
    REQUIRE(sd_bus_message_read(peer.reply(), "v", "i", &count) > 0);
    CHECK(count == 2);

    embedded.reset();
    bridge.update(build());
    REQUIRE(atspi_pump(peer, bridge, [&] { return !peer.changes().empty(); }));
    CHECK(peer.changes() == std::vector{std::format("remove 1 {}", plug_reference)});

    peer.call(holder_path, "org.freedesktop.DBus.Properties", "Get", "ss", "org.a11y.atspi.Accessible", "ChildCount");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    REQUIRE(sd_bus_message_read(peer.reply(), "v", "i", &count) > 0);
    CHECK(count == 1);

    embedded = aqr::a11y::embedded_tree{.bus_name = peer.name(), .path = atspi_test_plug};
    bridge.update(build());
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.changes().size() == 2 && peer.embedded().size() == 2; }));
    CHECK(peer.changes().back() == std::format("add 1 {}", plug_reference));
}

TEST_CASE("atspi.list_selection") {
    private_bus daemon;
    atspi_peer peer(daemon.address());
    const atspi_test_environment environment(daemon.address());
    namespace a11y = aqr::a11y;
    const auto root = a11y::new_node_id();
    const auto list = a11y::new_node_id();
    const std::array items{a11y::new_node_id(), a11y::new_node_id(), a11y::new_node_id()};
    std::array<bool, 3> chosen{false, true, false};
    const auto build = [&] {
        a11y::tree_update update{.nodes = {}, .root = root, .focus = {}};
        update.nodes.push_back({root, {.role = a11y::role::application, .children = {list}}});
        update.nodes.push_back({list, {.role = a11y::role::list, .children = {items.begin(), items.end()}, .selection = a11y::selection_shape{.multiple = true}}});

        for (std::size_t index = 0; index < items.size(); ++index) {
            update.nodes.push_back({items[index], {.role = a11y::role::list_item, .selected = chosen[index], .position = index + 1, .set_size = 3}});
        }

        return update;
    };
    auto connected = aqr::detail::connect_accessibility(build);
    REQUIRE(connected);
    auto& bridge = **connected;
    REQUIRE(atspi_pump(peer, bridge, [&] { return !peer.application().empty(); }));
    const auto list_path = std::format("/org/a11y/atspi/accessible/{}", list);
    std::vector<a11y::action_request> requests;
    const auto call_bool = [&](const char* member, std::int32_t index) {
        peer.call(list_path, "org.a11y.atspi.Selection", member, "i", index);
        REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }, &requests));
        int result = 0;
        REQUIRE(sd_bus_message_read(peer.reply(), "b", &result) > 0);
        return result != 0;
    };

    peer.call(list_path, "org.freedesktop.DBus.Properties", "Get", "ss", "org.a11y.atspi.Selection", "NSelectedChildren");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    std::int32_t count = 0;
    REQUIRE(sd_bus_message_read(peer.reply(), "v", "i", &count) > 0);
    CHECK(count == 1);

    CHECK(call_bool("IsChildSelected", 1));
    CHECK(!call_bool("IsChildSelected", 0));
    CHECK(call_bool("SelectChild", 2));
    CHECK(call_bool("DeselectChild", 1));
    CHECK(!call_bool("SelectChild", 3));
    peer.call(list_path, "org.a11y.atspi.Selection", "SelectAll", "");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }, &requests));
    REQUIRE(requests.size() == 3);
    CHECK(requests[0].target == list);
    CHECK(requests[0].action == a11y::action::select_item);
    CHECK(requests[0].anchor == 2);
    CHECK(requests[1].action == a11y::action::deselect_item);
    CHECK(requests[1].anchor == 1);
    CHECK(requests[2].action == a11y::action::select_all_items);

    peer.call(list_path, "org.a11y.atspi.Accessible", "GetState", "");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    const void* bits = nullptr;
    std::size_t size = 0;
    REQUIRE(sd_bus_message_read_array(peer.reply(), 'u', &bits, &size) > 0);
    REQUIRE(size == 2 * sizeof(std::uint32_t));
    CHECK((static_cast<const std::uint32_t*>(bits)[0] & (1u << 18)) != 0);

    peer.watch_selection(list_path);
    chosen = {true, false, true};
    bridge.update(build());
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.selection_changes() > 0; }));
    const auto settled = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
    atspi_pump(peer, bridge, [&] { return std::chrono::steady_clock::now() >= settled; });
    CHECK(peer.selection_changes() == 1);
}

TEST_CASE("atspi.hypertext") {
    private_bus daemon;
    atspi_peer peer(daemon.address());
    const atspi_test_environment environment(daemon.address());
    namespace a11y = aqr::a11y;
    const auto root = a11y::new_node_id();
    const auto label = a11y::new_node_id();
    const auto link = a11y::new_node_id();
    const auto build = [&] {
        a11y::tree_update update{.root = root};
        update.nodes.push_back({root, {.role = a11y::role::application, .children = {label}}});
        update.nodes.push_back({label, {.role = a11y::role::label, .children = {link}, .text = a11y::text_content{.value = "é Help"}}});
        update.nodes.push_back({link, {.role = a11y::role::link, .name = "Help", .hyperlink = a11y::hyperlink_range{.start = 3, .end = 7, .uri = "https://example.com/help"}}});
        return update;
    };
    auto connected = aqr::detail::connect_accessibility(build);
    REQUIRE(connected);
    auto& bridge = **connected;
    REQUIRE(atspi_pump(peer, bridge, [&] { return !peer.application().empty(); }));

    const auto label_path = std::format("/org/a11y/atspi/accessible/{}", label);
    peer.call(label_path, "org.a11y.atspi.Hypertext", "GetLinkIndex", "i", 2);
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    std::int32_t index = -1;
    REQUIRE(sd_bus_message_read(peer.reply(), "i", &index) > 0);
    CHECK(index == 0);

    peer.call(label_path, "org.a11y.atspi.Hypertext", "GetLink", "i", 0);
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    const char* bus = nullptr;
    const char* path = nullptr;
    REQUIRE(sd_bus_message_read(peer.reply(), "(so)", &bus, &path) > 0);
    const std::string hyperlink_path = path;
    const auto link_path = std::format("/org/a11y/atspi/accessible/{}", link);
    CHECK(hyperlink_path != link_path);

    peer.call(hyperlink_path, "org.freedesktop.DBus.Properties", "Get", "ss", "org.a11y.atspi.Hyperlink", "StartIndex");
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    std::int32_t start = 0;
    REQUIRE(sd_bus_message_read(peer.reply(), "v", "i", &start) > 0);
    CHECK(start == 2);

    peer.call(hyperlink_path, "org.a11y.atspi.Hyperlink", "GetObject", "i", 0);
    REQUIRE(atspi_pump(peer, bridge, [&] { return peer.reply() != nullptr; }));
    REQUIRE(sd_bus_message_read(peer.reply(), "(so)", &bus, &path) > 0);
    CHECK(link_path == path);
}
