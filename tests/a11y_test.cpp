#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.a11y;
import std;

namespace a11y = aqr::a11y;

a11y::node make(a11y::role role, std::string name, std::vector<a11y::node_id> children = {}) {
    a11y::node result;
    result.role = role;
    result.name = std::move(name);
    result.children = std::move(children);
    return result;
}

std::size_t count_children_changes(const std::vector<a11y::tree_event>& events, bool added) {
    return static_cast<std::size_t>(std::ranges::count_if(events, [added](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::child_change>(&event);
        return change && change->added == added;
    }));
}

bool has_event(const std::vector<a11y::tree_event>& events, const a11y::tree_event& wanted) {
    return std::ranges::any_of(events, [&](const a11y::tree_event& event) {
        if (event.index() != wanted.index()) {
            return false;
        }

        if (const auto* change = std::get_if<a11y::child_change>(&event)) {
            const auto& other = std::get<a11y::child_change>(wanted);
            return change->parent == other.parent && change->child == other.child && change->index == other.index && change->added == other.added;
        }

        if (const auto* change = std::get_if<a11y::property_change>(&event)) {
            const auto& other = std::get<a11y::property_change>(wanted);
            return change->target == other.target && change->property == other.property;
        }

        const auto& change = std::get<a11y::state_change>(event);
        const auto& other = std::get<a11y::state_change>(wanted);
        return change.target == other.target && change.state == other.state && change.on == other.on;
    });
}

TEST_CASE("a11y.new_ids_differ") {
    const auto first = a11y::new_node_id();
    const auto second = a11y::new_node_id();
    CHECK(first != 0);
    CHECK(first != second);
}

TEST_CASE("a11y.password_property") {
    a11y::tree tree;
    auto field = make(a11y::role::text_box, "Password");
    tree.apply({.nodes = {{1, field}}, .root = 1});
    field.password = true;
    const auto events = tree.apply({.nodes = {{1, field}}, .root = 1});
    CHECK(tree.find(1)->password);
    CHECK(has_event(events, a11y::property_change{1, a11y::property::password}));
}

TEST_CASE("a11y.first_update_builds_the_tree") {
    a11y::tree tree;
    CHECK(tree.empty());
    a11y::node ok = make(a11y::role::button, "OK");
    ok.focusable = true;
    a11y::node check = make(a11y::role::checkbox, "Wi-Fi");
    check.checked = a11y::checked_state::checked;
    const auto events = tree.apply({
        .nodes = {{1, make(a11y::role::window, "Main", {2, 3})}, {2, ok}, {3, check}},
        .root = 1,
        .focus = 2,
    });
    CHECK(tree.describe() == R"(window("Main")[button("OK", focused), checkbox("Wi-Fi", checked)])");
    CHECK(tree.root() == 1);
    CHECK(tree.parent(2) == 1);
    CHECK(!tree.parent(1));
    CHECK(tree.index_in_parent(3) == 1);
    CHECK(tree.has_state(2, a11y::state::focusable));
    CHECK(!tree.has_state(3, a11y::state::focusable));
    CHECK(!tree.has_state(9, a11y::state::checked));
    CHECK(tree.find(9) == nullptr);
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::state_change{2, a11y::state::focused, true}));
}

TEST_CASE("a11y.changes_become_events") {
    a11y::tree tree;
    tree.apply({.nodes = {{1, make(a11y::role::window, "Main", {2})}, {2, make(a11y::role::checkbox, "Wi-Fi")}}, .root = 1, .focus = {}});

    a11y::node check = make(a11y::role::checkbox, "Wireless");
    check.checked = a11y::checked_state::mixed;
    check.disabled = true;
    check.bounds = {1, 2, 3, 4};
    const auto events = tree.apply({.nodes = {{2, check}}, .root = 1, .focus = {}});
    CHECK(has_event(events, a11y::property_change{2, a11y::property::name}));
    CHECK(has_event(events, a11y::property_change{2, a11y::property::bounds}));
    CHECK(has_event(events, a11y::state_change{2, a11y::state::mixed, true}));
    CHECK(has_event(events, a11y::state_change{2, a11y::state::disabled, true}));
    CHECK(!has_event(events, a11y::state_change{2, a11y::state::checked, true}));
    CHECK(events.size() == 4);
    CHECK(tree.describe() == R"(window("Main")[checkbox("Wireless", mixed, disabled)])");

    CHECK(tree.apply({.nodes = {{2, check}}, .root = 1, .focus = {}}).empty());
}

