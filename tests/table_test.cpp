#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;
import aqr.core;
import aqr.gfx;
#include "widgets_helpers.hpp"

struct cell_node : aqr::detail::node {
    cell_node(std::string name, float height, bool control) : name(std::move(name)), height(height), control(control) {}

    std::string name;
    float height;
    bool control;

    void inspect(aqr::diagnostics& into) const override { into.kind(name); }
    aqr::size natural_size(float) override { return {10, height}; }
    void paint(aqr::canvas&) const override {}
    bool accepts_focus() const override { return control; }

    bool on_mouse(const aqr::mouse_event& event) override {
        return control && event.button == aqr::mouse_button::left &&
               (event.type == aqr::mouse_event_type::press || event.type == aqr::mouse_event_type::release);
    }
};

struct cells {
    std::map<std::string, std::shared_ptr<cell_node>> nodes;
    std::function<bool(const std::string&, int)> control = [](const std::string&, int) { return false; };

    auto factory(std::string column) {
        return [this, column](aqr::signal<int> item) {
            const auto name = std::format("{}{}", column, item());
            const auto node = std::make_shared<cell_node>(name, 10, control(column, item()));
            nodes.insert_or_assign(name, node);
            return aqr::element(node);
        };
    }

    const cell_node& at(int item, const std::string& column = "a") const { return *nodes.at(std::format("{}{}", column, item)); }
};

aqr::table_style plain_style() {
    return {.header_padding = aqr::insets{}, .cell_padding = aqr::insets{}, .grid_line_width = 0, .column_width = 50};
}

void table_layout(const aqr::element& content, float width, float height) {
    content.measure(1);
    content.arrange({0, 0, width, height});
}

void table_mouse(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::mouse_event_type type, aqr::point position, aqr::key_modifiers modifiers = {}) {
    input.dispatch(root, {.type = type, .position = position, .button = aqr::mouse_button::left, .modifiers = modifiers});
}

void click(aqr::detail::mouse_dispatcher& input, const aqr::element& root, aqr::point position, aqr::key_modifiers modifiers = {}) {
    table_mouse(input, root, aqr::mouse_event_type::move, position, modifiers);
    table_mouse(input, root, aqr::mouse_event_type::press, position, modifiers);
    table_mouse(input, root, aqr::mouse_event_type::release, position, modifiers);
}

aqr::point table_center(const cell_node& cell) {
    return {cell.bounds().x + cell.bounds().width / 2, cell.bounds().y + cell.bounds().height / 2};
}

TEST_CASE("table.table_creates_rows_in_view") {
    cells made;
    const auto content = aqr::table(numbers(1000), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b"))).style(plain_style()).size(aqr::size{200, 100});
    CHECK(content.describe() == R"(table("A", "B")[])");
    table_layout(content, 200, 100);
    const float header = made.at(0).bounds().y;
    CHECK(header > 0);
    CHECK(header < 50);
    const auto shown = static_cast<int>(std::ceil((100 - header) / 10));
    CHECK(std::ssize(made.nodes) == shown * 2);
    CHECK(content.describe().starts_with(R"(table("A", "B")[table_row[a0, b0], table_row[a1, b1])"));
    CHECK(made.at(0, "b").bounds().x == 50);
    CHECK(made.at(0, "b").bounds().width == 50);
    CHECK(made.at(1).bounds().y == header + 10);

    content.scroll_to_index(500);
    content.arrange({0, 0, 200, 100});
    CHECK(made.at(500).bounds().y == header);
    CHECK(content.describe().starts_with(R"(table("A", "B")[table_row[a500, b500])"));
}

TEST_CASE("table.fixed_height_builds_only_cells_in_view") {
    std::array<int, 26> built{};
    std::vector<aqr::table_column<int>> columns;

    for (std::size_t column = 0; column < built.size(); ++column) {
        columns.emplace_back(std::to_string(column), [&, column](aqr::signal<int>) {
            ++built[column];
            return aqr::element(std::make_shared<cell_node>("cell", 75, false));
        });
    }

    const auto content = aqr::table(numbers(100), std::identity{}, std::move(columns)).style(plain_style()).estimated_row_height(75).row_height(32);
    table_layout(content, 400, 420);
    CHECK(built[0] > 10);
    CHECK(built[7] == built[0]);
    CHECK(built[8] == 0);
    const auto total = [&] { return std::ranges::fold_left(built, 0, std::plus{}); };
    const auto before = total();

    content.scroll_to_index(10);
    content.arrange({0, 0, 400, 420});
    CHECK(content.scroll_offset().y == 320);
    CHECK(total() - before == 80);

    const auto previous = built;
    aqr::detail::mouse_dispatcher input;
    input.dispatch(content, {.type = aqr::mouse_event_type::scroll, .position = {100, 80}, .scroll = {50, 0}});
    CHECK(content.scroll_offset().x == 50);
    CHECK(built[0] == previous[0]);
    CHECK(built[7] == previous[7]);
    CHECK(built[8] == previous[0] - 10);
    CHECK(built[9] == 0);
}

TEST_CASE("table.fixed_height_keeps_a_focused_cell_mounted") {
    cells made;
    made.control = [](const std::string& column, int row) { return column == "c" && row == 0; };
    const auto content =
        aqr::table(numbers(100), std::identity{}, aqr::table_column<int>("A", made.factory("a")).width(100), aqr::table_column<int>("B", made.factory("b")).width(100), aqr::table_column<int>("C", made.factory("c")).width(100))
            .style(plain_style())
            .row_height(32);
    table_layout(content, 140, 140);
    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(0)));
    CHECK(!made.nodes.contains("c0"));
    CHECK(press(content, aqr::key::end));
    CHECK(press(content, aqr::key::f2));
    const auto editor = made.nodes.at("c0");
    CHECK(focused_in(content) == editor);

    input.dispatch(content, {.type = aqr::mouse_event_type::scroll, .position = {70, 80}, .scroll = {-500, 320}});
    CHECK(content.scroll_offset().x == 0);
    CHECK(content.scroll_offset().y == 320);
    CHECK(focused_in(content) == editor);
    CHECK(press(content, aqr::key::escape));
    content.arrange({0, 0, 140, 140});
    CHECK(!editor->mounted_in(*aqr::detail::element_access::updates(content)));
}

