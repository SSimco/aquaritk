export module aqr.gfx:outline;

import std;
import aqr.core;

namespace aqr::detail {

constexpr float flatness = 0.1f;

export struct contour {
    std::vector<point> points;
    bool closed = false;
};

export float largest_scale(const transform& by) {
    const float sum = by.a * by.a + by.b * by.b + by.c * by.c + by.d * by.d;
    const float determinant = by.a * by.d - by.b * by.c;
    return std::sqrt((sum + std::sqrt(std::max(0.0f, sum * sum - 4 * determinant * determinant))) / 2);
}

export std::vector<contour> flatten(const path& source, const transform& by, float tolerance);

export std::vector<contour> dash(std::span<const contour> lines, std::span<const float> pattern, float offset);

export std::vector<contour> stroke_outline(std::span<const contour> lines, const stroke_style& style, float tolerance);

point lerp(point from, point to, float t) {
    return {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t};
}

float distance(point from, point to) {
    return std::hypot(to.x - from.x, to.y - from.y);
}

// Wang's formula bounds how far a Bézier curve strays from its chords.
int curve_pieces(float bend, float tolerance) {
    const float pieces = std::ceil(std::sqrt(bend / tolerance));
    return std::isfinite(pieces) ? static_cast<int>(std::clamp(pieces, 1.0f, 256.0f)) : 1;
}

float bend(point from, point control, point to) {
    return std::hypot(from.x - 2 * control.x + to.x, from.y - 2 * control.y + to.y);
}

std::vector<contour> flatten(const path& source, const transform& by, float tolerance) {
    std::vector<contour> result;
    const auto points = source.points();
    std::size_t next = 0;
    const auto take = [&] { return by.apply(points[next++]); };

    for (const path_verb verb : source.verbs()) {
        switch (verb) {
        case path_verb::move:
            result.push_back({.points = {take()}});
            break;
        case path_verb::line:
            result.back().points.push_back(take());
            break;
        case path_verb::quad: {
            const point from = result.back().points.back();
            const point control = take();
            const point to = take();
            const int pieces = curve_pieces(bend(from, control, to) / 4, tolerance);

            for (int piece = 1; piece <= pieces; ++piece) {
                const float t = static_cast<float>(piece) / static_cast<float>(pieces);
                result.back().points.push_back(lerp(lerp(from, control, t), lerp(control, to, t), t));
            }

            break;
        }
        case path_verb::cubic: {
            const point from = result.back().points.back();
            const point first = take();
            const point second = take();
            const point to = take();
            const int pieces = curve_pieces(std::max(bend(from, first, second), bend(first, second, to)) * 3 / 4, tolerance);

            for (int piece = 1; piece <= pieces; ++piece) {
                const float t = static_cast<float>(piece) / static_cast<float>(pieces);
                const point near = lerp(lerp(from, first, t), lerp(first, second, t), t);
                const point far = lerp(lerp(first, second, t), lerp(second, to, t), t);
                result.back().points.push_back(lerp(near, far, t));
            }

            break;
        }
        case path_verb::close:
            result.back().closed = true;
            break;
        }
    }

    return result;
}

std::vector<contour> dash(std::span<const contour> lines, std::span<const float> pattern, float offset) {
    constexpr float most_dashes = 100'000;
    std::vector<float> lengths(pattern.begin(), pattern.end());

    if (lengths.size() % 2 == 1) {
        lengths.insert(lengths.end(), pattern.begin(), pattern.end());
    }

    const float total = std::ranges::fold_left(lengths, 0.0f, std::plus{});
    float drawn = 0;

    for (const contour& line : lines) {
        for (std::size_t index = 1; index < line.points.size(); ++index) {
            drawn += distance(line.points[index - 1], line.points[index]);
        }

        if (line.closed && line.points.size() > 1) {
            drawn += distance(line.points.back(), line.points.front());
        }
    }

    if (lengths.empty() || !(total > 0) || drawn / total > most_dashes) {
        return {lines.begin(), lines.end()};
    }

    float skipped = std::fmod(offset, total);

    if (skipped < 0) {
        skipped += total;
    }

    std::size_t first = 0;

    while (skipped > lengths[first] || (skipped == lengths[first] && lengths[first] > 0)) {
        skipped -= lengths[first];
        first = (first + 1) % lengths.size();
    }

    std::vector<contour> result;

    for (const contour& line : lines) {
        if (line.points.empty()) {
            continue;
        }

        std::vector<point> walk = line.points;

        if (line.closed) {
            walk.push_back(walk.front());
        }

        std::size_t index = first;
        float left = lengths[index] - skipped;
        contour piece;

        if (index % 2 == 0) {
            piece.points.push_back(walk.front());
        }

        for (std::size_t corner = 1; corner < walk.size(); ++corner) {
            const point from = walk[corner - 1];
            const point to = walk[corner];
            const float length = distance(from, to);
            float done = 0;

            while (length - done > left) {
                done += left;
                const point at = lerp(from, to, done / length);

                if (index % 2 == 0) {
                    piece.points.push_back(at);
                    result.push_back(std::exchange(piece, {}));
                } else {
                    piece.points = {at};
                }

                index = (index + 1) % lengths.size();
                left = lengths[index];
            }

            left -= length - done;

            if (index % 2 == 0) {
                piece.points.push_back(to);
            }
        }

        if (index % 2 == 0 && !piece.points.empty()) {
            result.push_back(std::move(piece));
        }
    }

    return result;
}

class stroker {
public:
    stroker(const stroke_style& style, float tolerance) : style_(style), half_(style.width / 2), tolerance_(tolerance) {}

