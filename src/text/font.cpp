module;

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include FT_SYNTHESIS_H
#include FT_TRUETYPE_TABLES_H
#include FT_BITMAP_H
#include <hb-ft.h>
#include <hb.h>

module aqr.text;

import std;
import :font_selection;

namespace aqr {

namespace detail {

// Light hinting moves outlines only vertically, so advances still match the outlines.
constexpr int load_flags = FT_LOAD_TARGET_LIGHT;

// Fonts such as Tahoma contain small monochrome bitmaps without antialiasing.
int face_load_flags(FT_Face face) {
    return load_flags | (FT_IS_SCALABLE(face) ? FT_LOAD_NO_BITMAP : 0);
}

// FreeType uses an emboldening strength of 1/24 em.
constexpr float embolden_strength = 1.0f / 24.0f;

struct freetype_library {
    FT_Library handle = nullptr;

    freetype_library() { FT_Init_FreeType(&handle); }
    ~freetype_library() { FT_Done_FreeType(handle); }
    freetype_library(const freetype_library&) = delete;
    freetype_library& operator=(const freetype_library&) = delete;
};

// FT_New_Face interprets Windows paths using the ANSI code page.
struct file_stream {
    FT_StreamRec record{};
    std::ifstream file;

    file_stream() = default;
    file_stream(const file_stream&) = delete;
    file_stream& operator=(const file_stream&) = delete;

    static unsigned long read(FT_Stream stream, unsigned long offset, unsigned char* buffer, unsigned long count) {
        auto& self = *static_cast<file_stream*>(stream->descriptor.pointer);
        self.file.clear();
        self.file.seekg(static_cast<std::streamoff>(offset));

        // A count of 0 asks only to seek, which returns 0 for success.
        if (count == 0) {
            return self.file ? 0 : 1;
        }

        self.file.read(reinterpret_cast<char*>(buffer), static_cast<std::streamsize>(count));
        return static_cast<unsigned long>(self.file.gcount());
    }
};

std::unique_ptr<file_stream> open_stream(const std::string& file) {
    auto stream = std::make_unique<file_stream>();
    const std::u8string_view utf8(reinterpret_cast<const char8_t*>(file.data()), file.size());
    stream->file.open(std::filesystem::path(utf8), std::ios::binary | std::ios::ate);

    if (!stream->file) {
        return nullptr;
    }

    stream->record.size = static_cast<unsigned long>(stream->file.tellg());
    stream->record.descriptor.pointer = stream.get();
    stream->record.read = &file_stream::read;
    return stream;
}

std::shared_ptr<freetype_library> shared_library() {
    static const auto library = std::make_shared<freetype_library>();
    return library;
}

struct font_state;
std::expected<std::shared_ptr<font_state>, std::string> load_file(const font_source& source);

struct fallback_face {
    font_source source;
    std::optional<font> loaded;
    bool failed = false;
};

struct font_state {
    std::shared_ptr<freetype_library> library;
    std::unique_ptr<file_stream> stream;
    FT_Face face = nullptr;
    hb_font_t* shaper = nullptr;
    font_synthesis synthesis;
    float current_size = 0;
    std::vector<fallback_face> fallbacks;
    std::map<char32_t, std::optional<font>> fallback_cache;

    font_state() = default;
    font_state(const font_state&) = delete;
    font_state& operator=(const font_state&) = delete;

    ~font_state() {
        if (shaper) {
            hb_font_destroy(shaper);
        }

        if (face) {
            FT_Done_Face(face);
        }
    }

    bool set_size(float pixel_size) {
        if (pixel_size == current_size) {
            return true;
        }

        const auto size_26_6 = static_cast<FT_F26Dot6>(std::lround(pixel_size * 64.0f));

        if (FT_Set_Char_Size(face, 0, size_26_6, 72, 72) != 0) {
            return false;
        }

        hb_ft_font_changed(shaper);
        current_size = pixel_size;
        return true;
    }

    bool has(char32_t value) const { return FT_Get_Char_Index(face, value) != 0; }

