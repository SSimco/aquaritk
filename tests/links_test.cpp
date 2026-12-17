#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.platform;
import aqr.gfx;
#include "widgets_helpers.hpp"

namespace a11y = aqr::a11y;

class fake_portal final : public aqr::detail::file_dialog_backend {
public:
    std::vector<std::string>& opened;

    explicit fake_portal(std::vector<std::string>& opened) : opened(opened) {}

    std::optional<aqr::wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
    void dispatch() override {}
    std::unique_ptr<aqr::detail::file_dialog_request> show(aqr::native_window_token, aqr::detail::file_dialog_options, std::function<void(aqr::file_dialog_result)>) override {
        return nullptr;
    }
    void open_uri(aqr::native_window_token, const std::string& uri, std::function<void(aqr::open_result)> on_result) override {
        opened.push_back(uri);
        on_result({});
    }
};

struct links_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    std::vector<std::string> opened;
    std::string clipboard;
    std::string primary;
    aqr::detail::file_dialog_scope portal{[] { return aqr::native_window_token(); }};

    explicit links_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) {
        aqr::detail::file_dialogs().backend = std::make_unique<fake_portal>(opened);
        paint();
        aqr::detail::element_access::updates(shown.root())->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
            .set_clipboard_text = [this](std::string value) { clipboard = std::move(value); },
            .set_primary_selection_text = [this](std::string value) { primary = std::move(value); },
        });
    }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}) {
        const bool used = aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = {}});
        aqr::flush_updates();
        return used;
    }

    void send(aqr::mouse_event_type type, aqr::point position, aqr::mouse_button button = aqr::mouse_button::none) {
        mouse.dispatch(shown.root(), {.type = type, .position = position, .button = button});
        aqr::flush_updates();
    }

    void click(aqr::point position, aqr::mouse_button button = aqr::mouse_button::left, aqr::key_modifiers modifiers = {}) {
        mouse.dispatch(shown.root(), {.type = aqr::mouse_event_type::press, .position = position, .button = button, .modifiers = modifiers});
        aqr::flush_updates();
        send(aqr::mouse_event_type::release, position, button);
    }

    void drag(aqr::point from, aqr::point to) {
        send(aqr::mouse_event_type::press, from, aqr::mouse_button::left);
        send(aqr::mouse_event_type::move, to);
        send(aqr::mouse_event_type::release, to, aqr::mouse_button::left);
    }
};

aqr::column stacked(auto... children) {
    return aqr::column(std::move(children)...).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start);
}

aqr::point left_end(const aqr::element& value) {
    const auto bounds = node_of(value)->bounds();
    return {bounds.x + 2, bounds.y + bounds.height / 2};
}

aqr::point right_end(const aqr::element& value) {
    const auto bounds = node_of(value)->bounds();
    return {bounds.x + bounds.width - 2, bounds.y + bounds.height / 2};
}

a11y::text_content text_of(const aqr::element& value) {
    a11y::node described;
    node_of(value)->describe_accessibility(described);
    return described.text.value_or(a11y::text_content{});
}

aqr::point at_offset(const aqr::element& value, std::size_t offset) {
    for (const auto& line : text_of(value).lines) {
        if (offset >= line.start && offset <= line.end) {
            return {line.carets[offset - line.start], line.bounds.y + line.bounds.height / 2};
        }
    }

    return {};
}

std::string selected(const aqr::element& value) {
    const auto text = text_of(value);
    return text.value.substr(text.selection_start, text.selection_end - text.selection_start);
}

void choose_first_item(const aqr::element& content) {
    std::function<bool(const std::shared_ptr<aqr::detail::node>&)> visit = [&](const std::shared_ptr<aqr::detail::node>& from) {
        if (auto* item = aqr::element(from).widget_node_as<aqr::detail::menu_item_node>()) {
            item->activate();
            return true;
        }

        bool found = false;
        from->for_each_child([&](const aqr::element& child) { found = found || visit(node_of(child)); });
        return found;
    };
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    CHECK(visit(node_of(content)));
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("links.describe") {
    CHECK(aqr::label("Plain").describe() == R"(label("Plain"))");
    CHECK(aqr::label("Visit ", aqr::link("the site", "https://example.com"), ".").describe() == R"(label("Visit ", link("the site", "https://example.com"), "."))");
    CHECK(aqr::label(aqr::link("Notice", [] {})).describe() == R"(label(link("Notice")))");
    CHECK(aqr::label(aqr::rich_text("Only text")).describe() == R"(label("Only text"))");
    const auto joined = aqr::label("a", aqr::link("b", "u"), "c");
    CHECK(joined.text() == "abc");
}

TEST_CASE("links.click_opens_uri") {
    int notices = 0;
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com"));
    const auto notice = aqr::label("Read the ", aqr::link("notice", [&] { ++notices; }));
    links_fixture app{stacked(site, notice)};
    app.click(left_end(site));
    CHECK(app.opened.empty());
    app.click(right_end(site));
    CHECK(app.opened == std::vector<std::string>{"https://example.com"});
    app.click(right_end(notice));
    CHECK(notices == 1);
    CHECK(app.opened.size() == 1);
    app.send(aqr::mouse_event_type::press, right_end(site), aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::release, left_end(site), aqr::mouse_button::left);
    CHECK(app.opened.size() == 1);
}

TEST_CASE("links.aligned_link") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com")).alignment(aqr::text_alignment::end);
    links_fixture app{aqr::column(site).alignment(aqr::main_alignment::start)};
    CHECK(node_of(site)->bounds().width == 400);
    app.click({200, left_end(site).y});
    CHECK(app.opened.empty());
    app.click({398, left_end(site).y});
    CHECK(app.opened == std::vector<std::string>{"https://example.com"});
}

TEST_CASE("links.hover_cursor") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com"));
    links_fixture app{stacked(site)};
    app.send(aqr::mouse_event_type::move, left_end(site));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);
    app.send(aqr::mouse_event_type::move, right_end(site));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::pointer);
    app.send(aqr::mouse_event_type::leave, {});
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);
}

