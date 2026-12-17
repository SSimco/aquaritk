#include <catch2/catch_test_macros.hpp>

import aqr;
import std;
import aqr.core;
import aqr.platform;
import aqr.widgets;
import aqr.controls;

#include "device_fixture.hpp"
#include "display_fixture.hpp"

bool update_until(aqr::detail::window_runner& runner, const aqr::native_display& display, const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto updated = runner.update();

        if (!updated || !*updated) {
            return false;
        }

        if (done()) {
            return true;
        }

        if (!display.dispatch()) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

TEST_CASE("aqr.several_windows", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal show_settings = false;
    aqr::signal show_nested = true;
    int settings_built = 0;
    int titles = 0;
    aqr::signal document = std::string("a");
    int nested_built = 0;
    std::optional<aqr::window> settings;
    const auto main = aqr::window(aqr::column({
                                      aqr::label("Main"),
                                      aqr::window_when(show_settings, [&] {
                                          ++settings_built;
                                          settings = aqr::window(aqr::column({
                                                                     aqr::label("Settings"),
                                                                     aqr::window_when(show_nested, [&] {
                                                                         ++nested_built;
                                                                         return aqr::window(aqr::label("Nested")).title("AquariTK nested test").size(aqr::size{160, 80});
                                                                     }),
                                                                 }))
                                                         .title("AquariTK settings test")
                                                         .size(aqr::size{200, 100});
                                          return *settings;
                                      }),
                                  }))
                          .theme(aqr::signal<aqr::theme>(aqr::default_theme()))
                          .title([=, &titles] {
                              ++titles;
                              return std::format("AquariTK windows test {}", document());
                          })
                          .max_size(aqr::size{40, 0})
                          .size(aqr::size{240, 120});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto count_is = [&](std::size_t count) { return update_until(runner, display, [&] { return runner.window_count() == count; }); };
    CHECK(count_is(1));
    CHECK(settings_built == 0);

    const int read = titles;
    document.set("b");
    CHECK(count_is(1));
    CHECK(titles == read + 1);
    CHECK(count_is(1));
    CHECK(display.dispatch().has_value());

    show_settings.set(true);
    CHECK(count_is(3));
    CHECK(settings_built == 1);
    CHECK(nested_built == 1);
    CHECK(settings->theme().same_source(main.theme()));
    const auto services = aqr::detail::element_access::updates(settings->root())->services;
    CHECK((services && services->set_clipboard_text));

    show_nested.set(false);
    CHECK(count_is(2));
    show_nested.set(true);
    CHECK(count_is(3));
    CHECK(nested_built == 2);

    show_settings.set(false);
    CHECK(count_is(1));
    CHECK((services && !services->set_clipboard_text));
    CHECK(aqr::untracked(show_nested));

    show_settings.set(true);
    CHECK(count_is(3));
    CHECK(settings_built == 2);
    created->reset();
}

TEST_CASE("aqr.dialogs", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal show_dialog = false;
    aqr::signal show_nested = false;
    aqr::signal show_tool = false;
    aqr::signal main_focused = true;
    std::optional<aqr::window> dialog;
    const auto confirm = aqr::button("OK");
    const auto main = aqr::window(aqr::column({
                                      aqr::label("Main"),
                                      aqr::window_when(show_tool, [] { return aqr::window(aqr::label("Tool")).title("AquariTK tool test").size(aqr::size{120, 60}); }),
                                      aqr::dialog(show_dialog, [&] {
                                          dialog = aqr::window(aqr::column({
                                                                   aqr::label("Sure?"),
                                                                   confirm,
                                                                   aqr::dialog(show_nested, [] { return aqr::window(aqr::label("Nested")).title("AquariTK nested dialog test"); }),
                                                               }))
                                                       .title("AquariTK dialog test");
                                          return *dialog;
                                      }),
                                  }))
                          .title("AquariTK dialogs test")
                          .focused(main_focused)
                          .size(aqr::size{240, 120});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto count_is = [&](std::size_t count) { return update_until(runner, display, [&] { return runner.window_count() == count; }); };
    CHECK(count_is(1));
    CHECK(!runner.blocked(0));

    show_tool.set(true);
    CHECK(count_is(2));
    CHECK(!runner.blocked(0));
    CHECK(!runner.blocked(1));

    show_dialog.set(true);
    CHECK(count_is(3));
    CHECK(runner.blocked(0));
    CHECK(!runner.blocked(1));
    CHECK(!runner.blocked(2));
    CHECK(!aqr::untracked(main_focused));
    // The compositor controls keyboard focus, so check the tree's focus.
    CHECK(aqr::detail::element_access::updates(dialog->root())->focused.lock() == aqr::detail::element_access::node_of(confirm));

    show_nested.set(true);
    CHECK(count_is(4));
    CHECK(runner.blocked(0));
    CHECK(runner.blocked(2));
    CHECK(!runner.blocked(3));

    show_dialog.set(false);
    CHECK(count_is(2));
    CHECK(!runner.blocked(0));
    CHECK(!runner.blocked(1));
    created->reset();
}

TEST_CASE("aqr.window_options", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal maximized = false;
    aqr::signal framed = false;
    aqr::signal actions = aqr::window_actions{.maximize = false, .minimize = false, .fullscreen = false, .window_menu = false};
    aqr::signal current_size = aqr::size{};
    aqr::signal scale = 0.0f;
    std::vector<aqr::size> sizes;
    aqr::effect sized([&] { sizes.push_back(current_size()); });
    const auto icon = aqr::image::from_rgba(2, 1, {255, 0, 0, 255, 0, 0, 255, 128});
    const auto main = aqr::window(aqr::window_drag(aqr::label("Title")))
                          .title("AquariTK window options test")
                          .app_id("org.aqr.test")
                          .icon(icon)
                          .transparent(true)
                          .background(aqr::rgb(0x202020).with_alpha(0.5f))
                          .decorations([=] { return framed(); })
                          .maximized(maximized)
                          .actions(actions)
                          .current_size(current_size)
                          .scale(scale)
                          .size(aqr::size{240, 120});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    CHECK(update_until(runner, display, [&] { return display.dispatch().has_value(); }));
    framed.set(true);
    CHECK(update_until(runner, display, [&] { return display.dispatch().has_value(); }));
    CHECK(update_until(runner, display, [&] { return main.root().describe().contains("title_bar") == !runner.state(0).server_decorated; }));
    CHECK(aqr::untracked(current_size).width > 0);
    CHECK(aqr::untracked(current_size).height > 0);
    CHECK(sizes.size() >= 2);
    CHECK(sizes.back().width == aqr::untracked(current_size).width);
    CHECK(sizes.back().height == aqr::untracked(current_size).height);
    CHECK(aqr::untracked(scale) > 0);
    const auto offered = runner.actions(0);
    CHECK(aqr::untracked(actions) == offered);
    CHECK(aqr::untracked(aqr::detail::element_access::updates(main.root())->offered_actions) == offered);

    // The compositor can refuse to maximize the window.
    maximized.set(true);

    if (update_until(runner, display, [&] { return runner.state(0).maximized; })) {
        CHECK(aqr::untracked(maximized));
        maximized.set(false);
        CHECK(update_until(runner, display, [&] { return !runner.state(0).maximized; }));
    }

    created->reset();
}

struct view_events {
    int attached = 0;
    int detached = 0;
    std::vector<bool> visible;
};

bool has_native_surface(const aqr::native_handles& handles) {
    if (const auto* wayland = std::get_if<aqr::wayland_handles>(&handles)) {
        return wayland->surface != nullptr;
    }

    if (const auto* x11 = std::get_if<aqr::x11_handles>(&handles)) {
        return x11->connection != nullptr && x11->window != 0;
    }

    return std::get<aqr::win32_handles>(handles).window != nullptr;
}

aqr::native_view counted_view(view_events& events, aqr::size size) {
    return aqr::native_view()
        .preferred_size(size)
        .on_attach([&](const aqr::native_handles& handles, aqr::native_view_size) {
            CHECK(has_native_surface(handles));
            ++events.attached;
        })
        .on_detach([&] { ++events.detached; })
        .on_visible([&](bool shown) { events.visible.push_back(shown); });
}

TEST_CASE("aqr.native_views", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    view_events in_window;
    view_events in_popup;
    aqr::signal open = false;
    const auto main = aqr::window(aqr::column({
                                      counted_view(in_window, aqr::size{80, 40}),
                                      aqr::button("Popup").popup(open, counted_view(in_popup, aqr::size{60, 30})),
                                  }))
                          .title("AquariTK native view test")
                          .size(aqr::size{240, 160});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    CHECK(update_until(runner, display, [&] { return in_window.attached == 1; }));
    CHECK(in_window.visible == std::vector{true});

    open.set(true);

    if (update_until(runner, display, [&] { return in_popup.attached == 1 || !aqr::untracked(open); }) && in_popup.attached == 1) {
        CHECK(in_popup.visible == std::vector{true});
        open.set(false);
        CHECK(update_until(runner, display, [&] { return in_popup.detached == 1; }));
    }

    CHECK(in_popup.attached == in_popup.detached);
    CHECK(display.dispatch().has_value());

    created->reset();
    CHECK(in_window.detached == 1);
}

TEST_CASE("aqr.presentation_schedule", "[display]") {
    namespace detail = aqr::detail;
    detail::presentation_schedule schedule;
    schedule.defer(aqr::presentation_result::retry);
    CHECK(schedule.blocked());
    const auto due = detail::next_timer_deadline();
    CHECK(due.has_value());

    if (!due) {
        return;
    }

    detail::run_timers(*due - std::chrono::nanoseconds(1));
    CHECK(schedule.blocked());
    detail::run_timers(*due);
    CHECK(!schedule.blocked());

    schedule.defer(aqr::presentation_result::retry);
    schedule.resume();
    detail::run_timers(detail::timer_now() + std::chrono::seconds(1));
    CHECK(!schedule.blocked());
    CHECK(!detail::next_timer_deadline());

    schedule.defer(aqr::presentation_result::deferred);
    CHECK(schedule.blocked());
    CHECK(!detail::next_timer_deadline());
    detail::run_timers(detail::timer_now() + std::chrono::seconds(1));
    CHECK(schedule.blocked());
    schedule.resume();
    CHECK(!schedule.blocked());

    {
        detail::presentation_schedule closing;
        closing.defer(aqr::presentation_result::retry);
    }

    detail::run_timers(detail::timer_now() + std::chrono::seconds(1));
    CHECK(!detail::next_timer_deadline());
}

TEST_CASE("aqr.dialog_parent_tokens", "[display]") {
    const auto display = test_display();
    class dialogs_backend final : public aqr::detail::file_dialog_backend {
    public:
        std::vector<aqr::native_window_token> parents;

        std::optional<aqr::wait_source> source() const override { return std::nullopt; }
        std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
        void dispatch() override {}

        std::unique_ptr<aqr::detail::file_dialog_request> show(
            aqr::native_window_token parent, aqr::detail::file_dialog_options, std::function<void(aqr::file_dialog_result)>
        ) override {
            parents.push_back(parent);
            return nullptr;
        }
    };

    auto first = aqr::native_window::create(display, {.title = "First dialog parent"});
    auto second = aqr::native_window::create(display, {.title = "Second dialog parent"});
    CHECK(first.has_value());
    CHECK(second.has_value());

    if (!first || !second) {
        return;
    }

    const auto first_token = first->token();
    const auto second_token = second->token();
    std::optional<aqr::native_window> first_owner(std::move(*first));
    CHECK(first_token != second_token);
    const aqr::detail::file_dialog_scope scope([first_token] { return first_token; });
    auto backend = std::make_unique<dialogs_backend>();
    auto& observed = backend->parents;
    aqr::detail::file_dialogs().backend = std::move(backend);
    const auto outer = aqr::open_file({}, [](aqr::file_dialog_result) {});
    {
        const aqr::detail::file_dialog_parent_scope parent([second_token] { return second_token; });
        const auto inner = aqr::open_file({}, [](aqr::file_dialog_result) {});
    }
    const auto restored = aqr::open_file({}, [](aqr::file_dialog_result) {});
    CHECK(observed == std::vector{first_token, second_token, first_token});
    first_owner.reset();
    const auto expired = aqr::open_file({}, [](aqr::file_dialog_result) {});
    CHECK(observed.back() == first_token);
    CHECK(!observed.back().valid());
}

struct fake_accessibility {
    aqr::a11y::tree tree;
    std::vector<aqr::a11y::tree_event> events;
    std::vector<aqr::a11y::action_request> requests;
    aqr::detail::wake_event wake = *aqr::detail::wake_event::create();
    std::size_t updates = 0;
    bool active = true;
    std::unordered_map<aqr::a11y::node_id, aqr::native_window_token> windows;
    std::vector<aqr::native_window_token> detached;

    struct backend : aqr::detail::accessibility_backend {
        std::shared_ptr<fake_accessibility> shared;
        explicit backend(std::shared_ptr<fake_accessibility> state) : shared(std::move(state)) {}
        void attach_window(aqr::a11y::node_id id, aqr::native_window_token window) override {
            CHECK(window.valid());
            CHECK(!shared->windows.contains(id));
            shared->windows.emplace(id, std::move(window));
        }
        void detach_window(aqr::a11y::node_id id) override {
            const auto found = shared->windows.find(id);
            CHECK(found != shared->windows.end());

            if (found != shared->windows.end()) {
                CHECK(found->second.valid());
                shared->detached.push_back(found->second);
                shared->windows.erase(found);
            }
        }
        std::optional<aqr::wait_source> source() const override { return shared->wake.source(); }
        std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
        std::vector<aqr::a11y::action_request> dispatch() override {
            shared->wake.clear();
            return std::exchange(shared->requests, {});
        }
        bool active() const override { return shared->active; }
        void update(aqr::a11y::tree_update changes) override {
            ++shared->updates;
            shared->events = shared->tree.apply(std::move(changes));
        }
    };

    aqr::a11y::node_id find(aqr::a11y::role role, std::string_view name) const {
        if (tree.empty()) {
            return 0;
        }

        std::vector<aqr::a11y::node_id> pending{tree.root()};
        while (!pending.empty()) {
            const auto id = pending.front();
            pending.erase(pending.begin());
            const auto* target = tree.find(id);

            if (target->role == role && target->name == name) {
                return id;
            }

            pending.insert(pending.end(), target->children.begin(), target->children.end());
        }
        return 0;
    }

    void ask(aqr::a11y::node_id target, aqr::a11y::action action) {
        requests.push_back({.target = target, .action = action, .value = 0});
        wake.notify();
    }
};

TEST_CASE("aqr.accessibility", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal show_dialog = false;
    int opened = 0;
    const auto main = aqr::window(aqr::column({
                                      aqr::button("Open").on_click([&] {
                                          ++opened;
                                          show_dialog.set(true);
                                      }),
                                      aqr::label("Main"),
                                      aqr::dialog(show_dialog, [&] {
                                          return aqr::window(aqr::column({aqr::label("Sure?"), aqr::button("OK").on_click([&] { show_dialog.set(false); })}))
                                              .title("Confirm");
                                      }),
                                  }))
                          .title("AquariTK accessibility test")
                          .app_id("org.aqr.test")
                          .size(aqr::size{240, 120});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto fake = std::make_shared<fake_accessibility>();
    fake->active = false;
    runner.serve_accessibility(std::make_unique<fake_accessibility::backend>(fake));
    CHECK(fake->windows.size() == 1);
    CHECK(fake->updates == 0);
    fake->active = true;
    namespace a11y = aqr::a11y;

    CHECK(update_until(runner, display, [&] { return fake->find(a11y::role::label, "Main") != 0; }));
    const auto* application = fake->tree.find(fake->tree.root());
    CHECK((application && application->role == a11y::role::application && application->name == "org.aqr.test"));
    const auto window = fake->find(a11y::role::window, "AquariTK accessibility test");
    CHECK(window != 0);
    CHECK(fake->tree.parent(window) == fake->tree.root());
    CHECK(fake->windows.contains(window));
    const auto* shown = fake->tree.find(window);
    CHECK((shown && shown->bounds.width == 240 && shown->bounds.height == 120));

    const auto sent = fake->updates;
    CHECK(update_until(runner, display, [] { return true; }));
    CHECK(fake->updates == sent);

    fake->ask(fake->find(a11y::role::button, "Open"), a11y::action::click);
    CHECK(runner.wait().has_value());
    CHECK(opened == 1);
    CHECK(update_until(runner, display, [&] { return fake->find(a11y::role::dialog, "Confirm") != 0; }));
    const auto dialog = fake->find(a11y::role::dialog, "Confirm");
    CHECK(fake->windows.size() == 2);
    CHECK(fake->windows.contains(dialog));
    const auto dialog_token = fake->windows.at(dialog);
    CHECK(fake->tree.has_state(dialog, a11y::state::modal));
    CHECK(fake->tree.index_in_parent(dialog) == 1);

    fake->ask(fake->find(a11y::role::button, "Open"), a11y::action::click);
    CHECK(runner.wait().has_value());
    CHECK(opened == 1);

    fake->ask(fake->find(a11y::role::button, "OK"), a11y::action::click);
    CHECK(runner.wait().has_value());
    CHECK(update_until(runner, display, [&] { return fake->find(a11y::role::dialog, "Confirm") == 0; }));
    CHECK(runner.window_count() == 1);
    CHECK(fake->tree.find(dialog) == nullptr);
    CHECK(fake->windows.size() == 1);
    CHECK(!dialog_token.valid());
    CHECK(fake->detached.size() == 1);
    CHECK(fake->detached.front() == dialog_token);
    const auto main_token = fake->windows.at(window);
    created->reset();
    CHECK(fake->windows.empty());
    CHECK(!main_token.valid());
    CHECK(fake->detached.size() == 2);
    CHECK(fake->detached.back() == main_token);
}

TEST_CASE("aqr.accessible_popups", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    int quit = 0;
    const auto main = aqr::window(aqr::column({aqr::menu_button("File", aqr::menu_item("New"), aqr::menu_item("Quit").on_click([&] { ++quit; }))}))
                          .title("AquariTK accessible popups test")
                          .size(aqr::size{240, 120});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();
    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto fake = std::make_shared<fake_accessibility>();
    runner.serve_accessibility(std::make_unique<fake_accessibility::backend>(fake));
    namespace a11y = aqr::a11y;

    CHECK(update_until(runner, display, [&] { return fake->find(a11y::role::button, "File") != 0; }));
    const auto button = fake->find(a11y::role::button, "File");
    CHECK(fake->tree.find(button)->expanded == false);

    fake->ask(button, a11y::action::click);
    CHECK(runner.wait().has_value());

    const auto menu_shown = update_until(runner, display, [&] { return fake->find(a11y::role::menu, "") != 0; });
    update_until(runner, display, [&] {
        return fake->find(a11y::role::menu, "") == 0 || fake->tree.focus() == fake->find(a11y::role::menu_item, "New");
    });

    if (!menu_shown || fake->find(a11y::role::menu, "") == 0) {
        std::println("Skipping accessible popup checks: the compositor didn't keep the popup");
        created->reset();
        return;
    }

    const auto menu = fake->find(a11y::role::menu, "");
    CHECK(fake->tree.parent(menu) == button);
    CHECK(fake->tree.has_state(button, a11y::state::expanded));
    CHECK(fake->tree.focus() == fake->find(a11y::role::menu_item, "New"));

    fake->ask(fake->find(a11y::role::menu_item, "Quit"), a11y::action::click);
    CHECK(runner.wait().has_value());
    CHECK(quit == 1);
    CHECK(update_until(runner, display, [&] { return fake->find(a11y::role::menu, "") == 0; }));
    CHECK(!fake->tree.has_state(button, a11y::state::expanded));
    created->reset();
}

TEST_CASE("aqr.close_requests", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal show_tool = false;
    aqr::signal show_plain = false;
    int asked = 0;
    std::optional<aqr::close_request> pending;
    int tool_closed = 0;
    int plain_closed = 0;
    int main_closed = 0;
    view_events tool_view;
    int detached_when_closed = -1;
    const auto main = aqr::window(aqr::column({
                                      aqr::label("Main"),
                                      aqr::window_when(show_tool, [&] {
                                          return aqr::window(counted_view(tool_view, aqr::size{40, 20}))
                                              .title("AquariTK close tool test")
                                              .size(aqr::size{120, 60})
                                              .on_close_request([](aqr::close_request request) { request.accept(); })
                                              .on_closed([&] {
                                                  ++tool_closed;
                                                  detached_when_closed = tool_view.detached;
                                              });
                                      }),
                                      aqr::window_when(show_plain, [&] {
                                          return aqr::window(aqr::label("Plain"))
                                              .title("AquariTK close plain test")
                                              .size(aqr::size{120, 60})
                                              .on_closed([&] { ++plain_closed; });
                                      }),
                                  }))
                          .title("AquariTK close request test")
                          .size(aqr::size{240, 120})
                          .on_close_request([&](aqr::close_request request) {
                              ++asked;
                              pending = std::move(request);
                          })
                          .on_closed([&] { ++main_closed; });
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto count_is = [&](std::size_t count) { return update_until(runner, display, [&] { return runner.window_count() == count; }); };
    CHECK(count_is(1));

    show_tool.set(true);
    CHECK(update_until(runner, display, [&] { return tool_view.attached == 1; }));
    runner.request_close(1);
    CHECK(count_is(1));
    CHECK(!aqr::untracked(show_tool));
    CHECK(tool_closed == 1);
    CHECK(detached_when_closed == 1);

    show_plain.set(true);
    CHECK(count_is(2));
    runner.request_close(1);
    CHECK(count_is(1));
    CHECK(!aqr::untracked(show_plain));
    CHECK(plain_closed == 1);
    show_plain.set(true);
    CHECK(count_is(2));
    show_plain.set(false);
    CHECK(count_is(1));
    CHECK(plain_closed == 2);

    runner.request_close(0);
    CHECK(asked == 1);
    CHECK(pending.has_value());
    runner.request_close(0);
    CHECK(asked == 1);
    pending.reset();
    CHECK(count_is(1));
    runner.request_close(0);
    CHECK(asked == 2);

    show_plain.set(true);
    CHECK(count_is(2));
    pending->accept();
    CHECK(runner.update() == std::expected<bool, std::string>(false));
    CHECK(main_closed == 0);
    runner.close_all();
    CHECK(plain_closed == 3);
    CHECK(main_closed == 1);
    pending->accept();
    created->reset();
}

TEST_CASE("aqr.layer_composite", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal opacity = 1.0f;
    aqr::signal offset = aqr::point{};
    aqr::signal turned = aqr::transform{};
    int draws = 0;
    const auto main = aqr::window(aqr::layer(aqr::draw(aqr::size{40, 20}, [&draws](aqr::canvas& target, aqr::rect bounds, const aqr::theme&) {
                                      ++draws;
                                      target.fill_rounded_rect(bounds, 0, aqr::rgb(0xff0000));
                                  })).opacity(opacity)
                                      .translate(offset)
                                      .transform(turned))
                          .title("AquariTK layer test")
                          .size(aqr::size{120, 80});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    const auto updates = aqr::detail::element_access::updates(main.root());
    CHECK(update_until(runner, display, [&] { return draws > 0 && !updates->needs_paint; }));

    const int painted = draws;
    opacity.set(0.5f);
    aqr::flush_updates();
    CHECK(updates->needs_composite);
    CHECK(update_until(runner, display, [&] { return !updates->needs_composite; }));
    CHECK(draws == painted);

    offset.set(aqr::point{20, 10});
    aqr::flush_updates();
    CHECK(update_until(runner, display, [&] { return !updates->needs_composite; }));
    CHECK(draws == painted);

    turned.set(aqr::transform{}.rotate(0.4f).scale(1.5f));
    aqr::flush_updates();
    CHECK(update_until(runner, display, [&] { return !updates->needs_composite; }));
    CHECK(draws == painted);

    opacity.set(0);
    aqr::flush_updates();
    CHECK(update_until(runner, display, [&] { return !updates->needs_composite && !updates->needs_paint; }));
    CHECK(draws == painted);

    opacity.set(1);
    aqr::flush_updates();
    CHECK(update_until(runner, display, [&] { return draws > painted; }));
    created->reset();
}

TEST_CASE("aqr.layer_surfaces", "[display]") {
    const auto display = test_display();
    const auto device = test_device();
    aqr::signal show_panel = false;
    aqr::signal panel_size = aqr::size{};
    std::optional<std::string> error;
    int closed = 0;
    const aqr::element request = aqr::layer_surface_when(show_panel, [&] {
        return aqr::layer_surface(aqr::label("Panel"))
            .anchors(aqr::layer_anchors{.top = true, .left = true, .right = true})
            .auto_exclusive_zone()
            .layer_namespace("aqr-test")
            .padding(aqr::insets::uniform(4))
            .current_size(panel_size)
            .on_error([&](const std::string& message) { error = message; })
            .on_closed([&] { ++closed; });
    });
    CHECK(request.describe() == "layer_surface_when");
    const auto main = aqr::window(aqr::column({aqr::label("Main"), request})).title("AquariTK layer surface test").size(aqr::size{200, 100});
    aqr::detail::element_access::mount(main.root(), main.theme());
    aqr::flush_updates();

    auto created = aqr::detail::window_runner::create(main, display, device);
    CHECK(created.has_value());

    if (!created) {
        return;
    }

    auto& runner = **created;
    CHECK(update_until(runner, display, [&] { return runner.window_count() == 1; }));

    show_panel.set(true);
    CHECK(update_until(runner, display, [&] { return runner.window_count() == 2 || error.has_value(); }));

    if (error) {
        CHECK(!aqr::untracked(show_panel));
        CHECK(runner.window_count() == 1);
        CHECK(closed == 0);
        created->reset();
        return;
    }

    const auto shown_size = [&] {
        const aqr::size size = aqr::untracked(panel_size);
        return size.width > 0 && size.height > 0;
    };
    CHECK(update_until(runner, display, shown_size));
    const aqr::size size = aqr::untracked(panel_size);
    CHECK(size.height < 100);
    CHECK(size.width > size.height);

    show_panel.set(false);
    CHECK(update_until(runner, display, [&] { return runner.window_count() == 1; }));
    CHECK(closed == 1);
    created->reset();
}
