#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
#include "widgets_helpers.hpp"

namespace a11y = aqr::a11y;

constexpr aqr::color swatch_color = aqr::rgb(0x123456);
constexpr aqr::color ring_color = aqr::rgb(0xff00ff);

struct swatch_node : aqr::widget_node {
    int presses = 0;
    int focus_changes = 0;
    bool keyboard_focus = false;
    int actions = 0;
    std::string typed;
    aqr::point pressed_at;
    std::vector<aqr::touch_event_type> touches;

    void inspect(aqr::diagnostics& into) const override { into.kind("swatch"); }

    using widget_node::clipboard_mime_types;
    using widget_node::request_clipboard;
    using widget_node::request_clipboard_image;
    using widget_node::set_clipboard;
    using widget_node::set_clipboard_image;

    void show_bottom() {
        const auto area = bounds();
        scroll_to({area.x, area.y + area.height / 2, area.width, area.height / 2});
    }

    void copy() { set_clipboard_text("swatch"); }

    void paste() {
        request_clipboard_text([this](std::string text) { typed += text; });
    }

protected:
    aqr::size natural_size(float) override { return {40, 20}; }

    void paint(aqr::canvas& target) const override {
        target.fill_rounded_rect(content_bounds(), 0, swatch_color);

        if (focus_visible()) {
            paint_focus_ring(target, bounds(), 0);
        }
    }

    bool on_mouse(const aqr::mouse_event& event) override {
        if (event.type == aqr::mouse_event_type::press) {
            ++presses;
            pressed_at = event.position;
            return true;
        }

        return event.type == aqr::mouse_event_type::release;
    }

    aqr::cursor_shape cursor() const override { return aqr::cursor_shape::pointer; }
    bool focusable() const override { return true; }

    bool on_touch(const aqr::touch_event& event) override {
        touches.push_back(event.type);
        return true;
    }

    void on_focus_change(bool) override {
        ++focus_changes;
        invalidate_paint();
    }

    void on_keyboard_focus(bool) override { keyboard_focus = true; }

    bool on_key(const aqr::key_event& event) override {
        if (event.type != aqr::key_event_type::press || event.key != aqr::key::enter) {
            return false;
        }

        typed += '\n';
        return true;
    }

    std::optional<aqr::text_input_state> input_method_state() const override { return aqr::text_input_state{}; }

    bool on_text_input(const aqr::text_input_event& event) override {
        typed += event.commit;
        return true;
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::button;
        into.name = "Swatch";
        into.actions = {a11y::action::click};
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return false;
        }

        ++actions;
        return true;
    }

    std::optional<aqr::element> context_menu_at(std::optional<aqr::point> position) override {
        if (position && position->x < content_bounds().x + content_bounds().width / 2) {
            return aqr::menu(aqr::menu_item("Copy color"));
        }

        return std::nullopt;
    }
};

class swatch : public aqr::widget {
public:
    swatch() : widget(std::make_shared<swatch_node>()) {}

    swatch_node& state() const { return node_as<swatch_node>(); }
};

struct pair_node : aqr::widget_node {
    pair_node(aqr::element first, aqr::element second) : first(std::move(first)), second(std::move(second)) {}

    aqr::element first;
    aqr::element second;
    float first_width = 0;
    float second_width = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("pair").child(first).child(second); }

    void replace_second(aqr::element next) {
        detach_child(second);
        second = std::move(next);
        attach_child(second);
    }

protected:
    void for_each_child(const std::function<void(const aqr::element&)>& visit) const override {
        visit(first);
        visit(second);
    }

    aqr::axis_constraints measure_width(float scale) override {
        first_width = first.measure_width(scale).preferred;
        second_width = second.measure_width(scale).preferred;
        return aqr::content_sized(first_width + second_width);
    }

    aqr::axis_constraints measure_height(float, float scale) override {
        return aqr::content_sized(std::max(first.measure_height(first_width, scale).preferred, second.measure_height(second_width, scale).preferred));
    }

    void arrange(aqr::rect content) override {
        arrange_child(first, {content.x, content.y, first_width, content.height});
        arrange_child(second, {content.x + first_width, content.y, second_width, content.height});
    }
};

class pair : public aqr::widget {
public:
    pair(aqr::element first, aqr::element second) : widget(std::make_shared<pair_node>(std::move(first), std::move(second))) {}

    pair second(aqr::element next) const {
        auto result = *this;
        node_as<pair_node>().replace_second(std::move(next));
        return result;
    }
};

struct widget_node_bar_style {
    std::optional<aqr::color> fill;
    std::optional<float> height;

    bool operator==(const widget_node_bar_style&) const = default;
    static constexpr auto paint_fields() { return std::tuple{&widget_node_bar_style::fill}; }
};

widget_node_bar_style resolve_style(widget_node_bar_style style, const aqr::theme& source) {
    return {.fill = style.fill.value_or(source.colors.accent), .height = style.height.value_or(4)};
}

struct bar_node : aqr::styled_widget_node<widget_node_bar_style> {
    void inspect(aqr::diagnostics& into) const override { into.kind("bar"); }

protected:
    aqr::size natural_size(float) override {
        ++measured;
        return {50, *style().height};
    }

