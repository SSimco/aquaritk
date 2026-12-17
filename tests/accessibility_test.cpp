#include <catch2/catch_test_macros.hpp>

import aqr.widgets;
import aqr.controls;
import aqr.i18n;
import std;
#include "widgets_helpers.hpp"

namespace a11y = aqr::a11y;

struct accessibility_fixture {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::accessibility_targets targets;
    a11y::tree tree;
    std::vector<a11y::tree_event> events;
    a11y::node_id window_id = a11y::new_node_id();

    explicit accessibility_fixture(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { outline(); }

    std::string outline() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, {400, 300}, frame);
        a11y::tree_update update{.nodes = {}, .root = window_id, .focus = {}};
        a11y::node window;
        window.role = a11y::role::window;
        targets.clear();
        window.children = aqr::detail::collect_accessibility(shown.root(), update, targets);
        update.nodes.emplace_back(window_id, std::move(window));
        events = tree.apply(std::move(update));
        return tree.describe();
    }

    a11y::node_id find(a11y::role role, std::string_view name) const {
        std::vector<a11y::node_id> pending{tree.root()};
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

    bool act(a11y::node_id target, a11y::action action, double value = 0) {
        const bool done = aqr::detail::perform_accessibility_action(shown.root(), targets, {.target = target, .action = action, .value = value});
        aqr::flush_updates();
        return done;
    }

    bool needs_update() const { return aqr::detail::element_access::updates(shown.root())->needs_accessibility; }
    void clear_needs_update() const { aqr::detail::element_access::updates(shown.root())->needs_accessibility = false; }
};

bool accessibility_has_event(const std::vector<a11y::tree_event>& events, a11y::node_id target, a11y::state state, bool on) {
    return std::ranges::any_of(events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::state_change>(&event);
        return change && change->target == target && change->state == state && change->on == on;
    });
}

bool has_property_event(const std::vector<a11y::tree_event>& events, a11y::node_id target, a11y::property property) {
    return std::ranges::any_of(events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::property_change>(&event);
        return change && change->target == target && change->property == property;
    });
}

TEST_CASE("accessibility.controls_describe_themselves") {
    aqr::signal wifi = true;
    aqr::signal choice = 2;
    accessibility_fixture app{aqr::column({
        aqr::label("Network"),
        aqr::checkbox(wifi).text("Wi-Fi"),
        aqr::group_box("Display", aqr::column({aqr::slider(4, 0, 10), aqr::toggle_switch(false).text("Night light")})),
        aqr::row({aqr::button("OK"), aqr::separator(aqr::axis::vertical)}),
        aqr::progress_indicator(0.5f),
        aqr::progress_indicator(),
        aqr::radio_group(choice, {1, 2}),
    })};
    CHECK(app.tree.describe() == R"(window[label("Network"), checkbox("Wi-Fi", checked), group("Display")[slider(4 in 0..10), toggle_switch("Night light")], )"
                                 R"(button("OK"), separator, progress_bar(0.5 in 0..1), progress_bar, radio_group[radio_button("1"), radio_button("2", checked)]])");

    const auto* slider = app.tree.find(app.find(a11y::role::slider, ""));
    CHECK((slider && slider->value && slider->value->step == 1));
    CHECK((slider && slider->orientation == a11y::orientation::horizontal));
    CHECK((slider && slider->focusable && std::ranges::contains(slider->actions, a11y::action::set_value)));
    const auto* separator = app.tree.find(app.find(a11y::role::separator, ""));
    CHECK((separator && separator->orientation == a11y::orientation::vertical && !separator->focusable));
    const auto* label = app.tree.find(app.find(a11y::role::label, "Network"));
    CHECK((label && label->bounds.x == 0 && label->bounds.y == 0 && label->bounds.width > 0 && label->bounds.height > 0));
}

TEST_CASE("accessibility.names_and_descriptions") {
    aqr::signal name = std::string("Toolbar");
    accessibility_fixture app{aqr::column({
        aqr::button("").tooltip("Close"),
        aqr::button("Save").tooltip("Saves the file"),
        aqr::button("Save").tooltip("Hidden tip", false),
        aqr::button("X").accessible_name("Delete").accessible_description("Deletes the row").tooltip("Remove"),
        aqr::row({aqr::label("A")}).accessible_name([=] { return name(); }),
        aqr::label("Hidden").visible(false),
        aqr::button("Off").disabled(true),
    })};
    CHECK(app.tree.describe() == R"(window[button("Close"), button("Save", description "Saves the file"), button("Save"), )"
                                 R"(button("Delete", description "Deletes the row"), group("Toolbar")[label("A")], button("Off", disabled)])");

    app.clear_needs_update();
    name.set("Tools");
    aqr::flush_updates();
    CHECK(app.needs_update());
    CHECK(app.outline() == R"(window[button("Close"), button("Save", description "Saves the file"), button("Save"), )"
                           R"(button("Delete", description "Deletes the row"), group("Tools")[label("A")], button("Off", disabled)])");
}

TEST_CASE("accessibility.inert_subtree") {
    aqr::signal blocked = true;
    accessibility_fixture app{aqr::column({
        aqr::column({aqr::button("Inside"), aqr::label("Text")}).inert([=] { return blocked(); }),
        aqr::button("Outside"),
    })};
    CHECK(app.tree.describe() == R"(window[button("Outside")])");

    app.clear_needs_update();
    blocked.set(false);
    aqr::flush_updates();
    CHECK(app.needs_update());
    CHECK(app.outline() == R"(window[button("Inside"), label("Text"), button("Outside")])");
}

TEST_CASE("accessibility.state_changes_mark_the_tree") {
    aqr::signal wifi = true;
    aqr::signal shown = true;
    aqr::signal off = false;
    const auto check = aqr::checkbox(wifi).text("Wi-Fi");
    accessibility_fixture app{aqr::column({check.disabled([=] { return off(); }), aqr::label("Extra").visible([=] { return shown(); })})};
    const auto id = app.find(a11y::role::checkbox, "Wi-Fi");

    app.clear_needs_update();
    wifi.set(false);
    aqr::flush_updates();
    CHECK(app.needs_update());
    CHECK(app.outline() == R"(window[checkbox("Wi-Fi"), label("Extra")])");
    CHECK(accessibility_has_event(app.events, id, a11y::state::checked, false));

    off.set(true);
    shown.set(false);
    aqr::flush_updates();
    CHECK(app.outline() == R"(window[checkbox("Wi-Fi", disabled)])");
    CHECK(accessibility_has_event(app.events, id, a11y::state::disabled, true));
    CHECK(accessibility_has_event(app.events, id, a11y::state::focusable, false));
}