TEST_CASE("links.tab_through_links") {
    const auto before = aqr::button("Before");
    const auto links = aqr::label("See ", aqr::link("one", "https://one.example"), " and ", aqr::link("two", "https://two.example"));
    const auto after = aqr::button("After");
    const auto plain = aqr::label("No links");
    links_fixture app{stacked(before, plain, links, after)};
    CHECK(!node_of(plain)->focusable());
    CHECK(node_of(links)->focusable());
    app.click(left_end(before));
    CHECK(node_of(before)->has_focus());

    app.key(aqr::key::tab);
    CHECK(node_of(links)->has_focus());
    app.key(aqr::key::enter);
    app.key(aqr::key::tab);
    CHECK(node_of(links)->has_focus());
    app.key(aqr::key::enter);
    CHECK(app.opened == std::vector<std::string>{"https://one.example", "https://two.example"});
    app.key(aqr::key::tab);
    CHECK(node_of(after)->has_focus());

    app.key(aqr::key::tab, {.shift = true});
    CHECK(node_of(links)->has_focus());
    app.key(aqr::key::enter);
    CHECK(app.opened.back() == "https://two.example");
    app.key(aqr::key::tab, {.shift = true});
    app.key(aqr::key::enter);
    CHECK(node_of(links)->has_focus());
    CHECK(app.opened.back() == "https://one.example");
    app.key(aqr::key::tab, {.shift = true});
    CHECK(node_of(before)->has_focus());
}

TEST_CASE("links.focus_ring") {
    const auto links = aqr::label("See ", aqr::link("one", "https://one.example"));
    links_fixture app{stacked(links)};
    const auto rings = [&] {
        const auto frame = app.paint();
        const auto accent = aqr::default_theme().colors.accent;
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.shape[2] == aqr::detail::kind_rounded_rect && instance.shape[1] > 0 && instance.color[2] == accent.b;
        });
    };
    CHECK(rings() == 0);
    app.key(aqr::key::tab);
    CHECK(node_of(links)->has_focus());
    CHECK(rings() == 1);
}

TEST_CASE("links.paint_underline") {
    const auto site = aqr::label("Visit ", aqr::link("site", "https://example.com"));
    links_fixture app{stacked(site)};
    const auto bounds = node_of(site)->bounds();
    const auto frame = app.paint();
    const auto accent = aqr::default_theme().colors.accent;
    const auto in_accent = [&](const auto& instance) { return instance.color[0] == accent.r && instance.color[1] == accent.g && instance.color[2] == accent.b; };
    const auto glyphs = std::ranges::count_if(frame.instances(), [&](const auto& instance) { return instance.shape[2] == aqr::detail::kind_glyph && in_accent(instance); });
    CHECK(glyphs == 4);
    const auto underline = std::ranges::find_if(frame.instances(), [&](const auto& instance) { return instance.shape[2] == aqr::detail::kind_rounded_rect && in_accent(instance); });
    CHECK(underline != frame.instances().end());

    if (underline == frame.instances().end()) {
        return;
    }

    const auto& [x, y, width, height] = underline->rect;
    CHECK(height >= 1);
    CHECK(height <= 2);
    CHECK(x > bounds.x + 10);
    CHECK(width > 10);
    CHECK(std::abs(x + width - (bounds.x + bounds.width)) <= 1);
    CHECK(y > bounds.y + bounds.height / 2);
    CHECK(y < bounds.y + bounds.height);

    app.send(aqr::mouse_event_type::move, right_end(site));
    const auto hovered = app.paint();
    const auto hover = aqr::default_theme().colors.accent_hover;
    CHECK(std::ranges::count_if(hovered.instances(), [&](const auto& instance) { return instance.shape[2] == aqr::detail::kind_glyph && instance.color[2] == hover.b; }) == 4);
}

TEST_CASE("links.elided_link") {
    const auto site = aqr::label(aqr::link("abcdefghijklmnop", "https://example.com")).overflow(aqr::text_overflow::ellipsis).width(60);
    links_fixture app{stacked(site).cross_alignment(aqr::cross_alignment::start)};
    const auto bounds = node_of(site)->bounds();
    const auto frame = app.paint();
    const auto accent = aqr::default_theme().colors.accent;
    const auto underline = std::ranges::find_if(frame.instances(), [&](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_rounded_rect && instance.color[2] == accent.b && instance.shape[1] == 0;
    });
    CHECK(underline != frame.instances().end());

    if (underline == frame.instances().end()) {
        return;
    }

    const auto& [x, y, width, height] = underline->rect;
    CHECK(x == bounds.x);
    CHECK(x + width < bounds.x + bounds.width);
    const auto text = aqr::default_theme().colors.text;
    CHECK(std::ranges::count_if(frame.instances(), [&](const auto& instance) { return instance.shape[2] == aqr::detail::kind_glyph && instance.color[2] == text.b; }) == 1);
    app.click({x + 2, bounds.y + bounds.height / 2});
    CHECK(app.opened.size() == 1);
}

TEST_CASE("links.wrapped_link") {
    const auto long_link = aqr::label(aqr::link("one two three four five six seven", "https://example.com")).wrap().width(60);
    links_fixture app{stacked(long_link).cross_alignment(aqr::cross_alignment::start)};
    const auto frame = app.paint();
    const auto accent = aqr::default_theme().colors.accent;
    const auto underlines = std::ranges::count_if(frame.instances(), [&](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_rounded_rect && instance.color[2] == accent.b && instance.shape[1] == 0;
    });
    CHECK(underlines > 2);
    const auto bounds = node_of(long_link)->bounds();
    app.click({bounds.x + 2, bounds.y + bounds.height - 3});
    CHECK(app.opened.size() == 1);
}

TEST_CASE("links.context_menu") {
    int notices = 0;
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com"));
    const auto own = aqr::label("Visit ", aqr::link("the site", "https://example.com")).context_menu(aqr::menu(aqr::menu_item("Own")));
    const auto notice = aqr::label("Read the ", aqr::link("notice", [&] { ++notices; })).context_menu(aqr::menu(aqr::menu_item("Own")));
    links_fixture app{aqr::provide(aqr::signal(aqr::link_menu()), stacked(site, own, notice))};
    const auto open = [&] { return aqr::detail::open_popups(app.shown.root()); };

    app.click(left_end(site), aqr::mouse_button::right);
    CHECK(open().empty());
    app.click(right_end(site), aqr::mouse_button::right);
    auto shown = open();
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(site));

    if (shown.size() != 1) {
        return;
    }

    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Copy Link")])");
    CHECK((shown.front().source->anchor && shown.front().source->anchor->x == right_end(site).x));
    choose_first_item(shown.front().source->content);
    CHECK(app.clipboard == "https://example.com");
    CHECK(app.opened.empty());
    shown.front().source->open.set(false);

    app.click(left_end(own), aqr::mouse_button::right);
    shown = open();
    CHECK(shown.size() == 1);
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Own")])");

    if (!shown.empty()) {
        shown.front().source->open.set(false);
    }

    app.click(right_end(own), aqr::mouse_button::right);
    shown = open();
    CHECK(shown.size() == 1);
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Copy Link")])");

    if (!shown.empty()) {
        shown.front().source->open.set(false);
    }

    app.click(right_end(notice), aqr::mouse_button::right);
    shown = open();
    CHECK(shown.size() == 1);
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Own")])");

    if (!shown.empty()) {
        shown.front().source->open.set(false);
    }

    CHECK(notices == 0);

    app.key(aqr::key::tab);
    CHECK(node_of(site)->has_focus());
    app.key(aqr::key::menu);
    shown = open();
    CHECK(shown.size() == 1);
    CHECK(shown.front().owner == node_of(site));
}