    void paint(aqr::canvas& target) const override { target.fill_rounded_rect(content_bounds(), 0, *style().fill); }

public:
    int measured = 0;
};

class bar : public aqr::styled_widget<bar, widget_node_bar_style> {
public:
    explicit bar(std::shared_ptr<bar_node> node = std::make_shared<bar_node>()) : styled_widget(std::move(node)) {}
};

struct widget_node_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit widget_node_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }

    std::shared_ptr<aqr::detail::update_state> updates() const { return aqr::detail::element_access::updates(shown.root()); }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}) {
        return aqr::detail::dispatch_key(shown.content(), {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
    }

    void mouse_event(aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button = aqr::mouse_button::none) {
        mouse.dispatch(shown.content(), {.type = type, .position = position, .button = button});
    }
};

void widget_node_mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button, aqr::key_modifiers held) {
    input.dispatch(root, {.type = type, .position = position, .button = button, .modifiers = held});
}

aqr::point widget_node_center(const aqr::element& value) {
    const auto bounds = node_of(value)->bounds();
    return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
}

std::size_t widget_node_count_color(const aqr::canvas& frame, aqr::color expected) {
    return static_cast<std::size_t>(std::ranges::count_if(frame.instances(), [&](const auto& instance) {
        return instance.color[0] == expected.r && instance.color[1] == expected.g && instance.color[2] == expected.b;
    }));
}

TEST_CASE("widget_node.layout_and_paint") {
    const auto leaf = swatch().padding(aqr::insets{5, 5, 5, 5});
    CHECK(leaf.describe() == "swatch");
    CHECK(leaf.measure(1).width == 50);
    CHECK(leaf.measure(1).height == 30);

    widget_node_fixture app{aqr::column(leaf)};
    const auto bounds = node_of(leaf)->bounds();
    CHECK(bounds.width == 400);
    CHECK(bounds.height == 30);
    CHECK(widget_node_count_color(app.paint(), swatch_color) == 1);
}

TEST_CASE("widget_node.mouse") {
    const auto leaf = swatch();
    widget_node_fixture app{aqr::column(leaf)};
    app.mouse_event(aqr::mouse_event_type::move, widget_node_center(leaf));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::pointer);
    app.mouse_event(aqr::mouse_event_type::press, widget_node_center(leaf), aqr::mouse_button::left);
    CHECK(leaf.state().presses == 1);
    CHECK(leaf.state().pressed_at.x == widget_node_center(leaf).x);
    CHECK(leaf.state().focus_changes == 1);
    CHECK(widget_node_count_color(app.paint(), ring_color) == 0);
    app.mouse_event(aqr::mouse_event_type::release, widget_node_center(leaf), aqr::mouse_button::left);

    aqr::detail::touch_dispatcher touch([&](const aqr::mouse_event& event) { app.mouse.dispatch(app.shown.content(), event); });
    touch.dispatch(app.shown.content(), aqr::touch_event{.type = aqr::touch_event_type::down, .id = 4, .position = widget_node_center(leaf)});
    touch.dispatch(app.shown.content(), aqr::touch_event{.type = aqr::touch_event_type::move, .id = 4, .position = {0, 0}});
    touch.dispatch(app.shown.content(), aqr::touch_event{.type = aqr::touch_event_type::up, .id = 4, .position = {0, 0}});
    CHECK(leaf.state().touches == std::vector{aqr::touch_event_type::down, aqr::touch_event_type::move, aqr::touch_event_type::up});
    CHECK(leaf.state().presses == 1);
}

TEST_CASE("widget_node.keyboard_and_text") {
    const auto leaf = swatch();
    auto theme = aqr::default_theme();
    theme.colors.accent = ring_color;
    widget_node_fixture app{aqr::themed(theme, aqr::column(aqr::button("Before"), leaf))};
    app.key(aqr::key::tab);
    CHECK(leaf.state().focus_changes == 0);
    app.key(aqr::key::tab);
    CHECK(leaf.state().focus_changes == 1);
    CHECK(leaf.state().keyboard_focus);
    CHECK(widget_node_count_color(app.paint(), ring_color) > 0);

    CHECK(app.key(aqr::key::enter));
    CHECK(!app.key(aqr::key::a));
    CHECK(aqr::detail::input_method_state(app.shown.content()).has_value());
    CHECK(aqr::detail::dispatch_text_input(app.shown.content(), {.commit = "hi"}));
    CHECK(leaf.state().typed == "\nhi");

    leaf.disabled(true);
    aqr::flush_updates();
    CHECK(leaf.state().focus_changes == 2);
}

TEST_CASE("widget_node.children") {
    const auto first = swatch();
    const auto second = swatch();
    const auto both = pair(first, second);
    CHECK(both.describe() == "pair[swatch, swatch]");

    widget_node_fixture app{aqr::column(both)};
    CHECK(node_of(both)->bounds().height == 20);
    CHECK(node_of(first)->bounds().width == 40);
    CHECK(node_of(second)->bounds().x == 40);

    app.mouse_event(aqr::mouse_event_type::press, widget_node_center(second), aqr::mouse_button::left);
    CHECK(second.state().presses == 1);
    CHECK(first.state().presses == 0);
    app.mouse_event(aqr::mouse_event_type::release, widget_node_center(second), aqr::mouse_button::left);

    app.key(aqr::key::tab);
    CHECK(first.state().focus_changes == 1);

    const auto button = aqr::button("Go");
    both.second(button);
    app.paint();
    CHECK(both.describe() == "pair[swatch, button(\"Go\")]");
    CHECK(node_of(button)->mounted_in(*app.updates()));
    CHECK(!node_of(second)->mounted_in(*app.updates()));
    CHECK(node_of(button)->bounds().x == 40);
}

