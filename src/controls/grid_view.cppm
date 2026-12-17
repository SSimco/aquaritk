export module aqr.controls:grid_view;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :control_metrics;
import :field;

namespace aqr {

/** Index and interaction state passed to a grid item's builder. */
export struct grid_item_state {
    std::size_t index = 0;
    bool selected = false;
    /** The item that the keys move from, which shows a focus ring while the view has the focus. */
    bool current = false;
    bool hovered = false;

    bool operator==(const grid_item_state&) const = default;
};

/** Appearance and layout settings for a scrolling grid. */
export struct grid_view_style {
    using theme_type = control_metrics;

    /** The least width of a cell. Cells widen to fill each row. */
    std::optional<float> item_width;
    std::optional<float> spacing{};
    std::optional<color> background{};
    std::optional<color> selection{};
    std::optional<color> hover_background{};
    std::optional<float> corner_radius{};
    std::optional<aqr::size> preferred_size{};
    std::chrono::milliseconds typeahead_interval{1000};
    focus_ring_style focus_ring{};

    bool operator==(const grid_view_style&) const = default;
    /** Lists the grid style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&grid_view_style::background, &grid_view_style::selection, &grid_view_style::hover_background, &grid_view_style::corner_radius, &grid_view_style::typeahead_interval}, nested_paint_fields(&grid_view_style::focus_ring)); }
};

/** Fills unset grid styles from the theme and control metrics. */
export grid_view_style resolve_style(grid_view_style style, const theme& source, const control_metrics& metrics) {
    return {
        .item_width = style.item_width.value_or(metrics.grid_item_width),
        .spacing = style.spacing.value_or(metrics.grid_spacing),
        .background = style.background.value_or(source.colors.surface),
        .selection = style.selection.value_or(source.colors.selection),
        .hover_background = style.hover_background.value_or(source.colors.control_hover),
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .preferred_size = style.preferred_size.value_or(source.scroll_view_size),
        .typeahead_interval = style.typeahead_interval,
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

namespace detail {

template <class T, class Key>
struct grid_state {
    grid_view_style style = resolve_style(grid_view_style{}, default_theme(), control_metrics{});
    std::function<element(signal<T>, signal<grid_item_state>)> factory;
    key_selection<Key> selection;
    std::size_t min_columns = 1;
    std::size_t max_columns = std::numeric_limits<std::size_t>::max();
    std::optional<Key> hovered;
    bool show_current = false;
    bool single_click = false;
    std::shared_ptr<std::function<void(const Key&)>> on_activate;
    std::function<std::string(const T&)> label;
    std::optional<Key> context_target;
};

template <class T, class Key>
struct grid_items final : item_set<T, Key> {
    using item = typename item_set<T, Key>::item;

    grid_items(widget_node& owner, std::function<std::vector<T>()> source, std::function<Key(const T&)> key, std::shared_ptr<grid_state<T, Key>> state)
        : item_set<T, Key>(owner, std::move(source), std::move(key), {}), state(std::move(state)) {}

    grid_items(widget_node& owner, list_model<T> model, std::shared_ptr<grid_state<T, Key>> state)
        : item_set<T, Key>(owner, std::move(model), {}), state(std::move(state)) {}

    std::shared_ptr<grid_state<T, Key>> state;
    std::unordered_map<Key, signal<grid_item_state>> states;
    height_index rows;
    std::size_t columns = 1;
    float cell_width = 0;
    rect area;

    float spacing() const { return *state->style.spacing; }

    std::size_t row_count() const { return (this->item_count() + columns - 1) / columns; }

    double item_top(std::size_t index) const override { return rows.position(index / columns); }

    void items_reset() override {
        std::vector<float> next(row_count(), 0.0f);
        this->for_each_key([&](std::size_t index, const Key& current) {
            float& row = next[index / columns];
            row = std::max(row, this->height_of(current));
        });
        rows.assign(std::move(next), spacing());
    }

    void items_changed() override { items_reset(); }

    void items_removed(const std::function<bool(const Key&)>& gone) override { state->selection.remove(gone); }

    void set_width(float width) {
        const float least = *state->style.item_width;
        const float gap = spacing();
        require(std::isfinite(least) && least > 0, "Grid item widths must be finite and positive.");
        require(std::isfinite(gap) && gap >= 0, "Grid spacing must be finite and nonnegative.");
        const float fit = std::isfinite(width) ? std::floor((width + gap) / (least + gap)) : 1.0f;
        const auto fitted = static_cast<std::size_t>(std::clamp(fit, 1.0f, static_cast<float>(std::numeric_limits<std::uint32_t>::max())));
        const std::size_t next = std::clamp(fitted, state->min_columns, state->max_columns);
        cell_width = std::max(0.0f, (width - gap * static_cast<float>(next - 1)) / static_cast<float>(next));

        if (next != columns) {
            columns = next;
            items_reset();
        } else if (rows.spacing() != gap) {
            rows.set_spacing(gap);
        }
    }

    grid_item_state state_of(const item& target) const {
        return {
            .index = target.index,
            .selected = state->selection.contains(target.key),
            .current = state->selection.current == target.key,
            .hovered = state->hovered == target.key,
        };
    }

    element make_child(const item& target) override {
        const auto [place, added] = states.try_emplace(target.key, state_of(target));

        if (!added) {
            place->second.set(state_of(target));
        }

        return state->factory(target.value, place->second);
    }

    void update_states() {
        untracked([&] {
            for (const auto& current : this->shown()) {
                const auto found = states.find(current->key);

                if (found != states.end() && found->second() != state_of(*current)) {
                    found->second.set(state_of(*current));
                }
            }
        });
    }

    rect cell_bounds(std::size_t index, layout_direction direction) const {
        const std::size_t row = index / columns;
        const float gap = spacing();
        const span across = directed(span{static_cast<float>(index % columns) * (cell_width + gap), cell_width}, area.width, direction);
        return {area.x + across.start, area.y + static_cast<float>(rows.position(row)), across.length, rows.height(row)};
    }

    std::shared_ptr<item> item_under(point position, layout_direction direction) const {
        const auto found = std::ranges::find_if(this->shown(), [&](const auto& current) { return aqr::contains(cell_bounds(current->index, direction), position); });
        return found != this->shown().end() ? *found : nullptr;
    }

    void record_height(const item& target, float height) {
        const bool first = !this->has_heights();
        this->set_measured(target.key, height);

        if (first) {
            items_reset();
            return;
        }

        const std::size_t row = target.index / columns;
        const std::size_t end = std::min(this->item_count(), (row + 1) * columns);
        float tallest = 0;

        for (std::size_t index = row * columns; index < end; ++index) {
            tallest = std::max(tallest, this->height_of(this->key_at(index)));
        }

        if (rows.height(row) != tallest) {
            rows.set(row, tallest);
        }
    }

    float measure_item(const item& target, float scale) {
        target.child.measure_width(scale);
        const float height = bounded_preferred(target.child.measure_height(cell_width, scale));
        record_height(target, height);
        return rows.height(target.index / columns);
    }
};

template <class T, class Key>
class grid_body final : public scroll_node {
public:
    template <class... Args>
    explicit grid_body(Args&&... args) : scroll_node(scroll_direction::vertical), cells(*this, std::forward<Args>(args)...) {}

    grid_items<T, Key> cells;
    std::function<bool(const mouse_event&)> handle_mouse;

    void inspect(diagnostics& into) const override {
        cells.for_each_child([&](const element& child) { into.child(child); });
    }

    rect cell_bounds(std::size_t index) const { return cells.cell_bounds(index, layout_direction()); }
    std::shared_ptr<typename grid_items<T, Key>::item> item_under(point position) const { return cells.item_under(position, layout_direction()); }

    void reveal_item(std::size_t index, float height) {
        const float start = static_cast<float>(cells.item_top(index));
        const float page = viewport().height;
        float next = offset().y;

        if (start < next) {
            next = start;
        } else if (start + height > next + page) {
            next = std::min(start, start + height - page);
        }

        cells.scroll_to_item(index, next - start);
    }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override { cells.for_each_child(visit); }
    void for_each_focus_child(const std::function<void(const element&)>& visit) const override { cells.for_each_focus_child(visit); }

    axis_constraints measure_width(float) override { return {.preferred = style().preferred_size->width, .stretch = 1}; }
    axis_constraints measure_height(float, float) override { return {.preferred = style().preferred_size->height, .stretch = 1}; }

    float content_height_at(float width) override {
        cells.set_width(width);
        return static_cast<float>(cells.rows.total());
    }

    void arrange(rect) override {
        const bool at_end = placed_ && maximum_offset().y > 0 && offset().y >= maximum_offset().y;
        placed_ = true;
        const auto target = cells.take_top_item();
        const float requested = offset().y;
        const std::size_t count = cells.item_count();

        for (int pass = 0; pass < 3; ++pass) {
            float next = requested;

            if (target && count > 0) {
                next = static_cast<float>(cells.item_top(std::min(target->first, count - 1))) + target->second;
            } else if (at_end) {
                next = std::numeric_limits<float>::max();
            }

            const double total = cells.rows.total();
            place_content({offset().x, next});

            if (cells.rows.total() == total) {
                break;
            }
        }
    }

    void arrange_content(rect content, rect viewport) override {
        cells.area = content;
        cells.set_width(content.width);
        const float view_top = std::max(0.0f, viewport.y - content.y);
        const float bottom = view_top + viewport.height;
        const std::size_t count = cells.item_count();
        std::size_t first = count;
        std::size_t last = count;

        if (count > 0) {
            std::size_t row = cells.rows.index_at(view_top);
            first = row * cells.columns;
            last = first;

            while (row < cells.rows.size() && cells.rows.position(row) < bottom) {
                const std::size_t end = std::min(count, (row + 1) * cells.columns);

                for (std::size_t index = row * cells.columns; index < end; ++index) {
                    const auto added = cells.show(index);

                    if (!mounted()) {
                        return;
                    }

                    cells.measure_item(*added, scale());
                }

                last = end;
                ++row;
            }
        }

        cells.hide_outside(first, last, view_top);
        std::erase_if(cells.states, [&](const auto& entry) { return !cells.shown_item(entry.first); });
        cells.update_states();

        for (const auto& current : cells.shown()) {
            arrange_child(current->child, cell_bounds(current->index));
        }
    }

    void paint_content(canvas& target) const override {
        const auto& style = cells.state->style;
        std::optional<rect> ring;

        for (const auto& current : cells.shown()) {
            const rect cell = cell_bounds(current->index);

            if (cells.state->selection.contains(current->key)) {
                target.fill_rounded_rect(cell, *style.corner_radius, *style.selection);
            } else if (cells.state->hovered == current->key) {
                target.fill_rounded_rect(cell, *style.corner_radius, *style.hover_background);
            }

            current->child.paint(target);

            if (cells.state->show_current && cells.state->selection.current == current->key) {
                ring = cell;
            }
        }

        if (ring) {
            target.stroke_rounded_rect(*ring, *style.corner_radius, *style.focus_ring.width, *style.focus_ring.stroke);
        }
    }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t index) const override {
        if (index >= cells.shown().size()) {
            return std::nullopt;
        }

        const auto& target = *cells.shown()[index];
        a11y::node shown;
        shown.role = a11y::role::list_item;
        shown.position = target.index + 1;
        shown.set_size = cells.item_count();
        shown.bounds = cell_bounds(target.index);

        if (cells.state->selection.enabled()) {
            shown.selected = cells.state->selection.contains(target.key);
        }

        return std::pair{target.accessibility_id, std::move(shown)};
    }

    bool on_key(const key_event&) override { return false; }

    bool on_mouse(const mouse_event& event) override {
        const bool over_content = !on_scroll_bar(event.position);

        if (event.type == mouse_event_type::press && handle_mouse && over_content) {
            return handle_mouse(event);
        }

        bool used = false;

        if (handle_mouse && (event.type == mouse_event_type::move || event.type == mouse_event_type::enter || event.type == mouse_event_type::leave)) {
            used = handle_mouse(event);
        }

        return scroll_node::on_mouse(event) || used;
    }

private:
    bool placed_ = false;
};

template <class T, class Key>
class grid_view_node final : public styled_widget_node<grid_view_style> {
public:
    using state_type = grid_state<T, Key>;
    using body_type = grid_body<T, Key>;

    template <class... Args>
    explicit grid_view_node(std::shared_ptr<state_type> shared, Args&&... args)
        : state(shared), body_node(std::make_shared<body_type>(std::forward<Args>(args)..., shared)), body(body_node) {
        attach_child(body);
        add_effect([this] {
            selection_binds_();
            state->selection.refresh();
            items().update_states();
            invalidate_paint();
            invalidate_accessibility();
        });
    }

    std::shared_ptr<state_type> state;
    std::shared_ptr<body_type> body_node;
    widget body;

    grid_items<T, Key>& items() const { return body_node->cells; }

    void inspect(diagnostics& into) const override { into.kind("grid_view").child(body); }

    void bind_selection() { selection_binds_.set(untracked(selection_binds_) + 1); }

    void set_columns(std::size_t min, std::size_t max) {
        state->min_columns = min;
        state->max_columns = max;
        invalidate_layout();
    }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(body); }

    void for_each_focus_child(const std::function<void(const element&)>& visit) const override {
        if (const auto found = items().focused_item()) {
            visit(found->child);
        }
    }

    bool focusable() const override { return !disabled(); }

    void on_mount() override {
        body_node->handle_mouse = [weak = std::weak_ptr(std::static_pointer_cast<grid_view_node>(keep_alive()))](const mouse_event& event) {
            const auto self = weak.lock();
            return self && self->on_items_mouse(event);
        };
    }

    void on_unmount() override { state->hovered.reset(); }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.alt || event.modifiers.super || !has_focus()) {
            return false;
        }

        const std::size_t count = items().item_count();

        if (count == 0) {
            return false;
        }

        const auto held = event.modifiers;
        const std::size_t columns = items().columns;
        const auto from = current_index();
        const std::size_t index = from.value_or(std::min(items().first_shown(), count - 1));
        const std::size_t last = count - 1;
        const auto move = [&](std::size_t next) {
            choose(next, held, true);
            reveal(next);
            return true;
        };
        switch (directed_key(event.key, layout_direction())) {
        case key::up:
            if (!from) {
                return move(index);
            }

            return index >= columns && move(index - columns);
        case key::down:
            if (!from) {
                return move(index);
            }

            if (index / columns == last / columns) {
                return false;
            }

            return move(std::min(index + columns, last));
        case key::left:
            if (!from) {
                return move(index);
            }

            return index > 0 && move(index - 1);
        case key::right:
            if (!from) {
                return move(index);
            }

            return index < last && move(index + 1);
        case key::page_up: {
            const std::size_t distance = page_rows() * columns;
            return index > 0 && move(index >= distance ? index - distance : index % columns);
        }
        case key::page_down: {
            const std::size_t distance = page_rows() * columns;

            if (index / columns == last / columns) {
                return index < last && move(last);
            }

            return move(std::min(index + distance, last));
        }
        case key::home:
            return move(0);
        case key::end:
            return move(last);
        case key::space:
            if (held.control && !held.shift) {
                state->selection.current = items().key_at(index);
                state->selection.toggle(items().key_at(index));
                changed_states();
                return true;
            }

            choose(index, {.shift = held.shift}, false);
            return true;
        case key::a:
            if (held.control && !held.shift) {
                return state->selection.select_all(items());
            }

            break;
        case key::enter:
            if (held.control || held.shift) {
                return false;
            }

            if (from) {
                activate(items().key_at(index));
            }

            return from.has_value();
        default:
            break;
        }

        if (held.control || event.text.empty() || event.text == " ") {
            return false;
        }

        return search(event.text);
    }

