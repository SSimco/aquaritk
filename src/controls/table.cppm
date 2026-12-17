export module aqr.controls:table;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :control_metrics;
import :pane;

namespace aqr {

/** The direction in which a table column is sorted. */
export enum class sort_order {
    ascending,
    descending,
};

/** The requested sort column and direction. */
export struct table_sort {
    std::size_t column = 0;
    sort_order order = sort_order::ascending;

    bool operator==(const table_sort&) const = default;
};

/** Identifies a row or column addressed by a table interaction. */
export template <class Key>
struct table_target {
    std::optional<Key> row;
    std::size_t column = 0;

    bool operator==(const table_target&) const = default;
};

/** Position and interaction state passed to a table row builder. */
export struct table_row_state {
    std::size_t index = 0;
    bool selected = false;
    bool hovered = false;

    bool operator==(const table_row_state&) const = default;
};

/** Chooses the grid lines shown between table cells. */
export enum class table_lines {
    none,
    horizontal,
    vertical,
    both,
};

/** Appearance and spacing of table rows, cells, and headers. */
export struct table_style {
    using theme_type = control_metrics;

    text_style header_text{};
    icon_style header_icon{};
    std::optional<float> header_icon_spacing{};
    std::optional<insets> header_padding;
    std::optional<insets> cell_padding;
    std::optional<color> header_background{};
    std::optional<color> header_hover_background{};
    std::optional<color> background{};
    std::optional<color> alternate_background{};
    std::optional<color> row_hover_background{};
    std::optional<color> selection{};
    std::optional<color> grid_line{};
    std::optional<float> grid_line_width;
    table_lines lines = table_lines::horizontal;
    std::optional<color> sort_indicator{};
    std::optional<float> sort_indicator_size{};
    std::optional<float> sort_indicator_width{};
    std::optional<float> column_width;
    std::optional<float> min_column_width{};
    std::optional<float> resize_handle_width{};
    std::optional<aqr::size> preferred_size{};
    focus_ring_style focus_ring{};