TEST_CASE("accessibility.actions") {
    int clicks = 0;
    aqr::signal wifi = false;
    aqr::signal level = 4;
    aqr::signal choice = 2;
    aqr::signal night = false;
    accessibility_fixture app{aqr::column({
        aqr::button("OK").on_click([&] { ++clicks; }),
        aqr::button("Off").disabled(true).on_click([&] { ++clicks; }),
        aqr::checkbox(wifi).text("Wi-Fi"),
        aqr::slider(level, 0, 10),
        aqr::radio_group(choice, {1, 2}),
        aqr::toggle_switch(night).text("Night light"),
        aqr::label("Text"),
    })};

    CHECK(app.act(app.find(a11y::role::button, "OK"), a11y::action::click));
    CHECK(clicks == 1);
    CHECK(!app.act(app.find(a11y::role::button, "Off"), a11y::action::click));
    CHECK(clicks == 1);
    CHECK(app.act(app.find(a11y::role::checkbox, "Wi-Fi"), a11y::action::click));
    CHECK(aqr::untracked(wifi));
    CHECK(app.act(app.find(a11y::role::radio_button, "1"), a11y::action::click));
    CHECK(aqr::untracked(choice) == 1);
    CHECK(app.act(app.find(a11y::role::toggle_switch, "Night light"), a11y::action::click));
    CHECK(aqr::untracked(night));
    CHECK(app.act(app.find(a11y::role::slider, ""), a11y::action::set_value, 7.4));
    CHECK(aqr::untracked(level) == 7);
    CHECK(app.act(app.find(a11y::role::slider, ""), a11y::action::set_value, 99));
    CHECK(aqr::untracked(level) == 10);
    CHECK(!app.act(app.find(a11y::role::label, "Text"), a11y::action::click));
    CHECK(!app.act(a11y::new_node_id(), a11y::action::click));

    const auto ok = app.find(a11y::role::button, "OK");
    CHECK(app.act(ok, a11y::action::focus));
    CHECK(aqr::detail::element_access::updates(app.shown.root())->focus_visible);
    app.outline();
    CHECK(app.tree.focus() == ok);
    CHECK(accessibility_has_event(app.events, ok, a11y::state::focused, true));
    CHECK(!app.act(app.find(a11y::role::label, "Text"), a11y::action::focus));
    CHECK(app.tree.focus() == ok);
}

TEST_CASE("accessibility.removed_widgets_take_no_actions") {
    int clicks = 0;
    aqr::signal shown = true;
    accessibility_fixture app{aqr::column({aqr::when(shown, [&] { return aqr::button("Gone").on_click([&] { ++clicks; }); })})};
    const auto id = app.find(a11y::role::button, "Gone");
    CHECK(id != 0);
    shown.set(false);
    aqr::flush_updates();
    CHECK(!app.act(id, a11y::action::click));
    CHECK(clicks == 0);
    CHECK(app.outline() == "window");
}

TEST_CASE("accessibility.labelled_by") {
    aqr::signal title = std::string("Volume");
    const auto volume = aqr::label(title);
    const auto unit = aqr::label("percent");
    const auto slider = aqr::slider(50, 0, 100).labelled_by(volume, unit);
    const auto mute_label = aqr::row({aqr::label("Mute"), aqr::label("all")});
    const auto mute = aqr::checkbox(false).text("Off").accessible_name("Ignored").labelled_by(mute_label);
    const auto hidden = aqr::label("Brightness").visible(false);
    const auto brightness = aqr::slider(1, 0, 10).labelled_by(hidden);
    const auto elsewhere = aqr::label("Not shown");
    const auto contrast = aqr::slider(1, 0, 10).labelled_by(elsewhere);
    accessibility_fixture app{aqr::column({volume, slider, unit, mute_label, mute, hidden, brightness, contrast})};

    const auto slider_id = app.find(a11y::role::slider, "Volume percent");
    const auto volume_id = app.find(a11y::role::label, "Volume");
    CHECK(slider_id != 0);
    CHECK(volume_id != 0);
    CHECK(app.tree.labelled_by(slider_id) == std::vector{volume_id, app.find(a11y::role::label, "percent")});
    CHECK(app.tree.labels_for(volume_id) == std::vector{slider_id});
    CHECK(app.find(a11y::role::checkbox, "Mute all") != 0);

    const auto brightness_id = app.find(a11y::role::slider, "Brightness");
    CHECK(brightness_id != 0);
    CHECK(app.tree.labelled_by(brightness_id).empty());
    CHECK(app.find(a11y::role::slider, "") != 0);

    app.clear_needs_update();
    title.set("Level");
    aqr::flush_updates();
    CHECK(app.needs_update());
    app.outline();
    CHECK(app.find(a11y::role::slider, "Level percent") == slider_id);
    CHECK(std::ranges::any_of(app.events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::property_change>(&event);
        return change && change->target == slider_id && change->property == a11y::property::name;
    }));
}

TEST_CASE("accessibility.text_inputs") {
    aqr::signal value = std::string("hello world");
    const auto input = aqr::text_input(value).placeholder("Search");
    accessibility_fixture app{aqr::column({input, aqr::text_area("one\ntwo\nthree").wrap(false)})};

    const auto id = app.find(a11y::role::text_box, "Search");
    const auto* box = app.tree.find(id);
    CHECK((box && box->text && !box->text->multi_line));
    CHECK((box && box->text->value == "hello world"));
    CHECK((box && box->text->words == std::vector<std::pair<std::size_t, std::size_t>>{{0, 5}, {6, 11}}));
    CHECK((box && box->text->lines.size() == 1 && box->text->lines[0].carets.size() == 12));

    if (box && box->text->lines.size() == 1) {
        const auto& carets = box->text->lines[0].carets;
        CHECK(std::ranges::is_sorted(carets));
        CHECK(carets.front() >= box->bounds.x);
        CHECK(carets.back() > carets.front());
        const auto first = a11y::character_bounds(*box->text, 0);
        CHECK((first && first->width > 0 && aqr::contains(box->bounds, {first->x + 1, first->y + 1})));
    }

    const auto area = app.tree.find(app.find(a11y::role::text_box, ""));
    CHECK((area && area->text && area->text->multi_line && area->text->lines.size() == 3));

    if (area && area->text->lines.size() == 3) {
        CHECK(area->text->lines[1].start == 4);
        CHECK(area->text->lines[1].end == 7);
        CHECK(area->text->lines[1].bounds.y > area->text->lines[0].bounds.y);
    }

    CHECK(app.act(id, a11y::action::focus));
    app.clear_needs_update();
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = id, .action = a11y::action::set_selection, .value = 0, .anchor = 6, .caret = 11}));
    CHECK(input.anchor() == 6);
    CHECK(input.caret() == 11);
    CHECK(app.needs_update());
    app.outline();
    box = app.tree.find(id);
    CHECK((box && box->text->selection_start == 6 && box->text->selection_end == 11 && box->text->caret == 11));
    CHECK(has_property_event(app.events, id, a11y::property::selection));
    CHECK(has_property_event(app.events, id, a11y::property::caret));

    aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::unknown, .modifiers = {}, .text = "there"});
    aqr::flush_updates();
    CHECK(aqr::untracked(value) == "hello there");
    app.outline();
    CHECK(std::ranges::count_if(app.events, [](const a11y::tree_event& event) { return std::holds_alternative<a11y::text_change>(event); }) == 1);
    CHECK(std::ranges::any_of(app.events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::text_change>(&event);
        return change && change->target == id && change->start == 6 && change->removed == "world" && change->inserted == "there";
    }));

    value.set("n\u00e9");
    aqr::flush_updates();
    app.outline();
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = id, .action = a11y::action::set_selection, .value = 0, .anchor = 2, .caret = 40}));
    CHECK(input.anchor() == 1);
    CHECK(input.caret() == 3);

    const auto query = aqr::label("Query");
    accessibility_fixture labelled{aqr::column({query, aqr::text_input("").placeholder("Search").labelled_by(query)})};
    CHECK(labelled.find(a11y::role::text_box, "Query") != 0);
}

