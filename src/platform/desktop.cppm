export module aqr.platform:desktop;

import std;
import aqr.core;
import :input;
import :window;
import :settings;

namespace aqr::detail {

export struct scale_settings {
    std::unordered_map<std::string, float> monitors;
    std::optional<float> all;
    // Xft.dpi comes from the X resource database.
    std::optional<float> desktop_dpi;
};

export std::unordered_map<std::string, float> parse_monitor_scales(std::string_view text, std::vector<std::string>& diagnostics);
export std::optional<float> parse_scale(std::string_view text);

export float scale_for_dpi(float dpi);

export std::optional<float> scale_for_physical_size(int pixel_width, int pixel_height, float millimeters_wide, float millimeters_high);

export float monitor_scale(const scale_settings& settings, std::string_view name, int pixel_width, int pixel_height, aqr::size physical);

export std::optional<std::size_t> overlapping_monitor(std::span<const rect> monitors, rect area, std::optional<std::size_t> previous);

export struct placed_popup {
    int x = 0;
    int y = 0;
};

export placed_popup place_popup(rect anchor, aqr::size size, point offset, popup_side side, layout_direction direction, rect bounds);

export std::optional<std::pair<std::size_t, std::size_t>> character_range_to_bytes(
    std::string_view text, std::size_t context_offset, std::size_t cursor_in_context, std::int64_t offset, std::size_t count
);

// The ICCCM STRING selection type uses Latin-1.
export std::string utf8_to_latin1(std::string_view text);
export std::string latin1_to_utf8(std::string_view text);

// Persist positions in root window pixels at the origin of the window content.
struct window_placement {
    std::string monitor;
    int x = 0;
    int y = 0;
    aqr::size size;
    bool maximized = false;
    bool fullscreen = false;
    bool relative = false;

    bool operator==(const window_placement&) const = default;
};

export using window_placements = std::map<std::string, window_placement, std::less<>>;

export std::string format_placements(const window_placements& placements, std::string_view header = "aqr-x11-placement 1");
export window_placements parse_placements(std::string_view text, std::string_view header = "aqr-x11-placement 1");
export std::optional<std::filesystem::path> placement_file(std::string_view app_id);

export rect clamp_to_areas(rect area, std::span<const rect> areas);

export drop_action chosen_action(drop_action allowed, drop_action preferred, drop_action suggested);

// _XSETTINGS_SETTINGS uses the binary property layout in the XSETTINGS specification.
export desktop_preferences parse_xsettings(std::span<const std::byte> data);

}

namespace aqr::detail {

namespace {

constexpr float minimum_plausible_dpi = 50;
constexpr float maximum_plausible_dpi = 500;

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }

    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }

    return text;
}

std::string escape(std::string_view text) {
    std::string escaped;

    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);

        if (byte < 0x20 || character == '%' || byte == 0x7f) {
            escaped += std::format("%{:02X}", byte);
        } else {
            escaped += character;
        }
    }

    return escaped;
}

std::optional<std::string> unescape(std::string_view text) {
    std::string plain;

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] != '%') {
            plain += text[index];
            continue;
        }

        unsigned value = 0;

        if (index + 2 >= text.size() || std::from_chars(text.data() + index + 1, text.data() + index + 3, value, 16).ec != std::errc{}) {
            return std::nullopt;
        }

        plain += static_cast<char>(value);
        index += 2;
    }

    return plain;
}

template <class Number>
std::optional<Number> number(std::string_view text) {
    Number value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);

    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return std::nullopt;
    }

    return value;
}

float overlap(rect first, rect second) {
    const float width = std::min(first.x + first.width, second.x + second.width) - std::max(first.x, second.x);
    const float height = std::min(first.y + first.height, second.y + second.height) - std::max(first.y, second.y);
    return width > 0 && height > 0 ? width * height : 0;
}

}

namespace {

enum class xsetting_type : std::uint8_t {
    integer = 0,
    string = 1,
    color = 2,
};

class xsettings_reader {
public:
    explicit xsettings_reader(std::span<const std::byte> data) : data_(data), big_endian_(!data.empty() && data[0] != std::byte{0}) {}

    bool has(std::size_t count) const { return offset_ + count <= data_.size(); }
    void skip(std::size_t count) { offset_ += count; }
    void align() { offset_ = (offset_ + 3) & ~std::size_t{3}; }

    std::uint8_t byte() { return static_cast<std::uint8_t>(data_[offset_++]); }

