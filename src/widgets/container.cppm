export module aqr.widgets:container;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;
import :layout_item;

namespace aqr {

namespace detail {

template <class T>
concept child_elements = std::convertible_to<T, element> ||
                         (std::ranges::input_range<T> && std::convertible_to<std::ranges::range_reference_t<T>, element>);

template <child_elements... Parts>
std::vector<element> flatten_children(Parts... parts) {
    std::vector<element> children;
    const auto append = [&](auto& part) {
        if constexpr (std::convertible_to<decltype(part), element>) {
            children.emplace_back(std::move(part));
        } else {
            for (auto&& child : part) {
                children.emplace_back(std::forward<decltype(child)>(child));
            }
        }
    };
    (append(parts), ...);
    return children;
}

std::string_view alignment_name(main_alignment value) {
    switch (value) {
    case main_alignment::stretch:
        return "stretch";
    case main_alignment::start:
        return "start";
    case main_alignment::end:
        return "end";
    case main_alignment::center:
        return "center";
    case main_alignment::space_between:
        return "space_between";
    case main_alignment::space_around:
        return "space_around";
    case main_alignment::space_evenly:
        return "space_evenly";
    }
    return "";
}

std::string_view alignment_name(cross_alignment value) {
    switch (value) {
    case cross_alignment::stretch:
        return "stretch";
    case cross_alignment::start:
        return "start";
    case cross_alignment::end:
        return "end";
    case cross_alignment::center:
        return "center";
    case cross_alignment::baseline:
        return "baseline";
    }
    return "";
}

template <class Alignment>
void add_alignment(diagnostics& into, std::string name, Alignment value, Alignment usual, std::string_view prefix = {}) {
    const std::string shown(alignment_name(value));
    const auto outline = value == usual ? std::nullopt : std::optional(prefix.empty() ? shown : std::format("{} {}", prefix, shown));
    into.add(std::move(name), diagnostic_symbol{shown}, outline);
}

struct parent_node : node {
    explicit parent_node(std::vector<element> children) : children(std::move(children)) {}

    std::vector<element> children;

    void set_children(std::vector<element> values) {
        children = std::move(values);

        if (context_) {
            const auto context = child_context();
            const auto current_children = children;

            for (const auto& child : current_children) {
                element_access::mount(child, context);
            }
        }

        invalidate_layout();
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        for (const element& child : children) {
            visit(child);
        }
    }

    void mount(const detail::mount_context& context) override {
        const auto current_context = context;
        node::mount(current_context);
        const auto children_context = child_context();
        const auto current_children = children;

        for (const element& child : current_children) {
            detail::element_access::mount(child, children_context);
        }
    }

    void prepare() override {
        const auto current_children = children;

        for (const element& child : current_children) {
            detail::element_access::prepare(child);
        }
    }

    void unmount() override {
        const auto current_children = children;

        for (const element& child : current_children) {
            element_access::unmount(child);
        }

        node::unmount();
    }

    std::vector<element> layout_items(bool stack = false) const {
        const auto current_children = children;
        auto items = layout_items_of(current_children) | std::views::transform(&layout_collector::item::value) |
                     std::ranges::to<std::vector>();

        for (const element& item : items) {
            require(!element_access::grid_cell(item), "A grid cell requires a grid parent.");

            if (!stack) {
                require(!element_access::stack_only(item), "aqr::at requires a stack parent.");
            }
        }

        if (!stack) {
            std::ranges::stable_sort(items, {}, [](const element& item) { return element_access::layout_order(item); });
        }

        return items;
    }

    void paint(canvas& target) const override {
        for (const element& child : children) {
            child.paint(target);
        }
    }

    virtual bool hits_own_box() const { return true; }

    std::shared_ptr<detail::node> hit_test(point position) override {
        for (const element& child : children | std::views::reverse) {
            if (auto target = child.hit_test(position)) {
                return target;
            }
        }

        return hits_own_box() && contains(position) ? shared_from_this() : nullptr;
    }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        path.push_back(shared_from_this());

        for (const element& child : children | std::views::reverse) {
            if (child.hit_path(position, path)) {
                return true;
            }
        }

        if (hits_own_box() && contains(position)) {
            return true;
        }

        path.pop_back();
        return false;
    }
};

struct container_node : parent_node {
    container_node(std::string_view name, axis direction, std::vector<element> children, bool fragment = false)
        : parent_node(std::move(children)), name(name), direction(direction), fragment(fragment) {}

    std::string_view name;
    node_property<axis, invalidation::layout> direction;
    bool fragment;
    node_property<float, invalidation::layout> spacing{0};
    node_property<main_alignment, invalidation::layout> alignment{main_alignment::stretch};
    node_property<cross_alignment, invalidation::layout> across{cross_alignment::stretch};

    bool hits_own_box() const override { return !fragment; }

