#include <catch2/catch_test_macros.hpp>

#include "harness/harness.hpp"

import aqr.text;
import std;

#include "font_fixture.hpp"

TEST_CASE("text.shape_metrics") {
    const auto face = test_font();
    const aqr::shaped_text small = aqr::shape(face, "Hello", 14);
    CHECK(small.runs.size() == 1);
    CHECK(small.runs.front().glyphs.size() == 5);
    CHECK(small.width > 0);
    CHECK(small.ascent > 0);
    CHECK(small.descent >= 0);
}

TEST_CASE("text.underline_metrics") {
    const auto face = test_font();
    const aqr::shaped_text text = aqr::shape(face, "Hello", 20);
    CHECK(text.underline_offset > 0);
    CHECK(text.underline_offset < text.descent + text.underline_thickness);
    CHECK(text.underline_thickness > 0);
    CHECK(text.underline_thickness < text.ascent / 2);
    const aqr::paragraph lines(face, "Hello\nworld", 20);
    CHECK(std::ranges::all_of(lines.lines(), [&](const aqr::paragraph_line& line) {
        return line.text.underline_offset == text.underline_offset && line.text.underline_thickness == text.underline_thickness;
    }));
}

TEST_CASE("text.shape_scale") {
    const auto face = test_font();
    const aqr::shaped_text small = aqr::shape(face, "Hello", 14);
    const aqr::shaped_text large = aqr::shape(face, "Hello", 28);
    CHECK(large.width > small.width * 1.5f);
}

TEST_CASE("text.empty_text") {
    const auto face = test_font();
    CHECK(aqr::shape(face, "", 14).runs.empty());
}

TEST_CASE("text.glyph_rasterization") {
    const auto face = test_font();
    const aqr::shaped_text small = aqr::shape(face, "Hello", 14);
    const auto bitmap = face.rasterize(small.runs.front().glyphs.front().id, 14);
    CHECK(bitmap.has_value());

    if (bitmap) {
        CHECK(bitmap->width > 0);
        CHECK(bitmap->height > 0);
        CHECK(std::ranges::any_of(bitmap->coverage, [](std::uint8_t value) { return value > 0; }));
    }
}

TEST_CASE("text.font_cache") {
    const auto face = test_font();
    CHECK(&aqr::font::find("sans-serif")->state() == &face.state());
}

TEST_CASE("text.caret_positions") {
    const auto face = test_font();
    const aqr::shaped_text text = aqr::shape(face, "Hello", 14);
    CHECK(text.carets.size() == 6);
    CHECK(text.carets.front() == 0);
    CHECK(text.carets.back() == text.width);
    CHECK(std::ranges::is_sorted(text.carets));
    CHECK(text.carets[1] > 0);
    CHECK(text.carets[4] < text.width);
    CHECK(text.runs.front().glyphs[1].cluster == 1);
    CHECK((aqr::shape(face, "", 14).carets == std::vector<float>{0}));
}

TEST_CASE("text.caret_positions_multibyte") {
    const auto face = test_font();
    const aqr::shaped_text text = aqr::shape(face, "\u00e9e\u0301x", 14);
    CHECK(text.carets.size() == 7);
    CHECK(std::ranges::is_sorted(text.carets));
    CHECK(text.carets[2] > 0);
}

TEST_CASE("text.font_fallback") {
    const auto face = test_font();
    // System fonts can contain the star, so this test cannot require fallback.
    const aqr::shaped_text text = aqr::shape(face, "a\u2605b", 14);
    const auto glyphs = text.runs | std::views::transform(&aqr::shaped_run::glyphs) | std::views::join;
    CHECK(std::ranges::distance(glyphs) == 3);
    CHECK(std::ranges::is_sorted(text.carets));
    CHECK(text.carets.back() == text.width);

    if (text.runs.size() > 1) {
        CHECK(text.runs.size() == 3);
        CHECK(&text.runs[1].font.state() != &face.state());
        CHECK(&text.runs[2].font.state() == &face.state());
        CHECK(std::ranges::none_of(glyphs, [](const aqr::shaped_glyph& glyph) { return glyph.id == 0; }));
        CHECK(text.ascent >= aqr::shape(face, "ab", 14).ascent);
    }

    CHECK(aqr::shape(face, "\u2605\u0301", 14).runs.size() == 1);
}

TEST_CASE("text.grapheme_boundaries") {
    CHECK((aqr::text_segments("").boundaries() == std::vector<std::size_t>{0}));
    const aqr::text_segments segments("e\u0301\u00e9\U0001F1EB\U0001F1F7");
    CHECK((segments.boundaries() == std::vector<std::size_t>{0, 3, 5, 13}));
    CHECK(segments.next(0) == 3);
    CHECK(segments.next(1) == 3);
    CHECK(segments.next(13) == 13);
    CHECK(segments.previous(13) == 5);
    CHECK(segments.previous(4) == 3);
    CHECK(segments.previous(0) == 0);
    CHECK(segments.floor(4) == 3);
    CHECK(segments.is_boundary(5));
    CHECK(!segments.is_boundary(1));
}

