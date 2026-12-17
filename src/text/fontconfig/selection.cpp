module;

#include <fontconfig/fontconfig.h>

module aqr.text;

import std;
import :font_selection;

namespace aqr::detail {

class fontconfig_coverage final : public font_coverage {
public:
    explicit fontconfig_coverage(FcCharSet* charset) : charset_(FcCharSetCopy(charset)) {}
    ~fontconfig_coverage() override { FcCharSetDestroy(charset_); }

    bool contains(char32_t value) const override { return FcCharSetHasChar(charset_, value); }

private:
    FcCharSet* charset_;
};

using pattern_ptr = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>;

void request_style(FcPattern* pattern, const font_description& description) {
    FcPatternDel(pattern, FC_WEIGHT);
    FcPatternAddDouble(pattern, FC_WEIGHT, FcWeightFromOpenTypeDouble(description.weight.value));
    FcPatternDel(pattern, FC_SLANT);
    FcPatternAddInteger(pattern, FC_SLANT, description.italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
}

font_synthesis synthesis_of(FcPattern* prepared) {
    FcBool embolden = FcFalse;
    FcMatrix* matrix = nullptr;
    FcPatternGetBool(prepared, FC_EMBOLDEN, 0, &embolden);
    FcPatternGetMatrix(prepared, FC_MATRIX, 0, &matrix);
    return {.embolden = embolden == FcTrue, .slant = matrix ? static_cast<float>(matrix->xy) : 0.0f};
}

std::expected<font_selection, std::string> select_fonts(const font_description& description) {
    const std::string& family = description.family;
    const pattern_ptr pattern{FcNameParse(reinterpret_cast<const FcChar8*>(family.c_str())), FcPatternDestroy};

    if (!pattern) {
        return std::unexpected(std::format("Invalid font name {:?}", family));
    }

    request_style(pattern.get(), description);
    FcConfigSubstitute(nullptr, pattern.get(), FcMatchPattern);
    FcDefaultSubstitute(pattern.get());

    FcResult result = FcResultNoMatch;
    const pattern_ptr match{FcFontMatch(nullptr, pattern.get(), &result), FcPatternDestroy};

    if (!match) {
        return std::unexpected(std::format("Fontconfig found no font for {:?}", family));
    }

    FcChar8* path = nullptr;
    int index = 0;
    FcPatternGetString(match.get(), FC_FILE, 0, &path);
    FcPatternGetInteger(match.get(), FC_INDEX, 0, &index);
    const std::string file = path ? reinterpret_cast<const char*>(path) : "";

    if (file.empty()) {
        return std::unexpected(std::format("Fontconfig found no file for {:?}", family));
    }

    font_selection selected{
        .primary = {.file = file, .index = index, .coverage = {}, .weight = description.weight, .synthesis = synthesis_of(match.get())},
        .fallbacks = {},
    };
    const std::unique_ptr<FcFontSet, decltype(&FcFontSetDestroy)> sorted{
        FcFontSort(nullptr, pattern.get(), FcTrue, nullptr, &result), FcFontSetDestroy
    };

    if (!sorted) {
        return selected;
    }

    for (FcPattern* candidate : std::span(sorted->fonts, static_cast<std::size_t>(sorted->nfont))) {
        FcChar8* candidate_path = nullptr;
        int candidate_index = 0;
        FcCharSet* charset = nullptr;

        if (FcPatternGetString(candidate, FC_FILE, 0, &candidate_path) != FcResultMatch) {
            continue;
        }

        if (FcPatternGetCharSet(candidate, FC_CHARSET, 0, &charset) != FcResultMatch) {
            continue;
        }

        FcPatternGetInteger(candidate, FC_INDEX, 0, &candidate_index);
        std::string candidate_file = reinterpret_cast<const char*>(candidate_path);

        if (candidate_file == file && candidate_index == index) {
            continue;
        }

        const pattern_ptr prepared{FcFontRenderPrepare(nullptr, pattern.get(), candidate), FcPatternDestroy};
        selected.fallbacks.push_back({
            .file = std::move(candidate_file),
            .index = candidate_index,
            .coverage = std::make_shared<fontconfig_coverage>(charset),
            .weight = description.weight,
            .synthesis = prepared ? synthesis_of(prepared.get()) : font_synthesis{},
        });
    }

    return selected;
}

}
