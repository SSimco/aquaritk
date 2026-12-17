#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.a11y;
import aqr.core;
import aqr.gfx;
import aqr.platform;

struct web_fake_log {
    int pages = 0;
    int closed = 0;
    std::vector<std::string> calls;
    std::vector<aqr::mouse_event> mice;
    std::vector<aqr::key_event> keys;
    std::vector<aqr::text_input_event> texts;
    std::optional<bool> visible;
    std::optional<bool> focused;
    std::tuple<int, int, float> size{};
    int frames_released = 0;
    bool fail = false;
    bool frame_on_resize = true;
};

struct web_fake_page final : aqr::web_page {
    web_fake_page(aqr::web_page_host& to, std::shared_ptr<web_fake_log> into) : host(to), log(std::move(into)) {}
    ~web_fake_page() override { ++log->closed; }

    void resize(int width, int height, float scale) override {
        log->size = {width, height, scale};

        if (log->frame_on_resize) {
            show(width, height);
        }
    }

    void show(int width, int height) {
        auto pixels = std::make_shared<std::vector<std::byte>>(static_cast<std::size_t>(width) * height * 4);

        for (std::size_t index = 0; index < pixels->size(); index += 4) {
            (*pixels)[index + 0] = std::byte{0};
            (*pixels)[index + 1] = std::byte{0};
            (*pixels)[index + 2] = std::byte{255};
            (*pixels)[index + 3] = std::byte{255};
        }

        host.show_frame(aqr::shm_frame{
            .width = width,
            .height = height,
            .pixels = *pixels,
            .release = [pixels, log = log] { ++log->frames_released; },
        });
    }

    void set_visible(bool shown) override { log->visible = shown; }
    void set_focus(bool focus) override { log->focused = focus; }
    void load(std::string_view url) override {
        log->calls.push_back(std::format("load {}", url));
        host.set_url(std::string(url));
    }
    void load_html(std::string_view html, std::string_view base_url) override { log->calls.push_back(std::format("html {} {}", html, base_url)); }
    void reload() override { log->calls.emplace_back("reload"); }
    void stop() override { log->calls.emplace_back("stop"); }
    void go_back() override { log->calls.emplace_back("back"); }
    void go_forward() override { log->calls.emplace_back("forward"); }

    void evaluate_script(std::string_view script, aqr::move_only_function<void(aqr::script_result)> done) override {
        log->calls.push_back(std::format("evaluate {}", script));
        done(std::string("42"));
    }

    void post_message(std::string_view message) override { log->calls.push_back(std::format("post {}", message)); }

    bool mouse(const aqr::mouse_event& event) override {
        log->mice.push_back(event);
        return true;
    }

    bool key(const aqr::key_event& event) override {
        log->keys.push_back(event);
        return true;
    }

    bool text_input(const aqr::text_input_event& event) override {
        log->texts.push_back(event);
        return true;
    }

    aqr::web_page_host& host;
    std::shared_ptr<web_fake_log> log;
};

struct web_fake_engine final : aqr::web_engine {
    std::expected<std::unique_ptr<aqr::web_page>, std::string> create_page(aqr::web_page_host& host) override {
        if (log->fail) {
            return std::unexpected(std::string("no engine"));
        }

        ++log->pages;
        auto page = std::make_unique<web_fake_page>(host, log);
        last = page.get();
        return page;
    }

    std::shared_ptr<web_fake_log> log = std::make_shared<web_fake_log>();
    web_fake_page* last = nullptr;
};

struct web_fake_window {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    aqr::size size{200, 100};
    float scale = 1;
    std::optional<aqr::canvas> last;

    explicit web_fake_window(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) {}

    const aqr::canvas& paint() {
        last.emplace(atlas, scale);
        aqr::paint_window(shown, size, *last);
        return *last;
    }

    void send(aqr::mouse_event_type type, aqr::point position) {
        mouse.dispatch(shown.root(), {.type = type, .position = position, .button = aqr::mouse_button::left});
        aqr::flush_updates();
    }
};