TEST_CASE("widget_node.style") {
    const auto state = std::make_shared<bar_node>();
    const auto line = bar(state);
    widget_node_fixture app{aqr::column(line)};
    CHECK(node_of(line)->bounds().height == 4);
    CHECK(widget_node_count_color(app.paint(), aqr::default_theme().colors.accent) == 1);

    line.style(widget_node_bar_style{.fill = aqr::rgb(0x00ff00), .height = 8});
    const auto frame = app.paint();
    CHECK(node_of(line)->bounds().height == 8);
    CHECK(widget_node_count_color(frame, aqr::rgb(0x00ff00)) == 1);

    const int measured = state->measured;
    line.style(widget_node_bar_style{.fill = aqr::rgb(0x0000ff), .height = 8});
    CHECK(widget_node_count_color(app.paint(), aqr::rgb(0x0000ff)) == 1);
    CHECK(state->measured == measured);

    line.style(widget_node_bar_style{.fill = aqr::rgb(0x0000ff), .height = 6});
    app.paint();
    CHECK(state->measured > measured);
    CHECK(node_of(line)->bounds().height == 6);
}

TEST_CASE("widget_node.accessibility") {
    const auto leaf = swatch();
    widget_node_fixture app{aqr::column(leaf)};
    a11y::tree_update update{.nodes = {}, .root = 1, .focus = {}};
    aqr::detail::accessibility_targets targets;
    const auto children = aqr::detail::collect_accessibility(app.shown.root(), update, targets);
    const auto found = std::ranges::find_if(update.nodes, [](const auto& entry) { return entry.second.role == a11y::role::button && entry.second.name == "Swatch"; });
    CHECK(found != update.nodes.end());

    if (found != update.nodes.end()) {
        CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = found->first, .action = a11y::action::click, .value = 0}));
        CHECK(leaf.state().actions == 1);
    }
}

// The host used to stop at the node's answer and skip the activation callback.
TEST_CASE("widget_node.accessibility_activate") {
    int activations = 0;
    const auto both = pair(swatch(), swatch()).accessible_role(a11y::role::button).accessible_name("Pair").on_activate([&] { ++activations; });
    widget_node_fixture app{aqr::column(both)};
    a11y::tree_update update{.nodes = {}, .root = 1, .focus = {}};
    aqr::detail::accessibility_targets targets;
    static_cast<void>(aqr::detail::collect_accessibility(app.shown.root(), update, targets));
    const auto found = std::ranges::find_if(update.nodes, [](const auto& entry) { return entry.second.name == "Pair"; });
    REQUIRE(found != update.nodes.end());
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = found->first, .action = a11y::action::click, .value = 0}));
    CHECK(activations == 1);
}

TEST_CASE("widget_node.context_menu") {
    const auto leaf = swatch().context_menu(aqr::menu(aqr::menu_item("Own")));
    widget_node_fixture app{aqr::column(leaf)};
    const auto bounds = node_of(leaf)->bounds();
    const auto left = node_of(leaf)->context_menu_at(aqr::point{bounds.x + 1, bounds.y + 1});
    CHECK((left && left->content.describe().contains("Copy color")));
    const auto right = node_of(leaf)->context_menu_at(aqr::point{bounds.x + bounds.width - 1, bounds.y + 1});
    CHECK((right && right->content.describe().contains("Own")));
}

TEST_CASE("widget_node.clipboard") {
    std::string clipboard;
    std::vector<std::function<void(std::string)>> requests;
    auto leaf = std::optional(swatch());
    widget_node_fixture app{aqr::column(*leaf)};
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
        .request_clipboard_text = [&](std::function<void(std::string)> on_text) { requests.push_back(std::move(on_text)); },
        .set_primary_selection_text = {},
        .request_primary_selection_text = {},
        .begin_move = {},
        .show_window_menu = {},
        .minimize = {},
        .toggle_maximized = {},
        .close = {},
        .create_child_surface = {},
    });

    leaf->state().copy();
    CHECK(clipboard == "swatch");
    leaf->state().paste();
    CHECK(requests.size() == 1);
    requests.back()("pasted");
    CHECK(leaf->state().typed == "pasted");

    leaf->state().paste();
    app.shown.content(aqr::column());
    leaf.reset();
    app.paint();
    requests.back()("late");
}

struct fake_clipboard {
    std::vector<aqr::clipboard_format> formats;
    std::shared_ptr<aqr::detail::window_services> services = std::make_shared<aqr::detail::window_services>();

    fake_clipboard() {
        services->set_clipboard = [this](std::vector<aqr::clipboard_format> copied) { formats = std::move(copied); };
        services->clipboard_mime_types = [this] {
            return formats | std::views::transform(&aqr::clipboard_format::mime_type) | std::ranges::to<std::vector>();
        };
        services->request_clipboard = [this](std::string type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
            const auto found = std::ranges::find(formats, type, &aqr::clipboard_format::mime_type);
            on_data(found != formats.end() ? std::optional(found->data()) : std::nullopt);
        };
    }
};

