export module aqr.widgets:scroll_view;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import aqr.layout;
import :source;
import :theme;
import :widget;
import :widget_node;

namespace aqr {

/** Sizes and appearance of the scroll bars and their interaction states. */
export struct scroll_view_style {
    std::optional<float> bar_width;
    std::optional<float> min_thumb_length;
    std::optional<color> track;
    std::optional<color> thumb;
    std::optional<color> hover_thumb;
    std::optional<color> pressed_thumb;
    std::optional<float> idle_bar_width;
    std::optional<aqr::size> preferred_size;
    std::optional<float> line_step;

    bool operator==(const scroll_view_style&) const = default;
    /** Lists the scroll view style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple{&scroll_view_style::track, &scroll_view_style::thumb, &scroll_view_style::hover_thumb, &scroll_view_style::pressed_thumb, &scroll_view_style::idle_bar_width, &scroll_view_style::line_step}; }
};

/** Fills unset scroll view styles from the theme. */
export scroll_view_style resolve_style(scroll_view_style style, const theme& source) {
    return {
        .bar_width = style.bar_width.value_or(source.scroll_bar_width),
        .min_thumb_length = style.min_thumb_length.value_or(source.scroll_min_thumb_length),
        .track = style.track.value_or(source.colors.control),
        .thumb = style.thumb.value_or(source.colors.track),
        .hover_thumb = style.hover_thumb.value_or(source.colors.accent_hover),
        .pressed_thumb = style.pressed_thumb.value_or(source.colors.accent),
        .idle_bar_width = style.idle_bar_width.value_or(source.scroll_idle_bar_width),
        .preferred_size = style.preferred_size.value_or(source.scroll_view_size),
        .line_step = style.line_step.value_or(source.scroll_line_step),
    };
}

/** Selects the axes along which a viewport can scroll. */
export enum class scroll_direction {
    both,
    vertical,
    horizontal,
};

/**
    A widget that scrolls its children inside a viewport, with scroll bars, the wheel, scrolling keys
    and `scroll_into_view`. A derived node owns the children, measures them in `measure_content_width`
    and `measure_content_height`, and places them in `arrange_content`. Offsets count from the start
    edge, which is the right edge in a right-to-left layout.
*/
export class scroll_node : public styled_widget_node<scroll_view_style> {
public:
    /** Returns the enabled scroll axes. */
    scroll_direction direction() const { return *direction_; }
    /** Changes the enabled scroll axes. */
    void set_direction(scroll_direction next) { direction_.set(*this, next); }
    /** Makes the scroll direction follow a reactive source. */
    void bind_direction(std::function<scroll_direction()> source) { direction_.bind(*this, std::move(source)); }

    /** Returns the current scroll distance from the viewport's start edge. */
    point offset() const { return offset_; }

    /** Clamps the offset to the content once the widget is laid out. Returns whether it changed. */
    bool set_offset(point value) {
        detail::require(std::isfinite(value.x) && std::isfinite(value.y), "Scroll offset must be finite.");
        const auto maximum = maximum_offset();
        const point next = arranged_ ? point{std::clamp(value.x, 0.0f, maximum.x), std::clamp(value.y, 0.0f, maximum.y)}
                                     : point{std::max(0.0f, value.x), std::max(0.0f, value.y)};

        if (next.x == offset_.x && next.y == offset_.y) {
            return false;
        }

        offset_ = next;
        invalidate(invalidation::arrange);
        return true;
    }

    /** Returns the largest scroll offset in each axis. */
    point maximum_offset() const {
        const auto area = viewport();
        return {
            scrolls_horizontally() ? std::max(0.0f, content_size_.width - area.width) : 0.0f,
            scrolls_vertically() ? std::max(0.0f, content_size_.height - area.height) : 0.0f,
        };
    }

