#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

aqr::draw box(float width, float height) {
    return aqr::draw(aqr::size{width, height}, [](aqr::canvas&, aqr::rect, const aqr::theme&) {});
}

aqr::rect bounds_of(const aqr::element& value) {
    return aqr::detail::element_access::node_of(value)->bounds();
}

bool same(aqr::rect value, aqr::rect expected) {
    return value.x == expected.x && value.y == expected.y && value.width == expected.width && value.height == expected.height;
}

void layout(const aqr::element& root, aqr::size size) {
    root.measure(1);
    root.arrange({0, 0, size.width, size.height});
}

TEST_CASE("containers.row_stretch_and_limits") {
    const auto fixed = box(10, 10);
    const auto grows = box(10, 10);
    const auto capped = box(10, 10).max_width(15);
    const auto root = aqr::row(fixed, aqr::layout_item(grows).stretch(1), aqr::layout_item(capped).stretch(1));
    layout(root, {100, 20});
    CHECK(same(bounds_of(fixed), {0, 0, 10, 20}));
    CHECK(same(bounds_of(grows), {10, 0, 75, 20}));
    CHECK(same(bounds_of(capped), {85, 0, 15, 20}));

    const auto first = box(10, 10);
    const auto second = box(30, 10);
    layout(aqr::row(first, second).spacing(10), {100, 10});
    CHECK(same(bounds_of(first), {0, 0, 10, 10}));
    CHECK(same(bounds_of(second), {20, 0, 30, 10}));
}

TEST_CASE("containers.row_shrinks_to_minimum") {
    const auto first = box(50, 10).min_width(0);
    const auto second = box(50, 10);
    const auto root = aqr::row(aqr::layout_item(first).stretch(1), second);
    const auto width = root.measure_width(1);
    CHECK(width.min == 50);
    CHECK(width.preferred == 100);
    layout(root, {70, 10});
    CHECK(bounds_of(first).width == 20);
    CHECK(bounds_of(second).width == 50);
}

TEST_CASE("containers.layout_item_uses_parent_axis") {
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto row = aqr::row(aqr::layout_item(first).stretch(1), aqr::layout_item(second).stretch(3));
    layout(row, {100, 20});
    CHECK(same(bounds_of(first), {0, 0, 30, 20}));
    CHECK(same(bounds_of(second), {30, 0, 70, 20}));
    CHECK(first.measure_width(1).stretch == 0);
    CHECK(first.measure_height(10, 1).stretch == 0);

    aqr::detail::element_access::unmount(row);
    const auto column = aqr::column(aqr::layout_item(first).stretch(1), aqr::layout_item(second).stretch(3));
    layout(column, {20, 100});
    CHECK(same(bounds_of(first), {0, 0, 20, 30}));
    CHECK(same(bounds_of(second), {0, 30, 20, 70}));
}

TEST_CASE("containers.layout_item_reactive_stretch") {
    aqr::signal factor = 1.0f;
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto item = aqr::layout_item(first).stretch(factor);
    const auto root = aqr::row(item, aqr::layout_item(second).stretch(1));
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 50);

    factor.set(3);
    aqr::flush_updates();
    CHECK(aqr::detail::element_access::updates(root)->needs_layout);
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 70);
    CHECK(bounds_of(second).width == 30);

    item.stretch(0);
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 10);
    CHECK(bounds_of(second).width == 90);

    CHECK_ABORTS(item.stretch(-1));
    CHECK_ABORTS(item.stretch(std::numeric_limits<float>::quiet_NaN()));
    CHECK_ABORTS({ item.stretch(factor); factor.set(std::numeric_limits<float>::infinity()); aqr::flush_updates(); });
}

TEST_CASE("containers.layout_item_preserves_constraints_and_alignment") {
    const auto first = box(10, 10).max_width(20);
    const auto second = box(10, 10).margin(aqr::insets{.start = 4});
    const auto root = aqr::row(aqr::layout_item(first).stretch(1).alignment(aqr::cross_alignment::end), aqr::layout_item(second).stretch(1).width(aqr::percent(50))).cross_alignment(aqr::cross_alignment::start);
    layout(root, {104, 30});
    CHECK(same(bounds_of(first), {0, 20, 20, 10}));
    CHECK(same(bounds_of(second), {24, 0, 48, 10}));

    const auto small = box(30, 10).min_width(0);
    const auto fixed = box(30, 10);
    layout(aqr::row(aqr::layout_item(small).stretch(1), fixed), {40, 10});
    CHECK(bounds_of(small).width == 10);
    CHECK(bounds_of(fixed).width == 30);
}

TEST_CASE("containers.layout_item_child_sources") {
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const std::vector items{aqr::layout_item(first).stretch(1), aqr::layout_item(second).stretch(1)};
    const auto root = aqr::row(items).spacing(10);
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 45);
    CHECK(bounds_of(second).x == 55);
    root.children({aqr::layout_item(first).stretch(1), second});
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 80);
    CHECK(bounds_of(second).width == 10);
}

TEST_CASE("containers.layout_item_flow_direction") {
    aqr::signal direction = aqr::flow_direction::row;
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto root = aqr::flow(aqr::layout_item(first).stretch(1), aqr::layout_item(second).stretch(3))
                          .direction(direction)
                          .wrap(aqr::flow_wrap::no_wrap)
                          .alignment(aqr::main_alignment::stretch);
    layout(root, {100, 100});
    CHECK(bounds_of(first).width == 30);
    CHECK(bounds_of(second).width == 70);

    direction.set(aqr::flow_direction::column);
    aqr::flush_updates();
    layout(root, {100, 100});
    CHECK(bounds_of(first).height == 30);
    CHECK(bounds_of(second).height == 70);
}

TEST_CASE("containers.layout_item_visibility_and_baseline") {
    aqr::signal shown = true;
    const auto first = box(10, 10).visible(shown);
    const auto second = box(10, 10);
    const auto root = aqr::row(aqr::layout_item(first).stretch(1), aqr::layout_item(second).stretch(1)).spacing(10);
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 45);
    shown.set(false);
    aqr::flush_updates();
    layout(root, {100, 20});
    CHECK(bounds_of(second).x == 55);
    CHECK(bounds_of(second).width == 45);
    shown.set(true);
    aqr::flush_updates();
    layout(root, {100, 20});
    CHECK(bounds_of(first).width == 45);

    const auto conditional_child = box(10, 10);
    const auto after = box(10, 10);
    const auto conditional = aqr::row(
                                 aqr::layout_item(aqr::when(shown, [=] { return conditional_child; })).stretch(1),
                                 aqr::layout_item(after).stretch(1)
    )
                                 .spacing(10);
    layout(conditional, {100, 20});
    CHECK(bounds_of(after).x == 55);
    shown.set(false);
    aqr::flush_updates();
    layout(conditional, {100, 20});
    CHECK(bounds_of(after).x == 0);
    CHECK(bounds_of(after).width == 100);

    const auto text = aqr::label("Caption");
    const auto field = aqr::text_input("Value");
    const auto line = aqr::row(aqr::layout_item(text).stretch(1), field).cross_alignment(aqr::cross_alignment::baseline);
    layout(line, {300, 80});
    const auto baseline = [](const aqr::element& item) {
        const auto bounds = bounds_of(item);
        return bounds.y + *aqr::detail::element_access::baseline(item, {bounds.width, bounds.height});
    };
    CHECK(std::abs(baseline(text) - baseline(field)) < 0.01f);
}