std::vector<std::byte> bytes_of(std::string_view text) {
    const auto view = std::as_bytes(std::span(text));
    return {view.begin(), view.end()};
}

bool wait_for(const bool& done, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
    const auto until = std::chrono::steady_clock::now() + limit;

    while (!done && std::chrono::steady_clock::now() < until) {
        aqr::detail::run_posted();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return done;
}

TEST_CASE("widget_node.clipboard_formats") {
    fake_clipboard clipboard;
    auto leaf = std::optional(swatch());
    widget_node_fixture app{aqr::column(*leaf)};
    app.updates()->services = clipboard.services;
    auto& node = leaf->state();

    int produced = 0;
    node.set_clipboard({
        {.mime_type = "application/x-memory", .data = [&] { ++produced; return bytes_of("\x01\x02"); }},
        {.mime_type = std::string(aqr::text_mime_type), .data = [] { return bytes_of("01 02"); }},
    });
    CHECK(produced == 0);
    CHECK((node.clipboard_mime_types() == std::vector<std::string>{"application/x-memory", "text/plain;charset=utf-8"}));

    std::optional<aqr::clipboard_result<std::vector<std::byte>>> received;
    node.request_clipboard("application/x-memory", [&](aqr::clipboard_result<std::vector<std::byte>> bytes) { received = std::move(bytes); });
    CHECK((produced == 1 && received && *received && **received == bytes_of("\x01\x02")));
    node.request_clipboard("image/png", [&](aqr::clipboard_result<std::vector<std::byte>> bytes) { received = std::move(bytes); });
    CHECK((received && !*received && received->error() == aqr::clipboard_error::not_offered));

    std::optional<aqr::clipboard_result<aqr::image>> pasted;
    node.request_clipboard_image([&](aqr::clipboard_result<aqr::image> image) { pasted = std::move(image); });
    CHECK((pasted && !*pasted && pasted->error() == aqr::clipboard_error::not_offered));
    CHECK_ABORTS(node.set_clipboard({{.mime_type = "", .data = [] { return std::vector<std::byte>(); }}}));
    CHECK_ABORTS(node.request_clipboard("text/plain", {}));

    swatch_node alone;
    alone.request_clipboard("text/plain", [&](aqr::clipboard_result<std::vector<std::byte>> bytes) { received = std::move(bytes); });
    CHECK((received && !*received && received->error() == aqr::clipboard_error::unavailable));
}

TEST_CASE("widget_node.clipboard_images") {
    if (!std::ranges::contains(aqr::decodable_mime_types(), "image/png")) {
        return;
    }

    fake_clipboard clipboard;
    auto leaf = std::optional(swatch());
    widget_node_fixture app{aqr::column(*leaf)};
    app.updates()->services = clipboard.services;
    auto& node = leaf->state();

    node.set_clipboard_image(aqr::image::from_rgba(2, 1, {255, 0, 0, 255, 0, 0, 255, 128}));
    CHECK(clipboard.formats.size() == 1);
    CHECK(clipboard.formats[0].mime_type == "image/png");
    CHECK((!clipboard.formats.empty() && clipboard.formats[0].data() == clipboard.formats[0].data()));

    bool done = false;
    std::optional<aqr::clipboard_result<aqr::image>> pasted;
    node.request_clipboard_image([&](aqr::clipboard_result<aqr::image> image) {
        pasted = std::move(image);
        done = true;
    });
    CHECK((wait_for(done) && pasted && *pasted && (*pasted)->width() == 2));

    if (pasted && *pasted) {
        const auto rgba = (*pasted)->rgba();
        CHECK(rgba[4] == 0);
        CHECK(rgba[6] == 128);
        CHECK(rgba[7] == 128);
    }

    clipboard.formats = {{.mime_type = "image/png", .data = [] { return bytes_of("not a png"); }}};
    done = false;
    node.request_clipboard_image([&](aqr::clipboard_result<aqr::image> image) {
        pasted = std::move(image);
        done = true;
    });
    CHECK((wait_for(done) && pasted && !*pasted && pasted->error() == aqr::clipboard_error::undecodable));

    clipboard.formats.clear();
    node.set_clipboard_image(aqr::image::from_rgba(1, 1, {1, 2, 3, 255}));
    done = false;
    node.request_clipboard_image([&](aqr::clipboard_result<aqr::image>) { done = true; });
    app.shown.content(aqr::column());
    leaf.reset();
    app.paint();
    CHECK(!wait_for(done, std::chrono::milliseconds(200)));
}

TEST_CASE("widget_node.clipboard_functions") {
    fake_clipboard input;
    fake_clipboard main;
    std::optional<aqr::clipboard_result<std::vector<std::byte>>> received;
    const auto receive = [&](aqr::clipboard_result<std::vector<std::byte>> bytes) { received = std::move(bytes); };

    aqr::request_clipboard("text/plain", receive);
    CHECK((received && !*received && received->error() == aqr::clipboard_error::unavailable));
    CHECK(aqr::clipboard_mime_types().empty());
    CHECK(!aqr::clipboard_has_image());

    aqr::detail::main_window_services() = main.services;
    aqr::set_clipboard({{.mime_type = "text/uri-list", .data = [] { return bytes_of("file:///a"); }}});
    CHECK(main.formats.size() == 1);

    {
        const aqr::detail::input_window_scope scope(input.services);
        aqr::set_clipboard({{.mime_type = "text/html", .data = [] { return bytes_of("<b>a</b>"); }}});
        aqr::request_clipboard("text/html", receive);
    }

    CHECK(input.formats.size() == 1);
    CHECK(main.formats[0].mime_type == "text/uri-list");
    CHECK((received && *received && **received == bytes_of("<b>a</b>")));

    if (std::ranges::contains(aqr::decodable_mime_types(), "image/png")) {
        aqr::set_clipboard_image(aqr::image::from_rgba(1, 1, {1, 2, 3, 255}));
        CHECK(aqr::clipboard_has_image());
    }

    aqr::detail::main_window_services().reset();

    const auto text = aqr::text_clipboard_format("plain");
    CHECK(text.mime_type == aqr::text_mime_type);
    CHECK(text.data() == bytes_of("plain"));
    CHECK_ABORTS(std::ignore = aqr::png_clipboard_format({}));
}

TEST_CASE("widget_node.scroll_to") {
    const auto leaf = swatch().height(200.0f);
    const auto view = aqr::scroll_view(aqr::column(aqr::draw(aqr::size{10, 300}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {}), leaf)).size(aqr::size{100, 100});
    widget_node_fixture app{aqr::column(view)};
    CHECK(view.offset() == 0);
    leaf.state().show_bottom();
    app.paint();
    CHECK(view.offset() == 400);
}

TEST_CASE("widget_node.detached_node") {
    swatch_node alone;
    alone.copy();
    alone.show_bottom();
    CHECK(alone.describe() == "swatch");
}

struct rows_node : aqr::widget_node {
    std::size_t count;
    aqr::item_selection selection{*this, aqr::selection_mode::multiple};
    std::vector<a11y::node_id> row_ids;
    int shortcuts = 0;
    int mounted_runs = 0;

    explicit rows_node(std::size_t count) : count(count) {
        selection.set_count(count);

        for (std::size_t row = 0; row < count; ++row) {
            row_ids.push_back(a11y::new_node_id());
        }

        add_effect([this] { ++mounted_runs; });
    }

    void inspect(aqr::diagnostics& into) const override { into.kind("rows").add("count", count); }

    std::size_t row_at(aqr::point position) const {
        const auto area = content_bounds();
        return std::min(static_cast<std::size_t>(std::max(position.y - area.y, 0.0f) / 10), count - 1);
    }

protected:
    aqr::size natural_size(float) override { return {100, 10.0f * static_cast<float>(count)}; }

    void paint(aqr::canvas& target) const override {
        const auto area = content_bounds();

        for (std::size_t row = 0; row < count; ++row) {
            if (selection.is_selected(row)) {
                target.fill_rounded_rect({area.x, area.y + 10.0f * static_cast<float>(row), area.width, 10}, 0, swatch_color);
            }
        }
    }

    bool focusable() const override { return true; }

    bool on_mouse(const aqr::mouse_event& event) override {
        if (event.type != aqr::mouse_event_type::press || event.button != aqr::mouse_button::left) {
            return false;
        }

        selection.select(row_at(event.position), event.modifiers);
        return true;
    }

    bool on_key(const aqr::key_event& event) override { return selection.on_key(event, 3); }

    bool on_shortcut(const aqr::key_event& event) override {
        if (event.type != aqr::key_event_type::press || event.key != aqr::key::f5) {
            return false;
        }

        ++shortcuts;
        return true;
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::list;
        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        for (std::size_t row = 0; row < count; ++row) {
            a11y::node item;
            item.role = a11y::role::list_item;
            item.name = std::format("Row {}", row);
            item.selected = selection.is_selected(row);
            item.position = row + 1;
            item.set_size = count;
            into.children.push_back(row_ids[row]);
            parts.emplace_back(row_ids[row], std::move(item));
        }
    }

    std::optional<a11y::node_id> accessibility_focus() const override {
        return selection.current() ? std::optional(row_ids[*selection.current()]) : std::nullopt;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action == a11y::action::click) {
            const auto found = std::ranges::find(row_ids, request.target);

            if (found == row_ids.end()) {
                return false;
            }

            selection.select(static_cast<std::size_t>(found - row_ids.begin()));
            return true;
        }

        return selection.accessibility_action(request);
    }
};