    /** The area that shows the content, which excludes the scroll bars. */
    rect viewport() const {
        const rect inner = content_bounds();
        const float thickness = bar_width();
        bool horizontal = content_size_.width > inner.width;
        bool vertical = content_size_.height > inner.height;

        for (int pass = 0; pass < 2; ++pass) {
            horizontal = scrolls_horizontally() && content_size_.width > std::max(0.0f, inner.width - (vertical ? thickness : 0));
            vertical = scrolls_vertically() && content_size_.height > std::max(0.0f, inner.height - (horizontal ? thickness : 0));
        }

        return directed({inner.x, inner.y, std::max(0.0f, inner.width - (vertical ? thickness : 0)), std::max(0.0f, inner.height - (horizontal ? thickness : 0))}, inner, layout_direction());
    }

    /** Returns the measured dimensions of the scrolling content. */
    aqr::size content_size() const { return content_size_; }

protected:
    /** Creates a scroll node with the given permitted direction. */
    explicit scroll_node(scroll_direction direction = scroll_direction::both) : direction_(direction) {}

    /** Returns whether horizontal scrolling is enabled. */
    bool scrolls_horizontally() const { return direction() != scroll_direction::vertical; }
    /** Returns whether vertical scrolling is enabled. */
    bool scrolls_vertically() const { return direction() != scroll_direction::horizontal; }

    /** Supplies the natural width for horizontal scrolling or the width constraints of a vertical view. */
    virtual axis_constraints measure_content_width(float /*scale*/) { return {}; }
    /** Measures the content height at the given logical width and display scale. */
    virtual axis_constraints measure_content_height(float /*width*/, float /*scale*/) { return {}; }

    /** The content's height at a width, for vertical scrolling. */
    virtual float content_height_at(float width) { return bounded_preferred(measure_content_height(width, scale())); }

    /**
        Sets the content size from the measured content and the widget's bounds. A vertical view fits
        the content to the viewport's width, and a horizontal view to its height.
    */
    virtual void fit_content() {
        const rect inner = content_bounds();
        const float thickness = bar_width();

        if (direction() == scroll_direction::vertical) {
            content_size_ = {inner.width, content_height_at(inner.width)};

            if (content_size_.height > inner.height && thickness > 0) {
                content_size_.width = std::max(0.0f, inner.width - thickness);
                content_size_.height = content_height_at(content_size_.width);
            }
        } else if (direction() == scroll_direction::horizontal) {
            content_size_.height = content_size_.width > inner.width ? std::max(0.0f, inner.height - thickness) : inner.height;
        }
    }

    /** Sets the logical content dimensions used for scrolling and scrollbar sizing. */
    void set_content_size(aqr::size size) { content_size_ = size; }

    /** Places the children. `content` is the scrolled content's area, at least as large as `viewport`. */
    virtual void arrange_content(rect content, rect /*viewport*/) {
        for_each_child([&](const element& child) { arrange_child(child, content); });
    }

    /** Override to draw custom content inside the viewport clip. */
    virtual void paint_content(canvas& target) const { widget_node::paint(target); }

    /**
        Fits the content, clamps `offset` to it and arranges the content. A view that keeps an item in
        place as the content changes size calls this from `arrange` until the size settles.
    */
    void place_content(point offset) {
        arranged_ = true;
        offset_ = offset;
        fit_content();
        const auto maximum = maximum_offset();
        offset_ = {std::clamp(offset_.x, 0.0f, maximum.x), std::clamp(offset_.y, 0.0f, maximum.y)};

        if (dragging_ != bar_axis::none && !bar_visible(dragging_)) {
            reset_interaction();
        }

        const auto area = viewport();
        arrange_content(directed({area.x - offset_.x, area.y - offset_.y, std::max(content_size_.width, area.width), std::max(content_size_.height, area.height)}, area, layout_direction()), area);
    }

    /** Lays the content out again, as after replacing it. Until then, `set_offset` doesn't clamp. */
    void content_changed() {
        reset_interaction();
        arranged_ = false;
        invalidate_layout();
    }

