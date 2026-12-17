#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
import aqr.gfx;
#include "widgets_helpers.hpp"

struct tile_node : aqr::detail::node {
    tile_node(int value, float height) : value(value), height(height) {}

    int value;
    float height;

    void inspect(aqr::diagnostics& into) const override { into.kind(std::format("tile{}", value)); }
    aqr::size natural_size(float) override { return {10, height}; }
    void paint(aqr::canvas&) const override {}
};

struct tiles {
    std::map<int, std::shared_ptr<tile_node>> nodes;
    std::map<int, aqr::signal<aqr::grid_item_state>> states;
    std::function<float(int)> height = [](int) { return 10.0f; };

    auto factory() {
        return [this](aqr::signal<int> item, aqr::signal<aqr::grid_item_state> state) {
            const auto node = std::make_shared<tile_node>(item(), height(item()));
            nodes.insert_or_assign(item(), node);
            states.insert_or_assign(item(), state);
            return aqr::element(node);
        };
    }

    const tile_node& at(int value) const { return *nodes.at(value); }
    aqr::point center(int value) const {
        const auto box = at(value).bounds();
        return {box.x + box.width / 2, box.y + box.height / 2};
    }
};

aqr::grid_view_style grid_style() {
    return {.item_width = 50, .spacing = 0, .preferred_size = aqr::size{200, 100}};
}

void grid_layout(const aqr::element& content, float width = 200, float height = 100) {
    content.measure(1);
    content.arrange({0, 0, width, height});
}

void grid_click(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::point position, aqr::key_modifiers modifiers = {}, aqr::mouse_button button = aqr::mouse_button::left) {
    input.dispatch(root, {.type = aqr::mouse_event_type::move, .position = position, .modifiers = modifiers});
    input.dispatch(root, {.type = aqr::mouse_event_type::press, .position = position, .button = button, .modifiers = modifiers});
    input.dispatch(root, {.type = aqr::mouse_event_type::release, .position = position, .button = button, .modifiers = modifiers});
}

bool grid_type(const aqr::element& root, aqr::key value, std::string text) {
    return aqr::detail::dispatch_key(root, {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = std::move(text)});
}

TEST_CASE("grid_view.wraps_items_into_rows") {
    tiles made;
    const auto content = aqr::grid_view(numbers(1000), [](int value) { return value; }, made.factory()).style(grid_style());
    grid_layout(content);
    const std::size_t columns = content.column_count();
    REQUIRE(columns >= 3);
    CHECK(columns <= 4);
    CHECK(content.describe().starts_with("grid_view[tile0, tile1"));
    const auto first = made.at(0).bounds();
    const auto second = made.at(1).bounds();
    CHECK(first.y == second.y);
    CHECK(second.x == first.x + first.width);
    CHECK(first.width >= 50);
    const auto below = made.at(static_cast<int>(columns)).bounds();
    CHECK(below.x == first.x);
    CHECK(below.y == first.y + 10);
    const auto shown = content.describe();
    CHECK(std::ranges::count(shown, ',') + 1 == static_cast<std::ptrdiff_t>(columns * 10));
}

TEST_CASE("grid_view.columns_follow_width_and_limits") {
    tiles made;
    const auto wide = aqr::grid_view(numbers(10), [](int value) { return value; }, made.factory()).style(grid_style());
    grid_layout(wide, 400, 300);
    CHECK(wide.column_count() == 8);
    CHECK(made.at(7).bounds().y == made.at(0).bounds().y);
    CHECK(made.at(8).bounds().y > made.at(0).bounds().y);
    grid_layout(wide, 150, 300);
    CHECK(wide.column_count() == 3);

    const auto limited = aqr::grid_view(numbers(10), [](int value) { return value; }, made.factory()).style(grid_style()).columns(2, 3);
    grid_layout(limited, 400, 300);
    CHECK(limited.column_count() == 3);
    CHECK(made.at(0).bounds().width == 400.0f / 3);
    grid_layout(limited, 60, 300);
    CHECK(limited.column_count() == 2);
    CHECK_ABORTS(aqr::grid_view(numbers(1), [](int value) { return value; }, made.factory()).columns(0));
}

