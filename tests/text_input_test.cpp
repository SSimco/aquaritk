#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;

constexpr aqr::color caret_color = aqr::rgb(0xff0000);
constexpr aqr::color selection_color = aqr::rgb(0x00ff00);

aqr::text_input field(aqr::signal<std::string> text) {
    return aqr::text_input(std::move(text)).style([]() {
        return aqr::text_input_style{.selection = selection_color, .caret = caret_color};
    });
}

struct text_input_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit text_input_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    aqr::canvas paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        return frame;
    }

    std::shared_ptr<aqr::detail::update_state> updates() const { return aqr::detail::element_access::updates(shown.root()); }

    bool key(aqr::key value, aqr::key_modifiers modifiers = {}, std::string text = {}) {
        return aqr::detail::dispatch_key(shown.content(), {.type = aqr::key_event_type::press, .key = value, .modifiers = modifiers, .text = std::move(text)});
    }

    bool type(std::string text) { return key(aqr::key::unknown, {}, std::move(text)); }

    void click(aqr::point position) {
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::left});
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::left});
    }
};

bool text_input_same_color(const std::array<float, 4>& value, aqr::color expected) {
    return value[0] == expected.r && value[1] == expected.g && value[2] == expected.b && value[3] == expected.a;
}

std::size_t count_color(const aqr::canvas& frame, aqr::color expected) {
    return static_cast<std::size_t>(std::ranges::count_if(frame.instances(), [&](const auto& instance) { return text_input_same_color(instance.color, expected); }));
}

bool has_font() {
    return aqr::font::find(aqr::default_theme().font_family).has_value();
}

TEST_CASE("text_input.binding_setter_changes_text") {
    aqr::signal<std::string> text = std::string("ab");
    const auto input = aqr::text_input(aqr::binding([text] { return text(); }, [text](std::string next) {
                                                        std::ranges::transform(next, next.begin(), [](char c) { return std::toupper(static_cast<unsigned char>(c)); });
                                                        text.set(std::move(next)); }))
                           .focus();
    text_input_fixture app{aqr::column(input)};
    app.key(aqr::key::end);
    CHECK(app.type("c"));
    CHECK(text() == "ABC");
    CHECK(input.caret() == 3);
    input.undo();
    CHECK(text() == "ABC");
}

TEST_CASE("text_input.ime_document_edit") {
    aqr::signal<std::string> text = std::string("a\U0001f600b");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    const auto root = app.shown.content();

    CHECK(
        aqr::detail::dispatch_text_input(
            root,
            {
                .edit = aqr::text_input_event::document_edit{
                    .range = {1, 5},
                    .text = "\u4f60",
                    .selection = {1, 4},
                },
            }
        )
    );
    CHECK(text() == "a\u4f60b");
    CHECK(input.caret() == 4);
    CHECK(app.type("x"));
    CHECK(text() == "axb");
}

TEST_CASE("text_input.click_focuses_and_typing_edits") {
    aqr::signal<std::string> text = std::string("ab");
    std::vector<std::string> changes;
    const auto input = field(text).on_change([&](const std::string& value) { changes.push_back(value); });
    text_input_fixture app{aqr::column(input)};
    CHECK(!input.has_focus());
    CHECK(!app.type("x"));

    app.click({5, 5});
    CHECK(input.has_focus());
    CHECK(app.mouse.cursor() == aqr::cursor_shape::text);
    app.key(aqr::key::end);
    CHECK(input.caret() == 2);
    CHECK(app.type("c"));
    CHECK(text() == "abc");
    CHECK((changes == std::vector<std::string>{"abc"}));
    CHECK(input.caret() == 3);

    CHECK(app.key(aqr::key::backspace));
    CHECK(text() == "ab");
    app.key(aqr::key::home);
    CHECK(app.key(aqr::key::del));
    CHECK(text() == "b");
    CHECK(changes.size() == 3);

    CHECK(!app.key(aqr::key::q, {.control = true}, "q"));
    CHECK(!aqr::detail::dispatch_key(app.shown.content(), {.type = aqr::key_event_type::release, .key = aqr::key::unknown, .modifiers = {}, .text = "z"}));
    CHECK(text() == "b");
}

TEST_CASE("text_input.graphemes_and_words") {
    aqr::signal<std::string> text = std::string("one te\u0301st");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    CHECK(input.has_focus());
    app.key(aqr::key::end);
    app.key(aqr::key::left);
    app.key(aqr::key::left);
    app.key(aqr::key::left);
    CHECK(input.caret() == 5);
    app.key(aqr::key::backspace);
    CHECK(text() == "one e\u0301st");
    app.key(aqr::key::del);
    CHECK(text() == "one st");

    app.key(aqr::key::end);
    app.key(aqr::key::left, {.control = true});
    CHECK(input.caret() == 4);
    app.key(aqr::key::left, {.control = true});
    CHECK(input.caret() == 0);
    app.key(aqr::key::right, {.control = true});
    CHECK(input.caret() == 3);
    app.key(aqr::key::end);
    app.key(aqr::key::backspace, {.control = true});
    CHECK(text() == "one ");
    app.key(aqr::key::home);
    app.key(aqr::key::del, {.control = true});
    CHECK(text() == " ");
}

TEST_CASE("text_input.editor_commands") {
    using enum aqr::text_edit_command;
    aqr::signal<std::string> text = std::string("one e\u0301 two");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    const auto editor = input.widget_node_as<aqr::text_editor_node<aqr::text_input_style>>();
    input.select(0, 0);
    CHECK(editor->execute_edit_command({move_word_forward}));
    CHECK(input.caret() == 3);
    CHECK(input.anchor() == 3);
    CHECK(editor->execute_edit_command({move_forward, true}));
    CHECK(input.caret() == 4);
    CHECK(input.anchor() == 3);
    CHECK(editor->execute_edit_command({insert_text}, "X"));
    CHECK(text() == "oneXe\u0301 two");
    CHECK(editor->execute_edit_command({undo}));
    CHECK(text() == "one e\u0301 two");
    CHECK(input.caret() == 4);
    CHECK(input.anchor() == 3);
    CHECK(editor->execute_edit_command({move_forward}));
    CHECK(input.caret() == 4);
    CHECK(input.anchor() == 4);
    CHECK(editor->execute_edit_command({delete_forward}));
    CHECK(text() == "one  two");
    CHECK(editor->execute_edit_command({undo}));
    CHECK(text() == "one e\u0301 two");

    std::string clipboard;
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
    });
    input.select(0, 3);
    CHECK(app.key(aqr::key::del, {.shift = true}));
    CHECK(clipboard == "one");
    CHECK(text() == " e\u0301 two");
    CHECK(app.key(aqr::key::del, {.shift = true}));
    CHECK(clipboard == "one");
    CHECK(text() == "e\u0301 two");
}

