export module aqr.text:shaper;

import std;
import :font;
import :bidi;

namespace aqr {

/**
    An offset can have two caret positions at direction changes or wraps. upstream selects the
    preceding character's trailing edge.
*/
export struct text_position {
    std::size_t offset = 0;
    bool upstream = false;
};

/** Compares byte offsets and affinity, so two caret positions at one offset can differ. */
export bool operator==(const text_position& left, const text_position& right) {
    return left.offset == right.offset && left.upstream == right.upstream;
}

/** A positioned glyph in a shaped run. */
export struct shaped_glyph {
    std::uint32_t id = 0;
    /** From the start of the line, in pixels, with y pointing down. */
    float x = 0;
    float y = 0;
    /** The byte offset in the text of the first character the glyph shows. */
    std::uint32_t cluster = 0;
};

/** Glyphs in one font and pixel size. Fallback glyphs can occupy another run. */
export struct shaped_run {
    aqr::font font;
    float pixel_size = 0;
    std::vector<shaped_glyph> glyphs;
};

/**
    Center places a box on the middle of the font's ascent and descent. Baseline puts its bottom
    on the baseline.
*/
export enum class inline_alignment {
    center,
    baseline,
};

/** Takes the place of a run's text, such as an inline image. In device pixels. */
export struct inline_box {
    float width = 0;
    float height = 0;
    inline_alignment alignment = inline_alignment::center;

    bool operator==(const inline_box&) const = default;
};

/**
    A range of text in one font and size. The next run starts at the end of this one. A run with a
    box shows the box instead of its text, and the line's height covers both the box and the font.
*/
export struct text_run {
    aqr::font font;
    float pixel_size = 0;
    std::size_t end = 0;
    std::optional<inline_box> box{};
};

/**
    A box in a line, at its run's offset from the start of the line. Ascent runs up from the
    baseline to its top.
*/
export struct shaped_box {
    std::size_t offset = 0;
    float x = 0;
    float ascent = 0;
    float width = 0;
    float height = 0;
};

/** In device pixels. Ascent runs up from the baseline, and the rest run down from it. */
export struct font_metrics {
    float ascent = 0;
    float descent = 0;
    float underline_offset = 0;
    float underline_thickness = 0;
    float strikeout_offset = 0;
    float strikeout_thickness = 0;
};

/** The metrics of a run's own font. Fallback fonts only add to the line's ascent and descent. */
export struct shaped_style {
    std::size_t start = 0;
    std::size_t end = 0;
    float pixel_size = 0;
    font_metrics metrics;
    std::optional<inline_box> box;
    float box_ascent = 0;
};

/** Measurements use device pixels. The first style sets pixel_size and the underline metrics. */
export struct shaped_text {
    float pixel_size = 0;
    /** In visual order, from left to right. */
    std::vector<shaped_run> runs;
    float width = 0;
    float ascent = 0;
    float descent = 0;
    float underline_offset = 0;
    float underline_thickness = 0;
    /** In logical order, with offsets from the start of the text. */
    std::vector<shaped_style> styles;
    std::vector<shaped_box> boxes;
    /**
        Caret entries correspond to UTF-8 bytes, plus one for the text end. Ligatures divide their
        width equally among bytes.
    */
    std::vector<float> carets = {0};
    /**
        Trailing edges use the same byte indices as carets. They are left of carets in right-to-left
        text.
    */
    std::vector<float> trailing = {0};
    bool right_to_left = false;
    bool mixed_direction = false;

