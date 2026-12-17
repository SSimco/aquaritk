export module aqr.widgets:grid;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import :source;
import :widget;
import :container;
import :layout_item;

namespace aqr {

namespace detail {

struct grid_node : parent_node {
    using parent_node::parent_node;

    node_property<float, invalidation::layout> column_spacing{0};
    node_property<float, invalidation::layout> row_spacing{0};

    struct cell {
        element value;
        track_span column;
        track_span row;
        cross_alignment horizontal = cross_alignment::stretch;
        cross_alignment vertical = cross_alignment::stretch;
    };

    struct placement {
        std::vector<cell> cells;
        std::size_t columns = 0;
        std::size_t rows = 0;
    };

    void inspect(diagnostics& into) const override {
        const bool same = *column_spacing == *row_spacing;
        into.kind("grid")
            .add("column spacing", *column_spacing)
            .add("row spacing", *row_spacing, same ? std::nullopt : std::optional(std::format("{}", *row_spacing)))
            .children(children);
    }

    placement place() const {
        const auto current_children = children;
        placement result;
        std::size_t row = 0;
        std::size_t next_column = 0;
        std::optional<std::size_t> group;
        bool first = true;

        for (auto& [value, row_group] : layout_items_of(current_children)) {
            if (!first && row_group != group) {
                ++row;
                next_column = 0;
            }

            first = false;
            group = row_group;

            require(!element_access::stack_only(value), "aqr::at only works inside a aqr::stack.");
            const grid_placement defaults;
            const auto* settings = element_access::grid_cell(value);
            const auto& cell_settings = settings ? *settings : defaults;
            require(cell_settings.horizontal != cross_alignment::baseline, "A grid cell supports baseline alignment only on the vertical axis.");
            require(cell_settings.vertical != cross_alignment::baseline || cell_settings.row_span == 1, "Baseline alignment requires a grid cell with one row.");

            if (cell_settings.row && *cell_settings.row != row) {
                row = *cell_settings.row;
                next_column = 0;
            }

            const std::size_t column = cell_settings.column.value_or(next_column);
            next_column = column + cell_settings.column_span;
            result.columns = std::max(result.columns, next_column);
            result.rows = std::max(result.rows, row + cell_settings.row_span);
            result.cells.push_back({std::move(value), {column, cell_settings.column_span}, {row, cell_settings.row_span}, cell_settings.horizontal, cell_settings.vertical});
        }

        return result;
    }

    std::vector<axis_constraints> width_tracks(const placement& grid, float scale) const {
        const auto spans = grid.cells | std::views::transform(&cell::column) | std::ranges::to<std::vector>();
        const auto widths = grid.cells | std::views::transform([scale](const cell& item) { return item.value.measure_width(scale); }) |
                            std::ranges::to<std::vector>();
        return grid_tracks(grid.columns, spans, widths, *column_spacing);
    }

    std::vector<span> horizontal_places(const placement& grid, float width, float scale) const {
        const auto columns = arrange_along(width_tracks(grid, scale), *column_spacing, main_alignment::stretch, width);
        std::vector<span> places;
        places.reserve(grid.cells.size());

        for (const auto& item : grid.cells) {
            const span area = covered_span(columns, item.column);
            const auto item_width = element_access::in_slot(item.value, axis::horizontal, item.value.measure_width(scale), area.length);
            const span inside = arrange_across(item_width, item.horizontal, area.length);
            places.push_back({area.start + inside.start, inside.length});
        }

        return places;
    }

    std::vector<axis_constraints> heights_of(const placement& grid, std::span<const span> places, float scale) const {
        std::vector<axis_constraints> heights;
        heights.reserve(grid.cells.size());

        for (const auto& [item, place] : std::views::zip(grid.cells, places)) {
            heights.push_back(item.value.measure_height(place.length, scale));
        }

        return heights;
    }

    static bool by_baseline(const cell& item) { return item.vertical == cross_alignment::baseline && item.row.count == 1; }

    static std::vector<baseline_item> baseline_items(
        const placement& grid, std::span<const span> columns, std::span<const axis_constraints> heights, std::size_t row,
        const std::function<float(const axis_constraints&)>& height
    ) {
        std::vector<baseline_item> group;

        for (const auto& [item, column, constraints] : std::views::zip(grid.cells, columns, heights)) {
            if (!by_baseline(item) || item.row.start != row) {
                continue;
            }

            const float length = height(constraints);
            group.push_back({length, element_access::baseline(item.value, {column.length, length}).value_or(length)});
        }

        return group;
    }