TEST_CASE("text_input.custom_key_handler_and_repeat") {
    aqr::signal<std::string> text = std::string("ab");
    bool intercept = true;
    int calls = 0;
    const auto input = field(text)
                           .on_key([&](const aqr::key_event&) {
                               ++calls;
                               return intercept;
                           })
                           .focus();
    text_input_fixture app{aqr::column(input)};
    input.select(2, 2);
    CHECK(app.key(aqr::key::left));
    CHECK(input.caret() == 2);
    CHECK(calls == 1);
    CHECK(app.key(aqr::key::a, {.control = true}));
    CHECK(input.caret() == 2);
    CHECK(input.anchor() == 2);
    CHECK(calls == 2);
    CHECK(app.type("ignored"));
    CHECK(text() == "ab");
    CHECK(calls == 3);

    intercept = false;
    CHECK(app.type("c"));
    CHECK(aqr::detail::dispatch_key(app.shown.content(), {.type = aqr::key_event_type::repeat, .key = aqr::key::unknown, .modifiers = {}, .text = "d"}));
    CHECK(text() == "abcd");
    CHECK(calls == 5);
    CHECK(!aqr::detail::dispatch_key(app.shown.content(), {.type = aqr::key_event_type::release, .key = aqr::key::unknown, .modifiers = {}, .text = "e"}));
    CHECK(text() == "abcd");
    CHECK(calls == 6);
    input.undo();
    CHECK(text() == "ab");
}

TEST_CASE("text_input.text_client_ranges") {
    aqr::signal<std::string> text = std::string("a\u00e9 e\u0301\U0001f642z");
    int changes = 0;
    const auto input = field(text)
                           .filter([](std::string_view value) { return value.find('!') == std::string_view::npos; })
                           .on_change([&](const std::string&) { ++changes; })
                           .focus();
    text_input_fixture app{aqr::column(input)};
    const auto editor = input.widget_node_as<aqr::text_editor_node<aqr::text_input_style>>();
    CHECK(editor->read_text({2, 10}) == "\u00e9 e\u0301");
    CHECK(editor->read_text({10, 2}) == "\u00e9 e\u0301");
    CHECK(editor->read_text({11, 100}) == "z");
    editor->select_text({10, 2});
    CHECK(editor->selected_text().anchor == 7);
    CHECK(editor->selected_text().caret == 1);
    editor->replace_text({2, 10}, "!");
    CHECK(text() == "a\u00e9 e\u0301\U0001f642z");
    CHECK(changes == 0);
    editor->replace_text({2, 10}, "Q\r\nR");
    CHECK(text() == "aQ R\U0001f642z");
    CHECK(changes == 1);
    input.undo();
    CHECK(text() == "a\u00e9 e\u0301\U0001f642z");
    CHECK(input.anchor() == 7);
    CHECK(input.caret() == 1);

    input.select(1, 3);
    CHECK(aqr::detail::dispatch_text_input(app.shown.content(), {.preedit = "ni", .preedit_cursor = std::pair{2uz, 2uz}}));
    CHECK(text() == "a\u00e9 e\u0301\U0001f642z");
    CHECK(aqr::detail::dispatch_text_input(app.shown.content(), {.commit = "\u4f60"}));
    CHECK(text() == "a\u4f60 e\u0301\U0001f642z");
    CHECK(input.caret() == 4);
    CHECK(input.anchor() == 4);
    input.undo();
    CHECK(text() == "a\u00e9 e\u0301\U0001f642z");
}

TEST_CASE("text_input.selection") {
    aqr::signal<std::string> text = std::string("hello world");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    app.key(aqr::key::home);
    app.key(aqr::key::right, {.shift = true});
    app.key(aqr::key::right, {.shift = true});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 2);
    CHECK(count_color(app.paint(), selection_color) == 1);
    CHECK(count_color(app.paint(), caret_color) == 0);

    app.key(aqr::key::right);
    CHECK(input.anchor() == 2);
    CHECK(input.caret() == 2);
    app.key(aqr::key::end, {.shift = true});
    app.type("!");
    CHECK(text() == "he!");

    app.key(aqr::key::a, {.control = true});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 3);
    app.type("new");
    CHECK(text() == "new");

    input.select(1, 100);
    CHECK(input.anchor() == 1);
    CHECK(input.caret() == 3);
    app.key(aqr::key::backspace);
    CHECK(text() == "n");
}

TEST_CASE("text_input.clipboard") {
    aqr::signal<std::string> text = std::string("copy me");
    aqr::signal shown = true;
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(aqr::when(shown, [input] { return input; }))};
    std::string clipboard;
    std::function<void(std::string)> pending;
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
        .request_clipboard_text = [&](std::function<void(std::string)> on_text) { pending = std::move(on_text); },
    });

    input.select(0, 4);
    app.key(aqr::key::c, {.control = true});
    CHECK(clipboard == "copy");
    CHECK(text() == "copy me");
    app.key(aqr::key::x, {.control = true});
    CHECK(text() == " me");

    app.key(aqr::key::end);
    app.key(aqr::key::v, {.control = true});
    CHECK(static_cast<bool>(pending));
    CHECK(text() == " me");
    pending("a\r\nb\nc");
    CHECK(text() == " mea b c");
    CHECK(input.caret() == text().size());

    app.key(aqr::key::insert, {.shift = true});
    shown.set(false);
    app.paint();
    pending("ignored");
    CHECK(text() == " mea b c");
}

TEST_CASE("text_input.signal_changes_clamp_caret") {
    aqr::signal<std::string> text = std::string("abcdef");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    app.key(aqr::key::end);
    app.key(aqr::key::home, {.shift = true});
    text.set("ab\u00e9");
    aqr::flush_updates();
    CHECK(input.caret() == 0);
    CHECK(input.anchor() == 4);
    input.select(2, 2);
    text.set("a\u00e9");
    aqr::flush_updates();
    CHECK(input.caret() == 1);
}

TEST_CASE("text_input.submit") {
    aqr::signal<std::string> text = std::string("query");
    std::string submitted;
    const auto input = field(text).on_submit([&](const std::string& value) { submitted = value; }).focus();
    text_input_fixture app{aqr::column(input)};
    CHECK(app.key(aqr::key::enter));
    CHECK(submitted == "query");
}

TEST_CASE("text_input.tab_moves_focus") {
    const auto first = field(std::string("1"));
    const auto second = field(std::string("2"));
    const auto third = field(std::string("3"));
    const auto middle = aqr::button("Middle");
    text_input_fixture app{aqr::column(first, middle, aqr::label("Skipped"), aqr::scroll_view(aqr::column(second)), aqr::layer(third))};
    CHECK(app.key(aqr::key::tab));
    CHECK(first.has_focus());
    CHECK(first.anchor() == 0);
    CHECK(first.caret() == 1);
    app.key(aqr::key::tab);
    CHECK(aqr::detail::element_access::node_of(middle)->focus_visible());
    app.key(aqr::key::tab);
    CHECK(second.has_focus());
    CHECK(!first.has_focus());
    app.key(aqr::key::tab);
    CHECK(third.has_focus());
    app.key(aqr::key::tab);
    CHECK(first.has_focus());
    app.key(aqr::key::tab, {.shift = true});
    CHECK(third.has_focus());
    CHECK(!app.key(aqr::key::tab, {.control = true}));

    text_input_fixture empty{aqr::column(aqr::label("Only"))};
    CHECK(!empty.key(aqr::key::tab));
}

