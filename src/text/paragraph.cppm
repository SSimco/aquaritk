export module aqr.text:paragraph;

import std;
import aqr.core;
import :font;
import :bidi;
import :shaper;
import :segment;

namespace aqr {

/**
    Start and end follow the reading direction. Justify stretches the spaces of wrapped lines to
    fill the width, and places the other lines at the start, as CSS's `text-align: justify` does.
*/
export enum class text_alignment {
    start,
    center,
    end,
    justify,
};

/** Width, reading direction, tab stops, and alignment for paragraph layout. */
export struct paragraph_options {
    /** The width uses device pixels. Without a width limit, only explicit line breaks split lines. */
    std::optional<float> max_width{};
    /** Tab spacing in font spaces, from the line start in its reading direction. */
    float tab_size = 4;
    text_direction direction = text_direction::automatic;
    /** The direction of an automatic paragraph without a strong character. */
    text_direction fallback = text_direction::left_to_right;
    /** An empty alignment leaves lines at the left so widgets can place them. */
    std::optional<text_alignment> alignment{};
    /** Stretches wrapped lines as a justify alignment does, without placing the lines. */
    bool justify = false;
};

/** One laid-out line and its shaped contents. */
export struct paragraph_line {
    /** UTF-8 byte offsets include spaces before a wrap but exclude line breaks. */
    std::size_t start = 0;
    std::size_t end = 0;
    /** From the top of the paragraph, in pixels. */
    float top = 0;
    bool wrapped = false;
    float left = 0;
    /** Spaces before a wrap extend beyond the line width on the trailing side. */
    shaped_text text;

    /** Returns the line extent in pixels from ascent through descent. */
    float height() const { return text.ascent + text.descent; }
    /** Returns the line baseline in pixels from the paragraph's top. */
    float baseline() const { return top + text.ascent; }
};

/** A shaped and wrapped paragraph. Measurements use device pixels. */
export class paragraph {
public:
    /** Creates a paragraph with no laid-out text. */
    paragraph() = default;
    /** Shapes and lays out a paragraph in one font. */
    paragraph(const font& face, std::string_view text, float pixel_size, const paragraph_options& options = {});
    /** Reuses unchanged text from the previous paragraph after an edit. */
    paragraph(const font& face, std::string_view text, float pixel_size, const paragraph_options& options, const paragraph& previous);
    /**
        Runs must cover the text. The first run, which may be empty, sets the tab stops and the
        width of a selected line break.
    */
    paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options = {});
    /** Lays out styled text after an edit, reusing unchanged shaping from the previous paragraph. */
    paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options, const paragraph& previous);

    /** Rewraps the existing text to a new width. An absent width keeps only explicit line breaks. */
    void wrap(std::optional<float> max_width);

    /** Returns the lines in top-to-bottom order. */
    const std::vector<paragraph_line>& lines() const { return lines_; }
    /** Returns the current wrapping width, if set. */
    std::optional<float> max_width() const { return max_width_; }
    /** Returns the width occupied by the widest line. */
    float width() const { return width_; }
    /** Returns the total line height, or zero when there are no lines. */
    float height() const { return lines_.empty() ? 0 : lines_.back().top + lines_.back().height(); }
    /** Returns the minimum width needed by the unbreakable content. */
    float min_width() const { return min_width_; }

    /** Finds the line containing the text position, using affinity at a wrap. */
    std::size_t line_index(text_position position) const;
    /** Returns the caret in paragraph coordinates. Spaces before a wrap cannot move it past the line width. */
    point caret(text_position position) const;
    /** Finds a text position from a horizontal coordinate on the specified line. */
    text_position position_in_line(std::size_t line, float x) const;
    /** Finds the text position nearest a point in paragraph coordinates. */
    text_position position_at(point target) const;
    /** Returns rectangles for the selected byte range. A selected line break adds a space to the selection. */
    std::vector<rect> selection(std::size_t start, std::size_t end) const;
    /** Moves the caret in visual order across characters and between lines. */
    text_position move_visually(text_position from, bool right) const;
    /** Reports whether the line containing the position reads right to left. */
    bool right_to_left(text_position position) const;