    bool operator==(const table_style&) const = default;
    /** Lists the table style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&table_style::header_background, &table_style::header_hover_background, &table_style::background, &table_style::alternate_background, &table_style::row_hover_background, &table_style::selection, &table_style::grid_line, &table_style::lines, &table_style::sort_indicator, &table_style::sort_indicator_size, &table_style::sort_indicator_width, &table_style::resize_handle_width}, nested_paint_fields(&table_style::header_text), nested_paint_fields(&table_style::header_icon), nested_paint_fields(&table_style::focus_ring)); }
};

/** Fills unset table styles from the theme and control metrics. */
export table_style resolve_style(table_style style, const theme& source, const control_metrics& metrics) {
    auto header_text = resolve_style(std::move(style.header_text), source);
    auto header_icon = resolve_style({.fill = style.header_icon.fill.value_or(*header_text.fill), .size = style.header_icon.size, .tinted = style.header_icon.tinted}, source);
    const float indicator = style.sort_indicator_size.value_or(std::round(*header_text.size * 0.6f));
    return {
        .header_text = std::move(header_text),
        .header_icon = std::move(header_icon),
        .header_icon_spacing = style.header_icon_spacing.value_or(metrics.icon_spacing),
        .header_padding = style.header_padding.value_or(metrics.field_padding),
        .cell_padding = style.cell_padding.value_or(metrics.field_padding),
        .header_background = style.header_background.value_or(source.colors.control),
        .header_hover_background = style.header_hover_background.value_or(source.colors.control_hover),
        .background = style.background.value_or(source.colors.surface),
        .alternate_background = style.alternate_background.value_or(source.colors.surface),
        .row_hover_background = style.row_hover_background.value_or(source.colors.control_hover),
        .selection = style.selection.value_or(source.colors.selection),
        .grid_line = style.grid_line.value_or(source.colors.border),
        .grid_line_width = style.grid_line_width.value_or(source.border_width),
        .lines = style.lines,
        .sort_indicator = style.sort_indicator.value_or(source.colors.muted_text),
        .sort_indicator_size = indicator,
        .sort_indicator_width = style.sort_indicator_width.value_or(metrics.mark_width),
        .column_width = style.column_width.value_or(metrics.table_column_width),
        .min_column_width = style.min_column_width.value_or(metrics.table_min_column_width),
        .resize_handle_width = style.resize_handle_width.value_or(metrics.table_resize_handle_width),
        .preferred_size = style.preferred_size.value_or(source.scroll_view_size),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

namespace detail {

template <class T>
struct table_column_state {
    std::function<std::string()> title;
    std::function<element(signal<T>)> cell;
    std::optional<signal<float>> width_source;
    std::optional<float> width;
    std::optional<float> min_width;
    float max_width = std::numeric_limits<float>::infinity();
    float stretch = 0;
    std::optional<bool> sortable;
    signal<std::size_t> configuration = 0;
    cross_alignment alignment = cross_alignment::center;
    bool resized = false;
    bool in_table = false;
    std::optional<element> header_menu;
    std::function<std::string()> header_tooltip;
    std::function<image_content()> header_icon;
    text_alignment header_alignment = text_alignment::start;
    std::function<bool()> visible;
};

template <class T, class Key>
struct table_state {
    std::vector<std::shared_ptr<table_column_state<T>>> columns;
    table_style style = resolve_style(table_style{}, default_theme(), control_metrics{});
    std::vector<span> places;
    float width = 0;
    std::vector<std::size_t> order;
    std::optional<signal<std::vector<std::size_t>>> order_source;
    std::vector<signal<bool>> hidden;
    std::vector<std::size_t> shown;
    std::optional<rect> cell_viewport;
    std::vector<std::size_t> viewport_columns;

    key_selection<Key> selection;
    std::size_t current_column = 0;
    bool show_current = false;
    bool cell_focus = true;

    std::optional<signal<std::optional<table_sort>>> sort;
    std::shared_ptr<std::function<void(const Key&)>> on_activate;
    std::shared_ptr<std::function<bool(const Key&, std::size_t)>> on_cell_activate;
    std::shared_ptr<std::function<std::optional<color>(const T&, table_row_state)>> row_background;
    std::optional<table_target<Key>> context_target;

    static std::vector<std::size_t> normalized(const std::vector<std::size_t>& wanted, std::size_t count) {
        std::vector<std::size_t> result;
        std::vector<bool> placed(count);

        for (const std::size_t column : wanted) {
            if (column < count && !placed[column]) {
                placed[column] = true;
                result.push_back(column);
            }
        }

        for (std::size_t column = 0; column < count; ++column) {
            if (!placed[column]) {
                result.push_back(column);
            }
        }

        return result;
    }

    void update_shown() {
        shown.clear();

        for (const std::size_t column : order) {
            if (!untracked(hidden[column])) {
                shown.push_back(column);
            }
        }
    }

    std::optional<std::size_t> position_of(std::size_t column) const {
        const auto found = std::ranges::find(shown, column);
        return found == shown.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - shown.begin()));
    }

    std::vector<std::size_t> visiting_order() const {
        auto result = shown;

        for (const std::size_t column : order) {
            if (std::ranges::find(shown, column) == shown.end()) {
                result.push_back(column);
            }
        }

        return result;
    }

    axis_constraints column_constraints(const table_column_state<T>& column) const {
        const float preferred = column.width_source ? untracked([&] { return (*column.width_source)(); })
                                                    : column.width.value_or(*style.column_width);
        const float min = column.min_width.value_or(*style.min_column_width);
        return {.min = min, .preferred = preferred, .max = std::max(column.max_width, min), .stretch = column.resized ? 0 : column.stretch};
    }

    float natural_width() const {
        float total = 0;

        for (const std::size_t column : shown) {
            total += bounded_preferred(column_constraints(*columns[column]));
        }

        return total;
    }

    void place_columns(float view_width) {
        std::vector<axis_constraints> items;
        items.reserve(shown.size());

        for (const std::size_t column : shown) {
            items.push_back(column_constraints(*columns[column]));
        }

        const float natural = natural_width();
        const bool stretches = std::ranges::any_of(items, [](const auto& item) { return item.stretch > 0; });
        const auto lengths = solve_lengths(items, stretches ? std::max(view_width, natural) : natural);
        places.assign(columns.size(), span{});
        float start = 0;

        for (std::size_t index = 0; index < shown.size(); ++index) {
            places[shown[index]] = {start, lengths[index]};
            start += lengths[index];
        }

        width = start;
    }
};

template <class T, class Key>
class table_row_node final : public widget_node {
public:
    table_row_node(std::shared_ptr<table_state<T, Key>> shared, signal<T> item) : shared(std::move(shared)), item(std::move(item)) {
        if (!this->shared->cell_viewport) {
            cells_.reserve(this->shared->columns.size());

            for (std::size_t column = 0; column < this->shared->columns.size(); ++column) {
                cells_.push_back({column, make_cell(column)});
            }
        }
    }

    std::shared_ptr<table_state<T, Key>> shared;
    signal<T> item;
    mutable std::optional<bool> accessibility_selected;

    void inspect(diagnostics& into) const override {
        into.kind("table_row").children({});

        for (const auto& cell : cells_) {
            into.child(cell.child);
        }
    }

    element cell(std::size_t column) const {
        if (const auto found = find_cell(column); found != cells_.end()) {
            return found->child;
        }

        return {};
    }

    element ensure_cell(std::size_t column) {
        if (const auto found = find_cell(column); found != cells_.end()) {
            return found->child;
        }

        auto child = make_cell(column);

        if (!mounted()) {
            return {};
        }

        cells_.push_back({column, child});

        widget_node_access::attach_item(*this, child);

        return child;
    }

    std::optional<std::size_t> focused_column() const {
        const auto found = std::ranges::find_if(cells_, [](const auto& entry) { return entry.child.contains_focus(); });
        return found != cells_.end() ? std::optional(found->column) : std::nullopt;
    }

    std::optional<color> background(table_row_state row) {
        row.hovered = state().hovered;
        const auto& style = shared->style;
        std::optional<color> own;

        if (shared->row_background) {
            own = row_background(row);
        } else if (!hover_binding_) {
            painting_ = &row;
            background_binding_.emplace([this] {
                state_signal()();

                if (!painting_) {
                    invalidate_paint();
                }
            });
            painting_ = nullptr;
            hover_binding_ = true;
        }

        if (own) {
            return own;
        }

        if (row.selected) {
            return *style.selection;
        }

        if (row.hovered) {
            return *style.row_hover_background;
        }

        if (row.index % 2 == 1) {
            return *style.alternate_background;
        }

        return std::nullopt;
    }

    a11y::node_id cell_id(std::size_t index) const {
        while (cell_ids_.size() <= index) {
            cell_ids_.push_back(a11y::new_node_id());
        }

        return cell_ids_[index];
    }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override {
        if (shared->cell_viewport) {
            for (const auto& cell : cells_) {
                visit(cell.child);
            }

            return;
        }

        for (const std::size_t column : shared->visiting_order()) {
            visit(cells_[column].child);
        }
    }

    void for_each_accessibility_child(const std::function<void(const element&)>& visit) const override {
        for (const std::size_t column : shared->shown) {
            visit(cell(column));
        }
    }

    void for_each_hit_child(point position, const std::function<void(const element&)>& visit) const override {
        if (!shared->cell_viewport) {
            widget_node::for_each_hit_child(position, visit);
            return;
        }

        for (const auto& cell : cells_) {
            if (aqr::contains(cell_bounds(cell.column), position)) {
                visit(cell.child);
                return;
            }
        }
    }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t index) const override {
        if (index >= shared->shown.size()) {
            return std::nullopt;
        }

        const std::size_t column = shared->shown[index];
        a11y::node cell;
        cell.role = a11y::role::cell;
        cell.column = index;
        cell.selected = accessibility_selected;
        cell.bounds = cell_bounds(column);
        return std::pair{cell_id(column), std::move(cell)};
    }

    axis_constraints measure_width(float) override { return content_sized(shared->width); }

    axis_constraints measure_height(float, float scale) override {
        const insets& padding = *shared->style.cell_padding;
        heights_.assign(cells_.size(), axis_constraints{});
        float tallest = 0;

        for (const std::size_t column : shared->shown) {
            if (column >= cells_.size() || column >= shared->places.size()) {
                continue;
            }

            const auto& cell = cells_[column].child;
            cell.measure_width(scale);
            heights_[column] = cell.measure_height(std::max(0.0f, shared->places[column].length - padding.start - padding.end), scale);
            tallest = std::max(tallest, bounded_preferred(heights_[column]));
        }

        return content_sized(tallest + padding.top + padding.bottom);
    }

    void arrange(rect) override {
        const insets& padding = *shared->style.cell_padding;

        if (shared->cell_viewport) {
            sync_cells();

            if (!mounted()) {
                return;
            }

            for (const auto& [column, child] : cells_) {
                const rect inner = shrunk_by(cell_bounds(column), padding, layout_direction());
                child.measure_width(scale());
                auto height = child.measure_height(std::max(0.0f, inner.width), scale());
                const float available = std::max(0.0f, inner.height);
                height.min = std::min(height.min, available);
                const span across = arrange_across(height, shared->columns[column]->alignment, available);
                arrange_child(child, {inner.x, inner.y + across.start, std::max(0.0f, inner.width), across.length});
            }

            return;
        }

        for (const std::size_t index : shared->shown) {
            if (index >= heights_.size()) {
                continue;
            }

            const rect inner = shrunk_by(cell_bounds(index), padding, layout_direction());
            const span across = arrange_across(heights_[index], shared->columns[index]->alignment, std::max(0.0f, inner.height));
            arrange_child(cells_[index].child, {inner.x, inner.y + across.start, std::max(0.0f, inner.width), across.length});
        }
    }

    void paint(canvas& target) const override {
        const auto paint_cell = [&](std::size_t column, const element& child) {
            target.push_clip(cell_bounds(column));
            child.paint(target);
            target.pop_clip();
        };

        if (shared->cell_viewport) {
            for (const auto& [column, child] : cells_) {
                if (in_viewport(column)) {
                    paint_cell(column, child);
                }
            }

            return;
        }

        for (const std::size_t column : shared->shown) {
            paint_cell(column, cells_[column].child);
        }
    }

    void on_unmount() override {
        background_binding_.reset();
        hover_binding_ = false;
    }

private:
    struct cell_entry {
        std::size_t column = 0;
        element child;
    };

    std::vector<cell_entry>::const_iterator find_cell(std::size_t column) const {
        if (!shared->cell_viewport) {
            return column < cells_.size() ? cells_.begin() + static_cast<std::ptrdiff_t>(column) : cells_.end();
        }

        return std::ranges::find(cells_, column, &cell_entry::column);
    }

    element make_cell(std::size_t column) {
        const auto hidden = shared->hidden[column];
        auto child = untracked([&] { return shared->columns[column]->cell(item); });
        return widget(std::make_shared<pane_node>(std::move(child))).visible([hidden] { return !hidden(); });
    }

    bool row_in_viewport() const {
        const rect row = bounds();
        const rect viewport = *shared->cell_viewport;
        return viewport.height > 0 && row.y + row.height > viewport.y && row.y < viewport.y + viewport.height;
    }

    bool in_viewport(std::size_t column) const {
        const rect cell = cell_bounds(column);
        const rect viewport = *shared->cell_viewport;
        return row_in_viewport() && cell.width > 0 && viewport.width > 0 && cell.x + cell.width > viewport.x && cell.x < viewport.x + viewport.width;
    }

    void sync_cells() {
        std::vector<element> removed;
        std::erase_if(cells_, [&](const auto& entry) {
            if (in_viewport(entry.column) || entry.child.contains_focus()) {
                return false;
            }

            removed.push_back(entry.child);
            return true;
        });

        for (const auto& child : removed) {
            widget_node_access::detach_item(*this, child);
        }

        if (row_in_viewport()) {
            for (const std::size_t column : shared->viewport_columns) {
                ensure_cell(column);

                if (!mounted()) {
                    return;
                }
            }
        }
    }

    std::optional<color> row_background(const table_row_state& row) {
        hover_binding_ = false;
        painting_ = &row;
        painted_background_.reset();

        background_binding_.emplace([this, fn = shared->row_background] {
            state_signal()();

            if (!painting_) {
                invalidate_paint();
                return;
            }

            painted_background_ = aqr::detail::invoke_callback(*fn, item(), *painting_);
        });

        painting_ = nullptr;
        return painted_background_;
    }

    rect cell_bounds(std::size_t index) const {
        const rect box = bounds();
        const span place = directed(index < shared->places.size() ? shared->places[index] : span{}, box.width, layout_direction());
        return {box.x + place.start, box.y, place.length, box.height};
    }

    std::optional<effect> background_binding_;
    bool hover_binding_ = false;
    const table_row_state* painting_ = nullptr;
    std::optional<color> painted_background_;
    std::vector<cell_entry> cells_;
    std::vector<axis_constraints> heights_;
    mutable std::vector<a11y::node_id> cell_ids_;
};

template <class T, class Key>
struct table_rows final : list_items<T, Key> {
    using item = typename list_items<T, Key>::item;
    using cell_place = std::pair<std::shared_ptr<item>, std::size_t>;

