module;

#include <graphemebreak.h>
#include <linebreak.h>
#include <wordbreak.h>

module aqr.text;

import std;

namespace aqr {

namespace detail {

void init_breaks() {
    [[maybe_unused]] static const bool initialized = [] {
        init_graphemebreak();
        init_wordbreak();
        init_linebreak();
        return true;
    }();
}

char32_t first_code_point(std::string_view text) {
    const auto byte = [&](std::size_t index) { return static_cast<char32_t>(static_cast<unsigned char>(text[index])); };
    const char32_t lead = byte(0);

    if (lead < 0x80 || text.size() < 2) {
        return lead;
    }

    if (lead < 0xe0) {
        return ((lead & 0x1f) << 6) | (byte(1) & 0x3f);
    }

    if (lead < 0xf0 || text.size() < 4) {
        return text.size() < 3 ? lead : ((lead & 0x0f) << 12) | ((byte(1) & 0x3f) << 6) | (byte(2) & 0x3f);
    }

    return ((lead & 0x07) << 18) | ((byte(1) & 0x3f) << 12) | ((byte(2) & 0x3f) << 6) | (byte(3) & 0x3f);
}

bool separates_words(char32_t value) {
    if (value < 0x80) {
        return !(std::isalnum(static_cast<int>(value)) != 0 || value == U'_');
    }

    constexpr std::array<std::pair<char32_t, char32_t>, 12> ranges = {{
        {0x0085, 0x0085},
        {0x00a0, 0x00a9},
        {0x00ab, 0x00b1},
        {0x00b4, 0x00b4},
        {0x00b6, 0x00b8},
        {0x00bb, 0x00bf},
        {0x00d7, 0x00d7},
        {0x00f7, 0x00f7},
        {0x1680, 0x1680},
        {0x2000, 0x206f},
        {0x3000, 0x3003},
        {0x3008, 0x3020},
    }};
    return std::ranges::any_of(ranges, [&](const auto& range) { return value >= range.first && value <= range.second; });
}

// Implements UAX #29 sentence boundaries. SB5 attaches Extend and Format characters to the
// preceding character.
std::vector<std::size_t> sentence_breaks(std::string_view text) {
    using enum sentence_break;
    struct unit {
        sentence_break value;
        std::size_t start;
    };
    std::vector<unit> units;

    for (std::size_t offset = 0; offset < text.size();) {
        const char32_t code = first_code_point(text.substr(offset));
        const auto lead = static_cast<unsigned char>(text[offset]);
        const std::size_t length = lead < 0x80 ? 1 : lead < 0xe0 ? 2
                                                 : lead < 0xf0   ? 3
                                                                 : 4;
        const sentence_break value = sentence_break_of(code);
        const bool attached = (value == extend || value == format) && !units.empty() && units.back().value != sep && units.back().value != cr && units.back().value != lf;

        if (!attached) {
            units.push_back({value, offset});
        }

        offset += std::min(length, text.size() - offset);
    }

    const auto separates = [](sentence_break value) { return value == sep || value == cr || value == lf; };
    const auto terminates = [](sentence_break value) { return value == aterm || value == sterm; };
    std::vector<std::size_t> result;

    for (std::size_t index = 1; index < units.size(); ++index) {
        const sentence_break before = units[index - 1].value;
        const sentence_break after = units[index].value;
        const auto breaks = [&] {
            if (before == cr && after == lf) {
                return false; // SB3
            }

            if (separates(before)) {
                return true; // SB4
            }

            if (before == aterm && after == numeric) {
                return false; // SB6
            }

            if (before == aterm && after == upper && index >= 2 && (units[index - 2].value == upper || units[index - 2].value == lower)) {
                return false; // SB7
            }

            std::size_t back = index;
            bool spaces = false;
            while (back > 0 && units[back - 1].value == sp) {
                --back;
                spaces = true;
            }
            while (back > 0 && units[back - 1].value == close) {
                --back;
            }

            if (back == 0 || !terminates(units[back - 1].value)) {
                return false; // SB998
            }

            if (units[back - 1].value == aterm) { // SB8
                std::size_t ahead = index;
                while (ahead < units.size() && !std::ranges::contains(std::array{oletter, upper, lower, sep, cr, lf, aterm, sterm}, units[ahead].value)) {
                    ++ahead;
                }

                if (ahead < units.size() && units[ahead].value == lower) {
                    return false;
                }
            }

            if (after == scontinue || terminates(after)) {
                return false; // SB8a
            }

            if (!spaces && (after == close || after == sp || separates(after))) {
                return false; // SB9
            }

            if (after == sp || separates(after)) {
                return false; // SB10
            }

            return true; // SB11
        };

        if (breaks()) {
            result.push_back(units[index].start);
        }
    }

    if (!text.empty()) {
        result.push_back(text.size());
    }

    return result;
}

std::vector<line_break> line_breaks(std::string_view text) {
    std::vector<line_break> result(text.size(), line_break::none);

    if (text.empty()) {
        return result;
    }

    init_breaks();
    std::vector<char> breaks(text.size());
    set_linebreaks_utf8(reinterpret_cast<const utf8_t*>(text.data()), text.size(), nullptr, breaks.data());

    for (const auto [kind, value] : std::views::zip(result, breaks)) {
        if (value == LINEBREAK_MUSTBREAK) {
            kind = line_break::required;
        } else if (value == LINEBREAK_ALLOWBREAK) {
            kind = line_break::allowed;
        }
    }

    result.back() = line_break::required;
    return result;
}

}

text_segments::text_segments(std::string_view text) {
    if (text.empty()) {
        return;
    }

    detail::init_breaks();
    const auto* data = reinterpret_cast<const utf8_t*>(text.data());
    std::vector<char> breaks(text.size());
    set_graphemebreaks_utf8(data, text.size(), nullptr, breaks.data());

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (breaks[index] == GRAPHEMEBREAK_BREAK) {
            graphemes_.push_back(index + 1);
        }
    }

    if (graphemes_.back() != text.size()) {
        graphemes_.push_back(text.size());
    }

    set_wordbreaks_utf8(data, text.size(), nullptr, breaks.data());
    std::size_t start = 0;

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (breaks[index] != WORDBREAK_BREAK || !is_boundary(index + 1)) {
            continue;
        }

        words_.push_back({start, index + 1, !detail::separates_words(detail::first_code_point(text.substr(start)))});
        start = index + 1;
    }

    if (start < text.size()) {
        words_.push_back({start, text.size(), !detail::separates_words(detail::first_code_point(text.substr(start)))});
    }

    // UAX #29 Extend characters can move sentence boundaries past a line break.
    for (const std::size_t end : detail::sentence_breaks(text)) {
        if (is_boundary(end) && (sentences_.empty() || sentences_.back() != end)) {
            sentences_.push_back(end);
        }
    }
}

}
