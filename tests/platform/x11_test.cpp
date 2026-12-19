#include <catch2/catch_test_macros.hpp>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include <xcb/randr.h>
#include <xcb/shape.h>
#include <xcb/xcb.h>

#define explicit explicit_
#include <xcb/xkb.h>
#undef explicit

#include "aqr_sd_bus.h"

import std;
import aqr.gfx;
import aqr.platform;

#include "private_bus.hpp"
#include "xvfb_fixture.hpp"

namespace {

class scoped_environment {
public:
    scoped_environment(std::initializer_list<std::pair<const char*, const char*>> values) {
        for (const auto& [name, value] : values) {
            const char* previous = std::getenv(name);
            saved_.emplace_back(name, previous ? std::optional<std::string>(previous) : std::nullopt);
            setenv(name, value, 1);
        }
    }

    scoped_environment(const scoped_environment&) = delete;
    scoped_environment& operator=(const scoped_environment&) = delete;

    ~scoped_environment() {
        for (const auto& [name, value] : saved_) {
            if (value) {
                setenv(name.c_str(), value->c_str(), 1);
            } else {
                unsetenv(name.c_str());
            }
        }
    }

private:
    std::vector<std::pair<std::string, std::optional<std::string>>> saved_;
};

xcb_window_t window_of(const aqr::native_surface& surface) {
    return std::get<aqr::x11_handles>(surface.handles()).window;
}

void wait_for_server(xcb_connection_t* connection) {
    std::free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr));
}

void wait_for_server(const aqr::native_surface& surface) {
    wait_for_server(std::get<aqr::x11_handles>(surface.handles()).connection);
}

aqr::native_window open_window(const aqr::native_display& display, aqr::native_window_options options) {
    auto created = aqr::native_window::create(display, std::move(options));
    REQUIRE(created.has_value());
    REQUIRE(pump_until(display, [&] { return created->configured(); }));
    return std::move(*created);
}

std::uint32_t pixel(const xcb_peer& peer, xcb_window_t window, int x, int y) {
    auto* reply = xcb_get_image_reply(
        peer.connection, xcb_get_image(peer.connection, XCB_IMAGE_FORMAT_Z_PIXMAP, window, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), 1, 1, ~0u),
        nullptr
    );

    if (!reply) {
        return 0;
    }

    const auto* data = xcb_get_image_data(reply);
    const std::uint32_t value = static_cast<std::uint32_t>(data[2]) << 16 | static_cast<std::uint32_t>(data[1]) << 8 | data[0];
    std::free(reply);
    return value;
}

void send_client_message(const xcb_peer& peer, xcb_window_t window, xcb_atom_t type, std::array<std::uint32_t, 5> data) {
    xcb_client_message_event_t message{};
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = window;
    message.type = type;

    for (std::size_t index = 0; index < data.size(); ++index) {
        message.data.data32[index] = data[index];
    }

    peer.send(window, XCB_EVENT_MASK_NO_EVENT, message);
}

bool serve_selections(xcb_peer& peer, const std::map<std::string, std::string>& data) {
    bool served = false;

    for (auto event = peer.events.begin(); event != peer.events.end();) {
        if (((*event)->response_type & 0x7f) != XCB_SELECTION_REQUEST) {
            ++event;
            continue;
        }

        const auto request = *reinterpret_cast<const xcb_selection_request_event_t*>(*event);
        std::free(*event);
        event = peer.events.erase(event);
        xcb_selection_notify_event_t notify{};
        notify.response_type = XCB_SELECTION_NOTIFY;
        notify.requestor = request.requestor;
        notify.selection = request.selection;
        notify.target = request.target;
        notify.time = request.time;
        const std::string target = peer.atom_name(request.target);

        if (target == "TARGETS") {
            std::vector<xcb_atom_t> targets;

            for (const auto& [name, value] : data) {
                targets.push_back(peer.atom(name));
            }

            xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, request.requestor, request.property, XCB_ATOM_ATOM, 32, static_cast<std::uint32_t>(targets.size()), targets.data());
            notify.property = request.property;
        } else if (const auto found = data.find(target); found != data.end()) {
            xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, request.requestor, request.property, request.target, 8, static_cast<std::uint32_t>(found->second.size()), found->second.data());
            notify.property = request.property;
        }

        peer.send(request.requestor, XCB_EVENT_MASK_NO_EVENT, notify);
        served = true;
    }

    return served;
}

std::optional<xcb_peer::property_value> convert(const aqr::native_display& display, xcb_peer& peer, xcb_window_t requestor, std::string_view selection, std::string_view target) {
    const xcb_atom_t property = peer.atom("AQR_TEST_RESULT");
    xcb_convert_selection(peer.connection, requestor, peer.atom(selection), peer.atom(target), property, XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    const auto notify = peer_event<xcb_selection_notify_event_t>(display, peer, XCB_SELECTION_NOTIFY);

    if (!notify || notify->property == XCB_NONE) {
        return std::nullopt;
    }

    return peer.property(requestor, notify->property, true);
}

std::string text_of(const std::optional<std::vector<std::byte>>& bytes) {
    return bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string();
}

std::string large_data(std::size_t size) {
    std::string data(size, '\0');

    for (std::size_t index = 0; index < size; ++index) {
        data[index] = static_cast<char>('a' + index * 7 % 26);
    }

    return data;
}

}

TEST_CASE("x11.window_lifecycle", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    CHECK(display.backend() == aqr::display_backend_kind::x11);
    int resizes = 0;
    int closes = 0;
    std::optional<aqr::window_actions> actions;
    auto created = aqr::native_window::create(display, {
                                                           .title = "Lifecycle \xe2\x9c\x93",
                                                           .app_id = "aqr.test",
                                                           .tag = "tool",
                                                           .size = {320, 240},
                                                           .on_resize = [&](aqr::size) { ++resizes; },
                                                           .on_close = [&] { ++closes; },
                                                           .on_actions = [&](aqr::window_actions offered) { actions = offered; },
                                                       });
    REQUIRE(created.has_value());
    auto& window = *created;
    const auto handles = std::get<aqr::x11_handles>(window.handles());
    CHECK(handles.connection != nullptr);
    CHECK(handles.window != 0);
    REQUIRE(pump_until(display, [&] { return window.configured(); }));
    CHECK(resizes == 1);
    CHECK(window.size().width == 320);
    CHECK(window.size().height == 240);
    CHECK(window.scale() == 1);
    // Without a window manager, no window actions or decorations are available.
    REQUIRE(actions);
    CHECK(*actions == aqr::window_actions{.maximize = false, .minimize = false, .fullscreen = false, .window_menu = false});
    CHECK_FALSE(window.server_decorated());

    const auto title = peer.property(handles.window, peer.atom("_NET_WM_NAME"));
    REQUIRE(title);
    CHECK(title->text() == "Lifecycle \xe2\x9c\x93");
    const auto legacy_title = peer.property(handles.window, XCB_ATOM_WM_NAME);
    REQUIRE(legacy_title);
    CHECK(legacy_title->type == XCB_ATOM_STRING);
    CHECK(legacy_title->text() == "Lifecycle ?");
    const auto wm_class = peer.property(handles.window, XCB_ATOM_WM_CLASS);
    REQUIRE(wm_class);
    CHECK(wm_class->text() == std::string("aqr.test\0aqr.test\0", 18));
    CHECK(peer.property(handles.window, peer.atom("WM_WINDOW_ROLE"))->text() == "tool");
    CHECK(peer.property(handles.window, peer.atom("_NET_WM_PID"))->values() == std::vector<std::uint32_t>{static_cast<std::uint32_t>(getpid())});
    CHECK(peer.property(handles.window, peer.atom("XdndAware"))->values() == std::vector<std::uint32_t>{5});
    const auto protocols = peer.property(handles.window, peer.atom("WM_PROTOCOLS"))->values();
    CHECK(std::ranges::contains(protocols, peer.atom("WM_DELETE_WINDOW")));

    window.set_title("Renamed");
    REQUIRE(pump_until(display, [&] { return peer.property(handles.window, peer.atom("_NET_WM_NAME"))->text() == "Renamed"; }));

    window.set_size_limits({100, 50}, {400, 0});
    wait_for_server(window);
    const auto hints = peer.property(handles.window, XCB_ATOM_WM_NORMAL_HINTS);
    REQUIRE(hints);
    const auto hint_values = hints->values();
    REQUIRE(hint_values.size() >= 9);
    CHECK(hint_values[5] == 100);
    CHECK(hint_values[6] == 50);
    CHECK(hint_values[7] == 400);
    CHECK(hint_values[8] == 32767);

    CHECK(window.resize({200, 100}));
    CHECK(window.size().width == 200);
    REQUIRE(pump_until(display, [&] { return peer.geometry(handles.window) == std::array{0, 0, 200, 100}; }));
    CHECK(resizes == 1);

    const std::array<std::uint8_t, 8> icon = {255, 0, 0, 255, 0, 0, 128, 128};
    window.set_icon(2, 1, icon);
    wait_for_server(window);
    CHECK(peer.property(handles.window, peer.atom("_NET_WM_ICON"))->values() == std::vector<std::uint32_t>{2, 1, 0xffff0000, 0x800000ff});
    window.set_icon(0, 0, {});
    wait_for_server(window);
    CHECK_FALSE(peer.property(handles.window, peer.atom("_NET_WM_ICON")));

    window.set_decorations(false);
    wait_for_server(window);
    CHECK(peer.property(handles.window, peer.atom("_MOTIF_WM_HINTS"))->values() == std::vector<std::uint32_t>{2, 0, 0, 0, 0});

    const auto* backend = aqr::detail::window_token_access::backend(window.token());
    REQUIRE(backend != nullptr);
    CHECK(backend->portal_identifier() == std::format("x11:{:x}", handles.window));
    const auto desktop = backend->to_desktop({10, 20, 5, 6});
    CHECK(desktop.x == 10);
    CHECK(desktop.y == 20);
    CHECK(backend->from_desktop({30, 40}).x == 30);

    send_client_message(peer, handles.window, peer.atom("WM_PROTOCOLS"), {peer.atom("WM_DELETE_WINDOW"), 0, 0, 0, 0});
    REQUIRE(pump_until(display, [&] { return closes == 1; }));

    {
        auto doomed = std::move(window);
    }

    wait_for_server(handles.connection);
    xcb_generic_error_t* error = nullptr;
    auto* attributes = xcb_get_window_attributes_reply(peer.connection, xcb_get_window_attributes(peer.connection, handles.window), &error);
    CHECK(attributes == nullptr);
    std::free(attributes);
    std::free(error);
}

