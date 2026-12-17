export module aqr.text:segment;

import std;

namespace aqr {

namespace detail {

enum class line_break : std::uint8_t {
    none,
    allowed,
    required,
};

std::vector<line_break> line_breaks(std::string_view text);

char32_t first_code_point(std::string_view text);

enum class sentence_break : std::uint8_t {
    other,
    cr,
    lf,
    extend,
    sep,
    format,
    sp,
    lower,
    upper,
    oletter,
    numeric,
    aterm,
    scontinue,
    sterm,
    close,
};

sentence_break sentence_break_of(char32_t code);

std::vector<std::size_t> sentence_breaks(std::string_view text);

}

/** Segments text into graphemes, words, and sentences. Offsets are UTF-8 byte positions. */
export class text_segments {
public:
    /** Represents empty text with one grapheme boundary at zero. */
    text_segments() = default;
    /** Computes the segment boundaries of the supplied UTF-8 text. */
    explicit text_segments(std::string_view text);

    /** Returns the ordered grapheme boundaries, including zero and the end of the text. */
    const std::vector<std::size_t>& boundaries() const { return graphemes_; }

    /** Tests whether a byte offset lies on a grapheme boundary. */
    bool is_boundary(std::size_t offset) const { return std::ranges::binary_search(graphemes_, offset); }

    /** Returns the nearest grapheme boundary at or before an offset. */
    std::size_t floor(std::size_t offset) const {
        const auto found = std::ranges::upper_bound(graphemes_, offset);
        return found == graphemes_.begin() ? 0 : *std::prev(found);
    }

    /** Returns the next grapheme boundary, or the end of the text. */
    std::size_t next(std::size_t offset) const {
        const auto found = std::ranges::upper_bound(graphemes_, offset);
        return found == graphemes_.end() ? graphemes_.back() : *found;
    }

    /** Returns the preceding grapheme boundary, or zero. */
    std::size_t previous(std::size_t offset) const {
        const auto found = std::ranges::lower_bound(graphemes_, offset);
        return found == graphemes_.begin() ? 0 : *std::prev(found);
    }

    /** Returns the next word end after the offset, or the end of the text. */
    std::size_t next_word_end(std::size_t offset) const {
        for (const word& part : words_) {
            if (part.is_word && part.end > offset) {
                return part.end;
            }
        }

        return graphemes_.back();
    }

    /** Returns the preceding word start, or zero. */
    std::size_t previous_word_start(std::size_t offset) const {
        for (const word& part : words_ | std::views::reverse) {
            if (part.is_word && part.start < offset) {
                return part.start;
            }
        }

        return 0;
    }

    /** Returns the half-open byte ranges of words, excluding the gaps between them. */
    std::vector<std::pair<std::size_t, std::size_t>> words() const {
        std::vector<std::pair<std::size_t, std::size_t>> result;

        for (const word& part : words_) {
            if (part.is_word) {
                result.emplace_back(part.start, part.end);
            }
        }

        return result;
    }

    /** Returns the half-open byte ranges of the sentences. */
    std::vector<std::pair<std::size_t, std::size_t>> sentences() const {
        std::vector<std::pair<std::size_t, std::size_t>> result;
        std::size_t start = 0;

        for (const std::size_t end : sentences_) {
            result.emplace_back(start, end);
            start = end;
        }

        return result;
    }

    /** Returns the byte range used for word selection at the offset, or an empty range for empty text. */
    std::pair<std::size_t, std::size_t> word_at(std::size_t offset) const {
        const auto found = std::ranges::find_if(words_, [&](const word& part) { return offset < part.end; });

        if (found == words_.end()) {
            return words_.empty() ? std::pair<std::size_t, std::size_t>{} : std::pair{words_.back().start, words_.back().end};
        }

        if (!found->is_word && found->start == offset && found != words_.begin() && std::prev(found)->is_word) {
            return {std::prev(found)->start, std::prev(found)->end};
        }

        return {found->start, found->end};
    }

private:
    struct word {
        std::size_t start = 0;
        std::size_t end = 0;
        bool is_word = false;
    };

    std::vector<std::size_t> graphemes_ = {0};
    std::vector<word> words_;
    std::vector<std::size_t> sentences_;
};

}