    table_rows(widget_node& owner, std::function<std::vector<T>()> source, std::function<Key(const T&)> key, std::shared_ptr<table_state<T, Key>> state)
        : list_items<T, Key>(owner, std::move(source), std::move(key), row_factory(state)), state(std::move(state)) {}

    table_rows(widget_node& owner, list_model<T> model, std::shared_ptr<table_state<T, Key>> state)
        : list_items<T, Key>(owner, std::move(model), row_factory(state)), state(std::move(state)) {}

    std::shared_ptr<table_state<T, Key>> state;

    static std::function<element(signal<T>)> row_factory(std::shared_ptr<table_state<T, Key>> state) {
        return [state = std::move(state)](signal<T> item) {
            return element(widget(std::make_shared<table_row_node<T, Key>>(state, std::move(item))));
        };
    }

    static table_row_node<T, Key>& cells_of(const item& target) { return *target.child.template widget_node_as<table_row_node<T, Key>>(); }

    std::optional<a11y::node_id> current_id() const {
        if (!state->selection.current) {
            return std::nullopt;
        }

        const auto found = this->shown_item(*state->selection.current);

        if (!found) {
            return std::nullopt;
        }

        if (!state->cell_focus) {
            return found->accessibility_id;
        }

        return cells_of(*found).cell_id(state->current_column);
    }

    void items_removed(const std::function<bool(const Key&)>& gone) override { state->selection.remove(gone); }

    std::optional<cell_place> cell_at(point position, layout_direction direction) const {
        for (const auto& current : this->shown()) {
            const rect box = element_access::node_of(current->child)->bounds();

            if (position.y < box.y || position.y >= box.y + box.height) {
                continue;
            }

            for (const std::size_t column : state->shown) {
                const span place = directed(state->places[column], box.width, direction);

                if (position.x >= box.x + place.start && position.x < box.x + place.start + place.length) {
                    return cell_place{current, column};
                }
            }

            return std::nullopt;
        }

        return std::nullopt;
    }

    std::optional<cell_place> focused_cell() const {
        const auto target = this->focused_item();

        if (!target) {
            return std::nullopt;
        }

        if (const auto column = cells_of(*target).focused_column()) {
            return cell_place{target, *column};
        }

        return std::nullopt;
    }
};

template <class T, class Key>
class table_body final : public list_view_node<T, Key, table_rows<T, Key>> {
    using base = list_view_node<T, Key, table_rows<T, Key>>;

public:
    template <class... Args>
    explicit table_body(Args&&... args) : base(std::forward<Args>(args)...) {
        this->set_direction(scroll_direction::both);
    }

    std::function<bool(const mouse_event&)> press_rows;

    using base::reveal_item;

    void inspect(diagnostics& into) const override {
        into.kind("table_body").children({});
        this->rows.for_each_child([&](const element& child) { into.child(child); });
    }

    float line_step() const { return *this->style().line_step; }

    std::optional<typename table_rows<T, Key>::cell_place> cell_at(point position) const { return this->rows.cell_at(position, this->layout_direction()); }

protected:
    void fit_content() override {
        auto& state = *this->rows.state;
        this->set_content_size({state.natural_width(), static_cast<float>(this->rows.heights.total())});
        state.place_columns(this->viewport().width);
        this->set_content_size({state.width, static_cast<float>(this->rows.heights.total())});
    }

    void arrange_content(rect content, rect viewport) override {
        area_ = content;
        auto& state = *this->rows.state;

        if (state.cell_viewport) {
            state.cell_viewport = viewport;
            state.viewport_columns.clear();
            const float first = this->offset().x;
            const float last = first + viewport.width;

            if (first < last) {
                const auto begin = std::ranges::partition_point(state.shown, [&](std::size_t column) {
                    const span place = state.places[column];
                    return place.start + place.length <= first;
                });

                for (const std::size_t column : std::ranges::subrange(begin, state.shown.end())) {
                    const span place = state.places[column];

                    if (place.start >= last) {
                        break;
                    }

                    if (place.length > 0) {
                        state.viewport_columns.push_back(column);
                    }
                }
            }
        }

        base::arrange_content(content, viewport);
    }

    bool describe_accessibility(a11y::node&) const override { return false; }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t index) const override {
        const auto& shown = this->rows.shown();

        if (index >= shown.size()) {
            return std::nullopt;
        }

        const auto& target = *shown[index];
        const auto& state = *this->rows.state;
        a11y::node row;
        row.role = a11y::role::row;
        row.position = target.index + 1;
        row.set_size = this->rows.item_count();

        if (state.selection.enabled()) {
            row.selected = state.selection.contains(target.key);
        }

        table_rows<T, Key>::cells_of(target).accessibility_selected = row.selected;
        row.bounds = element_access::node_of(target.child)->bounds();
        return std::pair{target.accessibility_id, std::move(row)};
    }

    bool on_key(const key_event&) override { return false; }

    bool on_mouse(const mouse_event& event) override {
        if (event.type == mouse_event_type::press && press_rows && !this->on_scroll_bar(event.position)) {
            return press_rows(event);
        }

        return base::on_mouse(event);
    }