TEST_CASE("x11.scale_override", "[display][x11]") {
    xvfb_server server;
    std::string monitor_name;

    {
        const scoped_environment environment{{"AQR_X11_SCALE", "2"}};
        const auto display = connect_x11(server);
        xcb_peer peer(server.name());
        const auto monitors = display.monitors();
        REQUIRE(monitors.size() == 1);
        monitor_name = monitors.front().name;
        CHECK(monitors.front().scale == 2);
        CHECK(monitors.front().pixel_width == 1280);
        CHECK(monitors.front().pixel_height == 800);
        CHECK(monitors.front().size.width == 640);
        CHECK(monitors.front().size.height == 400);
        REQUIRE(monitors.front().position);
        CHECK(monitors.front().position->x == 0);

        auto window = open_window(display, {.title = "Scaled", .size = {100, 50}});
        CHECK(window.scale() == 2);
        CHECK(window.size().width == 100);
        CHECK(peer.geometry(window_of(window)) == std::array{0, 0, 200, 100});

        auto popup = aqr::native_popup::create(window, {.anchor = {10, 10, 20, 10}, .size = {50, 20}});
        REQUIRE(popup.has_value());
        REQUIRE(pump_until(display, [&] { return popup->configured(); }));
        CHECK(popup->scale() == 2);
        CHECK(popup->position().x == 10);
        CHECK(popup->position().y == 20);
        CHECK(peer.geometry(window_of(*popup)) == std::array{20, 40, 100, 40});

        auto child = aqr::native_child_surface::create(window);
        REQUIRE(child.has_value());
        CHECK(child->scale() == 2);
        child->place({5, 5, 10, 10});
        wait_for_server(window);
        CHECK(peer.geometry(std::get<aqr::x11_handles>(child->handles()).window) == std::array{10, 10, 20, 20});
    }

    const scoped_environment environment{{"AQR_X11_MONITOR_SCALES", std::format("{}=1.5;broken", monitor_name).c_str()}};
    const auto display = connect_x11(server);
    CHECK(display.monitors().front().scale == 1.5f);
}

TEST_CASE("x11.fallback_monitor_resize", "[display][x11]") {
    xvfb_server server({"-dpi", "192"});
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto* connection = peer.connection;

    std::free(xcb_randr_query_version_reply(connection, xcb_randr_query_version(connection, 1, 5), nullptr));
    auto* resources = xcb_randr_get_screen_resources_current_reply(connection, xcb_randr_get_screen_resources_current(connection, peer.root), nullptr);
    REQUIRE(resources);
    REQUIRE(resources->num_crtcs == 1);
    const auto crtc = xcb_randr_get_screen_resources_current_crtcs(resources)[0];
    const auto disable = xcb_randr_set_crtc_config(connection, crtc, XCB_CURRENT_TIME, resources->config_timestamp, 0, 0, XCB_NONE, XCB_RANDR_ROTATION_ROTATE_0, 0, nullptr);
    std::free(resources);
    auto* reply = xcb_randr_set_crtc_config_reply(connection, disable, nullptr);
    REQUIRE(reply);
    CHECK(reply->status == XCB_RANDR_SET_CONFIG_SUCCESS);
    std::free(reply);

    const auto resize = xcb_randr_set_screen_size_checked(connection, peer.root, 960, 600, 127, 79);
    REQUIRE(xcb_request_check(connection, resize) == nullptr);
    REQUIRE(pump_until(display, [&] { return display.monitors().front().pixel_width == 960; }));
    const auto monitor = display.monitors().front();
    CHECK(monitor.pixel_height == 600);
    CHECK(monitor.physical_size.width == 127);
    CHECK(monitor.physical_size.height == 79);
    CHECK(monitor.scale == 2);
}