TEST_CASE("text.word_boundaries") {
    const aqr::text_segments segments("one two, three");
    CHECK(segments.next_word_end(0) == 3);
    CHECK(segments.next_word_end(3) == 7);
    CHECK(segments.next_word_end(5) == 7);
    CHECK(segments.next_word_end(14) == 14);
    CHECK(segments.previous_word_start(14) == 9);
    CHECK(segments.previous_word_start(9) == 4);
    CHECK(segments.previous_word_start(5) == 4);
    CHECK(segments.previous_word_start(2) == 0);
    CHECK((segments.word_at(5) == std::pair<std::size_t, std::size_t>{4, 7}));
    CHECK((segments.word_at(3) == std::pair<std::size_t, std::size_t>{0, 3}));
    CHECK((segments.word_at(8) == std::pair<std::size_t, std::size_t>{8, 9}));
    CHECK((segments.word_at(14) == std::pair<std::size_t, std::size_t>{9, 14}));
}

TEST_CASE("text.sentence_boundaries") {
    using range = std::pair<std::size_t, std::size_t>;
    // UAX #29 has no abbreviation list, so it treats "Mr." as a sentence.
    CHECK((aqr::text_segments("Hi there. Mr. Smith paid 3.5 dollars. ok.").sentences() == std::vector<range>{{0, 10}, {10, 14}, {14, 41}}));
    CHECK((aqr::text_segments("Is it? Yes!\nNext").sentences() == std::vector<range>{{0, 7}, {7, 12}, {12, 16}}));
    CHECK((aqr::text_segments("one\r\ntwo").sentences() == std::vector<range>{{0, 5}, {5, 8}}));
    CHECK((aqr::text_segments("\"Go.\" Then \u4f60\u597d\u3002\u518d\u89c1").sentences() == std::vector<range>{{0, 6}, {6, 20}, {20, 26}}));
    CHECK(aqr::text_segments("").sentences().empty());
}

bool text_near(float left, float right) {
    return std::abs(left - right) < 0.5f;
}

TEST_CASE("text.paragraph_line_breaks") {
    const auto face = test_font();
    const aqr::paragraph empty(face, "", 14);
    CHECK(empty.lines().size() == 1);
    CHECK(empty.lines().front().start == 0);
    CHECK(empty.lines().front().end == 0);
    CHECK(empty.height() > 0);
    CHECK(empty.width() == 0);

    const aqr::paragraph text(face, "ab\ncd\r\nef\n", 14);
    CHECK(text.lines().size() == 4);
    const auto ranges = text.lines() | std::views::transform([](const aqr::paragraph_line& line) { return std::pair{line.start, line.end}; });
    CHECK((std::ranges::to<std::vector>(ranges) == std::vector<std::pair<std::size_t, std::size_t>>{{0, 2}, {3, 5}, {7, 9}, {10, 10}}));
    CHECK(std::ranges::none_of(text.lines(), &aqr::paragraph_line::wrapped));
    CHECK(text_near(text.height(), 4 * text.lines().front().height()));
    CHECK(text.lines()[1].top == text.lines().front().height());
    CHECK(text.lines()[1].text.runs.front().glyphs.front().cluster == 0);
}

TEST_CASE("text.paragraph_wrapping") {
    const auto face = test_font();
    const float first = aqr::shape(face, "one two", 14).width;
    aqr::paragraph text(face, "one two three", 14, {.max_width = first + 1});
    CHECK(text.lines().size() == 2);
    CHECK(text.lines()[0].start == 0);
    CHECK(text.lines()[0].end == 8);
    CHECK(text.lines()[0].wrapped);
    CHECK(text.lines()[1].start == 8);
    CHECK(text.lines()[1].end == 13);
    CHECK(!text.lines()[1].wrapped);
    CHECK(text_near(text.lines()[0].text.width, first));
    CHECK(text.lines()[1].text.carets.front() == 0);
    CHECK(text_near(text.min_width(), aqr::shape(face, "three", 14).width));

    text.wrap(std::nullopt);
    CHECK(text.lines().size() == 1);
    CHECK(text_near(text.width(), aqr::shape(face, "one two three", 14).width));
    text.wrap(0);
    CHECK(text.lines().size() > 3);

    CHECK(aqr::paragraph(face, "one     ", 14, {.max_width = aqr::shape(face, "one", 14).width + 1}).lines().size() == 1);
}