    void paint_content(canvas& target) const override {
        const auto& state = *this->rows.state;
        const auto& style = state.style;
        const float line = *style.grid_line_width;
        const bool horizontal = line > 0 && (style.lines == table_lines::horizontal || style.lines == table_lines::both);
        const bool vertical = line > 0 && (style.lines == table_lines::vertical || style.lines == table_lines::both);
        std::optional<rect> ring;
        float top = std::numeric_limits<float>::infinity();
        float bottom = -std::numeric_limits<float>::infinity();

        for (const auto& current : this->rows.shown()) {
            const rect box = element_access::node_of(current->child)->bounds();
            const rect band{area_.x, box.y, area_.width, box.height};
            top = std::min(top, box.y);
            bottom = std::max(bottom, box.y + box.height);

            const table_row_state shown{.index = current->index, .selected = state.selection.contains(current->key)};

            if (const auto fill = table_rows<T, Key>::cells_of(*current).background(shown)) {
                target.fill_rounded_rect(band, 0, *fill);
            }

            current->child.paint(target);

            if (horizontal) {
                target.fill_rounded_rect({band.x, band.y + band.height - line, band.width, line}, 0, *style.grid_line);
            }

            if (state.show_current && state.selection.current == current->key) {
                if (!state.cell_focus) {
                    ring = band;
                } else if (state.position_of(state.current_column)) {
                    const span place = directed(state.places[state.current_column], box.width, this->layout_direction());
                    ring = rect{box.x + place.start, box.y, place.length, box.height};
                }
            }
        }

        if (vertical && top < bottom) {
            for (const std::size_t column : state.shown) {
                const span place = directed(state.places[column], area_.width, this->layout_direction());
                const float edge = this->right_to_left() ? place.start : place.start + place.length - line;
                target.fill_rounded_rect({area_.x + edge, top, line, bottom - top}, 0, *style.grid_line);
            }
        }

        if (ring) {
            if (const auto area = target.clip(); area && !state.cell_focus) {
                const float left = std::max(ring->x, area->x);
                const float right = std::min(ring->x + ring->width, area->x + area->width);
                ring->x = left;
                ring->width = std::max(0.0f, right - left);
            }

            target.stroke_rounded_rect(*ring, 0, *style.focus_ring.width, *style.focus_ring.stroke);
        }
    }

private:
    rect area_;
};

void paint_sort_indicator(canvas& target, rect box, sort_order order, float width, color stroke) {
    const bool up = order == sort_order::ascending;
    const float near = box.y + box.height * (up ? 0.25f : 0.75f);
    const float far = box.y + box.height * (up ? 0.75f : 0.25f);
    const point tip{box.x + box.width / 2, near};
    target.draw_line({box.x, far}, tip, width, stroke);
    target.draw_line(tip, {box.x + box.width, far}, width, stroke);
}

class table_header_node final : public widget_node {
public:
    std::function<bool(const mouse_event&)> forward;
    std::function<cursor_shape()> shape;

    void inspect(diagnostics& into) const override { into.kind("table_header"); }

protected:
    void paint(canvas&) const override {}
    bool on_mouse(const mouse_event& event) override { return event.type != mouse_event_type::press && forward && forward(event); }
    cursor_shape cursor() const override { return shape ? shape() : cursor_shape::arrow; }
};

template <class T, class Key>
class table_node final : public styled_widget_node<table_style> {
public:
    using state_type = table_state<T, Key>;
    using rows_type = table_rows<T, Key>;
    using body_type = table_body<T, Key>;

    template <class... Args>
    explicit table_node(std::shared_ptr<state_type> shared, Args&&... args)
        : shared(shared), body_node(std::make_shared<body_type>(std::forward<Args>(args)..., shared)), body(body_node), rows(&body_node->rows) {
        attach_child(body);

        for (const auto& column : shared->columns) {
            auto header = std::make_shared<table_header_node>();
            header_nodes.push_back(header);
            widget shown(header);

            if (column->header_tooltip) {
                shown = shown.tooltip(column->header_tooltip);
            }

            headers.push_back(shown);
            attach_child(headers.back());
        }

        bind_columns();
        add_effect([this] {
            bindings_();
            this->shared->selection.refresh();
            invalidate_paint();
        });
        add_effect([this] {
            bindings_();

            if (this->shared->sort) {
                (*this->shared->sort)();
                invalidate_paint();
            }
        });
        add_effect([this] {
            bindings_();
            auto& state = *this->shared;

            if (!state.order_source) {
                return;
            }

            auto next = state_type::normalized((*state.order_source)(), state.columns.size());

            if (next == state.order) {
                return;
            }

            state.order = std::move(next);
            state.update_shown();
            invalidate_layout();
        });
    }

    std::shared_ptr<state_type> shared;
    std::shared_ptr<body_type> body_node;
    widget body;
    rows_type* rows;
    std::vector<std::string> titles;
    std::vector<shaped_text> shaped;
    std::vector<image_content> icons;
    std::vector<std::shared_ptr<table_header_node>> header_nodes;
    std::vector<element> headers;
    mutable a11y::node_id header_row_id = 0;
    mutable std::vector<a11y::node_id> header_ids;
    float scale_ = 1;
    float header_height = 0;
    std::optional<std::size_t> hovered;
    bool over_edge = false;
    std::optional<std::size_t> pressed;
    float press_x = 0;
    bool moving = false;
    std::optional<std::size_t> resizing;
    float resize_origin = 0;
    struct cell_press {
        Key key;
        std::size_t column = 0;
        point position;
        timer_clock::time_point time;
    };
    std::optional<cell_press> last_click;

    body_type& view() const { return *body_node; }

    void inspect(diagnostics& into) const override {
        into.kind("table");

        for (const auto& column : shared->columns) {
            into.add("column", untracked(column->title));
        }

        into.children({});
        rows->for_each_child([&](const element& child) { into.child(child); });
    }

    void rebind() { bindings_.set(untracked(bindings_) + 1); }

    using styled_widget_node::invalidate_paint;

protected:
    void bind_columns() {
        titles.assign(shared->columns.size(), {});
        icons.assign(shared->columns.size(), image());

        for (const auto& [index, column] : std::views::enumerate(shared->columns)) {
            add_effect([this, column] {
                column->configuration();
                validate_columns();

                if (column->width_source) {
                    const float next = (*column->width_source)();
                    require(std::isfinite(next) && next >= 0, "Column widths must be finite and nonnegative.");
                }

                invalidate_layout();
                invalidate_accessibility();
            });
            add_effect([this, column, index] {
                auto next = column->title();

                if (next == titles[static_cast<std::size_t>(index)]) {
                    return;
                }

                titles[static_cast<std::size_t>(index)] = std::move(next);
                invalidate_layout();
            });

            if (column->header_icon) {
                add_effect([this, column, index] {
                    auto next = column->header_icon();
                    auto& shown = icons[static_cast<std::size_t>(index)];

                    if (same_content(next, shown)) {
                        return;
                    }

                    shown = std::move(next);
                    invalidate_layout();
                });
            }

            if (column->visible) {
                add_effect([this, column, index] {
                    const bool hide = !column->visible();
                    const auto& flag = shared->hidden[static_cast<std::size_t>(index)];

                    if (untracked(flag) == hide) {
                        return;
                    }

                    flag.set(hide);
                    shared->update_shown();
                    invalidate_layout();
                });
            }
        }
    }

    void move_column(std::size_t column, std::size_t position) {
        auto shown = shared->shown;
        std::erase(shown, column);
        position = std::min(position, shown.size());
        auto next = shared->order;
        std::erase(next, column);
        const auto at = position < shown.size() ? std::ranges::find(next, shown[position])
                                                : (shown.empty() ? next.end() : std::next(std::ranges::find(next, shown.back())));
        next.insert(at, column);

        if (next == shared->order) {
            return;
        }

        shared->order = next;
        shared->update_shown();
        invalidate_layout();

        if (shared->order_source) {
            shared->order_source->set(std::move(next));
        }
    }

    std::size_t drop_position(std::size_t column, float x) const {
        std::size_t position = 0;

        for (const std::size_t other : shared->shown) {
            const rect cell = header_cell(other);

            if (other != column && (cell.x + (cell.width / 2) < x) != right_to_left()) {
                ++position;
            }
        }

        return position;
    }

    rect header_bounds() const {
        const rect area = content_bounds();
        return {area.x, area.y, area.width, std::min(header_height, area.height)};
    }

