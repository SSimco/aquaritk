export module aqr.platform:settings;

import std;
import aqr.core;
import :window;
import :wait;

namespace aqr {

/** The desktop's preference for a light or dark appearance. */
export enum class color_scheme {
    no_preference,
    dark,
    light,
};

/** Desktop input timings and pointer thresholds in the units used by widgets. */
export struct input_settings {
    /** Time between caret visibility changes. Zero stops the caret from blinking. */
    std::chrono::milliseconds caret_blink_interval{500};
    /** Time the caret keeps blinking after activity. */
    std::chrono::milliseconds caret_blink_timeout{10'000};
    /** Maximum time between clicks in a multiple-click gesture. */
    std::chrono::milliseconds double_click_interval{400};
    /** Pointer movement in logical pixels before a press becomes a drag. */
    float drag_threshold = 4;

    bool operator==(const input_settings&) const = default;
};

/** The desktop's preferred font family and size for application text. */
export struct system_font {
    std::string family;
    /** In logical pixels, or zero when the desktop doesn't give a size. */
    float size = 0;

    bool operator==(const system_font&) const = default;
};

/** Desktop colors by widget role. An unset color leaves that role to the application theme. */
export struct palette_colors {
    std::optional<color> window{};
    std::optional<color> view{};
    std::optional<color> button{};
    std::optional<color> text{};
    std::optional<color> muted_text{};
    std::optional<color> border{};
    std::optional<color> selection;
    std::optional<color> selected_text{};
    std::optional<color> link{};
    std::optional<color> error{};

    bool operator==(const palette_colors&) const = default;
};

/** Desktop colors for active and inactive controls. */
export struct system_palette {
    palette_colors active;
    /** Missing inactive colors use the corresponding active color. */
    palette_colors inactive;

    bool operator==(const system_palette&) const = default;
};

/** Desktop appearance, accessibility, and input preferences. */
export struct system_settings {
    color_scheme scheme = color_scheme::no_preference;
    bool high_contrast = false;
    bool reduced_motion = false;
    /** Multiplier for the application's base text size. */
    float text_scale = 1;
    std::optional<color> accent{};
    std::optional<system_font> font{};
    input_settings input{};
    std::optional<system_palette> palette{};

    bool operator==(const system_settings&) const = default;
};

}

namespace aqr::detail {

// X11 desktops can publish these preferences through XSettings as well as the portal.
export struct desktop_preferences {
    std::optional<bool> cursor_blink;
    // XSettings reports the duration of a full visible and hidden cycle.
    std::optional<std::chrono::milliseconds> cursor_blink_time;
    std::optional<std::chrono::milliseconds> cursor_blink_timeout;
    std::optional<std::chrono::milliseconds> double_click;
    std::optional<float> drag_threshold;
    std::optional<system_font> font;

    bool operator==(const desktop_preferences&) const = default;
};

export class settings_backend {
public:
    virtual ~settings_backend() = default;

    virtual std::vector<wait_source> sources() const = 0;
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const = 0;
    virtual std::optional<system_settings> dispatch() = 0;
    virtual const system_settings& current() const = 0;
};

export std::expected<std::unique_ptr<settings_backend>, std::string> connect_settings();

export std::optional<system_font> parse_font_description(std::string_view text);

export using kde_settings = std::map<std::pair<std::string, std::string>, std::string, std::less<>>;

export std::optional<system_palette> kde_palette(const kde_settings& values);

}

namespace aqr::detail {

namespace {

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == ',';
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }

    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }

    return text;
}

std::pair<std::string_view, std::string_view> split_last(std::string_view text) {
    const auto at = text.find_last_of(" \t,");

    if (at == std::string_view::npos) {
        return {{}, text};
    }

    return {trim(text.substr(0, at)), text.substr(at + 1)};
}

bool is_style_word(std::string_view word) {
    // Pango's style, variant, weight, stretch and gravity names.
    static constexpr std::array<std::string_view, 48> words{
        "normal",
        "roman",
        "oblique",
        "italic",
        "small-caps",
        "all-small-caps",
        "petite-caps",
        "all-petite-caps",
        "unicase",
        "title-caps",
        "ultra-condensed",
        "extra-condensed",
        "condensed",
        "semi-condensed",
        "semi-expanded",
        "expanded",
        "extra-expanded",
        "ultra-expanded",
        "thin",
        "ultra-light",
        "extra-light",
        "light",
        "semi-light",
        "demi-light",
        "book",
        "regular",
        "medium",
        "semi-bold",
        "demi-bold",
        "bold",
        "ultra-bold",
        "extra-bold",
        "heavy",
        "black",
        "ultra-black",
        "extra-black",
        "ultra-heavy",
        "not-rotated",
        "south",
        "upside-down",
        "north",
        "rotated-left",
        "east",
        "rotated-right",
        "west",
        "ultralight",
        "semibold",
        "ultrabold",
    };
    std::string lower(word);
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::ranges::contains(words, lower);
}

}

