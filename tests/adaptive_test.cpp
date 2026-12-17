#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.widgets;
import aqr.controls;
import std;

#include "widgets_helpers.hpp"

namespace {

struct adaptive_probe : aqr::detail::node {
    adaptive_probe(std::string name, aqr::size natural) : name(std::move(name)), natural(natural) {}

    std::string name;
    aqr::size natural;
    int mounts = 0;
    int measures = 0;

    void inspect(aqr::diagnostics& into) const override { into.kind(name); }

    aqr::size natural_size(float) override {
        ++measures;
        return natural;
    }

    void paint(aqr::canvas&) const override {}

    bool accepts_focus() const override { return true; }

    void mount(const aqr::detail::mount_context& context) override {
        node::mount(context);
        ++mounts;
    }
};

aqr::element adaptive_probe_element(std::string name, aqr::size natural = {10, 10}) {
    return aqr::element(std::make_shared<adaptive_probe>(std::move(name), natural));
}

aqr::element adaptive_three_ranges() {
    return aqr::adaptive([] { return adaptive_probe_element("narrow"); })
        .at_least(100, [] { return adaptive_probe_element("medium"); })
        .at_least(200, [] { return adaptive_probe_element("wide"); });
}

void adaptive_lay_out(const aqr::element& root, float width, float height = 100) {
    aqr::detail::lay_out(root, {0, 0, width, height}, 1);
}

}

TEST_CASE("adaptive.picks_the_range_for_its_width") {
    const auto root = adaptive_three_ranges();

    adaptive_lay_out(root, 50);
    CHECK(root.describe() == "adaptive[0: narrow]");
    adaptive_lay_out(root, 99.5f);
    CHECK(root.describe() == "adaptive[0: narrow]");
    adaptive_lay_out(root, 100);
    CHECK(root.describe() == "adaptive[1: medium]");
    adaptive_lay_out(root, 199);
    CHECK(root.describe() == "adaptive[1: medium]");
    adaptive_lay_out(root, 200);
    CHECK(root.describe() == "adaptive[2: wide]");
    adaptive_lay_out(root, 50);
    CHECK(root.describe() == "adaptive[0: narrow]");
}

TEST_CASE("adaptive.width_does_not_depend_on_its_content") {
    const auto root = aqr::adaptive([] { return adaptive_probe_element("narrow", {500, 10}); })
                          .at_least(100, [] { return adaptive_probe_element("wide", {20, 10}); })
                          .min_width(40);

    for (const float width : {50.0f, 300.0f}) {
        adaptive_lay_out(root, width);
        const auto measured = root.measure_width(1);
        CHECK(measured.min == 40);
        CHECK(measured.preferred == 40);
        CHECK(measured.stretch == 1);
        CHECK(std::isinf(measured.max));
    }
}

TEST_CASE("adaptive.sizes_to_content_at_its_minimum_width") {
    const auto root = aqr::adaptive([] { return adaptive_probe_element("narrow", {10, 10}); })
                          .at_least(100, [] { return adaptive_probe_element("wide", {10, 30}); })
                          .min_width(150);

    const auto size = root.measure(1);

    CHECK(size.width == 150);
    CHECK(size.height == 30);
    CHECK(root.describe() == "adaptive[1: wide]");
}

TEST_CASE("adaptive.switches_before_the_frame_paints") {
    const auto below = std::make_shared<adaptive_probe>("below", aqr::size{10, 10});
    const auto root = aqr::column(
        aqr::adaptive([] { return adaptive_probe_element("short", {10, 10}); }).at_least(100, [] { return adaptive_probe_element("tall", {10, 40}); }),
        aqr::element(below)
    );

    adaptive_lay_out(root, 50);
    CHECK(below->bounds().y == 10);
    adaptive_lay_out(root, 150);
    CHECK(below->bounds().y == 40);
    CHECK_FALSE(aqr::detail::element_access::updates(root)->needs_relayout);
    adaptive_lay_out(root, 50);
    CHECK(below->bounds().y == 10);
}

TEST_CASE("adaptive.lays_out_again_only_after_a_switch") {
    const auto below = std::make_shared<adaptive_probe>("below", aqr::size{10, 10});
    const auto root = aqr::column(adaptive_three_ranges(), aqr::element(below));

    adaptive_lay_out(root, 50);
    below->measures = 0;
    adaptive_lay_out(root, 60);
    const int single = below->measures;
    REQUIRE(single > 0);

    below->measures = 0;
    adaptive_lay_out(root, 150);
    CHECK(below->measures == 2 * single);
}

TEST_CASE("adaptive.factories_run_once_for_each_entry_into_their_range") {
    int narrow = 0;
    int wide = 0;
    const auto root = aqr::adaptive([&] {
                          ++narrow;
                          return adaptive_probe_element("narrow");
                      }).at_least(100, [&] {
        ++wide;
        return adaptive_probe_element("wide");
    });

    CHECK(narrow == 0);
    adaptive_lay_out(root, 50);
    adaptive_lay_out(root, 60);
    adaptive_lay_out(root, 70);
    CHECK(narrow == 1);
    CHECK(wide == 0);
    adaptive_lay_out(root, 150);
    adaptive_lay_out(root, 160);
    CHECK(narrow == 1);
    CHECK(wide == 1);
    adaptive_lay_out(root, 50);
    CHECK(narrow == 2);
    CHECK(wide == 1);
}

