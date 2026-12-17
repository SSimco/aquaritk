export module aqr.core:path;

import std;
import :geometry;
import :color;
import :error;

namespace aqr {

/** Specifies whether a point is inside a filled path by winding count or crossing parity. */
export enum class fill_rule {
    nonzero,
    even_odd,
};

/** Specifies how the ends of an open stroke are drawn. */
export enum class line_cap {
    butt,
    round,
    square,
};

/** Specifies how adjoining segments of a stroke meet. */
export enum class line_join {
    miter,
    round,
    bevel,
};

/** The width, corners, caps, and dash pattern of a stroke. Lengths use the path's units, so transforms scale them. */
export struct stroke_style {
    float width = 1;
    line_cap cap = line_cap::butt;
    line_join join = line_join::miter;
    /** The longest miter, as a multiple of the width, before a join is beveled. */
    float miter_limit = 4;
    /** Alternates dashes and gaps. Odd patterns repeat twice. Empty draws a solid line. */
    std::vector<float> dashes{};
    /** Offset into the repeating dash pattern, in path units. */
    float dash_offset = 0;
};

/**
    Controls how a gradient extends past its unit interval. Pad uses the edge colors, reflect mirrors, and repeat tiles.
*/
export enum class gradient_spread {
    pad,
    reflect,
    repeat,
};

/** Selects a gradient along an axis or outward from a center. */
export enum class gradient_shape {
    linear,
    radial,
};

/** A color at a normalized position within a gradient. */
export struct gradient_stop {
    float offset = 0;
    color fill;
};

/**
    Interpolates premultiplied colors. Transparent stops add no color. Unit linear gradients run along
    x from 0 to 1; unit radial gradients have radius 1. Singular placement uses the last stop color.
*/
export struct gradient {
    /** Places a linear gradient with offsets zero and one at `start` and `end`. */
    static gradient linear(point start, point end, std::vector<gradient_stop> stops, gradient_spread spread = gradient_spread::pad) {
        const float x = end.x - start.x;
        const float y = end.y - start.y;
        return {
            .shape = gradient_shape::linear,
            .placement = {.a = x, .b = y, .c = -y, .d = x, .e = start.x, .f = start.y},
            .stops = std::move(stops),
            .spread = spread,
        };
    }

    /** Places a radial gradient with offset zero at `center` and offset one at `radius`. */
    static gradient radial(point center, float radius, std::vector<gradient_stop> stops, gradient_spread spread = gradient_spread::pad) {
        return {
            .shape = gradient_shape::radial,
            .placement = {.a = radius, .d = radius, .e = center.x, .f = center.y},
            .stops = std::move(stops),
            .spread = spread,
        };
    }

    gradient_shape shape = gradient_shape::linear;
    /** Maps the unit gradient to path coordinates. */
    aqr::transform placement;
    /** Offsets that decrease are raised to the previous one, as in SVG. */
    std::vector<gradient_stop> stops;
    gradient_spread spread = gradient_spread::pad;
};

/** A solid color or gradient used to paint a shape. */
export using brush = std::variant<color, gradient>;

/** Identifies a command in a path. Each command takes its coordinates from `path::points()`. */
export enum class path_verb : std::uint8_t {
    move,
    line,
    quad,
    cubic,
    close,
};

/**
    A sequence of contours made from lines and curves.
    Fluent methods return a reference on a named path and a moved path on a temporary.
*/
export class path {
public:
    /** Return type for fluent path operations. An lvalue retains its identity, and a temporary returns a path value. */
    template <class Self>
    using built = std::conditional_t<std::is_lvalue_reference_v<Self>, path&, path>;

    /** Starts a new contour at the given point. */
    template <class Self>
    built<Self> move_to(this Self&& self, point to) {
        self.add_move(to);
        return std::forward<Self>(self);
    }

    /** Adds a straight segment from the current point to `to`. */
    template <class Self>
    built<Self> line_to(this Self&& self, point to) {
        self.add(path_verb::line, {to});
        return std::forward<Self>(self);
    }

    /** Adds a quadratic Bézier segment from the current point, using one control point. */
    template <class Self>
    built<Self> quad_to(this Self&& self, point control, point to) {
        self.add(path_verb::quad, {control, to});
        return std::forward<Self>(self);
    }

    /** Adds a cubic Bézier segment from the current point, using two control points. */
    template <class Self>
    built<Self> cubic_to(this Self&& self, point first, point second, point to) {
        self.add(path_verb::cubic, {first, second, to});
        return std::forward<Self>(self);
    }

    /**
        Angles use radians clockwise from the top. A line joins the current point to the arc start.
        Without an open contour, the arc starts one.
    */
    template <class Self>
    built<Self> arc(this Self&& self, point center, float radius, float start, float sweep) {
        self.add_arc(center, radius, start, sweep);
        return std::forward<Self>(self);
    }

    /** Closes the contour. The next segment starts from the closed contour's first point. */
    template <class Self>
    built<Self> close(this Self&& self) {
        self.add_close();
        return std::forward<Self>(self);
    }

    /** Returns true when the path has no commands. */
    bool empty() const { return verbs_.empty(); }

    /** Moves have one point, lines one, quads two, cubics three and closes none. */
    std::span<const path_verb> verbs() const { return verbs_; }
    /** Returns the coordinates for the path commands in order. A mutation may invalidate the view. */
    std::span<const point> points() const { return points_; }

private:
    void add_move(point to) {
        detail::require(std::isfinite(to.x) && std::isfinite(to.y), "Path points must be finite.");
        verbs_.push_back(path_verb::move);
        points_.push_back(to);
        start_ = to;
        open_ = true;
    }

    void add(path_verb verb, std::initializer_list<point> added) {
        detail::require(std::ranges::all_of(added, [](point value) { return std::isfinite(value.x) && std::isfinite(value.y); }), "Path points must be finite.");
        detail::require(open_ || !verbs_.empty(), "A path must start with move_to.");

        if (!open_) {
            add_move(start_);
        }

        verbs_.push_back(verb);
        points_.insert(points_.end(), added);
    }

    void add_arc(point center, float radius, float start, float sweep) {
        detail::require(std::isfinite(center.x) && std::isfinite(center.y) && std::isfinite(radius) && radius >= 0, "An arc needs a finite center and radius.");
        detail::require(std::isfinite(start) && std::isfinite(sweep), "Arc angles must be finite.");
        const auto on_circle = [&](float angle) { return point{center.x + radius * std::sin(angle), center.y - radius * std::cos(angle)}; };

        if (open_) {
            add(path_verb::line, {on_circle(start)});
        } else {
            add_move(on_circle(start));
        }

        const int pieces = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) / (std::numbers::pi_v<float> / 2))));
        const float step = sweep / static_cast<float>(pieces);
        const float handle = radius * 4.0f / 3.0f * std::tan(step / 4);

        for (int piece = 0; piece < pieces; ++piece) {
            const float from = start + step * static_cast<float>(piece);
            const float to = from + step;
            const point first = on_circle(from);
            const point last = on_circle(to);
            add(path_verb::cubic,
                {
                    {first.x + handle * std::cos(from), first.y + handle * std::sin(from)},
                    {last.x - handle * std::cos(to), last.y - handle * std::sin(to)},
                    last,
                });
        }
    }

    void add_close() {
        if (open_) {
            verbs_.push_back(path_verb::close);
            open_ = false;
        }
    }

    std::vector<path_verb> verbs_;
    std::vector<point> points_;
    point start_;
    bool open_ = false;
};

}