    void on_keyboard_focus(bool) override {
        if (!current_index() && items().item_count() > 0) {
            state->selection.current = items().key_at(std::min(items().first_shown(), items().item_count() - 1));
            changed_states();
        }

        invalidate_paint();
    }

    void on_focus_change(bool) override { invalidate_paint(); }

    std::optional<element> context_menu_at(std::optional<point> position) override {
        state->context_target.reset();

        if (!position) {
            if (current_index()) {
                state->context_target = state->selection.current;
            }
        } else if (const auto found = body_node->item_under(*position)) {
            state->context_target = found->key;
        }

        return std::nullopt;
    }

    axis_constraints measure_width(float scale) override {
        state->style = style();
        body.measure_width(scale);
        return {.preferred = style().preferred_size->width, .stretch = 1};
    }

    axis_constraints measure_height(float width, float scale) override {
        body.measure_height(width, scale);
        return {.preferred = style().preferred_size->height, .stretch = 1};
    }

    void arrange(rect content) override {
        state->style = style();
        arrange_child(body, content);
    }

    void paint(canvas& target) const override {
        state->style = style();
        state->show_current = focus_visible();
        target.push_clip(bounds());
        target.fill_rounded_rect(content_bounds(), 0, *style().background);
        body.paint(target);
        target.pop_clip();
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::list;
        into.active_descendant = current_id();

        if (state->selection.enabled()) {
            into.selection = a11y::selection_shape{.multiple = state->selection.multiple()};
        }

        return true;
    }