TEST_CASE("table.fixed_height_uses_the_mirrored_viewport_after_column_resize") {
    cells made;
    aqr::signal first_width = 100.0f;
    const auto content =
        aqr::table(numbers(30), std::identity{}, aqr::table_column<int>("A", made.factory("a")).width(first_width), aqr::table_column<int>("B", made.factory("b")).width(100), aqr::table_column<int>("C", made.factory("c")).width(100))
            .style(plain_style())
            .row_height(32);
    aqr::locale mirrored;
    mirrored.direction = aqr::layout_direction::right_to_left;
    const scoped_locale conventions(mirrored);
    aqr::detail::element_access::mount(content, aqr::signal(aqr::default_theme()));
    aqr::flush_updates();
    table_layout(content, 140, 140);
    CHECK(made.at(0).bounds().x == 40);
    REQUIRE(made.nodes.contains("b0"));
    CHECK(!made.nodes.contains("c0"));
    const auto updates = aqr::detail::element_access::updates(content);

    first_width.set(150);
    aqr::flush_updates();
    table_layout(content, 140, 140);
    CHECK(!made.at(0, "b").mounted_in(*updates));

    aqr::detail::mouse_dispatcher input;
    input.dispatch(content, {.type = aqr::mouse_event_type::scroll, .position = {70, 80}, .scroll = {-150, 0}});
    CHECK(content.scroll_offset().x == 150);
    CHECK(!made.at(0).mounted_in(*updates));
    CHECK(made.at(0, "b").bounds().x == 40);
    CHECK(made.at(0, "c").mounted_in(*updates));
}

TEST_CASE("table.cell_mount_callback_aborts") {
    const auto content = aqr::table(numbers(2), std::identity{}, aqr::table_column<int>("A", [](aqr::signal<int>) {
                                        return aqr::label("Cell").with_effect([] { throw std::runtime_error("Cell mount callback"); });
                                    }))
                             .row_height(32);
    content.measure(1);
    CHECK_ABORTS(content.arrange({0, 0, 140, 140}));
}

TEST_CASE("table.table_column_widths") {
    cells made;
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).width(40), aqr::table_column<int>("B", made.factory("b")).stretch(1)).style(plain_style()).size(aqr::size{200, 100});
    table_layout(content, 200, 100);
    CHECK(made.at(0).bounds().width == 40);
    CHECK(made.at(0, "b").bounds().x == 40);
    CHECK(made.at(0, "b").bounds().width == 160);

    cells wide;
    const auto scrolling = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", wide.factory("a")).width(150), aqr::table_column<int>("B", wide.factory("b")).width(150)).style(plain_style()).size(aqr::size{200, 100});
    table_layout(scrolling, 200, 100);
    CHECK(wide.at(0, "b").bounds().x == 150);
    aqr::detail::mouse_dispatcher input;
    input.dispatch(scrolling, {.type = aqr::mouse_event_type::scroll, .position = {100, 50}, .scroll = {1000, 0}});
    scrolling.arrange({0, 0, 200, 100});
    CHECK(scrolling.scroll_offset().x == 100);
    CHECK(wide.at(0, "b").bounds().x == 50);
}

TEST_CASE("table.table_click_selects_one_row") {
    cells made;
    aqr::signal<std::optional<int>> selected(std::nullopt);
    const auto content = aqr::table(numbers(10), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected);
    table_layout(content, 200, 100);
    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(2)));
    CHECK(selected() == 2);
    CHECK(focused_in(content).get() == aqr::detail::element_access::node_of(content).get());
    CHECK(content.current_cell() == std::pair{2, std::size_t{0}});
    click(input, content, table_center(made.at(2)), {.control = true});
    CHECK(!selected());
}

TEST_CASE("table.table_click_selects_many_rows") {
    cells made;
    aqr::signal<std::vector<int>> selected = std::vector<int>{};
    std::vector<int> activated;
    const auto content = aqr::table(numbers(10), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected).on_activate([&](int key) { activated.push_back(key); });
    table_layout(content, 200, 100);
    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(0)));
    CHECK(selected() == std::vector{0});
    click(input, content, table_center(made.at(2)), {.control = true});
    CHECK(selected() == std::vector{0, 2});
    click(input, content, table_center(made.at(4)), {.shift = true});
    CHECK(selected() == std::vector{2, 3, 4});
    click(input, content, table_center(made.at(3)), {.control = true});
    CHECK(selected() == std::vector{2, 4});
    CHECK(activated.empty());

    click(input, content, table_center(made.at(5)));
    click(input, content, table_center(made.at(5)));
    CHECK(activated == std::vector{5});
    CHECK(selected() == std::vector{5});
}