TEST_CASE("text.paragraph_justify") {
    const auto face = test_font();
    const aqr::shaped_text plain = aqr::shape(face, "one two three", 14);
    const float width = plain.width + 6;
    const aqr::paragraph text(face, "one two three four\nfive six", 14, {.max_width = width, .alignment = aqr::text_alignment::justify});
    REQUIRE(text.lines().size() == 3);
    const aqr::paragraph_line& first = text.lines()[0];
    REQUIRE(first.end == 14);
    CHECK(first.wrapped);
    CHECK(first.left == 0);
    CHECK(text_near(first.text.width, width));
    CHECK(text_near(first.text.carets[4], plain.carets[4] + 3));
    CHECK(text_near(first.text.carets[8], plain.carets[8] + 6));
    CHECK(text_near(first.text.carets[13], width));
    const auto three = std::ranges::find_if(first.text.runs.front().glyphs, [](const aqr::shaped_glyph& glyph) { return glyph.cluster == 8; });
    REQUIRE(three != first.text.runs.front().glyphs.end());
    CHECK(text_near(three->x, plain.carets[8] + 6));
    CHECK(text_near(text.caret({13, true}).x, width));

    CHECK(!text.lines()[1].wrapped);
    CHECK(text.lines()[1].text.width < width - 6);
    CHECK(!text.lines()[2].wrapped);
    CHECK(text.lines()[2].left == 0);

    const aqr::paragraph unplaced(face, "one two three four", 14, {.max_width = width, .justify = true});
    CHECK(text_near(unplaced.lines()[0].text.width, width));

    const aqr::paragraph indented(face, "  one two three four", 14, {.max_width = aqr::shape(face, "  one two three", 14).width + 6, .alignment = aqr::text_alignment::justify});
    const aqr::shaped_text indent = aqr::shape(face, "  one two three", 14);
    CHECK(text_near(indented.lines()[0].text.carets[2], indent.carets[2]));
    CHECK(text_near(indented.lines()[0].text.carets[6], indent.carets[6] + 3));

    const float word = aqr::shape(face, "abcdefgh", 14).width;
    const aqr::paragraph unbroken(face, "abcdefghabcdefgh", 14, {.max_width = word + 4, .alignment = aqr::text_alignment::justify});
    REQUIRE(unbroken.lines().size() == 2);
    CHECK(text_near(unbroken.lines()[0].text.width, word));

    const aqr::shaped_text hebrew = aqr::shape(face, "\u05d0\u05d1 \u05d2\u05d3", 14);
    const aqr::paragraph right_to_left(face, "\u05d0\u05d1 \u05d2\u05d3 \u05d4\u05d5", 14, {.max_width = hebrew.width + 6, .alignment = aqr::text_alignment::justify});
    REQUIRE(right_to_left.lines().size() == 2);
    CHECK(text_near(right_to_left.lines()[0].text.width, hebrew.width + 6));
    CHECK(text_near(right_to_left.caret({0, false}).x, hebrew.width + 6));
    CHECK(text_near(right_to_left.lines()[0].text.carets[9], 0));
    const aqr::paragraph_line& last = right_to_left.lines()[1];
    CHECK(text_near(last.left, hebrew.width + 6 - last.text.width));
}

TEST_CASE("text.paragraph_long_word") {
    const auto face = test_font();
    const float limit = aqr::shape(face, "abc", 14).width + 1;
    const aqr::paragraph text(face, "abcdefgh ij", 14, {.max_width = limit});
    CHECK(text.lines().size() >= 3);
    std::size_t next = 0;

    for (const aqr::paragraph_line& line : text.lines()) {
        CHECK(line.start == next);
        CHECK(line.end > line.start);
        CHECK(line.text.width <= limit);
        next = line.end;
    }

    CHECK(next == 11);
    CHECK(aqr::paragraph(face, "ab", 14, {.max_width = 1}).lines().size() == 2);
}

TEST_CASE("text.paragraph_carets") {
    const auto face = test_font();
    const aqr::paragraph text(face, "one two three", 14, {.max_width = aqr::shape(face, "one two", 14).width + 1});
    CHECK(text.line_index({8, false}) == 1);
    CHECK(text.line_index({8, true}) == 0);
    CHECK(text.caret({8, false}).x == 0);
    CHECK(text.caret({8, false}).y == text.lines()[1].top);
    CHECK(text.caret({8, true}).x > 0);
    CHECK(text.caret({8, true}).y == 0);
    CHECK(text.caret({8, true}).x <= *text.max_width());
    CHECK(text.line_index({4, true}) == 0);

    const float second = text.lines()[1].top + 1;
    CHECK((text.position_at({0, second}) == aqr::text_position{8, false}));
    CHECK((text.position_at({1000, 1}) == aqr::text_position{8, true}));
    CHECK((text.position_at({1000, second}) == aqr::text_position{13, false}));
    CHECK((text.position_at({-5, -5}) == aqr::text_position{0, false}));
    CHECK((text.position_at({1000, 1000}) == aqr::text_position{13, false}));
    CHECK(text.position_in_line(1, text.caret({10, false}).x + 0.1f).offset == 10);

    const aqr::paragraph blank(face, "ab\n\ncd", 14);
    CHECK((blank.position_in_line(1, 100) == aqr::text_position{3, false}));
    CHECK((blank.position_at({100, blank.lines()[1].top + 1}) == aqr::text_position{3, false}));
    CHECK((aqr::paragraph(face, "", 14).position_at({5, 5}) == aqr::text_position{0, false}));
}