TEST_CASE("web.page_lifecycle") {
    const auto engine = std::make_shared<web_fake_engine>();
    const aqr::web_view_controller controller;
    const aqr::signal<std::string> address = std::string("https://example.org/");
    const auto view = aqr::web_view(engine).source(address).controller(controller);
    CHECK(view.describe() == "web_view()");
    CHECK_ABORTS(aqr::web_view(nullptr));

    controller.reload();
    std::optional<aqr::script_result> early;
    controller.evaluate("1", [&](aqr::script_result result) { early = std::move(result); });
    REQUIRE(early.has_value());
    CHECK(!early->has_value());
    CHECK(engine->log->pages == 0);

    {
        web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
        window.paint();
        CHECK(engine->log->pages == 1);
        CHECK(engine->log->calls == std::vector<std::string>{"load https://example.org/"});
        CHECK(controller.url() == "https://example.org/");
        CHECK(view.describe() == "web_view(https://example.org/)");

        address.set("https://example.org/next");
        aqr::flush_updates();
        CHECK(engine->log->calls.back() == "load https://example.org/next");

        controller.load_html("<p>", "about:blank");
        controller.reload();
        controller.stop();
        controller.back();
        controller.forward();
        controller.post("ping");
        std::optional<aqr::script_result> result;
        controller.evaluate("6*7", [&](aqr::script_result value) { result = std::move(value); });
        CHECK(result == aqr::script_result(std::string("42")));
        CHECK(std::vector(engine->log->calls.end() - 7, engine->log->calls.end()) == std::vector<std::string>{"html <p> about:blank", "reload", "stop", "back", "forward", "post ping", "evaluate 6*7"});

        aqr::detail::element_access::unmount(window.shown.root());
        CHECK(engine->log->closed == 1);
        const auto before = engine->log->calls.size();
        controller.reload();
        CHECK(engine->log->calls.size() == before);
    }

    CHECK(engine->log->pages == 1);
}

TEST_CASE("web.loads_html_in_mount_effect") {
    const auto engine = std::make_shared<web_fake_engine>();
    const aqr::web_view_controller controller;
    const auto view = aqr::web_view(engine).controller(controller).with_effect([controller] { controller.load_html("<p>Ready</p>"); });
    CHECK(engine->log->calls.empty());

    web_fake_window window(view);
    window.paint();
    CHECK(engine->log->calls == std::vector<std::string>{"html <p>Ready</p> "});
}

TEST_CASE("web.page_error") {
    const auto engine = std::make_shared<web_fake_engine>();
    engine->log->fail = true;
    std::vector<std::string> errors;
    const auto view = aqr::web_view(engine).on_error([&](const std::string& message) { errors.push_back(message); });
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    CHECK(errors == std::vector<std::string>{"no engine"});
}

TEST_CASE("web.frames_follow_size") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)).padding(aqr::insets{10, 10, 10, 10}));
    window.scale = 1.25f;
    window.paint();
    CHECK(engine->log->size == std::tuple{225, 100, 1.25f});
    CHECK(engine->log->visible == true);

    const auto& frame = window.paint();
    REQUIRE(frame.externals().size() == 1);
    const auto image = std::ranges::find_if(frame.instances(), [](const aqr::draw_instance& instance) { return (static_cast<unsigned>(instance.shape[1]) & aqr::detail::image_external) != 0; });
    REQUIRE(image != frame.instances().end());
    CHECK(image->rect == std::array<float, 4>{13, 13, 225, 100});

    window.size = {100, 100};
    window.paint();
    CHECK(engine->log->size == std::tuple{100, 100, 1.25f});
    window.paint();
    CHECK(engine->log->frames_released >= 1);

    view.width(0);
    window.paint();
    CHECK(engine->log->visible == false);
}