class widget_node_rows : public aqr::widget {
public:
    explicit widget_node_rows(std::size_t count) : widget(std::make_shared<rows_node>(count)) {}

    rows_node& state() const { return node_as<rows_node>(); }
};

struct log_node : aqr::widget_node {
    std::vector<std::string> lines;
    aqr::text_selection selection{*this, {
                                             .line_count = [this] { return lines.size(); },
                                             .line_text = [this](std::size_t line) { return lines[line]; },
                                             .location_at = [this](aqr::point position) { return location_at(position); },
                                             .caret_bounds = [this](aqr::text_location location) { return caret_bounds(location); },
                                         }};

    explicit log_node(std::vector<std::string> lines) : lines(std::move(lines)) {}

    void inspect(aqr::diagnostics& into) const override { into.kind("log"); }

    aqr::text_location location_at(aqr::point position) const {
        const auto area = content_bounds();
        const auto line = static_cast<std::size_t>(std::max(position.y - area.y, 0.0f) / 20);
        const auto offset = static_cast<std::size_t>(std::max(position.x - area.x + 5, 0.0f) / 10);
        return {std::min(line, lines.size() - 1), offset};
    }

    aqr::rect caret_bounds(aqr::text_location location) const {
        const auto area = content_bounds();
        return {area.x + 10.0f * static_cast<float>(location.offset), area.y + 20.0f * static_cast<float>(location.line), 1, 20};
    }