TEST_CASE("text_input.focus_loss") {
    const auto input = field(std::string("text"));
    const auto other = aqr::button("Other");
    text_input_fixture app{aqr::column(input, other)};
    app.click({5, 5});
    CHECK(input.has_focus());
    CHECK(count_color(app.paint(), caret_color) == 1);

    CHECK(aqr::detail::set_window_focus(app.shown.content(), false));
    CHECK(!input.has_focus());
    CHECK(count_color(app.paint(), caret_color) == 0);
    CHECK(aqr::detail::set_window_focus(app.shown.content(), true));
    CHECK(input.has_focus());

    const auto on_other = std::ranges::find_if(std::views::iota(0, 300), [&](int y) { return static_cast<bool>(other.hit_test({5, static_cast<float>(y)})); });
    CHECK(*on_other < 300);
    app.click({5, static_cast<float>(*on_other)});
    CHECK(!input.has_focus());
}

TEST_CASE("text_input.unmount_clears_focus") {
    aqr::signal shown = true;
    const auto input = field(std::string("text"));
    text_input_fixture app{aqr::column(aqr::when(shown, [input] { return input; }))};
    app.key(aqr::key::tab);
    CHECK(input.has_focus());
    shown.set(false);
    app.paint();
    CHECK(!input.has_focus());
    CHECK(!aqr::detail::element_access::updates(app.shown.content())->focused.lock());
}

TEST_CASE("text_input.caret_blinks") {
    const auto input = field(std::string("text")).focus();
    text_input_fixture app{aqr::column(input)};
    CHECK(count_color(app.paint(), caret_color) == 1);
    const auto deadline = aqr::detail::next_timer_deadline();
    CHECK(deadline.has_value());

    if (!deadline) {
        return;
    }

    CHECK(aqr::detail::run_timers(*deadline));
    CHECK(app.updates()->needs_paint);
    CHECK(count_color(app.paint(), caret_color) == 0);
    aqr::detail::run_timers(*aqr::detail::next_timer_deadline());
    CHECK(count_color(app.paint(), caret_color) == 1);

    aqr::detail::run_timers(*aqr::detail::next_timer_deadline());
    app.type("s");
    CHECK(count_color(app.paint(), caret_color) == 1);

    aqr::detail::set_window_focus(app.shown.content(), false);
    CHECK(!aqr::detail::next_timer_deadline());

    aqr::system_preferences().input.set({.caret_blink_interval = std::chrono::milliseconds(0)});
    aqr::detail::set_window_focus(app.shown.content(), true);
    CHECK(!aqr::detail::next_timer_deadline());
    CHECK(count_color(app.paint(), caret_color) == 1);
    aqr::system_preferences().input.set({});
}

TEST_CASE("text_input.selection_colors") {
    if (!has_font()) {
        return;
    }

    constexpr aqr::color selected_text = aqr::rgb(0x0000ff);
    constexpr aqr::color inactive_selection = aqr::rgb(0x00ff80);
    aqr::theme colors = aqr::light_theme();
    colors.colors.selection = selection_color;
    colors.colors.selected_text = selected_text;
    colors.inactive_colors = colors.colors;
    colors.inactive_colors->selection = inactive_selection;
    const auto input = aqr::text_input(std::string("text")).focus();
    text_input_fixture app{aqr::themed(colors, input)};
    app.key(aqr::key::a, {.control = true});
    auto frame = app.paint();
    CHECK(count_color(frame, selection_color) == 1);
    CHECK(count_color(frame, selected_text) > 0);
    CHECK(aqr::detail::set_window_active(app.shown.root(), false));
    aqr::flush_updates();
    frame = app.paint();
    CHECK(count_color(frame, selection_color) == 0);
    CHECK(count_color(frame, inactive_selection) == 1);
    CHECK(aqr::detail::set_window_active(app.shown.root(), true));
    aqr::flush_updates();
    CHECK(count_color(app.paint(), selection_color) == 1);
}

TEST_CASE("text_input.mouse_places_caret") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("one two");
    const auto input = field(text);
    text_input_fixture app{aqr::column(input)};
    app.click({1, 5});
    CHECK(input.caret() == 0);
    app.click({190, 5});
    CHECK(input.caret() == text().size());

    app.click({10, 5});
    app.click({10, 5});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 3);
    app.click({10, 5});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == text().size());
}

TEST_CASE("text_input.drag_selects") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("drag over this");
    const auto input = field(text);
    text_input_fixture app{aqr::column(input)};
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = {1, 5}, .button = aqr::mouse_button::left});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::move, .position = {300, 5}});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = {300, 5}, .button = aqr::mouse_button::left});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == text().size());

    app.click({300, 5});
    app.click({1, 5});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = {300, 5}, .button = aqr::mouse_button::left, .modifiers = {.shift = true}});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = {300, 5}, .button = aqr::mouse_button::left});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == text().size());

    aqr::a11y::node described;
    aqr::detail::element_access::node_of(input)->describe_accessibility(described);
    const float inside_over = described.text->lines.front().carets[7];
    app.click({1, 5});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = {1, 5}, .button = aqr::mouse_button::left});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::move, .position = {inside_over, 5}});
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::release, .position = {inside_over, 5}, .button = aqr::mouse_button::left});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 9);
}

TEST_CASE("text_input.long_text_scrolls") {
    if (!has_font()) {
        return;
    }

    const auto input = field(std::string(200, 'x')).focus();
    const auto content = aqr::column(input);
    text_input_fixture app{content};
    input.measure(1);
    aqr::detail::element_access::arrange(input, {0, 0, 80, 30});
    app.key(aqr::key::end);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    input.paint(frame);
    const auto caret = std::ranges::find_if(frame.instances(), [](const auto& instance) { return text_input_same_color(instance.color, caret_color); });
    CHECK(caret != frame.instances().end());

    if (caret != frame.instances().end()) {
        CHECK(caret->rect[0] > 0);
        CHECK(caret->rect[0] < 80);
    }
}

TEST_CASE("text_input.placeholder") {
    aqr::signal<std::string> text = std::string();
    const auto placeholder = aqr::rgb(0x0000ff);
    const auto input = aqr::text_input(text).placeholder("Search").style(aqr::text_input_style{.placeholder = placeholder});
    CHECK(input.describe() == "text_input(\"\")");
    text_input_fixture app{aqr::column(input)};

    if (has_font()) {
        CHECK(count_color(app.paint(), placeholder) > 0);
    }

    text.set("x");
    CHECK(count_color(app.paint(), placeholder) == 0);
}

TEST_CASE("text_input.fixed_width") {
    const auto input = field(std::string("short"));
    const auto longer = field(std::string(500, 'x'));
    CHECK(input.measure(1).width == aqr::control_metrics{}.field_width);
    CHECK(longer.measure(1).width == aqr::control_metrics{}.field_width);
    CHECK(field(std::string()).style(aqr::text_input_style{.width = 50}).measure(1).width == 50);
}