TEST_CASE("links.no_context_menu_without_a_builder") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com"));
    links_fixture app{stacked(site)};

    app.click(right_end(site), aqr::mouse_button::right);

    CHECK(aqr::detail::open_popups(app.shown.root()).empty());
}

TEST_CASE("links.custom_link_menu") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com"));
    std::vector<std::string> requested;
    const aqr::link_menu_builder builder{.build = [&](const aqr::link_menu_request& request) -> aqr::element {
        requested.push_back(request.uri);
        return aqr::menu(aqr::menu_item("Share"), aqr::menu_item(request.copy_text).on_click(request.copy));
    }};
    links_fixture app{aqr::provide(aqr::signal(builder), stacked(site))};

    app.click(right_end(site), aqr::mouse_button::right);
    const auto shown = aqr::detail::open_popups(app.shown.root());

    CHECK(requested == std::vector<std::string>{"https://example.com"});
    REQUIRE(shown.size() == 1);
    CHECK(shown.front().source->content.describe() == R"(menu[menu_item("Share"), menu_item("Copy Link")])");
}

TEST_CASE("links.reactive_links") {
    aqr::signal linked = false;
    const auto text = aqr::label([=] { return linked() ? aqr::rich_text("Visit ", aqr::link("the site", "https://example.com")) : aqr::rich_text("Visit the site"); });
    links_fixture app{stacked(text)};
    CHECK(text.describe() == R"(label("Visit the site"))");
    CHECK(!node_of(text)->focusable());
    linked.set(true);
    aqr::flush_updates();
    CHECK(text.describe() == R"(label("Visit ", link("the site", "https://example.com")))");
    CHECK(node_of(text)->focusable());
    app.paint();
    app.click(right_end(text));
    CHECK(app.opened.size() == 1);

    text.text("Gone");
    aqr::flush_updates();
    CHECK(text.describe() == R"(label("Gone"))");
    CHECK(!node_of(text)->focusable());
}

TEST_CASE("links.disabled_link") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com")).disabled(true);
    links_fixture app{stacked(site)};
    app.click(right_end(site));
    app.send(aqr::mouse_event_type::move, right_end(site));
    CHECK(app.opened.empty());
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);
    CHECK((!app.key(aqr::key::tab) || !node_of(site)->has_focus()));
}

TEST_CASE("links.selectable_focus") {
    const auto before = aqr::button("Before");
    const auto plain = aqr::label("Plain");
    const auto text = aqr::label("Selectable").selectable();
    const auto after = aqr::button("After");
    aqr::signal enabled = true;
    const auto toggled = aqr::label("Toggled").selectable(enabled);
    links_fixture app{stacked(before, plain, text, after, toggled)};
    CHECK(text.describe() == R"(label("Selectable", selectable))");
    CHECK(text_of(plain).value == "Plain");
    CHECK(text_of(plain).lines.size() == 1);
    CHECK(!node_of(plain)->focusable());
    app.send(aqr::mouse_event_type::move, left_end(plain));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);
    app.send(aqr::mouse_event_type::move, left_end(text));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::text);

    app.click(left_end(before));
    app.key(aqr::key::tab);
    CHECK(node_of(after)->has_focus());
    app.key(aqr::key::tab, {.shift = true});
    CHECK(node_of(before)->has_focus());
    app.click(left_end(plain));
    CHECK(!node_of(plain)->has_focus());
    app.click(left_end(text));
    CHECK(node_of(text)->has_focus());
    app.key(aqr::key::tab);
    CHECK(node_of(after)->has_focus());
    app.click(left_end(text));
    app.key(aqr::key::tab, {.shift = true});
    CHECK(node_of(before)->has_focus());

    CHECK(node_of(toggled)->focusable());
    enabled.set(false);
    aqr::flush_updates();
    CHECK(!node_of(toggled)->focusable());
    CHECK(toggled.describe() == R"(label("Toggled"))");
}

TEST_CASE("links.select_text") {
    const auto text = aqr::label("alpha beta\ngamma delta").selectable();
    links_fixture app{stacked(text)};

    app.drag(at_offset(text, 6), at_offset(text, 13));
    CHECK(selected(text) == "beta\nga");
    CHECK(app.primary == "beta\nga");
    CHECK(node_of(text)->has_focus());
    CHECK((app.key(aqr::key::c, {.control = true}) && app.clipboard == "beta\nga"));

    CHECK((app.key(aqr::key::right, {.shift = true}) && selected(text) == "beta\ngam"));
    CHECK((app.key(aqr::key::up, {.shift = true}) && text_of(text).caret < 6 && text_of(text).selection_end == 6));
    CHECK((app.key(aqr::key::end, {.shift = true}) && selected(text) == "beta"));
    CHECK(app.key(aqr::key::left));
    CHECK(text_of(text).caret == 6);
    CHECK(selected(text).empty());
    CHECK(app.key(aqr::key::down));
    CHECK(text_of(text).caret > 11);
    CHECK(app.key(aqr::key::end));
    CHECK(text_of(text).caret == 22);
    CHECK((app.key(aqr::key::left, {.control = true}) && text_of(text).caret == 17));

    CHECK(!app.key(aqr::key::page_down));
    CHECK(!app.key(aqr::key::x));

    app.click(at_offset(text, 0));
    app.click(at_offset(text, 5), aqr::mouse_button::left, {.shift = true});
    CHECK(selected(text) == "alpha");
    app.click(at_offset(text, 18));
    app.click(at_offset(text, 18));
    CHECK(selected(text) == "delta");
    app.click(at_offset(text, 18));
    CHECK(selected(text) == "gamma delta");
    CHECK((app.key(aqr::key::a, {.control = true}) && selected(text) == "alpha beta\ngamma delta"));

    app.click(at_offset(text, 12));
    app.send(aqr::mouse_event_type::press, at_offset(text, 12), aqr::mouse_button::left);
    app.send(aqr::mouse_event_type::move, at_offset(text, 1));
    app.send(aqr::mouse_event_type::release, at_offset(text, 1), aqr::mouse_button::left);
    CHECK(selected(text) == "alpha beta\ngamma");

    text.text("al");
    aqr::flush_updates();
    app.paint();
    CHECK(text_of(text).selection_end <= 2);
}