    /** Returns whether the position lies on either scroll bar. */
    bool on_scroll_bar(point position) const { return bar_at(position) != bar_axis::none; }

    /** Returns the bar thickness that fits inside the widget's current bounds. */
    float bar_width() const {
        const rect inner = content_bounds();
        return std::max(0.0f, std::min({*style().bar_width, inner.width, inner.height}));
    }

    invalidation style_invalidation(const scroll_view_style& next) const override {
        detail::require(std::isfinite(*next.bar_width) && std::isfinite(*next.min_thumb_length) && *next.bar_width >= 0 && *next.min_thumb_length >= 0, "Scroll bar sizes must be finite and nonnegative.");
        return styled_widget_node::style_invalidation(next);
    }

    axis_constraints measure_width(float scale) override {
        const auto measured = measure_content_width(scale);
        content_size_.width = bounded_preferred(measured);

        if (!scrolls_horizontally()) {
            return fitted_constraints(measured, style().preferred_size->width);
        }

        return viewport_constraints(style().preferred_size->width);
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto measured = measure_content_height(scrolls_horizontally() ? content_size_.width : width, scale);
        content_size_.height = bounded_preferred(measured);

        if (!scrolls_vertically()) {
            return fitted_constraints(measured, style().preferred_size->height);
        }

        return viewport_constraints(style().preferred_size->height);
    }

    void arrange(rect) override { place_content(offset_); }

    void paint(canvas& target) const override {
        struct restore_clip {
            canvas& target;
            ~restore_clip() { target.pop_clip(); }
        };

        const rect area = viewport();
        const float reach = theme().focus_ring_offset + theme().focus_ring_width;
        const point maximum = maximum_offset();
        const bool right_to_left = layout_direction() == aqr::layout_direction::right_to_left;
        const bool hidden_before = offset_.x > 0;
        const bool hidden_after = offset_.x < maximum.x;
        const float left = (right_to_left ? hidden_after : hidden_before) ? 0 : reach;
        const float right = (right_to_left ? hidden_before : hidden_after) ? 0 : reach;
        const float top = offset_.y > 0 ? 0 : reach;
        const float bottom = offset_.y < maximum.y ? 0 : reach;
        {
            target.push_clip({area.x - left, area.y - top, area.width + left + right, area.height + top + bottom});
            restore_clip restore_content{target};
            paint_content(target);
        }
        target.push_clip(bounds());
        restore_clip restore{target};
        paint_bar(target, bar_axis::vertical);
        paint_bar(target, bar_axis::horizontal);
    }

    void for_each_hit_child(point position, const std::function<void(const element&)>& visit) const override {
        if (includes(viewport(), position)) {
            widget_node::for_each_hit_child(position, visit);
        }
    }

    point on_scroll(const mouse_event& event) override {
        const point movement{
            std::isfinite(event.scroll.x) ? event.scroll.x : 0,
            std::isfinite(event.scroll.y) ? event.scroll.y : 0,
        };
        const point previous = offset_;
        const point requested{offset_.x + movement.x * x_sign(), offset_.y + movement.y};

        if (const auto updates = detail::widget_node_access::updates(*this)) {
            ++updates->scroll_viewport_visits;
        }

        set_offset(requested);
        return {
            offset_.x != previous.x && offset_.x == requested.x ? 0 : event.scroll.x - (offset_.x - previous.x) * x_sign(),
            offset_.y != previous.y && offset_.y == requested.y ? 0 : event.scroll.y - (offset_.y - previous.y),
        };
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        const auto area = viewport();
        const float line = *style().line_step;
        switch (directed_key(event.key, layout_direction())) {
        case key::up:
            return set_offset({offset_.x, offset_.y - line});
        case key::down:
            return set_offset({offset_.x, offset_.y + line});
        case key::left:
            return set_offset({offset_.x - line, offset_.y});
        case key::right:
            return set_offset({offset_.x + line, offset_.y});
        case key::page_up:
            return set_offset({offset_.x, offset_.y - area.height});
        case key::page_down:
            return set_offset({offset_.x, offset_.y + area.height});
        case key::home:
            return set_offset({offset_.x, 0});
        case key::end:
            return set_offset({offset_.x, maximum_offset().y});
        default:
            return false;
        }
    }