TEST_CASE("x11.popups", "[display][x11]") {
    xvfb_server server;
    const scoped_environment environment{{"AQR_X11_DISABLE", "xinput"}};
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    std::vector<std::string> focus;
    auto window = open_window(display, {.title = "Popups", .size = {300, 200}, .on_focus = [&](bool focused) { focus.push_back(focused ? "window in" : "window out"); }});
    const xcb_window_t parent = window_of(window);

    xcb_focus_in_event_t focus_in{};
    focus_in.response_type = XCB_FOCUS_IN;
    focus_in.detail = XCB_NOTIFY_DETAIL_NONLINEAR;
    focus_in.event = parent;
    focus_in.mode = XCB_NOTIFY_MODE_NORMAL;
    peer.send(parent, XCB_EVENT_MASK_FOCUS_CHANGE, focus_in);
    REQUIRE(pump_until(display, [&] { return focus == std::vector<std::string>{"window in"}; }));

    auto tooltip = aqr::native_popup::create(window, {.anchor = {10, 10, 20, 10}, .side = aqr::popup_side::below, .size = {40, 20}});
    REQUIRE(tooltip.has_value());
    REQUIRE(pump_until(display, [&] { return tooltip->configured(); }));
    auto* shape = xcb_shape_get_rectangles_reply(peer.connection, xcb_shape_get_rectangles(peer.connection, window_of(*tooltip), XCB_SHAPE_SK_INPUT), nullptr);
    REQUIRE(shape != nullptr);
    CHECK(shape->rectangles_len == 0);
    std::free(shape);

    std::vector<std::string> closed;
    std::vector<aqr::key> keys;
    int resizes = 0;
    auto menu = aqr::native_popup::create(window, {
                                                      .anchor = {50, 50, 40, 20},
                                                      .size = {100, 80},
                                                      .grab = true,
                                                      .pointer = true,
                                                      .on_resize = [&](aqr::size) { ++resizes; },
                                                      .on_close = [&] { closed.push_back("menu"); },
                                                      .on_key = [&](const aqr::key_event& event) { keys.push_back(event.key); },
                                                      .on_focus = [&](bool focused) { focus.push_back(focused ? "menu in" : "menu out"); },
                                                  });
    REQUIRE(menu.has_value());
    REQUIRE(pump_until(display, [&] { return menu->configured(); }));
    CHECK(resizes == 1);
    CHECK(peer.geometry(window_of(*menu)) == std::array{50, 70, 100, 80});
    CHECK(focus == std::vector<std::string>{"window in", "window out", "menu in"});

    xcb_key_press_event_t key{};
    key.response_type = XCB_KEY_PRESS;
    key.detail = 38;
    key.event = parent;
    key.root = peer.root;
    key.same_screen = 1;
    peer.send(parent, XCB_EVENT_MASK_KEY_PRESS, key);
    REQUIRE(pump_until(display, [&] { return keys.size() == 1; }));
    CHECK(keys.front() == aqr::key::a);

    auto submenu = aqr::native_popup::create(*menu, {
                                                        .anchor = {0, 0, 100, 20},
                                                        .side = aqr::popup_side::end,
                                                        .size = {60, 40},
                                                        .grab = true,
                                                        .pointer = true,
                                                        .on_close = [&] { closed.push_back("submenu"); },
                                                    });
    REQUIRE(submenu.has_value());
    REQUIRE(pump_until(display, [&] { return submenu->configured(); }));
    CHECK(peer.geometry(window_of(*submenu)) == std::array{150, 70, 60, 40});

    xcb_button_press_event_t press{};
    press.response_type = XCB_BUTTON_PRESS;
    press.detail = 1;
    press.event = parent;
    press.root = peer.root;
    press.event_x = 5;
    press.event_y = 5;
    press.same_screen = 1;
    peer.send(parent, XCB_EVENT_MASK_BUTTON_PRESS, press);
    REQUIRE(pump_until(display, [&] { return closed.size() == 2; }));
    CHECK(closed == std::vector<std::string>{"submenu", "menu"});

    menu->reposition({60, 50, 40, 20}, {120, 90});
    CHECK(resizes == 2);
    CHECK(menu->position().x == 60);
    REQUIRE(pump_until(display, [&] { return peer.geometry(window_of(*menu)) == std::array{60, 70, 120, 90}; }));

    {
        auto closing = std::move(*menu);

        {
            auto closing_submenu = std::move(*submenu);
        }
    }

    REQUIRE(pump_until(display, [&] { return focus.back() == "window in"; }));
}

TEST_CASE("x11.child_surfaces", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto window = open_window(display, {.title = "Children", .size = {200, 100}});
    auto child = aqr::native_child_surface::create(window);
    REQUIRE(child.has_value());
    const xcb_window_t id = std::get<aqr::x11_handles>(child->handles()).window;
    const auto state = [&] {
        auto* reply = xcb_get_window_attributes_reply(peer.connection, xcb_get_window_attributes(peer.connection, id), nullptr);
        REQUIRE(reply != nullptr);
        const auto result = std::pair{reply->map_state, reply->all_event_masks};
        std::free(reply);
        return result;
    };

    CHECK(state().first == XCB_MAP_STATE_UNMAPPED);
    child->place({10.4f, 20, 100, 50.6f});
    wait_for_server(window);
    CHECK(peer.geometry(id) == std::array{10, 20, 100, 51});
    CHECK(state().first == XCB_MAP_STATE_VIEWABLE);
    CHECK(state().second == 0);
    child->parent_presented();
    child->place({12, 20, 0, 50});
    wait_for_server(window);
    CHECK(state().first == XCB_MAP_STATE_UNMAPPED);
    child->place({0, 0, 30, 30});
    child->hide();
    wait_for_server(window);
    CHECK(state().first == XCB_MAP_STATE_UNMAPPED);
}

TEST_CASE("x11.clipboard", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto window = open_window(display, {.title = "Clipboard", .size = {100, 100}});
    const xcb_window_t requestor = peer.create_window(-10, -10, 1, 1, XCB_EVENT_MASK_PROPERTY_CHANGE);

    window.set_clipboard_text("h\xc3\xa9llo");
    wait_for_server(window);
    const auto targets = convert(display, peer, requestor, "CLIPBOARD", "TARGETS");
    REQUIRE(targets);
    std::vector<std::string> names;

    for (const auto value : targets->values()) {
        names.push_back(peer.atom_name(value));
    }

    for (const auto* expected : {"TARGETS", "MULTIPLE", "TIMESTAMP", "UTF8_STRING", "STRING", "TEXT", "text/plain;charset=utf-8", "text/plain"}) {
        CHECK(std::ranges::contains(names, expected));
    }

    CHECK(convert(display, peer, requestor, "CLIPBOARD", "UTF8_STRING")->text() == "h\xc3\xa9llo");
    const auto latin1 = convert(display, peer, requestor, "CLIPBOARD", "STRING");
    REQUIRE(latin1);
    CHECK(latin1->type == XCB_ATOM_STRING);
    CHECK(latin1->text() == "h\xe9llo");
    CHECK_FALSE(convert(display, peer, requestor, "CLIPBOARD", "image/png"));
    CHECK(window.clipboard_mime_types().front() == "text/plain;charset=utf-8");

    const std::array<xcb_atom_t, 4> pairs = {peer.atom("UTF8_STRING"), peer.atom("AQR_FIRST"), peer.atom("image/png"), peer.atom("AQR_SECOND")};
    xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, requestor, peer.atom("AQR_PAIRS"), peer.atom("ATOM_PAIR"), 32, 4, pairs.data());
    xcb_convert_selection(peer.connection, requestor, peer.atom("CLIPBOARD"), peer.atom("MULTIPLE"), peer.atom("AQR_PAIRS"), XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    const auto multiple = peer_event<xcb_selection_notify_event_t>(display, peer, XCB_SELECTION_NOTIFY);
    REQUIRE(multiple);
    CHECK(multiple->property == peer.atom("AQR_PAIRS"));
    CHECK(peer.property(requestor, peer.atom("AQR_FIRST"))->text() == "h\xc3\xa9llo");
    CHECK(peer.property(requestor, peer.atom("AQR_PAIRS"))->values()[3] == XCB_NONE);

    const xcb_window_t owner = peer.create_window(-10, -10, 1, 1, 0);
    xcb_set_selection_owner(peer.connection, owner, peer.atom("CLIPBOARD"), XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    const std::map<std::string, std::string> offered = {{"UTF8_STRING", "from peer"}, {"application/x-aqr-test", "bytes"}};
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);
        const auto types = window.clipboard_mime_types();
        return std::ranges::contains(types, "application/x-aqr-test") && std::ranges::contains(types, "UTF8_STRING");
    }));

    std::optional<std::string> text;
    window.request_clipboard_text([&](std::string read) { text = std::move(read); });
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);
        return text.has_value();
    }));
    CHECK(*text == "from peer");

    std::optional<std::optional<std::vector<std::byte>>> custom;
    window.request_clipboard("application/x-aqr-test", [&](std::optional<std::vector<std::byte>> data) { custom = std::move(data); });
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);
        return custom.has_value();
    }));
    CHECK(text_of(*custom) == "bytes");

    std::optional<std::optional<std::vector<std::byte>>> missing;
    window.request_clipboard("image/png", [&](std::optional<std::vector<std::byte>> data) { missing = std::move(data); });
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);
        return missing.has_value();
    }));
    CHECK_FALSE(*missing);

    window.set_primary_selection_text("primary");
    wait_for_server(window);
    CHECK(convert(display, peer, requestor, "PRIMARY", "UTF8_STRING")->text() == "primary");
    xcb_set_selection_owner(peer.connection, owner, XCB_ATOM_PRIMARY, XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    std::optional<std::string> primary;
    pump_until(display, &peer, [] { return false; }, std::chrono::milliseconds(100));
    window.request_primary_selection_text([&](std::string read) { primary = std::move(read); });
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);
        return primary.has_value();
    }));
    CHECK(*primary == "from peer");
}