TEST_CASE("links.select_links") {
    const auto site = aqr::label("Visit ", aqr::link("the site", "https://example.com")).selectable();
    links_fixture app{stacked(site)};
    app.click(right_end(site));
    CHECK(app.opened.size() == 1);
    CHECK(selected(site).empty());

    app.drag(right_end(site), left_end(site));
    CHECK((app.opened.size() == 1 && selected(site).starts_with("Visit the sit") && app.primary == selected(site)));

    const auto end = right_end(site);
    app.drag(end, {end.x - 1, end.y});
    CHECK(app.opened.size() == 2);
}

TEST_CASE("links.paint_selection") {
    const auto text = aqr::label("alpha beta").selectable();
    const auto other = aqr::button("Other");
    links_fixture app{stacked(text, other)};
    const auto theme = aqr::default_theme();
    const auto count = [&](aqr::color fill, float kind) {
        const auto frame = app.paint();
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.shape[2] == kind && instance.color[0] == fill.r && instance.color[1] == fill.g && instance.color[2] == fill.b;
        });
    };
    CHECK(count(theme.colors.selection, aqr::detail::kind_rounded_rect) == 0);

    app.click(at_offset(text, 2));
    const auto caret = at_offset(text, 2);
    const auto frame = app.paint();
    CHECK(std::ranges::any_of(frame.instances(), [&](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_rounded_rect && std::abs(instance.rect[0] - caret.x) < 0.5f && instance.rect[2] == theme.caret_width;
    }));
    app.drag(at_offset(text, 0), at_offset(text, 5));
    CHECK(count(theme.colors.selection, aqr::detail::kind_rounded_rect) == 1);
    CHECK(count(theme.colors.selected_text, aqr::detail::kind_glyph) > 0);
    app.click(left_end(other));
    CHECK(count(theme.colors.selection, aqr::detail::kind_rounded_rect) == 0);
}

TEST_CASE("links.selectable_elided") {
    const auto text = aqr::label("abcdefghijklmnop").overflow(aqr::text_overflow::ellipsis).width(60).selectable();
    links_fixture app{stacked(text).cross_alignment(aqr::cross_alignment::start)};
    const auto bounds = node_of(text)->bounds();
    app.drag({bounds.x + 1, bounds.y + bounds.height / 2}, {bounds.x + bounds.width - 1, bounds.y + bounds.height / 2});
    const auto shown = selected(text);
    CHECK((!shown.empty() && shown.size() < 16 && shown.starts_with("abc")));
    CHECK((app.key(aqr::key::a, {.control = true}) && app.key(aqr::key::c, {.control = true}) && app.clipboard == "abcdefghijklmnop"));
}

TEST_CASE("links.selectable_accessibility") {
    const auto text = aqr::label("alpha beta").selectable();
    links_fixture app{stacked(text)};
    a11y::node described;
    node_of(text)->describe_accessibility(described);
    CHECK(described.role == a11y::role::label);
    CHECK(described.name == "alpha beta");
    CHECK(described.read_only);
    CHECK((described.text && described.text->value == "alpha beta" && described.text->lines.size() == 1));
    CHECK(node_of(text)->accessibility_action({.target = 0, .action = a11y::action::set_selection, .value = 0, .anchor = 6, .caret = 10}));
    CHECK(selected(text) == "beta");
    CHECK(app.primary == "beta");
    CHECK(node_of(text)->accessibility_action({.target = 0, .action = a11y::action::copy_text, .value = 0, .anchor = 0, .caret = 5}));
    CHECK(app.clipboard == "alpha");
}

TEST_CASE("links.select_bidi_text") {
    const auto text = aqr::label("ab \u05d0\u05d1 cd").selectable();
    links_fixture app{stacked(text)};
    app.click(at_offset(text, 0));

    if (text_of(text).lines.empty() || text_of(text).lines.front().trailing.empty()) {
        CHECK(false);
        return;
    }

    std::vector<std::size_t> offsets;

    for (int step = 0; step < 4; ++step) {
        app.key(aqr::key::right);
        offsets.push_back(text_of(text).caret);
    }

    CHECK((offsets == std::vector<std::size_t>{1, 2, 3, 5}));
    CHECK((app.key(aqr::key::left, {.shift = true}) && selected(text) == "\u05d1"));

    const auto first = a11y::character_bounds(text_of(text), 3);
    const auto second = a11y::character_bounds(text_of(text), 5);
    CHECK((first && second && first->x > second->x && first->width > 0));
}

TEST_CASE("links.describe_styles") {
    const auto styled = aqr::label("Read ", aqr::text("docs").bold().scale(1.5f), aqr::link("site", "u").italic(), aqr::text("x").fill({1, 0, 0, 1}).underline());
    CHECK(styled.describe() == R"(label("Read ", text("docs", bold, scale 1.5), link("site", "u", italic), text("x", fill, underline)))");
    CHECK(aqr::label(aqr::text("plain")).describe() == R"(label("plain"))");
    CHECK(aqr::label(aqr::text("a").weight(aqr::font_weight{550}).italic(false).background({}).strikethrough()).describe() == R"(label(text("a", weight 550, upright, background, strikethrough)))");
    CHECK_ABORTS((void)aqr::text("a").scale(0));
    CHECK_ABORTS((void)aqr::text("a").weight(aqr::font_weight{0}));
}

TEST_CASE("links.span_shaping") {
    const auto plain = aqr::label("Heading body");
    const auto scaled = aqr::label(aqr::text("Heading").scale(2), " body");
    const auto bold = aqr::label(aqr::text("Heading").bold(), " body");
    links_fixture app{stacked(plain, scaled, bold)};
    const auto size = [](const aqr::label& value) { return node_of(value)->bounds(); };
    CHECK(size(scaled).height > size(plain).height * 1.5f);
    CHECK(size(scaled).width > size(plain).width * 1.3f);
    CHECK(size(bold).height == size(plain).height);
    CHECK(size(bold).width >= size(plain).width);
    CHECK(node_of(scaled)->baseline({size(scaled).width, size(scaled).height}) > node_of(plain)->baseline({size(plain).width, size(plain).height}));
}