TEST_CASE("text_input.undo_groups_typing") {
    aqr::signal<std::string> text = std::string();
    int changes = 0;
    const auto input = field(text).on_change([&](const std::string&) { ++changes; }).focus();
    text_input_fixture app{aqr::column(input)};

    for (const char* typed : {"o", "n", "e", " ", "t", "w", "o"}) {
        app.type(typed);
    }

    CHECK(text() == "one two");
    app.key(aqr::key::z, {.control = true});
    CHECK(text() == "one ");
    CHECK(input.caret() == 4);
    app.key(aqr::key::z, {.control = true});
    CHECK(text().empty());
    CHECK(changes == 9);
    app.key(aqr::key::z, {.shift = true, .control = true});
    CHECK(text() == "one ");
    app.key(aqr::key::y, {.control = true});
    CHECK(text() == "one two");
    app.key(aqr::key::y, {.control = true});
    CHECK(changes == 11);

    app.key(aqr::key::backspace);
    app.key(aqr::key::backspace);
    CHECK(text() == "one t");
    app.key(aqr::key::home);
    app.type("x");
    CHECK(text() == "xone t");
    input.undo();
    CHECK(text() == "one t");
    input.undo();
    CHECK(text() == "one two");
    input.redo();
    CHECK(text() == "one t");

    CHECK(input.caret() == 0);
    app.type("!");
    input.redo();
    CHECK(text() == "!one t");

    text.set("reset");
    aqr::flush_updates();
    input.undo();
    CHECK(text() == "reset");
}

TEST_CASE("text_input.undo_separates_paste_and_selection") {
    aqr::signal<std::string> text = std::string("abc");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = {},
        .request_clipboard_text = [](std::function<void(std::string)> on_text) { on_text("PASTE"); },
        .set_primary_selection_text = {},
        .request_primary_selection_text = {},
    });
    app.key(aqr::key::end);
    app.type("d");
    app.key(aqr::key::v, {.control = true});
    app.type("e");
    CHECK(text() == "abcdPASTEe");
    input.undo();
    CHECK(text() == "abcdPASTE");
    input.undo();
    CHECK(text() == "abcd");
    input.select(0, 2);
    app.type("z");
    CHECK(text() == "zcd");
    input.undo();
    CHECK(text() == "abcd");
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 2);
}

TEST_CASE("text_input.primary_selection") {
    aqr::signal<std::string> text = std::string("one two");
    const auto input = field(text);
    text_input_fixture app{aqr::column(input)};
    std::vector<std::string> published;
    std::function<void(std::string)> pending;
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = {},
        .request_clipboard_text = {},
        .set_primary_selection_text = [&](std::string value) { published.push_back(std::move(value)); },
        .request_primary_selection_text = [&](std::function<void(std::string)> on_text) { pending = std::move(on_text); },
    });
    app.click({5, 5});
    app.key(aqr::key::home);
    app.key(aqr::key::right, {.shift = true});
    app.key(aqr::key::right, {.shift = true});
    app.key(aqr::key::left, {.shift = true});
    app.key(aqr::key::right, {.shift = true});
    CHECK((published == std::vector<std::string>{"o", "on", "o", "on"}));

    if (has_font()) {
        app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = {190, 5}, .button = aqr::mouse_button::middle});
        CHECK(static_cast<bool>(pending));

        if (pending) {
            pending("!");
        }

        CHECK(text() == "one two!");
    }
}

TEST_CASE("text_input.input_method") {
    aqr::signal<std::string> text = std::string("ab");
    const auto input = field(text);
    text_input_fixture app{aqr::column(input)};
    const auto root = app.shown.content();
    CHECK(!aqr::detail::input_method_state(root));
    app.click({5, 5});
    app.key(aqr::key::end);
    const auto state = aqr::detail::input_method_state(root);
    CHECK(state.has_value());

    if (!state) {
        return;
    }

    CHECK(state->surrounding_text == "ab");
    CHECK(state->cursor == 2);
    CHECK(state->anchor == 2);
    CHECK(state->caret.height > 0);

    CHECK(aqr::detail::dispatch_text_input(root, {.preedit = "ni", .preedit_cursor = std::pair{2uz, 2uz}}));
    CHECK(text() == "ab");
    const auto composing = aqr::detail::input_method_state(root);

    if (has_font() && composing) {
        CHECK(composing->caret.x > state->caret.x);
    }

    CHECK(count_color(app.paint(), caret_color) == 1);

    aqr::detail::dispatch_text_input(root, {.commit = "\u4f60"});
    CHECK(text() == "ab\u4f60");
    CHECK(input.caret() == 5);

    aqr::detail::dispatch_text_input(root, {.delete_before = 1, .delete_after = 0, .commit = "c"});
    CHECK(text() == "abc");
    aqr::detail::dispatch_text_input(root, {.delete_before = 1, .delete_after = 5, .commit = {}});
    CHECK(text() == "ab");

    aqr::detail::dispatch_text_input(root, {.preedit = "x"});
    CHECK(count_color(app.paint(), caret_color) == 0);
    aqr::detail::set_window_focus(root, false);
    CHECK(!aqr::detail::input_method_state(root));
    aqr::detail::set_window_focus(root, true);
    CHECK(count_color(app.paint(), caret_color) == 1);
    CHECK(text() == "ab");
}

TEST_CASE("text_input.text_context_offsets") {
    const aqr::text_input_state state{
        .surrounding_text = "\u00e9\U0001f642",
        .cursor = 6,
        .anchor = 10,
        .context_offset = 4,
    };
    CHECK(state.cursor_in_context() == 2);
    CHECK(state.anchor_in_context() == 6);
    CHECK_ABORTS({ auto invalid = aqr::text_input_state(state); invalid.cursor = 3;
        invalid.cursor_in_context(); });
    CHECK_ABORTS({ auto invalid = aqr::text_input_state(state); invalid.anchor = 11;
        invalid.anchor_in_context(); });
}

TEST_CASE("text_input.filter") {
    aqr::signal<std::string> text = std::string("12");
    std::vector<std::string> changes;
    const auto input = field(text)
                           .filter([](std::string_view value) { return std::ranges::all_of(value, [](char digit) { return digit >= '0' && digit <= '9'; }); })
                           .on_change([&](const std::string& value) { changes.push_back(value); })
                           .focus();
    text_input_fixture app{aqr::column(input)};
    CHECK(app.type("x"));
    CHECK(text() == "12");
    CHECK(changes.empty());
    app.key(aqr::key::end);
    app.type("3");
    app.key(aqr::key::backspace);
    app.key(aqr::key::backspace);
    CHECK(text() == "1");
    CHECK(changes == std::vector<std::string>{"123", "12", "1"});
    text.set("ab");
    aqr::flush_updates();
    CHECK(input.describe() == R"(text_input("ab"))");
}

aqr::text_area area(aqr::signal<std::string> text, std::size_t min_rows = 1, std::size_t max_rows = 4) {
    return aqr::text_area(std::move(text)).style([min_rows, max_rows]() {
        return aqr::text_area_style{.min_rows = min_rows, .max_rows = max_rows, .selection = selection_color, .caret = caret_color};
    });
}

std::optional<aqr::rect> caret_of(const aqr::canvas& frame) {
    const auto found = std::ranges::find_if(frame.instances(), [](const auto& instance) { return text_input_same_color(instance.color, caret_color); });

    if (found == frame.instances().end()) {
        return std::nullopt;
    }

    return aqr::rect{found->rect[0], found->rect[1], found->rect[2], found->rect[3]};
}