std::optional<system_font> parse_font_description(std::string_view text) {
    text = trim(text);
    auto [rest, last] = split_last(text);

    // Font variations, such as "@wght=200", come last.
    if (last.starts_with('@')) {
        text = rest;
        std::tie(rest, last) = split_last(text);
    }

    float size = 0;
    float points = 0;
    const bool pixels = last.ends_with("px");
    const auto number = pixels ? last.substr(0, last.size() - 2) : last;

    if (const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), points);
        !number.empty() && error == std::errc{} && end == number.data() + number.size() && std::isfinite(points) && points > 0) {
        size = pixels ? points : points * 96 / 72;
        text = rest;
    }

    while (!text.empty()) {
        const auto [before, word] = split_last(text);

        if (!is_style_word(word)) {
            break;
        }

        text = before;
    }

    const auto family = trim(text.substr(0, text.find(',')));

    if (family.empty()) {
        return std::nullopt;
    }

    return system_font{.family = std::string(family), .size = size};
}

namespace {

std::optional<color> parse_kde_color(std::string_view text) {
    std::array<int, 4> parts{0, 0, 0, 255};
    std::size_t count = 0;

    for (const auto part : std::views::split(text, ',')) {
        const std::string_view number = trim(std::string_view(part));

        if (count == parts.size()) {
            return std::nullopt;
        }

        int& value = parts.at(count++);

        if (const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
            number.empty() || error != std::errc{} || end != number.data() + number.size() || value < 0 || value > 255) {
            return std::nullopt;
        }
    }

    if (count < 3) {
        return std::nullopt;
    }

    const auto unit = [](int value) { return static_cast<float>(value) / 255.0f; };
    return color{unit(parts[0]), unit(parts[1]), unit(parts[2]), unit(parts[3])};
}

std::optional<std::string_view> kde_value(const kde_settings& values, std::string_view group, std::string_view key) {
    const auto found = values.find(std::pair{std::string(group), std::string(key)});

    if (found == values.end()) {
        return std::nullopt;
    }

    return found->second;
}

std::optional<color> kde_color(const kde_settings& values, std::string_view group, std::string_view key) {
    const auto text = kde_value(values, group, key);
    return text ? parse_kde_color(*text) : std::nullopt;
}

bool kde_flag(const kde_settings& values, std::string_view group, std::string_view key, bool fallback) {
    const auto text = kde_value(values, group, key);
    return text ? *text == "true" : fallback;
}

}

std::optional<system_palette> kde_palette(const kde_settings& values) {
    palette_colors active{
        .window = kde_color(values, "Colors:Window", "BackgroundNormal"),
        .view = kde_color(values, "Colors:View", "BackgroundNormal"),
        .button = kde_color(values, "Colors:Button", "BackgroundNormal"),
        .text = kde_color(values, "Colors:Window", "ForegroundNormal"),
        .muted_text = kde_color(values, "Colors:Window", "ForegroundInactive"),
        .selection = kde_color(values, "Colors:Selection", "BackgroundNormal"),
        .selected_text = kde_color(values, "Colors:Selection", "ForegroundNormal"),
        .link = kde_color(values, "Colors:View", "ForegroundLink"),
        .error = kde_color(values, "Colors:View", "ForegroundNegative"),
    };

    if (active == palette_colors{}) {
        return std::nullopt;
    }

    // KDE draws frames between the window's background and text.
    if (active.window && active.text) {
        float contrast = 0.2f;

        if (const auto text = kde_value(values, "KDE", "frameContrast")) {
            float read = 0;

            if (const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), read); error == std::errc{} && read >= 0 && read <= 1) {
                contrast = read;
            }
        }

        active.border = active.window->mix(*active.text, contrast);
    }

    palette_colors inactive;

    // Inactive windows show their selection in the alternate color, as KColorScheme does.
    if (kde_flag(values, "ColorEffects:Inactive", "ChangeSelectionColor", kde_flag(values, "ColorEffects:Inactive", "Enable", true))) {
        inactive.selection = kde_color(values, "Colors:Selection", "BackgroundAlternate");
    }

    return system_palette{.active = active, .inactive = inactive};
}

}