    std::uint32_t read(std::size_t width) {
        std::uint32_t value = 0;

        for (std::size_t index = 0; index < width; ++index) {
            const auto part = static_cast<std::uint32_t>(data_[offset_ + index]);
            value |= big_endian_ ? part << (8 * (width - 1 - index)) : part << (8 * index);
        }

        offset_ += width;
        return value;
    }

    std::string text(std::size_t length) {
        std::string value(reinterpret_cast<const char*>(data_.data() + offset_), length);
        offset_ += length;
        return value;
    }

private:
    std::span<const std::byte> data_;
    std::size_t offset_ = 0;
    bool big_endian_;
};

}

desktop_preferences parse_xsettings(std::span<const std::byte> data) {
    desktop_preferences preferences;
    xsettings_reader reader(data);

    if (!reader.has(12)) {
        return preferences;
    }

    reader.skip(8);
    const std::uint32_t count = reader.read(4);

    for (std::uint32_t index = 0; index < count && reader.has(8); ++index) {
        const auto type = static_cast<xsetting_type>(reader.byte());
        reader.skip(1);
        const std::size_t name_length = reader.read(2);

        if (!reader.has(name_length + 4)) {
            break;
        }

        const std::string name = reader.text(name_length);
        reader.align();
        reader.skip(4);

        if (type == xsetting_type::integer) {
            if (!reader.has(4)) {
                break;
            }

            const auto value = static_cast<std::int32_t>(reader.read(4));

            if (name == "Net/CursorBlink") {
                preferences.cursor_blink = value != 0;
            } else if (name == "Net/CursorBlinkTime" && value > 0) {
                preferences.cursor_blink_time = std::chrono::milliseconds(value);
            } else if (name == "Gtk/CursorBlinkTimeout" && value > 0) {
                preferences.cursor_blink_timeout = std::chrono::seconds(value);
            } else if (name == "Net/DoubleClickTime" && value > 0) {
                preferences.double_click = std::chrono::milliseconds(value);
            } else if (name == "Net/DndDragThreshold" && value > 0) {
                preferences.drag_threshold = static_cast<float>(value);
            }
        } else if (type == xsetting_type::string) {
            if (!reader.has(4)) {
                break;
            }

            const std::size_t length = reader.read(4);

            if (!reader.has(length)) {
                break;
            }

            const std::string value = reader.text(length);
            reader.align();

            if (name == "Gtk/FontName") {
                preferences.font = parse_font_description(value);
            }
        } else if (type == xsetting_type::color) {
            if (!reader.has(8)) {
                break;
            }

            reader.skip(8);
        } else {
            break;
        }
    }

    return preferences;
}

std::string utf8_to_latin1(std::string_view text) {
    std::string converted;

    for (std::size_t index = 0; index < text.size();) {
        const auto lead = static_cast<unsigned char>(text[index]);
        std::size_t length = 1;
        std::uint32_t code = lead;

        if (lead >= 0xf0) {
            length = 4;
            code = lead & 0x07;
        } else if (lead >= 0xe0) {
            length = 3;
            code = lead & 0x0f;
        } else if (lead >= 0xc0) {
            length = 2;
            code = lead & 0x1f;
        }

        for (std::size_t next = 1; next < length && index + next < text.size(); ++next) {
            code = code << 6 | (static_cast<unsigned char>(text[index + next]) & 0x3f);
        }

        converted += code < 0x100 ? static_cast<char>(code) : '?';
        index += length;
    }

    return converted;
}

std::string latin1_to_utf8(std::string_view text) {
    std::string converted;

    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);

        if (byte < 0x80) {
            converted += character;
        } else {
            converted += static_cast<char>(0xc0 | byte >> 6);
            converted += static_cast<char>(0x80 | (byte & 0x3f));
        }
    }

    return converted;
}

std::optional<float> parse_scale(std::string_view text) {
    const auto value = number<float>(trim(text));

    if (!value || !std::isfinite(*value) || *value <= 0 || *value > 16) {
        return std::nullopt;
    }

    return value;
}

std::unordered_map<std::string, float> parse_monitor_scales(std::string_view text, std::vector<std::string>& diagnostics) {
    std::unordered_map<std::string, float> scales;

    for (const auto part : std::views::split(text, ';')) {
        const std::string_view entry = trim(std::string_view(part.begin(), part.end()));

        if (entry.empty()) {
            continue;
        }

        const auto equals = entry.find('=');
        const auto value = equals == std::string_view::npos ? std::nullopt : parse_scale(entry.substr(equals + 1));
        const std::string_view name = equals == std::string_view::npos ? std::string_view() : trim(entry.substr(0, equals));

        if (!value || name.empty()) {
            diagnostics.push_back(std::string(entry));
            continue;
        }

        scales[std::string(name)] = *value;
    }

    return scales;
}