TEST_CASE("text_input.click_commits_preedit") {
    aqr::signal<std::string> text = std::string("ab");
    int changes = 0;
    const auto input = field(text).on_change([&](const std::string&) { ++changes; });
    text_input_fixture app{aqr::column(input)};
    const auto root = app.shown.content();
    app.click({150, 5});
    const auto before = aqr::detail::input_method_state(root);
    CHECK(aqr::detail::dispatch_text_input(root, {.preedit = "ni", .preedit_cursor = std::pair{2uz, 2uz}}));
    CHECK(text() == "ab");

    app.click({1, 5});
    CHECK(text() == "abni");
    CHECK(changes == 1);
    CHECK(input.caret() == 0);
    CHECK(input.anchor() == 0);
    const auto after = aqr::detail::input_method_state(root);
    CHECK((before && after && after->resets == before->resets + 1 && after->surrounding_text == "abni"));
    app.click({150, 5});
    const auto again = aqr::detail::input_method_state(root);
    CHECK((again && after && again->resets == after->resets));
    input.undo();
    CHECK(text() == "ab");
}

TEST_CASE("text_input.area_input_method_context") {
    aqr::signal<std::string> text = std::string(3000, 'a') + std::string(3000, 'b');
    const auto input = area(text).focus();
    text_input_fixture app{aqr::column(input)};
    input.select(3000, 3000);
    const auto state = aqr::detail::input_method_state(app.shown.content());
    CHECK(state.has_value());

    if (!state) {
        return;
    }

    CHECK(state->surrounding_text == std::string(1000, 'a') + std::string(1000, 'b'));
    CHECK(state->context_offset == 2000);
    CHECK(state->cursor == 3000);
    CHECK(state->anchor == 3000);
    CHECK(state->cursor_in_context() == 1000);
    CHECK(state->anchor_in_context() == 1000);
    aqr::detail::dispatch_text_input(app.shown.content(), {.delete_before = 2, .delete_after = 0, .commit = "c"});
    CHECK(text() == std::string(2998, 'a') + "c" + std::string(3000, 'b'));
}

TEST_CASE("text_input.area_multibyte_context") {
    const std::string original = std::string(999, 'a') + "\u00e9" + std::string(1998, 'b') + "\U0001f642" + std::string(1000, 'c');
    aqr::signal<std::string> text = original;
    const auto input = area(text).focus();
    text_input_fixture app{aqr::column(input)};
    input.select(2002, 2000);
    const auto state = aqr::detail::input_method_state(app.shown.content());
    CHECK(state.has_value());

    if (!state) {
        return;
    }

    CHECK(state->surrounding_text == "\u00e9" + std::string(1998, 'b'));
    CHECK(state->context_offset == 999);
    CHECK(state->cursor == 2000);
    CHECK(state->anchor == 2002);
    CHECK(state->cursor_in_context() == 1001);
    CHECK(state->anchor_in_context() == 1003);
    CHECK(aqr::detail::dispatch_text_input(app.shown.content(), {.delete_before = 1, .delete_after = 1, .commit = "\u4f60"}));
    std::string expected = original;
    expected.replace(1999, 2, "\u4f60");
    CHECK(text() == expected);
    CHECK(input.caret() == 2002);
    CHECK(input.anchor() == 2002);

    input.select(3002, 3002);
    CHECK(aqr::detail::dispatch_text_input(app.shown.content(), {.delete_after = std::numeric_limits<std::size_t>::max()}));
    CHECK(input.caret() == 3000);
    CHECK(text() == expected.substr(0, 3000));
}

TEST_CASE("text_input.area_lines") {
    aqr::signal<std::string> text = std::string("abc");
    const auto input = area(text).focus();
    CHECK(input.describe() == R"(text_area("abc"))");
    text_input_fixture app{aqr::column(input)};
    CHECK(input.caret() == 0);
    CHECK(input.anchor() == 0);
    app.key(aqr::key::end);
    CHECK(app.key(aqr::key::enter));
    app.type("abc");
    CHECK(text() == "abc\nabc");

    if (!has_font()) {
        return;
    }

    app.key(aqr::key::up);
    CHECK(input.caret() == 3);
    app.key(aqr::key::left);
    app.key(aqr::key::down);
    CHECK(input.caret() == 6);
    app.key(aqr::key::home);
    CHECK(input.caret() == 4);
    app.key(aqr::key::end, {.shift = true});
    CHECK(input.anchor() == 4);
    CHECK(input.caret() == 7);
    app.key(aqr::key::home, {.control = true});
    CHECK(input.caret() == 0);
    CHECK(input.anchor() == 0);
    app.key(aqr::key::end, {.control = true});
    CHECK(input.caret() == 7);
    app.key(aqr::key::down);
    CHECK(input.caret() == 7);
    app.key(aqr::key::up);
    app.key(aqr::key::up);
    CHECK(input.caret() == 0);

    text.set("abcdef\na\nabcdef");
    aqr::flush_updates();
    input.select(5, 5);
    app.key(aqr::key::down);
    CHECK(input.caret() == 8);
    app.key(aqr::key::down);
    CHECK(input.caret() == 14);
    text.set("ab\n\ncd");
    aqr::flush_updates();
    input.select(1, 1);
    app.key(aqr::key::down);
    CHECK(input.caret() == 3);
    app.key(aqr::key::down);
    CHECK(input.caret() == 5);
    app.paint();
    const float row = aqr::paragraph(*aqr::font::find(aqr::default_theme().font_family), "x", aqr::default_theme().font_size).height();
    app.click({100, aqr::control_metrics{}.field_padding.top + row * 1.5f});
    CHECK(input.caret() == 3);

    text.set("abcdef\na\nabcdef");
    aqr::flush_updates();
    app.key(aqr::key::page_up);
    CHECK(input.caret() == 0);
}

TEST_CASE("text_input.area_tab_and_submit") {
    aqr::signal<std::string> text = std::string();
    std::string submitted;
    const auto input = area(text).on_submit([&](const std::string& value) { submitted = value; }).focus();
    const auto next = field(std::string("next"));
    text_input_fixture app{aqr::column(input, next)};
    CHECK(app.key(aqr::key::tab));
    CHECK(text() == "\t");
    CHECK(input.has_focus());
    CHECK(app.key(aqr::key::enter, {.control = true}));
    CHECK(submitted == "\t");
    CHECK(text() == "\t");
    CHECK(app.key(aqr::key::tab, {.control = true}));
    CHECK(next.has_focus());
    CHECK(app.key(aqr::key::tab, {.shift = true}));
    CHECK(input.has_focus());
    CHECK(app.key(aqr::key::tab, {.shift = true}));
    CHECK(next.has_focus());

    const auto plain = area(std::string()).accepts_tab(false).focus();
    text_input_fixture other{aqr::column(plain, field(std::string()))};
    CHECK(other.key(aqr::key::tab));
    CHECK(!plain.has_focus());
    plain.focus();
    CHECK(!other.key(aqr::key::enter, {.control = true}));
    CHECK(!other.key(aqr::key::tab, {.control = true}));
}