    rect header_cell(std::size_t index) const {
        const rect header = header_bounds();
        const auto& scroller = view();
        const span place = shared->places[index];
        const rect area = scroller.viewport();
        return directed({area.x - scroller.offset().x + place.start, header.y, place.length, header.height}, area, layout_direction());
    }

    std::optional<std::pair<std::size_t, bool>> header_at(point position) const {
        if (!aqr::contains(header_bounds(), position)) {
            return std::nullopt;
        }

        const float handle = *style().resize_handle_width / 2;

        for (const std::size_t index : shared->shown) {
            const rect cell = header_cell(index);

            if (std::abs(position.x - (right_to_left() ? cell.x : cell.x + cell.width)) <= handle) {
                return std::pair{index, true};
            }
        }

        for (const std::size_t index : shared->shown) {
            const rect cell = header_cell(index);

            if (position.x >= cell.x && position.x < cell.x + cell.width) {
                return std::pair{index, false};
            }
        }

        return std::nullopt;
    }

    void validate_columns() const {
        for (const auto& column : shared->columns) {
            require(column->sortable != true || shared->sort.has_value(), "A sortable column requires table.sort(signal).");
        }
    }

    bool sorts(std::size_t column) const { return shared->sort && shared->columns[column]->sortable.value_or(true); }

    std::optional<std::size_t> current_index() const { return shared->selection.current ? rows->index_of(*shared->selection.current) : std::nullopt; }

    void follow_focus() {
        if (const auto found = rows->focused_cell()) {
            shared->selection.current = found->first->key;
            shared->current_column = found->second;
        }
    }

    void set_current(const Key& key, std::size_t column) {
        shared->selection.current = key;
        shared->current_column = column;
        invalidate_paint();
    }

    void choose(std::size_t index, std::size_t column, key_modifiers held, bool from_keys) {
        set_current(rows->key_at(index), column);

        if (from_keys && held.control && !held.shift) {
            return;
        }

        shared->selection.choose(index, held, *rows);
    }