    std::optional<a11y::node_id> accessibility_focus() const override { return current_id(); }

    bool accessibility_action(const a11y::action_request& request) override { return state->selection.accessibility_action(request, items()); }

private:
    std::optional<std::size_t> current_index() const {
        return state->selection.current ? items().index_of(*state->selection.current) : std::nullopt;
    }

    std::optional<a11y::node_id> current_id() const {
        if (!state->selection.current) {
            return std::nullopt;
        }

        const auto found = items().shown_item(*state->selection.current);
        return found ? std::optional(found->accessibility_id) : std::nullopt;
    }

    void changed_states() {
        items().update_states();
        invalidate_paint();
        invalidate_accessibility();
    }

    void reveal(std::size_t index) {
        const auto target = items().show(index);

        if (!mounted()) {
            return;
        }

        body_node->reveal_item(index, items().measure_item(*target, scale()));
    }

    void choose(std::size_t index, key_modifiers held, bool from_keys) {
        state->selection.current = items().key_at(index);

        if (!from_keys || !held.control || held.shift) {
            state->selection.choose(index, held, items());
        }

        changed_states();
    }

    void activate(const Key& key) {
        const auto handler = state->on_activate;

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler, key);
        }
    }

    bool set_hovered(std::optional<Key> next) {
        if (state->hovered == next) {
            return false;
        }

        state->hovered = std::move(next);
        changed_states();
        return true;
    }

    bool on_items_mouse(const mouse_event& event) {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move: {
            const auto found = body_node->item_under(event.position);
            set_hovered(found ? std::optional(found->key) : std::nullopt);
            return false;
        }
        case mouse_event_type::leave:
            set_hovered(std::nullopt);
            return false;
        case mouse_event_type::press:
            return press_items(event);
        default:
            return false;
        }
    }

    bool press_items(const mouse_event& event) {
        if (event.button != mouse_button::left && event.button != mouse_button::right) {
            return false;
        }

        const auto found = body_node->item_under(event.position);

        if (!found) {
            if (event.button == mouse_button::left && !event.modifiers.control && !event.modifiers.shift) {
                state->selection.clear();
            }

            return event.button == mouse_button::left;
        }

        const Key key = found->key;

        if (event.button == mouse_button::right) {
            state->selection.current = key;

            if (!state->selection.contains(key)) {
                state->selection.select_only(key);
            }

            changed_states();
            return true;
        }

        const auto now = timer_clock::now();
        const bool repeated = last_click_ == key && now - last_click_time_ <= untracked(system_preferences().input).double_click_interval;
        last_click_ = repeated ? std::nullopt : std::optional(key);
        last_click_time_ = now;
        choose(found->index, event.modifiers, false);
        const bool plain = !event.modifiers.shift && !event.modifiers.control;

        if (plain && (repeated || state->single_click)) {
            activate(key);
        }

        return true;
    }

    std::size_t page_rows() const {
        const float page = body_node->viewport().height;
        const float row = items().rows.size() > 0 ? items().rows.height(0) + items().spacing() : 0.0f;
        return row > 0 ? std::max(1uz, static_cast<std::size_t>(page / row)) : 1uz;
    }

    bool search(std::string_view text) {
        if (!state->label) {
            return false;
        }

        const auto now = timer_clock::now();

        if (now - last_typed_ >= style().typeahead_interval) {
            typed_.clear();
        }

        last_typed_ = now;
        typed_ += ascii_lowercase(text);
        const std::size_t count = items().item_count();

        if (count == 0) {
            return true;
        }

        const bool repeated = std::ranges::all_of(typed_, [&](char character) { return character == typed_.front(); });
        const std::string_view prefix = repeated ? std::string_view(typed_).substr(0, 1) : std::string_view(typed_);
        const std::size_t from = current_index().value_or(count - 1);
        const std::size_t start = repeated ? from + 1 : from;

        for (std::size_t step = 0; step < count; ++step) {
            const std::size_t index = (start + step) % count;
            const T value = untracked(items().value_at(index));

            if (ascii_lowercase(state->label(value)).starts_with(prefix)) {
                choose(index, {}, false);
                reveal(index);
                return true;
            }
        }

        return true;
    }

    signal<std::size_t> selection_binds_{0};
    std::optional<Key> last_click_;
    timer_clock::time_point last_click_time_;
    std::string typed_;
    timer_clock::time_point last_typed_;
};
}