    rect scroll_into_view(rect area) override {
        const auto view = viewport();
        const auto distance = [](float start, float length, float view_start, float view_length) {
            if (start < view_start) {
                return start - view_start;
            }

            const float overflow = start + length - (view_start + view_length);
            return overflow > 0 ? std::min(overflow, start - view_start) : 0.0f;
        };
        const point previous = offset_;
        set_offset({offset_.x + distance(area.x, area.width, view.x, view.width) * x_sign(), offset_.y + distance(area.y, area.height, view.y, view.height)});
        return {area.x - (offset_.x - previous.x) * x_sign(), area.y - (offset_.y - previous.y), area.width, area.height};
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::scroll: {
            const auto unused = on_scroll(event);
            return unused.x != event.scroll.x || unused.y != event.scroll.y;
        }
        case mouse_event_type::enter:
            return update_hover(event.position);
        case mouse_event_type::leave: {
            const bool changed = hovered_ != bar_axis::none;
            hovered_ = bar_axis::none;

            if (changed) {
                invalidate_paint();
            }

            return changed;
        }
        case mouse_event_type::press: {
            if (event.button != mouse_button::left) {
                return false;
            }

            const auto axis = bar_at(event.position);

            if (axis == bar_axis::none) {
                return false;
            }

            pressed_ = axis;

            if (axis == bar_axis::horizontal || axis == bar_axis::vertical) {
                const auto bar = geometry(axis);
                const bool horizontal = axis == bar_axis::horizontal;
                const float coordinate = along_track(bar, horizontal, event.position.x, event.position.y);
                const float thumb_start = horizontal && right_to_left() ? bar.track.x + bar.track.width - bar.thumb.x - bar.thumb.width
                                          : horizontal                  ? bar.thumb.x - bar.track.x
                                                                        : bar.thumb.y - bar.track.y;

                if (includes(bar.thumb, event.position)) {
                    dragging_ = axis;
                    drag_grab_ = coordinate - thumb_start;
                } else {
                    const auto area = viewport();
                    const float page = horizontal ? area.width : area.height;
                    const float movement = coordinate < thumb_start ? -page : page;
                    set_offset(horizontal ? point{offset_.x + movement, offset_.y} : point{offset_.x, offset_.y + movement});
                }
            }

            update_hover(event.position);
            invalidate_paint();
            return true;
        }
        case mouse_event_type::move: {
            const bool changed = drag_to(event.position);
            return update_hover(event.position) || changed;
        }
        case mouse_event_type::release: {
            if (event.button != mouse_button::left || pressed_ == bar_axis::none) {
                return false;
            }

            drag_to(event.position);
            pressed_ = dragging_ = bar_axis::none;
            update_hover(event.position);
            invalidate_paint();
            return true;
        }
        case mouse_event_type::cancel:
            return reset_interaction();
        default:
            return false;
        }
    }

private:
    enum class bar_axis { none,
                          horizontal,
                          vertical,
                          corner };

    struct bar_geometry {
        rect track;
        rect thumb;
        float maximum = 0;
    };

    static axis_constraints viewport_constraints(float preferred) { return {.preferred = preferred, .stretch = 1}; }

    axis_constraints fitted_constraints(const axis_constraints& item, float preferred) const {
        return {.preferred = std::min(bounded_preferred(item) + *style().bar_width, preferred), .stretch = 1};
    }

    static bool includes(rect bounds, point position) {
        return position.x >= bounds.x && position.y >= bounds.y && position.x < bounds.x + bounds.width && position.y < bounds.y + bounds.height;
    }

