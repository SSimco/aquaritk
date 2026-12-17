export module aqr.controls:splitter;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :pane;

namespace aqr {

/** Identifies one of a splitter's two panes. */
export enum class split_pane {
    start,
    end,
};

/** Appearance and input dimensions shared by horizontal and vertical splitters. */
export struct splitter_style {
    std::optional<color> divider;
    std::optional<color> active_divider;
    float thickness = 1;
    float handle_width = 8;
    float key_step = 10;
    focus_ring_style focus_ring;

    bool operator==(const splitter_style&) const = default;
    /** Lists the splitter style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&splitter_style::divider, &splitter_style::active_divider, &splitter_style::handle_width, &splitter_style::key_step}, nested_paint_fields(&splitter_style::focus_ring)); }
};

/** Fills unset divider styles from the theme. */
export splitter_style resolve_style(splitter_style style, const theme& source) {
    style.divider = style.divider.value_or(source.colors.border);
    style.active_divider = style.active_divider.value_or(source.colors.accent);
    style.focus_ring = resolve_style(std::move(style.focus_ring), source);
    return style;
}

namespace detail {

struct splitter_node;

struct split_divider_node : widget_node {
    explicit split_divider_node(splitter_node& owner) : owner(&owner) {}

    splitter_node* owner;
    bool hovered = false;
    bool dragging = false;
    float grab_offset = 0;
    std::optional<float> drag_position;

    void inspect(diagnostics& into) const override { into.kind("split_divider"); }
    rect handle() const;
    void paint(canvas& target) const override;
    bool hit(point position) const override { return aqr::contains(handle(), position); }
    cursor_shape cursor() const override;
    bool focusable() const override { return true; }
    void on_focus_change(bool) override { invalidate_paint(); }
    bool on_mouse(const mouse_event& event) override;
    bool on_key(const key_event& event) override;
    bool describe_accessibility(a11y::node& into) const override;
    bool accessibility_action(const a11y::action_request& request) override;
};

struct splitter_node : styled_widget_node<splitter_style> {
    using styled_widget_node::style;

    splitter_node(std::string_view name, axis direction, element start_pane, element end_pane)
        : name(name),
          direction(direction),
          start(widget(std::make_shared<pane_node>(std::move(start_pane))).visible([hidden = start_hidden] { return !hidden(); })),
          end(widget(std::make_shared<pane_node>(std::move(end_pane))).visible([hidden = end_hidden] { return !hidden(); })),
          divider(widget(std::make_shared<split_divider_node>(*this))) {
        for (const element& child : {start, divider, end}) {
            attach_child(child);
        }
    }

    signal<bool> start_hidden = signal<bool>(false);
    signal<bool> end_hidden = signal<bool>(false);
    std::string_view name;
    axis direction;
    element start;
    element end;
    element divider;
    node_property<split_pane, invalidation::arrange> fixed{split_pane::start};
    std::optional<binding<float>> source;
    node_property<std::optional<float>, invalidation::arrange> position;
    float fixed_size = 0;
    float fixed_min = 0;
    float fixed_max = 0;
    std::array<axis_constraints, 2> panes{};
    float shown_start = 0;
    bool start_collapsible = false;
    bool end_collapsible = false;
    std::optional<effect> start_collapsible_binding;
    std::optional<effect> end_collapsible_binding;
    std::optional<binding<std::optional<split_pane>>> collapsed_source;
    std::optional<effect> collapsed_binding;
    std::optional<split_pane> collapsed_request;

    bool horizontal() const { return direction == axis::horizontal; }

    rect area() const { return content_bounds(); }