TEST_CASE("links.span_paint") {
    constexpr aqr::color red{1, 0, 0, 1};
    constexpr aqr::color blue{0, 0, 1, 1};
    const auto styled = aqr::label(aqr::text("red").fill(red).underline().strikethrough(), " ", aqr::text("bg").background(blue));
    links_fixture app{stacked(styled)};
    const auto bounds = node_of(styled)->bounds();
    const auto frame = app.paint();
    const auto instances = frame.instances();
    const auto is = [](const auto& instance, aqr::color fill, float kind) {
        return instance.shape[2] == kind && instance.color[0] == fill.r && instance.color[1] == fill.g && instance.color[2] == fill.b;
    };
    CHECK(std::ranges::count_if(instances, [&](const auto& instance) { return is(instance, red, aqr::detail::kind_glyph); }) == 3);
    std::vector<std::array<float, 4>> rules;

    for (const auto& instance : instances) {
        if (is(instance, red, aqr::detail::kind_rounded_rect)) {
            rules.push_back(instance.rect);
        }
    }

    CHECK(rules.size() == 2);

    if (rules.size() == 2) {
        const float baseline = bounds.y + *node_of(styled)->baseline({bounds.width, bounds.height});
        const auto [under, strike] = std::pair{rules[0][1] > rules[1][1] ? rules[0] : rules[1], rules[0][1] > rules[1][1] ? rules[1] : rules[0]};
        CHECK(under[1] >= baseline - 1);
        CHECK(under[1] < bounds.y + bounds.height);
        CHECK(strike[1] < baseline - 1);
        CHECK(strike[1] > bounds.y);
        CHECK(under[0] == bounds.x);
        CHECK(under[2] == strike[2]);
        CHECK(under[2] > 0);
    }

    const auto background = std::ranges::find_if(instances, [&](const auto& instance) { return is(instance, blue, aqr::detail::kind_rounded_rect); });
    const auto first_glyph = std::ranges::find_if(instances, [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_glyph; });
    CHECK(background != instances.end());
    CHECK(background < first_glyph);

    if (background != instances.end() && rules.size() == 2) {
        CHECK(background->rect[0] > rules[0][0] + rules[0][2]);
        CHECK(std::abs(background->rect[0] + background->rect[2] - (bounds.x + bounds.width)) <= 1);
        CHECK(background->rect[1] >= bounds.y);
        CHECK(background->rect[1] + background->rect[3] <= bounds.y + bounds.height + 0.01f);
    }
}

TEST_CASE("links.span_restyle") {
    aqr::signal large = false;
    aqr::signal red = false;
    const auto text = aqr::label([=] {
        auto word = aqr::text("word").scale(large() ? 2 : 1);
        return aqr::rich_text(red() ? word.fill({1, 0, 0, 1}) : word);
    });
    links_fixture app{stacked(text)};
    const float height = node_of(text)->bounds().height;
    red.set(true);
    aqr::flush_updates();
    const auto frame = app.paint();
    CHECK(std::ranges::count_if(frame.instances(), [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_glyph && instance.color[1] == 0; }) == 4);
    CHECK(node_of(text)->bounds().height == height);
    large.set(true);
    aqr::flush_updates();
    app.paint();
    CHECK(node_of(text)->bounds().height > height * 1.5f);
}

TEST_CASE("links.span_signals") {
    constexpr aqr::color red{1, 0, 0, 1};
    constexpr aqr::color green{0, 1, 0, 1};
    aqr::signal large = false;
    aqr::signal fill = red;
    aqr::signal underline = false;
    const auto word = aqr::text("word").scale([=] { return large() ? 2.0f : 1.0f; }).fill(fill).underline(underline);
    const auto accent = aqr::text("x").fill([]() { const auto theme = aqr::current_theme(); return theme.colors.accent; });
    const auto text = aqr::label(word, " ", accent);
    CHECK(text.describe() == R"(label(text("word", scale 1, fill), " ", text("x", fill)))");
    links_fixture app{stacked(text)};
    const auto count = [&](aqr::color wanted, float kind) {
        const auto frame = app.paint();
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) {
            return instance.shape[2] == kind && instance.color[0] == wanted.r && instance.color[1] == wanted.g && instance.color[2] == wanted.b;
        });
    };
    const auto theme_accent = aqr::default_theme().colors.accent;
    CHECK(count(red, aqr::detail::kind_glyph) == 4);
    CHECK(count(theme_accent, aqr::detail::kind_glyph) == 1);
    const float height = node_of(text)->bounds().height;

    fill.set(green);
    aqr::flush_updates();
    CHECK(count(green, aqr::detail::kind_glyph) == 4);
    CHECK(count(green, aqr::detail::kind_rounded_rect) == 0);
    CHECK(node_of(text)->bounds().height == height);
    underline.set(true);
    aqr::flush_updates();
    CHECK(count(green, aqr::detail::kind_rounded_rect) == 1);
    large.set(true);
    aqr::flush_updates();
    app.paint();
    CHECK(node_of(text)->bounds().height > height * 1.5f);
    CHECK(text.describe() == R"(label(text("word", scale 2, fill, underline), " ", text("x", fill)))");

    CHECK(aqr::text("a").fill(fill).bindings != nullptr);
    CHECK(aqr::text("a").fill(fill).fill(red).bindings == nullptr);
    CHECK_ABORTS((void)aqr::label(aqr::text("a").scale([] { return 0.0f; })));
}

TEST_CASE("links.current_theme_span") {
    aqr::signal source = aqr::dark_theme();
    aqr::color seen;
    const auto text = aqr::label(aqr::text("word").fill([&] {
        seen = aqr::current_theme().colors.accent;
        return seen;
    }));
    links_fixture app{stacked(text)};
    app.shown.theme(source);
    app.paint();
    CHECK(seen == source().colors.accent);
    source.update([](aqr::theme& theme) { theme.colors.accent = aqr::rgb(0x123456); });
    aqr::flush_updates();
    CHECK(seen == source().colors.accent);
    CHECK(aqr::current_theme().colors == aqr::default_theme().colors);
}