TEST_CASE("accessibility.menus") {
    int saved = 0;
    aqr::signal wrap = true;
    const auto menu = aqr::menu(
        aqr::menu_item("Save").shortcut({.key = aqr::key::s, .modifiers = {.control = true}}).on_click([&] { ++saved; }),
        aqr::menu_separator(),
        aqr::menu_check("Wrap", wrap),
        aqr::submenu("Recent", aqr::menu_item("a.txt"))
    );
    accessibility_fixture app{menu};
    CHECK(app.tree.describe() == R"(window[menu[menu_item("Save", shortcut "Ctrl+S"), separator, check_menu_item("Wrap", checked), menu_item("Recent", collapsed)]])");

    CHECK(app.act(app.find(a11y::role::menu_item, "Save"), a11y::action::click));
    CHECK(saved == 1);
    CHECK(app.act(app.find(a11y::role::menu_item, "Recent"), a11y::action::click));
    app.outline();
    CHECK(app.tree.has_state(app.find(a11y::role::menu_item, "Recent"), a11y::state::expanded));
    CHECK(app.act(app.find(a11y::role::check_menu_item, "Wrap"), a11y::action::click));
    CHECK(!aqr::untracked(wrap));
}

TEST_CASE("accessibility.fields") {
    aqr::signal size = std::string("Medium");
    const auto chooser = aqr::select(size, std::vector<std::string>{"Small", "Medium", "Large"})
                             .option_locale([](const std::string& option) { return option == "Large" ? "fr_FR" : "en_US"; });
    const auto empty = aqr::select(std::string(), std::vector<std::string>{"A"}).placeholder("Pick one");
    const auto title = aqr::label("Size");
    accessibility_fixture app{aqr::column({title, aqr::select(size, std::vector<std::string>{"Small", "Medium", "Large"}).labelled_by(title), chooser, empty})};
    CHECK(app.tree.describe() == R"(window[label("Size"), combo_box("Size", value "Medium", collapsed), combo_box(value "Medium", collapsed), combo_box("Pick one", collapsed)])");

    const auto field = app.find(a11y::role::combo_box, "");
    CHECK(app.act(field, a11y::action::click));
    app.outline();
    CHECK(app.tree.has_state(field, a11y::state::expanded));

    const auto content = aqr::detail::element_access::node_of(chooser)->popup()->content;
    accessibility_fixture list{content};
    CHECK(list.tree.describe() == R"(window[list_box[option("Small"), option("Medium", selected), option("Large")]])");
    const auto box = list.find(a11y::role::list_box, "");
    const auto medium = list.find(a11y::role::option, "Medium");
    CHECK(list.tree.find(box)->active_descendant == medium);
    CHECK(list.act(box, a11y::action::focus));
    list.outline();
    CHECK(list.tree.focus() == medium);

    const auto large = list.find(a11y::role::option, "Large");
    REQUIRE(large);
    CHECK(list.tree.find(large)->locale == "fr_FR");
    CHECK(list.act(large, a11y::action::click));
    CHECK(aqr::untracked(size) == "Large");
    list.outline();
    CHECK(list.tree.has_state(list.find(a11y::role::option, "Large"), a11y::state::selected));
    CHECK(list.tree.find(box)->active_descendant == list.find(a11y::role::option, "Large"));
    CHECK(std::ranges::any_of(list.events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::property_change>(&event);
        return change && change->target == box && change->property == a11y::property::active_descendant;
    }));
}

TEST_CASE("accessibility.tabs") {
    aqr::signal<std::size_t> page = 0;
    accessibility_fixture app{aqr::tabs(page, aqr::tab("General", [] { return aqr::button("Apply"); }), aqr::tab("Sound", [] { return aqr::label("Volume"); }), aqr::tab("Advanced", [] { return aqr::label("More"); }).disabled(true))};
    CHECK(app.tree.describe() == R"(window[tab_list[tab("General", selected, 1 of 3), tab("Sound", 2 of 3), tab("Advanced", 3 of 3, disabled)], tab_panel("General")[button("Apply")]])");
    const auto general = app.find(a11y::role::tab, "General");
    const auto first_panel = app.find(a11y::role::tab_panel, "General");
    CHECK((app.tree.labelled_by(first_panel) == std::vector{general}));

    const auto sound = app.find(a11y::role::tab, "Sound");
    CHECK(app.act(sound, a11y::action::click));
    CHECK(aqr::untracked(page) == 1);
    CHECK(app.outline() == R"(window[tab_list[tab("General", 1 of 3), tab("Sound", selected, 2 of 3), tab("Advanced", 3 of 3, disabled)], tab_panel("Sound")[label("Volume")]])");
    CHECK(accessibility_has_event(app.events, sound, a11y::state::selected, true));
    CHECK(accessibility_has_event(app.events, general, a11y::state::selected, false));
    CHECK(app.find(a11y::role::tab_panel, "Sound") != first_panel);
    CHECK(!app.act(app.find(a11y::role::tab, "Advanced"), a11y::action::click));
    CHECK(aqr::untracked(page) == 1);

    aqr::signal documents = std::vector<int>{1, 2};
    aqr::signal<std::optional<int>> open(1);
    accessibility_fixture editor{aqr::keyed_tabs(open, documents, [](int id) { return id; }, [](aqr::signal<int> id) { return aqr::tab(std::format("Doc {}", id()), [] { return aqr::label("Text"); }).closable(); }).on_close([=](int id) { documents.update([&](std::vector<int>& values) { std::erase(values, id); }); })};
    CHECK(editor.tree.describe() == R"(window[tab_list[tab("Doc 1", selected, 1 of 2)[button("Close")], tab("Doc 2", 2 of 2)[button("Close")]], tab_panel("Doc 1")[label("Text")]])");
    CHECK(editor.act(editor.find(a11y::role::button, "Close"), a11y::action::click));
    CHECK(aqr::untracked(open) == 2);
    CHECK(editor.outline() == R"(window[tab_list[tab("Doc 2", selected, 1 of 1)[button("Close")]], tab_panel("Doc 2")[label("Text")]])");
}

TEST_CASE("accessibility.translated_tab_close") {
    const auto previous_language = aqr::language();
    aqr::set_language("en");
    aqr::signal<std::optional<int>> first(1);
    aqr::signal<std::optional<int>> second(1);
    aqr::signal documents = std::vector{1};
    aqr::signal overrides = aqr::translation_overrides{{"close_tab", "Close", "Dismiss"}};
    const auto tab = [](aqr::signal<int>) { return aqr::tab("Document", [] { return aqr::label("Document contents"); }).closable(); };
    accessibility_fixture editor{aqr::column(
        aqr::keyed_tabs(first, documents, [](int id) { return id; }, tab).on_close([](int) {}), aqr::provide(overrides, aqr::keyed_tabs(second, documents, [](int id) { return id; }, tab).on_close([](int) {}))
    )};
    const auto close = editor.find(a11y::role::button, "Close");
    const auto dismiss = editor.find(a11y::role::button, "Dismiss");
    CHECK(close != 0);
    CHECK(dismiss != 0);
    editor.clear_needs_update();

    aqr::set_language("fr-CA");
    aqr::flush_updates();
    CHECK(editor.needs_update());
    editor.outline();
    CHECK(editor.find(a11y::role::button, "Fermer") == close);
    CHECK(editor.find(a11y::role::button, "Dismiss") == dismiss);
    editor.clear_needs_update();

    overrides.set({{"previous_month", "Previous month", "Earlier"}});
    aqr::flush_updates();
    CHECK(editor.needs_update());
    editor.outline();
    const auto* second_close = editor.tree.find(dismiss);
    CHECK((second_close && second_close->name == "Fermer"));
    aqr::set_language(previous_language);
    aqr::flush_updates();
}