private:
    struct wrap_point {
        std::size_t offset = 0;
        std::size_t visible_end = 0;
    };

    struct block_shape {
        std::string text;
        std::vector<text_run> runs;
        std::size_t visible_end = 0;
        detail::shaped_items shaped;
        std::vector<float> advances;
        std::vector<wrap_point> wraps;
        std::vector<std::size_t> tabs;
        std::vector<std::size_t> graphemes;
        float min_width = 0;
    };

    struct block {
        std::size_t start = 0;
        std::size_t end = 0;
        std::shared_ptr<const block_shape> shape;

        std::size_t visible_end() const { return start + shape->visible_end; }
        float width(std::size_t from, std::size_t to) const { return shape->advances[std::max(to, from) - start] - shape->advances[from - start]; }
    };

    struct line_measure {
        line_measure(const block& part, std::size_t start, float tab_width);

        const block& part;
        std::size_t start;
        std::span<const std::size_t> tabs;
        std::vector<float> extra;

        float shift(std::size_t offset) const {
            const auto count = static_cast<std::size_t>(std::ranges::lower_bound(tabs, offset - part.start) - tabs.begin());
            return count == 0 ? 0 : extra[count - 1];
        }
        float width(std::size_t to) const { return part.width(start, to) + shift(to); }
    };

    paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options, const paragraph* previous);

    static std::shared_ptr<const block_shape> shape_block(std::vector<text_run> runs, std::string_view text, float tab_width, text_direction direction, text_direction fallback);

    float x_in(const paragraph_line& line, text_position position) const;
    text_position in_line(const paragraph_line& line, text_position relative) const;
    std::size_t fit_graphemes(const line_measure& line, std::size_t limit, float max_width) const;
    void add_line(const line_measure& line, std::size_t end, std::size_t visible_end, bool wrapped);
    void align_lines();
    static std::vector<std::size_t> justified_spaces(const block& part, std::size_t start, std::size_t visible_end);
    std::span<const std::size_t> stops(const paragraph_line& line) const;

    float tab_size_ = 0;
    text_direction direction_ = text_direction::automatic;
    text_direction fallback_ = text_direction::left_to_right;
    std::optional<text_alignment> alignment_;
    bool justify_ = false;
    std::vector<block> blocks_;
    std::vector<std::size_t> graphemes_;
    std::vector<paragraph_line> lines_;
    std::optional<float> max_width_;
    float width_ = 0;
    float min_width_ = 0;
    float space_width_ = 0;
    float tab_width_ = 0;
};

namespace detail {

// UAX #14 requires these line breaks.
std::size_t line_break_length(std::string_view text, std::size_t offset) {
    const std::string_view rest = text.substr(offset);

    if (rest.starts_with("\r\n")) {
        return 2;
    }

    if (rest.starts_with('\n') || rest.starts_with('\r') || rest.starts_with('\v') || rest.starts_with('\f')) {
        return 1;
    }

    if (rest.starts_with("\u0085")) {
        return 2;
    }

    if (rest.starts_with("\u2028") || rest.starts_with("\u2029")) {
        return 3;
    }

    return 0;
}

}

paragraph::line_measure::line_measure(const block& part, std::size_t start, float tab_width)
    : part(part), start(start), tabs(std::ranges::lower_bound(part.shape->tabs, start - part.start), part.shape->tabs.end()) {
    extra.reserve(tabs.size());
    float total = 0;

    for (const std::size_t tab : tabs) {
        const std::size_t offset = part.start + tab;
        const float before = part.width(start, offset) + total;
        const float stop = (std::floor(before / tab_width) + 1) * tab_width;
        total += stop - before - part.width(offset, offset + 1);
        extra.push_back(total);
    }
}