TEST_CASE("links.span_accessibility") {
    const auto styled = aqr::label("Read ", aqr::text("this").bold().scale(2), " or ", aqr::link("that", "u").italic(), " and ", aqr::text("x").background({1, 1, 0, 1}).strikethrough());
    const auto plain = aqr::label("Plain");
    links_fixture app{stacked(styled, plain)};
    const auto text = text_of(styled);
    const auto theme = aqr::default_theme();
    const auto find = [](const a11y::text_attributes& set, std::string_view name) {
        const auto found = std::ranges::find(set, name, [](const auto& entry) { return std::string_view(entry.first); });
        return found == set.end() ? std::string() : found->second;
    };
    CHECK(text.value == "Read this or that and x");
    CHECK(find(text.default_attributes, "family-name") == theme.font_family);
    CHECK(find(text.default_attributes, "weight") == std::to_string(theme.font_weight.value));
    CHECK(find(text.default_attributes, "size") == std::format("{}", theme.font_size * 0.75f));
    CHECK(find(text.default_attributes, "style") == "normal");
    CHECK(find(text.default_attributes, "underline") == "none");
    CHECK(find(text.default_attributes, "fg-color").contains(','));
    CHECK(text.attribute_runs.size() == 3);

    if (text.attribute_runs.size() == 3) {
        const auto& bold = text.attribute_runs[0];
        CHECK(bold.start == 5);
        CHECK(bold.end == 9);
        CHECK(find(bold.attributes, "weight") == "700");
        CHECK(find(bold.attributes, "size") == std::format("{}", theme.font_size * 1.5f));
        const auto& link = text.attribute_runs[1];
        CHECK(link.start == 13);
        CHECK(link.end == 17);
        CHECK(find(link.attributes, "style") == "italic");
        CHECK(find(link.attributes, "underline") == "single");
        CHECK((!find(link.attributes, "fg-color").empty() && find(link.attributes, "weight").empty()));
        const auto& marked = text.attribute_runs[2];
        CHECK(find(marked.attributes, "bg-color") == "65535,65535,0");
        CHECK(find(marked.attributes, "strikethrough") == "true");
    }

    CHECK(text_of(plain).attribute_runs.empty());
    CHECK(!text_of(plain).default_attributes.empty());
}

TEST_CASE("links.inline_images") {
    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10"/></svg>)");

    if (!document) {
        std::println("Skipping inline image tests: {}", document.error());
        return;
    }

    constexpr aqr::color red{1, 0, 0, 1};
    const auto pixels = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    const auto plain = aqr::label("Disk full");
    const auto with_icon = aqr::label(aqr::inline_icon(*document).fill(red), " Disk full");
    const auto with_picture = aqr::label("Sam ", aqr::inline_picture(pixels, {40, 40}).alignment(aqr::inline_alignment::baseline));
    CHECK(with_icon.describe() == R"(label(inline_icon(fill), " Disk full"))");
    CHECK(with_picture.describe() == R"(label("Sam ", inline_picture(40x40, baseline)))");
    CHECK_ABORTS((void)aqr::text("a").alignment(aqr::inline_alignment::baseline));
    CHECK_ABORTS((void)aqr::inline_picture(pixels, {0, 10}));

    links_fixture app{stacked(plain, with_icon, with_picture)};
    const auto bounds = [](const aqr::label& value) { return node_of(value)->bounds(); };
    const float size = aqr::default_theme().font_size;
    CHECK(bounds(with_icon).width > bounds(plain).width + size * 0.9f);
    CHECK(bounds(with_icon).height == bounds(plain).height);
    CHECK(bounds(with_picture).height > 40);

    const auto frame = app.paint();
    const auto picture = std::ranges::find_if(frame.instances(), [](const auto& instance) { return instance.shape[2] == aqr::detail::kind_image; });
    CHECK(picture != frame.instances().end());

    if (picture != frame.instances().end()) {
        const auto [x, y, width, height] = picture->rect;
        const float baseline = bounds(with_picture).y + *node_of(with_picture)->baseline({bounds(with_picture).width, bounds(with_picture).height});
        CHECK(width == 40);
        CHECK(height == 40);
        CHECK(std::abs(y + height - baseline) <= 1);
        CHECK(x > bounds(with_picture).x + 10);
    }

    CHECK(std::ranges::any_of(frame.instances(), [&](const auto& instance) { return instance.shape[2] != aqr::detail::kind_glyph && instance.color[0] == 1 && instance.color[1] == 0; }));

    const auto icon_drawn = [&](aqr::text_overflow overflow) {
        const auto cut = aqr::label(aqr::inline_icon(*document).fill(red), " a long label that is cut").overflow(overflow).width(80);
        links_fixture elided{stacked(cut)};
        const auto painted = elided.paint();
        return std::ranges::any_of(painted.instances(), [&](const auto& instance) { return instance.shape[2] != aqr::detail::kind_glyph && instance.color[0] == 1 && instance.color[1] == 0; });
    };
    CHECK(icon_drawn(aqr::text_overflow::ellipsis));
    CHECK(!icon_drawn(aqr::text_overflow::start_ellipsis));

    a11y::node described;
    node_of(with_icon)->describe_accessibility(described);
    CHECK((described.name == " Disk full" && described.text && described.text->value == "\ufffc Disk full"));
}

