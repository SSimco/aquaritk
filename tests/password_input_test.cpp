#include <catch2/catch_test_macros.hpp>

import std;
import aqr;
import aqr.widgets;
import aqr.controls;

namespace {

struct password_fixture {
    aqr::signal<std::string> value;
    aqr::signal<bool> reveal = false;
    aqr::password_input input;
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;

    explicit password_fixture(std::string text = {})
        : value(std::move(text)), input(aqr::password_input(value).reveal(reveal).focus()),
          shown(aqr::window(input).padding(aqr::insets{})) {
        paint();
        input.select(value().size(), value().size());
    }

    aqr::canvas paint(float scale = 1) {
        aqr::flush_updates();
        aqr::canvas frame(atlas, scale);
        aqr::paint_window(shown, {400, 200}, frame);
        return frame;
    }

    aqr::detail::text_input_node& editor() const {
        return *input.widget_node_as<aqr::detail::text_input_node>();
    }

    bool key(aqr::key key, aqr::key_modifiers modifiers = {}, std::string text = {}) {
        return aqr::detail::dispatch_key(shown.content(), {.key = key, .modifiers = modifiers, .text = std::move(text)});
    }

    bool type(std::string text) { return key(aqr::key::unknown, {}, std::move(text)); }

    bool compose(aqr::text_input_event event) { return aqr::detail::dispatch_text_input(shown.content(), event); }

    aqr::a11y::node accessible() const {
        aqr::a11y::node result;
        aqr::detail::element_access::node_of(input)->describe_accessibility(result);
        return result;
    }

    bool action(aqr::a11y::action action, std::size_t anchor = 0, std::size_t caret = 0, std::string text = {}) {
        return aqr::detail::element_access::node_of(input)->accessibility_action({.action = action, .anchor = anchor, .caret = caret, .text = std::move(text)});
    }

    void click(aqr::point at, aqr::mouse_button button = aqr::mouse_button::left) {
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::press, .position = at, .button = button});
        mouse.dispatch(shown.content(), {.type = aqr::mouse_event_type::release, .position = at, .button = button});
    }
};

}

TEST_CASE("password_input.unicode_editing") {
    password_fixture app{"a\u00e9e\u0301\U0001f469\u200d\U0001f4bbz"};
    CHECK(app.editor().display_text() == "\u2022\u2022\u2022\u2022\u2022");
    CHECK(app.accessible().text->value == "\u2022\u2022\u2022\u2022\u2022");
    CHECK(app.key(aqr::key::left));
    CHECK(app.input.caret() == 17);
    CHECK(app.key(aqr::key::left));
    CHECK(app.input.caret() == 6);
    CHECK(app.key(aqr::key::backspace));
    CHECK(app.value() == "a\u00e9\U0001f469\u200d\U0001f4bbz");
    CHECK(app.input.caret() == 3);
    CHECK(app.key(aqr::key::del));
    CHECK(app.value() == "a\u00e9z");
    CHECK(app.editor().display_text() == "\u2022\u2022\u2022");

    app.value.set("\u05d0\u05d1\u05d2");
    app.paint();
    app.input.select(0, 0);
    CHECK(app.key(aqr::key::right));
    CHECK(app.input.caret() == 2);
    CHECK(app.editor().display_text() == "\u2022\u2022\u2022");
}

TEST_CASE("password_input.reveal_preserves_edit_state") {
    password_fixture app{"a\u00e9z"};
    int changes = 0;
    app.input.on_change([&](const std::string&) { ++changes; });
    app.input.select(1, 3);
    CHECK(app.compose({.preedit = "e\u0301\U0001f642", .preedit_cursor = std::pair{3uz, 3uz}}));
    CHECK(app.editor().display_text() == "\u2022\u2022\u2022\u2022\u2022");
    CHECK(app.editor().visible_caret() == 9);
    const auto state = aqr::detail::input_method_state(app.shown.content());
    REQUIRE(state);
    CHECK(state->password);
    CHECK(state->surrounding_text.empty());
    CHECK(state->cursor_in_context() == 0);
    CHECK(state->anchor_in_context() == 0);

    app.reveal.set(true);
    app.paint();
    CHECK(app.value() == "a\u00e9z");
    CHECK(app.input.anchor() == 1);
    CHECK(app.input.caret() == 3);
    CHECK(app.input.has_focus());
    CHECK(app.editor().preedit() == "e\u0301\U0001f642");
    CHECK(app.editor().display_text() == "a\u00e9e\u0301\U0001f642z");
    CHECK(app.accessible().text->value == "\u2022\u2022\u2022");
    CHECK(changes == 0);
    CHECK(!app.input.describe().contains(app.value()));

    app.reveal.set(false);
    app.paint();
    CHECK(app.editor().visible_caret() == 9);
    CHECK(app.compose({.commit = "\u4f60"}));
    CHECK(app.value() == "a\u4f60z");
    CHECK(changes == 1);
    CHECK(!app.editor().can_undo());
    CHECK(!app.editor().can_redo());
    app.input.undo();
    app.input.redo();
    CHECK(app.value() == "a\u4f60z");

    CHECK(app.compose({.preedit = "secret"}));
    CHECK(!app.editor().visible_caret());
    aqr::detail::set_window_focus(app.shown.content(), false);
    CHECK(app.editor().preedit().empty());
    CHECK(!aqr::detail::input_method_state(app.shown.content()));
}