TEST_CASE("web.frames_keep_their_scale") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)).padding(aqr::insets{10, 10, 10, 10}));
    const auto shown_width = [&] {
        const auto& frame = window.paint();
        const auto image = std::ranges::find_if(frame.instances(), [](const aqr::draw_instance& instance) {
            return (static_cast<unsigned>(instance.shape[1]) & aqr::detail::image_external) != 0;
        });
        REQUIRE(image != frame.instances().end());
        return image->rect[2];
    };
    window.paint();
    REQUIRE(engine->last);
    CHECK(shown_width() == 180);

    engine->log->frame_on_resize = false;
    window.scale = 2;
    window.paint();
    CHECK(engine->log->size == std::tuple{360, 160, 2.f});
    CHECK(shown_width() == 360);
    engine->last->show(180, 80);
    CHECK(shown_width() == 360);

    engine->last->show(360, 160);
    CHECK(shown_width() == 360);
    CHECK(engine->log->frames_released >= 2);
}

TEST_CASE("web.input") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)).padding(aqr::insets{10, 10, 10, 10}));
    window.paint();
    REQUIRE(engine->last);

    window.send(aqr::mouse_event_type::press, {30, 25});
    window.send(aqr::mouse_event_type::release, {30, 25});
    const auto pressed = std::ranges::find(engine->log->mice, aqr::mouse_event_type::press, &aqr::mouse_event::type);
    REQUIRE(pressed != engine->log->mice.end());
    CHECK(pressed->position.x == 20);
    CHECK(pressed->position.y == 15);
    CHECK(engine->log->focused == true);

    aqr::detail::dispatch_key(window.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::a, .modifiers = {}, .text = "a"});
    REQUIRE(engine->log->keys.size() == 1);
    CHECK(engine->log->keys[0].text == "a");

    auto& host = engine->last->host;
    host.set_cursor(aqr::cursor_shape::text);
    host.set_input_method(aqr::text_input_state{.caret = {5, 6, 1, 10}});
    const auto node = aqr::detail::element_access::node_of(view);
    CHECK(node->cursor() == aqr::cursor_shape::text);
    const auto input = node->input_method_state();
    REQUIRE(input.has_value());
    CHECK(input->caret.x == 15);
    CHECK(input->caret.y == 16);
    CHECK(node->on_text_input({.commit = "\u00e9"}));
    REQUIRE(engine->log->texts.size() == 1);
    CHECK(engine->log->texts[0].commit == "\u00e9");
}

TEST_CASE("web.host_state") {
    const auto engine = std::make_shared<web_fake_engine>();
    const aqr::web_view_controller controller;
    std::vector<std::string> messages;
    std::vector<std::string> asked;
    const auto view = aqr::web_view(engine)
                          .controller(controller)
                          .on_message([&](const std::string& message) { messages.push_back(message); })
                          .on_navigation([&](const aqr::web_navigation& navigation) {
                              asked.push_back(navigation.url);
                              return navigation.url.starts_with("https:");
                          });
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;

    std::vector<std::string> titles;
    const aqr::effect watch([&] { titles.push_back(controller.title()); });
    host.set_title("Example");
    host.set_loading(true, 1.5f);
    host.set_history(true, false);
    aqr::flush_updates();
    CHECK(titles == std::vector<std::string>{"", "Example"});
    CHECK(controller.loading());
    CHECK(controller.progress() == 1);
    CHECK(controller.can_go_back());
    CHECK(!controller.can_go_forward());

    host.receive_message("hello");
    CHECK(messages == std::vector<std::string>{"hello"});
    CHECK(host.allow_navigation({.url = "https://example.org/"}));
    CHECK(!host.allow_navigation({.url = "file:///etc/passwd"}));
    CHECK(asked.size() == 2);
}

TEST_CASE("web.frame_from_background_thread") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    const auto ui = aqr::ui_scheduler();
    auto* page = engine->last;
    std::thread([ui, page] { ui.post([page] { page->resize(8, 4, 1); }); }).join();
    CHECK(aqr::detail::run_posted());

    const auto& frame = window.paint();
    REQUIRE(frame.externals().size() == 1);
    CHECK(frame.externals()[0]->width == 8);
}

struct web_fake_source final : aqr::event_source {
    web_fake_source(std::vector<std::string>& into, std::string called) : log(&into), name(std::move(called)) {}