TEST_CASE("accessibility.lists") {
    const auto items = aqr::list(numbers(100), [](int value) { return value; }, [](aqr::signal<int> value) { return aqr::label([value] { return std::format("Item {}", value()); }); }).size(aqr::size{200, 60});
    accessibility_fixture app{items};
    const auto list = app.tree.find(app.find(a11y::role::list, ""));
    CHECK((list && !list->children.empty() && list->children.size() < 100));
    const auto* first = list ? app.tree.find(list->children.front()) : nullptr;
    CHECK((first && first->role == a11y::role::list_item && first->position == 1 && first->set_size == 100));
    CHECK((first && first->children.size() == 1 && app.tree.find(first->children.front())->name == "Item 0"));
    CHECK(app.tree.describe().starts_with(R"(window[list[list_item(1 of 100)[label("Item 0")], list_item(2 of 100)[label("Item 1")])"));
}

TEST_CASE("accessibility.tables") {
    aqr::signal<std::optional<int>> selected(1);
    aqr::signal<std::optional<aqr::table_sort>> order(aqr::table_sort{.column = 0, .order = aqr::sort_order::descending});
    const auto cell = [](std::string prefix) {
        return [prefix](aqr::signal<int> value) { return aqr::label([=] { return std::format("{}{}", prefix, value()); }); };
    };
    const auto content = aqr::table(numbers(50), [](int value) { return value; }, aqr::table_column<int>("Name", cell("n")), aqr::table_column<int>("Size", cell("s")).sortable(false)).size(aqr::size{300, 120}).selection(selected).sort(order);
    accessibility_fixture app{content};
    CHECK(app.tree.describe().starts_with(
        R"(window[table(50 by 2)[row[column_header("Name", column 0, descending), column_header("Size", column 1)], )"
        R"(row(1 of 50)[cell(column 0)[label("n0")], cell(column 1)[label("s0")]], row(selected, 2 of 50)[cell(selected, column 0)[label("n1")])"
    ));
    const auto table = app.find(a11y::role::table, "");
    const auto cell_id = app.tree.cell_at(table, 1, 1);
    CHECK((cell_id && app.tree.find(app.tree.find(*cell_id)->children.front())->name == "s1"));
    CHECK((cell_id && app.tree.cell_position(*cell_id) == std::pair<std::size_t, std::size_t>{1, 1}));
    CHECK((cell_id && app.tree.table_of(*cell_id) == table));
    CHECK(app.tree.column_header(table, 1) == app.find(a11y::role::column_header, "Size"));
    CHECK(app.tree.selected_rows(table) == std::vector<std::size_t>{1});
    CHECK(!app.tree.cell_at(table, 40, 0));

    CHECK(app.act(table, a11y::action::focus));
    aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::down, .modifiers = {}, .text = {}});
    aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::right, .modifiers = {}, .text = {}});
    aqr::flush_updates();
    app.outline();
    const auto current = app.tree.focus();
    CHECK((current && app.tree.cell_position(*current) == std::pair<std::size_t, std::size_t>{0, 1}));
    CHECK(app.tree.find(table)->active_descendant == current);

    CHECK(app.act(app.find(a11y::role::column_header, "Name"), a11y::action::click));
    CHECK(aqr::untracked(order) == aqr::table_sort{.column = 0, .order = aqr::sort_order::ascending});
    CHECK(!app.act(app.find(a11y::role::column_header, "Size"), a11y::action::click));
    app.outline();
    CHECK(app.tree.find(app.find(a11y::role::column_header, "Name"))->sort == a11y::sort_order::ascending);
}

TEST_CASE("accessibility.virtual_table_cell_coordinates") {
    const auto make = [](aqr::signal<int> row) { return aqr::label(std::to_string(row())); };
    aqr::signal order = std::vector<std::size_t>{};
    aqr::signal middle = true;
    const auto content =
        aqr::table(numbers(50), std::identity{}, aqr::table_column<int>("A", make).width(250), aqr::table_column<int>("B", make).width(250).visible(middle), aqr::table_column<int>("C", make).width(250))
            .row_height(32)
            .column_order(order);
    accessibility_fixture app{content};
    const auto table = app.find(a11y::role::table, "");
    REQUIRE(table != 0);
    REQUIRE(app.tree.find(table)->table);
    CHECK(app.tree.find(table)->table->rows == 50);
    CHECK(app.tree.find(table)->table->columns == 3);
    const auto cell = app.tree.cell_at(table, 0, 2);
    REQUIRE(cell);
    CHECK(app.tree.find(*cell)->children.empty());

    REQUIRE(app.act(table, a11y::action::focus));
    CHECK(press(app.shown.root(), aqr::key::end));
    app.outline();
    CHECK(content.scroll_offset().x > 0);
    CHECK(app.tree.focus() == cell);
    REQUIRE(app.tree.find(*cell)->children.size() == 1);
    CHECK(app.tree.find(app.tree.find(*cell)->children.front())->name == "0");

    middle.set(false);
    order.set({2, 0, 1});
    aqr::flush_updates();
    app.outline();
    CHECK(app.tree.find(table)->table->columns == 2);
    CHECK(app.tree.cell_at(table, 0, 0) == cell);
}

TEST_CASE("accessibility.table_column_order_and_visibility") {
    aqr::signal shown = false;
    aqr::signal<std::vector<std::size_t>> order(std::vector<std::size_t>{2, 0, 1});
    const auto cell = [](std::string prefix) {
        return [prefix](aqr::signal<int> value) { return aqr::label([=] { return std::format("{}{}", prefix, value()); }); };
    };
    const auto content = aqr::table(
                             numbers(5), [](int value) { return value; }, aqr::table_column<int>("A", cell("a")),
                             aqr::table_column<int>("B", cell("b")).visible([=] { return shown(); }), aqr::table_column<int>("C", cell("c"))
    )
                             .column_order(order)
                             .size(aqr::size{300, 120});
    accessibility_fixture app{content};
    CHECK(app.tree.describe().starts_with(
        R"(window[table(5 by 2)[row[column_header("C", column 0), column_header("A", column 1)], )"
        R"(row(1 of 5)[cell(column 0)[label("c0")], cell(column 1)[label("a0")]])"
    ));
}

void show_tooltip(accessibility_fixture& app, const aqr::widget& owner, aqr::rect bounds) {
    aqr::canvas frame(app.atlas, 1);
    aqr::paint_window(app.shown, {400, 300}, frame);
    const auto node = aqr::detail::element_access::node_of(owner);
    const auto content = aqr::detail::tooltip_content(*node->tooltip());
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    content.measure(1);
    content.arrange({0, 0, bounds.width, bounds.height});
    a11y::tree_update update{.nodes = {}, .root = app.window_id, .focus = {}};
    a11y::node window;
    window.role = a11y::role::window;
    app.targets.clear();
    window.children = aqr::detail::collect_accessibility(app.shown.root(), update, app.targets);
    aqr::detail::describe_tooltip(*node, content, 1'000'000, bounds, update, window.children);
    update.nodes.emplace_back(app.window_id, std::move(window));
    app.events = app.tree.apply(std::move(update));
    aqr::detail::element_access::unmount(content);
}

