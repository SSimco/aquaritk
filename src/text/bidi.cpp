module;

#include <SheenBidi/SheenBidi.h>

module aqr.text;

import std;

namespace aqr::detail {

namespace {

struct algorithm_release {
    void operator()(SBAlgorithmRef algorithm) const { SBAlgorithmRelease(algorithm); }
};

struct paragraph_release {
    void operator()(SBParagraphRef paragraph) const { SBParagraphRelease(paragraph); }
};

bidi_reset reset_of(SBBidiType type) {
    switch (type) {
    case SBBidiTypeS:
    case SBBidiTypeB:
        return bidi_reset::separator;
    // X9 removes embedding controls and boundary neutrals, so L1 takes them with
    // the whitespace around them.
    case SBBidiTypeWS:
    case SBBidiTypeBN:
    case SBBidiTypeLRI:
    case SBBidiTypeRLI:
    case SBBidiTypeFSI:
    case SBBidiTypePDI:
    case SBBidiTypeLRE:
    case SBBidiTypeRLE:
    case SBBidiTypeLRO:
    case SBBidiTypeRLO:
    case SBBidiTypePDF:
        return bidi_reset::trailing;
    default:
        return bidi_reset::none;
    }
}

}

bidi_levels analyze_bidi(std::string_view text, text_direction direction, text_direction fallback) {
    const bool right_to_left = direction == text_direction::right_to_left || (direction == text_direction::automatic && fallback == text_direction::right_to_left);
    bidi_levels result{.base = static_cast<std::uint8_t>(right_to_left ? 1 : 0), .levels = {}, .resets = {}};
    const bool ascii = std::ranges::all_of(text, [](char value) { return static_cast<unsigned char>(value) < 0x80; });
    const bool strong = std::ranges::any_of(text, [](char value) { return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z'); }) &&
                        std::ranges::none_of(text, [](char value) { return value == '\n' || value == '\r' || (value >= 0x1C && value <= 0x1E); });

    if (ascii && (!right_to_left || (direction == text_direction::automatic && strong))) {
        result.base = 0;
        result.levels.assign(text.size(), 0);
        result.resets.assign(text.size(), bidi_reset::none);
        return result;
    }

    result.levels.assign(text.size(), result.base);
    result.resets.assign(text.size(), bidi_reset::none);

    if (text.empty()) {
        return result;
    }

    const SBCodepointSequence sequence{.stringEncoding = SBStringEncodingUTF8, .stringBuffer = text.data(), .stringLength = text.size()};
    const std::unique_ptr<const _SBAlgorithm, algorithm_release> algorithm(SBAlgorithmCreate(&sequence));

    if (!algorithm) {
        return result;
    }

    const SBBidiType* types = SBAlgorithmGetBidiTypesPtr(algorithm.get());

    for (std::size_t offset = 0; offset < text.size(); ++offset) {
        result.resets[offset] = reset_of(types[offset]);
    }

    const SBLevel automatic = fallback == text_direction::right_to_left ? SBLevelDefaultRTL : SBLevelDefaultLTR;
    const SBLevel base = direction == text_direction::automatic       ? automatic
                         : direction == text_direction::right_to_left ? 1
                                                                      : 0;

    for (std::size_t offset = 0; offset < text.size();) {
        const std::unique_ptr<const _SBParagraph, paragraph_release> paragraph(SBAlgorithmCreateParagraph(algorithm.get(), offset, text.size() - offset, base));

        if (!paragraph) {
            break;
        }

        const std::size_t length = SBParagraphGetLength(paragraph.get());

        if (offset == 0) {
            result.base = SBParagraphGetBaseLevel(paragraph.get());
        }

        std::copy_n(SBParagraphGetLevelsPtr(paragraph.get()), length, result.levels.begin() + static_cast<std::ptrdiff_t>(offset));

        if (length == 0) {
            break;
        }

        offset += length;
    }

    return result;
}

}