TEST_CASE("a11y.value_and_role_changes") {
    a11y::tree tree;
    a11y::node bar = make(a11y::role::progress_bar, "");
    bar.value = a11y::range_value{.current = 0.25, .min = 0, .max = 1, .step = 0};
    tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}, {2, bar}}, .root = 1, .focus = {}});
    CHECK(tree.describe() == "window[progress_bar(0.25 in 0..1)]");
    bar.value->current = 0.5;
    bar.role = a11y::role::slider;
    const auto events = tree.apply({.nodes = {{2, bar}}, .root = 1, .focus = {}});
    CHECK(has_event(events, a11y::property_change{2, a11y::property::value}));
    CHECK(has_event(events, a11y::property_change{2, a11y::property::role}));
    CHECK(events.size() == 2);
}

TEST_CASE("a11y.children_come_and_go") {
    a11y::tree tree;
    tree.apply({
        .nodes = {{1, make(a11y::role::window, "", {2, 3})}, {2, make(a11y::role::group, "Box", {4})}, {3, make(a11y::role::label, "A")}, {4, make(a11y::role::label, "B")}},
        .root = 1,
        .focus = {},
    });

    auto events = tree.apply({.nodes = {{1, make(a11y::role::window, "", {3})}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::child_change{.parent = 1, .child = 2, .index = 0, .added = false}));
    CHECK(tree.find(2) == nullptr);
    CHECK(tree.find(4) == nullptr);
    CHECK(tree.describe() == R"(window[label("A")])");

    events = tree.apply({
        .nodes = {{1, make(a11y::role::window, "", {3, 5})}, {5, make(a11y::role::group, "New", {6})}, {6, make(a11y::role::label, "C")}},
        .root = 1,
        .focus = {},
    });
    CHECK(count_children_changes(events, true) == 1);
    CHECK(has_event(events, a11y::child_change{.parent = 1, .child = 5, .index = 1, .added = true}));
    CHECK(tree.describe() == R"(window[label("A"), group("New")[label("C")]])");

    events = tree.apply({
        .nodes = {{1, make(a11y::role::window, "", {5})}, {5, make(a11y::role::group, "New", {6, 3})}},
        .root = 1,
        .focus = {},
    });
    CHECK(has_event(events, a11y::child_change{.parent = 1, .child = 3, .index = 0, .added = false}));
    CHECK(has_event(events, a11y::child_change{.parent = 5, .child = 3, .index = 1, .added = true}));
    CHECK(tree.parent(3) == 5);
    CHECK(tree.describe() == R"(window[group("New")[label("C"), label("A")]])");
}

TEST_CASE("a11y.focus_moves") {
    a11y::tree tree;
    a11y::node first = make(a11y::role::button, "One");
    a11y::node second = make(a11y::role::button, "Two");
    tree.apply({.nodes = {{1, make(a11y::role::window, "", {2, 3})}, {2, first}, {3, second}}, .root = 1, .focus = 2});
    auto events = tree.apply({.nodes = {}, .root = 1, .focus = 3});
    CHECK(events.size() == 2);
    CHECK(has_event(events, a11y::state_change{2, a11y::state::focused, false}));
    CHECK(has_event(events, a11y::state_change{3, a11y::state::focused, true}));
    CHECK(tree.focus() == 3);

    events = tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}}, .root = 1, .focus = 3});
    CHECK(!tree.focus());
    CHECK(!has_event(events, a11y::state_change{3, a11y::state::focused, false}));
}