    std::optional<font> fallback_for(char32_t value) {
        if (has(value)) {
            return std::nullopt;
        }

        if (const auto found = fallback_cache.find(value); found != fallback_cache.end()) {
            return found->second;
        }

        std::optional<font> result;

        for (fallback_face& fallback : fallbacks) {
            if (fallback.failed || (fallback.source.coverage && !fallback.source.coverage->contains(value))) {
                continue;
            }

            if (!fallback.loaded) {
                static std::map<std::tuple<std::string, int, font_weight, font_synthesis>, font> loaded;
                const std::tuple key{fallback.source.file, fallback.source.index, fallback.source.weight, fallback.source.synthesis};

                if (const auto existing = loaded.find(key); existing != loaded.end()) {
                    fallback.loaded = existing->second;
                } else if (auto state = load_file(fallback.source)) {
                    fallback.loaded = font{*std::move(state)};
                    loaded.emplace(key, *fallback.loaded);
                } else {
                    fallback.failed = true;
                    continue;
                }
            }

            if (fallback.loaded->state().has(value)) {
                result = fallback.loaded;
                break;
            }
        }

        fallback_cache.emplace(value, result);
        return result;
    }
};

// Fontconfig matches the nearest named instance, so weights between instances need the axis set.
void set_weight_axis(FT_Library library, FT_Face face, font_weight weight) {
    FT_MM_Var* variations = nullptr;

    if (!FT_HAS_MULTIPLE_MASTERS(face) || FT_Get_MM_Var(face, &variations) != 0) {
        return;
    }

    const std::span axes(variations->axis, variations->num_axis);
    std::vector<FT_Fixed> coordinates(axes.size());

    if (FT_Get_Var_Design_Coordinates(face, static_cast<FT_UInt>(axes.size()), coordinates.data()) == 0) {
        for (std::size_t index = 0; index < axes.size(); ++index) {
            if (axes[index].tag != FT_MAKE_TAG('w', 'g', 'h', 't')) {
                continue;
            }

            const FT_Fixed wanted = std::clamp(static_cast<FT_Fixed>(weight.value) * 65536, axes[index].minimum, axes[index].maximum);

            if (coordinates[index] != wanted) {
                coordinates[index] = wanted;
                FT_Set_Var_Design_Coordinates(face, static_cast<FT_UInt>(coordinates.size()), coordinates.data());
            }

            break;
        }
    }

    FT_Done_MM_Var(library, variations);
}

std::expected<std::shared_ptr<font_state>, std::string> load_file(const font_source& source) {
    auto state = std::make_shared<font_state>();
    state->library = shared_library();
    state->synthesis = source.synthesis;

    if (!state->library->handle) {
        return std::unexpected("Can't initialize FreeType");
    }

#ifdef _WIN32
    state->stream = open_stream(source.file);
    FT_Open_Args file{};
    file.flags = FT_OPEN_STREAM;
    file.stream = state->stream ? &state->stream->record : nullptr;

    if (!state->stream || FT_Open_Face(state->library->handle, &file, source.index, &state->face) != 0) {
        return std::unexpected(std::format("Can't load the font file {}", source.file));
    }
#else
    if (FT_New_Face(state->library->handle, source.file.c_str(), source.index, &state->face) != 0) {
        return std::unexpected(std::format("Can't load the font file {}", source.file));
    }
#endif

    set_weight_axis(state->library->handle, state->face, source.weight);
    state->shaper = hb_ft_font_create_referenced(state->face);
    hb_ft_font_set_load_flags(state->shaper, face_load_flags(state->face));

    if (source.synthesis.embolden) {
        hb_font_set_synthetic_bold(state->shaper, embolden_strength, embolden_strength, false);
    }

    hb_font_set_synthetic_slant(state->shaper, source.synthesis.slant);
    return state;
}

std::expected<std::shared_ptr<font_state>, std::string> load_family(const font_description& description) {
    auto selected = select_fonts(description);

    if (!selected) {
        return std::unexpected(std::move(selected).error());
    }

    auto state = load_file(selected->primary);

    if (!state) {
        return state;
    }

    for (font_source& source : selected->fallbacks) {
        (*state)->fallbacks.push_back({.source = std::move(source), .loaded = std::nullopt, .failed = false});
    }

    return state;
}

bool continues_cluster(char32_t value) {
    if (value == 0x200c || value == 0x200d) {
        return true;
    }

    if ((value >= 0xfe00 && value <= 0xfe0f) || (value >= 0xe0100 && value <= 0xe01ef)) {
        return true;
    }

    switch (hb_unicode_general_category(hb_unicode_funcs_get_default(), value)) {
    case HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK:
        return true;
    default:
        return false;
    }
}

// Matches HarfBuzz's synthetic bold, which grows the glyph up and right and widens the advance.
bool synthesize(FT_Face face, const font_synthesis& synthesis) {
    const FT_GlyphSlot slot = face->glyph;

    if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
        if (synthesis.embolden) {
            const FT_Pos strength = std::lround(static_cast<float>(FT_MulFix(face->units_per_EM, face->size->metrics.y_scale)) * embolden_strength);
            FT_Outline_EmboldenXY(&slot->outline, strength, strength);
            FT_Outline_Translate(&slot->outline, strength / 2, strength / 2);
        }

        if (synthesis.slant != 0) {
            const FT_Matrix shear{.xx = 0x10000, .xy = std::lround(synthesis.slant * 65536.0f), .yx = 0, .yy = 0x10000};
            FT_Outline_Transform(&slot->outline, &shear);
        }

        return FT_Render_Glyph(slot, static_cast<FT_Render_Mode>(FT_LOAD_TARGET_MODE(load_flags))) == 0;
    }