TEST_CASE("x11.incremental_transfers", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto window = open_window(display, {.title = "Transfers", .size = {100, 100}});
    const xcb_window_t requestor = peer.create_window(-10, -10, 1, 1, XCB_EVENT_MASK_PROPERTY_CHANGE);
    const std::string large = large_data(3 * 1024 * 1024 + 17);
    const auto bytes = std::as_bytes(std::span(large));
    auto shared = std::make_shared<const std::vector<std::byte>>(bytes.begin(), bytes.end());
    window.set_clipboard({{.mime_type = "application/x-aqr-large", .data = [shared] { return *shared; }}});
    wait_for_server(window);

    const xcb_atom_t property = peer.atom("AQR_TEST_RESULT");
    xcb_convert_selection(peer.connection, requestor, peer.atom("CLIPBOARD"), peer.atom("application/x-aqr-large"), property, XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    const auto notify = peer_event<xcb_selection_notify_event_t>(display, peer, XCB_SELECTION_NOTIFY);
    REQUIRE(notify);
    REQUIRE(notify->property == property);
    // The INCR property itself changed before the notification.
    std::erase_if(peer.events, [](xcb_generic_event_t* event) {
        const bool stale = (event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY;

        if (stale) {
            std::free(event);
        }

        return stale;
    });
    const auto start = peer.property(requestor, property, true);
    REQUIRE(start);
    CHECK(start->type == peer.atom("INCR"));
    std::string received;
    bool finished = false;

    while (!finished) {
        const auto changed = peer_event<xcb_property_notify_event_t>(display, peer, XCB_PROPERTY_NOTIFY, [&](const xcb_property_notify_event_t& event) {
            return event.atom == property && event.state == XCB_PROPERTY_NEW_VALUE;
        });
        REQUIRE(changed);
        const auto part = peer.property(requestor, property, true);
        REQUIRE(part);
        finished = part->bytes.empty();
        received += part->text();
    }

    CHECK(received.size() == large.size());
    CHECK(received == large);

    const xcb_window_t owner = peer.create_window(-10, -10, 1, 1, 0);
    xcb_set_selection_owner(peer.connection, owner, peer.atom("CLIPBOARD"), XCB_CURRENT_TIME);
    xcb_flush(peer.connection);
    std::optional<std::optional<std::vector<std::byte>>> read;
    pump_until(display, &peer, [] { return false; }, std::chrono::milliseconds(100));
    window.request_clipboard("application/x-aqr-large", [&](std::optional<std::vector<std::byte>> data) { read = std::move(data); });
    const auto request = peer_event<xcb_selection_request_event_t>(display, peer, XCB_SELECTION_REQUEST, [&](const xcb_selection_request_event_t& event) {
        return peer.atom_name(event.target) == "application/x-aqr-large";
    });
    REQUIRE(request);
    const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(peer.connection, request->requestor, XCB_CW_EVENT_MASK, &events);
    const std::uint32_t size = static_cast<std::uint32_t>(large.size());
    xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, request->requestor, request->property, peer.atom("INCR"), 32, 1, &size);
    xcb_selection_notify_event_t answer{};
    answer.response_type = XCB_SELECTION_NOTIFY;
    answer.requestor = request->requestor;
    answer.selection = request->selection;
    answer.target = request->target;
    answer.property = request->property;
    peer.send(request->requestor, XCB_EVENT_MASK_NO_EVENT, answer);
    constexpr std::size_t chunk = 65536;

    for (std::size_t sent = 0; sent <= large.size();) {
        const auto deleted = peer_event<xcb_property_notify_event_t>(display, peer, XCB_PROPERTY_NOTIFY, [&](const xcb_property_notify_event_t& event) {
            return event.window == request->requestor && event.atom == request->property && event.state == XCB_PROPERTY_DELETE;
        });
        REQUIRE(deleted);
        const std::size_t count = std::min(chunk, large.size() - sent);
        xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, request->requestor, request->property, request->target, 8, static_cast<std::uint32_t>(count), large.data() + sent);
        xcb_flush(peer.connection);
        sent += count == 0 ? 1 : count;
    }

    REQUIRE(pump_until(display, [&] { return read.has_value(); }));
    CHECK(text_of(*read) == large);

    std::optional<std::optional<std::vector<std::byte>>> abandoned;
    window.request_clipboard("application/x-aqr-large", [&](std::optional<std::vector<std::byte>> data) { abandoned = std::move(data); });
    REQUIRE(pump_until(display, [&] { return abandoned.has_value(); }, std::chrono::seconds(8)));
    CHECK_FALSE(*abandoned);
}

#if AQR_WITH_SOFTWARE_RENDERER
TEST_CASE("x11.software_presentation", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto device = aqr::graphics_device::create({.backend = aqr::graphics_backend::software, .software_threads = 1});
    REQUIRE(device.has_value());
    auto window = open_window(display, {.title = "Software", .size = {64, 48}});
    bool ready = false;
    auto surface = aqr::window_surface::create(*device, window);
    REQUIRE(surface.has_value());
    aqr::canvas frame(device->atlas(), window.scale());
    frame.clear(aqr::rgb(0x336699));
    REQUIRE(surface->present(window, frame) == aqr::presentation_result::presented);
    const xcb_window_t id = window_of(window);
    REQUIRE(pump_until(display, [&] { return pixel(peer, id, 10, 10) == 0x336699; }));
    CHECK(pixel(peer, id, 63, 47) == 0x336699);

    const xcb_gcontext_t red = xcb_generate_id(peer.connection);
    const std::uint32_t foreground = 0xff0000;
    xcb_create_gc(peer.connection, red, id, XCB_GC_FOREGROUND, &foreground);
    const xcb_rectangle_t whole{0, 0, 64, 48};
    xcb_poly_fill_rectangle(peer.connection, id, red, 1, &whole);
    xcb_flush(peer.connection);
    CHECK(pixel(peer, id, 10, 10) == 0xff0000);
    xcb_clear_area(peer.connection, 1, id, 0, 0, 0, 0);
    xcb_flush(peer.connection);
    REQUIRE(pump_until(display, [&] { return pixel(peer, id, 10, 10) == 0x336699; }));

    surface->on_ready([&] { ready = true; });
    for (int index = 0; index < 4; ++index) {
        frame.clear(aqr::rgb(0x102030 * static_cast<std::uint32_t>(index + 1)));
        ready = false;

        if (surface->present(window, frame) == aqr::presentation_result::deferred) {
            REQUIRE(pump_until(display, [&] { return ready; }));
            REQUIRE(surface->present(window, frame) == aqr::presentation_result::presented);
        }
    }

    REQUIRE(pump_until(display, [&] { return pixel(peer, id, 0, 0) == 0x4080c0; }));
}
#endif

TEST_CASE("x11.degraded_server", "[display][x11]") {
    xvfb_server server({"-extension", "MIT-SHM", "-extension", "RANDR", "-extension", "XFIXES"});
    const scoped_environment environment{{"AQR_X11_DISABLE", "present,xinput,shape"}};
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    const auto monitors = display.monitors();
    REQUIRE(monitors.size() == 1);
    CHECK(monitors.front().name == "screen");
    CHECK(monitors.front().pixel_width == 1280);

    int frames = 0;
    auto window = open_window(display, {.title = "Degraded", .size = {64, 48}, .on_frame = [&] { ++frames; }});
    window.request_frame();
    window.request_frame();
    REQUIRE(pump_until(display, [&] { return frames == 1; }));
    pump_until(display, [] { return false; }, std::chrono::milliseconds(50));
    CHECK(frames == 1);

#if AQR_WITH_SOFTWARE_RENDERER
    auto device = aqr::graphics_device::create({.backend = aqr::graphics_backend::software, .software_threads = 1});
    REQUIRE(device.has_value());
    auto surface = aqr::window_surface::create(*device, window);
    REQUIRE(surface.has_value());
    aqr::canvas frame(device->atlas(), window.scale());
    frame.clear(aqr::rgb(0x00ff80));
    REQUIRE(surface->present(window, frame) == aqr::presentation_result::presented);
    REQUIRE(pump_until(display, [&] { return pixel(peer, window_of(window), 5, 5) == 0x00ff80; }));
#endif

    auto tooltip = aqr::native_popup::create(window, {.anchor = {0, 0, 10, 10}, .size = {20, 10}});
    REQUIRE(tooltip.has_value());
    REQUIRE(pump_until(display, [&] { return tooltip->configured(); }));

    const xcb_window_t requestor = peer.create_window(-10, -10, 1, 1, XCB_EVENT_MASK_PROPERTY_CHANGE);
    window.set_clipboard_text("plain");
    wait_for_server(window);
    CHECK(convert(display, peer, requestor, "CLIPBOARD", "UTF8_STRING")->text() == "plain");
}