TEST_CASE("grid_view.rows_fit_their_tallest_item") {
    tiles made;
    made.height = [](int value) { return value == 1 ? 30.0f : 10.0f; };
    const auto content = aqr::grid_view(numbers(12), [](int value) { return value; }, made.factory()).style(aqr::grid_view_style{.item_width = 50, .spacing = 4, .preferred_size = aqr::size{212, 300}});
    grid_layout(content, 212, 300);
    REQUIRE(content.column_count() == 4);
    CHECK(made.at(0).bounds().height == 30);
    CHECK(made.at(4).bounds().y == made.at(0).bounds().y + 34);
    CHECK(made.at(4).bounds().height == 10);
    CHECK(made.at(1).bounds().x == made.at(0).bounds().x + 54);
}

TEST_CASE("grid_view.clicks_select_and_activate") {
    tiles made;
    aqr::signal selected = std::vector<int>{};
    std::vector<int> activated;
    const auto content = aqr::grid_view(numbers(20), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected).on_activate([&](int key) { activated.push_back(key); });
    grid_layout(content);
    aqr::detail::mouse_dispatcher input;
    grid_click(input, content, made.center(1));
    CHECK(selected() == std::vector{1});
    CHECK(focused_in(content) == node_of(content));
    CHECK(content.current_item() == 1);
    grid_click(input, content, made.center(3), {.control = true});
    CHECK(selected() == std::vector{1, 3});
    grid_click(input, content, made.center(6), {.shift = true});
    CHECK(selected() == std::vector{3, 4, 5, 6});
    CHECK(activated.empty());

    grid_click(input, content, made.center(2));
    grid_click(input, content, made.center(2));
    CHECK(activated == std::vector{2});
    CHECK(selected() == std::vector{2});

    const auto empty = aqr::point{made.at(0).bounds().x + 5, 95};
    const auto few = aqr::grid_view(numbers(2), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected);
    grid_layout(few);
    grid_click(input, few, made.center(1));
    CHECK(selected() == std::vector{1});
    grid_click(input, few, empty);
    CHECK(selected().empty());

    std::vector<int> opened;
    const auto single = aqr::grid_view(numbers(4), [](int value) { return value; }, made.factory()).style(grid_style()).activate_on_single_click().on_activate([&](int key) { opened.push_back(key); });
    grid_layout(single);
    grid_click(input, single, made.center(3));
    CHECK(opened == std::vector{3});
}

TEST_CASE("grid_view.keys_move_in_two_directions") {
    tiles made;
    aqr::signal<std::optional<int>> selected(std::nullopt);
    std::vector<int> activated;
    const auto before = std::make_shared<tile_node>(-1, 10);
    const auto content = aqr::grid_view(numbers(10), [](int value) { return value; }, made.factory()).style(aqr::grid_view_style{.item_width = 50, .spacing = 0, .preferred_size = aqr::size{150, 100}}).selection(selected).on_activate([&](int key) { activated.push_back(key); });
    grid_layout(content, 150, 100);
    REQUIRE(content.column_count() == 3);
    node_of(content)->focus();
    aqr::detail::set_focus_visible(*aqr::detail::element_access::updates(content), true);

    CHECK(press(content, aqr::key::right));
    CHECK(selected() == 0);
    CHECK(press(content, aqr::key::right));
    CHECK(selected() == 1);
    CHECK(press(content, aqr::key::down));
    CHECK(selected() == 4);
    CHECK(press(content, aqr::key::down));
    CHECK(press(content, aqr::key::down));
    CHECK(selected() == 9);
    CHECK(!press(content, aqr::key::down));
    CHECK(press(content, aqr::key::up));
    CHECK(selected() == 6);
    CHECK(press(content, aqr::key::left, {.control = true}));
    CHECK(selected() == 6);
    CHECK(content.current_item() == 5);
    CHECK(press(content, aqr::key::space));
    CHECK(selected() == 5);
    CHECK(press(content, aqr::key::home));
    CHECK(selected() == 0);
    CHECK(!press(content, aqr::key::up));
    CHECK(!press(content, aqr::key::left));
    CHECK(press(content, aqr::key::end));
    CHECK(selected() == 9);
    CHECK(press(content, aqr::key::enter));
    CHECK(activated == std::vector{9});
    CHECK(press(content, aqr::key::page_up));
    CHECK(selected().has_value());
    CHECK(*selected() < 9);
}