/**
    A scrolling grid of items in cells of equal width, which wraps to as many columns as fit.
    Each row is as tall as its tallest item. Only the items in view are made.
*/
export template <std::copyable T, detail::list_key Key>
class grid_view : public styled_widget<grid_view<T, Key>, grid_view_style> {
    using state_type = detail::grid_state<T, Key>;
    using node_type = detail::grid_view_node<T, Key>;

public:
    /** Builds a grid cell from its reactive item and interaction state. */
    using item_factory = std::function<element(signal<T>, signal<grid_item_state>)>;

    /** Creates a grid from a range source and a key function for its items. */
    template <class Source, class KeyFunction, class Factory>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    grid_view(Source source, KeyFunction key, Factory factory)
        : styled_widget<grid_view<T, Key>, grid_view_style>(std::make_shared<node_type>(
              make_state(std::move(factory)),
              std::function<std::vector<T>()>([source = std::move(source)]() mutable {
                  if constexpr (std::invocable<Source&>) {
                      return std::ranges::to<std::vector<T>>(std::invoke(source));
                  } else {
                      return std::ranges::to<std::vector<T>>(source);
                  }
              }),
              std::function<Key(const T&)>(as_value_factory<Key, const T&>(std::move(key)))
          )) {}

    /** Creates a grid backed by a list model, using the model's stable keys. */
    template <class Factory>
        requires std::same_as<Key, model_key>
    grid_view(list_model<T> model, Factory factory)
        : styled_widget<grid_view<T, Key>, grid_view_style>(std::make_shared<node_type>(make_state(std::move(factory)), std::move(model))) {}