TEST_CASE("text.paragraph_selection") {
    const auto face = test_font();
    const aqr::paragraph text(face, "ab\n\ncd", 14);
    CHECK(text.selection(1, 1).empty());
    const auto inside = text.selection(0, 2);
    CHECK(inside.size() == 1);
    CHECK(text_near(inside.front().width, text.lines().front().text.width));
    const auto across = text.selection(1, 6);
    CHECK(across.size() == 3);
    CHECK(across[1].x == 0);
    CHECK(across[1].width > 0);
    CHECK(across[1].y == text.lines()[1].top);
    CHECK(text_near(across[2].width, text.caret({6, false}).x));

    const aqr::paragraph wrapped(face, "one two", 14, {.max_width = aqr::shape(face, "one", 14).width + 1});
    CHECK(wrapped.selection(0, 7).size() == 2);
    CHECK(wrapped.selection(4, 7).size() == 1);
}

TEST_CASE("text.paragraph_tabs") {
    const auto face = test_font();
    const float space = aqr::shape(face, " ", 14).width;
    const aqr::paragraph text(face, "\tx\ty", 14, {.tab_size = 8});
    const auto& carets = text.lines().front().text.carets;
    CHECK(text_near(carets[1], 8 * space));
    CHECK(text_near(carets[3], 16 * space));
    CHECK(text.lines().front().text.runs.front().glyphs[1].x == carets[1]);
    CHECK(text.width() == carets[4]);
    CHECK(text_near(aqr::paragraph(face, "\t", 14, {.tab_size = 2}).width(), 2 * space));

    const float one = aqr::paragraph(face, "ab\tc", 14, {.tab_size = 8}).width();
    const aqr::paragraph wrapped(face, "ab\tc ab\tc", 14, {.max_width = one + space, .tab_size = 8});
    CHECK(wrapped.lines().size() == 2);
    const auto& first = wrapped.lines()[0].text;
    const auto& second = wrapped.lines()[1].text;
    CHECK(text_near(first.width, one));
    CHECK(text_near(second.width, one));
    CHECK(text_near(first.carets[3], 8 * space));
    CHECK(text_near(second.carets[3], 8 * space));
    CHECK(second.runs.front().glyphs[3].x == second.carets[3]);
}

bool same_layout(const aqr::paragraph& left, const aqr::paragraph& right) {
    if (left.lines().size() != right.lines().size() || left.width() != right.width() || left.min_width() != right.min_width()) {
        return false;
    }

    for (const auto& [one, other] : std::views::zip(left.lines(), right.lines())) {
        if (one.start != other.start || one.end != other.end || one.top != other.top || one.wrapped != other.wrapped ||
            one.text.width != other.text.width || one.text.carets != other.text.carets || one.text.runs.size() != other.text.runs.size()) {
            return false;
        }

        for (const auto& [run, again] : std::views::zip(one.text.runs, other.text.runs)) {
            if (run.glyphs.size() != again.glyphs.size()) {
                return false;
            }

            for (const auto& [glyph, match] : std::views::zip(run.glyphs, again.glyphs)) {
                if (glyph.id != match.id || glyph.x != match.x || glyph.cluster != match.cluster) {
                    return false;
                }
            }
        }
    }

    return true;
}

TEST_CASE("text.paragraph_reuse") {
    const auto face = test_font();
    const aqr::paragraph_options wrapping{.max_width = aqr::shape(face, "one two", 14).width + 1, .tab_size = 4};
    const aqr::paragraph before(face, "one two three\r\nab\tcd\n\nlast line", 14, wrapping);
    for (const std::string_view next : {
             "one two three\r\nab\tcd\n\nlast line",
             "ab\tcd\n\nlast line\nnew line",
             "zero\none two three\r\nab\tcd\nab\tcd\n\nlast line\n",
             "one two thre\r\nab\tcd",
             "",
         }) {
        const aqr::paragraph reused(face, next, 14, wrapping, before);
        CHECK(same_layout(reused, aqr::paragraph(face, next, 14, wrapping)));
        CHECK(reused.position_in_line(1, 1000).offset == aqr::paragraph(face, next, 14, wrapping).position_in_line(1, 1000).offset);
    }

    CHECK(same_layout(aqr::paragraph(face, "ab\tcd", 20, {}, before), aqr::paragraph(face, "ab\tcd", 20)));
    CHECK(same_layout(aqr::paragraph(face, "ab\tcd", 14, {.tab_size = 8}, before), aqr::paragraph(face, "ab\tcd", 14, {.tab_size = 8})));
    auto copy = before;
    copy.wrap(std::nullopt);
    CHECK(copy.lines().size() == 4);
    CHECK(before.lines().size() > 4);
}