    /** Returns the horizontal caret position in device pixels. */
    float caret(text_position position) const;
    /** Returns the horizontal spans covered by a half-open byte range, in visual order. */
    std::vector<std::pair<float, float>> extents(std::size_t start, std::size_t end) const;
};

/** Shapes UTF-8 text in one font and pixel size, resolving fallback fonts and reading direction. */
export shaped_text shape(const font& face, std::string_view text, float pixel_size, text_direction direction = text_direction::automatic, text_direction fallback = text_direction::left_to_right);

/** Runs must cover the text. An empty first run sets the metrics of empty text. */
export shaped_text shape(std::span<const text_run> runs, std::string_view text, text_direction direction = text_direction::automatic, text_direction fallback = text_direction::left_to_right);

/**
    Finds the visually nearest caret among the supplied UTF-8 byte boundaries.
    Pass stops in increasing order from zero through the text end.
*/
export text_position nearest_caret(const shaped_text& line, std::span<const std::size_t> stops, float x);

/** Finds the next caret to the left or right among the supplied byte stops, if any. */
export std::optional<text_position> visual_neighbor(const shaped_text& line, std::span<const std::size_t> stops, text_position from, bool right);

namespace detail {

struct shaped_item {
    struct glyph {
        std::uint32_t id = 0;
        float advance = 0;
        float x_offset = 0;
        float y_offset = 0;
        std::uint32_t cluster = 0;
    };

    aqr::font font;
    std::size_t start = 0;
    std::size_t end = 0;
    std::size_t style = 0;
    float ascent = 0;
    float descent = 0;
    bool right_to_left = false;
    std::vector<glyph> glyphs;
};

struct shaped_items {
    std::size_t size = 0;
    std::vector<shaped_style> styles;
    bidi_levels bidi;
    std::vector<shaped_item> items;
};

// Tabs keep their bidi positions even when shaped as spaces.
shaped_items shape_items(std::span<const text_run> runs, std::string_view text, text_direction direction, bool tabs_as_spaces = false, text_direction fallback = text_direction::left_to_right);

std::vector<float> logical_advances(const shaped_items& shaped);

export shaped_text lay_out(const shaped_items& shaped, std::size_t start, std::size_t end, std::span<const std::pair<std::size_t, float>> extra = {});

void join_spans(std::vector<std::pair<float, float>>& spans);
}

float shaped_text::caret(text_position position) const {
    const std::size_t offset = std::min(position.offset, carets.size() - 1);
    return position.upstream && offset > 0 ? trailing[offset - 1] : carets[offset];
}

std::vector<std::pair<float, float>> shaped_text::extents(std::size_t start, std::size_t end) const {
    std::vector<std::pair<float, float>> result;
    end = std::min(end, carets.size() - 1);

    for (std::size_t offset = start; offset < end; ++offset) {
        const float left = std::min(carets[offset], trailing[offset]);
        const float right = std::max(carets[offset], trailing[offset]);

        if (right > left) {
            result.emplace_back(left, right);
        }
    }

    detail::join_spans(result);
    return result;
}

shaped_text shape(const font& face, std::string_view text, float pixel_size, text_direction direction, text_direction fallback) {
    const std::array runs{text_run{.font = face, .pixel_size = pixel_size, .end = text.size()}};
    return shape(runs, text, direction, fallback);
}

shaped_text shape(std::span<const text_run> runs, std::string_view text, text_direction direction, text_direction fallback) {
    return detail::lay_out(detail::shape_items(runs, text, direction, false, fallback), 0, text.size());
}

namespace detail {

constexpr float caret_slack = 0.01f;

bool shows_upstream(const shaped_text& line, std::size_t offset) {
    return offset > 0 && offset < line.carets.size() && std::abs(line.trailing[offset - 1] - line.carets[offset]) > caret_slack;
}

}

text_position nearest_caret(const shaped_text& line, std::span<const std::size_t> stops, float x) {
    text_position result;
    float distance = std::numeric_limits<float>::infinity();

    for (const std::size_t stop : stops) {
        for (const bool upstream : {false, true}) {
            if (upstream && !detail::shows_upstream(line, stop)) {
                continue;
            }

            if (const float next = std::abs(line.caret({stop, upstream}) - x); next < distance) {
                distance = next;
                result = {stop, upstream};
            }
        }
    }

    return result;
}

std::optional<text_position> visual_neighbor(const shaped_text& line, std::span<const std::size_t> stops, text_position from, bool right) {
    const float x = line.caret(from);
    std::optional<std::size_t> found;
    float found_edge = 0;

    for (std::size_t index = 0; index + 1 < stops.size(); ++index) {
        const std::size_t first = stops[index];
        const std::size_t last = stops[index + 1];

        if (last > line.trailing.size() - 1) {
            break;
        }

        const float left = std::min(line.carets[first], line.trailing[last - 1]);
        const float right_edge = std::max(line.carets[first], line.trailing[last - 1]);

        if (right_edge - left <= detail::caret_slack) {
            continue;
        }

        if (right && left >= x - detail::caret_slack && (!found || left < found_edge)) {
            found = index;
            found_edge = left;
        } else if (!right && right_edge <= x + detail::caret_slack && (!found || right_edge > found_edge)) {
            found = index;
            found_edge = right_edge;
        }
    }

    if (!found) {
        return std::nullopt;
    }

    const std::size_t first = stops[*found];
    const std::size_t last = stops[*found + 1];
    const bool right_to_left = line.carets[first] > line.trailing[last - 1];

    if (right != right_to_left) {
        return text_position{last, detail::shows_upstream(line, last)};
    }

    return text_position{first, false};
}

}