    if (slot->format != FT_GLYPH_FORMAT_BITMAP && FT_Render_Glyph(slot, static_cast<FT_Render_Mode>(FT_LOAD_TARGET_MODE(load_flags))) != 0) {
        return false;
    }

    if (synthesis.embolden) {
        FT_GlyphSlot_Embolden(slot);
    }

    return true;
}

}

std::expected<font, std::string> font::find(const font_description& description) {
    detail::require(description.weight.value >= 1 && description.weight.value <= 1000, "Font weights run from 1 to 1000.");
    static std::map<font_description, font> loaded;

    if (const auto found = loaded.find(description); found != loaded.end()) {
        return found->second;
    }

    auto state = detail::load_family(description);

    if (!state) {
        return std::unexpected(std::move(state).error());
    }

    font result{*std::move(state)};
    loaded.emplace(description, result);
    return result;
}

std::expected<font, std::string> font::find(const std::string& family) {
    return find(font_description{.family = family});
}

std::expected<glyph_bitmap, std::string> font::rasterize(std::uint32_t glyph, float pixel_size) const {
    if (!state_->set_size(pixel_size)) {
        return std::unexpected("Can't set the font size");
    }

    const FT_Face face = state_->face;
    const detail::font_synthesis& synthesis = state_->synthesis;
    const bool synthetic = synthesis != detail::font_synthesis{};

    if (FT_Load_Glyph(face, glyph, detail::face_load_flags(face) | (synthetic ? 0 : FT_LOAD_RENDER)) != 0) {
        return std::unexpected(std::format("Can't render glyph {}", glyph));
    }

    if (synthetic && !detail::synthesize(face, synthesis)) {
        return std::unexpected(std::format("Can't render glyph {}", glyph));
    }

    // Bitmap-only fonts can give one bit or color per pixel, and coverage takes a byte.
    FT_Bitmap converted;
    FT_Bitmap_Init(&converted);
    const auto release = [&] { FT_Bitmap_Done(state_->library->handle, &converted); };
    const bool gray = face->glyph->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY;

    if (!gray && FT_Bitmap_Convert(state_->library->handle, &face->glyph->bitmap, &converted, 1) != 0) {
        release();
        return std::unexpected(std::format("Can't render glyph {}", glyph));
    }

    const FT_Bitmap& bitmap = gray ? face->glyph->bitmap : converted;
    // Conversion keeps the source's levels, such as 0 and 1 for one bit per pixel.
    const unsigned levels = gray || bitmap.num_grays < 2 ? 256 : bitmap.num_grays;
    glyph_bitmap result{
        .width = static_cast<int>(bitmap.width),
        .height = static_cast<int>(bitmap.rows),
        .left = face->glyph->bitmap_left,
        .top = face->glyph->bitmap_top,
        .coverage = {},
    };
    result.coverage.resize(static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height));

    for (int row = 0; row < result.height; ++row) {
        const unsigned char* from = bitmap.buffer + std::ptrdiff_t{row} * bitmap.pitch;
        std::uint8_t* to = result.coverage.data() + std::ptrdiff_t{row} * result.width;

        if (levels == 256) {
            std::copy_n(from, result.width, to);
        } else {
            std::transform(from, from + result.width, to, [levels](unsigned char level) { return static_cast<std::uint8_t>(level * 255u / (levels - 1)); });
        }
    }

    release();
    return result;
}