    void inspect(diagnostics& into) const override {
        into.kind(std::string(name));

        if (*position) {
            into.add("position", **position);
        }

        into.add("fixed pane", diagnostic_symbol{*fixed == split_pane::end ? "end" : "start"}, *fixed == split_pane::end ? std::optional<std::string>("fixed end") : std::nullopt);

        if (start_collapsible || end_collapsible) {
            into.add("collapsible", diagnostic_symbol{start_collapsible && end_collapsible ? "both" : (start_collapsible ? "start" : "end")}, start_collapsible && end_collapsible ? "collapsible" : (start_collapsible ? "collapsible start" : "collapsible end"));
        }

        if (const auto pane = collapsed()) {
            into.add("collapsed", diagnostic_symbol{*pane == split_pane::start ? "start" : "end"}, *pane == split_pane::start ? "collapsed start" : "collapsed end");
        }

        into.child(start).child(end);
    }

    invalidation style_invalidation(const splitter_style& next) const override {
        require(std::isfinite(next.thickness) && next.thickness >= 0, "A splitter's divider thickness must be finite and nonnegative.");
        return styled_widget_node::style_invalidation(next);
    }

    void bind_position(binding<float> value) {
        source = std::move(value);
        position.bind(*this, [this] {
            const float next = (*source)();
            require(std::isfinite(next) && next >= 0, "A splitter's position must be finite and nonnegative.");
            return std::optional(next);
        });
    }

    void bind_fixed(std::function<split_pane()> fn) { fixed.bind(*this, std::move(fn)); }

    bool collapsible(split_pane pane) const { return pane == split_pane::start ? start_collapsible : end_collapsible; }

    std::optional<split_pane> collapsed() const { return collapsed_request && collapsible(*collapsed_request) ? collapsed_request : std::nullopt; }

    void apply_collapse() {
        const auto pane = collapsed();

        for (const auto& [hidden, side] : {std::pair{start_hidden, split_pane::start}, std::pair{end_hidden, split_pane::end}}) {
            if (untracked(hidden) != (pane == side)) {
                hidden.set(pane == side);
            }
        }

        invalidate_layout();
    }

    void bind_collapsible(split_pane pane, std::function<bool()> fn) {
        auto& binding = pane == split_pane::start ? start_collapsible_binding : end_collapsible_binding;
        binding.reset();
        binding.emplace([this, pane, fn = std::move(fn)] {
            const auto alive = keep_alive();
            auto& target = pane == split_pane::start ? start_collapsible : end_collapsible;

            if (const bool next = fn(); std::exchange(target, next) != next) {
                apply_collapse();
            }
        });
    }

    void bind_collapsed(binding<std::optional<split_pane>> value) {
        collapsed_source = std::move(value);
        collapsed_binding.reset();
        collapsed_binding.emplace([this] {
            const auto alive = keep_alive();

            if (const auto next = (*collapsed_source)(); std::exchange(collapsed_request, next) != next) {
                apply_collapse();
            }
        });
    }

    bool set_collapsed(std::optional<split_pane> next) {
        if (next && !collapsible(*next)) {
            return false;
        }

        if (collapsed() == next) {
            return false;
        }

        collapsed_request = next;

        if (collapsed_source) {
            collapsed_source->set(next);
        }

        apply_collapse();
        return true;
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        visit(start);
        visit(divider);
        visit(end);
    }

    void for_each_hit_child(point, const std::function<void(const element&)>& visit) const override {
        visit(divider);
        visit(end);
        visit(start);
    }

    void paint(canvas& target) const override {
        start.paint(target);
        end.paint(target);
        divider.paint(target);
    }

    std::array<axis_constraints, 2> along(float width, float scale) const {
        if (horizontal()) {
            return {start.measure_width(scale), end.measure_width(scale)};
        }

        return {start.measure_height(width, scale), end.measure_height(width, scale)};
    }

    struct fixed_place {
        float size = 0;
        float min = 0;
        float max = 0;
    };

