export module aqr.core:color;

import std;

namespace aqr {

/** A color with sRGB components and straight alpha, all in the range 0 to 1. */
export struct color {
    float r = 0;
    float g = 0;
    float b = 0;
    float a = 1;

    /** Scales brightness by `1 + factor`, clamped to the available range, while preserving alpha. */
    constexpr color brighter(float factor) const {
        const float maxVal = std::max({r, g, b});

        const float newVal = std::clamp(maxVal * (1.0f + factor), 0.0f, 1.0f);

        if (maxVal <= 0.0f) {
            return *this;
        }

        const float scale = newVal / maxVal;

        return {
            r * scale,
            g * scale,
            b * scale,
            a,
        };
    }

    /** Divides brightness by `1 + factor` for a nonnegative factor and preserves alpha. */
    constexpr color darker(float factor) const {
        return brighter(-factor / (1.0f + factor));
    }

    /** Interpolates the RGBA components. A weight of zero selects this color and one selects `other`. */
    constexpr color mix(color other, float t) const {
        const float keep = 1 - t;
        return {
            (r * keep) + (other.r * t),
            (g * keep) + (other.g * t),
            (b * keep) + (other.b * t),
            (a * keep) + (other.a * t),
        };
    }

    /** Returns a copy with the given alpha. */
    constexpr color with_alpha(float alpha) const { return {r, g, b, alpha}; }

    bool operator==(const color&) const = default;
};

/** Converts a packed `0xRRGGBB` value to an opaque color. */
export constexpr color rgb(unsigned int hex) {
    return {
        static_cast<float>((hex >> 16) & 0xff) / 255.0f,
        static_cast<float>((hex >> 8) & 0xff) / 255.0f,
        static_cast<float>(hex & 0xff) / 255.0f,
        1.0f,
    };
}

/** Components range from 0 to 1. A hue of 1 is equivalent to 0. */
export struct hsv {
    float h = 0;
    float s = 0;
    float v = 0;
    float a = 1;

    bool operator==(const hsv&) const = default;
};

/** Converts HSV to sRGB, wrapping the hue and preserving alpha. */
export inline color to_rgb(hsv value) {
    const float h = (value.h - std::floor(value.h)) * 6;
    const auto channel = [&](float offset) {
        const float k = std::fmod(h + offset, 6.0f);
        return value.v - value.v * value.s * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f);
    };
    return {channel(5), channel(3), channel(1), value.a};
}

/** Converts sRGB to HSV. Gray colors retain the previous hue, and black retains both previous hue and saturation. */
export constexpr hsv to_hsv(color value, hsv previous = {}) {
    const float high = std::max({value.r, value.g, value.b});
    const float low = std::min({value.r, value.g, value.b});
    const float range = high - low;
    hsv result{.h = previous.h, .s = previous.s, .v = high, .a = value.a};

    if (high <= 0) {
        return result;
    }

    result.s = range / high;

    if (range <= 0) {
        return result;
    }

    float h = 0;

    if (high == value.r) {
        h = (value.g - value.b) / range;
    } else if (high == value.g) {
        h = 2 + (value.b - value.r) / range;
    } else {
        h = 4 + (value.r - value.g) / range;
    }

    result.h = h < 0 ? h / 6 + 1 : h / 6;
    return result;
}

/** Clamps a normalized component to 0–1 and rounds it to an integer in 0–255. */
export int to_byte(float component) {
    return static_cast<int>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
}

/** Formats a color as lowercase `#rrggbb`, or `#rrggbbaa` when `alpha` is true. */
export std::string to_hex(color value, bool alpha = false) {
    if (alpha) {
        return std::format("#{:02x}{:02x}{:02x}{:02x}", to_byte(value.r), to_byte(value.g), to_byte(value.b), to_byte(value.a));
    }

    return std::format("#{:02x}{:02x}{:02x}", to_byte(value.r), to_byte(value.g), to_byte(value.b));
}

/**
    Parses `RGB`, `RGBA`, `RRGGBB`, or `RRGGBBAA` with an optional leading `#`.
    Returns an empty result for malformed input.
*/
export std::optional<color> parse_hex(std::string_view text) {
    if (text.starts_with('#')) {
        text.remove_prefix(1);
    }

    if (text.size() != 3 && text.size() != 4 && text.size() != 6 && text.size() != 8) {
        return std::nullopt;
    }

    const std::size_t width = text.size() <= 4 ? 1 : 2;
    std::array<float, 4> components{0, 0, 0, 1};

    for (std::size_t index = 0; index * width < text.size(); ++index) {
        int byte = 0;

        for (const char digit : text.substr(index * width, width)) {
            int value = 0;

            if (digit >= '0' && digit <= '9') {
                value = digit - '0';
            } else if (digit >= 'a' && digit <= 'f') {
                value = digit - 'a' + 10;
            } else if (digit >= 'A' && digit <= 'F') {
                value = digit - 'A' + 10;
            } else {
                return std::nullopt;
            }

            byte = byte * 16 + value;
        }

        components.at(index) = static_cast<float>(width == 1 ? byte * 17 : byte) / 255.0f;
    }

    return color{std::get<0>(components), std::get<1>(components), std::get<2>(components), std::get<3>(components)};
}

}
