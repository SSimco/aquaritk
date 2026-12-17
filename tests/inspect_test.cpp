#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import aqr.inspect;
import std;

namespace {

const aqr::diagnostic_property* inspected_property(const aqr::diagnostics& found, std::string_view name) {
    const auto properties = found.properties();
    const auto match = std::ranges::find(properties, name, &aqr::diagnostic_property::name);
    return match == properties.end() ? nullptr : &*match;
}

aqr::window mounted_window(aqr::element content) {
    const auto shown = aqr::window(std::move(content)).title("Main");
    aqr::detail::element_access::mount(shown.root(), shown.theme());
    aqr::flush_updates();
    shown.root().measure(1);
    shown.root().arrange({0, 0, 200, 100});
    return shown;
}

}

TEST_CASE("inspect.outline_from_diagnostics") {
    aqr::diagnostics found;
    found.kind("probe").add("text", std::string("hi")).add("count", 3).flag("disabled", true).flag("hidden", false).add("size", aqr::size{2, 3}, std::nullopt);
    CHECK(found.heading() == R"(probe("hi", 3, disabled))");
    CHECK(found.outline() == R"(probe("hi", 3, disabled))");

    found.children({});
    CHECK(found.outline() == R"(probe("hi", 3, disabled)[])");

    found.child(aqr::label("a")).child("2", aqr::element{});
    CHECK(found.outline() == R"(probe("hi", 3, disabled)[label("a"), 2: empty])");

    aqr::diagnostics passing;
    passing.add("ignored", 1).child(aqr::label("a")).child(aqr::label("b"));
    CHECK(passing.outline() == R"(label("a"), label("b"))");
}

TEST_CASE("inspect.typed_properties") {
    const auto shown = mounted_window(aqr::button("OK").disabled(true));
    const auto node = aqr::detail::element_access::node_of(shown.content());
    REQUIRE(node);
    const auto found = node->diagnose();
    CHECK(found.kind() == "button");

    const auto* text = inspected_property(found, "text");
    REQUIRE(text);
    const auto* text_value = std::get_if<std::string>(&text->value);
    CHECK((text_value && *text_value == "OK"));
    CHECK(text->outline == R"("OK")");

    const auto* disabled = inspected_property(found, "disabled");
    REQUIRE(disabled);
    const auto* disabled_value = std::get_if<bool>(&disabled->value);
    CHECK((disabled_value && *disabled_value));

    const auto* bounds = inspected_property(found, "bounds");
    REQUIRE(bounds);
    CHECK_FALSE(bounds->outline.has_value());
    CHECK(std::holds_alternative<aqr::rect>(bounds->value));
    CHECK(node->describe() == R"(button("OK", disabled))");
}

TEST_CASE("inspect.rows_skip_elements_without_kind") {
    const auto shown = mounted_window(aqr::column(aqr::label("Hi"), aqr::themed(aqr::default_theme(), aqr::button("OK"))));
    const std::vector windows{shown};
    const auto rows = aqr::detail::inspector_rows(windows);
    REQUIRE(rows.size() == 5);
    CHECK(rows[0].text == R"(window "Main")");
    CHECK(rows[0].depth == 0);
    CHECK(rows[1].text == "column(0)");
    CHECK(rows[1].depth == 1);
    CHECK(rows[2].text == R"(label("Hi"))");
    CHECK(rows[2].depth == 2);
    CHECK(rows[3].text == "themed");
    CHECK(rows[4].text == R"(button("OK"))");
    CHECK(rows[4].depth == 3);
    CHECK(rows[4].target.lock() != nullptr);
}

TEST_CASE("inspect.property_text") {
    CHECK(aqr::detail::inspector_value_text(true) == "true");
    CHECK(aqr::detail::inspector_value_text(std::int64_t{4}) == "4");
    CHECK(aqr::detail::inspector_value_text(1.5) == "1.5");
    CHECK(aqr::detail::inspector_value_text(std::string("a\"b")) == "\"a\\\"b\"");
    CHECK(aqr::detail::inspector_value_text(aqr::diagnostic_symbol{"center"}) == "center");
    CHECK(aqr::detail::inspector_value_text(aqr::rgb(0x102030)) == "#102030");
    CHECK(aqr::detail::inspector_value_text(aqr::size{3, 4}) == "3x4");
    CHECK(aqr::detail::inspector_value_text(aqr::rect{1, 2, 3, 4}) == "1, 2, 3x4");
    CHECK(aqr::detail::inspector_value_text(aqr::insets{1, 2, 3, 4}) == "start 1, top 2, end 3, bottom 4");

    const auto shown = mounted_window(aqr::label("Hi"));
    const auto listed = aqr::detail::inspector_properties(*aqr::detail::element_access::node_of(shown.content()));
    REQUIRE_FALSE(listed.empty());
    CHECK(listed.front() == aqr::detail::inspector_property{.name = "kind", .value = "label"});
    CHECK(std::ranges::contains(listed, aqr::detail::inspector_property{.name = "text", .value = R"("Hi")"}));
}

