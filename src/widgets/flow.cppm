export module aqr.widgets:flow;

import std;
import aqr.core;
import aqr.layout;
import :container;
import :layout_item;
import :source;
import :widget;

namespace aqr {

/** Selects the axis and order in which a flow puts children on a line. */
export enum class flow_direction {
    row,
    row_reverse,
    column,
    column_reverse,
};

/** Controls whether and in which direction a flow wraps onto additional lines. */
export enum class flow_wrap {
    wrap,
    no_wrap,
    wrap_reverse,
};

namespace detail {

std::string_view direction_name(flow_direction value) {
    switch (value) {
    case flow_direction::row:
        return "row";
    case flow_direction::row_reverse:
        return "row_reverse";
    case flow_direction::column:
        return "column";
    case flow_direction::column_reverse:
        return "column_reverse";
    }
    return "";
}

std::string_view wrap_name(flow_wrap value) {
    switch (value) {
    case flow_wrap::wrap:
        return "wrap";
    case flow_wrap::no_wrap:
        return "no_wrap";
    case flow_wrap::wrap_reverse:
        return "wrap_reverse";
    }
    return "";
}

template <class T>
std::vector<std::span<const T>> split_lines(std::span<const T> values, std::span<const std::size_t> counts) {
    std::vector<std::span<const T>> lines;
    lines.reserve(counts.size());

    for (const std::size_t count : counts) {
        lines.push_back(values.first(count));
        values = values.subspan(count);
    }

    return lines;
}

std::vector<axis_constraints> line_shares(std::vector<axis_constraints> lines, main_alignment alignment) {
    if (alignment == main_alignment::stretch) {
        for (auto& line : lines) {
            line.max = std::numeric_limits<float>::infinity();
            line.stretch = 1;
        }
    }

    return lines;
}

struct flow_node : parent_node {
    using parent_node::parent_node;

    node_property<flow_direction, invalidation::layout> direction{flow_direction::row};
    node_property<flow_wrap, invalidation::layout> wrapping{flow_wrap::wrap};
    node_property<float, invalidation::layout> spacing{0};
    node_property<std::optional<float>, invalidation::layout> horizontal_spacing;
    node_property<std::optional<float>, invalidation::layout> vertical_spacing;
    node_property<main_alignment, invalidation::layout> alignment{main_alignment::start};
    node_property<cross_alignment, invalidation::layout> across{cross_alignment::stretch};
    node_property<main_alignment, invalidation::layout> line_alignment{main_alignment::stretch};
    std::optional<effect> wrap_binding;

    void inspect(diagnostics& into) const override {
        const std::string wrap(wrap_name(*wrapping));
        into.kind("flow")
            .add("direction", diagnostic_symbol{std::string(direction_name(*direction))})
            .add("wrapping", diagnostic_symbol{wrap}, *wrapping == flow_wrap::wrap ? std::nullopt : std::optional(wrap))
            .add("spacing", *spacing);

        if (*horizontal_spacing) {
            into.add("horizontal spacing", **horizontal_spacing, std::format("horizontal {}", **horizontal_spacing));
        }

        if (*vertical_spacing) {
            into.add("vertical spacing", **vertical_spacing, std::format("vertical {}", **vertical_spacing));
        }

        add_alignment(into, "alignment", *alignment, main_alignment::start);
        add_alignment(into, "cross alignment", *across, cross_alignment::stretch, "cross");
        add_alignment(into, "line alignment", *line_alignment, main_alignment::stretch, "lines");
        into.children(children);
    }

    bool horizontal() const { return *direction == flow_direction::row || *direction == flow_direction::row_reverse; }
    bool reversed() const { return *direction == flow_direction::row_reverse || *direction == flow_direction::column_reverse; }
    float spacing_x() const { return horizontal_spacing->value_or(*spacing); }
    float spacing_y() const { return vertical_spacing->value_or(*spacing); }

    cross_alignment alignment_of(const element& item) const {
        const auto value = element_access::self_alignment(item).value_or(*across);
        require(value != cross_alignment::baseline, "A flow does not support baseline alignment.");
        return value;
    }

    static std::vector<axis_constraints> in_slots(std::span<const element> items, std::vector<axis_constraints> lengths, axis direction, float available) {
        for (auto&& [item, length] : std::views::zip(items, lengths)) {
            length = element_access::in_slot(item, direction, length, available);
        }

        return lengths;
    }

    std::vector<std::size_t> lines_of(std::span<const axis_constraints> items, float gap, float available) const {
        if (*wrapping == flow_wrap::no_wrap) {
            return items.empty() ? std::vector<std::size_t>{} : std::vector{items.size()};
        }

        return break_lines(items, gap, available);
    }

    std::vector<axis_constraints> widths_of(std::span<const element> items, float scale) const {
        return items | std::views::transform([this, scale](const element& item) {
                   const auto measured = item.measure_width(scale);
                   return horizontal() ? stretch_along(item, measured) : measured;
               }) |
               std::ranges::to<std::vector>();
    }