TEST_CASE("password_input.clipboard_and_history") {
    for (const bool revealed : {false, true}) {
        password_fixture app{"hidden secret"};
        app.reveal.set(revealed);
        app.paint();
        int offers = 0;
        auto services = std::make_shared<aqr::detail::window_services>();
        services->set_clipboard_text = [&](std::string) { ++offers; };
        services->set_primary_selection_text = [&](std::string) { ++offers; };
        services->request_clipboard_text = [](auto accept) { accept("paste"); };
        services->request_primary_selection_text = [](auto accept) { accept("primary"); };
        aqr::detail::element_access::updates(app.shown.root())->services = services;

        app.key(aqr::key::a, {.control = true});
        app.key(aqr::key::c, {.control = true});
        app.key(aqr::key::insert, {.control = true});
        app.key(aqr::key::x, {.control = true});
        app.key(aqr::key::del, {.shift = true});
        CHECK(app.value() == "hidden secret");
        CHECK(!app.action(aqr::a11y::action::copy_text, 0, 6));
        CHECK(!app.action(aqr::a11y::action::cut_text, 0, 6));
        CHECK(offers == 0);

        app.key(aqr::key::v, {.control = true});
        CHECK(app.value() == "paste");
        app.input.undo();
        app.input.redo();
        CHECK(app.value() == "paste");
        CHECK(!app.editor().can_undo());
        CHECK(!app.editor().can_redo());
        app.click({5, 5}, aqr::mouse_button::middle);
        CHECK(app.value().contains("primary"));
        CHECK(offers == 0);
    }
}

TEST_CASE("password_input.word_commands") {
    password_fixture app{"one two.three"};
    app.key(aqr::key::left, {.control = true});
    CHECK(app.input.caret() == 0);
    app.key(aqr::key::right, {.control = true});
    CHECK(app.input.caret() == app.value().size());
    app.click({5, 5});
    app.click({5, 5});
    CHECK(app.input.anchor() == 0);
    CHECK(app.input.caret() == app.value().size());
    app.input.select(4, 4);
    app.key(aqr::key::backspace, {.control = true});
    CHECK(app.value() == "two.three");
    app.key(aqr::key::del, {.control = true});
    CHECK(app.value().empty());
}

TEST_CASE("password_input.accessibility_ranges") {
    password_fixture app{"a\u00e9e\u0301\U0001f642"};
    app.input.select(1, 10);
    auto node = app.accessible();
    REQUIRE(node.text);
    CHECK(node.password);
    CHECK(node.text->value == "\u2022\u2022\u2022\u2022");
    CHECK(node.text->selection_start == 3);
    CHECK(node.text->selection_end == 12);
    CHECK(node.text->words.empty());
    CHECK(node.text->sentences.empty());
    CHECK(node.text->lines.front().end == 12);
    CHECK(node.text->lines.front().carets.size() == 13);
    CHECK(!std::ranges::contains(node.actions, aqr::a11y::action::copy_text));
    CHECK(!std::ranges::contains(node.actions, aqr::a11y::action::cut_text));

    CHECK(app.action(aqr::a11y::action::set_selection, 3, 9));
    CHECK(app.input.anchor() == 1);
    CHECK(app.input.caret() == 6);
    CHECK(app.action(aqr::a11y::action::replace_text, 3, 9, "x"));
    CHECK(app.value() == "ax\U0001f642");
    CHECK(app.action(aqr::a11y::action::replace_text, 0, 100, "new"));
    CHECK(app.value() == "new");
    app.input.read_only();
    CHECK(!app.action(aqr::a11y::action::replace_text, 0, 9, "other"));
    CHECK(!app.action(aqr::a11y::action::paste_text));
    CHECK(app.action(aqr::a11y::action::set_selection, 0, 9));
}