TEST_CASE("containers.main_alignment") {
    const auto first = box(10, 10);
    const auto second = box(20, 10);
    const auto root = aqr::column(first, second).spacing(5).alignment(aqr::main_alignment::center);
    layout(root, {100, 100});
    CHECK(same(bounds_of(first), {0, 37.5f, 100, 10}));
    CHECK(same(bounds_of(second), {0, 52.5f, 100, 10}));
    CHECK(root.describe() == "column(5, center)[draw(10x10), draw(20x10)]");

    root.alignment(aqr::main_alignment::space_between);
    layout(root, {100, 100});
    CHECK(bounds_of(first).y == 0);
    CHECK(bounds_of(second).y == 90);
}

TEST_CASE("containers.cross_alignment") {
    const auto first = box(10, 10);
    const auto second = box(20, 10);
    const auto root = aqr::column(first, aqr::layout_item(second).alignment(aqr::cross_alignment::end)).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::center);
    layout(root, {100, 100});
    CHECK(same(bounds_of(first), {45, 0, 10, 10}));
    CHECK(same(bounds_of(second), {80, 10, 20, 10}));
    CHECK(root.describe() == "column(0, start, cross center)[draw(10x10), layout_item(0)[draw(20x10)]]");
}

TEST_CASE("containers.fixed_size_and_padding") {
    const auto sized = box(10, 10).width(40).height(5).padding(aqr::insets{1, 1, 1, 1}).margin(aqr::insets{2, 2, 2, 2});
    const auto size = sized.measure(1);
    CHECK(size.width == 44);
    CHECK(size.height == 9);
    const auto root = aqr::row(sized, box(10, 10));
    layout(root, {200, 50});
    CHECK(same(bounds_of(sized), {2, 2, 40, 5}));
}

TEST_CASE("containers.reactive_size") {
    aqr::signal width = 30.0f;
    const auto sized = box(10, 10).preferred_width(width);
    const auto root = aqr::row(sized).alignment(aqr::main_alignment::start);
    layout(root, {100, 10});
    CHECK(bounds_of(sized).width == 30);
    width.set(50);
    aqr::flush_updates();
    CHECK(aqr::detail::element_access::updates(root)->needs_layout);
    layout(root, {100, 10});
    CHECK(bounds_of(sized).width == 50);

    CHECK_ABORTS(box(1, 1).width(-1));
    CHECK_ABORTS(aqr::layout_item(box(1, 1)).stretch(std::numeric_limits<float>::infinity()));
    CHECK(box(1, 1).max_width(std::numeric_limits<float>::infinity()).measure(1).width == 1);
}

TEST_CASE("containers.grid_rows_and_spans") {
    const auto first = box(10, 10);
    const auto second = box(20, 10);
    const auto wide = box(50, 10);
    const auto root = aqr::grid(aqr::grid_row(first, second), aqr::grid_row(aqr::cell(wide).column_span(2))).spacing(2);
    CHECK(root.describe() == "grid(2)[grid_row[draw(10x10), draw(20x10)], grid_row[cell(column_span=2)[draw(50x10)]]]");
    const auto size = root.measure(1);
    CHECK(size.width == 50);
    CHECK(size.height == 22);
    root.arrange({0, 0, size.width, size.height});
    CHECK(same(bounds_of(first), {0, 0, 19, 10}));
    CHECK(same(bounds_of(second), {21, 0, 29, 10}));
    CHECK(same(bounds_of(wide), {0, 12, 50, 10}));
}

TEST_CASE("containers.grid_explicit_cells") {
    const auto placed = box(10, 10);
    const auto next = box(10, 10);
    const auto first = box(10, 10);
    aqr::signal column = std::size_t{1};
    const auto root = aqr::grid(aqr::cell(placed).row(1).column(column), next, aqr::cell(first).row(0)).column_spacing(4).row_spacing(2);
    CHECK(root.describe() == "grid(4, 2)[cell(row=1, column=1)[draw(10x10)], draw(10x10), cell(row=0)[draw(10x10)]]");
    const auto size = root.measure(1);
    CHECK(size.width == 38);
    CHECK(size.height == 22);
    root.arrange({0, 0, size.width, size.height});
    CHECK(same(bounds_of(placed), {14, 12, 10, 10}));
    CHECK(same(bounds_of(next), {28, 12, 10, 10}));
    CHECK(same(bounds_of(first), {0, 0, 10, 10}));

    column.set(0);
    aqr::flush_updates();
    CHECK(root.measure(1).width == 24);

    CHECK_ABORTS(aqr::cell(box(1, 1)).column_span(0));
}

TEST_CASE("containers.grid_stretches_cells") {
    const auto label = box(30, 10);
    const auto field = box(50, 10);
    const auto root = aqr::grid(aqr::grid_row(label, aqr::cell(field).column_stretch(1))).spacing(5);
    layout(root, {200, 40});
    CHECK(same(bounds_of(label), {0, 0, 30, 10}));
    CHECK(same(bounds_of(field), {35, 0, 165, 10}));
}

TEST_CASE("containers.grid_cell_stretch_factors") {
    aqr::signal factor = 1.0f;
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto last = box(10, 10);
    const auto root = aqr::grid(
        aqr::grid_row(aqr::cell(first).column_stretch(factor).row_stretch(1), aqr::cell(second).column_stretch(3).row_stretch(1)),
        aqr::grid_row(aqr::cell(last).column_span(2).row_stretch(3))
    );
    layout(root, {100, 100});
    CHECK(same(bounds_of(first), {0, 0, 30, 30}));
    CHECK(same(bounds_of(second), {30, 0, 70, 30}));
    CHECK(same(bounds_of(last), {0, 30, 100, 70}));

    factor.set(3);
    aqr::flush_updates();
    layout(root, {100, 100});
    CHECK(bounds_of(first).width == 50);
    CHECK(bounds_of(second).width == 50);
    CHECK_ABORTS(aqr::cell(first).column_stretch(-1));
    CHECK_ABORTS(aqr::cell(first).row_stretch(std::numeric_limits<float>::infinity()));
}

TEST_CASE("containers.grid_cell_alignment") {
    aqr::signal across = aqr::cross_alignment::end;
    const auto small = box(10, 10);
    const auto tall = box(20, 30);
    const auto wide = box(40, 10);
    const auto root = aqr::grid(aqr::grid_row(aqr::cell(small).horizontal_alignment(across).vertical_alignment(aqr::cross_alignment::center), tall), aqr::grid_row(wide));
    CHECK(root.describe() == "grid(0)[grid_row[cell(horizontal=end, vertical=center)[draw(10x10)], draw(20x30)], grid_row[draw(40x10)]]");
    const auto size = root.measure(1);
    CHECK(size.width == 60);
    CHECK(size.height == 40);
    root.arrange({0, 0, size.width, size.height});
    CHECK(same(bounds_of(small), {30, 10, 10, 10}));
    CHECK(same(bounds_of(tall), {40, 0, 20, 30}));

    across.set(aqr::cross_alignment::start);
    aqr::flush_updates();
    layout(root, size);
    CHECK(same(bounds_of(small), {0, 10, 10, 10}));
}

TEST_CASE("containers.list_in_row") {
    aqr::signal values = std::vector{1, 2, 3};
    std::vector<aqr::draw> made;
    const auto root = aqr::row(box(10, 10), aqr::each(values, [](int value) { return value; }, [&](aqr::signal<int>) {
                                   made.push_back(box(10, 10));
                                   return made.back(); })).spacing(5).alignment(aqr::main_alignment::start);
    layout(root, {200, 10});
    CHECK(made.size() == 3);
    CHECK(bounds_of(made[0]).x == 15);
    CHECK(bounds_of(made[1]).x == 30);
    CHECK(bounds_of(made[2]).x == 45);
    CHECK(root.measure(1).width == 55);
}