TEST_CASE("x11.frames", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    int frames = 0;
    auto window = open_window(display, {.title = "Frames", .size = {64, 48}, .on_frame = [&] { ++frames; }});
    window.request_frame();
    window.request_frame();
    REQUIRE(pump_until(display, [&] { return frames == 1; }));
    pump_until(display, [] { return false; }, std::chrono::milliseconds(50));
    CHECK(frames == 1);
    window.request_frame();
    REQUIRE(pump_until(display, [&] { return frames == 2; }));
}

TEST_CASE("x11.wait", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    // Events from connecting end a wait early, as a backend may.
    pump_until(display, [] { return false; }, std::chrono::milliseconds(100));
    auto start = std::chrono::steady_clock::now();
    display.wait(start + std::chrono::milliseconds(50));
    auto waited = std::chrono::steady_clock::now() - start;
    CHECK(waited >= std::chrono::milliseconds(45));
    CHECK(waited < std::chrono::seconds(1));

    auto wake = aqr::detail::wake_event::create();
    REQUIRE(wake.has_value());
    const std::array sources = {wake->source()};
    std::jthread waker([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        wake->notify();
    });
    start = std::chrono::steady_clock::now();
    display.wait(start + std::chrono::seconds(5), sources);
    waited = std::chrono::steady_clock::now() - start;
    waker.join();
    CHECK(waited < std::chrono::seconds(2));
}

TEST_CASE("x11.disconnect", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    auto window = open_window(display, {.title = "Disconnect", .size = {64, 48}});
    server.stop();
    std::expected<void, std::string> dispatched;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (dispatched && std::chrono::steady_clock::now() < deadline) {
        display.wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(20));
        dispatched = display.dispatch();
    }

    REQUIRE_FALSE(dispatched);
    CHECK(dispatched.error().contains("X11 connection lost"));
    CHECK_FALSE(aqr::native_window::create(display, {.title = "After"}));
}

TEST_CASE("x11.drop_target", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    std::vector<aqr::drop_event> events;
    std::optional<std::string> requested;
    auto window = open_window(display, {
                                           .title = "Drop",
                                           .size = {200, 100},
                                           .on_drop = [&](const aqr::drop_event& event) -> std::optional<aqr::drop_answer> {
                                               events.push_back(event);

                                               if (event.phase == aqr::drop_phase::drop) {
                                                   event.request("application/x-aqr-test", [&](std::optional<std::vector<std::byte>> data) { requested = text_of(data); });
                                               }

                                               return aqr::drop_answer{.actions = aqr::drop_action::copy | aqr::drop_action::move, .preferred = aqr::drop_action::move};
                                           },
                                       });
    const xcb_window_t target = window_of(window);
    const xcb_window_t source = peer.create_window(-10, -10, 1, 1, 0);
    xcb_set_selection_owner(peer.connection, source, peer.atom("XdndSelection"), XCB_CURRENT_TIME);
    const std::array<xcb_atom_t, 2> actions = {peer.atom("XdndActionCopy"), peer.atom("XdndActionMove")};
    xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, source, peer.atom("XdndActionList"), XCB_ATOM_ATOM, 32, 2, actions.data());
    const std::map<std::string, std::string> offered = {{"text/uri-list", "file:///tmp/dropped.txt\r\n"}, {"application/x-aqr-test", "payload"}};
    send_client_message(peer, target, peer.atom("XdndEnter"), {source, 5u << 24, peer.atom("text/uri-list"), peer.atom("application/x-aqr-test"), 0});
    send_client_message(peer, target, peer.atom("XdndPosition"), {source, 0, 30u << 16 | 40u, XCB_CURRENT_TIME, peer.atom("XdndActionCopy")});

    std::optional<xcb_client_message_event_t> status;
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);

        for (auto event = peer.events.begin(); event != peer.events.end(); ++event) {
            const auto& message = *reinterpret_cast<const xcb_client_message_event_t*>(*event);

            if (((*event)->response_type & 0x7f) == XCB_CLIENT_MESSAGE && message.type == peer.atom("XdndStatus") && (message.data.data32[1] & 1) != 0) {
                status = message;
                std::free(*event);
                peer.events.erase(event);
                return true;
            }
        }

        if (!events.empty() && !status) {
            send_client_message(peer, target, peer.atom("XdndPosition"), {source, 0, 30u << 16 | 40u, XCB_CURRENT_TIME, peer.atom("XdndActionCopy")});
        }

        return false;
    }));
    REQUIRE_FALSE(events.empty());
    CHECK(events.front().phase == aqr::drop_phase::enter);
    CHECK(events.front().files);
    CHECK(std::ranges::equal(events.front().paths, std::vector<std::filesystem::path>{"/tmp/dropped.txt"}));
    CHECK(events.front().position.x == 30);
    CHECK(events.front().position.y == 40);
    CHECK(std::ranges::contains(events.front().mime_types, "application/x-aqr-test"));
    CHECK(status->data.data32[0] == target);
    CHECK(status->data.data32[4] == peer.atom("XdndActionMove"));

    send_client_message(peer, target, peer.atom("XdndDrop"), {source, 0, XCB_CURRENT_TIME, 0, 0});
    std::optional<xcb_client_message_event_t> finished;
    REQUIRE(pump_until(display, &peer, [&] {
        serve_selections(peer, offered);

        for (auto event = peer.events.begin(); event != peer.events.end(); ++event) {
            const auto& message = *reinterpret_cast<const xcb_client_message_event_t*>(*event);

            if (((*event)->response_type & 0x7f) == XCB_CLIENT_MESSAGE && message.type == peer.atom("XdndFinished")) {
                finished = message;
                std::free(*event);
                peer.events.erase(event);
                return true;
            }
        }

        return false;
    }));
    CHECK(requested == "payload");
    CHECK(events.back().phase == aqr::drop_phase::drop);
    CHECK((finished->data.data32[1] & 1) == 1);
    CHECK(finished->data.data32[2] == peer.atom("XdndActionMove"));
}