    aqr::point point_of(aqr::text_location location) const {
        const auto caret = caret_bounds(location);
        return {caret.x, caret.y + 10};
    }

protected:
    aqr::size natural_size(float) override { return {200, 20.0f * static_cast<float>(lines.size())}; }
    bool focusable() const override { return true; }
    bool on_mouse(const aqr::mouse_event& event) override { return selection.on_mouse(event); }
    bool on_key(const aqr::key_event& event) override { return selection.on_key(event); }
    aqr::cursor_shape cursor() const override { return aqr::cursor_shape::text; }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::text_box;
        into.read_only = true;
        into.text = selection.accessibility_text();
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override { return selection.accessibility_action(request); }
};

class log_view : public aqr::widget {
public:
    explicit log_view(std::vector<std::string> lines) : widget(std::make_shared<log_node>(std::move(lines))) {}

    log_node& state() const { return node_as<log_node>(); }
};

std::vector<std::size_t> widget_node_selected(const widget_node_rows& list) {
    return aqr::untracked(list.state().selection.selected());
}

TEST_CASE("widget_node.item_selection") {
    const auto list = widget_node_rows(10);
    widget_node_fixture app{aqr::column(list)};
    CHECK(list.state().mounted_runs == 1);
    const auto area = node_of(list)->bounds();
    const auto row = [&](std::size_t index) { return aqr::point{area.x + 5, area.y + 10.0f * static_cast<float>(index) + 5}; };

    app.mouse_event(aqr::mouse_event_type::press, row(2), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::release, row(2), aqr::mouse_button::left);
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{2});
    CHECK(widget_node_count_color(app.paint(), swatch_color) == 1);

    widget_node_mouse(app.mouse, app.shown.content(), aqr::mouse_event_type::press, row(5), aqr::mouse_button::left, {.shift = true});
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{2, 3, 4, 5});
    widget_node_mouse(app.mouse, app.shown.content(), aqr::mouse_event_type::press, row(3), aqr::mouse_button::left, {.control = true});
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{2, 4, 5});
    CHECK(list.state().selection.current() == 3uz);

    CHECK(app.key(aqr::key::down));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{4});
    CHECK(app.key(aqr::key::down, {.shift = true}));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{4, 5});
    CHECK(app.key(aqr::key::page_down, {.control = true}));
    CHECK(list.state().selection.current() == 8uz);
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{4, 5});
    CHECK(app.key(aqr::key::space, {.control = true}));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{4, 5, 8});
    CHECK(app.key(aqr::key::end));
    CHECK(!app.key(aqr::key::down));
    CHECK(app.key(aqr::key::a, {.control = true}));
    CHECK(widget_node_selected(list).size() == 10);
    CHECK(app.key(aqr::key::home));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{0});

    list.state().selection.select(9);
    list.state().selection.set_count(5);
    CHECK(widget_node_selected(list).empty());
    CHECK(list.state().selection.current() == 4uz);

    app.paint();
    list.state().selection.selected().set({1, 3});
    aqr::flush_updates();
    CHECK(app.updates()->needs_paint);
    CHECK(widget_node_count_color(app.paint(), swatch_color) == 2);
}

struct toolbar_node : aqr::widget_node {
    void inspect(aqr::diagnostics& into) const override { into.kind("toolbar"); }

protected:
    aqr::size natural_size(float) override { return {50, 10}; }
    bool keeps_focus_on_press() const override { return true; }
};

TEST_CASE("widget_node.shortcuts_and_keeping_focus") {
    const auto button = aqr::button("Go");
    const auto list = widget_node_rows(3);
    const auto toolbar = aqr::widget(std::make_shared<toolbar_node>());
    widget_node_fixture app{aqr::column(button, list, toolbar)};
    app.key(aqr::key::tab);
    CHECK(node_of(button)->has_focus());
    CHECK(app.key(aqr::key::f5));
    CHECK(list.state().shortcuts == 1);

    app.mouse_event(aqr::mouse_event_type::press, widget_node_center(toolbar), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::release, widget_node_center(toolbar), aqr::mouse_button::left);
    CHECK(node_of(button)->has_focus());
}

