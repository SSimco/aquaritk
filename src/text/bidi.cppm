export module aqr.text:bidi;

import std;

namespace aqr {

/**
    automatic follows Unicode rules P2 and P3 for each paragraph. Without a strong character, it uses
    the fallback direction, which is left to right unless the caller gives another.
*/
export enum class text_direction {
    automatic,
    left_to_right,
    right_to_left,
};

namespace detail {

// These categories select the levels reset by Unicode rule L1.
enum class bidi_reset : std::uint8_t {
    none,
    // L1 resets whitespace and these controls before a separator or line end.
    trailing,
    // L1 always resets tabs and paragraph separators.
    separator,
};

// Unicode bidi levels count odd levels as right-to-left. These arrays index UTF-8 bytes.
struct bidi_levels {
    std::uint8_t base = 0;
    std::vector<std::uint8_t> levels;
    std::vector<bidi_reset> resets;

    bool right_to_left() const { return base % 2 == 1; }
};

export bidi_levels analyze_bidi(std::string_view text, text_direction direction, text_direction fallback = text_direction::left_to_right);

export struct bidi_run {
    std::size_t start = 0;
    std::size_t end = 0;
    std::uint8_t level = 0;

    bool right_to_left() const { return level % 2 == 1; }
};

export std::vector<std::uint8_t> line_levels(const bidi_levels& bidi, std::size_t start, std::size_t end);

export std::vector<bidi_run> visual_runs(const bidi_levels& bidi, std::size_t start, std::size_t end);

}

}

namespace aqr::detail {

std::vector<std::uint8_t> line_levels(const bidi_levels& bidi, std::size_t start, std::size_t end) {
    std::vector<std::uint8_t> result(bidi.levels.begin() + static_cast<std::ptrdiff_t>(start), bidi.levels.begin() + static_cast<std::ptrdiff_t>(end));
    const auto reset_before = [&](std::size_t offset) {
        while (offset > 0 && bidi.resets[start + offset - 1] == bidi_reset::trailing) {
            --offset;
            result[offset] = bidi.base;
        }
    };

    for (std::size_t offset = 0; offset < result.size(); ++offset) {
        if (bidi.resets[start + offset] == bidi_reset::separator) {
            result[offset] = bidi.base;
            reset_before(offset);
        }
    }

    reset_before(result.size());
    return result;
}

std::vector<bidi_run> visual_runs(const bidi_levels& bidi, std::size_t start, std::size_t end) {
    const std::vector<std::uint8_t> levels = line_levels(bidi, start, end);
    std::vector<bidi_run> runs;

    for (std::size_t offset = 0; offset < levels.size(); ++offset) {
        if (runs.empty() || runs.back().level != levels[offset]) {
            runs.push_back({.start = start + offset, .end = start + offset + 1, .level = levels[offset]});
        } else {
            runs.back().end = start + offset + 1;
        }
    }

    if (runs.empty()) {
        return runs;
    }

    const std::uint8_t highest = std::ranges::max(runs, {}, &bidi_run::level).level;
    std::uint8_t lowest = std::ranges::min(runs, {}, &bidi_run::level).level;

    if (lowest % 2 == 0) {
        ++lowest;
    }

    for (int level = highest; level >= lowest; --level) {
        for (auto first = runs.begin(); first != runs.end();) {
            if (first->level < level) {
                ++first;
                continue;
            }

            const auto last = std::find_if(first, runs.end(), [&](const bidi_run& run) { return run.level < level; });
            std::reverse(first, last);
            first = last;
        }
    }

    return runs;
}

}