TEST_CASE("table.table_activates_double_clicked_cells") {
    cells made;
    made.control = [](const std::string& column, int) { return column == "c"; };
    const aqr::signal order = std::vector<std::size_t>{1, 0, 2};
    const aqr::signal selected = std::optional<int>{};
    std::vector<std::pair<int, std::size_t>> activated_cells;
    std::vector<int> activated_rows;
    const auto content =
        aqr::table(
            numbers(3), std::identity{}, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b")),
            aqr::table_column<int>("C", made.factory("c"))
        )
            .column_order(order)
            .style(plain_style())
            .size(aqr::size{200, 100})
            .selection(selected)
            .on_activate([&](int row) { activated_rows.push_back(row); })
            .on_cell_activate([&](int row, std::size_t column) {
                activated_cells.emplace_back(row, column);
                return column == 1;
            });
    table_layout(content, 200, 100);
    aqr::detail::mouse_dispatcher input;

    const auto boundary = made.at(1).bounds().x;
    const auto center = table_center(made.at(1, "b"));
    const aqr::point right_edge_of_b{boundary - 1, center.y};
    click(input, content, {boundary + 1, center.y});
    click(input, content, right_edge_of_b);
    CHECK(activated_cells.empty());
    CHECK(activated_rows.empty());
    click(input, content, right_edge_of_b);
    const auto expected = std::pair{1, std::size_t{1}};
    CHECK(activated_cells == std::vector{expected});
    CHECK(activated_rows.empty());
    CHECK(content.current_cell() == expected);
    CHECK(selected() == 1);

    click(input, content, center);
    click(input, content, {center.x + 8, center.y});
    CHECK(activated_cells.size() == 1);
    click(input, content, {center.x + 8, center.y});
    CHECK(activated_cells == std::vector{expected, expected});

    click(input, content, table_center(made.at(1)), {.control = true});
    click(input, content, table_center(made.at(1)));
    CHECK(activated_cells.size() == 2);
    click(input, content, table_center(made.at(1)));
    REQUIRE(activated_cells.size() == 3);
    CHECK(activated_cells.back() == std::pair{1, std::size_t{0}});
    CHECK(activated_rows == std::vector{1});

    click(input, content, table_center(made.at(1, "c")));
    click(input, content, table_center(made.at(1, "c")));
    CHECK(activated_cells.size() == 3);
    CHECK(activated_rows == std::vector{1});

    content.on_cell_activate({});
    click(input, content, center);
    click(input, content, table_center(made.at(1)));
    CHECK(activated_cells.size() == 3);
    CHECK(activated_rows == std::vector{1, 1});
}