namespace detail {

font_metrics metrics_of(FT_Face face, float pixel_size) {
    const FT_Size_Metrics& size = face->size->metrics;
    font_metrics result;
    result.ascent = static_cast<float>(size.ascender) / 64.0f;
    result.descent = static_cast<float>(-size.descender) / 64.0f;
    const FT_Fixed scale = size.y_scale;
    const auto scaled = [&](FT_Long units) { return static_cast<float>(FT_MulFix(units, scale)) / 64.0f; };

    if (FT_IS_SCALABLE(face) && face->underline_thickness > 0) {
        result.underline_offset = -scaled(face->underline_position);
        result.underline_thickness = scaled(face->underline_thickness);
    } else {
        result.underline_offset = result.descent / 2;
        result.underline_thickness = std::max(1.0f, pixel_size / 14);
    }

    const auto* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));

    if (FT_IS_SCALABLE(face) && os2 && os2->version != 0xffff && os2->yStrikeoutSize > 0) {
        result.strikeout_offset = -scaled(os2->yStrikeoutPosition);
        result.strikeout_thickness = scaled(os2->yStrikeoutSize);
    } else {
        result.strikeout_offset = -result.ascent * 0.3f;
        result.strikeout_thickness = result.underline_thickness;
    }

    return result;
}