TEST_CASE("grid_view.keys_select_many") {
    tiles made;
    aqr::signal selected = std::vector<int>{};
    const auto content = aqr::grid_view(numbers(10), [](int value) { return value; }, made.factory()).style(aqr::grid_view_style{.item_width = 50, .spacing = 0, .preferred_size = aqr::size{150, 100}}).selection(selected);
    grid_layout(content, 150, 100);
    node_of(content)->focus();
    CHECK(press(content, aqr::key::right));
    CHECK(press(content, aqr::key::down, {.shift = true}));
    CHECK(selected() == std::vector{0, 1, 2, 3});
    CHECK(press(content, aqr::key::right, {.control = true}));
    CHECK(press(content, aqr::key::space, {.control = true}));
    CHECK(selected() == std::vector{0, 1, 2, 3, 4});
    CHECK(press(content, aqr::key::a, {.control = true}));
    CHECK(selected().size() == 10);
}

TEST_CASE("grid_view.type_ahead") {
    tiles made;
    const std::vector<std::string> names{"apple", "banana", "cherry", "avocado", "blueberry"};
    aqr::signal<std::optional<std::string>> selected(std::nullopt);
    const auto factory = [&](aqr::signal<std::string>) { return aqr::element(std::make_shared<tile_node>(0, 10)); };
    const auto content = aqr::grid_view(names, [](const std::string& name) { return name; }, factory).style(grid_style()).selection(selected).type_ahead([](const std::string& name) { return name; });
    grid_layout(content);
    node_of(content)->focus();
    CHECK(grid_type(content, aqr::key::c, "c"));
    CHECK(selected() == "cherry");
    CHECK(grid_type(content, aqr::key::a, "a"));
    CHECK(selected() == "cherry");
    CHECK(grid_type(content, aqr::key::b, "B"));
    CHECK(selected() == "cherry");

    const auto later = aqr::grid_view(names, [](const std::string& name) { return name; }, factory).style(grid_style()).selection(selected).type_ahead([](const std::string& name) { return name; });
    grid_layout(later);
    node_of(later)->focus();
    CHECK(grid_type(later, aqr::key::a, "a"));
    CHECK(selected() == "apple");
    CHECK(grid_type(later, aqr::key::a, "a"));
    CHECK(selected() == "avocado");
    CHECK(grid_type(later, aqr::key::v, "v"));
    CHECK(selected() == "avocado");

    const auto plain = aqr::grid_view(names, [](const std::string& name) { return name; }, factory).style(grid_style());
    grid_layout(plain);
    node_of(plain)->focus();
    grid_type(plain, aqr::key::a, "a");
    CHECK(!plain.current_item());
}

TEST_CASE("grid_view.context_menus") {
    tiles made;
    aqr::signal selected = std::vector<int>{1, 2};
    const auto content = aqr::grid_view(numbers(8), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected).context_menu(aqr::menu(aqr::menu_item("Delete")));
    grid_layout(content);
    const auto grid_node = node_of(content);
    aqr::detail::mouse_dispatcher input;
    const auto right_click = [&](aqr::point position) {
        grid_click(input, content, position, {}, aqr::mouse_button::right);
        const auto open = aqr::detail::open_popups(content);

        for (const auto& entry : open) {
            entry.source->open.set(false);
        }

        return open;
    };

    auto open = right_click(made.center(2));
    CHECK(open.size() == 1);
    CHECK(open.front().source == grid_node->context_menu());
    CHECK(content.context_target() == 2);
    CHECK(selected() == std::vector{1, 2});
    right_click(made.center(5));
    CHECK(selected() == std::vector{5});
    CHECK(content.context_target() == 5);

    grid_node->focus();
    CHECK(press(content, aqr::key::menu));
    open = aqr::detail::open_popups(content);
    CHECK(open.size() == 1);
    CHECK(content.context_target() == 5);
}

TEST_CASE("grid_view.items_see_their_state") {
    tiles made;
    aqr::signal<std::optional<int>> selected(1);
    const auto content = aqr::grid_view(numbers(4), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected);
    grid_layout(content);
    aqr::flush_updates();
    CHECK(made.states.at(1)().selected);
    CHECK(!made.states.at(0)().selected);
    CHECK(made.states.at(2)().index == 2);

    aqr::detail::mouse_dispatcher input;
    input.dispatch(content, {.type = aqr::mouse_event_type::move, .position = made.center(3)});
    CHECK(made.states.at(3)().hovered);
    grid_click(input, content, made.center(2));
    aqr::flush_updates();
    CHECK(made.states.at(2)().selected);
    CHECK(made.states.at(2)().current);
    CHECK(!made.states.at(1)().selected);
    CHECK(!made.states.at(3)().hovered);
    selected.set(0);
    aqr::flush_updates();
    CHECK(made.states.at(0)().selected);
    CHECK(!made.states.at(2)().selected);
}