TEST_CASE("table.table_headers_sort_and_resize") {
    cells made;
    aqr::signal<std::optional<aqr::table_sort>> order(std::nullopt);
    aqr::signal<float> width = 50.0f;
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).width(width), aqr::table_column<int>("B", made.factory("b")).sortable(false)).style(plain_style()).size(aqr::size{200, 100}).sort(order);
    table_layout(content, 200, 100);
    const float header = made.at(0).bounds().y;
    aqr::detail::mouse_dispatcher input;
    click(input, content, {20, header / 2});
    CHECK(order() == aqr::table_sort{.column = 0, .order = aqr::sort_order::ascending});
    click(input, content, {20, header / 2});
    CHECK(order() == aqr::table_sort{.column = 0, .order = aqr::sort_order::descending});
    click(input, content, {75, header / 2});
    CHECK(order()->column == 0);

    table_mouse(input, content, aqr::mouse_event_type::move, {51, header / 2});
    CHECK(input.cursor() == aqr::cursor_shape::resize_column);
    table_mouse(input, content, aqr::mouse_event_type::press, {51, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::move, {81, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::release, {81, header / 2});
    CHECK(width() == 80);
    CHECK(order()->order == aqr::sort_order::descending);
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(made.at(0, "b").bounds().x == 80);

    table_mouse(input, content, aqr::mouse_event_type::move, {80, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::press, {80, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::move, {0, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::release, {0, header / 2});
    CHECK(width() == 32);
}

TEST_CASE("table.table_resize_settles") {
    cells made;
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).stretch(1), aqr::table_column<int>("B", made.factory("b")).width(50), aqr::table_column<int>("C", made.factory("c")).width(40)).style(plain_style()).size(aqr::size{200, 100});
    table_layout(content, 200, 100);
    const float header = made.at(0).bounds().y;
    CHECK(made.at(0, "b").bounds().x == 110);
    aqr::detail::mouse_dispatcher input;
    table_mouse(input, content, aqr::mouse_event_type::move, {160, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::press, {160, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::move, {170, header / 2});

    for (int round = 0; round < 3; ++round) {
        table_layout(content, 200, 100);
        CHECK(!input.refresh(content));
    }

    CHECK(made.at(0, "b").bounds().width == 60);
    CHECK(made.at(0, "b").bounds().x == 100);
    table_mouse(input, content, aqr::mouse_event_type::release, {170, header / 2});
}

TEST_CASE("table.table_context_menus") {
    cells made;
    aqr::signal selected = std::vector<int>{1, 2};
    const auto content = aqr::table(numbers(5), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).header_menu(aqr::menu(aqr::menu_item("Hide"))), aqr::table_column<int>("B", made.factory("b"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected).context_menu(aqr::menu(aqr::menu_item("Delete")));
    table_layout(content, 200, 100);
    const auto table_node = aqr::detail::element_access::node_of(content);
    const float header = made.at(0).bounds().y;
    aqr::detail::mouse_dispatcher input;
    const auto right_click = [&](aqr::point position) {
        input.dispatch(content, {.type = aqr::mouse_event_type::press, .position = position, .button = aqr::mouse_button::right});
        input.dispatch(content, {.type = aqr::mouse_event_type::release, .position = position, .button = aqr::mouse_button::right});
        const auto open = aqr::detail::open_popups(content);

        for (const auto& entry : open) {
            entry.source->open.set(false);
        }

        return open;
    };

    auto open = right_click({20, header / 2});
    CHECK(open.size() == 1);
    CHECK(open.front().source != table_node->context_menu());
    CHECK(content.context_target() == aqr::table_target<int>{.row = std::nullopt, .column = 0});
    open = right_click({75, header / 2});
    CHECK(open.size() == 1);
    CHECK(open.front().source == table_node->context_menu());
    CHECK(content.context_target() == aqr::table_target<int>{.row = std::nullopt, .column = 1});

    open = right_click(table_center(made.at(2, "b")));
    CHECK(open.size() == 1);
    CHECK(open.front().source == table_node->context_menu());
    CHECK(content.context_target() == aqr::table_target<int>{.row = 2, .column = 1});
    CHECK(selected() == std::vector{1, 2});
    right_click(table_center(made.at(4)));
    CHECK(selected() == std::vector{4});
    CHECK(content.current_cell() == std::pair{4, std::size_t{0}});

    table_node->focus();
    CHECK(press(content, aqr::key::menu));
    open = aqr::detail::open_popups(content);
    CHECK(open.size() == 1);
    CHECK(open.front().source == table_node->context_menu());
    CHECK(content.context_target() == aqr::table_target<int>{.row = 4, .column = 0});
}

TEST_CASE("table.table_header_tooltips_icons_and_alignment") {
    cells made;
    const auto icon = aqr::image::from_rgba(1, 1, {255, 0, 0, 255});
    auto style = plain_style();
    style.header_icon.size = 30;
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).header_tooltip("First").header_icon(icon), aqr::table_column<int>("", made.factory("b")).header_icon(icon).header_alignment(aqr::text_alignment::end), aqr::table_column<int>("C", made.factory("c"))).style(style).size(aqr::size{200, 100});
    table_layout(content, 200, 100);
    CHECK(made.at(0).bounds().y == 30);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    content.paint(frame);
    std::vector<float> lefts;

    for (const auto& instance : frame.instances()) {
        if (instance.shape[2] == aqr::detail::kind_image) {
            lefts.push_back(instance.rect[0]);
        }
    }

    CHECK(lefts == std::vector<float>{0, 70});

    aqr::detail::mouse_dispatcher input;
    const auto wait = [] { aqr::detail::run_timers(std::chrono::steady_clock::now() + aqr::default_theme().tooltip_delay + std::chrono::milliseconds(50)); };
    table_mouse(input, content, aqr::mouse_event_type::move, {20, 15});
    wait();
    const auto request = input.tooltip();
    CHECK((request && request->owner->tooltip() && request->owner->tooltip()->text() == "First"));
    table_mouse(input, content, aqr::mouse_event_type::move, {125, 15});
    wait();
    CHECK(!input.tooltip());
    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(0)));
    wait();
    CHECK(!input.tooltip());
}

TEST_CASE("table.table_from_a_model") {
    cells made;
    const aqr::list_model model(numbers(5));
    aqr::signal selected = std::vector<aqr::model_key>{};
    const auto content = aqr::table(model, aqr::table_column<int>("A", made.factory("a")))
                             .style(plain_style())
                             .size(aqr::size{200, 100})
                             .selection(selected);
    table_layout(content, 200, 100);
    CHECK(content.describe().starts_with(R"(table("A")[table_row[a0], table_row[a1])"));
    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(1)));
    click(input, content, table_center(made.at(3)), {.control = true});
    CHECK(selected() == std::vector{model.key_at(1), model.key_at(3)});

    model.move(3, 0);
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(model.index_of(selected()[1]) == 0);
    CHECK((model.find(selected()[0]) && (*model.find(selected()[0]))() == 1));
    CHECK(content.current_cell() == std::pair{model.key_at(0), std::size_t{0}});

    click(input, content, table_center(made.at(2)), {.shift = true});
    CHECK(selected() == std::vector{model.key_at(0), model.key_at(1), model.key_at(2), model.key_at(3)});
    CHECK(press(content, aqr::key::a, {.control = true}));
    CHECK(selected().size() == 5);
}