    void inspect(diagnostics& into) const override {
        into.kind(std::string(name));

        if (!fragment) {
            into.add("spacing", *spacing);
            add_alignment(into, "alignment", *alignment, main_alignment::stretch);
            add_alignment(into, "cross alignment", *across, cross_alignment::stretch, "cross");
        }

        into.children(children);
    }

    void collect_layout_items(layout_collector& items) override {
        if (!fragment) {
            node::collect_layout_items(items);
            return;
        }

        const auto current_children = children;

        for (const element& child : current_children) {
            element_access::collect_layout_items(child, items);
        }
    }

    bool participates_in_layout() const override {
        if (!fragment) {
            return true;
        }

        const auto current_children = children;
        return std::ranges::any_of(current_children, [](const element& child) {
            return detail::element_access::participates_in_layout(child);
        });
    }

    bool horizontal() const { return *direction == axis::horizontal; }

    cross_alignment alignment_of(const element& item) const {
        const auto value = element_access::self_alignment(item).value_or(*across);
        require(horizontal() || value != cross_alignment::baseline, "Baseline alignment requires a row or a single grid row.");
        return value;
    }

    std::vector<axis_constraints> widths_of(std::span<const element> items, float scale) const {
        return items | std::views::transform([this, scale](const element& item) {
                   const auto measured = item.measure_width(scale);
                   return horizontal() ? stretch_along(item, measured) : measured;
               }) |
               std::ranges::to<std::vector>();
    }

    std::vector<axis_constraints> along_slots(std::span<const element> items, std::span<const axis_constraints> lengths, float length) const {
        const float gaps = items.empty() ? 0 : *spacing * static_cast<float>(items.size() - 1);
        std::vector<axis_constraints> resolved;
        resolved.reserve(items.size());

        for (const auto& [item, constraints] : std::views::zip(items, lengths)) {
            resolved.push_back(element_access::in_slot(item, *direction, constraints, length - gaps));
        }

        return resolved;
    }

    std::vector<span> horizontal_places(std::span<const element> items, std::span<const axis_constraints> widths, float width) const {
        if (horizontal()) {
            return arrange_along(along_slots(items, widths, width), *spacing, *alignment, width);
        }

        std::vector<span> places;
        places.reserve(items.size());

        for (const auto& [item, constraints] : std::views::zip(items, widths)) {
            places.push_back(arrange_across(element_access::in_slot(item, axis::horizontal, constraints, width), alignment_of(item), width));
        }

        return places;
    }

    std::vector<axis_constraints> heights_of(std::span<const element> items, std::span<const span> places, float scale) const {
        std::vector<axis_constraints> heights;
        heights.reserve(items.size());

        for (const auto& [item, place] : std::views::zip(items, places)) {
            const auto measured = item.measure_height(place.length, scale);
            heights.push_back(horizontal() ? measured : stretch_along(item, measured));
        }

        return heights;
    }

    std::vector<baseline_item> baseline_items(
        std::span<const element> items, std::span<const span> columns, std::span<const axis_constraints> heights,
        const std::function<float(const axis_constraints&)>& height
    ) const {
        std::vector<baseline_item> group;

        for (const auto& [item, column, constraints] : std::views::zip(items, columns, heights)) {
            if (alignment_of(item) != cross_alignment::baseline) {
                continue;
            }

            const float length = height(constraints);
            group.push_back({length, element_access::baseline(item, {column.length, length}).value_or(length)});
        }

        return group;
    }

    axis_constraints measure_width(float scale) override {
        const auto items = layout_items();
        const auto widths = widths_of(items, scale);
        return horizontal() ? combine_along(widths, *spacing, *alignment) : combine_across(widths);
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto items = layout_items();
        const auto widths = widths_of(items, scale);
        const auto columns = horizontal_places(items, widths, width);
        const auto heights = heights_of(items, columns, scale);

        if (!horizontal()) {
            return combine_along(heights, *spacing, *alignment);
        }

        auto total = combine_across(heights);
        const auto preferred = combine_baselines(baseline_items(items, columns, heights, bounded_preferred));
        const auto least = combine_baselines(baseline_items(items, columns, heights, [](const axis_constraints& item) { return item.min; }));
        total.min = std::max(total.min, least.extent);
        total.preferred = std::max(total.preferred, preferred.extent);
        total.max = std::max(total.max, total.min);
        return total;
    }