    fixed_place place_fixed(std::array<axis_constraints, 2> constraints, float length) const {
        const float space = std::max(length - style().thickness, 0.0f);
        const auto& own = *fixed == split_pane::start ? constraints[0] : constraints[1];
        const auto& other = *fixed == split_pane::start ? constraints[1] : constraints[0];
        const float low = std::max(own.min, space - other.max);
        const float high = std::min(own.max, space - other.min);

        if (low <= high) {
            return {std::clamp(position->value_or(own.preferred), low, high), low, high};
        }

        const float size = space - other.max > own.max ? own.max : std::min(own.min, space);
        return {size, size, size};
    }

    float start_size(float fixed_length, float length) const {
        return *fixed == split_pane::start ? fixed_length : std::max(length - style().thickness, 0.0f) - fixed_length;
    }

    float length() const { return horizontal() ? content_bounds().width : content_bounds().height; }

    float space() const { return std::max(length() - style().thickness, 0.0f); }

    float start_low() const { return start_size(*fixed == split_pane::start ? fixed_min : fixed_max, length()); }
    float start_high() const { return start_size(*fixed == split_pane::start ? fixed_max : fixed_min, length()); }

    std::array<axis_constraints, 2> without_collapsed(std::array<axis_constraints, 2> items, bool along_axis) const {
        if (const auto pane = collapsed()) {
            items[*pane == split_pane::start ? 0 : 1] = along_axis ? axis_constraints{.min = 0, .preferred = 0, .max = 0} : axis_constraints{};
        }

        return items;
    }

    std::pair<float, float> pane_sizes(std::array<axis_constraints, 2> items, float length) const {
        const float total = std::max(length - style().thickness, 0.0f);

        if (const auto pane = collapsed()) {
            return *pane == split_pane::start ? std::pair{0.0f, total} : std::pair{total, 0.0f};
        }

        const float first = start_size(place_fixed(items, length).size, length);
        return {first, std::max(total - first, 0.0f)};
    }

    axis_constraints measure_width(float scale) override {
        const std::array widths{start.measure_width(scale), end.measure_width(scale)};

        if (horizontal()) {
            return combine_along(without_collapsed(widths, true), style().thickness, main_alignment::stretch);
        }

        return combine_across(without_collapsed(widths, false));
    }

    axis_constraints measure_height(float width, float scale) override {
        if (!horizontal()) {
            return combine_along(without_collapsed(along(width, scale), true), style().thickness, main_alignment::stretch);
        }

        const auto [first, second] = pane_sizes(along(width, scale), width);
        const std::array heights{start.measure_height(first, scale), end.measure_height(second, scale)};
        return combine_across(without_collapsed(heights, false));
    }

    void arrange(rect) override {
        const rect area = content_bounds();
        panes = along(area.width, scale());
        const auto placed = place_fixed(panes, length());
        fixed_size = placed.size;
        fixed_min = placed.min;
        fixed_max = placed.max;
        const auto [first, second] = pane_sizes(panes, length());
        shown_start = first;

        if (horizontal()) {
            const auto place = [&](rect part) { return directed(part, area, layout_direction()); };
            arrange_child(start, place({area.x, area.y, first, area.height}));
            arrange_child(divider, place({area.x + first, area.y, style().thickness, area.height}));
            arrange_child(end, place({area.x + first + style().thickness, area.y, second, area.height}));
        } else {
            arrange_child(start, {area.x, area.y, area.width, first});
            arrange_child(divider, {area.x, area.y + first, area.width, style().thickness});
            arrange_child(end, {area.x, area.y + first + style().thickness, area.width, second});
        }
    }

    bool set_fixed_size(float next) {
        next = std::clamp(next, fixed_min, fixed_max);

        if (*position == next && fixed_size == next) {
            return false;
        }

        position.set(*this, next);
        fixed_size = next;

        if (source) {
            source->set(next);
        }

        invalidate(invalidation::arrange);
        return true;
    }

    bool set_start_size(float next) { return set_fixed_size(*fixed == split_pane::start ? next : length() - style().thickness - next); }