    std::vector<axis_constraints> height_tracks(const placement& grid, std::span<const span> columns, std::span<const axis_constraints> heights) const {
        const auto spans = grid.cells | std::views::transform(&cell::row) | std::ranges::to<std::vector>();
        auto tracks = grid_tracks(grid.rows, spans, heights, *row_spacing);

        for (std::size_t row = 0; row < tracks.size(); ++row) {
            auto& track = tracks[row];
            const auto preferred = combine_baselines(baseline_items(grid, columns, heights, row, bounded_preferred));
            const auto least = combine_baselines(baseline_items(grid, columns, heights, row, [](const axis_constraints& item) { return item.min; }));
            track.min = std::max(track.min, least.extent);
            track.preferred = std::max(track.preferred, preferred.extent);
            track.max = std::max(track.max, track.min);
        }

        return tracks;
    }

    axis_constraints measure_width(float scale) override {
        return combine_along(width_tracks(place(), scale), *column_spacing, main_alignment::stretch);
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto grid = place();
        const auto columns = horizontal_places(grid, width, scale);
        const auto heights = heights_of(grid, columns, scale);
        return combine_along(height_tracks(grid, columns, heights), *row_spacing, main_alignment::stretch);
    }

    std::vector<span> vertical_places(const placement& grid, std::span<const span> columns, std::span<const axis_constraints> heights, float height) const {
        const auto rows = arrange_along(height_tracks(grid, columns, heights), *row_spacing, main_alignment::stretch, height);
        std::vector<axis_constraints> resolved;
        resolved.reserve(grid.cells.size());

        for (const auto& [item, constraints] : std::views::zip(grid.cells, heights)) {
            resolved.push_back(element_access::in_slot(item.value, axis::vertical, constraints, covered_span(rows, item.row).length));
        }

        std::vector<baseline_group> groups;
        groups.reserve(rows.size());

        for (std::size_t row = 0; row < rows.size(); ++row) {
            const auto fitted = [&](const axis_constraints& item) { return arrange_across(item, cross_alignment::start, rows[row].length).length; };
            groups.push_back(combine_baselines(baseline_items(grid, columns, resolved, row, fitted)));
        }

        std::vector<span> places;
        places.reserve(grid.cells.size());

        for (const auto& [item, column, constraints] : std::views::zip(grid.cells, columns, resolved)) {
            const span cell_area = covered_span(rows, item.row);

            if (!by_baseline(item)) {
                const span inside = arrange_across(constraints, item.vertical, cell_area.length);
                places.push_back({cell_area.start + inside.start, inside.length});
                continue;
            }

            const float length = arrange_across(constraints, cross_alignment::start, cell_area.length).length;
            const float baseline = element_access::baseline(item.value, {column.length, length}).value_or(length);
            places.push_back({cell_area.start + groups[item.row.start].baseline - baseline, length});
        }

        return places;
    }

    std::optional<float> baseline(aqr::size content) override {
        const float scale = layout_scale();
        const auto grid = place();
        const auto columns = horizontal_places(grid, content.width, scale);
        const auto heights = heights_of(grid, columns, scale);
        const auto rows = vertical_places(grid, columns, heights, content.height);
        std::optional<float> first;

        for (const auto& [item, column, row] : std::views::zip(grid.cells, columns, rows)) {
            if (item.row.start != 0) {
                continue;
            }

            const auto found = element_access::baseline(item.value, {column.length, row.length});

            if (!found) {
                continue;
            }

            if (by_baseline(item)) {
                return row.start + *found;
            }

            if (!first) {
                first = row.start + *found;
            }
        }

        return first;
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        const rect area = content_bounds();
        const float scale = layout_scale();
        const auto grid = place();
        const auto columns = horizontal_places(grid, area.width, scale);
        const auto heights = heights_of(grid, columns, scale);
        const auto rows = vertical_places(grid, columns, heights, area.height);

        for (const auto& [item, column, row] : std::views::zip(grid.cells, columns, rows)) {
            element_access::arrange(item.value, directed({area.x + column.start, area.y + row.start, column.length, row.length}, area, layout_direction()));
        }
    }
};

struct grid_row_node : container_node {
    explicit grid_row_node(std::vector<element> children) : container_node("grid_row", axis::horizontal, std::move(children), true) {}

    void collect_layout_items(layout_collector& items) override {
        const auto previous = items.begin_row();
        const auto current_children = children;

        for (const element& child : current_children) {
            element_access::collect_layout_items(child, items);
        }

        items.end_row(previous);
    }
};

struct cell_node : node {
    explicit cell_node(element content) : content(std::move(content)) {}

    node_property<std::optional<float>, invalidation::layout> column_stretch;
    node_property<std::optional<float>, invalidation::layout> row_stretch;

