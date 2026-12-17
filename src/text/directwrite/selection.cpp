module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <dwrite_3.h>
#include <wrl/client.h>

module aqr.text;

import std;
import :font_selection;

namespace aqr::detail {

namespace {

using Microsoft::WRL::ComPtr;

// DirectWrite applies this shear only for synthetic oblique faces.
constexpr float synthetic_slant = 0.2f;

// CSS's generic families, mapped to the fonts that every Windows 10 or later system has.
constexpr std::array<std::pair<std::string_view, std::wstring_view>, 7> generic_families = {{
    {"sans-serif", L"Segoe UI"},
    {"system-ui", L"Segoe UI"},
    {"serif", L"Times New Roman"},
    {"monospace", L"Consolas"},
    {"cursive", L"Comic Sans MS"},
    {"fantasy", L"Impact"},
    {"emoji", L"Segoe UI Emoji"},
}};

// Wine can lack Segoe UI. The collection first font can be a symbol font.
constexpr std::array<std::wstring_view, 3> default_families = {L"Segoe UI", L"Arial", L"Tahoma"};

constexpr std::array<std::wstring_view, 22> preferred_fallbacks = {
    L"Segoe UI",
    L"Segoe UI Symbol",
    L"Segoe UI Emoji",
    L"Segoe UI Historic",
    L"Microsoft YaHei UI",
    L"Microsoft JhengHei UI",
    L"Yu Gothic UI",
    L"Malgun Gothic",
    L"Nirmala UI",
    L"Leelawadee UI",
    L"Ebrima",
    L"Gadugi",
    L"Myanmar Text",
    L"Javanese Text",
    L"Mongolian Baiti",
    L"Microsoft Himalaya",
    L"Microsoft Yi Baiti",
    L"Sylfaen",
    L"Cambria Math",
    L"Tahoma",
    L"Arial",
    L"SimSun-ExtB",
};

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string narrow(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
    return result;
}

class directwrite_coverage final : public font_coverage {
public:
    explicit directwrite_coverage(ComPtr<IDWriteFont> font) : font_(std::move(font)) {}

    bool contains(char32_t value) const override {
        BOOL exists = FALSE;
        return SUCCEEDED(font_->HasCharacter(static_cast<UINT32>(value), &exists)) && exists;
    }

private:
    ComPtr<IDWriteFont> font_;
};

IDWriteFactory* factory() {
    static const ComPtr<IDWriteFactory> shared = [] {
        ComPtr<IDWriteFactory> created;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(created.GetAddressOf()));
        return created;
    }();
    return shared.Get();
}

std::optional<std::string> path_of(IDWriteFontFile* file) {
    const void* key = nullptr;
    UINT32 key_size = 0;
    ComPtr<IDWriteFontFileLoader> loader;
    ComPtr<IDWriteLocalFontFileLoader> local;

    if (FAILED(file->GetReferenceKey(&key, &key_size)) || FAILED(file->GetLoader(&loader)) || FAILED(loader.As(&local))) {
        return std::nullopt;
    }

    UINT32 length = 0;

    if (FAILED(local->GetFilePathLengthFromKey(key, key_size, &length))) {
        return std::nullopt;
    }

    std::wstring path(length + 1, L'\0');

    if (FAILED(local->GetFilePathFromKey(key, key_size, path.data(), length + 1))) {
        return std::nullopt;
    }

    path.resize(length);
    return narrow(path);
}

std::optional<std::pair<std::string, int>> file_of(IDWriteFont* font) {
    // DirectWrite face references identify files without loading faces.
    ComPtr<IDWriteFont3> referenced;
    ComPtr<IDWriteFontFaceReference> reference;
    ComPtr<IDWriteFontFile> file;

    if (SUCCEEDED(font->QueryInterface(IID_PPV_ARGS(&referenced))) && SUCCEEDED(referenced->GetFontFaceReference(&reference)) &&
        SUCCEEDED(reference->GetFontFile(&file))) {
        auto path = path_of(file.Get());
        return path ? std::optional(std::pair{std::move(*path), static_cast<int>(reference->GetFontFaceIndex())}) : std::nullopt;
    }

    ComPtr<IDWriteFontFace> face;

    if (FAILED(font->CreateFontFace(&face))) {
        return std::nullopt;
    }

    UINT32 count = 0;
    face->GetFiles(&count, nullptr);

    // FreeType cannot open a multi-file face through one file path.
    if (count != 1) {
        return std::nullopt;
    }

    face->GetFiles(&count, &file);
    auto path = path_of(file.Get());
    return path ? std::optional(std::pair{std::move(*path), static_cast<int>(face->GetIndex())}) : std::nullopt;
}

font_synthesis synthesis_of(IDWriteFont* font) {
    const DWRITE_FONT_SIMULATIONS simulations = font->GetSimulations();
    return {
        .embolden = (simulations & DWRITE_FONT_SIMULATIONS_BOLD) != 0,
        .slant = (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) != 0 ? synthetic_slant : 0.0f,
    };
}

ComPtr<IDWriteFont> matching_font(IDWriteFontFamily* family, const font_description& description) {
    ComPtr<IDWriteFont> font;
    family->GetFirstMatchingFont(
        static_cast<DWRITE_FONT_WEIGHT>(std::clamp(description.weight.value, 1, 999)), DWRITE_FONT_STRETCH_NORMAL,
        description.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, &font
    );
    return font;
}

std::optional<UINT32> find_family(IDWriteFontCollection* collection, std::wstring_view name) {
    UINT32 index = 0;
    BOOL exists = FALSE;

    if (FAILED(collection->FindFamilyName(std::wstring(name).c_str(), &index, &exists)) || !exists) {
        return std::nullopt;
    }

    return index;
}

std::wstring family_request(const std::string& family) {
    for (const auto& [generic, actual] : generic_families) {
        if (family == generic) {
            return std::wstring(actual);
        }
    }

    return widen(family);
}

}