paragraph::paragraph(const font& face, std::string_view text, float pixel_size, const paragraph_options& options)
    : paragraph(std::array{text_run{.font = face, .pixel_size = pixel_size, .end = text.size()}}, text, options, nullptr) {}

paragraph::paragraph(const font& face, std::string_view text, float pixel_size, const paragraph_options& options, const paragraph& previous)
    : paragraph(std::array{text_run{.font = face, .pixel_size = pixel_size, .end = text.size()}}, text, options, &previous) {}

paragraph::paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options)
    : paragraph(runs, text, options, nullptr) {}

paragraph::paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options, const paragraph& previous)
    : paragraph(runs, text, options, &previous) {}

namespace detail {

bool same_runs(std::span<const text_run> left, std::span<const text_run> right) {
    return std::ranges::equal(left, right, [](const text_run& a, const text_run& b) {
        return &a.font.state() == &b.font.state() && a.pixel_size == b.pixel_size && a.end == b.end && a.box == b.box;
    });
}

std::vector<text_run> runs_between(std::span<const text_run> runs, std::size_t start, std::size_t end) {
    std::vector<text_run> result;
    auto run = std::ranges::upper_bound(runs, start, {}, &text_run::end);

    for (; run != runs.end(); ++run) {
        const std::size_t run_start = run == runs.begin() ? 0 : std::prev(run)->end;

        if (run_start >= end) {
            break;
        }

        result.push_back({.font = run->font, .pixel_size = run->pixel_size, .end = std::min(run->end, end) - start, .box = run->box});
    }

    if (result.empty()) {
        const text_run& found = run == runs.end() ? runs.back() : *run;
        result.push_back({.font = found.font, .pixel_size = found.pixel_size, .end = 0, .box = std::nullopt});
    }

    return result;
}

}

paragraph::paragraph(std::span<const text_run> runs, std::string_view text, const paragraph_options& options, const paragraph* previous)
    : tab_size_(options.tab_size),
      direction_(options.direction),
      fallback_(options.fallback),
      alignment_(options.alignment),
      justify_(options.justify || options.alignment == text_alignment::justify) {
    detail::require(!runs.empty() && runs.back().end == text.size() && std::ranges::is_sorted(runs, {}, &text_run::end), "Text runs must cover the text in order.");
    space_width_ = shape(runs.front().font, " ", runs.front().pixel_size).width;
    tab_width_ = space_width_ * options.tab_size;
    std::unordered_multimap<std::string_view, const block*> reusable;

    if (previous && previous->tab_width_ == tab_width_ && previous->tab_size_ == options.tab_size && previous->direction_ == options.direction &&
        previous->fallback_ == options.fallback) {
        reusable.reserve(previous->blocks_.size());

        for (const block& part : previous->blocks_) {
            reusable.emplace(part.shape->text, &part);
        }
    }

    const auto add_block = [&](std::size_t start, std::size_t end) {
        const std::string_view piece = text.substr(start, end - start);
        std::vector<text_run> piece_runs = detail::runs_between(runs, start, end);
        std::shared_ptr<const block_shape> shared;

        for (auto [found, last] = reusable.equal_range(piece); found != last; ++found) {
            if (detail::same_runs(found->second->shape->runs, piece_runs)) {
                shared = found->second->shape;
                break;
            }
        }

        if (!shared) {
            shared = shape_block(std::move(piece_runs), piece, tab_width_, direction_, fallback_);
        }

        if (!graphemes_.empty() && graphemes_.back() < start) {
            graphemes_.push_back(start);
        }

        for (const std::size_t boundary : shared->graphemes) {
            if (graphemes_.empty() || graphemes_.back() < start + boundary) {
                graphemes_.push_back(start + boundary);
            }
        }

        min_width_ = std::max(min_width_, shared->min_width);
        blocks_.push_back({.start = start, .end = end, .shape = std::move(shared)});
    };

    std::size_t start = 0;

    for (std::size_t index = 0; index < text.size();) {
        const std::size_t length = detail::line_break_length(text, index);

        if (length == 0) {
            ++index;
            continue;
        }

        add_block(start, index);
        index += length;
        start = index;
    }

    add_block(start, text.size());
    wrap(options.max_width);
}