TEST_CASE("text.shape_runs") {
    const auto face = test_font();
    const std::array runs{
        aqr::text_run{.font = face, .pixel_size = 14, .end = 2},
        aqr::text_run{.font = face, .pixel_size = 28, .end = 4},
    };
    const aqr::shaped_text text = aqr::shape(runs, "abcd");
    const aqr::shaped_text small = aqr::shape(face, "abcd", 14);
    const aqr::shaped_text large = aqr::shape(face, "cd", 28);
    CHECK(text.runs.size() == 2);
    CHECK(text.runs[0].pixel_size == 14);
    CHECK(text.runs[1].pixel_size == 28);
    CHECK(std::abs(text.width - (aqr::shape(face, "ab", 14).width + large.width)) < 0.5f);
    CHECK(text.ascent == large.ascent);
    CHECK(text.descent == large.descent);
    CHECK(text.pixel_size == 14);
    CHECK(text.underline_offset == small.underline_offset);
    CHECK(text.styles.size() == 2);
    CHECK(text.styles[0].end == 2);
    CHECK(text.styles[1].start == 2);
    CHECK(text.styles[1].end == 4);
    const aqr::font_metrics& metrics = text.styles[1].metrics;
    CHECK(metrics.ascent == large.ascent);
    CHECK(metrics.underline_thickness == large.underline_thickness);
    CHECK(metrics.strikeout_thickness > 0);
    CHECK(metrics.strikeout_offset < 0);
    CHECK(-metrics.strikeout_offset < metrics.ascent);

    const std::array empty{aqr::text_run{.font = face, .pixel_size = 28, .end = 0}, aqr::text_run{.font = face, .pixel_size = 14, .end = 0}};
    CHECK(aqr::shape(empty, "").ascent == large.ascent);

    CHECK_ABORTS((void)aqr::shape(runs, "abc"));
    CHECK_ABORTS((void)aqr::shape(std::span<const aqr::text_run>(), ""));
}

TEST_CASE("text.paragraph_runs") {
    const auto face = test_font();
    constexpr std::string_view text = "Title\n\nbody text that wraps below the title";
    const std::array runs{
        aqr::text_run{.font = face, .pixel_size = 14, .end = 0},
        aqr::text_run{.font = face, .pixel_size = 28, .end = 6},
        aqr::text_run{.font = face, .pixel_size = 14, .end = text.size()},
    };
    const aqr::paragraph lines(runs, text, {.max_width = aqr::shape(face, "Title", 28).width + 1});
    const float large = aqr::shape(face, "Title", 28).ascent;
    const float small = aqr::shape(face, "body", 14).ascent;
    CHECK(lines.lines().size() > 3);

    if (lines.lines().size() <= 3) {
        return;
    }

    CHECK(lines.lines()[0].text.ascent == large);
    CHECK(lines.lines()[1].text.ascent == small);
    CHECK(std::ranges::all_of(lines.lines() | std::views::drop(2), [&](const aqr::paragraph_line& line) { return line.text.ascent == small; }));
    CHECK(lines.lines()[1].top == lines.lines()[0].height());

    const std::array plain{aqr::text_run{.font = face, .pixel_size = 14, .end = text.size()}};
    const aqr::paragraph reused(plain, text, {}, lines);
    CHECK(same_layout(reused, aqr::paragraph(face, text, 14)));
}