TEST_CASE("widget_node.accessibility_parts") {
    const auto list = widget_node_rows(3);
    widget_node_fixture app{aqr::column(list)};
    list.state().selection.select(1);
    a11y::tree_update update{.nodes = {}, .root = 1, .focus = {}};
    aqr::detail::accessibility_targets targets;
    aqr::detail::collect_accessibility(app.shown.root(), update, targets);
    const auto& ids = list.state().row_ids;
    const auto find = [&](a11y::node_id id) { return std::ranges::find(update.nodes, id, [](const auto& entry) { return entry.first; }); };
    const auto second = find(ids[1]);
    CHECK(second != update.nodes.end());
    CHECK(second->second.name == "Row 1");
    CHECK(second->second.selected == true);
    const auto owner = std::ranges::find_if(update.nodes, [](const auto& entry) { return entry.second.role == a11y::role::list; });
    CHECK(owner != update.nodes.end());
    CHECK(owner->second.children.size() == 3);

    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = ids[2], .action = a11y::action::click, .value = 0}));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{2});
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = owner->first, .action = a11y::action::select_item, .value = 0, .anchor = 0}));
    CHECK(widget_node_selected(list) == std::vector<std::size_t>{0, 2});

    app.key(aqr::key::tab);
    a11y::tree_update focused{.nodes = {}, .root = 1, .focus = {}};
    aqr::detail::collect_accessibility(app.shown.root(), focused, targets);
    CHECK(focused.focus == ids[0]);
}

TEST_CASE("widget_node.text_selection") {
    const auto log = log_view({"alpha beta", "gamma", "delta epsilon"});
    std::string clipboard;
    std::string primary;
    widget_node_fixture app{aqr::column(log)};
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
        .request_clipboard_text = {},
        .set_primary_selection_text = [&](std::string value) { primary = std::move(value); },
        .request_primary_selection_text = {},
        .begin_move = {},
        .show_window_menu = {},
        .minimize = {},
        .toggle_maximized = {},
        .close = {},
        .create_child_surface = {},
    });
    auto& state = log.state();

    app.mouse_event(aqr::mouse_event_type::press, state.point_of({0, 6}), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::move, state.point_of({1, 3}));
    app.mouse_event(aqr::mouse_event_type::release, state.point_of({1, 3}), aqr::mouse_button::left);
    CHECK(state.selection.text() == "beta\ngam");
    CHECK(primary == "beta\ngam");
    const auto first = state.selection.line_range(0);
    CHECK((first && first->start == 6 && first->end == 10 && first->through_end));
    const auto second = state.selection.line_range(1);
    CHECK((second && second->start == 0 && second->end == 3 && !second->through_end));
    CHECK(!state.selection.line_range(2));

    CHECK(app.key(aqr::key::c, {.control = true}));
    CHECK(clipboard == "beta\ngam");

    CHECK(app.key(aqr::key::right, {.shift = true}));
    CHECK(state.selection.text() == "beta\ngamm");
    CHECK(app.key(aqr::key::down, {.shift = true}));
    CHECK(state.selection.caret() == aqr::text_location{2, 4});
    CHECK(app.key(aqr::key::end, {.shift = true}));
    CHECK(state.selection.text() == "beta\ngamma\ndelta epsilon");
    CHECK(app.key(aqr::key::left));
    CHECK((state.selection.empty() && state.selection.caret() == aqr::text_location{0, 6}));
    CHECK(app.key(aqr::key::left, {.control = true}));
    CHECK(state.selection.caret() == aqr::text_location{0, 0});
    CHECK(app.key(aqr::key::left));
    CHECK(state.selection.caret() == aqr::text_location{0, 0});

    app.mouse_event(aqr::mouse_event_type::press, state.point_of({2, 8}), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::release, state.point_of({2, 8}), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::press, state.point_of({2, 8}), aqr::mouse_button::left);
    CHECK(state.selection.text() == "epsilon");
    app.mouse_event(aqr::mouse_event_type::release, state.point_of({2, 8}), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::press, state.point_of({2, 8}), aqr::mouse_button::left);
    app.mouse_event(aqr::mouse_event_type::release, state.point_of({2, 8}), aqr::mouse_button::left);
    CHECK(state.selection.text() == "delta epsilon");

    CHECK(app.key(aqr::key::a, {.control = true}));
    CHECK(state.selection.text() == "alpha beta\ngamma\ndelta epsilon");

    const auto text = state.selection.accessibility_text();
    CHECK(text.value == "alpha beta\ngamma\ndelta epsilon");
    CHECK(text.lines.size() == 3);
    CHECK(text.lines[1].start == 11);
    CHECK(text.lines[1].carets.size() == 6);
    CHECK(text.selection_start == 0);
    CHECK(text.selection_end == text.value.size());
    a11y::tree_update update{.nodes = {}, .root = 1, .focus = {}};
    aqr::detail::accessibility_targets targets;
    aqr::detail::collect_accessibility(app.shown.root(), update, targets);
    const auto box = std::ranges::find_if(update.nodes, [](const auto& entry) { return entry.second.role == a11y::role::text_box; });
    CHECK(box != update.nodes.end());

    if (box != update.nodes.end()) {
        CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = box->first, .action = a11y::action::set_selection, .value = 0, .anchor = 12, .caret = 15}));
        CHECK(state.selection.text() == "amm");
        CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), targets, {.target = box->first, .action = a11y::action::copy_text, .value = 0, .anchor = 17, .caret = 22}));
        CHECK(clipboard == "delta");
    }
}