    void activate(const Key& key) {
        const auto handler = shared->on_activate;

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler, key);
        }
    }

    bool activate_cell(const Key& key, std::size_t column) {
        const auto handler = shared->on_cell_activate;
        return handler && aqr::detail::invoke_callback(*handler, key, column);
    }

    void reveal(std::size_t index, std::optional<std::size_t> column) {
        auto& scroller = view();
        const auto target = rows->show(index);

        if (!mounted()) {
            return;
        }

        const rect area = scroller.viewport();
        scroller.reveal_item(index, rows->measure_row(*target, std::max(scroller.content_size().width, area.width), scale()));

        if (column && *column < shared->places.size()) {
            const span place = shared->places[*column];
            float x = scroller.offset().x;

            if (place.start < x) {
                x = place.start;
            } else if (place.start + place.length > x + area.width) {
                x = std::min(place.start, place.start + place.length - area.width);
            }

            scroller.set_offset({x, scroller.offset().y});
        }
    }

    bool enter_cell(std::size_t index, std::size_t column) {
        const auto target = rows->show(index);

        if (!mounted()) {
            return false;
        }

        const auto cell = rows_type::cells_of(*target).ensure_cell(column);

        if (!mounted()) {
            return false;
        }

        std::vector<std::shared_ptr<node>> found;
        collect_focusable(element_access::node_of(cell), found);

        if (found.empty()) {
            return false;
        }

        set_current(target->key, column);
        reveal(index, column);
        set_focus(*element_access::updates(cell), found.front());
        found.front()->on_keyboard_focus(false);
        return true;
    }

    bool enter_row(std::size_t index) {
        for (const std::size_t column : std::vector(shared->shown)) {
            if (enter_cell(index, column)) {
                return true;
            }
        }

        return false;
    }

    bool double_click(const Key& key, std::size_t column, const mouse_event& event) {
        const auto now = timer_clock::now();
        const auto previous = std::exchange(last_click, std::nullopt);
        const bool same_row = previous && previous->key == key && now - previous->time <= untracked(system_preferences().input).double_click_interval;
        const bool repeated = same_row && (!shared->on_cell_activate ||
                                           (previous->column == column && std::hypot(previous->position.x - event.position.x, previous->position.y - event.position.y) <= 4));

        if (!repeated) {
            last_click.emplace(key, column, event.position, now);
        }

        return repeated;
    }

    bool press_rows(const mouse_event& event) {
        const bool selection_modifier = event.modifiers.shift || event.modifiers.control;

        if (shared->on_cell_activate && (event.button != mouse_button::left || selection_modifier)) {
            last_click.reset();
        }

        if (event.button != mouse_button::left && event.button != mouse_button::right) {
            return false;
        }

        const auto found = view().cell_at(event.position);

        if (!found) {
            return false;
        }

        const auto& [target, column] = *found;

        if (event.button == mouse_button::right) {
            set_current(target->key, column);

            if (!shared->selection.contains(target->key)) {
                shared->selection.select_only(target->key);
            }

            return true;
        }

        const Key key = target->key;
        const bool track_click = !shared->on_cell_activate || !selection_modifier;
        const bool repeated = track_click && double_click(key, column, event);
        choose(target->index, column, event.modifiers, false);

        if (repeated && !selection_modifier && !activate_cell(key, column)) {
            activate(key);
        }

        return true;
    }

    void toggle_sort(std::size_t column) {
        const auto previous = untracked([&] { return (*shared->sort)(); });
        const bool ascending = previous && previous->column == column && previous->order == sort_order::ascending;
        shared->sort->set(table_sort{.column = column, .order = ascending ? sort_order::descending : sort_order::ascending});
    }

    bool resize_to(float x) {
        auto& column = *shared->columns[*resizing];
        const auto limits = shared->column_constraints(column);
        const float next = clamp_to(limits, right_to_left() ? resize_origin - x : x - resize_origin);

        if (column.resized && next == limits.preferred) {
            return false;
        }

        column.resized = true;

        if (column.width_source) {
            column.width_source->set(next);
        } else {
            column.width = next;
        }

        invalidate_layout();
        return true;
    }

    bool set_hover(std::optional<std::size_t> next, bool edge) {
        if (hovered == next && over_edge == edge) {
            return false;
        }

        hovered = next;
        over_edge = edge;
        invalidate_paint();
        return true;
    }

    bool update_hover(point position) {
        const auto found = header_at(position);
        return set_hover(found ? std::optional(found->first) : std::nullopt, found && found->second);
    }

    axis_constraints measure_width(float new_scale) override {
        validate_columns();
        scale_ = new_scale;
        shared->style = style();
        rows->remeasure();
        shaped.clear();
        float tallest = 0;

        for (const auto& title : titles) {
            shaped.push_back(shape_text(style().header_text, title, scale_));
            tallest = std::max(tallest, (shaped.back().ascent + shaped.back().descent) / scale_);
        }

        if (std::ranges::any_of(icons, [](const auto& icon) { return !content_empty(icon); })) {
            tallest = std::max(tallest, *style().header_icon.size);
        }

        const insets& padding = *style().header_padding;
        header_height = tallest + padding.top + padding.bottom + *style().grid_line_width;
        body.measure_width(scale_);

        return {.preferred = style().preferred_size->width, .stretch = 1};
    }

    axis_constraints measure_height(float width, float new_scale) override {
        body.measure_height(width, new_scale);

        return {.preferred = style().preferred_size->height, .stretch = 1};
    }

    void arrange(rect area) override {
        follow_focus();
        const float header = std::min(header_height, area.height);
        arrange_child(body, {area.x, area.y + header, area.width, area.height - header});

        for (std::size_t index = 0; index < headers.size() && index < shared->places.size(); ++index) {
            arrange_child(headers[index], shared->position_of(index) ? header_cell(index) : rect{});
        }
    }

    void paint_header(canvas& target) const {
        const auto& style = this->style();
        const float scale = scale_;
        const rect header = header_bounds();

        if (header.height <= 0) {
            return;
        }

        const float line = *style.grid_line_width;
        const insets& padding = *style.header_padding;
        const auto sorted = shared->sort ? untracked([&] { return (*shared->sort)(); }) : std::nullopt;
        target.fill_rounded_rect(header, 0, *style.header_background);
        target.push_clip(directed({header.x, header.y, view().viewport().width, header.height}, header, layout_direction()));

        for (const std::size_t index : shared->shown) {
            if (index >= shaped.size()) {
                continue;
            }

            const rect cell = header_cell(index);
            const rect face{cell.x, cell.y, cell.width, std::max(0.0f, cell.height - line)};

            if ((hovered == index && !over_edge && sorts(index)) || pressed == index) {
                target.fill_rounded_rect(face, 0, *style.header_hover_background);
            }

            const rect inner = shrunk_by(face, padding, layout_direction());
            float text_width = inner.width;

            if (sorted && sorted->column == index) {
                const float size = *style.sort_indicator_size;
                text_width -= size + padding.end;
                paint_sort_indicator(target, directed({inner.x + inner.width - size, inner.y + (inner.height - size) / 2, size, size}, inner, layout_direction()), sorted->order, *style.sort_indicator_width, *style.sort_indicator);
            }

            const auto& text = shaped[index];
            const bool has_icon = index < icons.size() && !content_empty(icons[index]);
            const float icon_size = *style.header_icon.size;
            const float icon_width = has_icon ? icon_size + (text.width > 0 ? *style.header_icon_spacing : 0) : 0;
            const float extra = std::max(0.0f, text_width - icon_width - text.width / scale);
            float x = inner.x;

            if (shared->columns[index]->header_alignment == text_alignment::center) {
                x += extra / 2;
            } else if (shared->columns[index]->header_alignment == text_alignment::end) {
                x += extra;
            }

            const auto place = [&](rect part) { return directed(part, inner, layout_direction()); };
            target.push_clip(place({inner.x, face.y, std::max(0.0f, text_width), face.height}));

            if (has_icon) {
                const rect box = place({x, inner.y + (inner.height - icon_size) / 2, icon_size, icon_size});
                paint_icon(target, {box.x, box.y}, icons[index], style.header_icon);
            }

            const float text_height = (text.ascent + text.descent) / scale;
            const rect title = place({x + icon_width, 0, text.width / scale, 0});
            target.draw_text({title.x, inner.y + (inner.height - text_height) / 2 + text.ascent / scale}, text, *style.header_text.fill);
            target.pop_clip();

            if (line > 0) {
                target.fill_rounded_rect(directed({cell.x + cell.width - line, cell.y, line, cell.height}, cell, layout_direction()), 0, *style.grid_line);
            }
        }

        target.pop_clip();

        if (line > 0) {
            target.fill_rounded_rect({header.x, header.y + header.height - line, header.width, line}, 0, *style.grid_line);
        }
    }

    void paint(canvas& target) const override {
        shared->style = style();
        shared->show_current = focus_visible();
        target.push_clip(bounds());
        target.fill_rounded_rect(content_bounds(), 0, *style().background);
        paint_header(target);
        body.paint(target);
        target.pop_clip();
    }

    void on_mount() override {
        const auto weak = std::weak_ptr(std::static_pointer_cast<table_node>(keep_alive()));
        view().press_rows = [weak](const mouse_event& event) {
            const auto self = weak.lock();
            return self && self->press_rows(event);
        };

        for (const auto& header : header_nodes) {
            header->forward = [weak](const mouse_event& event) {
                const auto self = weak.lock();
                return self && self->on_mouse(event);
            };
            header->shape = [weak] {
                const auto self = weak.lock();
                return self ? self->cursor() : cursor_shape::arrow;
            };
        }
    }

    void on_unmount() override {
        pressed.reset();
        moving = false;
        resizing.reset();
        last_click.reset();
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        visit(body);

        for (const auto& header : headers) {
            visit(header);
        }
    }

    void for_each_hit_child(point position, const std::function<void(const element&)>& visit) const override {
        if (!aqr::contains(header_bounds(), position)) {
            visit(body);
        } else if (const auto found = header_at(position); found && found->first < headers.size()) {
            visit(headers[found->first]);
        }
    }

    void for_each_focus_child(const std::function<void(const element&)>& visit) const override {
        if (const auto found = rows->focused_cell()) {
            visit(rows_type::cells_of(*found->first).cell(found->second));
        }
    }

    bool focusable() const override { return !disabled(); }

    void on_focus_change(bool focused) override {
        if (!focused && shared->on_cell_activate) {
            last_click.reset();
        }

        invalidate_paint();
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::table;
        into.table = a11y::table_shape{
            .rows = rows->item_count(),
            .columns = shared->shown.size(),
        };

        if (shared->selection.enabled()) {
            into.selection = a11y::selection_shape{.multiple = shared->selection.multiple()};
        }

        into.active_descendant = rows->current_id();
        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        if (header_row_id == 0) {
            header_row_id = a11y::new_node_id();
        }

        while (header_ids.size() < headers.size()) {
            header_ids.push_back(a11y::new_node_id());
        }
        const auto sorted = shared->sort ? untracked([&] { return (*shared->sort)(); }) : std::nullopt;
        a11y::node header_row;
        header_row.role = a11y::role::row;
        header_row.bounds = header_bounds();

        for (std::size_t position = 0; position < shared->shown.size(); ++position) {
            const std::size_t index = shared->shown[position];

            if (index >= headers.size()) {
                continue;
            }

            a11y::node header;
            header.role = a11y::role::column_header;
            header.name = index < titles.size() ? titles[index] : std::string();
            header.column = position;
            header.bounds = header_cell(index);

            if (sorted && sorted->column == index) {
                header.sort = sorted->order == sort_order::ascending ? a11y::sort_order::ascending : a11y::sort_order::descending;
            }

            if (sorts(index)) {
                header.actions = {a11y::action::click};
            }

            header_row.children.push_back(header_ids[index]);
            parts.emplace_back(header_ids[index], std::move(header));
        }

        into.children.insert(into.children.begin(), header_row_id);
        parts.emplace_back(header_row_id, std::move(header_row));
    }

    std::optional<a11y::node_id> accessibility_focus() const override { return rows->current_id(); }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return shared->selection.accessibility_action(request, *rows);
        }

        const auto found = std::ranges::find(header_ids, request.target);

        if (found == header_ids.end()) {
            return false;
        }

        const auto index = static_cast<std::size_t>(found - header_ids.begin());

        if (index >= shared->columns.size() || !shared->position_of(index) || !sorts(index)) {
            return false;
        }

        toggle_sort(index);
        return true;
    }

    void on_keyboard_focus(bool) override {
        if (!current_index() && rows->item_count() > 0) {
            shared->selection.current = rows->key_at(std::min(rows->first_shown(), rows->item_count() - 1));
            shared->current_column = shared->shown.empty() ? 0 : shared->shown.front();
        }

        invalidate_paint();
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const auto held = event.modifiers;

        if (!has_focus()) {
            if (event.key != key::escape || held.control || held.shift || !rows->focused_cell()) {
                return false;
            }

            follow_focus();
            focus();
            return true;
        }

        const std::size_t count = rows->item_count();

        if (count == 0 || shared->shown.empty()) {
            return false;
        }

        const auto& shown = shared->shown;
        const std::size_t place = shared->position_of(shared->current_column).value_or(0);
        const auto from = current_index();
        const std::size_t index = from.value_or(std::min(rows->first_shown(), count - 1));
        const std::size_t column = shown[place];
        const auto move = [&](std::size_t next_index, std::size_t next_column) {
            choose(next_index, next_column, held, true);
            reveal(next_index, shared->cell_focus ? std::optional(next_column) : std::nullopt);
            return true;
        };
        const auto scroll = [&](float distance) {
            auto& scroller = view();
            return scroller.set_offset({scroller.offset().x + distance, scroller.offset().y});
        };
        const float page = view().viewport().height;
        const auto top = [&](std::size_t item) { return rows->heights.position(item); };
        switch (directed_key(event.key, layout_direction())) {
        case key::up:
            if (!from) {
                return move(index, column);
            }

            return index > 0 && move(index - 1, column);
        case key::down:
            if (!from) {
                return move(index, column);
            }

            return index + 1 < count && move(index + 1, column);
        case key::left:
            if (!shared->cell_focus) {
                return scroll(-view().line_step());
            }

            return place > 0 && move(index, shown[place - 1]);
        case key::right:
            if (!shared->cell_focus) {
                return scroll(view().line_step());
            }

            return place + 1 < shown.size() && move(index, shown[place + 1]);
        case key::page_up:
            return index > 0 && move(std::min(rows->heights.index_at(top(index) - page), index - 1), column);
        case key::page_down:
            return index + 1 < count && move(std::min(std::max(rows->heights.index_at(top(index) + page), index + 1), count - 1), column);
        case key::home:
            if (!shared->cell_focus) {
                return move(0, column);
            }

            return held.control ? move(0, shown.front()) : move(index, shown.front());
        case key::end:
            if (!shared->cell_focus) {
                return move(count - 1, column);
            }

            return held.control ? move(count - 1, shown.back()) : move(index, shown.back());
        case key::space:
            if (held.control && !held.shift) {
                shared->selection.current = rows->key_at(index);
                shared->selection.toggle(rows->key_at(index));
                invalidate_paint();
                return true;
            }

            choose(index, column, {.shift = held.shift}, false);
            return true;
        case key::a:
            if (!held.control || held.shift) {
                return false;
            }

            return shared->selection.select_all(*rows);
        case key::enter:
        case key::f2: {
            if (held.control || held.shift) {
                return false;
            }

            if (shared->cell_focus ? enter_cell(index, column) : enter_row(index)) {
                return true;
            }

            const bool activates_cell = shared->cell_focus && shared->on_cell_activate;

            if (!activates_cell && event.key != key::enter) {
                return false;
            }

            const auto row_key = rows->key_at(index);

            if (activates_cell) {
                set_current(row_key, column);
                reveal(index, column);

                if (activate_cell(row_key, column)) {
                    return true;
                }
            }

            if (event.key != key::enter) {
                return false;
            }

            activate(row_key);
            return true;
        }
        default:
            return false;
        }
    }

    std::optional<element> context_menu_at(std::optional<point> position) override {
        if (!position) {
            follow_focus();
            shared->context_target.reset();

            if (current_index()) {
                shared->context_target = table_target<Key>{.row = shared->selection.current, .column = shared->current_column};
            }

            return std::nullopt;
        }

        if (const auto found = header_at(*position)) {
            shared->context_target = table_target<Key>{.row = std::nullopt, .column = found->first};
            return shared->columns[found->first]->header_menu;
        }

        shared->context_target.reset();

        if (const auto found = view().cell_at(*position)) {
            shared->context_target = table_target<Key>{.row = found->first->key, .column = found->second};
        }

        return std::nullopt;
    }

    cursor_shape cursor() const override { return resizing || over_edge ? cursor_shape::resize_column : cursor_shape::arrow; }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move:
            if (resizing) {
                return resize_to(event.position.x);
            }

            if (pressed && !moving && std::abs(event.position.x - press_x) >= untracked(system_preferences().input).drag_threshold) {
                moving = true;
            }

            if (pressed && moving) {
                move_column(*pressed, drop_position(*pressed, event.position.x));
                return true;
            }

            return update_hover(event.position);
        case mouse_event_type::leave:
            return set_hover(std::nullopt, false);
        case mouse_event_type::press: {
            if (shared->on_cell_activate) {
                last_click.reset();
            }

            if (event.button != mouse_button::left) {
                return false;
            }

            const auto found = header_at(event.position);

            if (!found) {
                return false;
            }

            if (found->second) {
                resizing = found->first;
                const float width = header_cell(found->first).width;
                resize_origin = right_to_left() ? event.position.x + width : event.position.x - width;
                return true;
            }

            pressed = found->first;
            press_x = event.position.x;
            moving = false;
            invalidate_paint();
            return true;
        }
        case mouse_event_type::release: {
            if (event.button != mouse_button::left) {
                return false;
            }

            if (std::exchange(resizing, std::nullopt)) {
                update_hover(event.position);
                return true;
            }

            const auto column = std::exchange(pressed, std::nullopt);

            if (!column) {
                return false;
            }

            invalidate_paint();
            const auto found = header_at(event.position);

            if (!std::exchange(moving, false) && found && found->first == *column && !found->second && sorts(*column)) {
                toggle_sort(*column);
            }

            update_hover(event.position);
            return true;
        }
        case mouse_event_type::cancel: {
            const bool changed = pressed || resizing;
            pressed.reset();
            moving = false;
            resizing.reset();

            if (changed) {
                invalidate_paint();
            }

            return changed;
        }
        default:
            return false;
        }
    }

