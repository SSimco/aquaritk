#include <catch2/catch_test_macros.hpp>

import aqr.layout;
import std;

constexpr float unbounded = std::numeric_limits<float>::infinity();

TEST_CASE("layout.combine_along") {
    const std::array items = {
        aqr::axis_constraints{.min = 10, .preferred = 20, .max = 30, .stretch = 0},
        aqr::axis_constraints{.min = 5, .preferred = 4, .max = unbounded, .stretch = 2},
    };
    const auto total = aqr::combine_along(items, 5, aqr::main_alignment::stretch);
    CHECK(total.min == 20);
    CHECK(total.preferred == 30);
    CHECK(total.max == unbounded);
    CHECK(total.stretch == 1);

    const std::array fixed = {aqr::axis_constraints{.min = 10, .preferred = 10, .max = 10}};
    CHECK(aqr::combine_along(fixed, 5, aqr::main_alignment::stretch).max == 10);
    CHECK(aqr::combine_along(fixed, 5, aqr::main_alignment::start).max == unbounded);
    CHECK(aqr::combine_along(fixed, 5, aqr::main_alignment::stretch).stretch == 0);
    CHECK(aqr::combine_along({}, 5, aqr::main_alignment::stretch).stretch == 1);
}

TEST_CASE("layout.combine_across") {
    const std::array items = {
        aqr::axis_constraints{.min = 10, .preferred = 20, .max = 30, .stretch = 1},
        aqr::axis_constraints{.min = 5, .preferred = 25, .max = 50, .stretch = 0},
    };
    const auto total = aqr::combine_across(items);
    CHECK(total.min == 10);
    CHECK(total.preferred == 25);
    CHECK(total.max == 30);
    CHECK(total.stretch == 0);
}

TEST_CASE("layout.solve_grows_by_stretch") {
    const std::array items = {
        aqr::axis_constraints{.preferred = 10, .stretch = 1},
        aqr::axis_constraints{.preferred = 10, .stretch = 3},
        aqr::axis_constraints{.preferred = 10},
    };
    const auto lengths = aqr::solve_lengths(items, 70);
    CHECK(lengths[0] == 20);
    CHECK(lengths[1] == 40);
    CHECK(lengths[2] == 10);
}

TEST_CASE("layout.solve_respects_maximum") {
    const std::array items = {
        aqr::axis_constraints{.preferred = 10, .max = 15, .stretch = 1},
        aqr::axis_constraints{.preferred = 10, .stretch = 1},
    };
    const auto lengths = aqr::solve_lengths(items, 50);
    CHECK(lengths[0] == 15);
    CHECK(lengths[1] == 35);
}

TEST_CASE("layout.solve_leaves_space_without_stretch") {
    const std::array items = {
        aqr::axis_constraints{.preferred = 10, .max = 20, .stretch = 1},
        aqr::axis_constraints{.preferred = 10},
        aqr::axis_constraints{.preferred = 10},
    };
    const auto lengths = aqr::solve_lengths(items, 60);
    CHECK(lengths[0] == 20);
    CHECK(lengths[1] == 10);
    CHECK(lengths[2] == 10);
}

TEST_CASE("layout.solve_shrinks") {
    const std::array items = {
        aqr::axis_constraints{.min = 0, .preferred = 20, .stretch = 1},
        aqr::axis_constraints{.min = 15, .preferred = 20, .stretch = 1},
    };
    const auto lengths = aqr::solve_lengths(items, 30);
    CHECK(lengths[0] == 15);
    CHECK(lengths[1] == 15);
    const auto tight = aqr::solve_lengths(items, 10);
    CHECK(tight[0] == 0);
    CHECK(tight[1] == 15);
}

TEST_CASE("layout.minimum_wins") {
    const aqr::axis_constraints item{.min = 20, .preferred = 10, .max = 5};
    CHECK(aqr::bounded_preferred(item) == 20);
    CHECK(aqr::solve_lengths(std::array{item}, 100)[0] == 20);
}