TEST_CASE("widget_node.theme_and_text") {
    struct probe_node : aqr::widget_node {
        void inspect(aqr::diagnostics& into) const override { into.kind("probe"); }

        aqr::color accent() const { return theme().colors.accent; }
        float width(std::string_view text) const { return shape_text({}, text, 1).width; }
    };

    auto theme = aqr::default_theme();
    auto inactive = theme.colors;
    inactive.accent = aqr::rgb(0x00ff00);
    theme.inactive_colors = inactive;
    auto node = std::make_shared<probe_node>();
    const auto probe = aqr::widget(node);
    widget_node_fixture app{aqr::themed(theme, aqr::column(probe))};
    CHECK(node->accent() == theme.colors.accent);
    aqr::detail::set_window_active(app.shown.content(), false);
    CHECK(node->accent() == aqr::rgb(0x00ff00));
    CHECK(node->width("wide text") > node->width("w"));
}

struct lifecycle_widget_node : aqr::widget_node {
    explicit lifecycle_widget_node(aqr::signal<int> source) {
        value.bind(*this, [source] { return source(); });
        add_effect([this] { weekdays.push_back(aqr::current_locale().first_weekday); });
    }

    int mounts = 0;
    int unmounts = 0;
    std::size_t effect_runs_at_mount = 0;
    std::vector<std::chrono::weekday> weekdays;
    aqr::node_property<int, aqr::invalidation::paint> value;

    void inspect(aqr::diagnostics& into) const override { into.kind("lifecycle"); }

protected:
    void on_mount() override {
        effect_runs_at_mount = weekdays.size();
        ++mounts;
    }
    void on_unmount() override { ++unmounts; }
};

TEST_CASE("widget_node.lifecycle_and_locale") {
    const aqr::signal<int> source(1);
    const auto probe = std::make_shared<lifecycle_widget_node>(source);
    std::vector<int> observed_mounts;
    const auto content = aqr::widget(probe).with_effect([&] { observed_mounts.push_back(probe->mounts); });
    const scoped_locale locale(aqr::locale{.first_weekday = std::chrono::Sunday});

    CHECK(*probe->value == 1);
    CHECK(observed_mounts.empty());
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(observed_mounts == std::vector{1});
    aqr::flush_updates();
    CHECK(probe->mounts == 1);
    CHECK(probe->effect_runs_at_mount == 1);
    CHECK(probe->weekdays.back() == std::chrono::Sunday);

    aqr::set_locale(aqr::locale{.first_weekday = std::chrono::Saturday});
    source.set(2);
    aqr::flush_updates();
    CHECK(probe->weekdays.back() == std::chrono::Saturday);
    CHECK(*probe->value == 2);

    aqr::detail::element_access::unmount(content);
    CHECK(probe->unmounts == 1);
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(probe->mounts == 2);
    CHECK(observed_mounts == std::vector{1, 2});
    aqr::detail::element_access::unmount(content);
    CHECK(probe->unmounts == 2);
}

TEST_CASE("widget_node.element_baseline") {
    const aqr::element text = aqr::label("Baseline").margin(aqr::insets{.top = 10});
    aqr::detail::element_access::mount(text, aqr::signal<aqr::theme>(aqr::default_theme()));
    const auto size = text.measure(1);
    const auto baseline = text.baseline(size);

    REQUIRE(baseline.has_value());
    CHECK(*baseline > 10);
    CHECK(*baseline < size.height);
    CHECK_FALSE(aqr::element().baseline(size).has_value());
    aqr::detail::element_access::unmount(text);
}

struct popup_widget_node : aqr::widget_node {
    explicit popup_widget_node(aqr::signal<bool> open) {
        set_popup({.open = std::move(open), .content = aqr::label("Pending"), .side = aqr::popup_side::end, .click = aqr::outside_click::passes});
    }

    using widget_node::set_popup;

    void inspect(aqr::diagnostics& into) const override { into.kind("popup"); }
};

TEST_CASE("widget_node.popup_and_node_lookup") {
    const aqr::signal<bool> open = false;
    const auto owner = std::make_shared<popup_widget_node>(open);
    const aqr::element content = aqr::widget(owner);
    const auto& pending = aqr::detail::element_access::node_of(content)->popup();
    REQUIRE(pending);
    CHECK(pending->side == aqr::popup_side::end);
    CHECK(pending->click == aqr::outside_click::passes);
    CHECK(pending->content.describe().contains("Pending"));

    owner->set_popup({.open = open, .content = aqr::label("Placed"), .show_focus = [] { return true; }, .placement = [] { return aqr::popup_placement{.anchor = {1, 2, 3, 4}, .offset = {5, 6}}; }});
    const auto& replaced = aqr::detail::element_access::node_of(content)->popup();
    REQUIRE(replaced);
    CHECK(replaced->content.describe().contains("Placed"));
    CHECK(replaced->show_focus());
    CHECK(replaced->placement().offset.y == 6);

    CHECK(content.widget_node_as<popup_widget_node>() == owner.get());
    CHECK(content.widget_node_as<lifecycle_widget_node>() == nullptr);
    CHECK(aqr::label("Plain").widget_node_as<popup_widget_node>() == nullptr);
    CHECK(aqr::element().widget_node_as<popup_widget_node>() == nullptr);
}