TEST_CASE("password_input.masked_geometry") {
    password_fixture app{"a\u00e9e\u0301\U0001f469\u200d\U0001f4bbz"};

    if (!aqr::font::find(aqr::default_theme().font_family)) {
        SKIP("No font is available");
    }

    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        app.paint(scale);
        const auto node = app.accessible();
        const auto& line = node.text->lines.front();
        const auto& bounds = app.editor().text_bounds();
        const std::array<std::size_t, 6> offsets{0, 1, 3, 6, 17, 18};

        for (std::size_t index = 0; index < offsets.size(); ++index) {
            const aqr::point point{line.carets[index * 3], bounds.y + bounds.height / 2};
            CHECK(app.editor().position_at(point).offset == offsets[index]);
        }

        app.input.select(1, 17);
        app.paint(scale);
        CHECK(app.editor().caret_rect().x > app.editor().text_bounds().x);
    }

    app.value.set(std::string(200, 'x'));
    app.paint();
    app.key(aqr::key::end);
    CHECK(app.editor().scroll > 0);
    const auto caret = app.editor().caret_rect();
    const auto bounds = app.editor().text_bounds();
    CHECK(caret.x >= bounds.x);
    CHECK(caret.x + caret.width <= bounds.x + bounds.width + 0.01f);
}

TEST_CASE("password_input.callbacks_filter_and_binding") {
    password_fixture app;
    std::string submitted;
    std::string changed;
    app.input.placeholder("Password")
        .filter([](std::string_view value) { return !value.contains('!'); })
        .on_change([&](const std::string& text) { changed = text; })
        .on_submit([&](const std::string& text) { submitted = text; });
    CHECK(app.accessible().name == "Password");
    CHECK(app.editor().display_text().empty());
    CHECK(app.type("abc"));
    CHECK(changed == "abc");
    app.key(aqr::key::enter);
    CHECK(submitted == "abc");
    app.type("!");
    CHECK(app.value() == "abc");
    app.value.set("external");
    app.paint();
    CHECK(app.editor().text() == "external");
    CHECK(changed == "abc");
    app.input.read_only();
    app.type("ignored");
    CHECK(app.value() == "external");
    CHECK(!aqr::detail::input_method_state(app.shown.content()));
    app.input.read_only(false).disabled(true);
    app.type("ignored");
    CHECK(app.value() == "external");
}

TEST_CASE("password_input.input_method_context") {
    password_fixture app{"private"};
    CHECK(app.compose({.delete_before = 4, .delete_after = 20}));
    CHECK(app.value() == "private");
    auto state = *aqr::detail::input_method_state(app.shown.content());
    CHECK(state.password);
    auto ordinary = state;
    ordinary.password = false;
    CHECK(state != ordinary);
    CHECK(state.surrounding_text.empty());
    CHECK(state.cursor_in_context() == 0);
    CHECK(state.anchor_in_context() == 0);
    CHECK(app.compose({.commit = "\u4f60"}));
    CHECK(app.value() == "private\u4f60");
}

TEST_CASE("password_input.rendering_hides_character_shapes") {
    password_fixture first{"abc"};
    password_fixture second{"W\u00e9\U0001f642"};

    if (!aqr::font::find(aqr::default_theme().font_family)) {
        SKIP("No font is available");
    }

    const auto glyphs = [](const aqr::shaped_text& shaped) {
        std::vector<std::uint32_t> result;

        for (const auto& run : shaped.runs) {
            for (const auto& glyph : run.glyphs) {
                result.push_back(glyph.id);
            }
        }

        return result;
    };
    CHECK(first.editor().shaped.width == second.editor().shaped.width);
    CHECK(glyphs(first.editor().shaped) == glyphs(second.editor().shaped));
    second.reveal.set(true);
    second.paint();
    CHECK(glyphs(first.editor().shaped) != glyphs(second.editor().shaped));
}

TEST_CASE("password_input.revealed_accessibility_geometry") {
    password_fixture app{"ab\u05d0\u05d1z"};

    if (!aqr::font::find(aqr::default_theme().font_family)) {
        SKIP("No font is available");
    }

    app.reveal.set(true);
    app.paint();
    const auto node = app.accessible();
    const std::array<std::size_t, 6> offsets{0, 1, 2, 4, 6, 7};
    const float origin = app.editor().text_left(app.editor().shaped);

    for (std::size_t index = 0; index + 1 < offsets.size(); ++index) {
        const auto bounds = aqr::a11y::character_bounds(*node.text, index * 3);
        REQUIRE(bounds);
        const auto spans = app.editor().shaped.extents(offsets[index], offsets[index + 1]);
        REQUIRE(spans.size() == 1);
        CHECK(std::abs(bounds->x - origin - spans.front().first) < 0.01f);
        CHECK(std::abs(bounds->width - spans.front().second + spans.front().first) < 0.01f);
    }
}
