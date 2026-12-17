export module aqr.core:geometry;

import std;

namespace aqr {

/** The width and height of a two-dimensional extent. */
export struct size {
    float width = 0;
    float height = 0;

    bool operator==(const size&) const = default;
};

/** A position in two-dimensional coordinates. */
export struct point {
    float x = 0;
    float y = 0;

    bool operator==(const point&) const = default;
};

/** The order in which a row places its children, and the side that start and end mean. */
export enum class layout_direction {
    left_to_right,
    right_to_left,
};

/** An axis-aligned rectangle specified by its origin and dimensions. */
export struct rect {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
};

/** A two-dimensional affine transform. Each fluent operation applies before the existing transform. */
export struct transform {
    float a = 1;
    float b = 0;
    float c = 0;
    float d = 1;
    float e = 0;
    float f = 0;

    /** Maps a point through the transform, including translation. */
    constexpr point apply(point value) const { return {a * value.x + c * value.y + e, b * value.x + d * value.y + f}; }

    /** Composes two transforms by applying `inner` and then `outer`. */
    friend constexpr transform operator*(const transform& outer, const transform& inner) {
        return {
            .a = outer.a * inner.a + outer.c * inner.b,
            .b = outer.b * inner.a + outer.d * inner.b,
            .c = outer.a * inner.c + outer.c * inner.d,
            .d = outer.b * inner.c + outer.d * inner.d,
            .e = outer.a * inner.e + outer.c * inner.f + outer.e,
            .f = outer.b * inner.e + outer.d * inner.f + outer.f,
        };
    }

    /** Prepends a translation in the same units as the transformed coordinates. */
    constexpr transform translate(float x, float y) const { return *this * transform{.e = x, .f = y}; }

    /** Positive angles turn clockwise in screen coordinates. */
    transform rotate(float radians) const {
        const float cosine = std::cos(radians);
        const float sine = std::sin(radians);
        return *this * transform{.a = cosine, .b = sine, .c = -sine, .d = cosine};
    }

    /** Prepends independent horizontal and vertical scale factors. */
    constexpr transform scale(float x, float y) const { return *this * transform{.a = x, .d = y}; }
    /** Prepends the same scale factor on both axes. */
    constexpr transform scale(float both) const { return scale(both, both); }

    /** Returns the square root of the area scale, independent of translation and reflection. */
    float length_scale() const { return std::sqrt(std::abs(a * d - b * c)); }

    /** Returns the reverse mapping when the transform has a finite, nonzero determinant of sufficient magnitude. */
    std::optional<transform> inverse() const {
        const double determinant = double{a} * d - double{b} * c;

        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12) {
            return std::nullopt;
        }

        const double scale = 1 / determinant;
        return transform{
            .a = static_cast<float>(d * scale),
            .b = static_cast<float>(-b * scale),
            .c = static_cast<float>(-c * scale),
            .d = static_cast<float>(a * scale),
            .e = static_cast<float>((double{c} * f - double{d} * e) * scale),
            .f = static_cast<float>((double{b} * e - double{a} * f) * scale),
        };
    }

    constexpr bool operator==(const transform&) const = default;
};

/**
    Checks whether a point lies in the rectangle, including the left and top edges and excluding the right and bottom edges.
*/
export constexpr bool contains(rect area, point position) {
    return position.x >= area.x && position.y >= area.y && position.x < area.x + area.width &&
           position.y < area.y + area.height;
}

}