private:
    signal<std::size_t> bindings_{0};
};
}

export template <std::copyable T, detail::list_key Key>
class table;

/** Defines a column's header, cell factory, and sizing behavior. */
export template <class T>
class table_column {
public:
    /** Defines a labeled column and a factory for its cells. */
    template <value_factory<element, signal<T>> Factory>
    table_column(value_source<std::string> auto title, Factory cell)
        : state_(std::make_shared<detail::table_column_state<T>>()) {
        state_->title = as_value_factory<std::string>(std::move(title));
        state_->cell = as_value_factory<element, signal<T>>(std::move(cell));
    }

    /** Sets a fixed initial column width in logical units. */
    table_column width(float value) const {
        detail::require(std::isfinite(value) && value >= 0, "Column widths must be finite and nonnegative.");
        state_->width = value;
        state_->width_source.reset();
        state_->configuration += 1;
        return *this;
    }

    /** Binds the column width to a signal that resizing can update. */
    table_column width(signal<float> source) const {
        state_->width_source = std::move(source);
        state_->configuration += 1;
        return *this;
    }

    /** Sets the column's minimum width. */
    table_column min_width(float value) const {
        detail::require(std::isfinite(value) && value >= 0, "Column widths must be finite and nonnegative.");
        state_->min_width = value;
        state_->configuration += 1;
        return *this;
    }

    /** Sets the column's maximum width. */
    table_column max_width(float value) const {
        detail::require(!std::isnan(value) && value >= 0, "A maximum width must be nonnegative.");
        state_->max_width = value;
        state_->configuration += 1;
        return *this;
    }

    /** Controls how the column shares extra space. */
    table_column stretch(float value) const {
        detail::require(std::isfinite(value) && value >= 0, "Sizes and stretch factors must be finite and nonnegative.");
        state_->stretch = value;
        state_->resized = false;
        state_->configuration += 1;
        return *this;
    }

    /** Allows users to choose this column as the sort column. */
    table_column sortable(bool enabled = true) const {
        state_->sortable = enabled;
        state_->configuration += 1;
        return *this;
    }

    /** Aligns cell content within this column. */
    table_column alignment(cross_alignment value) const {
        detail::require(value != cross_alignment::baseline, "A table column does not support baseline alignment.");
        state_->alignment = value;
        state_->configuration += 1;
        return *this;
    }