TEST_CASE("table.table_selection_drops_removed_rows") {
    cells made;
    aqr::signal items = numbers(5);
    aqr::signal selected = std::vector{1, 3, 4};
    const auto many = aqr::table(items, [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected);
    table_layout(many, 200, 100);
    items.set({0, 1, 2});
    aqr::flush_updates();
    CHECK(selected() == std::vector{1});
    items.set({0, 1, 2, 3});
    aqr::flush_updates();
    CHECK(selected() == std::vector{1});

    aqr::signal<std::optional<int>> one(2);
    const auto single = aqr::table(items, [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(one);
    table_layout(single, 200, 100);
    items.set({0, 1, 3});
    aqr::flush_updates();
    CHECK(!one());

    const aqr::list_model model(numbers(4));
    aqr::signal keys = std::vector{model.key_at(0), model.key_at(2)};
    const auto modeled = aqr::table(model, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(keys);
    table_layout(modeled, 200, 100);
    const auto kept = model.key_at(2);
    model.move(2, 0);
    model.erase(1);
    aqr::flush_updates();
    CHECK(keys() == std::vector{kept});
    model.clear();
    aqr::flush_updates();
    CHECK(keys().empty());
}

TEST_CASE("table.table_grid_lines") {
    const auto grid = aqr::rgb(0x123456);
    const auto lines = [&](aqr::table_lines option) {
        cells made;
        auto style = plain_style();
        style.grid_line = grid;
        style.grid_line_width = 1;
        style.lines = option;
        const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b"))).style(style).size(aqr::size{200, 100});
        table_layout(content, 200, 100);
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        content.paint(frame);
        std::vector<std::array<float, 4>> found;

        for (const auto& instance : frame.instances()) {
            if (instance.color == std::array{grid.r, grid.g, grid.b, grid.a}) {
                found.push_back(instance.rect);
            }
        }

        return std::pair{found, std::round(made.at(0).bounds().y)};
    };

    CHECK(lines(aqr::table_lines::none).first.size() == 3);
    CHECK(lines(aqr::table_lines::horizontal).first.size() == 6);
    CHECK(lines(aqr::table_lines::both).first.size() == 8);
    const auto [vertical, top] = lines(aqr::table_lines::vertical);
    CHECK(vertical.size() == 5);
    CHECK(std::ranges::contains(vertical, std::array{49.0f, top, 1.0f, 30.0f}));
    CHECK(std::ranges::contains(vertical, std::array{99.0f, top, 1.0f, 30.0f}));
}

TEST_CASE("table.table_keys_move_the_current_cell") {
    cells made;
    made.control = [](const std::string& column, int) { return column == "c"; };
    aqr::signal<std::optional<int>> selected(std::nullopt);
    std::vector<int> activated;
    const auto before = std::make_shared<cell_node>("before", 10, true);
    const auto after = std::make_shared<cell_node>("after", 10, true);
    const auto content = aqr::table(numbers(100), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).width(100), aqr::table_column<int>("B", made.factory("b")).width(100), aqr::table_column<int>("C", made.factory("c")).width(100)).style(plain_style()).size(aqr::size{200, 100}).selection(selected).on_activate([&](int key) { activated.push_back(key); });
    const auto root = aqr::column(aqr::element(before), content, aqr::element(after));
    const auto table_node = aqr::detail::element_access::node_of(content);
    table_layout(root, 200, 120);
    before->focus();

    CHECK(press(root, aqr::key::tab));
    CHECK(focused_in(root) == table_node);
    CHECK(content.current_cell() == std::pair{0, std::size_t{0}});
    CHECK(!selected());
    CHECK(press(root, aqr::key::down));
    CHECK(selected() == 1);
    CHECK(content.current_cell() == std::pair{1, std::size_t{0}});
    CHECK(press(root, aqr::key::down, {.control = true}));
    CHECK(selected() == 1);
    CHECK(content.current_cell() == std::pair{2, std::size_t{0}});
    CHECK(press(root, aqr::key::space));
    CHECK(selected() == 2);
    CHECK(!press(root, aqr::key::left));
    CHECK(press(root, aqr::key::enter));
    CHECK(activated == std::vector{2});

    CHECK(press(root, aqr::key::end, {.control = true}));
    root.arrange({0, 0, 200, 120});
    CHECK(content.current_cell() == std::pair{99, std::size_t{2}});
    CHECK(content.scroll_offset().x > 0);
    CHECK(made.at(99, "c").bounds().x + made.at(99, "c").bounds().width <= 200);
    CHECK(press(root, aqr::key::home, {.control = true}));
    root.arrange({0, 0, 200, 120});
    CHECK(content.scroll_offset().x == 0);
    CHECK(content.scroll_offset().y == 0);

    CHECK(press(root, aqr::key::right));
    CHECK(press(root, aqr::key::right));
    CHECK(press(root, aqr::key::enter));
    root.arrange({0, 0, 200, 120});
    CHECK(focused_in(root) == made.nodes.at("c0"));
    CHECK(press(root, aqr::key::escape));
    CHECK(focused_in(root) == table_node);
    CHECK(press(root, aqr::key::enter));
    CHECK(press(root, aqr::key::tab, {.shift = true}));
    CHECK(focused_in(root) == table_node);
    CHECK(press(root, aqr::key::tab));
    CHECK(focused_in(root) == after);
}

TEST_CASE("table.table_activates_cells_with_keys") {
    cells made;
    made.control = [](const std::string& column, int) { return column == "c"; };
    const aqr::list_model model(numbers(3));
    std::vector<std::pair<aqr::model_key, std::size_t>> activated_cells;
    std::vector<aqr::model_key> activated_rows;
    const auto content =
        aqr::table(model, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b")), aqr::table_column<int>("C", made.factory("c")))
            .style(plain_style())
            .size(aqr::size{200, 100})
            .on_activate([&](aqr::model_key row) { activated_rows.push_back(row); })
            .on_cell_activate([&](aqr::model_key row, std::size_t column) {
                activated_cells.emplace_back(row, column);
                return column == 1;
            });
    table_layout(content, 200, 100);
    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(1)));

    const auto key = model.key_at(1);
    const auto first_column = std::pair{key, std::size_t{0}};
    const auto second_column = std::pair{key, std::size_t{1}};
    CHECK(!aqr::detail::send_key(content, {.type = aqr::key_event_type::press, .key = aqr::key::f2, .text = {}}).used);
    CHECK(activated_cells == std::vector{first_column});
    CHECK(activated_rows.empty());
    CHECK(press(content, aqr::key::enter));
    CHECK(activated_cells == std::vector{first_column, first_column});
    CHECK(activated_rows == std::vector{key});

    CHECK(press(content, aqr::key::right));
    model.move(1, 0);
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(press(content, aqr::key::f2));
    CHECK(press(content, aqr::key::enter));
    CHECK(activated_cells == std::vector{first_column, first_column, second_column, second_column});
    CHECK(activated_rows == std::vector{key});

    CHECK(press(content, aqr::key::right));
    CHECK(press(content, aqr::key::f2));
    CHECK(focused_in(content) == made.nodes.at("c1"));
    CHECK(activated_cells.size() == 4);
    CHECK(activated_rows == std::vector{key});
}

TEST_CASE("table.table_focuses_rows") {
    cells made;
    made.control = [](const std::string& column, int) { return column == "b"; };
    aqr::signal<std::optional<int>> selected(std::nullopt);
    std::vector<int> activated;
    const auto ring = aqr::rgb(0xff00ff);
    auto style = plain_style();
    style.focus_ring.stroke = ring;
    const auto content = aqr::table(numbers(100), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")).width(100), aqr::table_column<int>("B", made.factory("b")).width(100), aqr::table_column<int>("C", made.factory("c")).width(100)).style(style).size(aqr::size{200, 100}).selection(selected).cell_focus(false).on_activate([&](int key) { activated.push_back(key); });
    const auto table_node = aqr::detail::element_access::node_of(content);
    table_layout(content, 200, 100);
    table_node->focus();

    CHECK(press(content, aqr::key::down));
    CHECK(selected() == 0);
    CHECK(content.current_cell() == std::pair{0, std::size_t{0}});
    CHECK(press(content, aqr::key::right));
    content.arrange({0, 0, 200, 100});
    CHECK(content.scroll_offset().x > 0);
    CHECK(content.current_cell() == std::pair{0, std::size_t{0}});
    CHECK(press(content, aqr::key::left));
    content.arrange({0, 0, 200, 100});
    CHECK(content.scroll_offset().x == 0);
    CHECK(!press(content, aqr::key::left));

    CHECK(press(content, aqr::key::end));
    content.arrange({0, 0, 200, 100});
    CHECK(selected() == 99);
    CHECK(content.scroll_offset().x == 0);
    CHECK(press(content, aqr::key::home));
    content.arrange({0, 0, 200, 100});
    CHECK(selected() == 0);
    CHECK(content.scroll_offset().y == 0);

    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    content.paint(frame);
    float left = std::numeric_limits<float>::infinity();
    float right = -std::numeric_limits<float>::infinity();

    for (const auto& instance : frame.instances()) {
        if (instance.color == std::array{ring.r, ring.g, ring.b, ring.a}) {
            left = std::min(left, instance.rect[0]);
            right = std::max(right, instance.rect[0] + instance.rect[2]);
        }
    }

    CHECK(left == 0);
    CHECK(right > 150);
    CHECK(right <= 200);

    CHECK(press(content, aqr::key::enter));
    content.arrange({0, 0, 200, 100});
    CHECK(focused_in(content) == made.nodes.at("b0"));
    CHECK(press(content, aqr::key::escape));
    CHECK(focused_in(content) == table_node);
    CHECK(content.current_cell() == std::pair{0, std::size_t{1}});
    CHECK(activated.empty());
}

TEST_CASE("table.table_controls_take_clicks") {
    cells made;
    made.control = [](const std::string& column, int) { return column == "b"; };
    aqr::signal<std::optional<int>> selected(std::nullopt);
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected);
    table_layout(content, 200, 100);
    CHECK(content.hit_test(table_center(made.at(1, "b"))) == made.nodes.at("b1"));
    CHECK(content.hit_test(table_center(made.at(1))) == made.nodes.at("a1"));

    aqr::detail::mouse_dispatcher input;
    click(input, content, table_center(made.at(1, "b")));
    CHECK(focused_in(content) == made.nodes.at("b1"));
    CHECK(!selected());
    content.arrange({0, 0, 200, 100});
    CHECK(content.current_cell() == std::pair{1, std::size_t{1}});

    click(input, content, table_center(made.at(2)));
    CHECK(selected() == 2);
    input.dispatch(content, {.type = aqr::mouse_event_type::press, .position = table_center(made.at(0, "b")), .button = aqr::mouse_button::right});
    input.dispatch(content, {.type = aqr::mouse_event_type::release, .position = table_center(made.at(0, "b")), .button = aqr::mouse_button::right});
    CHECK(selected() == 0);

    const auto cell_menu = std::make_shared<aqr::detail::popup_source>(aqr::detail::popup_source{.open = aqr::signal<bool>(false), .content = aqr::menu(aqr::menu_item("Copy")), .side = aqr::popup_side::below, .framed = {}, .anchor = {}, .grab = true});
    made.nodes.at("a1")->set_context_menu(cell_menu);
    input.dispatch(content, {.type = aqr::mouse_event_type::press, .position = table_center(made.at(1)), .button = aqr::mouse_button::right});
    CHECK(cell_menu->open());
    CHECK(selected() == 1);
}

TEST_CASE("table.table_paints_the_selection") {
    cells made;
    aqr::signal<std::optional<int>> selected(1);
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected);
    table_layout(content, 200, 100);
    aqr::glyph_atlas atlas;
    aqr::canvas frame(atlas, 1);
    content.paint(frame);
    const auto fill = aqr::default_theme().colors.selection;
    const auto bands = std::ranges::count_if(frame.instances(), [&](const auto& instance) {
        return instance.color == std::array{fill.r, fill.g, fill.b, fill.a};
    });
    CHECK(bands == 1);
    const auto band = std::ranges::find_if(frame.instances(), [&](const auto& instance) {
        return instance.color == std::array{fill.r, fill.g, fill.b, fill.a};
    });
    CHECK(band->rect[1] == std::round(made.at(1).bounds().y));
    CHECK(band->rect[2] == 200);
}

TEST_CASE("table.table_paints_the_hover") {
    cells made;
    aqr::signal<std::optional<int>> selected(1);
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected);
    table_layout(content, 200, 100);
    const auto updates = aqr::detail::element_access::updates(content);
    const auto hovered = [&] {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        content.paint(frame);
        const auto fill = aqr::default_theme().colors.control_hover;
        std::vector<float> found;

        for (const auto& instance : frame.instances()) {
            if (instance.color == std::array{fill.r, fill.g, fill.b, fill.a} && instance.rect[2] == 200) {
                found.push_back(instance.rect[1]);
            }
        }

        return found;
    };
    CHECK(hovered().empty());

    aqr::detail::mouse_dispatcher input;
    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(2)));
    updates->needs_paint = false;
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(hovered() == std::vector{std::round(made.at(2).bounds().y)});

    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(1)));
    aqr::flush_updates();
    CHECK(hovered().empty());

    updates->needs_paint = false;
    hovered();
    aqr::flush_updates();
    CHECK(!updates->needs_paint);
}