TEST_CASE("accessibility.tooltip_nodes") {
    const auto save = aqr::button("Save").tooltip("Saves the file");
    const auto rich = aqr::button("Info").tooltip(aqr::column({aqr::label("Line one"), aqr::label("Line two")}));
    accessibility_fixture app{aqr::column({save, rich})};

    show_tooltip(app, save, {50, 60, 120, 30});
    CHECK(app.tree.describe().starts_with(R"(window[button("Save", description "Saves the file")[tool_tip("Saves the file")], )"));
    const auto tip = app.find(a11y::role::tool_tip, "Saves the file");
    CHECK(app.tree.described_by(app.find(a11y::role::button, "Save")) == std::vector{tip});
    const auto* shown = app.tree.find(tip);
    CHECK((shown && shown->bounds.x == 50 && shown->bounds.y == 60 && shown->bounds.width == 120));
    CHECK(std::ranges::any_of(app.events, [&](const a11y::tree_event& event) {
        const auto* change = std::get_if<a11y::state_change>(&event);
        return change && change->target == tip && change->state == a11y::state::showing && change->on;
    }));

    app.outline();
    CHECK(app.find(a11y::role::tool_tip, "Saves the file") == 0);
    show_tooltip(app, rich, {10, 200, 100, 50});
    CHECK(app.tree.describe().ends_with(R"(button("Info")[tool_tip[label("Line one"), label("Line two")]]])"));
    const auto* line = app.tree.find(app.find(a11y::role::label, "Line one"));
    CHECK((line && line->bounds.x >= 10 && line->bounds.y >= 200));
}

TEST_CASE("accessibility.number_inputs") {
    aqr::signal value = 5;
    const auto field = aqr::number_input(value).min(0).max(20).step(5);
    accessibility_fixture app{field};
    const auto id = app.find(a11y::role::spin_button, "");
    const auto* spin = app.tree.find(id);
    CHECK((spin && spin->value == a11y::range_value{.current = 5, .min = 0, .max = 20, .step = 5}));
    CHECK((spin && spin->value_text == "5"));
    CHECK((spin && spin->children.size() == 1 && app.tree.find(spin->children.front())->role == a11y::role::text_box));

    CHECK(app.act(id, a11y::action::set_value, 12.6));
    CHECK(aqr::untracked(value) == 13);
    CHECK(app.act(id, a11y::action::set_value, 99));
    CHECK(aqr::untracked(value) == 20);
    app.outline();
    CHECK(app.tree.find(id)->value_text == "20");

    aqr::signal<std::optional<double>> amount(std::nullopt);
    accessibility_fixture empty{aqr::number_input(amount)};
    CHECK(!empty.tree.find(empty.find(a11y::role::spin_button, ""))->value);
}

TEST_CASE("accessibility.composite_field_editor_label") {
    aqr::signal name = std::string("Unit price");
    const auto label = aqr::label(name);
    const auto field = aqr::number_input(5).labelled_by(label).placeholder("Amount in dollars").prefix("$").accessible_description("US dollars");
    accessibility_fixture app{aqr::row(label, field)};
    const auto editor = app.find(a11y::role::text_box, "Unit price");
    const auto spin = app.find(a11y::role::spin_button, "Unit price");
    REQUIRE(editor);
    REQUIRE(spin);
    CHECK(app.tree.labelled_by(editor) == std::vector{app.find(a11y::role::label, "Unit price")});
    CHECK(app.tree.find(editor)->description == "US dollars");
    CHECK(app.tree.find(spin)->value_text == "$5");
    CHECK(app.tree.find(editor)->text->value == "5");
    CHECK(app.act(editor, a11y::action::focus));

    name.set("Prix unitaire");
    app.outline();
    CHECK(app.find(a11y::role::text_box, "Prix unitaire") == editor);
    CHECK(app.tree.focus() == editor);
}

TEST_CASE("accessibility.field_validation") {
    const auto field = aqr::number_input(5).min(0).max(20).accessible_name("Quantity");
    accessibility_fixture app{field};
    const auto editor = app.find(a11y::role::text_box, "Quantity");
    const auto spin = app.find(a11y::role::spin_button, "Quantity");
    REQUIRE(editor);
    REQUIRE(spin);
    const auto enter = [&](std::string text) {
        const auto end = app.tree.find(editor)->text->value.size();
        REQUIRE(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = editor, .action = a11y::action::replace_text, .caret = end, .text = std::move(text)}));
        app.outline();
    };
    enter("");
    CHECK(field.invalid());
    CHECK(app.tree.has_state(spin, a11y::state::invalid_entry));
    CHECK(accessibility_has_event(app.events, editor, a11y::state::invalid_entry, true));

    enter("12");
    CHECK_FALSE(field.invalid());
    CHECK_FALSE(app.tree.has_state(spin, a11y::state::invalid_entry));
    CHECK(accessibility_has_event(app.events, editor, a11y::state::invalid_entry, false));
}