TEST_CASE("layout.arrange_along_alignments") {
    const std::array items = {aqr::axis_constraints{.preferred = 10}, aqr::axis_constraints{.preferred = 20}};
    const auto start = aqr::arrange_along(items, 5, aqr::main_alignment::start, 100);
    CHECK(start[0].start == 0);
    CHECK(start[0].length == 10);
    CHECK(start[1].start == 15);
    CHECK(start[1].length == 20);
    const auto end = aqr::arrange_along(items, 5, aqr::main_alignment::end, 100);
    CHECK(end[0].start == 65);
    CHECK(end[1].start == 80);
    const auto center = aqr::arrange_along(items, 5, aqr::main_alignment::center, 100);
    CHECK(center[0].start == 32.5f);
    CHECK(center[1].start == 47.5f);
    const auto between = aqr::arrange_along(items, 5, aqr::main_alignment::space_between, 100);
    CHECK(between[0].start == 0);
    CHECK(between[1].start == 80);
    const auto around = aqr::arrange_along(items, 5, aqr::main_alignment::space_around, 100);
    CHECK(around[0].start == 16.25f);
    CHECK(around[1].start == 63.75f);
    const auto evenly = aqr::arrange_along(items, 5, aqr::main_alignment::space_evenly, 110);
    CHECK(evenly[0].start == 25);
    CHECK(evenly[1].start == 65);
    const auto stretched = aqr::arrange_along(items, 5, aqr::main_alignment::stretch, 100);
    CHECK(stretched[0].length == 10);
    CHECK(stretched[1].start == 15);
    CHECK(stretched[1].length == 20);
}

TEST_CASE("layout.break_lines") {
    const std::array items = {aqr::content_sized(40), aqr::content_sized(40), aqr::content_sized(40), aqr::content_sized(120)};
    CHECK(aqr::break_lines(items, 10, 100) == std::vector<std::size_t>{2, 1, 1});
    CHECK(aqr::break_lines(items, 10, 300) == std::vector<std::size_t>{4});
    CHECK(aqr::break_lines(items, 10, 20) == std::vector<std::size_t>{1, 1, 1, 1});
    CHECK(aqr::break_lines({}, 10, 100).empty());
    const auto mirrored = aqr::mirrored({10, 20}, 100);
    CHECK(mirrored.start == 70);
    CHECK(mirrored.length == 20);
}

TEST_CASE("layout.arrange_across") {
    const aqr::axis_constraints item{.min = 5, .preferred = 10, .max = 40};
    const auto stretched = aqr::arrange_across(item, aqr::cross_alignment::stretch, 100);
    CHECK(stretched.start == 0);
    CHECK(stretched.length == 40);
    CHECK(aqr::arrange_across(item, aqr::cross_alignment::start, 100).length == 10);
    CHECK(aqr::arrange_across(item, aqr::cross_alignment::end, 100).start == 90);
    CHECK(aqr::arrange_across(item, aqr::cross_alignment::center, 100).start == 45);
    CHECK(aqr::arrange_across(item, aqr::cross_alignment::start, 8).length == 8);
    CHECK(aqr::arrange_across(item, aqr::cross_alignment::stretch, 2).length == 5);
}

TEST_CASE("layout.limits") {
    const auto limited = aqr::limited_by(aqr::content_sized(10), {.min = 0, .max = 30, .stretch = 2});
    CHECK(limited.min == 0);
    CHECK(limited.preferred == 10);
    CHECK(limited.max == 30);
    CHECK(limited.stretch == 2);
    const auto grown = aqr::grown_by(aqr::content_sized(10), 4);
    CHECK(grown.min == 14);
    CHECK(grown.preferred == 14);
    CHECK(grown.max == unbounded);
}

TEST_CASE("layout.grid_tracks") {
    const std::array spans = {aqr::track_span{0, 1}, aqr::track_span{1, 1}, aqr::track_span{0, 2}, aqr::track_span{0, 1}};
    const std::array cells = {
        aqr::content_sized(10),
        aqr::content_sized(20),
        aqr::content_sized(50),
        aqr::axis_constraints{.preferred = 15, .stretch = 1},
    };
    const auto tracks = aqr::grid_tracks(2, spans, cells, 4);
    CHECK(tracks[0].min == 18);
    CHECK(tracks[1].min == 28);
    CHECK(tracks[0].preferred == 18);
    CHECK(tracks[1].preferred == 28);
    CHECK(tracks[0].stretch == 0);
    CHECK(tracks[1].stretch == 0);

    const auto places = aqr::arrange_along(tracks, 4, aqr::main_alignment::stretch, 100);
    const auto covered = aqr::covered_span(places, {0, 2});
    CHECK(covered.start == 0);
    CHECK(covered.length == 18 + 4 + 28);
}