    /** Shows a tooltip over the column header. */
    table_column header_tooltip(value_source<std::string> auto text) const {
        state_->header_tooltip = as_value_factory<std::string>(std::move(text));
        return *this;
    }

    /** Adds an icon to the column header. */
    table_column header_icon(value_source<image_content> auto source) const {
        state_->header_icon = as_value_factory<image_content>(std::move(source));
        return *this;
    }

    /** Aligns the header text. */
    table_column header_alignment(text_alignment value) const {
        state_->header_alignment = value;
        return *this;
    }

    /** Controls whether the column is shown. */
    table_column visible(value_source<bool> auto source) const {
        state_->visible = as_value_factory<bool>(std::move(source));
        return *this;
    }

    /** Supplies a context menu for the header. */
    table_column header_menu(element content) const {
        state_->header_menu = std::move(content);
        return *this;
    }

private:
    template <std::copyable, detail::list_key>
    friend class table;

    std::shared_ptr<detail::table_column_state<T>> state_;
};

/** Shows a keyed item model in scrollable rows beneath configurable column headers. */
export template <std::copyable T, detail::list_key Key>
class table : public styled_widget<table<T, Key>, table_style> {
    using state_type = detail::table_state<T, Key>;
    using node_type = detail::table_node<T, Key>;

public:
    /** Creates a keyed table from a range source and a vector of columns. */
    template <class Source, class KeyFunction>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    table(Source source, KeyFunction key, std::vector<table_column<T>> columns)
        : table(make([source = std::move(source)]() mutable {
              if constexpr (std::invocable<Source&>) {
                  return std::ranges::to<std::vector<T>>(std::invoke(source));
              } else {
                  return std::ranges::to<std::vector<T>>(source);
              }
          },
                     as_value_factory<Key, const T&>(std::move(key)), std::move(columns))) {}

    /** Creates a keyed table with columns passed as individual arguments. */
    template <class Source, class KeyFunction>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    table(Source source, KeyFunction key, std::same_as<table_column<T>> auto... columns)
        : table(std::move(source), std::move(key), std::vector<table_column<T>>{std::move(columns)...}) {}

    /** Uses the stable keys of a list model with a vector of columns. */
    table(list_model<T> model, std::vector<table_column<T>> columns)
        requires std::same_as<Key, model_key>
        : table(std::make_shared<node_type>(columns_state(std::move(columns)), std::move(model))) {}

    /** Uses a list model with columns passed as individual arguments. */
    table(list_model<T> model, std::same_as<table_column<T>> auto... columns)
        requires std::same_as<Key, model_key>
        : table(std::move(model), std::vector<table_column<T>>{std::move(columns)...}) {}

    /** Binds single-row selection to an optional row key. */
    table selection(signal<std::optional<Key>> selected) const {
        auto result = *this;
        shared().selection.bind(std::move(selected));
        state().rebind();
        return result;
    }

    /** Binds multiple-row selection to a vector of keys. */
    table selection(signal<std::vector<Key>> selected) const {
        auto result = *this;
        shared().selection.bind(std::move(selected));
        state().rebind();
        return result;
    }

    /** Binds the current sort request so the application can order its rows. */
    table sort(signal<std::optional<table_sort>> order) const {
        auto result = *this;
        shared().sort = std::move(order);
        state().rebind();
        return result;
    }

    /** Binds the order of the displayed column indexes. */
    table column_order(signal<std::vector<std::size_t>> order) const {
        auto result = *this;
        shared().order_source = std::move(order);
        state().rebind();
        return result;
    }

    /** Enables keyboard navigation across individual cells. */
    table cell_focus(bool enabled) const {
        auto result = *this;
        shared().cell_focus = enabled;
        state().invalidate_paint();
        return result;
    }

    /** Provides background colors based on the row's item and state. */
    table row_background(std::function<std::optional<color>(const T&, table_row_state)> fn) const {
        auto result = *this;
        shared().row_background = std::make_shared<std::function<std::optional<color>(const T&, table_row_state)>>(std::move(fn));
        state().invalidate_paint();
        return result;
    }

    /** Calls the handler when a row is activated. */
    table on_activate(std::function<void(const Key&)> handler) const {
        auto result = *this;
        shared().on_activate = std::make_shared<std::function<void(const Key&)>>(std::move(handler));
        return result;
    }

    /**
        Handles a double-click on a cell, or Enter or F2 on the current cell when cell navigation is enabled.
        A child control can consume the press or take keyboard focus first. The handler receives the row key and the
        column's original index. Return true to handle activation or false to allow the usual row action.
    */
    table on_cell_activate(std::function<bool(const Key&, std::size_t)> handler) const {
        auto result = *this;
        shared().on_cell_activate = handler ? std::make_shared<std::function<bool(const Key&, std::size_t)>>(std::move(handler)) : nullptr;
        state().last_click.reset();
        return result;
    }

    /** Sets the provisional height for rows not yet measured. */
    table estimated_row_height(value_source<float> auto source) const {
        auto result = *this;
        state().rows->bind_estimate(as_value_factory<float>(std::move(source)));
        return result;
    }

    /**
        Sets the full height of each row in logical units, including cell padding.
        Cells are created as they enter view on either axis. A cell can be discarded once it
        leaves view and loses focus, so keep persistent state in the model.
    */
    table row_height(float height) const {
        detail::require(std::isfinite(height) && height > 0, "Table row heights must be finite and positive.");

        if (!shared().cell_viewport) {
            shared().cell_viewport.emplace();
        }

        state().rows->set_fixed_height(height);
        return *this;
    }

    /** Scrolls the specified row into view. */
    table scroll_to_index(std::size_t index) const {
        auto result = *this;
        state().rows->scroll_to_item(index);
        return result;
    }

    /** Returns the table's scroll offset in logical units. */
    point scroll_offset() const { return state().view().offset(); }

    /** Returns the current row key and column index for keyboard navigation, if a cell is current. */
    std::optional<std::pair<Key, std::size_t>> current_cell() const {
        if (!shared().selection.current) {
            return std::nullopt;
        }

        return std::pair{*shared().selection.current, shared().current_column};
    }

    /** Returns the target for which the table's context menu opened, if any. */
    std::optional<table_target<Key>> context_target() const { return shared().context_target; }

private:
    static std::shared_ptr<state_type> columns_state(std::vector<table_column<T>> columns) {
        detail::require(!columns.empty(), "A table needs at least one column.");
        auto shared = std::make_shared<state_type>();

        for (const auto& column : columns) {
            detail::require(!column.state_->in_table, "A table column can only be in one table.");
            column.state_->in_table = true;
            shared->order.push_back(shared->columns.size());
            shared->columns.push_back(column.state_);
            shared->hidden.emplace_back(column.state_->visible && !untracked(column.state_->visible));
        }

        shared->places.assign(shared->columns.size(), span{});
        shared->update_shown();
        return shared;
    }

    static std::shared_ptr<node_type> make(std::function<std::vector<T>()> source, std::function<Key(const T&)> key, std::vector<table_column<T>> columns) {
        return std::make_shared<node_type>(columns_state(std::move(columns)), std::move(source), std::move(key));
    }

    explicit table(std::shared_ptr<node_type> node)
        : styled_widget<table<T, Key>, table_style>(std::move(node)) {}

    node_type& state() const { return this->template node_as<node_type>(); }
    state_type& shared() const { return *state().shared; }
};

/** Uses the model's item type and stable model keys. */
export template <class T, class... Columns>
table(list_model<T>, Columns...) -> table<T, model_key>;

/** Deduces the row and key types from the range source and key function. */
export template <class Source, class KeyFunction, class... Columns>
table(Source, KeyFunction, Columns...)
    -> table<detail::list_value_t<Source>, std::remove_cvref_t<std::invoke_result_t<KeyFunction&, const detail::list_value_t<Source>&>>>;

}