    element content;
    grid_placement placement;
    std::optional<effect> row_binding;
    std::optional<effect> column_binding;
    std::optional<effect> row_span_binding;
    std::optional<effect> column_span_binding;
    std::optional<effect> horizontal_binding;
    std::optional<effect> vertical_binding;

    template <class T>
    void bind(std::optional<effect>& binding, std::function<void(T)> apply, std::function<T()> source) {
        binding.reset();
        binding.emplace([this, apply = std::move(apply), source = std::move(source)] {
            const auto keep_alive = shared_from_this();
            const auto before = placement;
            apply(source());

            if (before != placement) {
                invalidate_layout();
            }
        });
    }

    const grid_placement* grid_cell() const override { return &placement; }

    void inspect(diagnostics& into) const override {
        const auto add = [&](std::string name, const auto& value, bool shown) {
            if (value) {
                auto outline = shown ? std::optional(std::format("{}={}", name, *value)) : std::nullopt;
                into.add(std::move(name), *value, std::move(outline));
            }
        };
        into.kind("cell");
        add("row", placement.row, true);
        add("column", placement.column, true);
        add("row_span", std::optional(placement.row_span), placement.row_span != 1);
        add("column_span", std::optional(placement.column_span), placement.column_span != 1);
        add("column_stretch", *column_stretch, true);
        add("row_stretch", *row_stretch, true);

        for (const auto& [name, value] : {std::pair{"horizontal", placement.horizontal}, std::pair{"vertical", placement.vertical}}) {
            const std::string shown(alignment_name(value));
            into.add(name, diagnostic_symbol{shown}, value == cross_alignment::stretch ? std::nullopt : std::optional(std::format("{}={}", name, shown)));
        }

        into.child(content);
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

    void mount(const mount_context& context) override {
        node::mount(context);
        element_access::mount(content, child_context());
    }

    void prepare() override { element_access::prepare(content); }

    void unmount() override {
        element_access::unmount(content);
        node::unmount();
    }

    bool participates_in_layout() const override { return element_access::participates_in_layout(content); }

    axis_constraints measure_width(float scale) override {
        auto measured = content.measure_width(scale);

        if (*column_stretch) {
            measured.stretch = **column_stretch;
        }

        return measured;
    }

    axis_constraints measure_height(float width, float scale) override {
        auto measured = content.measure_height(width, scale);

        if (*row_stretch) {
            measured.stretch = **row_stretch;
        }

        return measured;
    }

    std::optional<float> baseline(aqr::size outer) override { return element_access::baseline(content, outer); }

    axis_constraints in_slot(axis direction, axis_constraints measured, float slot) override {
        return node::in_slot(direction, element_access::in_slot(content, direction, measured, slot), slot);
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        element_access::arrange(content, bounds);
    }

    void paint(canvas& target) const override { content.paint(target); }

    std::shared_ptr<node> hit_test(point position) override { return content.hit_test(position); }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        path.push_back(shared_from_this());

        if (content.hit_path(position, path)) {
            return true;
        }

        path.pop_back();
        return false;
    }
};

}

/** Arranges children in row and column tracks with optional spanning. */
export class grid : public widget {
public:
    /** Creates a grid from individual cells or rows. */
    explicit grid(detail::grid_children auto... children)
        : grid(detail::flatten_placement_children<detail::placement_kind::grid>(std::move(children)...)) {}

    /** Creates a grid from a list of layout children. */
    explicit grid(std::initializer_list<layout_child> children)
        : grid(detail::flatten_placement_children<detail::placement_kind::grid>(children)) {}

    /** Creates a grid from a runtime vector of elements. */
    explicit grid(std::vector<element> children)
        : widget(std::make_shared<detail::grid_node>(std::move(children))) {}

    /** Sets both row and column spacing. */
    grid spacing(value_source<float> auto source) const {
        auto factory = as_value_factory<float>(std::move(source));
        column_spacing(factory);
        return row_spacing(factory);
    }

    /** Sets the horizontal space between columns. */
    grid column_spacing(value_source<float> auto source) const {
        auto& state = node_as<detail::grid_node>();
        state.column_spacing.bind(state, as_value_factory<float>(std::move(source)));
        return *this;
    }

    /** Sets the vertical space between rows. */
    grid row_spacing(value_source<float> auto source) const {
        auto& state = node_as<detail::grid_node>();
        state.row_spacing.bind(state, as_value_factory<float>(std::move(source)));
        return *this;
    }

