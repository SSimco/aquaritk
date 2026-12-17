export module aqr.layout:flex;

import std;
import aqr.core;

namespace aqr {

/** Selects the horizontal or vertical dimension of a layout. */
export enum class axis {
    horizontal,
    vertical,
};

/** Controls child placement and spacing along the direction in which a layout stacks its children. */
export enum class main_alignment {
    stretch,
    start,
    end,
    center,
    space_between,
    space_around,
    space_evenly,
};

/** Controls child sizing and alignment across the layout direction. */
export enum class cross_alignment {
    stretch,
    start,
    end,
    center,
    baseline,
};

/** Minimum, preferred, and maximum lengths in logical units, with a weight for sharing space. */
export struct axis_constraints {
    float min = 0;
    float preferred = 0;
    float max = std::numeric_limits<float>::infinity();
    float stretch = 0;
};

/** Optional overrides for the measured constraints along one axis. */
export struct size_limits {
    std::optional<float> min;
    std::optional<float> preferred{};
    std::optional<float> max;
    std::optional<float> stretch;
};

/** A one-dimensional layout position and length, in logical units. */
export struct span {
    float start = 0;
    float length = 0;
};

/** Bounds a length by the item's limits. The minimum wins when the limits conflict. */
export constexpr float clamp_to(const axis_constraints& item, float length) {
    return std::max(std::min(length, item.max), item.min);
}

/** Returns the preferred length after applying the minimum and maximum. */
export constexpr float bounded_preferred(const axis_constraints& item) { return clamp_to(item, item.preferred); }

/** Sets the minimum and preferred lengths from measured content, leaving the maximum open. */
export constexpr axis_constraints content_sized(float length) { return {.min = length, .preferred = length}; }

/** Adds space to the minimum, preferred, and maximum lengths. */
export constexpr axis_constraints grown_by(axis_constraints item, float amount) {
    item.min += amount;
    item.preferred += amount;
    item.max += amount;
    return item;
}

/** Replaces each constraint for which an override is present. */
export constexpr axis_constraints limited_by(axis_constraints item, const size_limits& limits) {
    if (limits.min) {
        item.min = *limits.min;
    }

    if (limits.preferred) {
        item.preferred = *limits.preferred;
    }

    if (limits.max) {
        item.max = *limits.max;
    }

    if (limits.stretch) {
        item.stretch = *limits.stretch;
    }

    return item;
}

/** Combines constraints for a line of items, including spacing between neighboring items. */
export axis_constraints combine_along(std::span<const axis_constraints> items, float spacing, main_alignment alignment) {
    if (items.empty()) {
        return {.stretch = 1};
    }

    const float gaps = spacing * static_cast<float>(items.size() - 1);
    axis_constraints total{.min = gaps, .preferred = gaps, .max = gaps};

    for (const auto& item : items) {
        total.min += item.min;
        total.preferred += bounded_preferred(item);
        total.max += std::max(item.max, item.min);
        total.stretch += item.stretch;
    }

    if (alignment != main_alignment::stretch) {
        total.max = std::numeric_limits<float>::infinity();
    }

    total.stretch = std::min(total.stretch, 1.0f);
    return total;
}

/** Combines constraints for items that share an axis, using the longest minimum and shortest compatible maximum. */
export axis_constraints combine_across(std::span<const axis_constraints> items) {
    if (items.empty()) {
        return {.stretch = 1};
    }

    axis_constraints total{.stretch = 1};

    for (const auto& item : items) {
        total.min = std::max(total.min, item.min);
        total.preferred = std::max(total.preferred, bounded_preferred(item));
        total.max = std::min(total.max, item.max);
        total.stretch = std::min(total.stretch, item.stretch);
    }

    total.max = std::max(total.max, total.min);
    total.preferred = clamp_to(total, total.preferred);
    return total;
}

/**
    Assigns lengths starting from the bounded preferred sizes and distributes space subject to limits and stretch weights.
*/
export std::vector<float> solve_lengths(std::span<const axis_constraints> items, float available) {
    std::vector<float> lengths;
    lengths.reserve(items.size());
    float remaining = available;

    for (const auto& item : items) {
        lengths.push_back(bounded_preferred(item));
        remaining -= lengths.back();
    }

    const bool grow = remaining > 0;
    const auto limit = [&](std::size_t index) { return grow ? std::max(items[index].max, items[index].min) : items[index].min; };
    const auto open = [&](std::size_t index) { return grow ? lengths[index] < limit(index) : lengths[index] > limit(index); };

    for (const bool weighted : {true, false}) {
        if (grow && !weighted) {
            break;
        }

        while (remaining != 0) {
            const auto weight = [&](std::size_t index) { return !open(index) ? 0.0f : weighted ? items[index].stretch
                                                                                               : 1.0f; };
            float total_weight = 0;

            for (std::size_t index = 0; index < items.size(); ++index) {
                total_weight += weight(index);
            }

            if (total_weight <= 0) {
                break;
            }

            bool limited = false;

            for (std::size_t index = 0; index < items.size(); ++index) {
                const float share = remaining * weight(index) / total_weight;

                if (share == 0) {
                    continue;
                }

                const float next = lengths[index] + share;

                if (grow ? next >= limit(index) : next <= limit(index)) {
                    remaining -= limit(index) - lengths[index];
                    lengths[index] = limit(index);
                    limited = true;
                }
            }

            if (limited) {
                continue;
            }

            for (std::size_t index = 0; index < items.size(); ++index) {
                lengths[index] += remaining * weight(index) / total_weight;
            }

            remaining = 0;
        }
    }

    return lengths;
}

/** Returns each item's position and length along a line, including the requested minimum spacing and alignment. */
export std::vector<span> arrange_along(std::span<const axis_constraints> items, float spacing, main_alignment alignment, float available) {
    if (items.empty()) {
        return {};
    }

    const auto count = static_cast<float>(items.size());
    const float gaps = spacing * (count - 1);

    const auto lengths = solve_lengths(items, available - gaps);

    const float free = std::max(available - gaps - std::ranges::fold_left(lengths, 0.0f, std::plus{}), 0.0f);
    float pen = 0;
    float gap = spacing;
    switch (alignment) {
    case main_alignment::stretch:
    case main_alignment::start:
        break;
    case main_alignment::end:
        pen = free;
        break;
    case main_alignment::center:
        pen = free / 2;
        break;
    case main_alignment::space_between:
        if (items.size() > 1) {
            gap += free / (count - 1);
        }

        break;
    case main_alignment::space_around:
        pen = free / count / 2;
        gap += free / count;
        break;
    case main_alignment::space_evenly:
        pen = free / (count + 1);
        gap += free / (count + 1);
        break;
    }

    std::vector<span> placed;
    placed.reserve(items.size());

    for (const float length : lengths) {
        placed.push_back({pen, length});
        pen += length + gap;
    }

    return placed;
}

/** Returns the item count for each wrapped line, using preferred lengths and keeping item order. */
export std::vector<std::size_t> break_lines(std::span<const axis_constraints> items, float spacing, float available) {
    std::vector<std::size_t> counts;
    float used = 0;

    for (const auto& item : items) {
        const float length = bounded_preferred(item);

        if (!counts.empty() && used + spacing + length <= available) {
            used += spacing + length;
            ++counts.back();
        } else {
            used = length;
            counts.push_back(1);
        }
    }

    return counts;
}

/** An item's length and baseline offset from its start. */
export struct baseline_item {
    float length = 0;
    float baseline = 0;
};

/** The shared baseline and total extent of a group aligned to it. */
export struct baseline_group {
    float baseline = 0;
    float extent = 0;
};

/** Finds the extent needed to fit every item above and below one shared baseline. */
export baseline_group combine_baselines(std::span<const baseline_item> items) {
    baseline_group group;

    for (const auto& item : items) {
        group.baseline = std::max(group.baseline, item.baseline);
    }

    for (const auto& item : items) {
        group.extent = std::max(group.extent, group.baseline - item.baseline + item.length);
    }

    return group;
}

/** Reflects a span within an axis of the given length. */
export constexpr span mirrored(span place, float available) { return {available - place.start - place.length, place.length}; }

/** Mirrors a horizontal span placed for a left-to-right layout when the layout runs right to left. */
export constexpr span directed(span place, float available, layout_direction direction) {
    return direction == layout_direction::left_to_right ? place : mirrored(place, available);
}

/** Positions one item across the layout axis. Use `combine_baselines()` to calculate baseline alignment. */
export span arrange_across(const axis_constraints& item, cross_alignment alignment, float available) {
    detail::require(alignment != cross_alignment::baseline, "Baseline alignment requires a row or a single grid row.");

    if (alignment == cross_alignment::stretch) {
        return {0, clamp_to(item, available)};
    }

    const float length = std::max(std::min(bounded_preferred(item), available), item.min);
    switch (alignment) {
    case cross_alignment::end:
        return {available - length, length};
    case cross_alignment::center:
        return {(available - length) / 2, length};
    default:
        return {0, length};
    }
}

}