    std::vector<axis_constraints> row_heights(std::span<const element> items, std::span<const span> places, float scale) const {
        std::vector<axis_constraints> heights;
        heights.reserve(items.size());

        for (const auto& [item, place] : std::views::zip(items, places)) {
            heights.push_back(item.measure_height(place.length, scale));
        }

        return heights;
    }

    struct row_lines {
        std::vector<std::size_t> counts;
        std::vector<span> columns;
        std::vector<axis_constraints> heights;
        std::vector<axis_constraints> lines;
    };

    row_lines measure_rows(std::span<const element> items, float width, float scale) const {
        const auto widths = in_slots(items, widths_of(items, scale), axis::horizontal, width);
        row_lines result{.counts = lines_of(widths, spacing_x(), width), .columns = {}, .heights = {}, .lines = {}};

        for (const auto& line : split_lines(std::span<const axis_constraints>(widths), result.counts)) {
            std::ranges::copy(arrange_along(line, spacing_x(), *alignment, width), std::back_inserter(result.columns));
        }

        result.heights = row_heights(items, result.columns, scale);

        for (const auto& line : split_lines(std::span<const axis_constraints>(result.heights), result.counts)) {
            result.lines.push_back(combine_across(line));
        }

        return result;
    }

    static std::vector<axis_constraints> natural_heights(std::span<const element> items, std::span<const axis_constraints> widths, float scale) {
        std::vector<axis_constraints> heights;
        heights.reserve(items.size());

        for (const auto& [item, width] : std::views::zip(items, widths)) {
            heights.push_back(stretch_along(item, item.measure_height(bounded_preferred(width), scale)));
        }

        return heights;
    }

    static std::vector<axis_constraints> column_widths(std::span<const axis_constraints> widths, std::span<const std::size_t> counts) {
        return split_lines(widths, counts) | std::views::transform([](auto line) { return combine_across(line); }) |
               std::ranges::to<std::vector>();
    }

    axis_constraints measure_width(float scale) override {
        const auto items = layout_items();
        const auto widths = widths_of(items, scale);

        if (!horizontal()) {
            const auto& limits = vertical_limits();

            if (*wrapping == flow_wrap::no_wrap || !limits.max || !std::isfinite(*limits.max)) {
                return combine_across(widths);
            }

            const float height = *limits.max - padding().top - padding().bottom;
            const auto counts = lines_of(natural_heights(items, widths, scale), spacing_y(), height);
            auto total = combine_along(column_widths(widths, counts), spacing_x(), *line_alignment);
            total.min = combine_across(widths).min;
            return total;
        }

        auto total = combine_along(widths, spacing_x(), *alignment);

        if (*wrapping != flow_wrap::no_wrap && !widths.empty()) {
            total.min = std::ranges::max(widths | std::views::transform(&axis_constraints::min));
            total.max = std::numeric_limits<float>::infinity();
        }

        return total;
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto items = layout_items();

        if (horizontal()) {
            return combine_along(measure_rows(items, width, scale).lines, spacing_y(), *line_alignment);
        }

        std::vector<axis_constraints> heights;
        heights.reserve(items.size());

        for (const auto& [item, constraints] : std::views::zip(items, widths_of(items, scale))) {
            heights.push_back(stretch_along(item, item.measure_height(arrange_across(constraints, alignment_of(item), width).length, scale)));
        }

        auto total = combine_along(heights, spacing_y(), *alignment);

        if (*wrapping != flow_wrap::no_wrap && !heights.empty()) {
            total.min = std::ranges::max(heights | std::views::transform(&axis_constraints::min));
            total.max = std::numeric_limits<float>::infinity();
        }

        return total;
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        const rect area = content_bounds();
        const float scale = layout_scale();
        const auto items = layout_items();

        if (horizontal()) {
            arrange_rows(items, area, scale);
        } else {
            arrange_columns(items, area, scale);
        }
    }

    void arrange_rows(std::span<const element> items, rect area, float scale) const {
        const auto measured = measure_rows(items, area.width, scale);
        const auto rows = arrange_along(line_shares(measured.lines, *line_alignment), spacing_y(), *line_alignment, area.height);
        std::size_t index = 0;

        for (const auto& [count, row] : std::views::zip(measured.counts, rows)) {
            const span line = *wrapping == flow_wrap::wrap_reverse ? mirrored(row, area.height) : row;

            for (std::size_t end = index + count; index < end; ++index) {
                const span column = reversed() ? mirrored(measured.columns[index], area.width) : measured.columns[index];
                const span place = arrange_across(element_access::in_slot(items[index], axis::vertical, measured.heights[index], line.length), alignment_of(items[index]), line.length);
                element_access::arrange(items[index], directed({area.x + column.start, area.y + line.start + place.start, column.length, place.length}, area, layout_direction()));
            }
        }
    }