TEST_CASE("text_input.area_paste_keeps_lines") {
    aqr::signal<std::string> text = std::string();
    const auto input = area(text).focus();
    text_input_fixture app{aqr::column(input)};
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = {},
        .request_clipboard_text = [](std::function<void(std::string)> on_text) { on_text("a\r\nb\rc\nd"); },
    });
    app.key(aqr::key::v, {.control = true});
    CHECK(text() == "a\nb\nc\nd");

    if (!has_font()) {
        return;
    }

    app.paint();
    const float row = aqr::paragraph(*aqr::font::find(aqr::default_theme().font_family), "x", aqr::default_theme().font_size).height();
    const aqr::point second{20, aqr::control_metrics{}.field_padding.top + row * 1.5f};
    app.click(second);
    CHECK(input.caret() >= 2);
    CHECK(input.caret() <= 3);
    app.click(second);
    app.click(second);
    CHECK(input.anchor() == 2);
    CHECK(input.caret() == 3);
}

std::optional<aqr::rect> caret_in(const aqr::widget& input, aqr::rect bounds) {
    input.measure(1);
    aqr::detail::element_access::arrange(input, bounds);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    input.paint(frame);
    return caret_of(frame);
}

TEST_CASE("text_input.area_grows_and_scrolls") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("one");
    const auto input = area(text, 1, 3).focus();
    text_input_fixture app{aqr::column(input)};
    const float padding = aqr::control_metrics{}.field_padding.top + aqr::control_metrics{}.field_padding.bottom;
    const float one = input.measure(1).height;
    const float row = one - padding;
    CHECK(row > 0);

    app.key(aqr::key::end);
    app.key(aqr::key::enter);
    CHECK(app.updates()->needs_layout);
    CHECK(input.measure(1).height == one + row);

    for (int line = 0; line < 5; ++line) {
        app.key(aqr::key::enter);
    }

    const float height = input.measure(1).height;
    CHECK(height == one + 2 * row);
    const auto bottom = caret_in(input, {0, 0, 200, height});
    CHECK((bottom && bottom->y > height / 2 && bottom->y + bottom->height <= height));

    const aqr::point inside{20, 20};
    CHECK(app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::scroll, .position = inside, .scroll = {0, -1000}}));
    CHECK(!app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::scroll, .position = inside, .scroll = {0, -10}}));
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    input.paint(frame);
    const auto hidden = caret_of(frame);
    CHECK((!hidden || hidden->y > height));
    const auto rearranged = caret_in(input, {0, 0, 200, height});
    CHECK((!rearranged || rearranged->y > height));
    CHECK(app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::scroll, .position = inside, .scroll = {0, 10}}));
}

TEST_CASE("text_input.area_wrapping") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("one two three four five six seven eight");
    const auto input = area(text, 1, 10).style([]() {
        return aqr::text_area_style{.width = 120, .min_rows = 1, .max_rows = 10, .caret = caret_color};
    });
    text_input_fixture app{aqr::column(input)};
    const float single = area(std::string("one"), 1, 10).measure(1).height;
    const float wrapped = input.measure(1).height;
    CHECK(wrapped > 2 * single - 10);
    const aqr::rect bounds{0, 0, 120, wrapped};

    input.focus();
    input.select(0, 0);
    caret_in(input, bounds);
    app.key(aqr::key::end);
    CHECK(input.caret() > 0);
    CHECK(input.caret() < text().size());
    const auto at_end = caret_in(input, bounds);
    CHECK((at_end && at_end->y < single && at_end->x > 50));
    app.key(aqr::key::home);
    CHECK(input.caret() == 0);
    app.key(aqr::key::end);
    app.key(aqr::key::down);
    const auto below = caret_in(input, bounds);
    CHECK((below && at_end && below->y > at_end->y && below->y < at_end->y + 1.5f * (single - 10)));

    const auto flat = input.wrap(false);
    CHECK(flat.describe() == R"(text_area("one two three four five six seven eight", no wrap))");
    CHECK(flat.measure(1).height == single);
    app.key(aqr::key::end, {.control = true});
    CHECK(input.caret() == text().size());
    const auto scrolled = caret_in(input, {0, 0, 120, single});
    CHECK((scrolled && scrolled->x > 0 && scrolled->x < 120));
}

TEST_CASE("text_input.area_wheel_leaves_caret") {
    if (!has_font()) {
        return;
    }

    std::string lines;

    for (int line = 0; line < 60; ++line) {
        lines += std::format("line {}\n", line);
    }

    aqr::signal<std::string> text = lines;
    const auto input = area(text, 1, 10).focus();
    text_input_fixture app{aqr::column(input)};
    app.key(aqr::key::end, {.control = true});
    const auto bottom = caret_of(app.paint());
    CHECK((bottom && bottom->y > 0 && bottom->y < 300));
    CHECK(app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::scroll, .position = {20, 20}, .scroll = {0, -10000}}));

    for (int frame = 0; frame < 3; ++frame) {
        // An empty input method event models the compositor response to a new caret rectangle.
        aqr::detail::dispatch_text_input(app.shown.content(), {});
        aqr::flush_updates();
        const auto shown = caret_of(app.paint());
        CHECK((!shown || shown->y > 300));
    }

    CHECK(input.caret() == text().size());
}

TEST_CASE("text_input.area_bar_drags") {
    if (!has_font()) {
        return;
    }

    std::string lines;

    for (int line = 0; line < 60; ++line) {
        lines += std::format("line {}\n", line);
    }

    constexpr aqr::color idle = aqr::rgb(0x010203);
    constexpr aqr::color hover = aqr::rgb(0x040506);
    constexpr aqr::color pressed = aqr::rgb(0x070809);
    constexpr aqr::color track = aqr::rgb(0x0a0b0c);
    const auto input = aqr::text_area(lines).style(aqr::text_area_style{.max_rows = 10, .bar = idle, .hover_bar = hover, .pressed_bar = pressed, .bar_track = track});
    text_input_fixture app{aqr::column(input)};
    const auto thumb = [&](aqr::color fill) -> std::optional<aqr::rect> {
        const auto frame = app.paint();
        const auto found = std::ranges::find_if(frame.instances(), [&](const auto& instance) { return text_input_same_color(instance.color, fill); });

        if (found == frame.instances().end()) {
            return std::nullopt;
        }

        return aqr::rect{found->rect[0], found->rect[1], found->rect[2], found->rect[3]};
    };
    const auto mouse = [&](aqr::mouse_event_type type, aqr::point position) {
        return app.mouse.dispatch(app.shown.content(), {.type = type, .position = position, .button = aqr::mouse_button::left});
    };
    const auto start = thumb(idle);
    CHECK((start && start->y < 10));

    if (!start) {
        return;
    }

    const aqr::point grab{start->x + start->width / 2, start->y + start->height / 2};
    mouse(aqr::mouse_event_type::move, grab);
    const auto wide = thumb(hover);
    CHECK((wide && wide->width > start->width && thumb(track).has_value()));
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);

    mouse(aqr::mouse_event_type::press, grab);
    CHECK(thumb(pressed).has_value());
    mouse(aqr::mouse_event_type::move, {grab.x, grab.y + 40});
    mouse(aqr::mouse_event_type::release, {grab.x, grab.y + 40});
    const auto dragged = thumb(hover);
    CHECK((dragged && std::abs(dragged->y - (start->y + 40)) < 0.5f));
    CHECK(input.caret() == 0);
    CHECK(input.anchor() == 0);

    if (!dragged) {
        return;
    }

    const aqr::point below{grab.x, dragged->y + dragged->height + 5};
    mouse(aqr::mouse_event_type::press, below);
    mouse(aqr::mouse_event_type::release, below);
    const auto paged = thumb(hover);
    CHECK((paged && paged->y > dragged->y));

    mouse(aqr::mouse_event_type::move, {20, 20});
    CHECK(app.mouse.cursor() == aqr::cursor_shape::text);
    CHECK(thumb(idle).has_value());
}