    void add(const contour& line) {
        std::vector<point> points;

        for (const point value : line.points) {
            if (points.empty() || distance(points.back(), value) > tolerance_ * 1e-3f) {
                points.push_back(value);
            }
        }

        if (line.closed && points.size() > 1 && distance(points.back(), points.front()) <= tolerance_ * 1e-3f) {
            points.pop_back();
        }

        if (points.size() == 1) {
            add_dot(points.front());
            return;
        }

        if (points.empty()) {
            return;
        }

        const std::vector<point> reversed(points.rbegin(), points.rend());

        if (line.closed) {
            result_.push_back({.points = side(points, true), .closed = true});
            result_.push_back({.points = side(reversed, true), .closed = true});
            return;
        }

        std::vector<point> outline = side(points, false);
        add_cap(outline, points.back(), direction(points[points.size() - 2], points.back()));
        std::ranges::copy(side(reversed, false), std::back_inserter(outline));
        add_cap(outline, points.front(), direction(points[1], points.front()));
        result_.push_back({.points = std::move(outline), .closed = true});
    }

    std::vector<contour> take() { return std::move(result_); }

private:
    static point direction(point from, point to) {
        const float length = distance(from, to);
        return {(to.x - from.x) / length, (to.y - from.y) / length};
    }

    point normal(point along) const { return {-along.y * half_, along.x * half_}; }

    static point offset(point from, point by, float scale = 1) { return {from.x + by.x * scale, from.y + by.y * scale}; }

    static point rotate(point value, float angle) {
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);
        return {value.x * cosine - value.y * sine, value.x * sine + value.y * cosine};
    }

    std::vector<point> side(const std::vector<point>& points, bool closed) const {
        const std::size_t count = points.size();
        const auto along = [&](std::size_t index) { return direction(points[index], points[(index + 1) % count]); };
        std::vector<point> result;

        if (closed) {
            for (std::size_t index = 0; index < count; ++index) {
                add_join(result, points[index], along((index + count - 1) % count), along(index));
            }

            return result;
        }

        result.push_back(offset(points.front(), normal(along(0))));

        for (std::size_t index = 1; index + 1 < count; ++index) {
            add_join(result, points[index], along(index - 1), along(index));
        }

        result.push_back(offset(points.back(), normal(along(count - 2))));
        return result;
    }

    void add_join(std::vector<point>& to, point corner, point before, point after) const {
        const point from = normal(before);
        const point onto = normal(after);
        const float cross = before.x * after.y - before.y * after.x;
        const float dot = before.x * after.x + before.y * after.y;
        to.push_back(offset(corner, from));

        if (std::abs(cross) < 1e-6f && dot > 0) {
            to.push_back(offset(corner, onto));
            return;
        }

        if (cross > 0) {
            to.push_back(corner);
            to.push_back(offset(corner, onto));
            return;
        }

        if (style_.join == line_join::round) {
            add_arc(to, corner, from, cross == 0 ? -std::numbers::pi_v<float> : std::atan2(cross, dot));
            return;
        }

        const float half_turn_cosine = std::sqrt(std::max(0.0f, (1 + dot) / 2));

        if (style_.join == line_join::miter && half_turn_cosine * style_.miter_limit >= 1) {
            to.push_back(offset(corner, {from.x + onto.x, from.y + onto.y}, 1 / (1 + dot)));
        }

        to.push_back(offset(corner, onto));
    }

    void add_cap(std::vector<point>& to, point end, point along) const {
        const point side = normal(along);

        if (style_.cap == line_cap::square) {
            to.push_back(offset(offset(end, side), along, half_));
            to.push_back(offset(offset(end, side, -1), along, half_));
        } else if (style_.cap == line_cap::round) {
            add_arc(to, end, side, -std::numbers::pi_v<float>);
        }
    }

    void add_arc(std::vector<point>& to, point center, point start, float sweep) const {
        const float step = half_ > tolerance_ ? 2 * std::acos(1 - tolerance_ / half_) : std::numbers::pi_v<float> / 2;
        const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(sweep) / step)), 1, 256);

        for (int index = 1; index <= steps; ++index) {
            to.push_back(offset(center, rotate(start, sweep * static_cast<float>(index) / static_cast<float>(steps))));
        }
    }

    // SVG draws a zero-length stroke only for round and square caps.
    void add_dot(point center) {
        if (style_.cap == line_cap::round) {
            std::vector<point> circle;
            add_arc(circle, center, {half_, 0}, 2 * std::numbers::pi_v<float>);
            result_.push_back({.points = std::move(circle), .closed = true});
        } else if (style_.cap == line_cap::square) {
            result_.push_back({
                .points = {
                    {center.x - half_, center.y - half_},
                    {center.x + half_, center.y - half_},
                    {center.x + half_, center.y + half_},
                    {center.x - half_, center.y + half_},
                },
                .closed = true,
            });
        }
    }

    const stroke_style& style_;
    float half_;
    float tolerance_;
    std::vector<contour> result_;
};

std::vector<contour> stroke_outline(std::span<const contour> lines, const stroke_style& style, float tolerance) {
    if (!(style.width > 0)) {
        return {};
    }

    stroker outline(style, tolerance);

    for (const contour& line : lines) {
        outline.add(line);
    }

    return outline.take();
}

}