    std::vector<std::string>* log;
    std::string name;
    std::function<void()> on_dispatch;

    void prepare(std::vector<aqr::wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>& deadline) override {
        log->push_back("prepare " + name);
        sources.push_back(aqr::posix_wait_source{.fd = 7});
        deadline = std::chrono::steady_clock::time_point{};
    }

    void dispatch() override {
        log->push_back("dispatch " + name);

        if (on_dispatch) {
            on_dispatch();
        }
    }
};

TEST_CASE("web.event_sources") {
    std::vector<std::string> log;
    web_fake_source first(log, "first");
    web_fake_source second(log, "second");
    auto first_registration = aqr::add_event_source(first);
    std::optional<aqr::event_source_registration> second_registration = aqr::add_event_source(second);
    CHECK_ABORTS(std::ignore = aqr::add_event_source(first));

    std::vector<aqr::wait_source> sources;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    aqr::detail::prepare_event_sources(sources, deadline);
    CHECK(sources.size() == 2);
    CHECK(deadline.has_value());

    first.on_dispatch = [&] { second_registration.reset(); };
    aqr::detail::dispatch_event_sources();
    CHECK(log == std::vector<std::string>{"prepare first", "prepare second", "dispatch first"});

    auto moved = std::move(first_registration);
    first.on_dispatch = nullptr;
    aqr::detail::dispatch_event_sources();
    CHECK(log.back() == "dispatch first");
    moved.reset();
    log.clear();
    aqr::detail::dispatch_event_sources();
    CHECK(log.empty());
}

std::shared_ptr<aqr::detail::node> web_fake_find(const aqr::element& from, std::string_view description) {
    const auto node = aqr::detail::element_access::node_of(from);

    if (!node) {
        return nullptr;
    }

    if (node->describe() == description) {
        return node;
    }

    std::shared_ptr<aqr::detail::node> found;
    node->for_each_child([&](const aqr::element& child) {
        if (!found) {
            found = web_fake_find(child, description);
        }
    });
    return found;
}

std::optional<aqr::detail::open_popup> web_fake_popup(const web_fake_window& window) {
    const auto shown = aqr::detail::open_popups(window.shown.root());
    return shown.empty() ? std::nullopt : std::optional(shown.front());
}

void web_fake_click(const std::shared_ptr<aqr::detail::node>& target) {
    REQUIRE(target);
    CHECK(target->accessibility_action({.action = aqr::a11y::action::click}));
    aqr::flush_updates();
}

TEST_CASE("web.menus") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)).padding(aqr::insets::uniform(10)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;
    std::vector<std::optional<std::size_t>> replies;
    const auto record = [&](std::optional<std::size_t> chosen) { replies.push_back(chosen); };

    host.show_menu({
        .kind = aqr::web_menu_kind::options,
        .items = {{.label = "One"}, {.separator = true}, {.label = "Two", .selected = true}, {.label = "Off", .enabled = false}},
        .anchor = {5, 6, 50, 20},
        .done = record,
    });
    auto popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    CHECK(popup->owner == aqr::detail::element_access::node_of(view));
    CHECK(popup->source->content.describe() == "menu[menu_item(\"One\"), menu_separator, menu_item(\"Two\"), menu_item(\"Off\")]");
    REQUIRE(popup->source->placement);
    CHECK(popup->source->placement().anchor.x == 15);
    CHECK(popup->source->placement().anchor.y == 16);
    CHECK(popup->source->placement().anchor.width == 50);

    auto* const two = aqr::element(web_fake_find(popup->source->content, "menu_item(\"Two\")")).widget_node_as<aqr::detail::menu_item_node>();
    REQUIRE(two);
    two->activate();
    aqr::flush_updates();
    CHECK(replies == std::vector<std::optional<std::size_t>>{2});
    popup->source->open.set(false);
    aqr::flush_updates();
    CHECK(replies.size() == 1);

    host.show_menu({.items = {{.label = "Copy"}}, .anchor = {1, 2, 0, 0}, .done = record});
    popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    CHECK(popup->source->placement().anchor.width == 0);
    host.show_menu({.items = {{.label = "Paste"}}, .done = record});
    CHECK(replies.back() == std::nullopt);
    CHECK(replies.size() == 2);
    popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    popup->source->open.set(false);
    aqr::flush_updates();
    CHECK(replies.size() == 3);
    CHECK(replies.back() == std::nullopt);
    CHECK(!web_fake_popup(window).has_value());
}