TEST_CASE("table.table_row_backgrounds") {
    cells made;
    const auto warn = aqr::rgb(0xcc2200);
    const auto hover = aqr::rgb(0x0066cc);
    aqr::signal<int> flagged(2);
    aqr::signal<std::optional<int>> selected(1);
    std::vector<aqr::table_row_state> seen;
    const auto background = [&, flagged](int item, aqr::table_row_state row) -> std::optional<aqr::color> {
        seen.push_back(row);

        if (item == flagged()) {
            return warn;
        }

        if (row.hovered) {
            return hover;
        }

        return std::nullopt;
    };
    const auto content = aqr::table(numbers(4), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a"))).style(plain_style()).size(aqr::size{200, 100}).selection(selected).row_background(background);
    table_layout(content, 200, 100);
    const auto rows_in = [&](aqr::color fill) {
        aqr::glyph_atlas atlas;
        aqr::canvas frame(atlas, 1);
        content.paint(frame);
        std::vector<int> found;

        for (const auto& instance : frame.instances()) {
            if (instance.color == std::array{fill.r, fill.g, fill.b, fill.a} && instance.rect[2] == 200) {
                for (int item = 0; item < 4; ++item) {
                    if (instance.rect[1] == std::round(made.at(item).bounds().y)) {
                        found.push_back(item);
                    }
                }
            }
        }

        return found;
    };
    const auto selection = aqr::default_theme().colors.selection;
    CHECK(rows_in(warn) == std::vector{2});
    CHECK(rows_in(selection) == std::vector{1});
    CHECK(std::ranges::contains(seen, aqr::table_row_state{.index = 1, .selected = true}));
    CHECK(std::ranges::contains(seen, aqr::table_row_state{.index = 2, .selected = false}));

    flagged.set(1);
    const auto updates = aqr::detail::element_access::updates(content);
    updates->needs_paint = false;
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(rows_in(warn) == std::vector{1});
    CHECK(rows_in(selection).empty());
    CHECK(rows_in(hover).empty());

    aqr::detail::mouse_dispatcher input;
    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(3)));
    updates->needs_paint = false;
    aqr::flush_updates();
    CHECK(updates->needs_paint);
    CHECK(rows_in(hover) == std::vector{3});
    CHECK(std::ranges::contains(seen, aqr::table_row_state{.index = 3, .selected = false, .hovered = true}));

    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(0)));
    aqr::flush_updates();
    CHECK(rows_in(hover) == std::vector{0});

    CHECK(made.at(0).bounds().x + made.at(0).bounds().width <= 50);
    table_mouse(input, content, aqr::mouse_event_type::move, {150, table_center(made.at(0)).y});
    aqr::flush_updates();
    CHECK(rows_in(hover) == std::vector{0});

    table_mouse(input, content, aqr::mouse_event_type::move, table_center(made.at(2)));
    input.dispatch(content, {.type = aqr::mouse_event_type::leave, .position = {}});
    aqr::flush_updates();
    CHECK(rows_in(hover).empty());
}