std::shared_ptr<const paragraph::block_shape> paragraph::shape_block(std::vector<text_run> runs, std::string_view text, float tab_width, text_direction direction, text_direction fallback) {
    auto result = std::make_shared<block_shape>();
    result->text = text;
    result->runs = std::move(runs);
    result->visible_end = text.size();
    while (result->visible_end > 0 && (text[result->visible_end - 1] == ' ' || text[result->visible_end - 1] == '\t')) {
        --result->visible_end;
    }
    result->shaped = detail::shape_items(result->runs, text, direction, true, fallback);
    result->advances = detail::logical_advances(result->shaped);

    if (tab_width > 0) {
        for (std::size_t offset = 0; offset < text.size(); ++offset) {
            if (text[offset] == '\t') {
                result->tabs.push_back(offset);
            }
        }
    }

    result->graphemes = text_segments(text).boundaries();
    const auto breaks = detail::line_breaks(text);
    const block measured{.start = 0, .end = text.size(), .shape = result};
    std::size_t from = 0;

    for (std::size_t offset = 1; offset < text.size(); ++offset) {
        if (breaks[offset - 1] != detail::line_break::allowed) {
            continue;
        }

        std::size_t visible_end = offset;
        while (visible_end > 0 && (text[visible_end - 1] == ' ' || text[visible_end - 1] == '\t')) {
            --visible_end;
        }
        result->wraps.push_back({offset, visible_end});
        result->min_width = std::max(result->min_width, line_measure(measured, from, tab_width).width(visible_end));
        from = offset;
    }

    result->min_width = std::max(result->min_width, line_measure(measured, from, tab_width).width(text.size()));
    return result;
}

void paragraph::wrap(std::optional<float> max_width) {
    max_width_ = max_width;
    lines_.clear();
    width_ = 0;

    for (const block& part : blocks_) {
        std::size_t start = part.start;
        const auto& wraps = part.shape->wraps;
        auto next_wrap = wraps.begin();
        while (true) {
            const line_measure line(part, start, tab_width_);

            if (!max_width || line.width(part.visible_end()) <= *max_width) {
                add_line(line, part.end, part.end, false);
                break;
            }

            while (next_wrap != wraps.end() && part.start + next_wrap->offset <= start) {
                ++next_wrap;
            }
            auto fit = next_wrap;
            while (fit != wraps.end() && line.width(part.start + fit->visible_end) <= *max_width) {
                ++fit;
            }
            std::size_t end = 0;
            std::size_t visible_end = 0;

            if (fit != next_wrap) {
                end = part.start + std::prev(fit)->offset;
                visible_end = part.start + std::prev(fit)->visible_end;
            } else {
                end = visible_end = fit_graphemes(line, next_wrap == wraps.end() ? part.end : part.start + next_wrap->visible_end, *max_width);
            }

            if (end >= part.visible_end()) {
                add_line(line, part.end, part.end, false);
                break;
            }

            add_line(line, end, visible_end, true);
            start = end;
        }
    }

    align_lines();
}

std::size_t paragraph::fit_graphemes(const line_measure& line, std::size_t limit, float max_width) const {
    auto boundary = std::ranges::upper_bound(graphemes_, line.start);
    std::size_t result = boundary == graphemes_.end() ? line.part.end : std::min(*boundary, line.part.end);

    for (++boundary; boundary != graphemes_.end() && *boundary <= limit && line.width(*boundary) <= max_width; ++boundary) {
        result = *boundary;
    }

    return result;
}