TEST_CASE("a11y.window_states") {
    a11y::tree tree;
    a11y::node dialog = make(a11y::role::dialog, "Save");
    dialog.modal = true;
    tree.apply({.nodes = {{1, make(a11y::role::application, "App", {2})}, {2, dialog}}, .root = 1, .focus = {}});
    dialog.active = true;
    const auto events = tree.apply({.nodes = {{2, dialog}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::state_change{2, a11y::state::active, true}));
    CHECK(tree.describe() == R"(application("App")[dialog("Save", active, modal)])");
}

TEST_CASE("a11y.label_relations") {
    a11y::tree tree;
    a11y::node slider = make(a11y::role::slider, "Volume");
    slider.labelled_by = {3, 9, 2};
    tree.apply({
        .nodes = {{1, make(a11y::role::window, "", {2, 3, 4})}, {2, make(a11y::role::label, "Sound")}, {3, make(a11y::role::label, "Volume")}, {4, slider}},
        .root = 1,
        .focus = {},
    });
    CHECK(tree.labelled_by(4) == std::vector<a11y::node_id>{3, 2});
    CHECK(tree.labels_for(3) == std::vector<a11y::node_id>{4});
    CHECK(tree.labels_for(2) == std::vector<a11y::node_id>{4});
    CHECK(tree.labels_for(4).empty());
    CHECK(tree.labelled_by(9).empty());

    tree.apply({.nodes = {{1, make(a11y::role::window, "", {3, 4})}}, .root = 1, .focus = {}});
    CHECK(tree.labelled_by(4) == std::vector<a11y::node_id>{3});
}

TEST_CASE("a11y.text_offsets") {
    const std::string_view text = "a\u00e9\U0001f600b";
    CHECK(a11y::character_offset(text, 0) == 0);
    CHECK(a11y::character_offset(text, 3) == 2);
    CHECK(a11y::character_offset(text, text.size()) == 4);
    CHECK(a11y::byte_offset(text, 2) == 3);
    CHECK(a11y::byte_offset(text, 3) == 7);
    CHECK(a11y::byte_offset(text, 9) == text.size());
    CHECK(a11y::character_start(text, 2) == 1);
    CHECK(a11y::next_character(text, 3) == 7);
    CHECK(a11y::character_at(text, 1) == U'\u00E9');
    CHECK(a11y::character_at(text, 3) == U'\U0001F600');
    CHECK(a11y::character_at(text, 8) == 0);
}

a11y::text_content two_lines() {
    a11y::text_content text{.value = "one two\nthree", .caret = 0, .selection_start = 0, .selection_end = 0, .multi_line = true, .lines = {}, .words = {{0, 3}, {4, 7}, {8, 13}}};
    const auto line = [](std::size_t start, std::size_t end, float y) {
        a11y::text_line result{.start = start, .end = end, .bounds = {0, y, static_cast<float>(end - start) * 10, 20}, .carets = {}};

        for (std::size_t offset = start; offset <= end; ++offset) {
            result.carets.push_back(static_cast<float>(offset - start) * 10);
        }

        return result;
    };
    text.lines = {line(0, 7, 0), line(8, 13, 20)};
    return text;
}

TEST_CASE("a11y.text_units") {
    const auto text = two_lines();
    using unit = a11y::text_unit;
    using range = std::pair<std::size_t, std::size_t>;
    CHECK(a11y::unit_at(text, 1, unit::character) == range{1, 2});
    CHECK(a11y::unit_at(text, 1, unit::word) == range{0, 4});
    CHECK(a11y::unit_at(text, 3, unit::word) == range{0, 4});
    CHECK(a11y::unit_at(text, 9, unit::word) == range{8, 13});
    CHECK(a11y::unit_at(text, 7, unit::line) == range{0, 8});
    CHECK(a11y::unit_at(text, 8, unit::line) == range{8, 13});
    CHECK(a11y::unit_at(text, 13, unit::line) == range{8, 13});
    CHECK(a11y::unit_at(text, 2, unit::paragraph) == range{0, 8});
    CHECK(a11y::unit_at(text, 7, unit::paragraph) == range{0, 8});
    CHECK(a11y::unit_at(text, 8, unit::paragraph) == range{8, 13});
    CHECK(a11y::unit_at(text, 2, unit::sentence) == range{0, 8});

    auto sentences = text;
    sentences.sentences = {{0, 4}, {4, 13}};
    CHECK(a11y::unit_at(sentences, 2, unit::sentence) == range{0, 4});
    CHECK(a11y::unit_at(sentences, 4, unit::sentence) == range{4, 13});
    CHECK(a11y::unit_at(sentences, 13, unit::sentence) == range{4, 13});
}

TEST_CASE("a11y.text_geometry") {
    const auto text = two_lines();
    const auto bounds = a11y::character_bounds(text, 9);
    CHECK((bounds && bounds->x == 10 && bounds->y == 20 && bounds->width == 10 && bounds->height == 20));
    const auto line_break = a11y::character_bounds(text, 7);
    CHECK((line_break && line_break->x == 70 && line_break->width == 0 && line_break->y == 0));
    const auto range = a11y::range_bounds(text, 5, 10);
    CHECK((range && range->x == 0 && range->y == 0 && range->width == 70 && range->height == 40));
    CHECK(a11y::offset_at(text, {25, 25}) == 10);
    CHECK(a11y::offset_at(text, {15, 5}) == 1);
    CHECK(!a11y::offset_at(text, {200, 5}));
    CHECK(!a11y::offset_at(text, {5, 50}));
    CHECK(!a11y::character_bounds(a11y::text_content{}, 0));
}

bool has_text_change(const std::vector<a11y::tree_event>& events, std::size_t start, std::string_view removed, std::string_view inserted) {
    return std::ranges::any_of(events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::text_change>(&event);
        return change && change->start == start && change->removed == removed && change->inserted == inserted;
    });
}