    std::vector<span> vertical_places(
        std::span<const element> items, std::span<const span> columns, std::span<const axis_constraints> heights, float height
    ) const {
        if (!horizontal()) {
            return arrange_along(along_slots(items, heights, height), *spacing, *alignment, height);
        }

        std::vector<axis_constraints> resolved;
        resolved.reserve(items.size());

        for (const auto& [item, constraints] : std::views::zip(items, heights)) {
            resolved.push_back(element_access::in_slot(item, axis::vertical, constraints, height));
        }

        const auto fitted = [height](const axis_constraints& item) { return arrange_across(item, cross_alignment::start, height).length; };
        const auto group = combine_baselines(baseline_items(items, columns, resolved, fitted));
        std::vector<span> rows;
        rows.reserve(items.size());

        for (const auto& [item, column, constraints] : std::views::zip(items, columns, resolved)) {
            if (alignment_of(item) != cross_alignment::baseline) {
                rows.push_back(arrange_across(constraints, alignment_of(item), height));
                continue;
            }

            const float length = fitted(constraints);
            const float baseline = element_access::baseline(item, {column.length, length}).value_or(length);
            rows.push_back({group.baseline - baseline, length});
        }

        return rows;
    }

    std::optional<float> baseline(aqr::size content) override {
        const float scale = layout_scale();
        const auto items = layout_items();
        const auto widths = widths_of(items, scale);
        const auto columns = horizontal_places(items, widths, content.width);
        const auto heights = heights_of(items, columns, scale);
        const auto rows = vertical_places(items, columns, heights, content.height);

        for (const auto& [item, column, row] : std::views::zip(items, columns, rows)) {
            if (horizontal() && alignment_of(item) == cross_alignment::baseline) {
                if (const auto found = element_access::baseline(item, {column.length, row.length})) {
                    return row.start + *found;
                }
            }
        }

        for (const auto& [item, column, row] : std::views::zip(items, columns, rows)) {
            if (const auto found = element_access::baseline(item, {column.length, row.length})) {
                return row.start + *found;
            }

            if (!horizontal()) {
                break;
            }
        }

        return std::nullopt;
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        const rect area = content_bounds();
        const float scale = layout_scale();
        const auto items = layout_items();
        const auto widths = widths_of(items, scale);
        const auto columns = horizontal_places(items, widths, area.width);
        const auto heights = heights_of(items, columns, scale);
        const auto rows = vertical_places(items, columns, heights, area.height);

        for (const auto& [item, column, row] : std::views::zip(items, columns, rows)) {
            element_access::arrange(item, directed({area.x + column.start, area.y + row.start, column.length, row.length}, area, layout_direction()));
        }
    }
};

class box_layout : public widget {
public:
    using widget::widget;

    template <class Self>
    Self spacing(this const Self& self, value_source<float> auto source) {
        auto& state = self.template node_as<container_node>();
        state.spacing.bind(state, as_value_factory<float>(std::move(source)));
        return self;
    }

    template <class Self>
    Self alignment(this const Self& self, value_source<main_alignment> auto source) {
        auto& state = self.template node_as<container_node>();
        state.alignment.bind(state, as_value_factory<main_alignment>(std::move(source)));
        return self;
    }

    template <class Self>
    Self cross_alignment(this const Self& self, value_source<aqr::cross_alignment> auto source) {
        auto& state = self.template node_as<container_node>();
        state.across.bind(state, as_value_factory<aqr::cross_alignment>(std::move(source)));
        return self;
    }

    template <class Self>
    Self children(this const Self& self, std::vector<element> values) {
        self.template node_as<container_node>().set_children(std::move(values));
        return self;
    }

    template <class Self>
    Self children(this const Self& self, std::initializer_list<layout_child> parts) {
        return self.children(flatten_layout_children(parts));
    }

    template <class Self>
    Self children(this const Self& self, layout_children auto... parts) {
        return self.children(flatten_layout_children(std::move(parts)...));
    }
};
}

/** Arranges children in a vertical line, with spacing and alignment options. */
export class column : public detail::box_layout {
public:
    /** Creates a column from individual child arguments, including placement wrappers. */
    explicit column(detail::layout_children auto... children)
        : column(detail::flatten_layout_children(std::move(children)...)) {}

    /** Creates a column from a list of children with optional placement settings. */
    explicit column(std::initializer_list<layout_child> children)
        : column(detail::flatten_layout_children(children)) {}

    /** Creates a column from a runtime vector of ordinary elements. */
    explicit column(std::vector<element> children)
        : box_layout(std::make_shared<detail::container_node>("column", axis::vertical, std::move(children))) {}
};

/** Arranges children in a horizontal line, with spacing and alignment options. */
export class row : public detail::box_layout {
public:
    /** Creates a row from individual child arguments, including placement wrappers. */
    explicit row(detail::layout_children auto... children)
        : row(detail::flatten_layout_children(std::move(children)...)) {}

    /** Creates a row from a list of children with optional placement settings. */
    explicit row(std::initializer_list<layout_child> children)
        : row(detail::flatten_layout_children(children)) {}

    /** Creates a row from a runtime vector of ordinary elements. */
    explicit row(std::vector<element> children)
        : box_layout(std::make_shared<detail::container_node>("row", axis::horizontal, std::move(children))) {}
};

}