TEST_CASE("x11.drag_source", "[display][x11]") {
    xvfb_server server;
    const scoped_environment environment{{"AQR_X11_DISABLE", "xinput"}};
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto window = open_window(display, {.title = "Drag", .size = {300, 200}});
    const xcb_window_t origin = window_of(window);
    CHECK(window.carries_windows());
    const xcb_window_t target = peer.create_window(400, 0, 200, 200, 0);
    const std::uint32_t version = 5;
    xcb_change_property(peer.connection, XCB_PROP_MODE_REPLACE, target, peer.atom("XdndAware"), XCB_ATOM_ATOM, 32, 1, &version);
    xcb_map_window(peer.connection, target);
    xcb_flush(peer.connection);

    const auto pointer = [&](std::uint8_t type, std::uint8_t button, int root_x, int root_y) {
        xcb_button_press_event_t event{};
        event.response_type = type;
        event.detail = button;
        event.root = peer.root;
        event.event = origin;
        event.root_x = static_cast<std::int16_t>(root_x);
        event.root_y = static_cast<std::int16_t>(root_y);
        event.event_x = static_cast<std::int16_t>(root_x);
        event.event_y = static_cast<std::int16_t>(root_y);
        event.same_screen = 1;
        const std::uint32_t mask = type == XCB_BUTTON_PRESS ? XCB_EVENT_MASK_BUTTON_PRESS : type == XCB_BUTTON_RELEASE ? XCB_EVENT_MASK_BUTTON_RELEASE
                                                                                                                       : XCB_EVENT_MASK_POINTER_MOTION;
        peer.send(origin, mask, event);
    };
    const auto client_message = [&](std::string_view type) {
        std::optional<xcb_client_message_event_t> found;
        pump_until(display, &peer, [&] {
            for (auto event = peer.events.begin(); event != peer.events.end(); ++event) {
                const auto& message = *reinterpret_cast<const xcb_client_message_event_t*>(*event);

                if (((*event)->response_type & 0x7f) == XCB_CLIENT_MESSAGE && message.type == peer.atom(type)) {
                    found = message;
                    std::free(*event);
                    peer.events.erase(event);
                    return true;
                }
            }

            return false;
        });
        return found;
    };

    pointer(XCB_MOTION_NOTIFY, 0, 10, 10);
    pointer(XCB_BUTTON_PRESS, 1, 10, 10);
    pump_until(display, [] { return false; }, std::chrono::milliseconds(100));
    std::optional<aqr::drag_result> result;
    REQUIRE(window.start_drag({
        .formats = {{.mime_type = std::string(aqr::text_mime_type), .data = [] {
                         const std::string text = "dragged";
                         const auto bytes = std::as_bytes(std::span(text));
                         return std::vector<std::byte>(bytes.begin(), bytes.end());
                     }}},
        .actions = aqr::drop_action::copy | aqr::drop_action::move,
        .on_finished = [&](aqr::drag_result finished) { result = finished; },
    }));

    std::optional carried = open_window(display, {.title = "Carried", .size = {120, 80}, .follow_drag = aqr::point{5, 5}});
    pointer(XCB_MOTION_NOTIFY, 0, 450, 50);
    const auto enter = client_message("XdndEnter");
    REQUIRE(enter);
    CHECK(enter->window == target);
    CHECK(enter->data.data32[1] >> 24 == 5);
    REQUIRE(pump_until(display, [&] { return peer.geometry(window_of(*carried)) == std::array{445, 45, 120, 80}; }));
    const xcb_window_t source = enter->data.data32[0];
    const auto types = peer.property(source, peer.atom("XdndTypeList"));
    REQUIRE(types);
    std::vector<std::string> names;

    for (const auto value : types->values()) {
        names.push_back(peer.atom_name(value));
    }

    CHECK(std::ranges::contains(names, "UTF8_STRING"));
    const auto position = client_message("XdndPosition");
    REQUIRE(position);
    CHECK(position->data.data32[2] == (450u << 16 | 50u));
    CHECK(position->data.data32[4] == peer.atom("XdndActionCopy"));
    send_client_message(peer, source, peer.atom("XdndStatus"), {target, 1, 0, 0, peer.atom("XdndActionCopy")});
    pointer(XCB_BUTTON_RELEASE, 1, 450, 50);
    const auto dropped = client_message("XdndDrop");
    REQUIRE(dropped);
    const xcb_window_t requestor = peer.create_window(-10, -10, 1, 1, XCB_EVENT_MASK_PROPERTY_CHANGE);
    CHECK(convert(display, peer, requestor, "XdndSelection", "UTF8_STRING")->text() == "dragged");
    send_client_message(peer, source, peer.atom("XdndFinished"), {target, 1, peer.atom("XdndActionCopy"), 0, 0});
    REQUIRE(pump_until(display, [&] { return result.has_value(); }));
    CHECK(result->dropped);
    CHECK(result->action == aqr::drop_action::copy);

    carried.reset();
    pointer(XCB_BUTTON_PRESS, 1, 10, 10);
    pump_until(display, [] { return false; }, std::chrono::milliseconds(50));
    result.reset();
    REQUIRE(window.start_drag({
        .formats = {{.mime_type = "application/x-aqr-test", .data = [] { return std::vector<std::byte>{}; }}},
        .on_finished = [&](aqr::drag_result finished) { result = finished; },
    }));
    pointer(XCB_MOTION_NOTIFY, 0, 460, 60);
    REQUIRE(client_message("XdndEnter"));
    xcb_key_press_event_t escape{};
    escape.response_type = XCB_KEY_PRESS;
    escape.detail = 9;
    escape.event = origin;
    escape.root = peer.root;
    escape.same_screen = 1;
    peer.send(origin, XCB_EVENT_MASK_KEY_PRESS, escape);
    REQUIRE(pump_until(display, [&] { return result.has_value(); }));
    CHECK_FALSE(result->dropped);
    CHECK(client_message("XdndLeave"));
}

TEST_CASE("x11.core_input", "[display][x11]") {
    xvfb_server server;
    const scoped_environment environment{{"AQR_X11_DISABLE", "xinput"}, {"AQR_X11_SCALE", "2"}};
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    std::vector<aqr::mouse_event> mice;
    std::vector<aqr::key_event> keys;
    auto window = open_window(display, {
                                           .title = "Input",
                                           .size = {100, 100},
                                           .on_mouse = [&](const aqr::mouse_event& event) { mice.push_back(event); },
                                           .on_key = [&](const aqr::key_event& event) { keys.push_back(event); },
                                       });
    const xcb_window_t id = window_of(window);
    xcb_focus_in_event_t focus{};
    focus.response_type = XCB_FOCUS_IN;
    focus.detail = XCB_NOTIFY_DETAIL_NONLINEAR;
    focus.event = id;
    peer.send(id, XCB_EVENT_MASK_FOCUS_CHANGE, focus);

    xcb_enter_notify_event_t enter{};
    enter.response_type = XCB_ENTER_NOTIFY;
    enter.detail = XCB_NOTIFY_DETAIL_NONLINEAR;
    enter.root = peer.root;
    enter.event = id;
    enter.event_x = 40;
    enter.event_y = 20;
    enter.root_x = 40;
    enter.root_y = 20;
    peer.send(id, XCB_EVENT_MASK_ENTER_WINDOW, enter);
    const auto button = [&](std::uint8_t type, std::uint8_t detail, int x, int y) {
        xcb_button_press_event_t event{};
        event.response_type = type;
        event.detail = detail;
        event.root = peer.root;
        event.event = id;
        event.event_x = static_cast<std::int16_t>(x);
        event.event_y = static_cast<std::int16_t>(y);
        event.same_screen = 1;
        peer.send(id, type == XCB_BUTTON_PRESS ? XCB_EVENT_MASK_BUTTON_PRESS : type == XCB_BUTTON_RELEASE ? XCB_EVENT_MASK_BUTTON_RELEASE
                                                                                                          : XCB_EVENT_MASK_POINTER_MOTION,
                  event);
    };
    button(XCB_MOTION_NOTIFY, 0, 60, 40);
    button(XCB_BUTTON_PRESS, 1, 60, 40);
    button(XCB_BUTTON_RELEASE, 1, 60, 40);
    button(XCB_BUTTON_PRESS, 5, 60, 40);
    button(XCB_BUTTON_RELEASE, 5, 60, 40);
    button(XCB_BUTTON_PRESS, 8, 60, 40);
    REQUIRE(pump_until(display, [&] { return mice.size() == 6; }));
    CHECK(mice[0].type == aqr::mouse_event_type::enter);
    CHECK(mice[0].position.x == 20);
    CHECK(mice[0].position.y == 10);
    CHECK(mice[1].type == aqr::mouse_event_type::move);
    CHECK(mice[1].position.x == 30);
    CHECK(mice[2].type == aqr::mouse_event_type::press);
    CHECK(mice[2].button == aqr::mouse_button::left);
    CHECK(mice[3].type == aqr::mouse_event_type::release);
    CHECK(mice[4].type == aqr::mouse_event_type::scroll);
    CHECK(mice[4].scroll.y == 15);
    CHECK(mice[5].button == aqr::mouse_button::back);

    const auto key = [&](std::uint8_t type, std::uint8_t keycode) {
        xcb_key_press_event_t event{};
        event.response_type = type;
        event.detail = keycode;
        event.root = peer.root;
        event.event = id;
        event.same_screen = 1;
        peer.send(id, type == XCB_KEY_PRESS ? XCB_EVENT_MASK_KEY_PRESS : XCB_EVENT_MASK_KEY_RELEASE, event);
    };
    // Keycode 38 is the key named AC01, the A key, on X servers.
    key(XCB_KEY_PRESS, 38);
    key(XCB_KEY_PRESS, 38);
    key(XCB_KEY_RELEASE, 38);
    REQUIRE(pump_until(display, [&] { return keys.size() == 3; }));
    CHECK(keys[0].type == aqr::key_event_type::press);
    CHECK(keys[0].key == aqr::key::a);
    CHECK(keys[0].code == aqr::physical_key::key_a);
    CHECK(keys[0].native_code == 30);
    CHECK(keys[0].text == "a");
    CHECK(keys[1].type == aqr::key_event_type::repeat);
    CHECK(keys[2].type == aqr::key_event_type::release);
    CHECK(aqr::key_label(aqr::physical_key::key_a) == "A");
}