TEST_CASE("accessibility.inline_links") {
    int activations = 0;
    const auto text = aqr::label("Lire : ", aqr::link("Aide", [&] { ++activations; }), " ou ", aqr::link("Détails", "https://example.com"));
    accessibility_fixture app{text};
    const auto help = app.find(a11y::role::link, "Aide");
    const auto details = app.find(a11y::role::link, "Détails");
    REQUIRE(help);
    REQUIRE(details);
    CHECK(app.tree.find(help)->hyperlink->start == 7);
    CHECK(app.tree.find(details)->hyperlink->uri == "https://example.com");
    CHECK(app.act(help, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == help);
    CHECK(app.act(help, a11y::action::click));
    CHECK(activations == 1);
    CHECK(app.act(details, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == details);
}

TEST_CASE("accessibility.color_editor_controls") {
    const auto red = aqr::rgb(0xff0000);
    const auto blue = aqr::rgb(0x0000ff);
    const auto color = aqr::color_editor(red).alpha().palette({red, blue});
    accessibility_fixture app{color};
    const auto saturation = app.find(a11y::role::slider, "Saturation");
    const auto brightness = app.find(a11y::role::slider, "Brightness");
    const auto hue = app.find(a11y::role::slider, "Hue");
    const auto opacity = app.find(a11y::role::slider, "Opacity");
    REQUIRE(saturation);
    REQUIRE(brightness);
    REQUIRE(hue);
    REQUIRE(opacity);
    CHECK(app.act(saturation, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == saturation);
    CHECK(app.act(brightness, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == brightness);
    CHECK(app.act(brightness, a11y::action::set_value, 50));
    CHECK(std::abs(color.shown().v - 0.5f) < 1e-5f);
    CHECK(app.act(opacity, a11y::action::set_value, 25));
    CHECK(std::abs(color.shown().a - 0.25f) < 1e-5f);
    app.outline();
    const auto swatch = app.find(a11y::role::radio_button, "#0000ff");
    REQUIRE(swatch);
    CHECK(app.act(swatch, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == swatch);
    CHECK(app.act(swatch, a11y::action::click));
    app.outline();
    CHECK(app.tree.has_state(swatch, a11y::state::checked));
}

TEST_CASE("accessibility.dock_controls") {
    const auto panel = [](std::string name) {
        return aqr::dock_panel(name, name, [](bool) { return aqr::element(aqr::label("Panel")); }).closable();
    };
    aqr::signal<aqr::dock_layout> layout(aqr::dock_layout{.start = {.groups = {{.panels = {"First", "Second"}}}}});
    const auto dock = aqr::dock(aqr::label("Center"), {panel("First"), panel("Second")}).layout(layout);
    accessibility_fixture app{dock};
    const auto first = app.find(a11y::role::tab, "First");
    const auto second = app.find(a11y::role::tab, "Second");
    REQUIRE(first);
    REQUIRE(second);
    const auto tab_list = app.tree.parent(second);
    REQUIRE(tab_list);
    CHECK(app.tree.find(*tab_list)->role == a11y::role::tab_list);
    CHECK(app.find(a11y::role::button, "Close") != 0);
    CHECK(app.find(a11y::role::button, "Float panel") != 0);
    CHECK(app.act(first, a11y::action::focus));
    CHECK(aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::right}));
    app.outline();
    CHECK(layout().start.groups.at(0).selected == 1);
    CHECK(app.tree.has_state(second, a11y::state::selected));
    CHECK(app.tree.focus() == second);
    CHECK(app.act(first, a11y::action::click));
    CHECK(layout().start.groups.at(0).selected == 0);
}

TEST_CASE("accessibility.title_bar_close") {
    accessibility_fixture app{aqr::title_bar("Title")};
    const auto close = app.find(a11y::role::button, "Close");
    REQUIRE(close);
    CHECK(app.act(close, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == close);
}

TEST_CASE("accessibility.time_picker_segments") {
    using namespace std::chrono_literals;
    aqr::signal time = 14h + 30min;
    aqr::signal cycle = aqr::hour_cycle::h12;
    const auto clock = aqr::time_picker(time).hour_cycle(cycle).accessible_name("Delivery time");
    accessibility_fixture app{clock};
    const auto group = app.find(a11y::role::group, "Delivery time");
    REQUIRE(group);
    CHECK(app.tree.find(group)->value_text == "2:30 PM");
    const auto period = app.find(a11y::role::spin_button, "Delivery time, AM or PM");
    REQUIRE(period);
    CHECK(app.act(period, a11y::action::focus));
    app.outline();
    CHECK(app.tree.focus() == period);
    CHECK(app.act(period, a11y::action::set_value, 0));
    CHECK(time() == 2h + 30min);

    cycle.set(aqr::hour_cycle::h24);
    app.outline();
    CHECK(app.tree.find(group)->value_text == "02:30");
    CHECK(app.tree.find(period) == nullptr);
    CHECK(app.tree.focus() == app.find(a11y::role::spin_button, "Delivery time, Minutes"));
}

TEST_CASE("accessibility.calendar_days") {
    using namespace std::chrono_literals;
    aqr::signal day = 2026y / std::chrono::November / 30d;
    const auto picker = aqr::date_picker(day);
    accessibility_fixture field{picker};
    const auto content = aqr::detail::element_access::node_of(picker)->popup()->content;
    accessibility_fixture app{content};
    const auto calendar = app.find(a11y::role::calendar, "November 2026");
    const auto& conventions = aqr::untracked(aqr::current_locale);
    const auto day_name = [&](std::chrono::year_month_day date) { return aqr::format_date(date, conventions, aqr::date_style::long_date); };
    const auto selected = app.find(a11y::role::button, day_name(2026y / std::chrono::November / 30d));
    const auto december = app.find(a11y::role::button, day_name(2026y / std::chrono::December / 1d));
    REQUIRE(calendar);
    REQUIRE(december);
    CHECK(app.tree.has_state(selected, a11y::state::selected));
    CHECK(app.act(december, a11y::action::focus));
    app.outline();
    CHECK(app.find(a11y::role::calendar, "December 2026") == calendar);
    CHECK(app.tree.focus() == december);
    CHECK(app.act(december, a11y::action::click));
    CHECK(day() == 2026y / std::chrono::December / 1d);
    CHECK(app.act(app.find(a11y::role::button, "Previous month"), a11y::action::click));
    app.outline();
    CHECK(app.find(a11y::role::calendar, "November 2026") == calendar);
}

TEST_CASE("accessibility.language_and_announcement") {
    aqr::signal spoken = std::string("Ready");
    aqr::signal locale = std::string("en_US");
    const auto status = aqr::label("Summary").accessible_locale(locale).accessible_announcement(spoken);
    accessibility_fixture app{status};
    const auto id = app.find(a11y::role::label, "Summary");
    REQUIRE(id);
    CHECK_FALSE(has_property_event(app.events, id, a11y::property::announcement));

    locale.set("fr_FR.UTF-8");
    spoken.set("Commande mise à jour");
    app.outline();
    CHECK(app.tree.find(id)->locale == "fr_FR.UTF-8");
    CHECK(std::ranges::contains(app.tree.find(id)->text->default_attributes, std::pair<std::string, std::string>{"language", "fr-FR"}));
    CHECK(has_property_event(app.events, id, a11y::property::locale));
    CHECK(has_property_event(app.events, id, a11y::property::announcement));

    spoken.set("");
    app.outline();
    CHECK_FALSE(has_property_event(app.events, id, a11y::property::announcement));
}

TEST_CASE("accessibility.text_editing") {
    aqr::signal<std::string> value = std::string("hello world");
    const auto input = aqr::text_input(value).placeholder("Name");
    accessibility_fixture app{input};
    std::string clipboard;
    std::function<void(std::string)> pending;
    aqr::detail::element_access::updates(app.shown.root())->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string text) { clipboard = std::move(text); },
        .request_clipboard_text = [&](std::function<void(std::string)> on_text) { pending = std::move(on_text); },
    });
    const auto id = app.find(a11y::role::text_box, "Name");
    const auto edit = [&](a11y::action action, std::size_t anchor, std::size_t caret, std::string text = {}) {
        const bool done = aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = id, .action = action, .value = 0, .anchor = anchor, .caret = caret, .text = std::move(text)});
        aqr::flush_updates();
        return done;
    };

    CHECK(edit(a11y::action::replace_text, 6, 11, "there"));
    CHECK(aqr::untracked(value) == "hello there");
    CHECK(edit(a11y::action::replace_text, 5, 5, ","));
    CHECK(aqr::untracked(value) == "hello, there");
    input.undo();
    CHECK(aqr::untracked(value) == "hello there");

    CHECK(edit(a11y::action::copy_text, 0, 5));
    CHECK(clipboard == "hello");
    CHECK(aqr::untracked(value) == "hello there");
    CHECK(edit(a11y::action::cut_text, 5, 11));
    CHECK(clipboard == " there");
    CHECK(aqr::untracked(value) == "hello");
    CHECK(edit(a11y::action::paste_text, 0, 0));
    CHECK(static_cast<bool>(pending));

    if (pending) {
        pending("Oh, ");
    }

    aqr::flush_updates();
    CHECK(aqr::untracked(value) == "Oh, hello");

    aqr::signal<std::string> digits = std::string("12");
    accessibility_fixture filtered{aqr::text_input(digits).filter([](std::string_view text) { return std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; }); })};
    const auto box = filtered.find(a11y::role::text_box, "");
    aqr::detail::perform_accessibility_action(filtered.shown.root(), filtered.targets, {.target = box, .action = a11y::action::replace_text, .value = 0, .anchor = 2, .caret = 2, .text = "x"});
    CHECK(aqr::untracked(digits) == "12");
}