TEST_CASE("layout.grid_track_without_own_cell") {
    const std::array spans = {aqr::track_span{0, 1}, aqr::track_span{0, 2}};
    const std::array cells = {aqr::content_sized(10), aqr::axis_constraints{.preferred = 30, .stretch = 1}};
    const auto tracks = aqr::grid_tracks(2, spans, cells, 0);
    CHECK(tracks[1].stretch == 1);
    CHECK(tracks[0].stretch == 0);
    CHECK(tracks[0].preferred + tracks[1].preferred == 30);
}

bool same_span(aqr::span value, float start, float length) {
    return value.start == start && value.length == length;
}

TEST_CASE("layout.place_in_stack") {
    const auto fixed = aqr::content_sized(10);
    const aqr::axis_constraints stretched{.preferred = 10, .stretch = 1};
    CHECK(same_span(aqr::place_in(fixed, std::nullopt, std::nullopt, aqr::cross_alignment::center, 100), 45, 10));
    CHECK(same_span(aqr::place_in(fixed, std::nullopt, std::nullopt, aqr::cross_alignment::end, 100), 90, 10));
    CHECK(same_span(aqr::place_in(fixed, std::nullopt, std::nullopt, aqr::cross_alignment::stretch, 100), 0, 100));
    CHECK(same_span(aqr::place_in(stretched, std::nullopt, std::nullopt, aqr::cross_alignment::center, 100), 45, 10));
    CHECK(same_span(aqr::place_in(fixed, std::nullopt, 30.0f, aqr::cross_alignment::center, 100), 35, 30));
    CHECK(same_span(aqr::place_in(fixed, std::nullopt, 30.0f, aqr::cross_alignment::stretch, 100), 0, 30));

    CHECK(same_span(aqr::place_in(stretched, 20.0f, std::nullopt, aqr::cross_alignment::center, 100), 20, 10));
    CHECK(same_span(aqr::place_in(fixed, 20.0f, std::nullopt, aqr::cross_alignment::stretch, 100), 20, 80));
    CHECK(same_span(aqr::place_in(fixed, 20.0f, std::nullopt, aqr::cross_alignment::center, 100), 20, 10));
    CHECK(same_span(aqr::place_in(fixed, 20.0f, 30.0f, aqr::cross_alignment::center, 100), 20, 30));
    CHECK(same_span(aqr::place_in(aqr::content_sized(200), 0.0f, std::nullopt, aqr::cross_alignment::center, 100), 0, 200));
}

TEST_CASE("layout.insets") {
    const aqr::rect inner = aqr::shrunk_by({0, 0, 100, 50}, {1, 2, 3, 4}, aqr::layout_direction::left_to_right);
    CHECK(inner.x == 1);
    CHECK(inner.y == 2);
    CHECK(inner.width == 96);
    CHECK(inner.height == 44);
}

TEST_CASE("layout.stretch_is_independent_of_alignment") {
    const std::array items = {aqr::axis_constraints{.preferred = 10, .stretch = 1}, aqr::axis_constraints{.preferred = 10, .stretch = 3}};

    for (const auto alignment : {aqr::main_alignment::stretch, aqr::main_alignment::start, aqr::main_alignment::end, aqr::main_alignment::center, aqr::main_alignment::space_between, aqr::main_alignment::space_around, aqr::main_alignment::space_evenly}) {
        const auto places = aqr::arrange_along(items, 0, alignment, 100);
        CHECK(places[0].length == 30);
        CHECK(places[1].length == 70);
    }

    const std::array capped = {aqr::axis_constraints{.preferred = 10, .max = 20, .stretch = 1}};
    const auto end = aqr::arrange_along(capped, 0, aqr::main_alignment::end, 100);
    CHECK(end[0].start == 80);
    CHECK(end[0].length == 20);
}