shaped_items shape_items(std::span<const text_run> runs, std::string_view text, text_direction direction, bool tabs_as_spaces, text_direction fallback) {
    require(!runs.empty() && runs.back().end == text.size() && std::ranges::is_sorted(runs, {}, &text_run::end), "Text runs must cover the text in order.");
    shaped_items result{.size = text.size(), .styles = {}, .bidi = analyze_bidi(text, direction, fallback), .items = {}};
    std::vector<font> faces;
    std::size_t run_start = 0;

    for (const text_run& run : runs) {
        if (run.end == run_start && !(text.empty() && faces.empty())) {
            continue;
        }

        font_state& state = run.font.state();
        font_metrics metrics = state.set_size(run.pixel_size) ? metrics_of(state.face, run.pixel_size) : font_metrics{};
        float box_ascent = 0;

        if (run.box) {
            const float middle = (metrics.ascent - metrics.descent) / 2;
            box_ascent = run.box->alignment == inline_alignment::center ? middle + run.box->height / 2 : run.box->height;
            metrics.ascent = std::max(metrics.ascent, box_ascent);
            metrics.descent = std::max(metrics.descent, run.box->height - box_ascent);
        }

        result.styles.push_back({.start = run_start, .end = run.end, .pixel_size = run.pixel_size, .metrics = metrics, .box = run.box, .box_ascent = box_ascent});
        faces.push_back(run.font);
        run_start = run.end;
    }

    std::string spaced;

    if (tabs_as_spaces && text.contains('\t')) {
        spaced = text;
        std::ranges::replace(spaced, '\t', ' ');
        text = spaced;
    }

    const std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(), &hb_buffer_destroy);
    hb_buffer_add_utf8(buffer.get(), text.data(), static_cast<int>(text.size()), 0, -1);
    const auto level_at = [&](std::uint32_t offset) { return offset < result.bidi.levels.size() ? result.bidi.levels[offset] : result.bidi.base; };

    struct item_span {
        font face;
        std::size_t style = 0;
        std::uint8_t level = 0;
        std::uint32_t first = 0;
        std::uint32_t last = 0;
    };
    std::vector<item_span> spans;
    unsigned int count = 0;
    const hb_glyph_info_t* decoded = hb_buffer_get_glyph_infos(buffer.get(), &count);
    std::size_t style = 0;

    for (const hb_glyph_info_t& info : std::span(decoded, count)) {
        while (style + 1 < result.styles.size() && info.cluster >= result.styles[style].end) {
            ++style;
        }

        const char32_t value = info.codepoint;
        const std::uint8_t level = level_at(info.cluster);
        std::optional<font> chosen;

        if (result.styles[style].box) {
            chosen = faces[style];
        } else if (!spans.empty() && spans.back().style == style && continues_cluster(value)) {
            chosen = spans.back().face;
        }

        if (!chosen) {
            chosen = faces[style].state().fallback_for(value);
        }

        if (!chosen) {
            chosen = faces[style];
        }

        if (!spans.empty() && &spans.back().face.state() == &chosen->state() && spans.back().style == style && spans.back().level == level) {
            continue;
        }

        if (!spans.empty()) {
            spans.back().last = info.cluster;
        }

        spans.push_back({.face = *std::move(chosen), .style = style, .level = level, .first = info.cluster, .last = 0});
    }

    if (!spans.empty()) {
        spans.back().last = static_cast<std::uint32_t>(text.size());
    }

    result.items.reserve(spans.size());

    for (const item_span& part : spans) {
        const bool right_to_left = part.level % 2 == 1;

        if (const auto& box = result.styles[part.style].box) {
            result.items.push_back({
                .font = part.face,
                .start = part.first,
                .end = part.last,
                .style = part.style,
                .ascent = 0,
                .descent = 0,
                .right_to_left = right_to_left,
                .glyphs = {{.id = 0, .advance = box->width, .x_offset = 0, .y_offset = 0, .cluster = part.first}},
            });
            continue;
        }

        font_state& used = part.face.state();

        if (!used.set_size(result.styles[part.style].pixel_size)) {
            continue;
        }

        const FT_Size_Metrics& metrics = used.face->size->metrics;

        hb_buffer_clear_contents(buffer.get());
        hb_buffer_add_utf8(buffer.get(), text.data(), static_cast<int>(text.size()), part.first, static_cast<int>(part.last - part.first));
        hb_buffer_set_direction(buffer.get(), right_to_left ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_guess_segment_properties(buffer.get());
        hb_shape(used.shaper, buffer.get(), nullptr, 0);

        const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer.get(), &count);
        const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer.get(), &count);
        shaped_item& item = result.items.emplace_back(shaped_item{
            .font = part.face,
            .start = part.first,
            .end = part.last,
            .style = part.style,
            .ascent = static_cast<float>(metrics.ascender) / 64.0f,
            .descent = static_cast<float>(-metrics.descender) / 64.0f,
            .right_to_left = right_to_left,
            .glyphs = {},
        });
        item.glyphs.reserve(count);

        for (unsigned int index = 0; index < count; ++index) {
            item.glyphs.push_back({
                .id = infos[index].codepoint,
                .advance = static_cast<float>(positions[index].x_advance) / 64.0f,
                .x_offset = static_cast<float>(positions[index].x_offset) / 64.0f,
                .y_offset = static_cast<float>(-positions[index].y_offset) / 64.0f,
                .cluster = infos[index].cluster,
            });
        }
    }

    return result;
}

}

}