std::expected<font_selection, std::string> select_fonts(const font_description& description) {
    IDWriteFactory* shared = factory();

    if (!shared) {
        return std::unexpected("Can't create a DirectWrite factory");
    }

    ComPtr<IDWriteFontCollection> collection;

    if (FAILED(shared->GetSystemFontCollection(&collection, FALSE))) {
        return std::unexpected("Can't list the system's fonts");
    }

    auto primary_index = find_family(collection.Get(), family_request(description.family));

    for (const std::wstring_view fallback : default_families) {
        if (!primary_index) {
            primary_index = find_family(collection.Get(), fallback);
        }
    }

    if (!primary_index && collection->GetFontFamilyCount() > 0) {
        primary_index = 0;
    }

    std::optional<font_selection> selected;
    std::set<std::pair<std::string, int>> chosen;
    const auto source_of = [&](UINT32 index) -> std::optional<font_source> {
        ComPtr<IDWriteFontFamily> family;

        if (FAILED(collection->GetFontFamily(index, &family))) {
            return std::nullopt;
        }

        ComPtr<IDWriteFont> font = matching_font(family.Get(), description);

        if (!font) {
            return std::nullopt;
        }

        auto file = file_of(font.Get());

        if (!file || !chosen.insert(*file).second) {
            return std::nullopt;
        }

        return font_source{
            .file = std::move(file->first),
            .index = file->second,
            .coverage = std::make_shared<directwrite_coverage>(font),
            .weight = description.weight,
            .synthesis = synthesis_of(font.Get()),
        };
    };

    if (primary_index) {
        if (auto primary = source_of(*primary_index)) {
            primary->coverage = nullptr;
            selected.emplace(font_selection{.primary = std::move(*primary), .fallbacks = {}});
        }
    }

    if (!selected) {
        return std::unexpected(std::format("DirectWrite found no font for {:?}", description.family));
    }

    for (const std::wstring_view name : preferred_fallbacks) {
        if (const auto index = find_family(collection.Get(), name)) {
            if (auto source = source_of(*index)) {
                selected->fallbacks.push_back(std::move(*source));
            }
        }
    }

    for (UINT32 index = 0; index < collection->GetFontFamilyCount(); ++index) {
        if (auto source = source_of(index)) {
            selected->fallbacks.push_back(std::move(*source));
        }
    }

    return *std::move(selected);
}

}