TEST_CASE("table.table_requires_columns") {
    CHECK_ABORTS(aqr::table(numbers(3), [](int value) { return value; }, std::vector<aqr::table_column<int>>{}));
    const auto shared = aqr::table_column<int>("A", [](aqr::signal<int>) { return aqr::element(); });
    aqr::table(numbers(3), [](int value) { return value; }, shared);
    CHECK_ABORTS(aqr::table(numbers(3), [](int value) { return value; }, shared));
}

TEST_CASE("table.table_hides_columns") {
    cells made;
    aqr::signal shown_b = true;
    aqr::signal<std::optional<int>> selected(1);
    const auto content =
        aqr::table(
            numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")),
            aqr::table_column<int>("B", made.factory("b")).visible([=] { return shown_b(); }), aqr::table_column<int>("C", made.factory("c"))
        )
            .selection(selected)
            .style(plain_style())
            .size(aqr::size{200, 100});
    table_layout(content, 200, 100);
    const auto* kept = &made.at(0, "b");
    CHECK(made.at(0, "c").bounds().x == 100);

    shown_b.set(false);
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(&made.at(0, "b") == kept);
    CHECK(aqr::detail::element_access::node_of(content)->hit_test(table_center(made.at(0, "c"))).get() == &made.at(0, "c"));
    CHECK(made.at(0, "c").bounds().x == 50);
    CHECK(made.at(0, "b").hidden());
    CHECK(selected() == 1);

    aqr::detail::set_focus(*aqr::detail::element_access::updates(content), aqr::detail::element_access::node_of(content));
    press(content, aqr::key::home);
    press(content, aqr::key::right);
    CHECK(content.current_cell() == std::pair{0, std::size_t{2}});
    press(content, aqr::key::left);
    CHECK(content.current_cell() == std::pair{0, std::size_t{0}});
    press(content, aqr::key::end);
    CHECK(content.current_cell() == std::pair{0, std::size_t{2}});

    aqr::signal<std::optional<aqr::table_sort>> order(std::nullopt);
    content.sort(order);
    aqr::detail::mouse_dispatcher input;
    const float header = made.at(0).bounds().y;
    click(input, content, {75, header / 2});
    CHECK((order() && order()->column == 2));

    shown_b.set(true);
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK((&made.at(0, "b") == kept && !made.at(0, "b").hidden() && made.at(0, "b").bounds().x == 50));
}