    float x_sign() const { return right_to_left() ? -1.0f : 1.0f; }

    bool reset_interaction() {
        const bool changed = hovered_ != bar_axis::none || pressed_ != bar_axis::none || dragging_ != bar_axis::none;
        hovered_ = pressed_ = dragging_ = bar_axis::none;

        if (changed) {
            invalidate_paint();
        }

        return changed;
    }

    float along_track(const bar_geometry& bar, bool horizontal, float x, float y) const {
        if (!horizontal) {
            return y - bar.track.y;
        }

        return right_to_left() ? bar.track.x + bar.track.width - x : x - bar.track.x;
    }

    bool bar_visible(bar_axis axis) const {
        if (bar_width() <= 0) {
            return false;
        }

        const auto maximum = maximum_offset();
        return axis == bar_axis::horizontal ? maximum.x > 0 : axis == bar_axis::vertical && maximum.y > 0;
    }

    bar_geometry geometry(bar_axis axis) const {
        if (!bar_visible(axis)) {
            return {};
        }

        const float thickness = bar_width();
        const bool horizontal = axis == bar_axis::horizontal;
        const auto area = viewport();
        const rect inner = content_bounds();
        const float track_length = horizontal ? area.width : area.height;
        const rect track = horizontal ? rect{inner.x, inner.y + inner.height - thickness, track_length, thickness}
                                      : rect{inner.x + inner.width - thickness, inner.y, thickness, track_length};
        const auto place = [&](rect part) { return directed(part, inner, layout_direction()); };
        const float content_length = horizontal ? content_size_.width : content_size_.height;
        const float thumb_length = std::min(track_length, std::max(*style().min_thumb_length, track_length * (track_length / content_length)));
        const auto maximum = maximum_offset();
        const float limit = horizontal ? maximum.x : maximum.y;
        const float position = (horizontal ? offset_.x : offset_.y) / limit * (track_length - thumb_length);
        const rect thumb = horizontal ? rect{track.x + position, track.y, thumb_length, thickness} : rect{track.x, track.y + position, thickness, thumb_length};
        return {place(track), place(thumb), limit};
    }

    rect corner() const {
        if (!bar_visible(bar_axis::horizontal) || !bar_visible(bar_axis::vertical)) {
            return {};
        }

        const float thickness = bar_width();
        const rect inner = content_bounds();
        return directed({inner.x + inner.width - thickness, inner.y + inner.height - thickness, thickness, thickness}, inner, layout_direction());
    }

    bar_axis bar_at(point position) const {
        if (!contains(position)) {
            return bar_axis::none;
        }

        if (bar_visible(bar_axis::vertical) && includes(geometry(bar_axis::vertical).track, position)) {
            return bar_axis::vertical;
        }

        if (bar_visible(bar_axis::horizontal) && includes(geometry(bar_axis::horizontal).track, position)) {
            return bar_axis::horizontal;
        }

        if (includes(corner(), position)) {
            return bar_axis::corner;
        }

        return bar_axis::none;
    }

    bool update_hover(point position) {
        const auto next = bar_at(position);

        if (std::exchange(hovered_, next) == next) {
            return false;
        }

        invalidate_paint();
        return true;
    }

    bool drag_to(point position) {
        if (!bar_visible(dragging_)) {
            return false;
        }

        const auto bar = geometry(dragging_);
        const bool horizontal = dragging_ == bar_axis::horizontal;
        const float travel = horizontal ? bar.track.width - bar.thumb.width : bar.track.height - bar.thumb.height;

        if (travel <= 0) {
            return false;
        }

        const float coordinate = along_track(bar, horizontal, position.x, position.y);
        const float value = std::clamp((coordinate - drag_grab_) / travel, 0.0f, 1.0f) * bar.maximum;
        return set_offset(horizontal ? point{value, offset_.y} : point{offset_.x, value});
    }

    bool bar_active(bar_axis axis) const {
        return hovered_ == axis || pressed_ == axis || dragging_ == axis || hovered_ == bar_axis::corner || pressed_ == bar_axis::corner;
    }