TEST_CASE("adaptive.measuring_at_another_width_does_not_switch") {
    const auto root = adaptive_three_ranges();

    adaptive_lay_out(root, 50);
    root.measure_height(300, 1);
    CHECK(root.describe() == "adaptive[0: narrow]");
}

TEST_CASE("adaptive.one_content_keeps_its_state_across_ranges") {
    int factories = 0;
    const auto kept = std::make_shared<adaptive_probe>("kept", aqr::size{10, 10});
    const auto root = aqr::adaptive([&](aqr::read_only_signal<aqr::adaptive_range> range) {
                          ++factories;
                          return aqr::column(
                              aqr::element(kept),
                              aqr::dynamic([range] { return adaptive_probe_element(range().index == 0 ? "compact" : "roomy", {10, range().index == 0 ? 10.0f : 30.0f}); })
                          );
                      })
                          .at_least(100);

    adaptive_lay_out(root, 50);
    CHECK(root.describe() == "adaptive[0: column(0)[kept, dynamic[compact]]]");
    adaptive_lay_out(root, 150);
    CHECK(root.describe() == "adaptive[1: column(0)[kept, dynamic[roomy]]]");
    CHECK(root.measure_height(150, 1).min == 40);
    CHECK(factories == 1);
    CHECK(kept->mounts == 1);
}

TEST_CASE("adaptive.style_functions_read_the_range") {
    std::vector<std::size_t> seen;
    const auto root = aqr::adaptive([&](aqr::read_only_signal<aqr::adaptive_range>) {
                          return aqr::label("text").style([&] {
                              seen.push_back(aqr::inherited<aqr::adaptive_range>().index);
                              return aqr::label_style{};
                          });
                      }).at_least(100);

    adaptive_lay_out(root, 50);
    CHECK(seen.back() == 0);
    adaptive_lay_out(root, 150);
    CHECK(seen.back() == 1);
}

TEST_CASE("adaptive.list_rows_take_the_new_height") {
    std::map<int, std::shared_ptr<aqr::detail::node>> shown;
    const auto root = aqr::list(numbers(3), [](int value) { return value; }, [&](aqr::signal<int> item) -> aqr::element {
        const int value = item();
        return aqr::adaptive([&shown, value] {
                   auto made = adaptive_probe_element("short", {10, 10});
                   shown[value] = node_of(made);
                   return made;
               }).at_least(100, [&shown, value] {
            auto made = adaptive_probe_element("tall", {10, 40});
            shown[value] = node_of(made);
            return made;
        }); });

    adaptive_lay_out(root, 50, 200);
    REQUIRE(shown.contains(1));
    CHECK(shown.at(1)->bounds().y == 10);
    adaptive_lay_out(root, 150, 200);
    CHECK(shown.at(1)->describe() == "tall");
    CHECK(shown.at(1)->bounds().y == 40);
}

TEST_CASE("adaptive.focus_leaves_replaced_content") {
    std::shared_ptr<aqr::detail::node> narrow;
    const auto root = aqr::adaptive([&] {
                          auto shown = adaptive_probe_element("narrow");
                          narrow = node_of(shown);
                          return shown;
                      }).at_least(100, [] { return adaptive_probe_element("wide"); });

    adaptive_lay_out(root, 50);
    REQUIRE(narrow);
    aqr::detail::set_focus(*aqr::detail::element_access::updates(root), narrow);
    REQUIRE(focused_in(root) == narrow);
    adaptive_lay_out(root, 150);
    CHECK(focused_in(root) == nullptr);
}

TEST_CASE("adaptive.rejects_invalid_breakpoints") {
    const auto factory = [] { return adaptive_probe_element("shown"); };

    CHECK_ABORTS(aqr::adaptive(factory).at_least(0, factory));
    CHECK_ABORTS(aqr::adaptive(factory).at_least(100, factory).at_least(100, factory));
    CHECK_ABORTS(aqr::adaptive(factory).at_least(std::numeric_limits<float>::infinity(), factory));
    CHECK_ABORTS(aqr::adaptive(factory).at_least(100));
    CHECK_ABORTS(aqr::adaptive([](aqr::read_only_signal<aqr::adaptive_range>) { return adaptive_probe_element("shown"); }).at_least(100, factory));
    CHECK_ABORTS(aqr::adaptive(factory).min_width(-1));
}

TEST_CASE("adaptive.flow_direction_follows_the_range") {
    const auto second = std::make_shared<adaptive_probe>("second", aqr::size{10, 10});
    const auto root = aqr::adaptive([&](aqr::read_only_signal<aqr::adaptive_range> range) {
                          return aqr::flow(adaptive_probe_element("first"), aqr::element(second)).direction([=] {
                              return range().index == 0 ? aqr::flow_direction::column : aqr::flow_direction::row;
                          });
                      }).at_least(100);

    adaptive_lay_out(root, 50);
    CHECK(second->bounds().x == 0);
    CHECK(second->bounds().y == 10);
    adaptive_lay_out(root, 150);
    CHECK(second->bounds().x == 10);
    CHECK(second->bounds().y == 0);
    CHECK(second->mounts == 1);
}