TEST_CASE("text.inline_boxes") {
    const auto face = test_font();
    constexpr std::string_view text = "a\ufffcb";
    const auto runs = [&](aqr::inline_alignment alignment) {
        return std::array{
            aqr::text_run{.font = face, .pixel_size = 14, .end = 1, .box = std::nullopt},
            aqr::text_run{.font = face, .pixel_size = 14, .end = 4, .box = aqr::inline_box{.width = 20, .height = 30, .alignment = alignment}},
            aqr::text_run{.font = face, .pixel_size = 14, .end = 5, .box = std::nullopt},
        };
    };
    const auto centered_runs = runs(aqr::inline_alignment::center);
    const aqr::shaped_text centered = aqr::shape(centered_runs, text);
    const aqr::shaped_text plain = aqr::shape(face, "ab", 14);
    CHECK(std::abs(centered.width - (plain.width + 20)) < 0.5f);
    CHECK(centered.runs.size() == 1);
    CHECK(centered.runs.front().glyphs.size() == 2);
    CHECK(std::abs(centered.carets[4] - centered.carets[1] - 20) < 0.01f);
    CHECK(centered.boxes.size() == 1);

    if (!centered.boxes.empty()) {
        const aqr::shaped_box& box = centered.boxes.front();
        const float middle = (plain.ascent - plain.descent) / 2;
        CHECK(box.offset == 1);
        CHECK(std::abs(box.x - aqr::shape(face, "a", 14).width) < 0.01f);
        CHECK(box.width == 20);
        CHECK(box.height == 30);
        CHECK(std::abs(box.ascent - (middle + 15)) < 0.01f);
        CHECK(centered.ascent == std::max(plain.ascent, box.ascent));
        CHECK(std::abs(centered.descent - std::max(plain.descent, 30 - box.ascent)) < 0.01f);
    }

    const auto baseline_runs = runs(aqr::inline_alignment::baseline);
    const aqr::shaped_text baseline = aqr::shape(baseline_runs, text);
    CHECK((!baseline.boxes.empty() && baseline.boxes.front().ascent == 30 && baseline.ascent == std::max(plain.ascent, 30.0f) && baseline.descent == plain.descent));

    constexpr std::string_view two = "\ufffc\ufffc";
    const std::array boxes{
        aqr::text_run{.font = face, .pixel_size = 14, .end = 3, .box = aqr::inline_box{.width = 20, .height = 10}},
        aqr::text_run{.font = face, .pixel_size = 14, .end = 6, .box = aqr::inline_box{.width = 20, .height = 10}},
    };
    const aqr::paragraph wrapped(boxes, two, {.max_width = 30});
    CHECK(wrapped.lines().size() == 2);
    CHECK(wrapped.lines().back().text.boxes.size() == 1);
    CHECK(wrapped.lines().back().text.boxes.front().x == 0);
    CHECK(same_layout(aqr::paragraph(boxes, two, {}, wrapped), aqr::paragraph(boxes, two)));

    // At a right-to-left wrap, the box previously kept the horizontal offset from the trailing space.
    constexpr std::string_view hebrew = "\u05d0\ufffc \u05d1";
    const std::array hebrew_runs{
        aqr::text_run{.font = face, .pixel_size = 14, .end = 2, .box = std::nullopt},
        aqr::text_run{.font = face, .pixel_size = 14, .end = 5, .box = aqr::inline_box{.width = 20, .height = 10}},
        aqr::text_run{.font = face, .pixel_size = 14, .end = hebrew.size(), .box = std::nullopt},
    };
    const float first_width = aqr::paragraph(std::span(hebrew_runs).first(2), hebrew.substr(0, 5)).width();
    const aqr::paragraph right_to_left(hebrew_runs, hebrew, {.max_width = first_width + 1});
    REQUIRE(right_to_left.lines().size() == 2);
    const aqr::shaped_text& first = right_to_left.lines().front().text;
    REQUIRE(first.boxes.size() == 1);
    CHECK(first.right_to_left);
    CHECK(first.boxes.front().offset == 2);
    CHECK(std::abs(first.boxes.front().x - first.trailing[4]) < 0.01f);
    CHECK(std::abs(first.boxes.front().x + 20 - first.carets[2]) < 0.01f);
}

constexpr std::string_view mixed = "ab \u05d0\u05d1 cd";

TEST_CASE("text.bidi_levels") {
    using aqr::detail::bidi_run;
    const auto same_runs = [](const std::vector<bidi_run>& runs, std::vector<bidi_run> expected) {
        return std::ranges::equal(runs, expected, [](const bidi_run& one, const bidi_run& other) {
            return one.start == other.start && one.end == other.end && one.level == other.level;
        });
    };

    const auto ascii = aqr::detail::analyze_bidi("ab cd", aqr::text_direction::automatic);
    CHECK(ascii.base == 0);
    CHECK(std::ranges::all_of(ascii.levels, [](std::uint8_t level) { return level == 0; }));

    const auto left = aqr::detail::analyze_bidi(mixed, aqr::text_direction::automatic);
    CHECK(!left.right_to_left());
    CHECK((left.levels == std::vector<std::uint8_t>{0, 0, 0, 1, 1, 1, 1, 0, 0, 0}));
    CHECK(same_runs(aqr::detail::visual_runs(left, 0, mixed.size()), {{0, 3, 0}, {3, 7, 1}, {7, 10, 0}}));

    const auto right = aqr::detail::analyze_bidi("\u05d0\u05d1 ab", aqr::text_direction::automatic);
    CHECK(right.right_to_left());
    CHECK(same_runs(aqr::detail::visual_runs(right, 0, 7), {{5, 7, 2}, {0, 5, 1}}));

    const auto forced = aqr::detail::analyze_bidi("ab cd", aqr::text_direction::right_to_left);
    CHECK(forced.right_to_left());
    CHECK(forced.levels[2] == 2);
    CHECK((aqr::detail::line_levels(forced, 0, 3) == std::vector<std::uint8_t>{2, 2, 1}));
    CHECK(same_runs(aqr::detail::visual_runs(forced, 0, 3), {{2, 3, 1}, {0, 2, 2}}));
    const auto tabbed = aqr::detail::analyze_bidi("ab\tcd", aqr::text_direction::right_to_left);
    CHECK(same_runs(aqr::detail::visual_runs(tabbed, 0, 5), {{3, 5, 2}, {2, 3, 1}, {0, 2, 2}}));
    CHECK(aqr::detail::visual_runs(left, 4, 4).empty());
}