    void paint_bar(canvas& target, bar_axis axis) const {
        if (!bar_visible(axis)) {
            return;
        }

        const auto bar = geometry(axis);
        const bool active = bar_active(axis);
        const float thickness = active ? bar_width() : std::min(*style().idle_bar_width, bar_width());
        rect thumb = bar.thumb;

        if (axis == bar_axis::horizontal) {
            thumb.y += (thumb.height - thickness) / 2;
            thumb.height = thickness;
        } else {
            thumb.x += (thumb.width - thickness) / 2;
            thumb.width = thickness;
        }

        const color fill = pressed_ == axis ? *style().pressed_thumb : hovered_ == axis ? *style().hover_thumb
                                                                                        : *style().thumb;

        if (active) {
            target.fill_rounded_rect(bar.track, bar_width() / 2, *style().track);
        }

        if (thickness > 0) {
            target.fill_rounded_rect(thumb, thickness / 2, fill);
        }
    }

    node_property<scroll_direction, invalidation::layout> direction_;
    aqr::size content_size_;
    point offset_;
    bool arranged_ = false;
    bar_axis hovered_ = bar_axis::none;
    bar_axis pressed_ = bar_axis::none;
    bar_axis dragging_ = bar_axis::none;
    float drag_grab_ = 0;
};

namespace detail {

class scroll_view_content_node final : public scroll_node {
public:
    explicit scroll_view_content_node(element content) : content_(std::move(content)) { attach_child(content_); }

    void replace_content(element value) {
        detach_child(content_);
        content_ = std::move(value);
        attach_child(content_);
        content_changed();
    }

    void inspect(diagnostics& into) const override {
        std::optional<std::string> shown;

        switch (direction()) {
        case scroll_direction::vertical:
            shown = "vertical";
            break;
        case scroll_direction::horizontal:
            shown = "horizontal";
            break;
        default:
            break;
        }

        into.kind("scroll_view").add("direction", diagnostic_symbol{shown.value_or("both")}, shown).child(content_);
    }

protected:
    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content_); }
    axis_constraints measure_content_width(float scale) override { return content_.measure_width(scale); }
    axis_constraints measure_content_height(float width, float scale) override { return content_.measure_height(width, scale); }

private:
    element content_;
};

}

/** Scrolls a child element within a viewport. */
export class scroll_view : public styled_widget<scroll_view, scroll_view_style> {
public:
    /** Creates a scroll view whose viewport shows the supplied child. */
    explicit scroll_view(element content)
        : styled_widget(std::make_shared<detail::scroll_view_content_node>(std::move(content))) {}

    /** Makes the permitted scroll axes follow a value source. */
    scroll_view direction(value_source<scroll_direction> auto source) const {
        auto result = *this;
        state().bind_direction(as_value_factory<scroll_direction>(std::move(source)));
        return result;
    }

    /** Replaces the scrolling content. */
    scroll_view content(element value) const {
        auto result = *this;
        state().replace_content(std::move(value));
        return result;
    }

    /** Sets the vertical scrolling distance in logical units. */
    scroll_view scroll_to(float value) const { return scroll_to(point{state().offset().x, value}); }

    /** Sets the horizontal and vertical scroll offsets. */
    scroll_view scroll_to(float x, float y) const { return scroll_to(point{x, y}); }

    /** x counts from the start edge, which is the right edge in a right-to-left layout. */
    scroll_view scroll_to(point value) const {
        auto result = *this;
        state().set_offset(value);
        return result;
    }

    /** Returns the vertical scroll offset in logical units. */
    float offset() const { return state().offset().y; }
    /** Returns both scroll offsets in logical units, measured from the start edges. */
    point scroll_offset() const { return state().offset(); }

private:
    detail::scroll_view_content_node& state() const { return node_as<detail::scroll_view_content_node>(); }
};

}