void paragraph::add_line(const line_measure& measure, std::size_t end, std::size_t visible_end, bool wrapped) {
    const block& part = measure.part;
    const std::size_t start = measure.start;
    std::vector<std::pair<std::size_t, float>> extra;

    for (std::size_t index = 0; index < measure.tabs.size() && part.start + measure.tabs[index] < end; ++index) {
        extra.emplace_back(measure.tabs[index], measure.extra[index] - (index == 0 ? 0 : measure.extra[index - 1]));
    }

    float stretch = 0;

    if (justify_ && wrapped && max_width_) {
        const std::vector<std::size_t> spaces = justified_spaces(part, start, visible_end);
        stretch = *max_width_ - measure.width(visible_end);

        if (spaces.empty() || stretch <= 0) {
            stretch = 0;
        } else {
            for (const std::size_t space : spaces) {
                extra.emplace_back(space, stretch / static_cast<float>(spaces.size()));
            }

            std::ranges::sort(extra);
        }
    }

    paragraph_line line{
        .start = start,
        .end = end,
        .top = height(),
        .wrapped = wrapped,
        .left = 0,
        .text = detail::lay_out(part.shape->shaped, start - part.start, end - part.start, extra),
    };
    const float width = measure.width(visible_end) + stretch;

    if (const float hanging = line.text.width - width; line.text.right_to_left && hanging != 0) {
        for (shaped_run& run : line.text.runs) {
            for (shaped_glyph& glyph : run.glyphs) {
                glyph.x -= hanging;
            }
        }

        for (float& x : line.text.carets) {
            x -= hanging;
        }

        for (float& x : line.text.trailing) {
            x -= hanging;
        }

        for (shaped_box& box : line.text.boxes) {
            box.x -= hanging;
        }
    }

    line.text.width = width;
    width_ = std::max(width_, width);
    lines_.push_back(std::move(line));
}

// CSS justification stretches word separators while preserving indentation.
std::vector<std::size_t> paragraph::justified_spaces(const block& part, std::size_t start, std::size_t visible_end) {
    const std::string_view text = part.shape->text;
    const std::size_t stop = visible_end - part.start;
    std::size_t at = start - part.start;
    std::vector<std::size_t> result;

    while (at < stop && text[at] == ' ') {
        ++at;
    }

    for (; at < stop; ++at) {
        if (text[at] == ' ' || text.substr(at).starts_with("\u00a0")) {
            result.push_back(at);
        }
    }

    return result;
}

void paragraph::align_lines() {
    if (!alignment_) {
        return;
    }

    const float box = max_width_.value_or(width_);

    for (paragraph_line& line : lines_) {
        const float extra = box - line.text.width;
        text_alignment placed = *alignment_ == text_alignment::justify ? text_alignment::start : *alignment_;

        if (line.text.right_to_left && placed != text_alignment::center) {
            placed = placed == text_alignment::start ? text_alignment::end : text_alignment::start;
        }

        if (extra <= 0 || placed == text_alignment::start) {
            line.left = 0;
        } else {
            line.left = std::round(placed == text_alignment::center ? extra / 2 : extra);
        }
    }
}

std::span<const std::size_t> paragraph::stops(const paragraph_line& line) const {
    const auto first = std::ranges::lower_bound(graphemes_, line.start);
    const auto last = std::ranges::upper_bound(graphemes_, line.end);
    return {first, last};
}

std::size_t paragraph::line_index(text_position position) const {
    const auto found = std::ranges::upper_bound(lines_, position.offset, {}, &paragraph_line::start);
    std::size_t index = found == lines_.begin() ? 0 : static_cast<std::size_t>(found - lines_.begin()) - 1;

    if (position.upstream && index > 0 && lines_[index].start == position.offset && lines_[index - 1].wrapped) {
        --index;
    }

    return index;
}

point paragraph::caret(text_position position) const {
    if (lines_.empty()) {
        return {};
    }

    const paragraph_line& line = lines_[line_index(position)];
    return {x_in(line, position), line.top};
}