TEST_CASE("text.bidi_shaping") {
    const auto face = test_font();
    const aqr::shaped_text text = aqr::shape(face, mixed, 14);
    CHECK(text.mixed_direction);
    CHECK(!text.right_to_left);
    CHECK(text.carets.front() == 0);
    CHECK(text_near(text.carets.back(), text.width));
    CHECK(text.carets[3] > text.carets[5]);
    CHECK(text.carets[5] > text.carets[2]);
    CHECK(text_near(text.carets[3], text.carets[7]));
    std::vector<std::uint32_t> clusters;

    for (const aqr::shaped_run& run : text.runs) {
        for (const aqr::shaped_glyph& glyph : run.glyphs) {
            clusters.push_back(glyph.cluster);
        }
    }

    CHECK((clusters == std::vector<std::uint32_t>{0, 1, 2, 5, 3, 7, 8, 9}));
    CHECK(text.extents(3, 7).size() == 1);
    CHECK(text.extents(2, 8).size() == 1);
    const auto split = text.extents(1, 4);
    CHECK(split.size() == 2);
    CHECK(text_near(split[0].first, text.carets[1]));
    CHECK(text_near(split[0].second, text.trailing[2]));
    CHECK(text_near(split[1].second, text.carets[3]));

    const aqr::shaped_text hebrew = aqr::shape(face, "\u05d0\u05d1", 14);
    CHECK(hebrew.right_to_left);
    CHECK(!hebrew.mixed_direction);
    CHECK(text_near(hebrew.carets.front(), hebrew.width));
    CHECK(hebrew.carets.back() == 0);

    const aqr::shaped_text forced = aqr::shape(face, "abc", 14, aqr::text_direction::right_to_left);
    CHECK(forced.right_to_left);
    CHECK(forced.mixed_direction);
    CHECK(std::ranges::is_sorted(forced.carets));

    const aqr::shaped_text word = aqr::shape(face, "\u0633\u0644\u0627\u0645", 14);
    const aqr::shaped_text letter = aqr::shape(face, "\u0633", 14);

    if (!word.runs.empty() && !letter.runs.empty() && letter.runs.front().glyphs.front().id != 0) {
        CHECK(word.runs.back().glyphs.back().cluster == 0);
        CHECK(word.runs.back().glyphs.back().id != letter.runs.front().glyphs.front().id);
    }
}

TEST_CASE("text.bidi_carets") {
    const auto face = test_font();
    const aqr::shaped_text text = aqr::shape(face, mixed, 14);
    const std::vector<std::size_t> stops{0, 1, 2, 3, 5, 7, 8, 9, 10};

    for (const bool right : {true, false}) {
        aqr::text_position at{right ? 0uz : mixed.size(), false};
        std::vector<aqr::text_position> walked{at};

        while (const auto next = aqr::visual_neighbor(text, stops, at, right)) {
            CHECK((right ? text.caret(*next) > text.caret(at) + 0.1f : text.caret(*next) < text.caret(at) - 0.1f));
            at = *next;
            walked.push_back(at);
        }

        CHECK(walked.size() == 9);
        CHECK(at.offset == (right ? mixed.size() : 0));
    }

    const auto entered = aqr::visual_neighbor(text, stops, {2, false}, true);
    CHECK((entered && *entered == (aqr::text_position{3, true}) && text_near(text.caret(*entered), text.trailing[2])));
    CHECK((aqr::nearest_caret(text, stops, text.trailing[2] + 0.1f).offset == 3 || aqr::nearest_caret(text, stops, text.trailing[2] + 0.1f).offset == 7));
    CHECK((aqr::nearest_caret(text, stops, -5) == aqr::text_position{0, false}));
}