TEST_CASE("a11y.text_changes") {
    a11y::tree tree;
    a11y::node box = make(a11y::role::text_box, "Name");
    box.text = a11y::text_content{.value = "hello", .caret = 5, .selection_start = 5, .selection_end = 5, .multi_line = false, .lines = {}, .words = {}};
    tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}, {2, box}}, .root = 1, .focus = {}});
    CHECK(tree.describe() == R"(window[text_box("Name", text "hello")])");

    box.text->value = "help!";
    auto events = tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_text_change(events, 3, "lo", "p!"));

    box.text->value = "h\u00e9";
    box.text->caret = box.text->selection_start = box.text->selection_end = 3;
    tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    box.text->value = "h\u00e8";
    events = tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_text_change(events, 1, "\u00e9", "\u00e8"));

    box.text->caret = 1;
    box.text->selection_start = 1;
    events = tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    CHECK(has_event(events, a11y::property_change{2, a11y::property::caret}));
    CHECK(has_event(events, a11y::property_change{2, a11y::property::selection}));
    CHECK(events.size() == 2);

    box.text->selection_start = 1;
    tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    box.text->caret = box.text->selection_start = box.text->selection_end = 2;
    tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    box.text->caret = box.text->selection_start = box.text->selection_end = 0;
    events = tree.apply({.nodes = {{2, box}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::property_change{2, a11y::property::caret}));
}

TEST_CASE("a11y.tooltips") {
    a11y::tree tree;
    a11y::node button = make(a11y::role::button, "Save");
    tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}, {2, button}}, .root = 1, .focus = {}});

    button.children = {3};
    button.described_by = {3};
    auto events = tree.apply({.nodes = {{2, button}, {3, make(a11y::role::tool_tip, "Saves the file")}}, .root = 1, .focus = {}});
    CHECK(has_event(events, a11y::state_change{3, a11y::state::showing, true}));
    CHECK(has_event(events, a11y::child_change{.parent = 2, .child = 3, .index = 0, .added = true}));
    CHECK(tree.described_by(2) == std::vector<a11y::node_id>{3});
    CHECK(tree.descriptions_for(3) == std::vector<a11y::node_id>{2});
    CHECK(tree.describe() == R"(window[button("Save")[tool_tip("Saves the file")]])");

    events = tree.apply({.nodes = {{3, make(a11y::role::tool_tip, "Saves the file")}, {1, make(a11y::role::window, "", {2, 4})}, {4, make(a11y::role::label, "A")}}, .root = 1, .focus = {}});
    CHECK(std::ranges::none_of(events, [](const a11y::tree_event& event) { return std::holds_alternative<a11y::state_change>(event); }));

    button.children.clear();
    tree.apply({.nodes = {{2, button}}, .root = 1, .focus = {}});
    CHECK(tree.find(3) == nullptr);
    CHECK(tree.described_by(2).empty());
}