TEST_CASE("accessibility.read_only_text") {
    aqr::signal<std::string> value = std::string("fixed");
    aqr::signal read_only = true;
    accessibility_fixture app{aqr::text_input(value).read_only(read_only).placeholder("Code")};
    std::string clipboard;
    aqr::detail::element_access::updates(app.shown.root())->services = std::make_shared<aqr::detail::window_services>(aqr::detail::window_services{
        .set_clipboard_text = [&](std::string text) { clipboard = std::move(text); },
        .request_clipboard_text = [&](std::function<void(std::string)>) { clipboard = "requested"; },
    });
    const auto id = app.find(a11y::role::text_box, "Code");
    CHECK(app.tree.describe() == R"(window[text_box("Code", text "fixed", read only)])");
    CHECK(app.tree.has_state(id, a11y::state::read_only));
    CHECK((app.tree.find(id)->actions == std::vector{a11y::action::set_selection, a11y::action::copy_text}));
    const auto edit = [&](a11y::action action, std::size_t anchor, std::size_t caret, std::string text = {}) {
        const bool done = aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = id, .action = action, .value = 0, .anchor = anchor, .caret = caret, .text = std::move(text)});
        aqr::flush_updates();
        return done;
    };

    CHECK(!edit(a11y::action::replace_text, 0, 5, "other"));
    CHECK(!edit(a11y::action::cut_text, 0, 5));
    CHECK(!edit(a11y::action::paste_text, 0, 0));
    CHECK(clipboard.empty());
    CHECK(aqr::untracked(value) == "fixed");
    CHECK(edit(a11y::action::copy_text, 0, 3));
    CHECK(clipboard == "fix");
    CHECK(edit(a11y::action::set_selection, 1, 4));

    read_only.set(false);
    aqr::flush_updates();
    app.outline();
    CHECK(accessibility_has_event(app.events, id, a11y::state::read_only, false));
    CHECK(std::ranges::contains(app.tree.find(id)->actions, a11y::action::replace_text));
    CHECK(edit(a11y::action::replace_text, 0, 5, "other"));
    CHECK(aqr::untracked(value) == "other");
}

TEST_CASE("accessibility.table_row_focus") {
    const auto cell = [](aqr::signal<int> value) { return aqr::label([=] { return std::format("n{}", value()); }); };
    const auto content = aqr::table(numbers(10), [](int value) { return value; }, aqr::table_column<int>("Name", cell), aqr::table_column<int>("Size", cell)).size(aqr::size{300, 120}).cell_focus(false);
    accessibility_fixture app{content};
    const auto table = app.find(a11y::role::table, "");

    CHECK(app.act(table, a11y::action::focus));
    aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::down, .modifiers = {}, .text = {}});
    aqr::flush_updates();
    app.outline();
    const auto current = app.tree.focus();
    const auto row = current ? app.tree.find(*current) : nullptr;
    CHECK((row && row->role == a11y::role::row && row->position == 1));
    CHECK(app.tree.find(table)->active_descendant == current);
}

TEST_CASE("accessibility.table_row_selection") {
    aqr::signal<std::vector<int>> chosen(std::vector<int>{});
    const auto cell_label = [](aqr::signal<int> value) { return aqr::label([=] { return std::format("{}", value()); }); };
    accessibility_fixture app{aqr::table(numbers(10), [](int value) { return value; }, aqr::table_column<int>("A", cell_label)).size(aqr::size{200, 120}).selection(chosen)};
    const auto table = app.find(a11y::role::table, "");
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = table, .action = a11y::action::select_item, .value = 0, .anchor = 2, .caret = 0, .text = {}}));
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = table, .action = a11y::action::select_item, .value = 0, .anchor = 4, .caret = 0, .text = {}}));
    aqr::flush_updates();
    CHECK(aqr::untracked(chosen) == std::vector{2, 4});
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = table, .action = a11y::action::deselect_item, .value = 0, .anchor = 2, .caret = 0, .text = {}}));
    aqr::flush_updates();
    CHECK(aqr::untracked(chosen) == std::vector{4});
    app.outline();
    CHECK(app.tree.selected_rows(table) == std::vector<std::size_t>{4});
    const auto cell = app.tree.cell_at(table, 4, 0);
    CHECK((cell && app.tree.has_state(*cell, a11y::state::selected)));
    CHECK(!app.tree.has_state(*app.tree.cell_at(table, 3, 0), a11y::state::selected));
    CHECK(app.tree.find(table)->selection);
    CHECK(app.tree.find(table)->selection->multiple);

    const auto table_action = [&](a11y::action action) {
        const bool done = aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = table, .action = action, .value = 0, .anchor = 0, .caret = 0, .text = {}});
        aqr::flush_updates();
        return done;
    };
    CHECK(table_action(a11y::action::select_all_items));
    CHECK(aqr::untracked(chosen) == numbers(10));
    CHECK(table_action(a11y::action::clear_item_selection));
    CHECK(aqr::untracked(chosen).empty());
    CHECK(!aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = table, .action = a11y::action::select_item, .value = 0, .anchor = 10, .caret = 0, .text = {}}));
    accessibility_fixture plain{aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", cell_label)).size(aqr::size{200, 120})};
    const auto other = plain.find(a11y::role::table, "");
    CHECK(!aqr::detail::perform_accessibility_action(plain.shown.root(), plain.targets, {.target = other, .action = a11y::action::select_item, .value = 0, .anchor = 0, .caret = 0, .text = {}}));
    CHECK(!plain.tree.find(other)->selection);

    aqr::signal<std::optional<int>> one(std::nullopt);
    accessibility_fixture single{aqr::table(numbers(5), [](int value) { return value; }, aqr::table_column<int>("A", cell_label)).size(aqr::size{200, 120}).selection(one)};
    const auto single_table = single.find(a11y::role::table, "");
    const auto act = [&](a11y::action action, std::size_t row) {
        const bool done = aqr::detail::perform_accessibility_action(single.shown.root(), single.targets, {.target = single_table, .action = action, .value = 0, .anchor = row, .caret = 0, .text = {}});
        aqr::flush_updates();
        return done;
    };
    CHECK(!act(a11y::action::select_all_items, 0));
    CHECK(act(a11y::action::select_item, 1));
    CHECK(act(a11y::action::select_item, 3));
    CHECK(aqr::untracked(one) == 3);
    CHECK(act(a11y::action::clear_item_selection, 0));
    CHECK(!aqr::untracked(one));
}

TEST_CASE("accessibility.splitter_divider") {
    aqr::signal<float> position = 120;
    const auto end = aqr::label("Details").min_width(100);
    accessibility_fixture app{aqr::split_row(aqr::label("List").min_width(50), end).position(position)};
    CHECK(app.tree.describe() == R"(window[label("List"), separator(120 in 50..299), label("Details")])");
    const auto id = app.find(a11y::role::separator, "");
    const auto* divider = app.tree.find(id);
    CHECK((divider && divider->focusable && divider->orientation == a11y::orientation::vertical));
    CHECK((divider && std::ranges::contains(divider->actions, a11y::action::set_value)));
    CHECK((divider && divider->value && divider->value->current == 120 && divider->value->min == 50 && divider->value->max == 299));

    CHECK(app.act(id, a11y::action::set_value, 200));
    CHECK(position() == 200);
    CHECK(app.act(id, a11y::action::set_value, 1000));
    CHECK(position() == 299);
    app.outline();
    divider = app.tree.find(id);
    CHECK((divider && divider->value && divider->value->current == 299));

    aqr::signal<std::optional<aqr::split_pane>> folded{std::nullopt};
    accessibility_fixture collapsing{aqr::split_row(aqr::label("List").min_width(50), aqr::label("Details")).position(120).collapsible(aqr::split_pane::start).collapsed(folded)};
    const auto collapsing_id = collapsing.find(a11y::role::separator, "");
    divider = collapsing.tree.find(collapsing_id);
    CHECK((divider && divider->value && divider->value->min == 0));
    CHECK(collapsing.act(collapsing_id, a11y::action::set_value, 10));
    CHECK(folded() == aqr::split_pane::start);
    collapsing.outline();
    const auto outline = collapsing.tree.describe();
    CHECK((outline.starts_with("window[separator(0 in 0..") && outline.ends_with(R"(, label("Details")])") && !outline.contains("List")));
}