TEST_CASE("grid_view.takes_a_plain_factory") {
    const auto content = aqr::grid_view(numbers(3), [](int value) { return value; }, [](aqr::signal<int> item) { return aqr::label([=] { return std::format("n{}", item()); }); }).style(grid_style());
    grid_layout(content);
    CHECK(content.describe() == R"(grid_view[label("n0"), label("n1"), label("n2")])");
}

TEST_CASE("grid_view.from_a_model") {
    tiles made;
    const aqr::list_model model(numbers(6));
    aqr::signal selected = std::vector<aqr::model_key>{};
    const auto content = aqr::grid_view(model, made.factory()).style(grid_style()).selection(selected);
    grid_layout(content);
    aqr::detail::mouse_dispatcher input;
    grid_click(input, content, made.center(1));
    grid_click(input, content, made.center(3), {.control = true});
    CHECK(selected() == std::vector{model.key_at(1), model.key_at(3)});

    model.move(3, 0);
    aqr::flush_updates();
    grid_layout(content);
    CHECK(model.index_of(selected()[1]) == 0);
    CHECK(made.at(3).bounds().x == made.at(0).bounds().x - made.at(0).bounds().width);
    CHECK(content.current_item() == model.key_at(0));

    const auto kept = model.key_at(0);
    model.erase(2);
    aqr::flush_updates();
    CHECK(selected() == std::vector{kept});
    model.insert(0, 99);
    aqr::flush_updates();
    grid_layout(content);
    CHECK(made.at(99).bounds().x == made.at(3).bounds().x - made.at(3).bounds().width);
    CHECK(press(content, aqr::key::a, {.control = true}));
    CHECK(selected().size() == 6);
}

TEST_CASE("grid_view.selection_drops_removed_items") {
    tiles made;
    aqr::signal items = numbers(5);
    aqr::signal selected = std::vector{1, 3, 4};
    const auto content = aqr::grid_view(items, [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected);
    grid_layout(content);
    items.set({0, 1, 2});
    aqr::flush_updates();
    CHECK(selected() == std::vector{1});
}

TEST_CASE("grid_view.paints_selection_hover_and_focus") {
    tiles made;
    aqr::signal selected = std::vector{1, 2};
    const auto content = aqr::grid_view(numbers(6), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected);
    grid_layout(content);
    aqr::flush_updates();
    const auto count = [&](aqr::color fill) {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        content.paint(frame);
        return std::ranges::count_if(frame.instances(), [&](const auto& instance) { return instance.color == std::array{fill.r, fill.g, fill.b, fill.a}; });
    };
    CHECK(count(aqr::default_theme().colors.selection) == 2);
    CHECK(count(aqr::default_theme().colors.control_hover) == 0);
    aqr::detail::mouse_dispatcher input;
    input.dispatch(content, {.type = aqr::mouse_event_type::move, .position = made.center(4)});
    CHECK(count(aqr::default_theme().colors.control_hover) == 1);
    input.dispatch(content, {.type = aqr::mouse_event_type::move, .position = {-1, -1}});
    CHECK(count(aqr::default_theme().colors.control_hover) == 0);

    const auto rings = count(aqr::default_theme().colors.accent);
    node_of(content)->focus();
    CHECK(press(content, aqr::key::right, {.control = true}));
    aqr::detail::set_focus_visible(*aqr::detail::element_access::updates(content), true);
    CHECK(count(aqr::default_theme().colors.accent) == rings + 1);
}

TEST_CASE("grid_view.scrolls_to_the_current_item") {
    tiles made;
    aqr::signal<std::optional<int>> selected(std::nullopt);
    const auto content = aqr::grid_view(numbers(200), [](int value) { return value; }, made.factory()).style(grid_style()).selection(selected);
    grid_layout(content);
    node_of(content)->focus();
    CHECK(press(content, aqr::key::end));
    grid_layout(content);
    CHECK(content.scroll_offset() > 0);
    const auto box = made.at(199).bounds();
    CHECK(box.y + box.height <= 100);
    CHECK(box.y >= 0);
    CHECK(press(content, aqr::key::home));
    grid_layout(content);
    CHECK(content.scroll_offset() == 0);
}