float scale_for_dpi(float dpi) {
    return std::max(1.0f, std::round(dpi / 96 * 4) / 4);
}

std::optional<float> scale_for_physical_size(int pixel_width, int pixel_height, float millimeters_wide, float millimeters_high) {
    if (pixel_width <= 0 || pixel_height <= 0 || !(millimeters_wide > 0) || !(millimeters_high > 0)) {
        return std::nullopt;
    }

    const float horizontal = static_cast<float>(pixel_width) / (millimeters_wide / 25.4f);
    const float vertical = static_cast<float>(pixel_height) / (millimeters_high / 25.4f);

    // EDIDs of projectors and some televisions give only an aspect ratio, which misstates both.
    if (std::abs(horizontal - vertical) > 0.1f * std::max(horizontal, vertical)) {
        return std::nullopt;
    }

    const float dpi = (horizontal + vertical) / 2;

    if (dpi < minimum_plausible_dpi || dpi > maximum_plausible_dpi) {
        return std::nullopt;
    }

    return scale_for_dpi(dpi);
}

float monitor_scale(const scale_settings& settings, std::string_view name, int pixel_width, int pixel_height, aqr::size physical) {
    if (const auto found = settings.monitors.find(std::string(name)); found != settings.monitors.end()) {
        return found->second;
    }

    if (settings.all) {
        return *settings.all;
    }

    if (const auto inferred = scale_for_physical_size(pixel_width, pixel_height, physical.width, physical.height)) {
        return *inferred;
    }

    if (settings.desktop_dpi) {
        return scale_for_dpi(*settings.desktop_dpi);
    }

    return 1;
}

std::optional<std::size_t> overlapping_monitor(std::span<const rect> monitors, rect area, std::optional<std::size_t> previous) {
    std::optional<std::size_t> best;
    float most = 0;

    for (std::size_t index = 0; index < monitors.size(); ++index) {
        const float shared = overlap(monitors[index], area);

        if (shared > most || (shared == most && shared > 0 && index == previous)) {
            most = shared;
            best = index;
        }
    }

    return best;
}

placed_popup place_popup(rect anchor, aqr::size size, point offset, popup_side side, layout_direction direction, rect bounds) {
    const bool right_to_left = direction == layout_direction::right_to_left;
    const bool vertical = side == popup_side::below || side == popup_side::above;
    const auto position_for = [&](bool flipped) {
        point position;

        if (vertical) {
            const bool down = (side == popup_side::below) != flipped;
            position.x = right_to_left ? anchor.x + anchor.width - size.width : anchor.x;
            position.y = down ? anchor.y + anchor.height : anchor.y - size.height;
        } else {
            const bool right = ((side == popup_side::end) != right_to_left) != flipped;
            position.x = right ? anchor.x + anchor.width : anchor.x - size.width;
            position.y = anchor.y;
        }

        return point{position.x + offset.x, position.y + offset.y};
    };
    const auto overflow = [&](point position) {
        const float start = vertical ? position.y : position.x;
        const float length = vertical ? size.height : size.width;
        const float low = vertical ? bounds.y : bounds.x;
        const float high = low + (vertical ? bounds.height : bounds.width);
        return std::max(0.0f, low - start) + std::max(0.0f, start + length - high);
    };

    point position = position_for(false);

    if (const float before = overflow(position); before > 0) {
        if (const point flipped = position_for(true); overflow(flipped) < before) {
            position = flipped;
        }
    }

    const auto slide = [](float start, float length, float low, float extent) {
        return length >= extent ? low : std::clamp(start, low, low + extent - length);
    };
    position.x = slide(position.x, size.width, bounds.x, bounds.width);
    position.y = slide(position.y, size.height, bounds.y, bounds.height);
    return {static_cast<int>(std::lround(position.x)), static_cast<int>(std::lround(position.y))};
}

std::optional<std::pair<std::size_t, std::size_t>> character_range_to_bytes(
    std::string_view text, std::size_t context_offset, std::size_t cursor_in_context, std::int64_t offset, std::size_t count
) {
    if (cursor_in_context > text.size() || !valid_utf8(text)) {
        return std::nullopt;
    }

    const auto is_start = [&](std::size_t index) { return index >= text.size() || (static_cast<unsigned char>(text[index]) & 0xc0) != 0x80; };

    if (!is_start(cursor_in_context)) {
        return std::nullopt;
    }

    std::vector<std::size_t> starts;

    for (std::size_t index = 0; index <= text.size(); ++index) {
        if (is_start(index)) {
            starts.push_back(index);
        }
    }

    const auto cursor = static_cast<std::int64_t>(std::ranges::find(starts, cursor_in_context) - starts.begin());
    const std::int64_t first = cursor + offset;
    const std::int64_t last = first + static_cast<std::int64_t>(count);

    if (first < 0 || last >= static_cast<std::int64_t>(starts.size())) {
        return std::nullopt;
    }

    return std::pair{context_offset + starts[static_cast<std::size_t>(first)], context_offset + starts[static_cast<std::size_t>(last)]};
}