TEST_CASE("x11.key_locks", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    CHECK(display.key_locks() == aqr::key_locks{});
    int changes = 0;
    display.on_key_locks_changed([&changes] { ++changes; });
    std::free(xcb_xkb_use_extension_reply(peer.connection, xcb_xkb_use_extension(peer.connection, 1, 0), nullptr));
    const auto lock = [&](std::uint8_t modifiers) {
        xcb_xkb_latch_lock_state(peer.connection, XCB_XKB_ID_USE_CORE_KBD, XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2, modifiers, 0, 0, 0, 0, 0);
        xcb_flush(peer.connection);
    };

    // The default keymap's Num Lock sets Mod2.
    lock(XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2);
    REQUIRE(pump_until(display, [&] { return display.key_locks().num_lock; }));
    CHECK(display.key_locks() == aqr::key_locks{.caps_lock = true, .num_lock = true, .scroll_lock = false});
    CHECK(changes >= 1);

    lock(0);
    REQUIRE(pump_until(display, [&] { return display.key_locks() == aqr::key_locks{}; }));
    display.on_key_locks_changed({});
}

TEST_CASE("x11.placement", "[display][x11]") {
    xvfb_server server;
    const auto state = std::filesystem::temp_directory_path() / std::format("aqr-x11-placement-{}", getpid());
    std::filesystem::remove_all(state);
    const scoped_environment environment{{"XDG_STATE_HOME", state.c_str()}};
    xcb_peer peer(server.name());

    {
        const auto display = connect_x11(server);
        auto window = open_window(display, {.title = "Placed", .app_id = "aqr.test.placement", .session_name = "main", .size = {200, 100}});
        auto parent_relative = open_window(display, {.title = "Tool", .app_id = "aqr.test.placement", .session_name = "tool", .size = {80, 60}, .parent = &window});
        const std::array<std::uint32_t, 2> moved = {120, 80};
        xcb_configure_window(peer.connection, window_of(window), XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, moved.data());
        const std::array<std::uint32_t, 2> tool = {150, 100};
        xcb_configure_window(peer.connection, window_of(parent_relative), XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, tool.data());
        xcb_flush(peer.connection);
        REQUIRE(pump_until(display, [&] { return peer.geometry(window_of(window)) == std::array{120, 80, 200, 100}; }));
        pump_until(display, [] { return false; }, std::chrono::milliseconds(100));
        window.resize({220, 110});
        pump_until(display, [] { return false; }, std::chrono::milliseconds(100));
    }

    const auto file = state / "aqr.test.placement" / "x11-placement";
    REQUIRE(std::filesystem::exists(file));
    const auto display = connect_x11(server);
    auto window = open_window(display, {.title = "Restored", .app_id = "aqr.test.placement", .session_name = "main", .size = {50, 50}});
    CHECK(peer.geometry(window_of(window)) == std::array{120, 80, 220, 110});
    CHECK(window.size().width == 220);
    auto duplicate = open_window(display, {.title = "Duplicate", .app_id = "aqr.test.placement", .session_name = "main", .size = {50, 50}});
    CHECK(peer.geometry(window_of(duplicate)) == std::array{0, 0, 50, 50});
    auto child = open_window(display, {.title = "Tool", .app_id = "aqr.test.placement", .session_name = "tool", .size = {10, 10}, .parent = &window});
    CHECK(peer.geometry(window_of(child)) == std::array{150, 100, 80, 60});
    std::filesystem::remove_all(state);
}

namespace {

class fake_ibus {
public:
    static constexpr const char* context = "/org/freedesktop/IBus/InputContext_1";

    explicit fake_ibus(const std::string& address) : address_(address), thread_([this](std::stop_token stop) { run(stop); }) {
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock, std::chrono::seconds(10), [this] { return ready_; });
        REQUIRE(ready_);
    }

    fake_ibus(const fake_ibus&) = delete;
    fake_ibus& operator=(const fake_ibus&) = delete;

    ~fake_ibus() {
        thread_.request_stop();
        thread_.join();
    }

    std::vector<std::string> calls() const {
        std::scoped_lock lock(mutex_);
        return calls_;
    }

    std::size_t keys() const {
        std::scoped_lock lock(mutex_);
        return keys_.size();
    }

    void answer_key(std::size_t index, bool used) {
        run_later([index, used](fake_ibus& ibus, sd_bus*) {
            sd_bus_reply_method_return(ibus.keys_[index].get(), "b", used ? 1 : 0);
        });
    }

    void commit(std::string text) {
        run_later([text = std::move(text)](fake_ibus&, sd_bus* bus) {
            sd_bus_message* signal = nullptr;
            sd_bus_message_new_signal(bus, &signal, context, "org.freedesktop.IBus.InputContext", "CommitText");
            append_text(signal, text);
            sd_bus_send(bus, signal, nullptr);
            sd_bus_message_unref(signal);
        });
    }

    void preedit(std::string text, std::uint32_t cursor) {
        run_later([text = std::move(text), cursor](fake_ibus&, sd_bus* bus) {
            sd_bus_message* signal = nullptr;
            sd_bus_message_new_signal(bus, &signal, context, "org.freedesktop.IBus.InputContext", "UpdatePreeditText");
            append_text(signal, text);
            sd_bus_message_append(signal, "ub", cursor, 1);
            sd_bus_send(bus, signal, nullptr);
            sd_bus_message_unref(signal);
        });
    }

    void delete_surrounding(std::int32_t offset, std::uint32_t count) {
        run_later([offset, count](fake_ibus&, sd_bus* bus) {
            sd_bus_emit_signal(bus, context, "org.freedesktop.IBus.InputContext", "DeleteSurroundingText", "iu", offset, count);
        });
    }

private:
    struct message_deleter {
        void operator()(sd_bus_message* message) const { sd_bus_message_unref(message); }
    };

    static void append_text(sd_bus_message* message, const std::string& text) {
        sd_bus_message_open_container(message, 'v', "(sa{sv}sv)");
        sd_bus_message_open_container(message, 'r', "sa{sv}sv");
        sd_bus_message_append(message, "s", "IBusText");
        sd_bus_message_append(message, "a{sv}", 0);
        sd_bus_message_append(message, "s", text.c_str());
        sd_bus_message_open_container(message, 'v', "(sa{sv}av)");
        sd_bus_message_open_container(message, 'r', "sa{sv}av");
        sd_bus_message_append(message, "s", "IBusAttrList");
        sd_bus_message_append(message, "a{sv}", 0);
        sd_bus_message_append(message, "av", 0);
        sd_bus_message_close_container(message);
        sd_bus_message_close_container(message);
        sd_bus_message_close_container(message);
        sd_bus_message_close_container(message);
    }

    static std::string read_text(sd_bus_message* message) {
        const char* text = nullptr;
        sd_bus_message_enter_container(message, 'v', "(sa{sv}sv)");
        sd_bus_message_enter_container(message, 'r', "sa{sv}sv");
        sd_bus_message_skip(message, "sa{sv}");
        sd_bus_message_read(message, "s", &text);
        return text ? text : "";
    }

    void run_later(std::function<void(fake_ibus&, sd_bus*)> command) {
        std::scoped_lock lock(mutex_);
        commands_.push_back(std::move(command));
    }