TEST_CASE("inspect.shortcut_toggles_window") {
    REQUIRE_FALSE(aqr::detail::installed_inspector());
    aqr::enable_inspector();
    const auto hook = aqr::detail::installed_inspector();
    REQUIRE(hook);
    aqr::detail::installed_inspector().reset();

    const auto root = hook->root();
    const aqr::signal theme = aqr::default_theme();
    aqr::detail::element_access::mount(root, theme);
    CHECK(root.describe() == "window_when");
    const bool opened = !aqr::detail::open_windows(root).empty();

    const aqr::key_event toggle{.key = aqr::key::i, .modifiers = {.shift = true, .control = true}};
    CHECK_FALSE(hook->shortcut({.key = aqr::key::i, .modifiers = {.control = true}}));
    CHECK(hook->shortcut(toggle));
    CHECK(aqr::detail::open_windows(root).empty() == opened);
    CHECK(hook->shortcut(toggle));
    CHECK(aqr::detail::open_windows(root).empty() != opened);
    aqr::detail::element_access::unmount(root);
}

TEST_CASE("inspect.collapsed_rows_hide_their_children") {
    const auto shown = mounted_window(aqr::column(aqr::row(aqr::label("a"), aqr::label("b")), aqr::label("c")));
    const std::vector windows{shown};
    const auto rows = aqr::detail::inspector_rows(windows);
    REQUIRE(rows.size() == 6);
    CHECK(rows[2].text == "row(0)");
    CHECK(rows[2].has_children);
    CHECK_FALSE(rows[3].has_children);

    const auto collapsed = aqr::detail::visible_inspector_rows(rows, {rows[2].key});
    REQUIRE(collapsed.size() == 4);
    CHECK(collapsed[2].text == "row(0)");
    CHECK(collapsed[3].text == R"(label("c"))");

    const auto leaf = aqr::detail::visible_inspector_rows(rows, {rows[3].key});
    CHECK(leaf.size() == rows.size());
}

TEST_CASE("inspect.parse_insets") {
    CHECK(aqr::detail::parse_inspector_insets("4") == aqr::insets::uniform(4));
    CHECK(aqr::detail::parse_inspector_insets("4, 2") == aqr::insets::horizontal_vertical(4, 2));
    CHECK(aqr::detail::parse_inspector_insets(" 1,2 , 3,4.5") == aqr::insets{1, 2, 3, 4.5f});
    CHECK_FALSE(aqr::detail::parse_inspector_insets(""));
    CHECK_FALSE(aqr::detail::parse_inspector_insets("1, 2, 3"));
    CHECK_FALSE(aqr::detail::parse_inspector_insets("1, x"));
    CHECK_FALSE(aqr::detail::parse_inspector_insets("-1"));
    CHECK(aqr::detail::inspector_insets_text({1, 2, 3, 4}) == "1, 2, 3, 4");
}

TEST_CASE("inspect.overrides_restore_own_values") {
    const aqr::signal hidden = false;
    const auto shown = mounted_window(aqr::label("a").margin(aqr::insets::uniform(2)).visible([hidden] { return !hidden(); }));
    const auto node = aqr::detail::element_access::node_of(shown.content());
    REQUIRE(node);
    CHECK_FALSE(node->overridden());

    node->override_margin(aqr::insets::uniform(9));
    node->override_hidden(true);
    aqr::flush_updates();
    CHECK(node->margin() == aqr::insets::uniform(9));
    CHECK(node->hidden());
    CHECK(node->overridden());

    node->override_margin(std::nullopt);
    node->override_hidden(std::nullopt);
    aqr::flush_updates();
    CHECK(node->margin() == aqr::insets::uniform(2));
    CHECK_FALSE(node->hidden());
    CHECK_FALSE(node->overridden());

    hidden.set(true);
    aqr::flush_updates();
    CHECK(node->hidden());
}

TEST_CASE("inspect.effects_with_named_signals") {
    const aqr::signal count = 3;
    count.name("count");
    const aqr::signal title = std::string("Hi");
    const auto text = aqr::label([title] { return title(); }).with_effect([count] { static_cast<void>(count()); });
    const auto shown = mounted_window(text);
    const auto node = aqr::detail::element_access::node_of(text);
    REQUIRE(node);

    const auto effects = aqr::detail::inspector_effects(*node);
    const auto reads = [&](std::string_view part) {
        return std::ranges::any_of(effects, [&](const aqr::detail::inspector_property& shown_effect) { return shown_effect.value.contains(part); });
    };
    CHECK(reads("1 runs, reads count = 3"));
    CHECK(reads(R"(signal = "Hi")"));

    count.set(4);
    aqr::flush_updates();
    CHECK(std::ranges::any_of(aqr::detail::inspector_effects(*node), [](const aqr::detail::inspector_property& shown_effect) {
        return shown_effect.value == "2 runs, reads count = 4";
    }));
}

TEST_CASE("inspect.pick_innermost_listed_element") {
    const auto target = aqr::button("OK");
    const auto shown = mounted_window(aqr::column(aqr::themed(aqr::default_theme(), target)).padding(aqr::insets::uniform(10)));
    const std::vector windows{shown};
    const auto rows = aqr::detail::inspector_rows(windows);
    const auto bounds = aqr::detail::element_access::node_of(target)->bounds();
    const auto picked = aqr::detail::inspector_pick(shown, {bounds.x + 2, bounds.y + 2}, rows);
    CHECK(picked == aqr::detail::element_access::node_of(target));
    CHECK(aqr::detail::inspector_pick(shown, {1, 1}, rows) != aqr::detail::element_access::node_of(target));
}
