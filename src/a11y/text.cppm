export module aqr.a11y:text;

import std;
import aqr.core;

namespace aqr::a11y {

/** Text offsets and hit-testing geometry for one displayed line. */
export struct text_line {
    /** Offsets count UTF-8 bytes. The range excludes the line break. */
    std::size_t start = 0;
    std::size_t end = 0;
    /** In the coordinates of the window that holds the text. */
    rect bounds;
    /** Caret x coordinates before each UTF-8 byte, plus the end position, in window coordinates. */
    std::vector<float> carets;
    /** Character end positions, parallel to carets. Empty uses the next caret position. */
    std::vector<float> trailing{};
};

/** Names and values follow ATK's text attributes, such as "weight" and "fg-color". */
export using text_attributes = std::vector<std::pair<std::string, std::string>>;

/** Holds the attributes that differ from the defaults. Text between runs has the defaults. */
export struct text_attribute_run {
    std::size_t start = 0;
    std::size_t end = 0;
    text_attributes attributes;

    bool operator==(const text_attribute_run&) const = default;
};

/**
    Text exposed to assistive technology, together with its selection, geometry, and attributes.
    Offsets use UTF-8 bytes and must lie on character boundaries.
*/
export struct text_content {
    std::string value;
    std::size_t caret = 0;
    std::size_t selection_start = 0;
    std::size_t selection_end = 0;
    bool multi_line = false;
    std::vector<text_line> lines{};
    /** Word ranges exclude spaces and punctuation between words. */
    std::vector<std::pair<std::size_t, std::size_t>> words{};
    /** Sentence ranges include the spaces after each sentence. */
    std::vector<std::pair<std::size_t, std::size_t>> sentences{};
    text_attributes default_attributes{};
    /** In order, without overlaps. */
    std::vector<text_attribute_run> attribute_runs{};
};

/** The attributes at an offset, empty between runs, and the range that has them. */
export struct attribute_range {
    const text_attributes* attributes = nullptr;
    std::size_t start = 0;
    std::size_t end = 0;
};

/**
    Finds the attribute run at a UTF-8 byte offset. Between runs the result gives the extent of the default attributes.
*/
export attribute_range attributes_at(const text_content& text, std::size_t offset) {
    offset = std::min(offset, text.value.size());
    const auto& runs = text.attribute_runs;
    const auto after = std::ranges::upper_bound(runs, offset, {}, &text_attribute_run::start);

    if (after != runs.begin() && offset < std::prev(after)->end) {
        const text_attribute_run& run = *std::prev(after);
        return {.attributes = &run.attributes, .start = run.start, .end = run.end};
    }

    return {
        .attributes = nullptr,
        .start = after == runs.begin() ? 0 : std::prev(after)->end,
        .end = after == runs.end() ? text.value.size() : after->start,
    };
}

/** Shifts the line bounds and caret positions by `offset` without changing the text. */
export void translate(text_content& text, point offset) {
    for (auto& line : text.lines) {
        line.bounds.x += offset.x;
        line.bounds.y += offset.y;

        for (float& caret : line.carets) {
            caret += offset.x;
        }

        for (float& edge : line.trailing) {
            edge += offset.x;
        }
    }
}

/** The unit used to query a range of accessible text. */
export enum class text_unit {
    character,
    word,
    sentence,
    line,
    paragraph,
};

bool continuation_byte(char value) { return (static_cast<unsigned char>(value) & 0xc0) == 0x80; }

/** Moves a UTF-8 byte offset back to the containing character's first byte, or clamps it to the string end. */
export std::size_t character_start(std::string_view text, std::size_t offset) {
    offset = std::min(offset, text.size());
    while (offset > 0 && offset < text.size() && continuation_byte(text[offset])) {
        --offset;
    }
    return offset;
}

/** Finds the first byte after the character at the offset. Returns the string end when there is no next character. */
export std::size_t next_character(std::string_view text, std::size_t offset) {
    if (offset >= text.size()) {
        return text.size();
    }

    ++offset;
    while (offset < text.size() && continuation_byte(text[offset])) {
        ++offset;
    }
    return offset;
}

/** Converts a byte offset on a UTF-8 character boundary to a Unicode code point count. */
export std::size_t character_offset(std::string_view text, std::size_t offset) {
    offset = std::min(offset, text.size());
    return static_cast<std::size_t>(std::ranges::count_if(text.substr(0, offset), [](char value) { return !continuation_byte(value); }));
}

/** Converts a Unicode code point count to a UTF-8 byte offset, clamping it to the string end. */
export std::size_t byte_offset(std::string_view text, std::size_t characters) {
    std::size_t offset = 0;

    for (; characters > 0 && offset < text.size(); --characters) {
        offset = next_character(text, offset);
    }

    return offset;
}

/** Decodes a Unicode code point beginning at the byte offset. Returns zero at or past the end. */
export char32_t character_at(std::string_view text, std::size_t offset) {
    if (offset >= text.size()) {
        return 0;
    }

    const auto first = static_cast<unsigned char>(text[offset]);
    const std::size_t length = next_character(text, offset) - offset;
    const std::size_t expected = first < 0x80 ? 1 : first >= 0xf0 ? 4
                                                : first >= 0xe0   ? 3
                                                : first >= 0xc0   ? 2
                                                                  : 0;

    if (expected != length) {
        return U'\ufffd';
    }

    if (length == 1) {
        return first;
    }

    char32_t result = first & (0x7f >> length);

    for (std::size_t index = 1; index < length; ++index) {
        result = (result << 6) | (static_cast<unsigned char>(text[offset + index]) & 0x3f);
    }

    return result;
}

/** Returns the UTF-8 byte range for the requested unit at the offset. Word ranges end at the next word's start. */
export std::pair<std::size_t, std::size_t> unit_at(const text_content& text, std::size_t offset, text_unit unit) {
    const std::string_view value = text.value;
    offset = character_start(value, offset);
    switch (unit) {
    case text_unit::character:
        return {offset, next_character(value, offset)};
    case text_unit::word: {
        std::size_t start = 0;
        std::size_t end = value.size();

        for (const auto& [word_start, word_end] : text.words) {
            if (word_start <= offset) {
                start = word_start;
            } else {
                end = word_start;
                break;
            }
        }

        return {start, end};
    }
    case text_unit::line: {
        const auto& lines = text.lines;

        if (lines.empty()) {
            return {0, value.size()};
        }

        std::size_t index = 0;
        while (index + 1 < lines.size() && lines[index + 1].start <= offset) {
            ++index;
        }
        return {lines[index].start, index + 1 < lines.size() ? lines[index + 1].start : value.size()};
    }
    case text_unit::sentence:

        for (const auto& [start, end] : text.sentences) {
            if (offset < end || end == value.size()) {
                return {start, end};
            }
        }

        [[fallthrough]];
    case text_unit::paragraph: {
        const std::size_t before = offset == 0 ? std::string_view::npos : value.rfind('\n', offset - 1);
        const std::size_t after = value.find('\n', offset);
        return {before == std::string_view::npos ? 0 : before + 1, after == std::string_view::npos ? value.size() : after + 1};
    }
    }
    return {offset, offset};
}

const text_line* line_at(const text_content& text, std::size_t offset) {
    const text_line* found = nullptr;

    for (const auto& line : text.lines) {
        if (line.start > offset) {
            break;
        }

        found = &line;
    }

    return found;
}

/** Finds the character rectangle in window coordinates. Returns an empty result when line geometry is unavailable. */
export std::optional<rect> character_bounds(const text_content& text, std::size_t offset) {
    offset = character_start(text.value, offset);
    const text_line* line = line_at(text, offset);

    if (!line || line->carets.size() != line->end - line->start + 1) {
        return std::nullopt;
    }

    const auto caret = [&](std::size_t at) { return line->carets[std::clamp(at, line->start, line->end) - line->start]; };
    const float left = caret(offset);
    float right = left;

    if (offset < line->end) {
        const std::size_t last = next_character(text.value, offset) - 1;
        right = line->trailing.size() == line->carets.size() ? line->trailing[std::clamp(last, line->start, line->end) - line->start] : caret(last + 1);
    }
    return rect{std::min(left, right), line->bounds.y, std::abs(right - left), line->bounds.height};
}

/**
    Finds the bounding rectangle of the characters in a half-open byte range. An empty result has no measured characters.
*/
export std::optional<rect> range_bounds(const text_content& text, std::size_t start, std::size_t end) {
    std::optional<rect> result;

    for (std::size_t offset = character_start(text.value, start); offset < end; offset = next_character(text.value, offset)) {
        const auto bounds = character_bounds(text, offset);

        if (!bounds) {
            continue;
        }

        if (!result) {
            result = bounds;
            continue;
        }

        const float left = std::min(result->x, bounds->x);
        const float top = std::min(result->y, bounds->y);
        const float right = std::max(result->x + result->width, bounds->x + bounds->width);
        const float bottom = std::max(result->y + result->height, bounds->y + bounds->height);
        result = rect{left, top, right - left, bottom - top};
    }

    return result;
}

/** Returns the UTF-8 byte offset of the character at a window position, if one is hit. */
export std::optional<std::size_t> offset_at(const text_content& text, point position) {
    for (const auto& line : text.lines) {
        if (position.y < line.bounds.y || position.y >= line.bounds.y + line.bounds.height) {
            continue;
        }

        if (line.carets.size() != line.end - line.start + 1) {
            return std::nullopt;
        }

        for (std::size_t offset = line.start; offset < line.end; offset = next_character(text.value, offset)) {
            if (const auto bounds = character_bounds(text, offset); bounds && position.x >= bounds->x && position.x < bounds->x + bounds->width) {
                return offset;
            }
        }

        return std::nullopt;
    }

    return std::nullopt;
}

}