TEST_CASE("a11y.invalid_updates_abort") {
    CHECK_ABORTS({ a11y::tree tree;
        tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}}, .root = 1, .focus = {}}); });
    CHECK_ABORTS({ a11y::tree tree;
        tree.apply({.nodes = {{1, make(a11y::role::window, "")}}, .root = 2, .focus = {}}); });
}

TEST_CASE("a11y.text_attributes") {
    a11y::text_content text{.value = "plain bold plain link", .caret = 0, .selection_start = 0, .selection_end = 0, .multi_line = false, .lines = {}, .words = {}};
    text.attribute_runs = {{.start = 6, .end = 10, .attributes = {{"weight", "700"}}}, {.start = 17, .end = 21, .attributes = {{"underline", "single"}}}};
    const auto at = [&](std::size_t offset) {
        const auto found = a11y::attributes_at(text, offset);
        return std::tuple{found.attributes ? found.attributes->front().first : std::string(), found.start, found.end};
    };
    using found = std::tuple<std::string, std::size_t, std::size_t>;
    CHECK(at(0) == found{"", 0, 6});
    CHECK(at(5) == found{"", 0, 6});
    CHECK(at(6) == found{"weight", 6, 10});
    CHECK(at(9) == found{"weight", 6, 10});
    CHECK(at(10) == found{"", 10, 17});
    CHECK(at(20) == found{"underline", 17, 21});
    CHECK(at(21) == found{"", 21, 21});
    CHECK(at(100) == found{"", 21, 21});
    CHECK(a11y::attributes_at({}, 0).start == 0);
    CHECK(a11y::attributes_at({}, 0).end == 0);

    a11y::tree tree;
    a11y::node label = make(a11y::role::label, "plain bold plain link");
    label.text = text;
    tree.apply({.nodes = {{1, make(a11y::role::window, "", {2})}, {2, label}}, .root = 1, .focus = {}});
    CHECK(tree.describe() == R"(window[label("plain bold plain link")])");
    label.text->attribute_runs.pop_back();
    auto events = tree.apply({.nodes = {{2, label}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::property_change{2, a11y::property::text_attributes}));
    label.text->default_attributes = {{"weight", "400"}};
    events = tree.apply({.nodes = {{2, label}}, .root = 1, .focus = {}});
    CHECK(events.size() == 1);
    CHECK(has_event(events, a11y::property_change{2, a11y::property::text_attributes}));
    CHECK(tree.apply({.nodes = {{2, label}}, .root = 1, .focus = {}}).empty());
}

TEST_CASE("a11y.embedded_trees") {
    aqr::a11y::tree tree;
    const auto root = aqr::a11y::new_node_id();
    const auto holder = aqr::a11y::new_node_id();
    const aqr::a11y::embedded_tree page{.bus_name = ":1.7", .path = "/page"};
    tree.apply({.nodes = {{root, {.children = {holder}}}, {holder, {.name = "Page", .embedded = page}}}, .root = root, .focus = {}});
    CHECK(tree.embedded_trees() == std::vector<std::pair<aqr::a11y::node_id, aqr::a11y::embedded_tree>>{{holder, page}});
    CHECK(tree.describe() == "group[group(\"Page\", embeds :1.7 /page)]");

    tree.apply({.nodes = {{root, {}}}, .root = root, .focus = {}});
    CHECK(tree.embedded_trees().empty());
}