namespace aqr::detail {

void join_spans(std::vector<std::pair<float, float>>& spans) {
    std::ranges::sort(spans);
    std::size_t kept = 0;

    for (const auto& span : spans) {
        if (kept > 0 && span.first <= spans[kept - 1].second + caret_slack) {
            spans[kept - 1].second = std::max(spans[kept - 1].second, span.second);
        } else {
            spans[kept++] = span;
        }
    }

    spans.resize(kept);
}

std::vector<float> logical_advances(const shaped_items& shaped) {
    std::vector<float> widths(shaped.size, 0);
    std::vector<bool> starts(shaped.size, false);

    for (const shaped_item& item : shaped.items) {
        for (const shaped_item::glyph& glyph : item.glyphs) {
            if (glyph.cluster < shaped.size) {
                widths[glyph.cluster] += glyph.advance;
                starts[glyph.cluster] = true;
            }
        }
    }

    for (std::size_t first = 0; first < shaped.size;) {
        std::size_t last = first + 1;
        while (last < shaped.size && !starts[last]) {
            ++last;
        }
        const float share = widths[first] / static_cast<float>(last - first);
        std::fill(widths.begin() + static_cast<std::ptrdiff_t>(first), widths.begin() + static_cast<std::ptrdiff_t>(last), share);
        first = last;
    }

    std::vector<float> result(shaped.size + 1, 0);

    for (std::size_t offset = 0; offset < shaped.size; ++offset) {
        result[offset + 1] = result[offset] + widths[offset];
    }

    return result;
}

shaped_text lay_out(const shaped_items& shaped, std::size_t start, std::size_t end, std::span<const std::pair<std::size_t, float>> extra) {
    end = std::min(end, shaped.size);
    start = std::min(start, end);
    shaped_text result;
    result.right_to_left = shaped.bidi.right_to_left();

    for (const shaped_style& style : shaped.styles) {
        const bool covers = start < end ? style.start < end && style.end > start : style.end > start || &style == &shaped.styles.back();

        if (!covers) {
            continue;
        }

        shaped_style& shown = result.styles.emplace_back(style);
        shown.start = std::max(style.start, start) - start;
        shown.end = std::min(style.end, end) - start;
        result.ascent = std::max(result.ascent, style.metrics.ascent);
        result.descent = std::max(result.descent, style.metrics.descent);

        if (start == end) {
            break;
        }
    }

    if (!result.styles.empty()) {
        const shaped_style& first = result.styles.front();
        result.pixel_size = first.pixel_size;
        result.underline_offset = first.metrics.underline_offset;
        result.underline_thickness = first.metrics.underline_thickness;
    }

    for (const shaped_item& item : shaped.items) {
        if (item.start < end && item.end > start) {
            result.ascent = std::max(result.ascent, item.ascent);
            result.descent = std::max(result.descent, item.descent);
        }
    }

    const std::size_t length = end - start;

    struct cluster_place {
        float left = std::numeric_limits<float>::infinity();
        float right = -std::numeric_limits<float>::infinity();
        bool right_to_left = false;
        bool found = false;
    };
    std::vector<cluster_place> clusters(length);
    const auto added = [&](std::size_t cluster) {
        const auto found = std::ranges::lower_bound(extra, cluster, {}, &std::pair<std::size_t, float>::first);
        return found != extra.end() && found->first == cluster ? found->second : 0.0f;
    };
    float pen = 0;

    for (const bidi_run& run : visual_runs(shaped.bidi, start, end)) {
        if (run.level != shaped.bidi.base) {
            result.mixed_direction = true;
        }

        auto first = std::ranges::upper_bound(shaped.items, run.start, {}, &shaped_item::end);
        auto last = std::ranges::lower_bound(first, shaped.items.end(), run.end, {}, &shaped_item::start);
        std::vector<const shaped_item*> shown;

        for (auto item = first; item != last; ++item) {
            shown.push_back(&*item);
        }

        if (run.right_to_left()) {
            std::ranges::reverse(shown);
        }

        for (const shaped_item* item : shown) {
            const auto place = [&](const shaped_item::glyph& glyph) {
                if (glyph.cluster < run.start || glyph.cluster >= run.end) {
                    return;
                }

                const std::size_t cluster = glyph.cluster - start;
                const float advance = glyph.advance + (clusters[cluster].found ? 0 : added(glyph.cluster));
                const shaped_style& style = shaped.styles[item->style];

                if (style.box) {
                    result.boxes.push_back({.offset = cluster, .x = pen, .ascent = style.box_ascent, .width = style.box->width, .height = style.box->height});
                } else {
                    if (result.runs.empty() || &result.runs.back().font.state() != &item->font.state() || result.runs.back().pixel_size != style.pixel_size) {
                        result.runs.push_back({.font = item->font, .pixel_size = style.pixel_size, .glyphs = {}});
                    }

                    result.runs.back().glyphs.push_back({
                        .id = glyph.id,
                        .x = pen + glyph.x_offset,
                        .y = glyph.y_offset,
                        .cluster = static_cast<std::uint32_t>(cluster),
                    });
                }

                cluster_place& extent = clusters[cluster];
                extent.left = std::min(extent.left, pen);
                extent.right = std::max(extent.right, pen + advance);
                extent.right_to_left = run.right_to_left();
                extent.found = true;
                pen += advance;
            };

            // Unicode L1 can reverse whitespace relative to its shaped run.
            if (item->right_to_left == run.right_to_left()) {
                std::ranges::for_each(item->glyphs, place);
            } else {
                std::ranges::for_each(item->glyphs | std::views::reverse, place);
            }
        }
    }

    result.width = pen;
    const float line_start = result.right_to_left ? pen : 0;
    result.carets.assign(length + 1, line_start);
    result.trailing.assign(length + 1, line_start);

    for (std::size_t first = 0; first < length;) {
        std::size_t last = first + 1;
        while (last < length && !clusters[last].found) {
            ++last;
        }

        if (const cluster_place& extent = clusters[first]; extent.found) {
            const float leading = extent.right_to_left ? extent.right : extent.left;
            const float trailing = extent.right_to_left ? extent.left : extent.right;
            const auto at = [&](std::size_t offset) {
                return leading + (trailing - leading) * static_cast<float>(offset - first) / static_cast<float>(last - first);
            };

            for (std::size_t offset = first; offset < last; ++offset) {
                result.carets[offset] = at(offset);
                result.trailing[offset] = at(offset + 1);
            }
        }

        first = last;
    }

    if (length > 0) {
        result.carets.back() = result.trailing[length - 1];
    }

    result.trailing.back() = result.carets.back();
    return result;
}

}