TEST_CASE("containers.list_of_grid_rows") {
    aqr::signal values = std::vector{1, 2};
    std::vector<aqr::draw> names;
    const auto root = aqr::grid(aqr::grid_row(box(20, 5), box(5, 5)), aqr::each(values, [](int value) { return value; }, [&](aqr::signal<int>) {
                                    names.push_back(box(10, 10));
                                    return aqr::grid_row(names.back(), box(30, 10)); }));
    const auto size = root.measure(1);
    CHECK(size.width == 50);
    CHECK(size.height == 25);
    root.arrange({0, 0, size.width, size.height});
    CHECK(same(bounds_of(names[0]), {0, 5, 20, 10}));
    CHECK(same(bounds_of(names[1]), {0, 15, 20, 10}));

    values.set({1, 2, 3});
    aqr::flush_updates();
    CHECK(root.measure(1).height == 35);
}

TEST_CASE("containers.when_is_transparent") {
    aqr::signal shown = true;
    std::vector<aqr::draw> made;
    const auto root = aqr::row(box(10, 10), aqr::when(shown, [&] {
                                   return aqr::each(std::vector{1, 2}, [](int value) { return value; }, [&](aqr::signal<int>) {
                                       made.push_back(box(10, 10));
                                       return made.back(); });
                               }))
                          .spacing(5);
    CHECK(root.measure(1).width == 40);
    root.arrange({0, 0, 40, 10});
    CHECK(bounds_of(made[1]).x == 30);
    shown.set(false);
    aqr::flush_updates();
    CHECK(root.measure(1).width == 10);
}

TEST_CASE("containers.grid_row_outside_grid") {
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto root = aqr::grid_row(first, second);
    const auto size = root.measure(1);
    CHECK(size.width == 20);
    CHECK(size.height == 10);
    root.arrange({0, 0, 20, 10});
    CHECK(bounds_of(second).x == 10);
}

struct counting_node : aqr::detail::node {
    int measurements = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind("counting"); }
    aqr::size natural_size(float) override {
        ++measurements;
        return {10, 10};
    }
    void paint(aqr::canvas&) const override {}
};

TEST_CASE("containers.measurements_are_reused") {
    const auto counted = std::make_shared<counting_node>();
    const auto root = aqr::column(aqr::row(aqr::element(counted), box(10, 10)), box(10, 10));
    layout(root, {100, 100});
    CHECK(counted->measurements == 1);
    root.arrange({0, 0, 50, 50});
    CHECK(counted->measurements == 1);
    layout(root, {100, 100});
    CHECK(counted->measurements == 2);
}

aqr::draw fill() {
    return box(1, 1);
}

TEST_CASE("containers.stack_explicit_placement") {
    const auto blue = fill();
    const auto green = fill();
    const auto inner = aqr::stack(aqr::at(blue).alignment(aqr::cross_alignment::stretch), aqr::at(green).x(10).y(5).width(50).height(30));
    const auto root = aqr::stack(aqr::at(inner).x(100).y(70).width([](const aqr::placement& at) { return at.parent.width - at.x; }).height([](const aqr::placement& at) { return at.parent.height - at.y; }));
    CHECK(root.describe() == "stack[at(x, y, width, height)[stack[at[draw(1x1)], at(x, y, width, height)[draw(1x1)]]]]");
    const auto size = root.measure(1);
    CHECK(size.width == 0);
    CHECK(size.height == 0);
    root.arrange({0, 0, 200, 200});
    CHECK(same(bounds_of(inner), {100, 70, 100, 130}));
    CHECK(same(bounds_of(blue), {100, 70, 100, 130}));
    CHECK(same(bounds_of(green), {110, 75, 50, 30}));
}

TEST_CASE("containers.stack_placement_source_precedence") {
    const auto child = box(10, 10);
    const auto placed = aqr::at(child).x([](const aqr::placement& at = {}) { return at.parent.width - 10; }).y([] { return 5.0f; });
    const auto root = aqr::stack(placed);
    layout(root, {100, 100});
    CHECK(same(bounds_of(child), {90, 5, 10, 10}));
}

TEST_CASE("containers.stack_alignment") {
    const auto first = box(10, 20);
    const auto second = box(30, 5);
    const auto root = aqr::stack(first, second, aqr::at(box(50, 50)).x(0).y(0));
    const auto size = root.measure(1);
    CHECK(size.width == 30);
    CHECK(size.height == 20);
    root.arrange({0, 0, 100, 100});
    CHECK(same(bounds_of(first), {45, 40, 10, 20}));
    CHECK(same(bounds_of(second), {35, 47.5f, 30, 5}));

    root.alignment(aqr::cross_alignment::end);
    CHECK(root.describe() == "stack(end)[draw(10x20), draw(30x5), at(x, y)[draw(50x50)]]");
    layout(root, {100, 100});
    CHECK(same(bounds_of(first), {90, 80, 10, 20}));
    root.alignment(aqr::cross_alignment::stretch);
    layout(root, {100, 100});
    CHECK(same(bounds_of(second), {0, 0, 100, 100}));
}

TEST_CASE("containers.stack_reactive_placement") {
    aqr::signal offset = 10.0f;
    const auto placed = box(10, 10);
    const auto root = aqr::stack(aqr::at(placed).x(offset).width(aqr::percent(50)));
    layout(root, {200, 100});
    CHECK(same(bounds_of(placed), {10, 45, 100, 10}));

    offset.set(20);
    aqr::flush_updates();
    const auto updates = aqr::detail::element_access::updates(root);
    CHECK(!updates->needs_layout);
    CHECK(updates->needs_arrange);
    aqr::detail::element_access::arrange_pending(root);
    CHECK(same(bounds_of(placed), {20, 45, 100, 10}));
}

TEST_CASE("containers.stack_order") {
    const auto below = fill();
    const auto above = box(10, 10);
    const auto root = aqr::stack(aqr::at(below).alignment(aqr::cross_alignment::stretch), aqr::at(above).x(0).y(0));
    layout(root, {50, 50});
    CHECK(root.hit_test({5, 5}) == aqr::detail::element_access::node_of(above));
    CHECK(root.hit_test({30, 30}) == aqr::detail::element_access::node_of(below));
}

TEST_CASE("containers.at_only_in_stack") {
    const std::vector<aqr::layout_child> positioned{aqr::at(box(1, 1))};
    CHECK_ABORTS((void)aqr::row(positioned));
    CHECK_ABORTS((void)aqr::grid(positioned));
    CHECK_ABORTS(layout(aqr::stack(aqr::at(box(1, 1)).width(-1)), {10, 10}));
    CHECK_ABORTS(layout(aqr::stack(aqr::at(box(1, 1)).x(std::numeric_limits<float>::quiet_NaN())), {10, 10}));
}

TEST_CASE("containers.flow_wraps_rows") {
    const auto first = box(40, 10);
    const auto second = box(40, 10);
    const auto third = box(40, 10);
    const auto root = aqr::flow(first, second, third).spacing(10);
    CHECK(root.describe() == "flow(row, 10)[draw(40x10), draw(40x10), draw(40x10)]");
    const auto width = root.measure_width(1);
    CHECK(width.min == 40);
    CHECK(width.preferred == 140);
    CHECK(root.measure_height(100, 1).preferred == 30);
    layout(root, {100, 30});
    CHECK(same(bounds_of(first), {0, 0, 40, 10}));
    CHECK(same(bounds_of(second), {50, 0, 40, 10}));
    CHECK(same(bounds_of(third), {0, 20, 40, 10}));

    root.arrange({0, 0, 100, 50});
    CHECK(same(bounds_of(first), {0, 0, 40, 20}));
    CHECK(same(bounds_of(third), {0, 30, 40, 20}));

    root.line_alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::center);
    layout(root, {100, 50});
    CHECK(same(bounds_of(third), {0, 20, 40, 10}));

    root.wrap(aqr::flow_wrap::no_wrap);
    CHECK(root.measure_width(1).min == 140);
}