    bool drag_start_to(float wanted, std::optional<float> before = std::nullopt) {
        std::optional<split_pane> pane;

        if (start_collapsible && wanted < panes[0].min / 2) {
            pane = split_pane::start;
        } else if (end_collapsible && space() - wanted < panes[1].min / 2) {
            pane = split_pane::end;
        }

        if (pane) {
            bool changed = set_collapsed(pane);

            if (before && position.set(*this, before)) {
                if (source) {
                    source->set(*before);
                }

                changed = true;
            }

            return changed;
        }

        const bool expanded = set_collapsed(std::nullopt);
        return set_start_size(wanted) || expanded;
    }

    bool key_start_to(float wanted) {
        const auto pane = collapsed();

        if ((pane == split_pane::start && wanted <= shown_start) || (pane == split_pane::end && wanted >= shown_start)) {
            return false;
        }

        const bool expanded = set_collapsed(std::nullopt);
        return set_start_size(wanted) || expanded;
    }

    bool toggle_collapsed() {
        if (collapsed()) {
            return set_collapsed(std::nullopt);
        }

        if (start_collapsible) {
            return set_collapsed(split_pane::start);
        }

        return set_collapsed(split_pane::end);
    }
};

rect split_divider_node::handle() const {
    const float reach = std::max(owner->style().handle_width - owner->style().thickness, 0.0f) / 2;
    const rect area = owner->area();

    if (owner->horizontal()) {
        const float left = std::max(bounds().x - reach, area.x);
        const float right = std::min(bounds().x + bounds().width + reach, area.x + area.width);
        return {left, bounds().y, std::max(right - left, 0.0f), bounds().height};
    }

    const float top = std::max(bounds().y - reach, area.y);
    const float bottom = std::min(bounds().y + bounds().height + reach, area.y + area.height);
    return {bounds().x, top, bounds().width, std::max(bottom - top, 0.0f)};
}

void split_divider_node::paint(canvas& target) const {
    const auto& style = owner->style();
    target.fill_rounded_rect(bounds(), 0, hovered || dragging ? *style.active_divider : *style.divider);

    if (focus_visible()) {
        paint_focus_ring(target, handle(), 0, style.focus_ring);
    }
}

cursor_shape split_divider_node::cursor() const { return owner->horizontal() ? cursor_shape::resize_column : cursor_shape::resize_row; }

bool split_divider_node::on_mouse(const mouse_event& event) {
    const bool horizontal = owner->horizontal();
    const rect area = owner->area();
    const bool mirrored = horizontal && right_to_left();
    const float along = mirrored ? area.x + area.width - event.position.x : horizontal ? event.position.x - area.x
                                                                                       : event.position.y - area.y;
    const float divider_start = mirrored ? area.x + area.width - bounds().x - bounds().width : horizontal ? bounds().x - area.x
                                                                                                          : bounds().y - area.y;

    switch (event.type) {
    case mouse_event_type::enter:
        hovered = true;
        invalidate_paint();
        return true;
    case mouse_event_type::leave:
        hovered = false;
        invalidate_paint();
        return true;
    case mouse_event_type::press:
        if (event.button != mouse_button::left) {
            return false;
        }

        dragging = true;
        grab_offset = along - divider_start;
        drag_position = *owner->position;
        invalidate_paint();
        return true;
    case mouse_event_type::move:
        return dragging && owner->drag_start_to(along - grab_offset, drag_position);
    case mouse_event_type::release:
        if (event.button != mouse_button::left || !std::exchange(dragging, false)) {
            return false;
        }

        owner->drag_start_to(along - grab_offset, drag_position);
        invalidate_paint();
        return true;
    case mouse_event_type::cancel:
        dragging = false;
        invalidate_paint();
        return true;
    default:
        return false;
    }
}

bool split_divider_node::on_key(const key_event& event) {
    if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
        return false;
    }