float paragraph::x_in(const paragraph_line& line, text_position position) const {
    const std::size_t offset = std::clamp(position.offset, line.start, line.end);
    const float x = line.left + line.text.caret({offset - line.start, position.upstream && offset > line.start});
    return line.wrapped && max_width_ ? std::min(std::max(x, 0.0f), *max_width_) : x;
}

text_position paragraph::position_at(point target) const {
    const auto found = std::ranges::upper_bound(lines_, target.y, {}, &paragraph_line::top);
    return position_in_line(found == lines_.begin() ? 0 : static_cast<std::size_t>(found - lines_.begin()) - 1, target.x);
}

text_position paragraph::position_in_line(std::size_t index, float x) const {
    if (lines_.empty()) {
        return {};
    }

    const paragraph_line& line = lines_[std::min(index, lines_.size() - 1)];
    text_position nearest{line.start, false};
    float distance = std::numeric_limits<float>::infinity();

    for (const std::size_t stop : stops(line)) {
        for (const bool upstream : {false, true}) {
            const text_position candidate = in_line(line, {stop - line.start, upstream});

            if (const float next = std::abs(x_in(line, candidate) - x); next < distance) {
                distance = next;
                nearest = candidate;
            }
        }
    }

    return nearest;
}

text_position paragraph::in_line(const paragraph_line& line, text_position relative) const {
    const std::size_t offset = line.start + relative.offset;

    if (offset == line.end && line.wrapped) {
        return {offset, true};
    }

    return {offset, relative.upstream && offset > line.start && detail::shows_upstream(line.text, relative.offset)};
}

std::vector<rect> paragraph::selection(std::size_t start, std::size_t end) const {
    std::vector<rect> result;

    if (start >= end) {
        return result;
    }

    for (std::size_t index = 0; index < lines_.size(); ++index) {
        const paragraph_line& line = lines_[index];

        if (line.end < start || line.start > end) {
            continue;
        }

        const std::size_t from = std::max(start, line.start);
        const std::size_t to = std::min(end, line.end);
        const bool selects_break = end > line.end && !line.wrapped && index + 1 < lines_.size();
        std::vector<std::pair<float, float>> spans;

        for (auto [left, right] : line.text.extents(from - line.start, to - line.start)) {
            left += line.left;
            right += line.left;

            if (line.wrapped && max_width_) {
                left = std::min(std::max(left, 0.0f), *max_width_);
                right = std::min(std::max(right, 0.0f), *max_width_);
            }

            if (right > left) {
                spans.emplace_back(left, right);
            }
        }

        if (selects_break) {
            const float x = x_in(line, {line.end, false});
            spans.emplace_back(line.text.right_to_left ? x - space_width_ : x, line.text.right_to_left ? x : x + space_width_);
        }

        detail::join_spans(spans);

        for (const auto [left, right] : spans) {
            result.push_back({left, line.top, right - left, line.height()});
        }
    }

    return result;
}

text_position paragraph::move_visually(text_position from, bool right) const {
    if (lines_.empty()) {
        return from;
    }

    const std::size_t index = line_index(from);
    const paragraph_line& line = lines_[index];
    const std::size_t offset = std::clamp(from.offset, line.start, line.end);
    std::vector<std::size_t> relative;

    for (const std::size_t stop : stops(line)) {
        relative.push_back(stop - line.start);
    }

    if (const auto next = visual_neighbor(line.text, relative, {offset - line.start, from.upstream && offset > line.start}, right)) {
        return in_line(line, *next);
    }

    if (right != line.text.right_to_left) {
        return index + 1 < lines_.size() ? text_position{lines_[index + 1].start, false} : from;
    }

    return index > 0 ? text_position{lines_[index - 1].end, lines_[index - 1].wrapped} : from;
}

bool paragraph::right_to_left(text_position position) const {
    return !lines_.empty() && lines_[line_index(position)].text.right_to_left;
}

}