    void arrange_columns(std::span<const element> items, rect area, float scale) const {
        const auto widths = widths_of(items, scale);
        auto counts = lines_of(in_slots(items, natural_heights(items, widths, scale), axis::vertical, area.height), spacing_y(), area.height);
        auto lines = column_widths(widths, counts);
        while (counts.size() > 1 && combine_along(lines, spacing_x(), main_alignment::start).preferred > area.width) {
            counts[counts.size() - 2] += counts.back();
            counts.pop_back();
            lines = column_widths(widths, counts);
        }

        const auto columns = arrange_along(line_shares(lines, *line_alignment), spacing_x(), *line_alignment, area.width);
        std::size_t first = 0;

        for (const auto& [count, column] : std::views::zip(counts, columns)) {
            const span line = *wrapping == flow_wrap::wrap_reverse ? mirrored(column, area.width) : column;
            std::vector<span> places;
            std::vector<axis_constraints> heights;

            for (std::size_t index = first; index < first + count; ++index) {
                places.push_back(arrange_across(element_access::in_slot(items[index], axis::horizontal, widths[index], line.length), alignment_of(items[index]), line.length));
                heights.push_back(stretch_along(items[index], items[index].measure_height(places.back().length, scale)));
            }

            const auto rows = arrange_along(in_slots(items.subspan(first, count), std::move(heights), axis::vertical, area.height), spacing_y(), *alignment, area.height);

            for (const auto& [item, place, row] : std::views::zip(items.subspan(first, count), places, rows)) {
                const span along = reversed() ? mirrored(row, area.height) : row;
                element_access::arrange(item, directed({area.x + line.start + place.start, area.y + along.start, place.length, along.length}, area, layout_direction()));
            }

            first += count;
        }
    }
};

}

/** Arranges children in rows or columns and wraps them into new lines when needed. */
export class flow : public widget {
public:
    /** Creates a flow from individual children and placement wrappers. */
    explicit flow(detail::layout_children auto... children) : flow(detail::flatten_layout_children(std::move(children)...)) {}

    /** Creates a flow from an initializer list of layout children. */
    explicit flow(std::initializer_list<layout_child> children) : flow(detail::flatten_layout_children(children)) {}

    /** Creates a flow from a runtime vector of elements. */
    explicit flow(std::vector<element> children) : widget(std::make_shared<detail::flow_node>(std::move(children))) {}

    /** Sets the axis and ordering of items in each line. */
    flow direction(value_source<flow_direction> auto source) const {
        bind(&detail::flow_node::direction, std::move(source));
        return *this;
    }

    /** Sets how children wrap onto new lines. */
    flow wrap(value_source<flow_wrap> auto source) const {
        bind(&detail::flow_node::wrapping, std::move(source));
        return *this;
    }

    /** Sets the gap in both axes. */
    flow spacing(value_source<float> auto source) const {
        bind(&detail::flow_node::spacing, std::move(source));
        return *this;
    }

    /** Sets the horizontal gap between children or lines. */
    flow horizontal_spacing(value_source<float> auto source) const {
        bind_optional(&detail::flow_node::horizontal_spacing, std::move(source));
        return *this;
    }

    /** Sets the vertical gap between children or lines. */
    flow vertical_spacing(value_source<float> auto source) const {
        bind_optional(&detail::flow_node::vertical_spacing, std::move(source));
        return *this;
    }

    /** Aligns children along each line. */
    flow alignment(value_source<main_alignment> auto source) const {
        bind(&detail::flow_node::alignment, std::move(source));
        return *this;
    }

    /** Aligns children across their line. */
    flow cross_alignment(value_source<aqr::cross_alignment> auto source) const {
        bind(&detail::flow_node::across, std::move(source));
        return *this;
    }

    /** Aligns the collection of wrapped lines in the remaining space. */
    flow line_alignment(value_source<main_alignment> auto source) const {
        bind(&detail::flow_node::line_alignment, std::move(source));
        return *this;
    }

    /** Replaces the children with a runtime vector of elements. */
    flow children(std::vector<element> values) const {
        node_as<detail::flow_node>().set_children(std::move(values));
        return *this;
    }

    /** Replaces the children with a list that may include layout settings. */
    flow children(std::initializer_list<layout_child> parts) const {
        return children(detail::flatten_layout_children(parts));
    }

    /** Replaces the children with individual layout child arguments. */
    flow children(detail::layout_children auto... parts) const {
        return children(detail::flatten_layout_children(std::move(parts)...));
    }

private:
    template <class T>
    using setting = node_property<T, invalidation::layout>;

    template <class T>
    void bind(setting<T> detail::flow_node::* target, value_source<T> auto source) const {
        auto& state = node_as<detail::flow_node>();
        (state.*target).bind(state, as_value_factory<T>(std::move(source)));
    }

    void bind_optional(setting<std::optional<float>> detail::flow_node::* target, value_source<float> auto source) const {
        auto& state = node_as<detail::flow_node>();
        auto factory = as_value_factory<float>(std::move(source));
        (state.*target).bind(state, [factory = std::move(factory)] { return std::optional<float>(factory()); });
    }
};

}