TEST_CASE("web.dialogs") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;
    std::vector<std::optional<std::string>> replies;
    const auto record = [&](std::optional<std::string> answer) { replies.push_back(std::move(answer)); };

    host.show_dialog({.kind = aqr::web_dialog_kind::prompt, .message = "Name?", .text = "Ada", .done = record});
    auto popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    CHECK(popup->source->placement().anchor.x == 100);
    CHECK(web_fake_find(popup->source->content, "label(\"Name?\")"));
    web_fake_click(web_fake_find(popup->source->content, "button(\"OK\")"));
    CHECK(replies == std::vector<std::optional<std::string>>{"Ada"});
    CHECK(!web_fake_popup(window).has_value());

    host.show_dialog({.kind = aqr::web_dialog_kind::confirm, .message = "Sure?", .done = record});
    popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    web_fake_click(web_fake_find(popup->source->content, "button(\"Cancel\")"));
    CHECK(replies.back() == std::nullopt);

    host.show_dialog({.kind = aqr::web_dialog_kind::alert, .message = "Hi", .done = record});
    popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    CHECK(!web_fake_find(popup->source->content, "button(\"Cancel\")"));
    web_fake_click(web_fake_find(popup->source->content, "button(\"OK\")"));
    CHECK(replies.back() == std::string());

    host.show_dialog({.kind = aqr::web_dialog_kind::leave_page, .message = "Leave?", .done = record});
    popup = web_fake_popup(window);
    REQUIRE(popup.has_value());
    web_fake_click(web_fake_find(popup->source->content, "button(\"Leave\")"));
    CHECK(replies.back() == std::string());
    CHECK(replies.size() == 4);
}

TEST_CASE("web.request_handlers") {
    const auto engine = std::make_shared<web_fake_engine>();
    std::optional<aqr::web_dialog_request> kept_dialog;
    std::vector<std::string> windows;
    bool allow = false;
    const auto view = aqr::web_view(engine)
                          .on_dialog([&](aqr::web_dialog_request request) { kept_dialog = std::move(request); })
                          .on_file_request([](aqr::web_file_request request) {
                              CHECK(request.multiple);
                              CHECK(request.patterns == std::vector<std::string>{"*.png"});
                              request.done({"/tmp/a.png", "/tmp/b.png"});
                          })
                          .on_new_window([&](const aqr::web_navigation& navigation) { windows.push_back(navigation.url); })
                          .on_permission([&](aqr::web_permission_request request) {
                              if (request.kind == aqr::web_permission::camera) {
                                  request.done(allow);
                              }
                          })
                          .on_download([](aqr::web_download_request request) { request.done(std::filesystem::path("/tmp") / request.suggested_name); });
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;

    std::vector<std::optional<std::string>> dialogs;
    host.show_dialog({.message = "Hi", .done = [&](std::optional<std::string> answer) { dialogs.push_back(std::move(answer)); }});
    CHECK(!web_fake_popup(window).has_value());
    REQUIRE(kept_dialog.has_value());
    CHECK(dialogs.empty());
    kept_dialog.reset();
    CHECK(dialogs == std::vector<std::optional<std::string>>{std::nullopt});

    std::vector<std::filesystem::path> files;
    host.choose_files({.multiple = true, .patterns = {"*.png"}, .done = [&](std::vector<std::filesystem::path> chosen) { files = std::move(chosen); }});
    CHECK(files.size() == 2);

    host.open_window({.url = "https://example.org/popup"});
    CHECK(windows == std::vector<std::string>{"https://example.org/popup"});

    std::vector<bool> permissions;
    const auto permitted = [&](bool granted) { permissions.push_back(granted); };
    allow = true;
    host.request_permission({.kind = aqr::web_permission::camera, .origin = "https://example.org", .done = permitted});
    host.request_permission({.kind = aqr::web_permission::geolocation, .origin = "https://example.org", .done = permitted});
    CHECK(permissions == std::vector<bool>{true, false});

    std::optional<std::filesystem::path> saved;
    host.request_download({.url = "https://example.org/a.zip", .suggested_name = "a.zip", .done = [&](std::optional<std::filesystem::path> path) { saved = std::move(path); }});
    CHECK(saved == std::filesystem::path("/tmp/a.zip"));
}