    const bool horizontal = owner->horizontal();
    const key pressed = horizontal ? directed_key(event.key, layout_direction()) : event.key;
    const float current = owner->shown_start;
    const float step = owner->style().key_step;
    const auto pane = owner->collapsed();

    if (event.key == key::enter && !event.modifiers.shift) {
        if (!pane && !owner->start_collapsible && !owner->end_collapsible) {
            return false;
        }

        owner->toggle_collapsed();
        return true;
    }

    if (pressed == (horizontal ? key::left : key::up)) {
        owner->key_start_to(current - step);
        return true;
    }

    if (pressed == (horizontal ? key::right : key::down)) {
        owner->key_start_to(current + step);
        return true;
    }

    if (event.key == key::home) {
        owner->key_start_to(pane == split_pane::start ? 0 : owner->start_low());
        return true;
    }

    if (event.key == key::end) {
        owner->key_start_to(pane == split_pane::end ? owner->space() : owner->start_high());
        return true;
    }

    return false;
}

// The WAI-ARIA window splitter pattern defines the separator value.
bool split_divider_node::describe_accessibility(a11y::node& into) const {
    const float low = owner->start_collapsible ? 0 : owner->start_low();
    const float high = owner->end_collapsible ? owner->space() : owner->start_high();
    into.role = a11y::role::separator;
    into.orientation = owner->horizontal() ? a11y::orientation::vertical : a11y::orientation::horizontal;
    into.value = a11y::range_value{.current = owner->shown_start, .min = low, .max = high, .step = owner->style().key_step};
    into.actions = {a11y::action::set_value};
    return true;
}

bool split_divider_node::accessibility_action(const a11y::action_request& request) {
    if (request.action != a11y::action::set_value || !std::isfinite(request.value)) {
        return false;
    }

    owner->drag_start_to(static_cast<float>(request.value));
    return true;
}

template <class Derived>
class split_layout : public styled_widget<Derived, splitter_style> {
public:
    Derived position(binding_source<float> auto source) const {
        this->template node_as<splitter_node>().bind_position(as_binding<float>(std::move(source)));
        return static_cast<const Derived&>(*this);
    }

    Derived fixed_pane(value_source<split_pane> auto source) const {
        this->template node_as<splitter_node>().bind_fixed(as_value_factory<split_pane>(std::move(source)));
        return static_cast<const Derived&>(*this);
    }

    float position() const { return this->template node_as<splitter_node>().fixed_size; }

    Derived collapsible(split_pane pane, value_source<bool> auto enabled) const {
        this->template node_as<splitter_node>().bind_collapsible(pane, as_value_factory<bool>(std::move(enabled)));
        return static_cast<const Derived&>(*this);
    }

    Derived collapsible(split_pane pane) const { return collapsible(pane, true); }

    Derived collapsed(binding_source<std::optional<split_pane>> auto source) const {
        this->template node_as<splitter_node>().bind_collapsed(as_binding<std::optional<split_pane>>(std::move(source)));
        return static_cast<const Derived&>(*this);
    }

    std::optional<split_pane> collapsed() const { return this->template node_as<splitter_node>().collapsed(); }

protected:
    split_layout(std::string_view name, axis direction, element start, element end)
        : styled_widget<Derived, splitter_style>(std::make_shared<splitter_node>(name, direction, std::move(start), std::move(end))) {}
};

}

/** Arranges two panes side by side with a movable divider. */
export class split_row : public detail::split_layout<split_row> {
public:
    /** Creates a horizontal splitter with start and end panes. */
    split_row(element start, element end) : split_layout("split_row", axis::horizontal, std::move(start), std::move(end)) {}
};

/** Stacks two panes vertically with a movable divider. */
export class split_column : public detail::split_layout<split_column> {
public:
    /** Creates a vertical splitter with top and bottom panes. */
    split_column(element start, element end) : split_layout("split_column", axis::vertical, std::move(start), std::move(end)) {}
};

}