std::string format_placements(const window_placements& placements, std::string_view header) {
    std::string text(header);
    text += '\n';

    for (const auto& [name, placement] : placements) {
        text += std::format(
            "{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", escape(name), escape(placement.monitor), placement.x, placement.y, placement.size.width,
            placement.size.height, placement.maximized ? 1 : 0, placement.fullscreen ? 1 : 0, placement.relative ? 1 : 0
        );
    }

    return text;
}

window_placements parse_placements(std::string_view text, std::string_view header) {
    window_placements placements;
    auto lines = std::views::split(text, '\n');
    auto line = lines.begin();

    if (line == lines.end() || std::string_view((*line).begin(), (*line).end()) != header) {
        return placements;
    }

    for (++line; line != lines.end(); ++line) {
        std::vector<std::string_view> fields;

        for (const auto field : std::views::split(*line, '\t')) {
            fields.emplace_back(field.begin(), field.end());
        }

        if (fields.size() != 9) {
            continue;
        }

        const auto name = unescape(fields[0]);
        const auto monitor = unescape(fields[1]);
        const auto x = number<int>(fields[2]);
        const auto y = number<int>(fields[3]);
        const auto width = number<float>(fields[4]);
        const auto height = number<float>(fields[5]);
        const auto flag = [](std::string_view field) { return field == "1" ? std::optional(true) : field == "0" ? std::optional(false)
                                                                                                                : std::nullopt; };
        const auto maximized = flag(fields[6]);
        const auto fullscreen = flag(fields[7]);
        const auto relative = flag(fields[8]);

        if (!name || name->empty() || !monitor || !x || !y || !width || !height || !(*width > 0) || !(*height > 0) || !std::isfinite(*width) ||
            !std::isfinite(*height) || !maximized || !fullscreen || !relative) {
            continue;
        }

        placements[*name] = {
            .monitor = *monitor,
            .x = *x,
            .y = *y,
            .size = {*width, *height},
            .maximized = *maximized,
            .fullscreen = *fullscreen,
            .relative = *relative,
        };
    }

    return placements;
}

std::optional<std::filesystem::path> placement_file(std::string_view app_id) {
    if (app_id.empty() || app_id == "." || app_id == ".." || app_id.contains('/') || app_id.contains('\0')) {
        return std::nullopt;
    }

    std::filesystem::path state;

    // The XDG base directory specification ignores relative paths.
    if (const auto configured = detail::environment_variable("XDG_STATE_HOME"); configured && configured->starts_with('/')) {
        state = *configured;
    } else if (const auto home = detail::environment_variable("HOME"); home && home->starts_with('/')) {
        state = std::filesystem::path(*home) / ".local" / "state";
    } else {
        return std::nullopt;
    }

    return state / app_id / "x11-placement";
}

rect clamp_to_areas(rect area, std::span<const rect> areas) {
    if (areas.empty()) {
        return area;
    }

    const rect* best = &areas.front();
    float most = -std::numeric_limits<float>::infinity();

    for (const auto& candidate : areas) {
        float score = overlap(candidate, area);

        if (score == 0) {
            score = -std::hypot((candidate.x + candidate.width / 2) - (area.x + area.width / 2), (candidate.y + candidate.height / 2) - (area.y + area.height / 2));
        }

        if (score > most) {
            most = score;
            best = &candidate;
        }
    }

    rect clamped = area;
    clamped.width = std::min(area.width, best->width);
    clamped.height = std::min(area.height, best->height);
    clamped.x = std::clamp(area.x, best->x, best->x + best->width - clamped.width);
    clamped.y = std::clamp(area.y, best->y, best->y + best->height - clamped.height);
    return clamped;
}

drop_action chosen_action(drop_action allowed, drop_action preferred, drop_action suggested) {
    for (const auto candidate : {preferred, suggested, drop_action::copy, drop_action::move, drop_action::link}) {
        const bool single = candidate == drop_action::copy || candidate == drop_action::move || candidate == drop_action::link;

        if (single && (allowed & candidate) != drop_action::none) {
            return candidate;
        }
    }

    return drop_action::none;
}

}