TEST_CASE("web.request_defaults") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;

    std::optional<bool> granted;
    host.request_permission({.kind = aqr::web_permission::notifications, .done = [&](bool answer) { granted = answer; }});
    CHECK(granted == false);

    bool cancelled = false;
    host.request_download({.url = "https://example.org/a.zip", .done = [&](std::optional<std::filesystem::path> path) { cancelled = !path; }});
    CHECK(cancelled);
    host.open_window({.url = "https://example.org/"});

    std::vector<std::optional<std::size_t>> replies;
    host.show_menu({.items = {{.label = "Copy"}}, .done = [&](std::optional<std::size_t> chosen) { replies.push_back(chosen); }});
    CHECK(replies.empty());
    aqr::detail::element_access::unmount(window.shown.root());
    CHECK(replies == std::vector<std::optional<std::size_t>>{std::nullopt});
}

TEST_CASE("web.accessible_tree") {
    const auto engine = std::make_shared<web_fake_engine>();
    const aqr::web_view_controller controller;
    const auto view = aqr::web_view(engine).controller(controller);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    auto& host = engine->last->host;
    host.set_title("Example");
    host.set_accessible_tree(aqr::a11y::embedded_tree{.bus_name = ":1.42", .path = "/org/a11y/webkit/root"});
    CHECK(aqr::detail::element_access::updates(window.shown.root())->needs_accessibility);

    const auto outline = [&] {
        aqr::detail::accessibility_targets targets;
        const auto id = aqr::a11y::new_node_id();
        aqr::a11y::tree_update update{.nodes = {}, .root = id, .focus = {}};
        aqr::a11y::node root;
        root.children = aqr::detail::collect_accessibility(window.shown.root(), update, targets);
        update.nodes.emplace_back(id, std::move(root));
        aqr::a11y::tree tree;
        tree.apply(std::move(update));
        return tree;
    };
    auto tree = outline();
    REQUIRE(tree.embedded_trees().size() == 1);
    CHECK(tree.embedded_trees()[0].second == aqr::a11y::embedded_tree{.bus_name = ":1.42", .path = "/org/a11y/webkit/root"});
    CHECK(tree.describe().contains("group(\"Example\", embeds :1.42 /org/a11y/webkit/root)"));

    host.set_accessible_tree(std::nullopt);
    CHECK(outline().embedded_trees().empty());
}

TEST_CASE("web.dmabuf_support") {
    const auto engine = std::make_shared<web_fake_engine>();
    const auto view = aqr::web_view(engine);
    web_fake_window window(aqr::row(aqr::layout_item(view).stretch(1)));
    window.paint();
    REQUIRE(engine->last);
    const auto& host = engine->last->host;
    CHECK(host.dmabuf_formats().empty());
    CHECK_FALSE(host.drm_nodes().has_value());

    const aqr::dmabuf_format linear{aqr::detail::drm_argb8888, aqr::detail::drm_mod_linear};
    const aqr::drm_nodes gpu{.primary = "/dev/dri/card1", .render = "/dev/dri/renderD128"};
    auto& services = aqr::detail::element_access::updates(window.shown.root())->services;
    services = std::make_shared<aqr::detail::window_services>();
    services->dmabuf_formats = [&] { return std::vector{linear}; };
    services->drm_nodes = [&] { return std::optional{gpu}; };
    CHECK(host.dmabuf_formats() == std::vector{linear});
    CHECK(host.drm_nodes() == gpu);
}