    /** Replaces the grid's children from a list with optional placement settings. */
    grid children(std::initializer_list<layout_child> values) const {
        return children(detail::flatten_placement_children<detail::placement_kind::grid>(values));
    }

    /** Replaces the grid's children from a runtime vector. */
    grid children(std::vector<element> values) const {
        node_as<detail::grid_node>().set_children(std::move(values));
        return *this;
    }
    /** Replaces the grid's cells or rows with individual arguments. */
    grid children(detail::grid_children auto... parts) const { return children(detail::flatten_placement_children<detail::placement_kind::grid>(std::move(parts)...)); }
};

/** Groups children into one row of a grid. */
export class grid_row : public element {
public:
    /** Builds one grid row from individual children. */
    explicit grid_row(detail::grid_children auto... children)
        : grid_row(detail::flatten_placement_children<detail::placement_kind::grid>(std::move(children)...)) {}

    /** Builds one grid row from a list of layout children. */
    explicit grid_row(std::initializer_list<layout_child> children)
        : grid_row(detail::flatten_placement_children<detail::placement_kind::grid>(children)) {}

    /** Builds one grid row from a runtime vector of elements. */
    explicit grid_row(std::vector<element> children)
        : element(std::make_shared<detail::grid_row_node>(std::move(children))) {}
};

/** Supplies a child's track position, span, or alignment in a grid. */
export class cell : public detail::sized_placement<detail::placement_kind::grid> {
public:
    /** Wraps a child to set its grid placement. */
    explicit cell(element content) : sized_placement(std::make_shared<detail::cell_node>(std::move(content))) {}

    /** Controls how the child's column shares extra width. */
    cell column_stretch(value_source<float> auto source) const {
        return bind_stretch(node_as<detail::cell_node>().column_stretch, std::move(source));
    }

    /** Controls how the child's row shares extra height. */
    cell row_stretch(value_source<float> auto source) const {
        return bind_stretch(node_as<detail::cell_node>().row_stretch, std::move(source));
    }

    /** Sets the zero-based track index of the row. */
    cell row(value_source<std::size_t> auto source) const {
        return bind<std::size_t>(node_as<detail::cell_node>().row_binding, [](detail::cell_node& state, std::size_t value) { state.placement.row = value; }, std::move(source));
    }
    /** Sets the zero-based track index of the column. */
    cell column(value_source<std::size_t> auto source) const {
        return bind<std::size_t>(node_as<detail::cell_node>().column_binding, [](detail::cell_node& state, std::size_t value) { state.placement.column = value; }, std::move(source));
    }
    /** Sets the number of rows the cell occupies. */
    cell row_span(value_source<std::size_t> auto source) const {
        return bind<std::size_t>(node_as<detail::cell_node>().row_span_binding, [](detail::cell_node& state, std::size_t value) {
            detail::require(value > 0, "A grid cell must span at least one row.");
            state.placement.row_span = value; }, std::move(source));
    }
    /** Sets the number of columns the cell occupies. */
    cell column_span(value_source<std::size_t> auto source) const {
        return bind<std::size_t>(node_as<detail::cell_node>().column_span_binding, [](detail::cell_node& state, std::size_t value) {
            detail::require(value > 0, "A grid cell must span at least one column.");
            state.placement.column_span = value; }, std::move(source));
    }

    /** Sets alignment along the row within the cell. */
    cell horizontal_alignment(value_source<cross_alignment> auto source) const {
        return bind<cross_alignment>(node_as<detail::cell_node>().horizontal_binding, [](detail::cell_node& state, cross_alignment value) { state.placement.horizontal = value; }, std::move(source));
    }
    /** Sets alignment along the column within the cell. */
    cell vertical_alignment(value_source<cross_alignment> auto source) const {
        return bind<cross_alignment>(node_as<detail::cell_node>().vertical_binding, [](detail::cell_node& state, cross_alignment value) { state.placement.vertical = value; }, std::move(source));
    }

private:
    cell bind_stretch(node_property<std::optional<float>, invalidation::layout>& property, value_source<float> auto source) const {
        auto& state = node_as<detail::cell_node>();
        property.bind(state, [factory = as_value_factory<float>(std::move(source))] {
            const float value = factory();
            detail::require(std::isfinite(value) && value >= 0, "A stretch factor must be finite and nonnegative.");
            return std::optional(value);
        });
        return *this;
    }

    template <class T>
    cell bind(std::optional<effect>& binding, void (*apply)(detail::cell_node&, T), value_source<T> auto source) const {
        auto& state = node_as<detail::cell_node>();
        state.bind<T>(binding, [&state, apply](T value) { apply(state, value); }, as_value_factory<T>(std::move(source)));
        return *this;
    }
};

}