TEST_CASE("links.markup") {
    const auto shown = [](std::string_view text, const aqr::markup_actions& actions = {}) { return aqr::label(aqr::markup(text, actions)).describe(); };
    CHECK(shown("Read the **docs** or *visit* [our site](https://example.com).") == R"(label("Read the ", text("docs", bold), " or ", text("visit", italic), " ", link("our site", "https://example.com"), "."))");
    CHECK(shown("__under__ ~~gone~~ _slanted_ `x*y*`") == R"(label(text("under", underline), " ", text("gone", strikethrough), " ", text("slanted", italic), " ", text("x*y*", family "monospace")))");
    CHECK(shown("***both*** **bold *both* bold**") == R"(label(text("both", bold, italic), " ", text("bold ", bold), text("both", bold, italic), text(" bold", bold)))");
    CHECK(shown("[**bold** link](u)[next](v)") == R"(label(link("bold", "u", bold), link(" link", "u"), link("next", "v")))");
    CHECK(shown("*a `*` b*") == R"(label(text("a ", italic), text("*", family "monospace", italic), text(" b", italic)))");

    for (const std::string_view literal : {"2 * 3 * 4", "**unclosed", "snake_case_name", "[broken](", "[empty]()", "~single~", "`open", "a ** b **"}) {
        CHECK(shown(literal) == std::format("label({:?})", literal));
    }

    CHECK(shown(R"(\*not\* \[a\](b) \\)") == R"(label("*not* [a](b) \\"))");

    int opened = 0;
    const aqr::markup_actions actions{{"settings", [&] { ++opened; }}};
    const auto linked = aqr::markup("Open [settings](#settings) or [missing](#none)", actions);
    CHECK(aqr::label(linked).describe() == R"(label("Open ", link("settings"), " or missing"))");
    CHECK(linked.spans().size() == 3);
    CHECK(linked.spans()[1].on_click);

    if (linked.spans().size() == 3 && linked.spans()[1].on_click) {
        linked.spans()[1].on_click();
        CHECK(opened == 1);
    }

    CHECK(aqr::markup("`code` and **bold**") == aqr::markup("`code` and **bold**"));
    CHECK(aqr::markup("").spans().empty());
}

TEST_CASE("links.markup_images") {
    const auto pixels = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    const aqr::markup_images images{
        {"logo", aqr::inline_picture(pixels, {32, 16})},
        {"mark", aqr::inline_icon(pixels)},
        {"empty", aqr::inline_picture(aqr::image{}, {32, 16})},
    };
    const auto parsed = aqr::markup("A![**Logo**](logo)![Mark](mark)B", {}, images);
    REQUIRE(parsed.spans().size() == 4);
    CHECK(parsed.text() == "A\uFFFC\uFFFCB");
    REQUIRE(parsed.spans()[1].image);
    CHECK(parsed.spans()[1].text == "\uFFFC");
    CHECK(parsed.spans()[1].image->alternative_text == "Logo");
    CHECK(parsed.spans()[1].image->size->width == 32);
    CHECK(parsed.spans()[1].image->size->height == 16);
    CHECK(aqr::same_content(parsed.spans()[1].image->content, pixels));
    REQUIRE(parsed.spans()[2].image);
    CHECK(!parsed.spans()[2].image->size);
    CHECK(parsed.spans()[2].image->alternative_text == "Mark");
    CHECK(parsed.spans()[3].text == "B");
    CHECK(!parsed.spans()[3].image);
    CHECK(images.at("logo").image->alternative_text.empty());
    CHECK(aqr::markup("![Logo](logo)", {}, images) == aqr::markup("![Logo](logo)", {}, images));

    const auto emphasized = aqr::markup("*![*Logo*]( logo )*", {}, images);
    REQUIRE(emphasized.spans().size() == 1);
    REQUIRE(emphasized.spans()[0].image);
    CHECK(emphasized.spans()[0].style.italic == true);
    CHECK(emphasized.spans()[0].image->alternative_text == "Logo");

    const std::pair<std::string_view, std::string_view> fallback[]{
        {"![Logo](missing)", "Logo"},
        {"![Logo](empty)", "Logo"},
        {"![](missing)", ""},
        {R"(![*Logo* \*sample\* `x*y`](missing))", "Logo *sample* x*y"},
        {"![![Inner](mark) [site](uri)](missing)", "![Inner](mark) [site](uri)"},
    };
    for (const auto& [source, expected] : fallback) {
        const auto value = aqr::markup(source, {}, images);
        CHECK(value.text() == expected);
        CHECK(std::ranges::none_of(value.spans(), [](const auto& span) { return span.image || span.is_link(); }));
    }
    CHECK(aqr::markup("![Logo](logo)").text() == "Logo");

    for (const std::string_view literal : {"![broken](", "![broken]", "![empty]()", "![**empty**]( )", "![open"}) {
        CHECK(aqr::label(aqr::markup(literal, {}, images)).describe() == std::format("label({:?})", literal));
    }
    CHECK(aqr::markup(R"(\!\[Logo\](logo))", {}, images).text() == "![Logo](logo)");
    const auto escaped = aqr::markup(R"(\![Logo](logo))", {}, images);
    CHECK(std::ranges::none_of(escaped.spans(), [](const auto& span) { return span.image.has_value(); }));

    const aqr::markup_images invalid{{"logo", aqr::text("invalid")}};
    CHECK_ABORTS((void)aqr::markup("![Logo](logo)", {}, invalid));
    CHECK(aqr::markup("`![Logo](logo)`", {}, invalid).text() == "![Logo](logo)");
}

TEST_CASE("links.markup_image_styles") {
    constexpr aqr::color red{1, 0, 0, 1};
    constexpr aqr::color green{0, 1, 0, 1};
    const auto pixels = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    aqr::signal fill = red;
    aqr::signal large = false;
    const aqr::markup_images images{
        {"picture", aqr::inline_picture(pixels, {40, 24}).alignment(aqr::inline_alignment::baseline).italic(false).weight(aqr::font_weight::normal)},
        {"icon", aqr::inline_icon(pixels).fill(fill).scale([=] { return large() ? 2.0f : 1.0f; })},
    };
    const auto parsed = aqr::markup("***![Picture](picture)*** __~~![Icon](icon)~~__", {}, images);
    REQUIRE(parsed.spans().size() == 3);
    CHECK(parsed.spans()[0].style.italic == false);
    CHECK(parsed.spans()[0].style.weight == aqr::font_weight::normal);
    CHECK(parsed.spans()[2].style.underline);
    CHECK(parsed.spans()[2].style.strikethrough);
    CHECK(parsed.spans()[2].bindings == images.at("icon").bindings);

    const auto picture = aqr::label(aqr::markup("![Picture](picture)", {}, images));
    const auto icon = aqr::label(aqr::markup("![Icon](icon)", {}, images));
    links_fixture app{stacked(picture, icon)};
    const auto frame = app.paint();
    const auto image = std::ranges::find_if(frame.instances(), [](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_image && instance.rect[2] == 40;
    });
    REQUIRE(image != frame.instances().end());
    CHECK(image->rect[3] == 24);
    CHECK((static_cast<unsigned>(image->shape[1]) & aqr::detail::image_colorize) == 0);
    const auto bounds = node_of(picture)->bounds();
    const float baseline = bounds.y + *node_of(picture)->baseline({bounds.width, bounds.height});
    CHECK(std::abs(image->rect[1] + image->rect[3] - baseline) <= 1);

    const float original_height = node_of(icon)->bounds().height;
    fill.set(green);
    large.set(true);
    aqr::flush_updates();
    const auto updated = app.paint();
    CHECK(node_of(icon)->bounds().height > original_height * 1.5f);
    CHECK(std::ranges::any_of(updated.instances(), [](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_image && instance.color[0] == 0 && instance.color[1] == 1 && instance.color[2] == 0;
    }));
}

TEST_CASE("links.markup_image_links") {
    const auto pixels = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    const aqr::markup_images images{{"logo", aqr::inline_picture(pixels, {32, 32})}};
    int opened = 0;
    const aqr::markup_actions actions{{"open", [&] { ++opened; }}};
    const auto site = aqr::label(aqr::markup("[![Logo](logo)](https://example.com)", actions, images));
    const auto action = aqr::label(aqr::markup("[![Logo](logo)](#open)", actions, images));
    links_fixture app{stacked(site, action)};
    app.click(left_end(site));
    CHECK(app.opened == std::vector<std::string>{"https://example.com"});
    app.click(left_end(action));
    CHECK(opened == 1);
    CHECK(app.key(aqr::key::tab));
    CHECK(app.key(aqr::key::enter));
    CHECK(app.opened.size() == 2);
    CHECK(app.key(aqr::key::tab));
    CHECK(app.key(aqr::key::enter));
    CHECK(opened == 2);
}

TEST_CASE("links.markup_image_accessibility") {
    const auto pixels = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    const aqr::markup_images images{{"logo", aqr::inline_picture(pixels, {32, 16})}};
    const auto text = aqr::label(aqr::markup("A ![**Logo** `x*y` \\*](logo) ![](logo) Z", {}, images)).selectable();
    links_fixture app{stacked(text)};
    a11y::node described;
    REQUIRE(node_of(text)->describe_accessibility(described));
    CHECK(described.name == "A Logo x*y *  Z");
    REQUIRE(described.text);
    CHECK(described.text->value == "A \uFFFC \uFFFC Z");

    app.click(left_end(text));
    CHECK(app.key(aqr::key::a, {.control = true}));
    CHECK(app.key(aqr::key::c, {.control = true}));
    CHECK(app.clipboard == "A \uFFFC \uFFFC Z");
    CHECK(selected(text) == app.clipboard);

    const auto nested = aqr::markup("![![Inner](logo) [site](uri)](logo)", {}, images);
    REQUIRE(nested.spans().size() == 1);
    CHECK(nested.spans()[0].image->alternative_text == "![Inner](logo) [site](uri)");
}

TEST_CASE("links.markup_image_updates") {
    const auto blue = aqr::image::from_rgba(1, 1, {0, 0, 255, 255});
    const auto red = aqr::image::from_rgba(1, 1, {255, 0, 0, 255});
    const aqr::markup_images small{{"logo", aqr::inline_picture(blue, {16, 16})}};
    const aqr::markup_images large{{"logo", aqr::inline_picture(red, {48, 48})}};
    aqr::signal source = aqr::markup("![Old](logo)", {}, small);
    const auto text = aqr::label(source);
    links_fixture app{stacked(text)};
    const float old_height = node_of(text)->bounds().height;

    source.set(aqr::markup("![New](logo)", {}, small));
    aqr::flush_updates();
    app.paint();
    a11y::node described;
    node_of(text)->describe_accessibility(described);
    CHECK(described.name == "New");
    CHECK(text.text() == "\uFFFC");

    source.set(aqr::markup("![New](logo)", {}, large));
    aqr::flush_updates();
    const auto frame = app.paint();
    CHECK(node_of(text)->bounds().height > old_height);
    CHECK(std::ranges::any_of(frame.instances(), [](const auto& instance) {
        return instance.shape[2] == aqr::detail::kind_image && instance.rect[2] == 48 && instance.rect[3] == 48;
    }));
    CHECK(std::ranges::any_of(frame.images(), [&](const auto& image) { return image.state() == red.state(); }));
}

TEST_CASE("links.markup_svg_images") {
    const auto document = aqr::svg_document::parse(R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="blue"/></svg>)");
    if (!document) {
        SKIP(document.error());
    }

    const aqr::markup_images images{
        {"picture", aqr::inline_picture(*document, {24, 12})},
        {"icon", aqr::inline_icon(*document).fill(aqr::color{1, 0, 0, 1})},
    };
    const auto parsed = aqr::markup("![Picture](picture)![Icon](icon)", {}, images);
    REQUIRE(parsed.spans().size() == 2);
    CHECK(std::holds_alternative<aqr::svg_document>(parsed.spans()[0].image->content));
    CHECK(std::holds_alternative<aqr::svg_document>(parsed.spans()[1].image->content));
    links_fixture app{stacked(aqr::label(parsed))};
    const auto frame = app.paint();
    CHECK(std::ranges::any_of(frame.instances(), [](const auto& instance) { return instance.color[2] == 1 && instance.color[0] == 0; }));
    CHECK(std::ranges::any_of(frame.instances(), [](const auto& instance) { return instance.color[0] == 1 && instance.color[2] == 0; }));
}

TEST_CASE("links.bidirectional_ellipsis_preserves_link_bounds") {
    for (const std::string text : {"\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8\u05d9\u05db\u05dc\u05de\u05e0\u05e1\u05e2\u05e4\u05e6\u05e7\u05e8\u05e9\u05ea", "abc \u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6 xyz 123"}) {
        for (const auto mode : {aqr::text_overflow::ellipsis, aqr::text_overflow::start_ellipsis, aqr::text_overflow::middle_ellipsis}) {
            const auto site = aqr::label(aqr::link(text, "https://example.com")).overflow(mode).width(70);
            links_fixture app{stacked(site).cross_alignment(aqr::cross_alignment::start)};
            const auto bounds = node_of(site)->bounds();
            const auto frame = app.paint();
            const auto accent = aqr::default_theme().colors.accent;
            std::size_t rules = 0;

            for (const auto& instance : frame.instances()) {
                if (instance.shape[2] != aqr::detail::kind_rounded_rect || instance.color[2] != accent.b || instance.shape[1] != 0) {
                    continue;
                }

                ++rules;
                const auto& [x, y, width, height] = instance.rect;
                CHECK(x >= bounds.x);
                CHECK(x + width <= bounds.x + bounds.width);
                app.click({x + width / 2, bounds.y + bounds.height / 2});
            }

            CHECK(rules > 0);
            CHECK(app.opened.size() == rules);
            const auto fill = aqr::default_theme().colors.text;
            const auto dots = std::ranges::find_if(frame.instances(), [&](const auto& instance) {
                return instance.shape[2] == aqr::detail::kind_glyph && instance.color[2] == fill.b;
            });
            REQUIRE(dots != frame.instances().end());
            app.click({dots->rect[0] + dots->rect[2] / 2, bounds.y + bounds.height / 2});
            CHECK(app.opened.size() == rules);
        }
    }
}

TEST_CASE("links.bidirectional_ellipsis_selection") {
    const std::string content = "\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8\u05d9\u05db\u05dc\u05de\u05e0\u05e1\u05e2\u05e4\u05e6\u05e7\u05e8\u05e9\u05ea";

    for (const auto mode : {aqr::text_overflow::ellipsis, aqr::text_overflow::start_ellipsis, aqr::text_overflow::middle_ellipsis}) {
        const auto text = aqr::label(content).overflow(mode).width(70).selectable();
        links_fixture app{stacked(text).cross_alignment(aqr::cross_alignment::start)};
        const auto bounds = node_of(text)->bounds();
        app.drag({bounds.x + 1, bounds.y + bounds.height / 2}, {bounds.x + bounds.width - 1, bounds.y + bounds.height / 2});
        CHECK_FALSE(selected(text).empty());
        CHECK(app.key(aqr::key::a, {.control = true}));
        CHECK(app.key(aqr::key::c, {.control = true}));
        CHECK(app.clipboard == content);
    }
}