TEST_CASE("table.table_column_order") {
    cells made;
    aqr::signal<std::vector<std::size_t>> order(std::vector<std::size_t>{2, 0, 1});
    aqr::signal<std::optional<aqr::table_sort>> sorted(std::nullopt);
    const auto content =
        aqr::table(
            numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b")),
            aqr::table_column<int>("C", made.factory("c"))
        )
            .column_order(order)
            .sort(sorted)
            .style(plain_style())
            .size(aqr::size{200, 100});
    table_layout(content, 200, 100);
    CHECK(made.at(0, "c").bounds().x == 0);
    CHECK(made.at(0, "a").bounds().x == 50);
    CHECK(made.at(0, "b").bounds().x == 100);

    aqr::detail::mouse_dispatcher input;
    const float header = made.at(0).bounds().y / 2;
    table_mouse(input, content, aqr::mouse_event_type::move, {75, header});
    table_mouse(input, content, aqr::mouse_event_type::press, {75, header});
    table_mouse(input, content, aqr::mouse_event_type::move, {140, header});
    table_layout(content, 200, 100);
    table_mouse(input, content, aqr::mouse_event_type::release, {140, header});
    CHECK(order() == std::vector<std::size_t>{2, 1, 0});
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(made.at(0, "b").bounds().x == 50);
    CHECK(made.at(0, "a").bounds().x == 100);
    CHECK(!sorted());
    click(input, content, {25, header});
    CHECK((sorted() && sorted()->column == 2));

    order.set(std::vector<std::size_t>{5, 1, 1});
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(made.at(0, "b").bounds().x == 0);
    CHECK(made.at(0, "a").bounds().x == 50);
    CHECK(made.at(0, "c").bounds().x == 100);
}

TEST_CASE("table.explicit_sort_requires_signal") {
    cells made;
    const auto column = aqr::table_column<int>("A", made.factory("a")).sortable();
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, column).style(plain_style());
    CHECK_ABORTS(content.measure(1));
    aqr::signal<std::optional<aqr::table_sort>> order(std::nullopt);
    content.sort(order);
    table_layout(content, 200, 100);
    aqr::detail::mouse_dispatcher input;
    click(input, content, {10, made.at(0).bounds().y / 2});
    CHECK(order() == aqr::table_sort{.column = 0, .order = aqr::sort_order::ascending});
}

TEST_CASE("table.stretch_resumes_after_resize") {
    cells made;
    const auto column = aqr::table_column<int>("A", made.factory("a")).stretch(1);
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, column, aqr::table_column<int>("B", made.factory("b")).width(50)).style(plain_style());
    table_layout(content, 200, 100);
    const float header = made.at(0).bounds().y;
    CHECK(made.at(0).bounds().width == 150);
    aqr::detail::mouse_dispatcher input;
    table_mouse(input, content, aqr::mouse_event_type::press, {150, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::move, {120, header / 2});
    table_mouse(input, content, aqr::mouse_event_type::release, {120, header / 2});
    table_layout(content, 200, 100);
    CHECK(made.at(0).bounds().width == 120);
    const auto generation = aqr::detail::element_access::updates(content)->layout_generation;
    column.stretch(1);
    aqr::flush_updates();
    CHECK(aqr::detail::element_access::updates(content)->layout_generation > generation);
    table_layout(content, 200, 100);
    CHECK(made.at(0).bounds().width == 150);
}

TEST_CASE("table.right_to_left_columns") {
    cells made;
    const auto content = aqr::table(numbers(3), [](int value) { return value; }, aqr::table_column<int>("A", made.factory("a")), aqr::table_column<int>("B", made.factory("b"))).style(plain_style()).size(aqr::size{200, 100});
    aqr::locale mirrored;
    mirrored.direction = aqr::layout_direction::right_to_left;
    const scoped_locale conventions(mirrored);
    aqr::detail::element_access::mount(content, aqr::signal<aqr::theme>(aqr::default_theme()));
    aqr::flush_updates();
    table_layout(content, 200, 100);
    CHECK(made.at(0).bounds().x == 150);
    CHECK(made.at(0, "b").bounds().x == 100);
    CHECK(made.at(0, "b").bounds().width == 50);
}