TEST_CASE("text_input.read_only") {
    aqr::signal<std::string> text = std::string("one two");
    aqr::signal read_only = true;
    std::vector<std::string> changes;
    const auto input = field(text).read_only(read_only).on_change([&](const std::string& value) { changes.push_back(value); });
    const auto next = field(std::string("next"));
    text_input_fixture app{aqr::column(input, next)};
    std::string clipboard;
    std::vector<std::string> published;
    int requests = 0;
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
        .request_clipboard_text = [&](std::function<void(std::string)>) { ++requests; },
        .set_primary_selection_text = [&](std::string value) { published.push_back(std::move(value)); },
        .request_primary_selection_text = [&](std::function<void(std::string)>) { ++requests; },
    });
    CHECK(input.describe() == R"(text_input("one two", read only))");

    app.click({5, 5});
    CHECK(input.has_focus());
    app.key(aqr::key::home);
    app.key(aqr::key::right, {.shift = true, .control = true});
    CHECK(input.anchor() == 0);
    CHECK(input.caret() == 3);
    CHECK((published == std::vector<std::string>{"one"}));
    app.key(aqr::key::c, {.control = true});
    CHECK(clipboard == "one");

    clipboard.clear();
    app.type("x");
    app.key(aqr::key::backspace);
    app.key(aqr::key::del);
    app.key(aqr::key::x, {.control = true});
    app.key(aqr::key::del, {.shift = true});
    app.key(aqr::key::v, {.control = true});
    app.key(aqr::key::insert, {.shift = true});
    app.key(aqr::key::z, {.control = true});
    CHECK(clipboard.empty());
    CHECK(requests == 0);
    app.mouse.dispatch(app.shown.content(), {.type = aqr::mouse_event_type::press, .position = {5, 5}, .button = aqr::mouse_button::middle});
    CHECK(requests == 0);
    CHECK(text() == "one two");
    CHECK(changes.empty());

    const auto root = app.shown.content();
    CHECK(!aqr::detail::input_method_state(root));
    aqr::detail::dispatch_text_input(root, {.preedit = "ni"});
    aqr::detail::dispatch_text_input(root, {.commit = "x"});
    aqr::detail::dispatch_text_input(root, {.delete_before = 1, .delete_after = 0, .commit = {}});
    CHECK(text() == "one two");
    CHECK(changes.empty());

    text.set("three");
    aqr::flush_updates();
    CHECK(input.describe() == R"(text_input("three", read only))");

    read_only.set(false);
    aqr::flush_updates();
    CHECK(input.describe() == R"(text_input("three"))");
    CHECK(aqr::detail::input_method_state(root).has_value());
    app.key(aqr::key::end);
    app.type("!");
    CHECK(text() == "three!");
    input.undo();
    CHECK(text() == "three");

    app.type("?");
    read_only.set(true);
    aqr::flush_updates();
    input.undo();
    CHECK(text() == "three?");
    read_only.set(false);
    aqr::flush_updates();
    input.undo();
    CHECK(text() == "three");

    aqr::detail::dispatch_text_input(root, {.preedit = "ni"});
    read_only.set(true);
    aqr::flush_updates();
    read_only.set(false);
    aqr::flush_updates();
    aqr::detail::dispatch_text_input(root, {.commit = "x"});
    CHECK(text() == "threex");
}

TEST_CASE("text_input.area_read_only") {
    aqr::signal<std::string> text = std::string("a\nb");
    const auto input = area(text).read_only().focus();
    const auto next = field(std::string("next"));
    text_input_fixture app{aqr::column(input, next)};
    CHECK(input.describe() == R"(text_area("a\nb", read only))");
    app.key(aqr::key::down);
    CHECK(input.caret() == 2);
    app.key(aqr::key::enter);
    app.type("x");
    CHECK(text() == "a\nb");
    CHECK(app.key(aqr::key::tab));
    CHECK(next.has_focus());
    CHECK(text() == "a\nb");
}

TEST_CASE("text_input.bidi_input") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("ab \u05d0\u05d1 cd");
    const auto input = field(text).focus();
    text_input_fixture app{aqr::column(input)};
    const auto editor = input.widget_node_as<aqr::detail::text_input_node>();
    input.select(0, 0);

    std::vector<std::size_t> offsets;
    float x = editor->caret_rect().x;

    for (int step = 0; step < 8; ++step) {
        CHECK(app.key(aqr::key::right));
        CHECK(editor->caret_rect().x > x);
        x = editor->caret_rect().x;
        offsets.push_back(input.caret());
    }

    CHECK((offsets == std::vector<std::size_t>{1, 2, 3, 5, 3, 8, 9, 10}));
    CHECK(app.key(aqr::key::right));
    CHECK(input.caret() == 10);

    for (int step = 0; step < 8; ++step) {
        app.key(aqr::key::left);
        CHECK(editor->caret_rect().x < x);
        x = editor->caret_rect().x;
    }

    CHECK(input.caret() == 0);
    input.select(1, 5);
    CHECK(count_color(app.paint(), selection_color) == 2);
    app.key(aqr::key::left);
    CHECK(input.caret() == 1);
    CHECK(input.anchor() == 1);

    text.set("\u05d0\u05d1 \u05d2");
    aqr::flush_updates();
    app.paint();
    input.select(0, 0);
    const float right_edge = editor->caret_rect().x;
    CHECK(right_edge > editor->text_bounds().x + editor->text_bounds().width / 2);
    CHECK(app.key(aqr::key::right));
    CHECK(input.caret() == 0);
    app.key(aqr::key::left);
    CHECK(input.caret() == 2);
    CHECK(editor->caret_rect().x < right_edge);
    app.key(aqr::key::left, {.control = true});
    CHECK(input.caret() == 4);
    app.key(aqr::key::right, {.shift = true});
    CHECK(input.caret() == 2);
    CHECK(input.anchor() == 4);

    const auto forced = field(aqr::signal<std::string>(std::string("abc"))).direction(aqr::text_direction::right_to_left);
    text_input_fixture other{aqr::column(forced)};
    const auto forced_editor = forced.widget_node_as<aqr::detail::text_input_node>();
    CHECK(forced_editor->caret_rect().x > forced_editor->text_bounds().x + forced_editor->text_bounds().width / 2);
}