    /** Binds single selection to an optional item key. */
    grid_view selection(signal<std::optional<Key>> selected) const {
        auto result = *this;
        shared().selection.bind(std::move(selected));
        state().bind_selection();
        return result;
    }

    /** Binds multiple selection to a list of item keys. */
    grid_view selection(signal<std::vector<Key>> selected) const {
        auto result = *this;
        shared().selection.bind(std::move(selected));
        state().bind_selection();
        return result;
    }

    /** Limits the number of columns, which otherwise follows the width. */
    grid_view columns(std::size_t min, std::size_t max = std::numeric_limits<std::size_t>::max()) const {
        auto result = *this;
        detail::require(min > 0 && min <= max, "A grid view needs at least one column, and no more than its maximum.");
        state().set_columns(min, max);
        return result;
    }

    /**
        Calls the handler on a double click or Enter, or on a single click after
        `activate_on_single_click`.
    */
    grid_view on_activate(std::function<void(const Key&)> handler) const {
        auto result = *this;
        shared().on_activate = std::make_shared<std::function<void(const Key&)>>(std::move(handler));
        return result;
    }

    /** Enables activation on a single click instead of requiring a double click. */
    grid_view activate_on_single_click(bool enabled = true) const {
        auto result = *this;
        shared().single_click = enabled;
        return result;
    }