TEST_CASE("text.bidi_paragraph") {
    const auto face = test_font();
    const float first = aqr::shape(face, "\u05d0\u05d1", 14).width;
    const aqr::paragraph wrapped(face, "\u05d0\u05d1 \u05d2\u05d3", 14, {.max_width = first + 1});
    CHECK(wrapped.lines().size() == 2);
    CHECK(wrapped.lines()[0].text.right_to_left);
    CHECK(text_near(wrapped.lines()[0].text.width, first));
    CHECK(text_near(wrapped.caret({0, false}).x, first));
    CHECK(wrapped.caret({5, true}).x == 0);
    CHECK(wrapped.right_to_left({0, false}));

    const aqr::paragraph aligned(face, "\u05d0\u05d1\nab", 14, {.max_width = 100, .alignment = aqr::text_alignment::start});
    CHECK(text_near(aligned.lines()[0].left, 100 - first));
    CHECK(aligned.lines()[1].left == 0);
    CHECK(text_near(aligned.caret({0, false}).x, 100));
    const aqr::paragraph centered(face, "ab", 14, {.max_width = 100, .alignment = aqr::text_alignment::center});
    CHECK(centered.lines()[0].left == std::round((100 - centered.width()) / 2));
    CHECK(aqr::paragraph(face, "ab", 14, {.max_width = 100}).lines()[0].left == 0);

    const aqr::paragraph line(face, mixed, 14);
    CHECK(line.selection(1, 4).size() == 2);
    CHECK(line.selection(0, mixed.size()).size() == 1);

    const aqr::paragraph two(face, "ab\ncd", 14);
    CHECK((two.move_visually({2, false}, true) == aqr::text_position{3, false}));
    CHECK((two.move_visually({3, false}, false) == aqr::text_position{2, false}));
    CHECK((two.move_visually({5, false}, true) == aqr::text_position{5, false}));
    const aqr::paragraph right_lines(face, "\u05d0\n\u05d1", 14);
    CHECK((right_lines.move_visually({0, false}, true) == aqr::text_position{0, false}));
    CHECK((right_lines.move_visually({2, false}, false) == aqr::text_position{3, false}));

    const float space = aqr::shape(face, " ", 14).width;
    const aqr::paragraph tabs(face, "\u05d0\t\u05d1", 14, {.tab_size = 8});
    CHECK(text_near(tabs.width(), 8 * space + aqr::shape(face, "\u05d1", 14).width));
    CHECK(text_near(tabs.lines()[0].text.carets[2], tabs.width() - aqr::shape(face, "\u05d0", 14).width));

    const aqr::paragraph before(face, "ab", 14);
    const aqr::paragraph forced(face, "ab", 14, {.direction = aqr::text_direction::right_to_left}, before);
    CHECK(forced.lines()[0].text.right_to_left);
}

int ink(std::string_view text, const aqr::font_description& description) {
    const auto face = aqr::font::find(description);
    int total = 0;

    if (!face) {
        return total;
    }

    for (const aqr::shaped_run& run : aqr::shape(*face, text, 40).runs) {
        for (const aqr::shaped_glyph& glyph : run.glyphs) {
            if (const auto bitmap = run.font.rasterize(glyph.id, 40)) {
                total = std::ranges::fold_left(bitmap->coverage, total, std::plus{});
            }
        }
    }

    return total;
}

TEST_CASE("text.font_description_cache") {
    const auto face = test_font();
    CHECK(&aqr::font::find(aqr::font_description{.family = "sans-serif"})->state() == &face.state());
    const auto bold = aqr::font::find(aqr::font_description{.family = "sans-serif", .weight = aqr::font_weight::bold});
    CHECK((bold && &bold->state() != &face.state()));
    CHECK((bold && &aqr::font::find(aqr::font_description{.family = "sans-serif", .weight = aqr::font_weight::bold})->state() == &bold->state()));
}

// Wine Tahoma can supply small glyphs as monochrome bitmaps.
TEST_CASE("text.small_glyph_coverage") {
    const auto face = test_font();
    const auto shaped = aqr::shape(face, "H", 11);
    REQUIRE(!shaped.runs.empty());
    const auto& run = shaped.runs.front();
    const auto bitmap = run.font.rasterize(run.glyphs.front().id, 11);
    REQUIRE(bitmap.has_value());
    REQUIRE(!bitmap->coverage.empty());
    CHECK(std::ranges::max(bitmap->coverage) > 200);
}

TEST_CASE("text.font_weight") {
    const auto face = test_font();
    CHECK(ink("Hello", {.family = "sans-serif", .weight = aqr::font_weight::bold}) > ink("Hello", {.family = "sans-serif"}));
    CHECK(ink("Hello", {.family = "sans-serif", .weight = aqr::font_weight::light}) < ink("Hello", {.family = "sans-serif"}));
    const auto bold = aqr::font::find(aqr::font_description{.family = "sans-serif", .weight = aqr::font_weight::bold});
    CHECK(aqr::shape(*bold, "Hello", 40).width >= aqr::shape(face, "Hello", 40).width);
    CHECK(aqr::font_weight::normal == aqr::font_weight{});
    CHECK(aqr::font_weight::semi_bold < aqr::font_weight::bold);
    CHECK_ABORTS((void)aqr::font::find(aqr::font_description{.family = "sans-serif", .weight = {0}}));
    CHECK_ABORTS((void)aqr::font::find(aqr::font_description{.family = "sans-serif", .weight = {1001}}));
}

TEST_CASE("text.italic") {
    const auto face = test_font();
    const auto italic = aqr::font::find(aqr::font_description{.family = "sans-serif", .italic = true});
    CHECK((italic && &italic->state() != &face.state()));

    if (!italic) {
        return;
    }

    const auto upright_text = aqr::shape(face, "l", 40);
    const auto italic_text = aqr::shape(*italic, "l", 40);
    const auto upright = upright_text.runs.front().font.rasterize(upright_text.runs.front().glyphs.front().id, 40);
    const auto slanted = italic_text.runs.front().font.rasterize(italic_text.runs.front().glyphs.front().id, 40);
    CHECK((upright && slanted && slanted->width > upright->width));
}