TEST_CASE("containers.flow_reversed") {
    const auto first = box(40, 10);
    const auto second = box(40, 10);
    const auto third = box(40, 10);
    const auto root = aqr::flow(first, second, third).spacing(10).direction(aqr::flow_direction::row_reverse).wrap(aqr::flow_wrap::wrap_reverse);
    CHECK(root.describe() == "flow(row_reverse, wrap_reverse, 10)[draw(40x10), draw(40x10), draw(40x10)]");
    layout(root, {100, 30});
    CHECK(same(bounds_of(first), {60, 20, 40, 10}));
    CHECK(same(bounds_of(second), {10, 20, 40, 10}));
    CHECK(same(bounds_of(third), {60, 0, 40, 10}));
}

TEST_CASE("containers.flow_wraps_columns") {
    const auto first = box(10, 40);
    const auto second = box(10, 40);
    const auto third = box(10, 40);
    const auto root = aqr::flow(first, second, third).direction(aqr::flow_direction::column).spacing(10).height(100);
    CHECK(root.measure(1).width == 30);
    CHECK(root.measure_width(1).min == 10);
    layout(root, {30, 100});
    CHECK(same(bounds_of(first), {0, 0, 10, 40}));
    CHECK(same(bounds_of(second), {0, 50, 10, 40}));
    CHECK(same(bounds_of(third), {20, 0, 10, 40}));

    const auto single = box(10, 40);
    const auto overflowing = box(10, 40);
    const auto column = aqr::flow(single, overflowing).direction(aqr::flow_direction::column_reverse).spacing(10);
    CHECK(column.measure(1).width == 10);
    layout(column, {10, 60});
    CHECK(same(bounds_of(single), {0, 20, 10, 40}));
    CHECK(same(bounds_of(overflowing), {0, -30, 10, 40}));
}

TEST_CASE("containers.flow_layout_order") {
    const auto first = box(10, 10);
    const auto second = box(20, 10);
    const auto root = aqr::flow(first, aqr::layout_item(second).order(-1)).horizontal_spacing(5).vertical_spacing(2).alignment(aqr::main_alignment::end);
    CHECK(root.describe() == "flow(row, 0, horizontal 5, vertical 2, end)[draw(10x10), layout_item(0)[draw(20x10)]]");
    layout(root, {100, 10});
    CHECK(same(bounds_of(second), {65, 0, 20, 10}));
    CHECK(same(bounds_of(first), {90, 0, 10, 10}));
}

TEST_CASE("containers.group_box") {
    const auto content = box(10, 10);
    const aqr::group_box_style style{.border_width = 1, .padding = aqr::insets::uniform(5)};
    aqr::signal<std::string> title = std::string();
    const auto root = aqr::group_box(title, content).style(style);
    CHECK(root.describe() == "group_box(\"\")[draw(10x10)]");
    const auto width = root.measure_width(1);
    CHECK(width.min == 22);
    CHECK(width.preferred == 22);
    layout(root, {100, 50});
    CHECK(same(bounds_of(content), {6, 6, 88, 38}));

    title.set("Network");
    aqr::flush_updates();
    CHECK(aqr::detail::element_access::updates(root)->needs_layout);
    CHECK(root.title() == "Network");
    CHECK(root.describe() == "group_box(\"Network\")[draw(10x10)]");
    const auto size = root.measure(1);
    const float title_height = size.height - 22;
    CHECK(title_height >= 0);

    if (aqr::font::find("sans-serif")) {
        CHECK(title_height > 0);
        CHECK(size.width >= 22);
    }

    layout(root, {100, 50});
    CHECK(same(bounds_of(content), {6, 6 + title_height, 88, 38 - title_height}));

    const auto themed = aqr::group_box(std::string(), box(10, 10));
    const auto& theme = aqr::default_theme();
    CHECK(themed.measure_width(1).preferred == 10 + aqr::control_metrics{}.group_box_padding.start + aqr::control_metrics{}.group_box_padding.end + 2 * theme.border_width);

    const auto replacement = box(20, 20);
    root.content(replacement);
    CHECK(root.describe() == "group_box(\"Network\")[draw(20x20)]");
    CHECK_ABORTS(aqr::group_box(std::string(), box(1, 1)).style(aqr::group_box_style{.border_width = -1}).measure(1));
}

struct split_window {
    aqr::window shown;
    aqr::glyph_atlas atlas;
    aqr::detail::mouse_dispatcher mouse;
    aqr::size size{200, 100};

    explicit split_window(aqr::element content) : shown(aqr::window(std::move(content)).padding(aqr::insets{})) { paint(); }

    void paint() {
        aqr::canvas frame(atlas, 1);
        aqr::paint_window(shown, size, frame);
    }

    void send(aqr::mouse_event_type type, aqr::point position) {
        mouse.dispatch(shown.root(), {.type = type, .position = position, .button = aqr::mouse_button::left});
        aqr::flush_updates();
        paint();
    }

    void key(aqr::key value) {
        aqr::detail::dispatch_key(shown.root(), {.type = aqr::key_event_type::press, .key = value, .modifiers = {}, .text = {}});
        aqr::flush_updates();
        paint();
    }
};

TEST_CASE("containers.split_row_layout") {
    const auto start = box(50, 10);
    const auto end = box(30, 10);
    const auto split = aqr::split_row(start, end);
    CHECK(split.describe() == "split_row[" + start.describe() + ", " + end.describe() + "]");

    const auto width = split.measure_width(1);
    CHECK(width.preferred == 81);
    layout(split, {200, 100});
    CHECK(same(bounds_of(start), {0, 0, 50, 100}));
    CHECK(same(bounds_of(end), {51, 0, 149, 100}));
    CHECK(split.position() == 50);

    aqr::signal<float> position = 80;
    const auto placed = aqr::split_row(start, end).position(position);
    CHECK(placed.describe() == "split_row(80)[" + start.describe() + ", " + end.describe() + "]");
    layout(placed, {200, 100});
    CHECK(same(bounds_of(start), {0, 0, 80, 100}));
    CHECK(same(bounds_of(end), {81, 0, 119, 100}));
    layout(placed, {300, 100});
    CHECK(same(bounds_of(start), {0, 0, 80, 100}));
    CHECK(same(bounds_of(end), {81, 0, 219, 100}));
    position.set(60);
    aqr::flush_updates();
    layout(placed, {300, 100});
    CHECK(bounds_of(start).width == 60);

    const auto ending = aqr::split_row(start, end).position(40).fixed_pane(aqr::split_pane::end);
    CHECK(ending.describe() == "split_row(40, fixed end)[" + start.describe() + ", " + end.describe() + "]");
    layout(ending, {200, 100});
    CHECK(same(bounds_of(start), {0, 0, 159, 100}));
    CHECK(same(bounds_of(end), {160, 0, 40, 100}));
    layout(ending, {300, 100});
    CHECK(same(bounds_of(start), {0, 0, 259, 100}));
    CHECK(same(bounds_of(end), {260, 0, 40, 100}));
}