    /** Moves to the next item whose label starts with the typed text. */
    grid_view type_ahead(std::function<std::string(const T&)> label) const {
        auto result = *this;
        shared().label = std::move(label);
        return result;
    }

    /** Supplies the provisional row height used until visible items are measured. */
    grid_view estimated_item_height(value_source<float> auto source) const {
        auto result = *this;
        state().items().bind_estimate(as_value_factory<float>(std::move(source)));
        return result;
    }

    /** Scrolls the row containing the given item into view. */
    grid_view scroll_to_index(std::size_t index) const {
        auto result = *this;
        state().items().scroll_to_item(index);
        return result;
    }

    /** Returns the vertical scroll offset in logical units. */
    float scroll_offset() const { return state().body_node->offset().y; }

    /** Returns the current number of columns. */
    std::size_t column_count() const { return state().items().columns; }

    /** Returns the key of the item used for keyboard navigation, if any. */
    std::optional<Key> current_item() const { return shared().selection.current; }

    /** The item that the context menu opened for, if it opened on one. */
    std::optional<Key> context_target() const { return shared().context_target; }

private:
    template <class Factory>
    static std::shared_ptr<state_type> make_state(Factory factory) {
        auto shared = std::make_shared<state_type>();

        if constexpr (std::is_invocable_r_v<element, Factory&, signal<T>, signal<grid_item_state>>) {
            shared->factory = std::move(factory);
        } else {
            static_assert(std::is_invocable_r_v<element, Factory&, signal<T>>, "A grid view factory takes signal<T>, and optionally signal<grid_item_state>, and returns an element.");
            shared->factory = [factory = std::move(factory)](signal<T> item, signal<grid_item_state>) mutable { return element(factory(std::move(item))); };
        }

        return shared;
    }

    node_type& state() const { return this->template node_as<node_type>(); }
    state_type& shared() const { return *state().state; }
};

/** Deduces item and key types from a range source and its key function. */
export template <class Source, class KeyFunction, class Factory>
grid_view(Source, KeyFunction, Factory)
    -> grid_view<detail::list_value_t<Source>, std::remove_cvref_t<std::invoke_result_t<KeyFunction&, const detail::list_value_t<Source>&>>>;

/** Uses the model's value type and stable model keys. */
export template <class T, class Factory>
grid_view(list_model<T>, Factory) -> grid_view<T, model_key>;

}