TEST_CASE("accessibility.opted_in_accessibility") {
    int activations = 0;
    const auto card = aqr::button(aqr::row(aqr::label("Mountain Rally"), aqr::label("Europe")));
    const auto named = aqr::button(aqr::label("Hidden text")).accessible_name("Play");
    const auto swatch = aqr::draw(aqr::size{20, 20}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {})
                            .focusable()
                            .on_activate([&] { ++activations; })
                            .accessible_role(a11y::role::button)
                            .accessible_name("Red");
    const auto tile = aqr::column(aqr::label("Harbor"), aqr::label("Lights")).on_activate([&] { ++activations; });
    const auto heading = aqr::label("Library").accessible_role(a11y::role::group);
    accessibility_fixture app{aqr::column(card, named, swatch, tile, heading)};

    CHECK(app.find(a11y::role::button, "Mountain Rally Europe") != 0);
    CHECK(app.find(a11y::role::button, "Play") != 0);
    CHECK(app.find(a11y::role::group, "Library") != 0);
    const auto red = app.find(a11y::role::button, "Red");
    CHECK(red != 0);
    CHECK(app.tree.find(red)->focusable);
    CHECK(std::ranges::contains(app.tree.find(red)->actions, a11y::action::click));
    CHECK((app.act(red, a11y::action::click) && activations == 1));

    const auto harbor = app.find(a11y::role::group, "Harbor Lights");
    CHECK(harbor != 0);
    CHECK(!app.tree.find(harbor)->focusable);
    CHECK((app.act(harbor, a11y::action::click) && activations == 2));
}

TEST_CASE("accessibility.layer_bounds") {
    aqr::signal scaled = aqr::transform{}.scale(0.5f);
    const auto pressed = aqr::button("Go").width(40).height(20);
    accessibility_fixture app(aqr::column(aqr::layer(pressed).transform(scaled)).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start));
    const auto* found = app.tree.find(app.find(a11y::role::button, "Go"));
    CHECK((found && found->bounds.x == 10 && found->bounds.y == 5 && found->bounds.width == 20 && found->bounds.height == 10));

    app.clear_needs_update();
    scaled.set(aqr::transform{});
    aqr::flush_updates();
    CHECK(app.needs_update());
    app.outline();
    found = app.tree.find(app.find(a11y::role::button, "Go"));
    CHECK((found && found->bounds.x == 0 && found->bounds.width == 40));
}

TEST_CASE("accessibility.password_text_and_events") {
    aqr::signal<std::string> password = std::string("private");
    aqr::signal reveal = false;
    const auto input = aqr::password_input(password).placeholder("Password").reveal(reveal);
    accessibility_fixture app{input};
    const auto id = app.find(a11y::role::text_box, "Password");
    REQUIRE(id != 0);
    CHECK(app.tree.find(id)->password);
    CHECK(app.tree.find(id)->text->value == "\u2022\u2022\u2022\u2022\u2022\u2022\u2022");
    CHECK(!app.tree.describe().contains("private"));

    reveal.set(true);
    aqr::flush_updates();
    app.outline();
    CHECK(!app.tree.describe().contains("private"));
    CHECK(!input.describe().contains("private"));
    CHECK(std::ranges::none_of(app.events, [](const auto& event) { return std::holds_alternative<a11y::text_change>(event); }));
    password.set("new secret");
    aqr::flush_updates();
    app.outline();
    CHECK(!app.tree.describe().contains("new secret"));

    for (const auto& event : app.events) {
        if (const auto* change = std::get_if<a11y::text_change>(&event)) {
            CHECK(!change->removed.contains("private"));
            CHECK(!change->inserted.contains("secret"));
            CHECK(a11y::character_at(change->inserted, 0) == U'\u2022');
        }
    }

    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {
                                                                                       .target = id,
                                                                                       .action = a11y::action::replace_text,
                                                                                       .anchor = 0,
                                                                                       .caret = 30,
                                                                                       .text = "edited",
                                                                                   }));
    CHECK(aqr::untracked(password) == "edited");
}

TEST_CASE("accessibility.grid_view") {
    aqr::signal<std::vector<int>> chosen(std::vector<int>{1});
    const auto tile = [](aqr::signal<int> value) { return aqr::label([=] { return std::format("t{}", value()); }); };
    const auto content = aqr::grid_view(numbers(6), [](int value) { return value; }, tile).style(aqr::grid_view_style{.item_width = 100}).size(aqr::size{300, 120}).selection(chosen);
    accessibility_fixture app{content};
    CHECK(app.tree.describe().starts_with(R"(window[list[list_item(1 of 6)[label("t0")], list_item(selected, 2 of 6)[label("t1")])"));
    const auto list = app.find(a11y::role::list, "");
    CHECK(app.tree.find(list)->selection);
    CHECK(app.tree.find(list)->selection->multiple);

    CHECK(app.act(list, a11y::action::focus));
    aqr::detail::dispatch_key(app.shown.root(), {.type = aqr::key_event_type::press, .key = aqr::key::down, .modifiers = {}, .text = {}});
    aqr::flush_updates();
    app.outline();
    const auto current = app.tree.focus();
    const auto item = current ? app.tree.find(*current) : nullptr;
    CHECK((item && item->role == a11y::role::list_item && item->position == 1));
    CHECK(app.tree.find(list)->active_descendant == current);

    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = list, .action = a11y::action::select_item, .value = 0, .anchor = 4, .caret = 0, .text = {}}));
    aqr::flush_updates();
    CHECK(aqr::untracked(chosen) == std::vector{0, 4});
    CHECK(aqr::detail::perform_accessibility_action(app.shown.root(), app.targets, {.target = list, .action = a11y::action::clear_item_selection, .value = 0, .anchor = 0, .caret = 0, .text = {}}));
    aqr::flush_updates();
    CHECK(aqr::untracked(chosen).empty());
}

TEST_CASE("accessibility.grid_view_selection_shape") {
    const auto tile = [](aqr::signal<int> value) { return aqr::label([=] { return std::format("t{}", value()); }); };
    aqr::signal<std::optional<int>> one(std::nullopt);
    accessibility_fixture single{aqr::grid_view(numbers(3), [](int value) { return value; }, tile).size(aqr::size{300, 120}).selection(one)};
    const auto single_list = single.find(a11y::role::list, "");
    CHECK(single.tree.find(single_list)->selection);
    CHECK(!single.tree.find(single_list)->selection->multiple);
    accessibility_fixture plain{aqr::grid_view(numbers(3), [](int value) { return value; }, tile).size(aqr::size{300, 120})};
    CHECK(!plain.tree.find(plain.find(a11y::role::list, ""))->selection);
}