TEST_CASE("text_input.bidi_area") {
    if (!has_font()) {
        return;
    }

    aqr::signal<std::string> text = std::string("\u05d0\u05d1\nab");
    const auto input = area(text).focus();
    text_input_fixture app{aqr::column(input)};
    const auto editor = input.widget_node_as<aqr::detail::text_area_node>();
    const aqr::rect area = editor->text_bounds();
    input.select(0, 0);
    CHECK(editor->caret_rect().x > area.x + area.width / 2);
    input.select(5, 5);
    CHECK(editor->caret_rect().x < area.x + area.width / 2);

    input.select(0, 0);
    app.key(aqr::key::left);
    CHECK(input.caret() == 2);
    app.key(aqr::key::left);
    CHECK(input.caret() == 4);
    app.key(aqr::key::left);
    CHECK(input.caret() == 5);
    app.key(aqr::key::left);
    CHECK(input.caret() == 4);
    app.key(aqr::key::home);
    CHECK(input.caret() == 0);
}

using range_list = std::vector<aqr::styled_range>;
constexpr aqr::span_style bold{.weight = aqr::font_weight::bold};
constexpr aqr::span_style italic{.italic = true};
constexpr aqr::span_style underline{.underline = true};

aqr::span_style with(aqr::span_style style, const auto& change) {
    change(style);
    return style;
}

TEST_CASE("text_input.styled_text") {
    aqr::styled_text doc{.text = "Hello world", .ranges = {{0, 5, bold}}};
    doc.replace(5, 5, "!!", italic);
    CHECK(doc.text == "Hello!! world");
    CHECK(doc.ranges == range_list{{0, 5, bold}, {5, 7, italic}});
    doc.replace(3, 6, "", {});
    CHECK(doc.text == "Hel! world");
    CHECK(doc.ranges == range_list{{0, 3, bold}, {3, 4, italic}});
    CHECK(doc.style_at(2) == bold);
    CHECK(doc.style_at(3) == italic);
    CHECK(doc.style_at(4) == aqr::span_style{});

    doc.restyle(1, 6, [](aqr::span_style& next) { next.underline = true; });
    const auto bold_underline = with(bold, [](auto& next) { next.underline = true; });
    const auto italic_underline = with(italic, [](auto& next) { next.underline = true; });
    CHECK(doc.ranges == range_list{{0, 1, bold}, {1, 3, bold_underline}, {3, 4, italic_underline}, {4, 6, underline}});

    const aqr::styled_text part = doc.slice(2, 5);
    CHECK(part.text == "l! ");
    CHECK(part.ranges == range_list{{0, 1, bold_underline}, {1, 2, italic_underline}, {2, 3, underline}});
    CHECK(part.to_rich_text().spans().size() == 3);
    CHECK(part.to_rich_text().spans()[1].style == italic_underline);

    aqr::styled_text pasted_into{.text = "ab", .ranges = {{0, 2, italic}}};
    pasted_into.replace(1, 1, part);
    CHECK(pasted_into.text == "al! b");
    CHECK(pasted_into.ranges == range_list{{0, 1, italic}, {1, 2, bold_underline}, {2, 3, italic_underline}, {3, 4, underline}, {4, 5, italic}});

    doc.restyle(0, doc.text.size(), [](aqr::span_style& next) { next = {}; });
    CHECK(doc.ranges.empty());
    doc.restyle(0, 2, [](aqr::span_style& next) { next = bold; });
    doc.restyle(2, 4, [](aqr::span_style& next) { next = bold; });
    CHECK(doc.ranges == range_list{{0, 4, bold}});
}

TEST_CASE("text_input.rich_text_area") {
    if (!has_font()) {
        return;
    }

    aqr::signal<aqr::styled_text> note{aqr::styled_text{.text = "Hello", .ranges = {}}};
    aqr::rich_text_controller format;
    const auto editor = aqr::rich_text_area(note).controller(format).focus();
    text_input_fixture app{aqr::column(editor)};
    CHECK(editor.describe() == R"(rich_text_area("Hello", 0 styles))");
    CHECK(!format.bold());
    CHECK(format.format().weight == aqr::default_theme().font_weight);

    app.key(aqr::key::end);
    app.key(aqr::key::b, {.control = true});
    CHECK(format.bold());
    CHECK(note().ranges.empty());
    app.type(" you");
    CHECK(note().text == "Hello you");
    CHECK(note().ranges == range_list{{5, 9, bold}});
    app.type("!");
    CHECK(note().ranges == range_list{{5, 10, bold}});

    editor.select(0, 5);
    CHECK(!format.bold());
    format.toggle_italic();
    CHECK(note().ranges == range_list{{0, 5, italic}, {5, 10, bold}});
    CHECK(format.italic());
    app.key(aqr::key::u, {.control = true});
    CHECK(note().ranges == range_list{{0, 5, with(italic, [](auto& next) { next.underline = true; })}, {5, 10, bold}});
    format.clear_formatting();
    CHECK(note().ranges == range_list{{5, 10, bold}});
    app.key(aqr::key::z, {.control = true});
    app.key(aqr::key::z, {.control = true});
    CHECK(note().ranges == range_list{{0, 5, italic}, {5, 10, bold}});
    app.key(aqr::key::z, {.control = true});
    CHECK(note().ranges == range_list{{5, 10, bold}});

    note.set(aqr::styled_text{.text = "Plain", .ranges = {{0, 5, underline}}});
    aqr::flush_updates();
    CHECK(editor.describe() == R"(rich_text_area("Plain", 1 styles))");
    app.key(aqr::key::end);
    CHECK(format.underline());
    app.type("!");
    CHECK(note().ranges == range_list{{0, 6, underline}});

    {
        aqr::a11y::node described;
        aqr::detail::element_access::node_of(editor)->describe_accessibility(described);
        CHECK((described.text && described.text->attribute_runs.size() == 1 && described.text->attribute_runs.front().end == 6));
    }

    constexpr aqr::color red{1, 0, 0, 1};
    editor.select(0, 2);
    format.set_fill(red);
    editor.select(6, 6);
    aqr::flush_updates();
    CHECK(count_color(app.paint(), red) >= 2);
}

TEST_CASE("text_input.rich_text_clipboard") {
    if (!has_font()) {
        return;
    }

    aqr::signal<aqr::styled_text> note{aqr::styled_text{.text = "say hi", .ranges = {{4, 6, bold}}}};
    const auto editor = aqr::rich_text_area(note).focus();
    text_input_fixture app{aqr::column(editor)};
    std::string clipboard;
    std::function<void(std::string)> pending;
    app.updates()->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string value) { clipboard = std::move(value); },
        .request_clipboard_text = [&](std::function<void(std::string)> on_text) { pending = std::move(on_text); },
    });

    editor.select(3, 6);
    app.key(aqr::key::c, {.control = true});
    CHECK(clipboard == " hi");
    app.key(aqr::key::home);
    app.key(aqr::key::v, {.control = true});
    pending(clipboard);
    CHECK(note().text == " hisay hi");
    CHECK(note().ranges == range_list{{1, 3, bold}, {7, 9, bold}});
    app.key(aqr::key::v, {.control = true});
    pending("from elsewhere ");
    CHECK((note().text.starts_with(" hifrom elsewhere say") && note().ranges.size() == 2));
}