    static int handle(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& ibus = *static_cast<fake_ibus*>(data);

        std::uint8_t type = 0;

        if (sd_bus_message_get_type(message, &type) < 0 || type != SD_BUS_MESSAGE_METHOD_CALL) {
            return 0;
        }

        const std::string member = sd_bus_message_get_member(message);
        std::string call = member;

        if (member == "CreateInputContext") {
            return sd_bus_reply_method_return(message, "o", context);
        }

        if (member == "ProcessKeyEvent") {
            std::uint32_t symbol = 0;
            std::uint32_t code = 0;
            std::uint32_t state = 0;
            sd_bus_message_read(message, "uuu", &symbol, &code, &state);
            std::scoped_lock lock(ibus.mutex_);
            ibus.keys_.emplace_back(sd_bus_message_ref(message));
            ibus.calls_.push_back(std::format("ProcessKeyEvent {:x} {}", symbol, code));
            return 1;
        }

        if (member == "SetSurroundingText") {
            const std::string text = read_text(message);
            call += " " + text;
        } else if (member == "SetContentType") {
            std::uint32_t purpose = 0;
            std::uint32_t hints = 0;
            sd_bus_message_read(message, "uu", &purpose, &hints);
            call += std::format(" {} {}", purpose, hints);
        } else if (member == "SetCursorLocation") {
            std::array<std::int32_t, 4> area{};
            sd_bus_message_read(message, "iiii", &area[0], &area[1], &area[2], &area[3]);
            call += std::format(" {} {} {} {}", area[0], area[1], area[2], area[3]);
        }

        {
            std::scoped_lock lock(ibus.mutex_);
            ibus.calls_.push_back(std::move(call));
        }

        return sd_bus_reply_method_return(message, "");
    }

    void run(const std::stop_token& stop) {
        sd_bus* bus = nullptr;
        sd_bus_slot* root = nullptr;
        sd_bus_slot* input_context = nullptr;
        const bool connected = sd_bus_new(&bus) >= 0 && sd_bus_set_address(bus, address_.c_str()) >= 0 && sd_bus_set_bus_client(bus, 1) >= 0 &&
                               sd_bus_start(bus) >= 0 && sd_bus_request_name(bus, "org.freedesktop.IBus", 0) >= 0 &&
                               sd_bus_add_object(bus, &root, "/org/freedesktop/IBus", handle, this) >= 0 &&
                               sd_bus_add_object(bus, &input_context, context, handle, this) >= 0;

        {
            std::scoped_lock lock(mutex_);
            ready_ = connected;
        }

        changed_.notify_all();

        while (connected && !stop.stop_requested()) {
            while (sd_bus_process(bus, nullptr) > 0) {
            }

            std::deque<std::function<void(fake_ibus&, sd_bus*)>> commands;

            {
                std::scoped_lock lock(mutex_);
                commands.swap(commands_);
            }

            for (auto& command : commands) {
                command(*this, bus);
            }

            sd_bus_flush(bus);
            sd_bus_wait(bus, 5000);
        }

        keys_.clear();
        sd_bus_slot_unref(input_context);
        sd_bus_slot_unref(root);
        sd_bus_flush_close_unref(bus);
    }

    std::string address_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    bool ready_ = false;
    std::vector<std::string> calls_;
    std::vector<std::unique_ptr<sd_bus_message, message_deleter>> keys_;
    std::deque<std::function<void(fake_ibus&, sd_bus*)>> commands_;
    std::jthread thread_;
};

}

TEST_CASE("x11.input_method", "[display][x11]") {
    xvfb_server server;
    private_bus bus;
    fake_ibus ibus(bus.address());
    const scoped_environment environment{{"IBUS_ADDRESS", bus.address().c_str()}};
    const auto display = connect_x11(server, "ibus");
    xcb_peer peer(server.name());
    std::vector<std::string> log;
    std::vector<aqr::text_input_event> inputs;
    auto window = open_window(display, {
                                           .title = "Input method",
                                           .size = {200, 100},
                                           .on_key = [&](const aqr::key_event& event) {
                                               if (event.type == aqr::key_event_type::press) {
                                                   log.push_back("key " + event.text);
                                               } },
                                           .on_text_input = [&](const aqr::text_input_event& event) {
                                               inputs.push_back(event);
                                               log.push_back("input " + event.commit + "|" + event.preedit); },
                                       });
    const xcb_window_t id = window_of(window);
    window.set_text_input(aqr::text_input_state{.surrounding_text = "hello", .cursor = 5, .anchor = 5, .caret = {10, 10, 2, 16}});
    xcb_focus_in_event_t focus{};
    focus.response_type = XCB_FOCUS_IN;
    focus.detail = XCB_NOTIFY_DETAIL_NONLINEAR;
    focus.event = id;
    peer.send(id, XCB_EVENT_MASK_FOCUS_CHANGE, focus);
    const auto called = [&](std::string_view call) { return std::ranges::contains(ibus.calls(), call); };
    REQUIRE(pump_until(display, [&] { return called("FocusIn") && called("SetSurroundingText hello") && called("SetCursorLocation 10 10 2 16"); }));

    const auto key = [&](std::uint8_t keycode) {
        xcb_key_press_event_t event{};
        event.response_type = XCB_KEY_PRESS;
        event.detail = keycode;
        event.root = peer.root;
        event.event = id;
        event.same_screen = 1;
        peer.send(id, XCB_EVENT_MASK_KEY_PRESS, event);
    };
    key(38);
    key(56);
    REQUIRE(pump_until(display, [&] { return ibus.keys() == 2; }));
    CHECK(called("ProcessKeyEvent 61 30"));
    ibus.answer_key(1, false);
    ibus.commit("\xe3\x81\x82");
    ibus.answer_key(0, true);
    REQUIRE(pump_until(display, [&] { return log.size() == 2; }));
    CHECK(log == std::vector<std::string>{"input \xe3\x81\x82|", "key b"});

    ibus.delete_surrounding(-2, 2);
    REQUIRE(pump_until(display, [&] { return inputs.size() == 2; }));
    CHECK(inputs.back().delete_range == std::pair<std::size_t, std::size_t>{3, 5});

    ibus.preedit("\xe3\x81\x8b\xe3\x81\x8d", 1);
    REQUIRE(pump_until(display, [&] { return inputs.size() == 3; }));
    CHECK(inputs.back().preedit == "\xe3\x81\x8b\xe3\x81\x8d");
    CHECK(inputs.back().preedit_cursor == std::pair<std::size_t, std::size_t>{3, 3});

    window.set_text_input(aqr::text_input_state{.surrounding_text = "secret", .cursor = 6, .anchor = 6, .password = true});
    REQUIRE(pump_until(display, [&] { return called("SetContentType 8 2048"); }));
    CHECK_FALSE(called("SetSurroundingText secret"));

    window.set_text_input(std::nullopt);
    REQUIRE(pump_until(display, [&] { return called("FocusOut"); }));
}

TEST_CASE("x11.layer_surfaces", "[display][x11]") {
    xvfb_server server;
    const auto display = connect_x11(server);
    xcb_peer peer(server.name());
    auto created = aqr::native_layer_surface::create(
        display,
        {
            .layer_namespace = "panel",
            .settings = {.anchors = {.top = true, .left = true, .right = true}, .margins = {.top = 4}, .auto_exclusive_zone = true},
            .size = {0, 30},
        }
    );
    REQUIRE(created.has_value());
    auto& surface = *created;
    REQUIRE(pump_until(display, [&] { return surface.configured(); }));
    const xcb_window_t id = window_of(surface);
    CHECK(surface.size().width == 1280);
    CHECK(surface.size().height == 30);
    CHECK(peer.geometry(id) == std::array{0, 4, 1280, 30});
    const auto type = peer.property(id, peer.atom("_NET_WM_WINDOW_TYPE"));
    REQUIRE(type);
    CHECK(type->values() == std::vector<std::uint32_t>{peer.atom("_NET_WM_WINDOW_TYPE_DOCK")});
    const auto strut = peer.property(id, peer.atom("_NET_WM_STRUT_PARTIAL"));
    REQUIRE(strut);
    const auto reserved = strut->values();
    REQUIRE(reserved.size() == 12);
    CHECK(reserved[2] == 34);
    CHECK(reserved[8] == 0);
    CHECK(reserved[9] == 1279);

    surface.set_settings({.anchors = {.bottom = true, .right = true}, .margins = {.bottom = 10, .right = 20}, .click_through = true});
    surface.request_size({100, 50});
    CHECK(pump_until(display, [&] { return peer.geometry(id) == std::array{1160, 740, 100, 50}; }));
    CHECK(surface.size().width == 100);
    CHECK(surface.size().height == 50);
    CHECK_FALSE(peer.property(id, peer.atom("_NET_WM_STRUT_PARTIAL")));
}