TEST_CASE("containers.split_minimum_sizes") {
    const auto start = box(50, 10).min_width(30);
    const auto end = box(50, 10).min_width(40);
    aqr::signal<float> position = 500;
    const auto split = aqr::split_row(start, end).position(position);

    CHECK(split.measure_width(1).min == 71);
    layout(split, {200, 100});
    CHECK(bounds_of(start).width == 159);
    CHECK(bounds_of(end).width == 40);
    position.set(0);
    aqr::flush_updates();
    layout(split, {200, 100});
    CHECK(bounds_of(start).width == 30);
    CHECK(bounds_of(end).width == 169);

    CHECK(position() == 0);
    CHECK_ABORTS(aqr::split_row(box(1, 1), box(1, 1)).position(-1.0f));
    CHECK_ABORTS(aqr::split_row(box(1, 1), box(1, 1)).position(std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("containers.split_column_layout") {
    const auto top = box(10, 30);
    const auto bottom = box(10, 30).min_height(20);
    aqr::signal<float> position = 50;
    const auto split = aqr::split_column(top, bottom).position(position);
    CHECK(split.measure(1).height == 61);
    layout(split, {200, 100});
    CHECK(same(bounds_of(top), {0, 0, 200, 50}));
    CHECK(same(bounds_of(bottom), {0, 51, 200, 49}));
    position.set(90);
    aqr::flush_updates();
    layout(split, {200, 100});
    CHECK(bounds_of(top).height == 79);
    CHECK(bounds_of(bottom).height == 20);
}

TEST_CASE("containers.split_drag") {
    const auto start = box(50, 10).min_width(30);
    const auto end = box(50, 10).min_width(40);
    aqr::signal<float> position = 80;
    const auto split = aqr::split_row(start, end).position(position);
    split_window app{split};

    app.send(aqr::mouse_event_type::move, {84, 50});
    CHECK(app.mouse.cursor() == aqr::cursor_shape::resize_column);
    app.send(aqr::mouse_event_type::move, {90, 50});
    CHECK(app.mouse.cursor() == aqr::cursor_shape::arrow);

    app.send(aqr::mouse_event_type::press, {83, 50});
    app.send(aqr::mouse_event_type::move, {123, 50});
    CHECK(position() == 120);
    CHECK(bounds_of(start).width == 120);

    app.send(aqr::mouse_event_type::move, {500, 50});
    CHECK(position() == 159);
    app.send(aqr::mouse_event_type::release, {0, 50});
    CHECK(position() == 30);
    CHECK(bounds_of(start).width == 30);

    aqr::signal<float> height = 40;
    const auto column = aqr::split_column(box(10, 10), box(10, 10)).position(height);
    split_window rows{column};
    rows.send(aqr::mouse_event_type::move, {100, 40});
    CHECK(rows.mouse.cursor() == aqr::cursor_shape::resize_row);
    rows.send(aqr::mouse_event_type::press, {100, 40});
    rows.send(aqr::mouse_event_type::release, {100, 60});
    CHECK(height() == 60);
}

TEST_CASE("containers.split_keys") {
    const auto start = box(50, 10).min_width(30);
    const auto end = box(50, 10).min_width(40);
    aqr::signal<float> position = 80;
    split_window app{aqr::split_row(start, end).position(position)};

    app.key(aqr::key::tab);
    app.key(aqr::key::right);
    CHECK(position() == 90);
    app.key(aqr::key::left);
    app.key(aqr::key::left);
    CHECK(position() == 70);
    app.key(aqr::key::end);
    CHECK(position() == 159);
    app.key(aqr::key::home);
    CHECK(position() == 30);

    app.key(aqr::key::down);
    CHECK(position() == 30);

    aqr::signal<float> size = 50;
    split_window ending{aqr::split_row(box(50, 10).min_width(10), box(50, 10).min_width(10)).position(size).fixed_pane(aqr::split_pane::end)};
    ending.key(aqr::key::tab);
    ending.key(aqr::key::right);
    CHECK(size() == 40);
}

TEST_CASE("containers.split_collapse") {
    const auto start = aqr::button("Start").min_width(30);
    const auto end = box(50, 10).min_width(40);
    aqr::signal<float> position = 80;
    aqr::signal<std::optional<aqr::split_pane>> folded{std::nullopt};
    const auto split = aqr::split_row(start, end).position(position).collapsible(aqr::split_pane::start).collapsed(folded);
    split_window app{split};
    const auto start_node = aqr::detail::element_access::node_of(start);
    CHECK(split.describe() == "split_row(80, collapsible start)[" + start.describe() + ", " + end.describe() + "]");

    app.send(aqr::mouse_event_type::press, {80, 50});
    app.send(aqr::mouse_event_type::move, {40, 50});
    CHECK(position() == 40);
    CHECK(!folded());
    app.send(aqr::mouse_event_type::move, {10, 50});
    CHECK(folded() == aqr::split_pane::start);
    CHECK(split.collapsed() == aqr::split_pane::start);
    CHECK(position() == 80);
    CHECK(bounds_of(start).width == 0);
    CHECK(same(bounds_of(end), {1, 0, 199, 100}));
    CHECK(start_node->hidden());
    CHECK(split.describe().contains("collapsed start"));

    app.send(aqr::mouse_event_type::move, {20, 50});
    CHECK(!folded());
    CHECK(position() == 30);
    CHECK(bounds_of(start).width == 30);
    CHECK(!start_node->hidden());
    app.send(aqr::mouse_event_type::move, {5, 50});
    app.send(aqr::mouse_event_type::release, {5, 50});
    CHECK(folded() == aqr::split_pane::start);
    CHECK(position() == 80);

    CHECK(split.measure_width(1).min == 41);

    app.key(aqr::key::tab);
    CHECK(!start_node->has_focus());
    app.key(aqr::key::enter);
    CHECK(!folded());
    CHECK(bounds_of(start).width == 80);
    app.key(aqr::key::enter);
    CHECK(folded() == aqr::split_pane::start);
    CHECK(position() == 80);

    app.key(aqr::key::left);
    app.key(aqr::key::home);
    CHECK(folded() == aqr::split_pane::start);
    app.key(aqr::key::right);
    CHECK(!folded());
    CHECK(position() == 30);

    folded.set(std::nullopt);
    aqr::flush_updates();
    app.paint();
    aqr::detail::set_focus(*aqr::detail::element_access::updates(app.shown.root()), start_node);
    CHECK(start_node->has_focus());
    folded.set(aqr::split_pane::start);
    aqr::flush_updates();
    app.paint();
    CHECK(!start_node->has_focus());
    CHECK(bounds_of(start).width == 0);

    folded.set(aqr::split_pane::end);
    aqr::flush_updates();
    app.paint();
    CHECK(!split.collapsed());
    CHECK(bounds_of(start).width == 30);
}

TEST_CASE("containers.split_collapse_end") {
    const auto start = box(50, 10).min_height(30);
    const auto end = box(50, 10).min_height(40);
    aqr::signal<float> position = 50;
    aqr::signal<std::optional<aqr::split_pane>> folded{std::nullopt};
    const auto split = aqr::split_column(start, end).position(position).fixed_pane(aqr::split_pane::end).collapsible(aqr::split_pane::end).collapsed(folded);
    split_window app{split};
    CHECK(same(bounds_of(end), {0, 50, 200, 50}));

    app.send(aqr::mouse_event_type::press, {100, 49});
    app.send(aqr::mouse_event_type::release, {100, 85});
    CHECK(folded() == aqr::split_pane::end);
    CHECK(bounds_of(end).height == 0);
    CHECK(bounds_of(start).height == 99);
    CHECK(position() == 50);

    app.key(aqr::key::tab);
    app.key(aqr::key::enter);
    CHECK(!folded());
    CHECK(bounds_of(end).height == 50);
    app.key(aqr::key::enter);
    CHECK(folded() == aqr::split_pane::end);
    app.key(aqr::key::up);
    CHECK(!folded());
    CHECK(position() == 40);

    aqr::signal collapsible = true;
    const auto toggled = aqr::split_row(box(50, 10), box(50, 10)).collapsible(aqr::split_pane::start, collapsible).collapsed(aqr::split_pane::start);
    layout(toggled, {200, 100});
    CHECK(toggled.collapsed() == aqr::split_pane::start);
    collapsible.set(false);
    aqr::flush_updates();
    CHECK(!toggled.collapsed());
}

TEST_CASE("containers.on_resize") {
    std::vector<aqr::size> sizes;
    aqr::signal<float> width = 40.0f;
    const auto watched = box(10, 10)
                             .padding(aqr::insets{1, 1, 1, 1})
                             .margin(aqr::insets{2, 2, 2, 2})
                             .on_resize([&](aqr::size size) { sizes.push_back(size); });
    const auto root = aqr::row(aqr::layout_item(watched).stretch(1), box(10, 10).width([=] { return width(); }));
    layout(root, {100, 20});
    CHECK(sizes.size() == 1);
    CHECK(sizes[0].width == 56);
    CHECK(sizes[0].height == 16);

    layout(root, {100, 20});
    CHECK(sizes.size() == 1);

    width.set(20);
    aqr::flush_updates();
    layout(root, {100, 20});
    CHECK(sizes.size() == 2);
    CHECK(sizes[1].width == 76);

    aqr::signal<float> mirrored = 0.0f;
    const auto source = box(10, 10).on_resize([=](aqr::size size) { mirrored.set(size.width / 2); });
    const auto follower = box(10, 10).width([=] { return mirrored(); });
    const auto second = aqr::column(source, aqr::row(follower));
    layout(second, {80, 40});
    CHECK(mirrored() == 40);
    CHECK(bounds_of(follower).width == 0);
    aqr::flush_updates();
    layout(second, {80, 40});
    CHECK(bounds_of(follower).width == 40);

    aqr::detail::element_access::unmount(root);
    layout(root, {100, 20});
    CHECK(sizes.size() == 3);
    CHECK(sizes[2].width == 76);
}

float baseline_of(const aqr::element& value) {
    const auto area = bounds_of(value);
    const auto found = aqr::detail::element_access::baseline(value, {area.width, area.height});
    CHECK(found.has_value());
    return area.y + found.value_or(0);
}

bool containers_near(float left, float right) {
    return std::abs(left - right) < 0.01f;
}

TEST_CASE("containers.row_baseline") {
    aqr::signal name = std::string("Ada");
    const auto caption = aqr::label("Name");
    const auto input = aqr::text_input(name);
    const auto big = aqr::label("Big").style(aqr::label_style{.text = {.size = 30}});
    const auto icon = box(10, 12);
    const auto root = aqr::row(caption, input, big, icon).cross_alignment(aqr::cross_alignment::baseline);
    layout(root, {400, 200});
    const float shared = baseline_of(big);
    CHECK(containers_near(baseline_of(caption), shared));
    CHECK(containers_near(baseline_of(input), shared));
    CHECK(bounds_of(big).y == 0);
    CHECK(containers_near(bounds_of(icon).y + bounds_of(icon).height, shared));
    CHECK(root.describe().starts_with("row(0, cross baseline)"));

    float bottom = 0;

    for (const aqr::element& child : std::initializer_list<aqr::element>{caption, input, big, icon}) {
        bottom = std::max(bottom, bounds_of(child).y + bounds_of(child).height);
    }

    CHECK(containers_near(root.measure_height(400, 1).preferred, bottom));

    const auto inner = aqr::label("Inner");
    const auto outer_label = aqr::label("Outer").style(aqr::label_style{.text = {.size = 24}});
    const auto nested = aqr::row(aqr::row(box(4, 40), inner).cross_alignment(aqr::cross_alignment::end), outer_label)
                            .cross_alignment(aqr::cross_alignment::baseline);
    layout(nested, {400, 200});
    CHECK(containers_near(baseline_of(inner), baseline_of(outer_label)));

    const auto plain = aqr::label("Plain");
    const auto aligned = aqr::label("Aligned");
    const auto field = aqr::text_input(name);
    const auto mixed = aqr::row(plain, aqr::layout_item(aligned).alignment(aqr::cross_alignment::baseline), aqr::layout_item(field).alignment(aqr::cross_alignment::baseline), box(10, 80));
    layout(mixed, {400, 200});
    CHECK(bounds_of(plain).height == 200);
    CHECK(containers_near(baseline_of(aligned), baseline_of(field)));
}

TEST_CASE("containers.grid_baseline") {
    aqr::signal name = std::string();
    const auto caption = aqr::label("Name");
    const auto input = aqr::text_input(name);
    const auto button = aqr::button("Go");
    const auto check = aqr::checkbox(true).text("Remember");
    const auto stretched = aqr::label("Stretched");
    const auto root = aqr::grid(
        aqr::grid_row(
            aqr::cell(caption).vertical_alignment(aqr::cross_alignment::baseline),
            aqr::cell(input).vertical_alignment(aqr::cross_alignment::baseline),
            aqr::cell(button).vertical_alignment(aqr::cross_alignment::baseline)
        ),
        aqr::grid_row(aqr::cell(check).vertical_alignment(aqr::cross_alignment::baseline), stretched)
    );
    layout(root, {400, 200});
    CHECK(containers_near(baseline_of(caption), baseline_of(input)));
    CHECK(containers_near(baseline_of(input), baseline_of(button)));
    CHECK(bounds_of(stretched).y == bounds_of(check).y);

    const auto beside = aqr::label("Beside").style(aqr::label_style{.text = {.size = 26}});
    const auto outer = aqr::row(root, beside).cross_alignment(aqr::cross_alignment::baseline);
    layout(outer, {600, 300});
    CHECK(containers_near(baseline_of(caption), baseline_of(beside)));
}

TEST_CASE("containers.size_group") {
    const aqr::size_group labels;
    aqr::signal text = std::string("Name");
    const auto first = box(30, 10).width_group(labels);
    const auto second = aqr::label([=] { return text(); }).width_group(labels);
    const auto third = box(50, 10).padding(aqr::insets{.start = 5}).margin(aqr::insets{.end = 7}).width_group(labels);
    aqr::signal shown = true;
    const auto root = aqr::column(
        aqr::row(first, aqr::layout_item(box(10, 10)).stretch(1)),
        aqr::group_box("Group", aqr::row(second, aqr::layout_item(box(10, 10)).stretch(1))),
        aqr::when(shown, [=] { return aqr::row(third, aqr::layout_item(box(10, 10)).stretch(1)); })
    );
    layout(root, {400, 300});
    CHECK(bounds_of(first).width == 55);
    CHECK(bounds_of(second).width == 55);
    CHECK(bounds_of(third).width == 55);

    shown.set(false);
    aqr::flush_updates();
    layout(root, {400, 300});
    const float label_width = aqr::label("Name").measure(1).width;
    CHECK(bounds_of(first).width == std::max(30.0f, label_width));
    CHECK(bounds_of(second).width == bounds_of(first).width);

    text.set("A much longer name than before");
    aqr::flush_updates();
    layout(root, {400, 300});
    aqr::flush_updates();
    layout(root, {400, 300});
    CHECK(bounds_of(first).width > 100);
    CHECK(bounds_of(first).width == bounds_of(second).width);

    const aqr::size_group rows;
    const auto short_box = box(10, 10).height_group(rows);
    const auto tall_box = box(10, 25).height_group(rows);
    const auto heights = aqr::row(aqr::column(short_box), aqr::column(tall_box)).alignment(aqr::main_alignment::start).cross_alignment(aqr::cross_alignment::start);
    layout(heights, {100, 100});
    CHECK(bounds_of(short_box).height == 25);
    CHECK(bounds_of(tall_box).height == 25);
}

TEST_CASE("containers.percent_sizes") {
    const auto half = box(10, 10);
    const auto quarter = box(10, 10).margin(aqr::insets{.start = 10});
    const auto rest = box(10, 10);
    const auto row = aqr::row(aqr::layout_item(half).width(aqr::percent(50)), aqr::layout_item(quarter).width(aqr::percent(25)), aqr::layout_item(rest).stretch(1)).spacing(10);
    layout(row, {220, 20});
    CHECK(same(bounds_of(half), {0, 0, 100, 20}));
    CHECK(same(bounds_of(quarter), {120, 0, 40, 20}));
    CHECK(bounds_of(rest).x == 170);
    CHECK(bounds_of(rest).width == 50);
    CHECK(row.measure_width(1).preferred == 10 + 10 + 20 + 10 + 10);

    const auto stretched = box(10, 10);
    const auto centered = box(10, 10);
    const auto tall = box(10, 10);
    const auto column = aqr::column(aqr::layout_item(stretched).width(aqr::percent(50)), aqr::layout_item(centered).width(aqr::percent(25)).alignment(aqr::cross_alignment::center), aqr::layout_item(tall).height(aqr::percent(40))).alignment(aqr::main_alignment::start);
    layout(column, {200, 100});
    CHECK(same(bounds_of(stretched), {0, 0, 100, 10}));
    CHECK(same(bounds_of(centered), {75, 10, 50, 10}));
    CHECK(same(bounds_of(tall), {0, 20, 200, 40}));

    const auto in_cell = box(10, 10);
    const auto grid = aqr::grid(
        aqr::grid_row(aqr::cell(box(10, 10)).column_stretch(1), aqr::cell(box(10, 10)).column_stretch(1)),
        aqr::grid_row(aqr::cell(box(10, 10)).column_stretch(1).row_stretch(1), aqr::cell(in_cell).width(aqr::percent(50)).height(aqr::percent(50)).column_stretch(1).row_stretch(1).horizontal_alignment(aqr::cross_alignment::end))
    );
    layout(grid, {200, 60});
    CHECK(same(bounds_of(in_cell), {150, 10, 50, 25}));

    aqr::signal<aqr::percent> share = aqr::percent(1);
    const auto text = aqr::label("Some text");
    const auto slot = aqr::layout_item(text).width(share);
    const auto texts = aqr::row(slot);
    layout(texts, {200, 20});
    const float text_width = aqr::label("Some text").measure(1).width;
    CHECK(bounds_of(text).width == text_width);
    share.set(aqr::percent(80));
    aqr::flush_updates();
    layout(texts, {200, 20});
    CHECK(bounds_of(text).width == 160);
    slot.width(50);
    layout(texts, {200, 20});
    CHECK(bounds_of(text).width == 50);

    CHECK_ABORTS((void)aqr::layout_item(box(1, 1)).width(aqr::percent(-5)));
}

TEST_CASE("containers.placement_parent_checks") {
    const std::vector<aqr::layout_child> cells{aqr::cell(box(10, 10))};
    const std::vector<aqr::layout_child> linear{aqr::layout_item(box(10, 10)).stretch(1)};
    CHECK_ABORTS((void)aqr::column(cells));
    CHECK_ABORTS((void)aqr::stack(cells));
    CHECK_ABORTS((void)aqr::grid(linear));
    CHECK_ABORTS((void)aqr::stack(linear));
    CHECK_FALSE(cells.front().as_element());
    const aqr::layout_child positioned = aqr::at(box(10, 10));
    CHECK_FALSE(positioned.as_element());
    CHECK(aqr::grid(cells).describe().contains("cell"));
    const auto row = aqr::grid_row(cells);
    CHECK_ABORTS(row.measure(1));
    CHECK_ABORTS(layout(aqr::column(row), {100, 100}));
}

TEST_CASE("containers.linear_order") {
    aqr::signal order = -1;
    const auto first = box(10, 10);
    const auto second = box(20, 20);
    const auto slot = aqr::layout_item(second).order(order);
    const auto row = aqr::row(first, slot);
    layout(row, {100, 100});
    CHECK(bounds_of(second).x == 0);
    CHECK(bounds_of(first).x == 20);
    order.set(0);
    aqr::flush_updates();
    layout(row, {100, 100});
    CHECK(bounds_of(first).x == 0);
    CHECK(bounds_of(second).x == 10);
    order.set(-1);
    aqr::flush_updates();
    layout(aqr::column(first, slot), {100, 100});
    CHECK(bounds_of(second).y == 0);
    CHECK(bounds_of(first).y == 20);
}

TEST_CASE("containers.flow_percent_placement") {
    const auto first = box(10, 10);
    const auto second = box(10, 10);
    const auto third = box(10, 10);
    const auto root = aqr::flow(aqr::layout_item(first).width(aqr::percent(50)), aqr::layout_item(second).width(aqr::percent(50)), third);
    layout(root, {100, 40});
    CHECK(bounds_of(first).width == 50);
    CHECK(bounds_of(second).x == 50);
    CHECK(bounds_of(third).y > 0);
    const auto vertical = aqr::flow(aqr::layout_item(first).height(aqr::percent(50)), second).direction(aqr::flow_direction::column);
    layout(vertical, {100, 80});
    CHECK(bounds_of(first).height == 40);
    CHECK(bounds_of(second).y == 40);
    const auto across = aqr::flow(aqr::layout_item(third).height(aqr::percent(50)), box(10, 20));
    layout(across, {100, 40});
    CHECK(bounds_of(third).height == 20);
}

TEST_CASE("containers.baseline_requires_supported_context") {
    const auto baseline = aqr::cross_alignment::baseline;
    CHECK_ABORTS(layout(aqr::column(box(10, 10)).cross_alignment(baseline), {100, 100}));
    CHECK_ABORTS(layout(aqr::flow(box(10, 10)).cross_alignment(baseline), {100, 100}));
    CHECK_ABORTS(layout(aqr::stack(box(10, 10)).alignment(baseline), {100, 100}));
    CHECK_ABORTS(layout(aqr::grid(aqr::cell(box(10, 10)).horizontal_alignment(baseline)), {100, 100}));
    CHECK_ABORTS(layout(aqr::grid(aqr::cell(box(10, 10)).row_span(2).vertical_alignment(baseline)), {100, 100}));
    CHECK_ABORTS(layout(aqr::column(aqr::layout_item(box(10, 10)).alignment(baseline)), {100, 100}));
    CHECK_ABORTS(layout(aqr::stack(aqr::at(box(10, 10)).alignment(baseline)), {100, 100}));
}

TEST_CASE("containers.paired_size_bindings") {
    const aqr::signal dimensions = aqr::size{100, 50};
    int calls = 0;
    const auto item = box(0, 0).preferred_size([&] {
        ++calls;
        return dimensions();
    });
    CHECK(calls == 1);
    CHECK(item.measure_width(1).preferred == 100);
    CHECK(item.measure_height(100, 1).preferred == 50);
    CHECK(item.measure_width(1).min == 0);
    item.preferred_width(35);
    dimensions.set({150, 80});
    aqr::flush_updates();
    CHECK(calls == 2);
    CHECK(item.measure_width(1).preferred == 35);
    CHECK(item.measure_height(35, 1).preferred == 80);
    item.preferred_height(25);
    dimensions.set({200, 90});
    aqr::flush_updates();
    CHECK(calls == 2);
    CHECK(item.measure_height(35, 1).preferred == 25);

    const aqr::signal fixed = aqr::size{20, 10};
    item.size(fixed).width(30);
    fixed.set({40, 15});
    aqr::flush_updates();
    const auto width = item.measure_width(1);
    const auto height = item.measure_height(30, 1);
    CHECK(width.min == 30);
    CHECK(width.preferred == 30);
    CHECK(width.max == 30);
    CHECK(height.min == 15);
    CHECK(height.preferred == 15);
    CHECK(height.max == 15);
}

TEST_CASE("containers.paired_size_limits") {
    const aqr::signal minimum = aqr::size{20, 10};
    const aqr::signal maximum = aqr::size{80, 60};
    const auto item = box(0, 0).preferred_size(aqr::size{40, 30}).min_size(minimum).max_size(maximum);
    const auto root = aqr::column(aqr::layout_item(item).stretch(1));
    layout(root, {200, 100});
    CHECK(bounds_of(item).width == 80);
    CHECK(bounds_of(item).height == 60);
    minimum.set({50, 35});
    maximum.set({100, 70});
    aqr::flush_updates();
    layout(root, {20, 10});
    CHECK(bounds_of(item).width == 50);
    CHECK(bounds_of(item).height == 35);
    CHECK(item.measure_width(1).preferred == 40);
    CHECK(item.measure_height(50, 1).preferred == 30);

    const float infinity = std::numeric_limits<float>::infinity();
    item.max_size(aqr::size{infinity, infinity});
    CHECK(item.measure_width(1).max == infinity);
    CHECK(item.measure_height(50, 1).max == infinity);
    CHECK_ABORTS(item.size(aqr::size{-1, 10}));
    CHECK_ABORTS(item.size(aqr::size{10, infinity}));
    CHECK_ABORTS(item.min_size(aqr::size{infinity, 10}));
    CHECK_ABORTS(item.preferred_size(aqr::size{10, -1}));
    CHECK_ABORTS(item.max_size(aqr::size{10, std::numeric_limits<float>::quiet_NaN()}));
}

TEST_CASE("containers.paired_placement_size") {
    const aqr::signal dimensions = aqr::size{30, 20};
    const auto item = box(1, 1);
    const auto slot = aqr::layout_item(item).size(dimensions);
    const auto row = aqr::row(slot);
    layout(row, {100, 100});
    CHECK(same(bounds_of(item), {0, 0, 30, 20}));
    slot.width(40);
    dimensions.set({50, 25});
    aqr::flush_updates();
    layout(row, {100, 100});
    CHECK(same(bounds_of(item), {0, 0, 40, 25}));
    slot.width(aqr::percent(50));
    dimensions.set({80, 40});
    aqr::flush_updates();
    layout(row, {100, 100});
    CHECK(same(bounds_of(item), {0, 0, 50, 40}));
    slot.size(aqr::size{20, 10});
    layout(row, {100, 100});
    CHECK(same(bounds_of(item), {0, 0, 20, 10}));

    dimensions.set({50, 25});
    aqr::flush_updates();
    const auto child = box(1, 1);
    const auto cell = aqr::cell(child).size(dimensions);
    const auto grid = aqr::grid(cell);
    layout(grid, {100, 100});
    CHECK(bounds_of(child).width == 50);
    CHECK(bounds_of(child).height == 25);
    cell.height(15);
    dimensions.set({60, 30});
    aqr::flush_updates();
    layout(grid, {100, 100});
    CHECK(bounds_of(child).width == 60);
    CHECK(bounds_of(child).height == 15);
}

TEST_CASE("containers.paired_stack_size") {
    const auto child = box(1, 1);
    const aqr::signal factor = 0.5f;
    int calls = 0;
    const auto slot = aqr::at(child).x(10).y(5).size([&](const aqr::placement& place) {
        ++calls;
        return aqr::size{(place.parent.width - place.x) * factor(), (place.parent.height - place.y) * factor()};
    });
    const auto root = aqr::stack(slot);
    layout(root, {110, 85});
    CHECK(calls == 1);
    CHECK(same(bounds_of(child), {10, 5, 50, 40}));
    factor.set(1);
    aqr::flush_updates();
    aqr::detail::element_access::arrange_pending(root);
    CHECK(calls == 2);
    CHECK(same(bounds_of(child), {10, 5, 100, 80}));
    slot.width(20);
    layout(root, {110, 85});
    CHECK(same(bounds_of(child), {10, 5, 20, 80}));
    slot.height(15);
    const int before = calls;
    layout(root, {110, 85});
    CHECK(calls == before);
    CHECK(same(bounds_of(child), {10, 5, 20, 15}));
    const aqr::signal dimensions = aqr::size{30, 25};
    slot.size(dimensions);
    layout(root, {110, 85});
    CHECK(same(bounds_of(child), {10, 5, 30, 25}));
    dimensions.set({40, 35});
    aqr::flush_updates();
    aqr::detail::element_access::arrange_pending(root);
    CHECK(same(bounds_of(child), {10, 5, 40, 35}));
    CHECK_ABORTS(layout(aqr::stack(aqr::at(box(1, 1)).size(aqr::size{10, -1})), {100, 100}));
}

TEST_CASE("containers.shared_size_methods_across_widgets") {
    const aqr::signal dimensions = aqr::size{80, 40};
    const auto factory = [](aqr::signal<int>) -> aqr::element { return box(0, 0); };
    const auto key = [](int value) { return value; };
    const std::vector<aqr::widget> items{
        box(0, 0).size(dimensions),
        aqr::native_view().size(dimensions),
        aqr::picture(aqr::image{}).size(dimensions),
        aqr::scroll_view(box(0, 0)).size(dimensions),
        aqr::list(std::vector{1}, key, factory).size(dimensions),
        aqr::table(std::vector{1}, key, aqr::table_column<int>("Value", factory)).size(dimensions),
    };

    for (const auto& item : items) {
        const auto width = item.measure_width(1);
        const auto height = item.measure_height(80, 1);
        CHECK(width.min == 80);
        CHECK(width.preferred == 80);
        CHECK(width.max == 80);
        CHECK(height.min == 40);
        CHECK(height.preferred == 40);
        CHECK(height.max == 40);
        item.width(35).padding(aqr::insets::uniform(3));
    }

    dimensions.set({120, 60});
    aqr::flush_updates();

    for (const auto& item : items) {
        CHECK(item.measure_width(1).preferred == 35);
        CHECK(item.measure_height(35, 1).preferred == 60);
        item.preferred_size(aqr::size{50, 45}).min_size(aqr::size{10, 5}).max_size(aqr::size{100, 90});
        const auto width = item.measure_width(1);
        const auto height = item.measure_height(50, 1);
        CHECK(width.min == 10);
        CHECK(width.preferred == 50);
        CHECK(width.max == 100);
        CHECK(height.min == 5);
        CHECK(height.preferred == 45);
        CHECK(height.max == 90);
    }
}
