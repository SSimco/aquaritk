export module aqr.controls:tabs;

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

/** Appearance and layout settings for tab bars and tabs. */
export struct tabs_style {
    using theme_type = control_metrics;

    text_style text{};
    std::optional<insets> tab_padding{};
    std::optional<float> corner_radius{};
    std::optional<color> hover_background{};
    std::optional<color> indicator{};
    std::optional<float> indicator_width{};
    std::optional<color> border{};
    std::optional<float> border_width{};
    std::optional<float> page_spacing{};
    std::optional<color> disabled{};
    std::optional<color> fade{};
    std::optional<float> fade_width{};
    std::optional<float> close_size{};
    std::optional<float> close_mark_size{};
    std::optional<float> close_mark_width{};
    std::optional<float> close_spacing{};
    std::optional<color> close_hover_background{};
    focus_ring_style focus_ring{};

    bool operator==(const tabs_style&) const = default;
    /** Lists the tab style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&tabs_style::corner_radius, &tabs_style::hover_background, &tabs_style::indicator, &tabs_style::indicator_width, &tabs_style::border, &tabs_style::border_width, &tabs_style::disabled, &tabs_style::fade, &tabs_style::fade_width, &tabs_style::close_mark_size, &tabs_style::close_mark_width, &tabs_style::close_hover_background}, nested_paint_fields(&tabs_style::text), nested_paint_fields(&tabs_style::focus_ring)); }
};

/** Fills unset tab styles from the theme and control metrics. */
export tabs_style resolve_style(tabs_style style, const theme& source, const control_metrics& metrics) {
    return {
        .text = resolve_style(std::move(style.text), source),
        .tab_padding = style.tab_padding.value_or(metrics.control_padding),
        .corner_radius = style.corner_radius.value_or(source.small_corner_radius),
        .hover_background = style.hover_background.value_or(source.colors.control_hover),
        .indicator = style.indicator.value_or(source.colors.accent),
        .indicator_width = style.indicator_width.value_or(metrics.tab_indicator_width),
        .border = style.border.value_or(source.colors.border),
        .border_width = style.border_width.value_or(source.border_width),
        .page_spacing = style.page_spacing.value_or(metrics.tab_page_spacing),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .fade = style.fade.value_or(source.colors.background),
        .fade_width = style.fade_width.value_or(metrics.tab_fade_width),
        .close_size = style.close_size.value_or(metrics.tab_close_size),
        .close_mark_size = style.close_mark_size.value_or(metrics.tab_close_mark_size),
        .close_mark_width = style.close_mark_width.value_or(metrics.mark_width),
        .close_spacing = style.close_spacing.value_or(metrics.tab_close_spacing),
        .close_hover_background = style.close_hover_background.value_or(source.colors.control_pressed),
        .focus_ring = resolve_style(std::move(style.focus_ring), source),
    };
}

namespace detail {

export class tab_node : public styled_widget_node<tabs_style> {
public:
    using styled_widget_node::disabled;
    using styled_widget_node::focus;
    using styled_widget_node::has_focus;
    using styled_widget_node::style;

    explicit tab_node(std::function<element()> page) : page(std::make_shared<std::function<element()>>(std::move(page))) {}

    const std::shared_ptr<std::function<element()>> page;
    bool in_tabs = false;

    void bind(std::function<void()> choose, std::function<bool()> selected, std::function<void()> close = {}) {
        choose_ = std::move(choose);
        close_ = std::move(close);
        selected_binding_.emplace([this, fn = std::move(selected)] {
            const auto alive = keep_alive();
            if (std::exchange(selected_, fn()) != selected_) {
                invalidate_paint();
            }
        });
    }

    void bind_title(std::function<std::string()> fn) {
        title_binding_.reset();
        title_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            auto next = fn();

            if (next == title_) {
                return;
            }

            title_ = std::move(next);
            invalidate_layout();
        });
    }

    void bind_closable(std::function<bool()> fn) {
        closable_binding_.reset();
        closable_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            if (std::exchange(closable_, fn()) == closable_) {
                return;
            }

            close_hovered_ = close_pressed_ = false;
            invalidate_layout();
        });
    }

    const std::string& title() const { return title_; }
    bool selected() const { return selected_; }

    bool closable() const { return closable_ && close_; }

    void close() {
        if (disabled() || !closable()) {
            return;
        }

        const auto run = close_;
        run();
    }

    rect close_bounds() const {
        const rect inner = shrunk_by(content_bounds(), *style().tab_padding, layout_direction());
        const float size = *style().close_size;
        return directed({inner.x + inner.width - size, inner.y + (inner.height - size) / 2, size, size}, inner, layout_direction());
    }

    void choose() {
        if (disabled() || !choose_) {
            return;
        }

        const auto run = choose_;
        run();
    }

    void inspect(diagnostics& into) const override {
        into.kind("tab").add("selected", selected_).flag("disabled", disabled()).flag("closable", closable()).add("title", title_);
    }

    invalidation style_invalidation(const tabs_style& next) const override {
        require(std::isfinite(*next.indicator_width) && *next.indicator_width >= 0, "Tab indicator width must be finite and nonnegative.");

        for (const float value : {*next.close_size, *next.close_mark_size, *next.close_mark_width, *next.close_spacing}) {
            require(std::isfinite(value) && value >= 0, "Tab close button sizes must be finite and nonnegative.");
        }

        return styled_widget_node::style_invalidation(next);
    }

    aqr::size natural_size(float new_scale) override {
        scale_ = new_scale;
        shaped_ = shape_text(style().text, title_, scale_);
        aqr::size content{shaped_.width / scale_, (shaped_.ascent + shaped_.descent) / scale_};

        if (closable()) {
            content.width += *style().close_spacing + *style().close_size;
            content.height = std::max(content.height, *style().close_size);
        }

        return grown_by(content, *style().tab_padding);
    }

    void paint(canvas& target) const override {
        const rect area = bounds();
        const float radius = *style().corner_radius;

        if (const float hover = hover_fade_(); hover > 0 && !disabled()) {
            const color fill = style().hover_background->with_alpha(style().hover_background->a * hover);
            target.fill_rounded_rect({area.x, area.y, area.width, std::max(0.0f, area.height - *style().border_width)}, radius, fill);
        }

        if (selected_ && *style().indicator_width > 0) {
            const float width = *style().indicator_width;
            target.fill_rounded_rect({area.x, area.y + area.height - width, area.width, width}, 0, *style().indicator);
        }

        if (focus_visible()) {
            paint_focus_ring(target, area, radius, style().focus_ring);
        }

        const rect inner = shrunk_by(content_bounds(), *style().tab_padding, layout_direction());
        const float text_y = inner.y + (inner.height - (shaped_.ascent + shaped_.descent) / scale_) / 2;
        const color fill = disabled() ? *style().disabled : *style().text.fill;
        target.draw_text({directed({inner.x, 0, shaped_.width / scale_, 0}, inner, layout_direction()).x, text_y + shaped_.ascent / scale_}, shaped_, fill);

        if (closable()) {
            const rect button = close_bounds();

            if (close_hovered_ && !disabled()) {
                target.fill_rounded_rect(button, button.width / 2, *style().close_hover_background);
            }

            const point center{button.x + button.width / 2, button.y + button.height / 2};
            const float half = *style().close_mark_size / 2;
            const float line = *style().close_mark_width;
            target.draw_line({center.x - half, center.y - half}, {center.x + half, center.y + half}, line, fill);
            target.draw_line({center.x - half, center.y + half}, {center.x + half, center.y - half}, line, fill);
        }
    }

    bool focusable() const override { return !disabled(); }

    void on_focus_change(bool) override { invalidate_paint(); }

    void set_position(std::size_t position, std::size_t count) {
        position_ = position;
        count_ = count;
    }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::tab;
        into.name = title_;
        into.selected = selected_;
        into.actions = {a11y::action::click};

        if (count_ > 0) {
            into.position = position_;
            into.set_size = count_;
        }

        return true;
    }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        if (!closable()) {
            return;
        }

        a11y::node button;
        button.role = a11y::role::button;
        button.name = untracked([this] { return translate_builtin("close_tab", "Close"); });
        button.disabled = disabled();
        button.bounds = close_bounds();
        button.actions = {a11y::action::click};
        into.children.push_back(close_id_);
        parts.emplace_back(close_id_, std::move(button));
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return false;
        }

        if (request.target != close_id_) {
            choose();
            return true;
        }

        if (!closable()) {
            return false;
        }

        close();
        return true;
    }

    bool on_key(const key_event& event) override {
        if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super || disabled()) {
            return false;
        }

        if (event.key == key::del && closable()) {
            close();
            return true;
        }

        if (event.key != key::space && event.key != key::enter) {
            return false;
        }

        choose();
        return true;
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move:
            return update_hover(true, event.position);
        case mouse_event_type::leave:
            return update_hover(false, event.position);
        case mouse_event_type::press:
            if (disabled() || event.button != mouse_button::left || !contains(event.position)) {
                return false;
            }

            if (over_close(event.position)) {
                return !std::exchange(close_pressed_, true);
            }

            return !std::exchange(pressed_, true);
        case mouse_event_type::release:
            if (event.button != mouse_button::left) {
                return false;
            }

            if (std::exchange(close_pressed_, false)) {
                if (over_close(event.position)) {
                    close();
                }

                return true;
            }

            if (!std::exchange(pressed_, false)) {
                return false;
            }

            if (contains(event.position)) {
                choose();
            }

            return true;
        case mouse_event_type::cancel:
            pressed_ = close_pressed_ = false;
            return update_hover(false, event.position);
        default:
            return false;
        }
    }

private:
    bool over_close(point position) const { return closable() && aqr::contains(close_bounds(), position); }

    bool update_hover(bool next, point position) {
        const bool close = next && over_close(position);

        if (std::exchange(hovered_, next) == next && std::exchange(close_hovered_, close) == close) {
            return false;
        }

        close_hovered_ = close;
        hover_fade_.set(next, transition());
        invalidate_paint();
        return true;
    }

    std::function<void()> choose_;
    std::function<void()> close_;
    const a11y::node_id close_id_ = a11y::new_node_id();
    std::size_t position_ = 0;
    std::size_t count_ = 0;
    std::string title_;
    std::optional<effect> title_binding_;
    std::optional<effect> selected_binding_;
    std::optional<effect> closable_binding_;
    bool selected_ = false;
    bool closable_ = false;
    bool hovered_ = false;
    bool close_hovered_ = false;
    state_fade hover_fade_{[this] { invalidate_paint(); }};
    bool pressed_ = false;
    bool close_pressed_ = false;
    shaped_text shaped_;
    float scale_ = 1;
};

export class tab_bar_node : public widget_node {
public:
    explicit tab_bar_node(std::vector<element> children) { set_children(std::move(children)); }

    const std::vector<element>& children() const { return children_; }

    tab_node& tab(std::size_t index) const { return *children_[index].widget_node_as<tab_node>(); }

    void set_children(std::vector<element> next) {
        children_ = std::move(next);

        for (std::size_t index = 0; index < children_.size(); ++index) {
            attach_child(children_[index]);
            tab(index).set_position(index + 1, children_.size());
        }
    }

    void inspect(diagnostics& into) const override { into.kind("tab_bar").children(children_); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::tab_list;
        into.orientation = a11y::orientation::horizontal;
        return true;
    }

    float offset() const { return offset_; }

    void reveal(std::size_t index) {
        reveal_ = index;
        invalidate(invalidation::arrange);
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        for (const auto& child : children_) {
            visit(child);
        }
    }

    void for_each_hit_child(point position, const std::function<void(const element&)>& visit) const override {
        if (contains(position)) {
            widget_node::for_each_hit_child(position, visit);
        }
    }

    axis_constraints measure_width(float scale) override {
        const auto widths = children_ | std::views::transform([scale](const element& item) { return item.measure_width(scale); }) | std::ranges::to<std::vector>();
        auto measured = combine_along(widths, 0, main_alignment::start);
        measured.min = 0;

        for (const auto& width : widths) {
            measured.min = std::max(measured.min, width.min);
        }

        measured.preferred = std::max(measured.preferred, measured.min);
        return measured;
    }

    axis_constraints measure_height(float, float scale) override {
        const auto heights = children_ | std::views::transform([scale](const element& item) {
                                 return item.measure_height(bounded_preferred(item.measure_width(scale)), scale);
                             }) |
                             std::ranges::to<std::vector>();
        return combine_across(heights);
    }

    void arrange(rect area) override {
        const float scale = this->scale();
        std::vector<span> places;
        places.reserve(children_.size());
        float pen = 0;

        for (const element& item : children_) {
            const float width = bounded_preferred(item.measure_width(scale));
            places.push_back({pen, width});
            pen += width;
        }

        content_width_ = pen;

        if (const auto index = std::exchange(reveal_, std::nullopt); index && *index < places.size()) {
            const span place = places[*index];

            if (place.start < offset_) {
                offset_ = place.start;
            } else if (place.start + place.length > offset_ + area.width) {
                offset_ = std::min(place.start + place.length - area.width, place.start);
            }
        }

        offset_ = std::clamp(offset_, 0.0f, max_offset());

        for (const auto& [item, place] : std::views::zip(children_, places)) {
            arrange_child(item, directed({area.x + place.start - offset_, area.y, place.length, area.height}, area, layout_direction()));
        }
    }

    void paint(canvas& target) const override {
        const rect area = content_bounds();
        float spread = 0;

        for (std::size_t index = 0; index < children_.size(); ++index) {
            const auto& ring = tab(index).style().focus_ring;
            spread = std::max(spread, *ring.offset + *ring.width);
        }

        float left = offset_ > 0 ? 0 : spread;
        float right = offset_ < max_offset() ? 0 : spread;

        if (right_to_left()) {
            std::swap(left, right);
        }

        target.push_clip({area.x - left, area.y - spread, area.width + left + right, area.height + spread * 2});

        for (const auto& child : children_) {
            child.paint(target);
        }

        target.pop_clip();

        if (!children_.empty()) {
            const auto& style = tab(0).style();
            const rect faded{area.x, area.y, area.width, std::max(0.0f, area.height - *style.border_width)};

            if (offset_ > 0) {
                paint_fade(target, faded, *style.fade, *style.fade_width, right_to_left());
            }

            if (offset_ < max_offset()) {
                paint_fade(target, faded, *style.fade, *style.fade_width, !right_to_left());
            }
        }
    }

    point on_scroll(const mouse_event& event) override {
        const float x = std::isfinite(event.scroll.x) ? event.scroll.x : 0;
        const float y = std::isfinite(event.scroll.y) ? event.scroll.y : 0;
        const float previous = offset_;
        const float sign = right_to_left() && x != 0 ? -1.0f : 1.0f;
        set_offset(offset_ + (x != 0 ? x : y) * sign);
        const float used = (offset_ - previous) * sign;

        if (x != 0) {
            return {event.scroll.x - used, event.scroll.y};
        }

        return {event.scroll.x, event.scroll.y - used};
    }

    rect scroll_into_view(rect area) override {
        const rect view = content_bounds();
        float distance = 0;

        if (area.x < view.x) {
            distance = area.x - view.x;
        } else if (const float overflow = area.x + area.width - (view.x + view.width); overflow > 0) {
            distance = std::min(overflow, area.x - view.x);
        }

        const float sign = right_to_left() ? -1.0f : 1.0f;
        const float previous = offset_;
        set_offset(offset_ + distance * sign);
        return {area.x - (offset_ - previous) * sign, area.y, area.width, area.height};
    }

    void for_each_focus_child(const std::function<void(const element&)>& visit) const override {
        const auto indices = std::views::iota(std::size_t{0}, children_.size());
        auto found = std::ranges::find_if(indices, [this](std::size_t index) { return children_[index].contains_focus(); });

        if (found == indices.end()) {
            found = std::ranges::find_if(indices, [this](std::size_t index) { return tab(index).selected() && !tab(index).disabled(); });
        }

        if (found == indices.end()) {
            found = std::ranges::find_if(indices, [this](std::size_t index) { return !tab(index).disabled(); });
        }

        if (found != indices.end()) {
            visit(children_[*found]);
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        if (event.key != key::left && event.key != key::right && event.key != key::home && event.key != key::end) {
            return false;
        }

        const std::size_t count = children_.size();
        std::size_t current = 0;
        while (current < count && !children_[current].contains_focus()) {
            ++current;
        }

        if (current == count) {
            return false;
        }

        const bool forward = directed_key(event.key, layout_direction()) == key::right || event.key == key::home;

        if (event.key == key::home) {
            current = count - 1;
        }

        if (event.key == key::end) {
            current = 0;
        }

        const bool from_end = event.key == key::home || event.key == key::end;

        for (std::size_t step = 1; step <= count; ++step) {
            if (step == count && !from_end) {
                break;
            }

            const std::size_t index = forward ? (current + step) % count : (current + count - step) % count;
            auto& next = tab(index);

            if (next.disabled()) {
                continue;
            }

            next.focus();
            next.choose();
            return true;
        }

        return true;
    }

private:
    float max_offset() const { return std::max(content_width_ - content_bounds().width, 0.0f); }

    bool set_offset(float next) {
        next = std::clamp(next, 0.0f, max_offset());

        if (next == offset_) {
            return false;
        }

        offset_ = next;
        invalidate(invalidation::arrange);
        return true;
    }

    void paint_fade(canvas& target, rect area, color fill, float width, bool right) const {
        width = std::min(width, area.width / 2);
        const float scale = this->scale();
        const int steps = static_cast<int>(std::ceil(width * scale));

        if (steps <= 0) {
            return;
        }

        const float step = width / static_cast<float>(steps);

        for (int index = 0; index < steps; ++index) {
            const float from_edge = static_cast<float>(index) * step;
            const float x = right ? area.x + area.width - from_edge - step : area.x + from_edge;
            const float opacity = 1 - (static_cast<float>(index) + 0.5f) / static_cast<float>(steps);
            target.fill_rounded_rect({x, area.y, step, area.height}, 0, fill.with_alpha(fill.a * opacity));
        }
    }

    std::vector<element> children_;
    float offset_ = 0;
    float content_width_ = 0;
    std::optional<std::size_t> reveal_;
};

export class tabs_node : public styled_widget_node<tabs_style> {
public:
    tabs_node(std::vector<element> tabs, std::function<std::size_t()> selection)
        : bar(widget(std::make_shared<tab_bar_node>(std::move(tabs)))), selection_(std::move(selection)) {
        attach_child(bar);
        add_effect([this] {
            const auto alive = keep_alive();
            const std::size_t next = selection_();
            untracked([&] { show(next); });
        });
    }

    const element bar;

    tab_bar_node& tab_bar() const { return *bar.widget_node_as<tab_bar_node>(); }

    std::optional<std::size_t> shown() const {
        const auto& tabs = tab_bar().children();

        for (std::size_t index = 0; index < tabs.size(); ++index) {
            if (shown_ && tabs[index].widget_node_as<tab_node>() == shown_) {
                return index;
            }
        }

        return std::nullopt;
    }

    bool page_made(std::size_t index) const {
        const auto& tabs = tab_bar().children();
        return index < tabs.size() && pages_.contains(tabs[index].widget_node_as<tab_node>());
    }

    void set_tabs(std::vector<element> next) {
        const auto alive = keep_alive();
        std::unordered_set<const tab_node*> kept;

        for (const element& item : next) {
            kept.insert(item.widget_node_as<tab_node>());
        }

        std::vector<element> removed;

        for (const element& item : tab_bar().children()) {
            const tab_node* tab = item.widget_node_as<tab_node>();

            if (kept.contains(tab)) {
                continue;
            }

            removed.push_back(item);

            if (const auto page = pages_.find(tab); page != pages_.end()) {
                removed.push_back(page->second.holder);
                pages_.erase(page);
            }
        }

        const bool focus_lost = std::ranges::any_of(removed, &element::contains_focus);

        if (shown_ && !kept.contains(shown_)) {
            set_shown(nullptr, {});
        }

        tab_bar().set_children(std::move(next));

        for (const element& item : removed) {
            detach_child(item);
        }

        if (mounted()) {
            show(untracked([&] { return selection_(); }));
        }

        if (focus_lost) {
            shown_tab_.focus();
        }

        invalidate_layout();
    }

    invalidation style_invalidation(const tabs_style& next) const override {
        require(std::isfinite(*next.border_width) && *next.border_width >= 0, "Tab bar border width must be finite and nonnegative.");
        return styled_widget_node::style_invalidation(next);
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        visit(bar);
        const element* page = shown_page();

        if (page) {
            visit(*page);
        }

        for (const auto& made : pages_ | std::views::values) {
            if (&made.holder != page) {
                visit(made.holder);
            }
        }
    }

    void inspect(diagnostics& into) const override {
        into.kind("tabs").child(bar);

        if (const element* page = shown_page()) {
            into.child(*page);
        }
    }

    axis_constraints measure_width(float scale) override {
        const auto bar_width = bar.measure_width(scale);
        const element* page = shown_page();
        auto measured = page ? page->measure_width(scale) : axis_constraints{.stretch = 1};
        measured.min = std::max(measured.min, bar_width.min);
        measured.preferred = std::max(measured.preferred, bounded_preferred(bar_width));
        measured.max = std::max(measured.max, measured.min);
        return measured;
    }

    axis_constraints measure_height(float width, float scale) override {
        const float bar_height = bounded_preferred(bar.measure_height(width, scale));
        const element* page = shown_page();

        if (!page) {
            return content_sized(bar_height);
        }

        return grown_by(page->measure_height(width, scale), bar_height + *style().page_spacing);
    }

    void arrange(rect area) override {
        bar_height_ = std::min(bounded_preferred(bar.measure_height(area.width, scale())), area.height);
        arrange_child(bar, {area.x, area.y, area.width, bar_height_});
        const element* page = shown_page();

        if (!page) {
            return;
        }

        const float top = std::min(bar_height_ + *style().page_spacing, area.height);
        page_area_ = {area.x, area.y + top, area.width, area.height - top};
        arrange_child(*page, page_area_);
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        const rect area = content_bounds();
        const float border = std::min(*style.border_width, bar_height_);

        if (border > 0) {
            target.fill_rounded_rect({area.x, area.y + bar_height_ - border, area.width, border}, 0, *style.border);
        }

        bar.paint(target);

        if (const element* page = shown_page()) {
            page->paint(target);
        }
    }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t index) const override {
        if (index != 1 || !shown_page()) {
            return std::nullopt;
        }

        a11y::node panel;
        panel.role = a11y::role::tab_panel;
        panel.name = shown_->title();
        panel.bounds = page_area_;

        if (const auto id = shown_tab_.accessibility_id()) {
            panel.labelled_by = {*id};
        }

        return std::pair{pages_.at(shown_).panel, std::move(panel)};
    }

private:
    const element* shown_page() const {
        if (!shown_) {
            return nullptr;
        }

        const auto found = pages_.find(shown_);
        return found == pages_.end() ? nullptr : &found->second.holder;
    }

    void set_shown(const tab_node* next, element tab) {
        shown_ = next;
        shown_tab_ = std::move(tab);
        shown_signal_.set(next);
    }

    void show(std::size_t index) {
        const auto& tabs = tab_bar().children();
        element next_tab = index < tabs.size() ? tabs[index] : element{};
        const tab_node* next = next_tab.widget_node_as<tab_node>();

        if (next == shown_) {
            return;
        }

        if (next && !pages_.contains(next)) {
            const auto factory = next->page;
            auto holder = widget(std::make_shared<pane_node>((*factory)())).visible([shown = shown_signal_, next] { return shown() == next; });
            pages_.insert_or_assign(next, made_page{.holder = holder, .panel = a11y::new_node_id()});
            attach_child(holder);
        }

        const element* hidden = shown_page();
        const bool focus_inside = hidden && hidden->contains_focus();
        set_shown(next, std::move(next_tab));

        if (focus_inside) {
            shown_tab_.focus();
        }

        if (next) {
            tab_bar().reveal(index);
        }

        invalidate_layout();
    }

    struct made_page {
        element holder;
        a11y::node_id panel = 0;
    };

    std::function<std::size_t()> selection_;
    std::unordered_map<const tab_node*, made_page> pages_;
    const tab_node* shown_ = nullptr;
    element shown_tab_;
    signal<const tab_node*> shown_signal_ = signal<const tab_node*>(nullptr);
    float bar_height_ = 0;
    rect page_area_;
};
}

export class tabs;

/** A tab label and a factory that makes its page when first selected. */
export class tab : public styled_widget<tab, tabs_style> {
public:
    /** Creates a tab from its title and a factory for its page. */
    tab(value_source<std::string> auto title, value_factory<element> auto page)
        : styled_widget(std::make_shared<detail::tab_node>(as_value_factory<element>(std::move(page)))) {
        node_as<detail::tab_node>().bind_title(as_value_factory<std::string>(std::move(title)));
    }

    /** Sets the title source. */
    tab title(value_source<std::string> auto source) const {
        auto result = *this;
        node_as<detail::tab_node>().bind_title(as_value_factory<std::string>(std::move(source)));
        return result;
    }

    /** Returns the title shown on the tab. */
    std::string title() const { return node_as<detail::tab_node>().title(); }

    /** Controls whether `keyed_tabs` shows a close button. Handle close requests with `keyed_tabs::on_close()`. */
    tab closable(value_source<bool> auto source) const {
        auto result = *this;
        node_as<detail::tab_node>().bind_closable(as_value_factory<bool>(std::move(source)));
        return result;
    }

    /** Enables the close button when the tab is used in `keyed_tabs`. */
    tab closable() const { return closable(true); }

private:
    friend class tabs;

    detail::tab_node& state() const { return node_as<detail::tab_node>(); }
};

/** Shows one page at a time from a fixed collection of tabs. */
export class tabs : public styled_widget<tabs, tabs_style> {
public:
    /** Creates tabs with an initial index and individual tab arguments. */
    tabs(std::size_t selected, std::same_as<tab> auto... items) : tabs(signal<std::size_t>(selected), std::vector<tab>{std::move(items)...}) {}

    /** Creates tabs with a selection binding and individual tab arguments. */
    tabs(binding<std::size_t> selected, std::same_as<tab> auto... items) : tabs(std::move(selected), std::vector<tab>{std::move(items)...}) {}

    /** Creates tabs with an initial index and a vector of tabs. */
    tabs(std::size_t selected, std::vector<tab> items) : tabs(signal<std::size_t>(selected), std::move(items)) {}

    /** Creates tabs with a selection binding and a vector of tabs. */
    tabs(binding<std::size_t> selected, std::vector<tab> items) : tabs(std::make_shared<state>(std::move(selected)), std::move(items)) {}

    /** Calls the handler when a tab is selected. */
    tabs on_change(std::function<void(std::size_t)> handler) const {
        auto result = *this;
        state_->on_change = std::make_shared<std::function<void(std::size_t)>>(std::move(handler));
        return result;
    }

    /** Sets the style source for the tab bar and its tabs. */
    tabs style(value_source<tabs_style> auto source) const {
        auto result = *this;

        auto style_fn = as_value_factory<tabs_style>(std::move(source));

        styled_widget::style(style_fn);

        for (const auto& item : items_) {
            item.style(style_fn);
        }

        return result;
    }

    /** Returns the tabs in display order. */
    const std::vector<tab>& items() const { return items_; }

    /** Selects the tab at the given zero-based index. */
    void choose(std::size_t index) const {
        detail::require(index < items_.size(), "A tab index must be less than the number of tabs.");
        items_[index].state().choose();
    }

private:
    struct state {
        explicit state(binding<std::size_t> selected) : selected(std::move(selected)) {}

        binding<std::size_t> selected;
        std::shared_ptr<std::function<void(std::size_t)>> on_change;
    };

    tabs(std::shared_ptr<state> shared, std::vector<tab> items)
        : styled_widget(std::make_shared<detail::tabs_node>(tabs_of(shared, items), [shared] { return shared->selected(); })),
          state_(std::move(shared)), items_(std::move(items)) {}

    static std::vector<element> tabs_of(const std::shared_ptr<state>& shared, const std::vector<tab>& items) {
        std::vector<element> children;
        children.reserve(items.size());

        for (std::size_t index = 0; index < items.size(); ++index) {
            auto& item = items[index].state();
            detail::require(!item.in_tabs, "A tab can only be in one tabs widget.");
            item.in_tabs = true;
            const auto choose = [shared, index] {
                if (untracked([&] { return shared->selected() == index; })) {
                    return;
                }

                shared->selected.set(index);

                if (const auto handler = shared->on_change; handler && *handler) {
                    aqr::detail::invoke_callback(*handler, index);
                }
            };
            item.bind(choose, [shared, index] { return shared->selected() == index; });
            children.push_back(items[index]);
        }

        return children;
    }

    std::shared_ptr<state> state_;
    std::vector<tab> items_;
};

namespace detail {

template <std::copyable T, list_key Key>
class keyed_tabs_node : public tabs_node {
public:
    struct shared_state {
        explicit shared_state(binding<std::optional<Key>> selected) : selected(std::move(selected)) {}

        binding<std::optional<Key>> selected;
        std::shared_ptr<std::function<void(Key)>> on_change;
        std::shared_ptr<std::function<void(Key)>> on_close;
    };

    struct entry {
        Key key;
        signal<T> item;
        tab value;
    };

    keyed_tabs_node(std::shared_ptr<shared_state> shared, std::function<std::vector<T>()> source, std::function<Key(const T&)> key, std::function<tab(signal<T>)> factory)
        : tabs_node({}, [this] { return selected_index(); }),
          shared(std::move(shared)), source_(std::move(source)), key_(std::move(key)), factory_(std::move(factory)) {
        add_effect([this] {
            const auto alive = keep_alive();
            auto values = source_();
            untracked([&] { reconcile(std::move(values)); });
        });
    }

    const std::shared_ptr<shared_state> shared;
    std::optional<std::function<tabs_style()>> tab_style;

    const std::vector<entry>& entries() const { return entries_; }

    const entry* find(const Key& key) const {
        const auto found = std::ranges::find(entries_, key, &entry::key);
        return found == entries_.end() ? nullptr : &*found;
    }

    void on_unmount() override { requested_.reset(); }

private:
    std::size_t selected_index() const {
        const auto selected = shared->selected();

        if (!selected) {
            return std::numeric_limits<std::size_t>::max();
        }

        const auto found = std::ranges::find(entries_, *selected, &entry::key);
        return static_cast<std::size_t>(found - entries_.begin());
    }

    void reconcile(std::vector<T> values) {
        if (reconciling_) {
            requested_ = std::move(values);
            return;
        }

        struct reset_flag {
            bool& value;
            ~reset_flag() { value = false; }
        } reset{reconciling_};
        reconciling_ = true;

        for (;;) {
            requested_.reset();
            apply(std::move(values));

            if (!mounted() || !requested_) {
                break;
            }

            values = std::move(*requested_);
        }
    }

    void apply(std::vector<T> values) {
        std::vector<Key> keys;
        keys.reserve(values.size());
        std::unordered_set<Key> unique_keys;
        unique_keys.reserve(values.size());

        for (const T& value : values) {
            keys.push_back(key_(value));
            require(unique_keys.insert(keys.back()).second, "Tab keys must be unique.");
        }

        std::unordered_map<Key, std::size_t> previous;
        previous.reserve(entries_.size());

        for (std::size_t index = 0; index < entries_.size(); ++index) {
            previous.emplace(entries_[index].key, index);
        }

        std::vector<entry> next;
        next.reserve(values.size());
        std::vector<bool> kept;
        kept.reserve(values.size());

        for (const auto& [value, key] : std::views::zip(values, keys)) {
            if (const auto found = previous.find(key); found != previous.end()) {
                next.push_back(entries_[found->second]);
                kept.push_back(true);
                continue;
            }

            signal<T> item(value);
            tab made = factory_(item);

            if (!mounted()) {
                return;
            }

            adopt(made, key);
            next.push_back({key, std::move(item), std::move(made)});
            kept.push_back(false);
        }

        std::optional<std::optional<Key>> replacement;

        if (const auto selected = shared->selected(); selected && !unique_keys.contains(*selected)) {
            if (const auto found = previous.find(*selected); found != previous.end()) {
                replacement.emplace();

                for (std::size_t index = found->second + 1; index < entries_.size() && !*replacement; ++index) {
                    if (unique_keys.contains(entries_[index].key)) {
                        *replacement = entries_[index].key;
                    }
                }

                for (std::size_t index = found->second; index > 0 && !*replacement; --index) {
                    if (unique_keys.contains(entries_[index - 1].key)) {
                        *replacement = entries_[index - 1].key;
                    }
                }
            }
        }

        const bool changed = !std::ranges::equal(entries_, next, {}, &entry::key, &entry::key);
        entries_ = std::move(next);

        for (const auto& [current, value, retained] : std::views::zip(entries_, values, kept)) {
            if (retained) {
                current.item.set(value);
            }
        }

        if (replacement) {
            shared->selected.set(*replacement);
        }

        if (changed) {
            set_tabs(entries_ | std::views::transform([](const entry& current) { return element(current.value); }) | std::ranges::to<std::vector>());
        }
    }

    void adopt(const tab& made, const Key& key) {
        auto& state = *made.widget_node_as<tab_node>();
        require(!state.in_tabs, "A tab can only be in one tabs widget.");
        state.in_tabs = true;
        state.bind(
            [shared = shared, key] {
                if (untracked([&] { return shared->selected() == key; })) {
                    return;
                }

                shared->selected.set(key);

                if (const auto handler = shared->on_change; handler && *handler) {
                    aqr::detail::invoke_callback(*handler, key);
                }
            },
            [shared = shared, key] { return shared->selected() == key; },
            [shared = shared, key] {
                if (const auto handler = shared->on_close; handler && *handler) {
                    aqr::detail::invoke_callback(*handler, key);
                }
            }
        );

        if (tab_style) {
            made.style(*tab_style);
        }
    }

    std::function<std::vector<T>()> source_;
    std::function<Key(const T&)> key_;
    std::function<tab(signal<T>)> factory_;
    std::vector<entry> entries_;
    std::optional<std::vector<T>> requested_;
    bool reconciling_ = false;
};
}

/** Shows tabs keyed by model items. The application owns removing an item after a close request. */
export template <std::copyable T, detail::list_key Key>
class keyed_tabs : public styled_widget<keyed_tabs<T, Key>, tabs_style> {
    using node_type = detail::keyed_tabs_node<T, Key>;
    using shared_type = typename node_type::shared_state;
    using base = styled_widget<keyed_tabs, tabs_style>;

public:
    /** Creates model-backed tabs with a binding for the selected key. */
    template <class Source, class KeyFunction, value_factory<tab, signal<T>> Factory>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    keyed_tabs(binding<std::optional<Key>> selected, Source source, KeyFunction key, Factory factory)
        : base(std::make_shared<node_type>(std::make_shared<shared_type>(std::move(selected)), [source = std::move(source)]() mutable {
              if constexpr (std::invocable<Source&>) {
                  return std::ranges::to<std::vector<T>>(std::invoke(source));
              } else {
                  return std::ranges::to<std::vector<T>>(source);
              } }, as_value_factory<Key, const T&>(std::move(key)), as_value_factory<tab, signal<T>>(std::move(factory)))) {}

    /** Creates model-backed tabs with an initial selected key. */
    template <class Source, class KeyFunction, value_factory<tab, signal<T>> Factory>
        requires std::ranges::input_range<detail::list_range_t<Source>> &&
                 std::same_as<detail::list_value_t<Source>, T> && value_factory<KeyFunction, Key, const T&>
    keyed_tabs(std::optional<Key> selected, Source source, KeyFunction key, Factory factory)
        : keyed_tabs(binding<std::optional<Key>>(signal<std::optional<Key>>(std::move(selected))), std::move(source), std::move(key), std::move(factory)) {}

    /** Calls the handler when selection changes to a tab key. */
    keyed_tabs on_change(std::function<void(Key)> handler) const {
        auto result = *this;
        state().shared->on_change = std::make_shared<std::function<void(Key)>>(std::move(handler));
        return result;
    }

    /** Calls the handler when the user requests to close a tab. */
    keyed_tabs on_close(std::function<void(Key)> handler) const {
        auto result = *this;
        state().shared->on_close = std::make_shared<std::function<void(Key)>>(std::move(handler));
        return result;
    }

    /** Sets the style source for the keyed tab bar. */
    keyed_tabs style(value_source<tabs_style> auto source) const {
        auto result = *this;
        auto style_fn = as_value_factory<tabs_style>(std::move(source));

        base::style(style_fn);

        for (const auto& current : state().entries()) {
            current.value.style(style_fn);
        }

        state().tab_style = std::move(style_fn);
        return result;
    }

    /** Selects the tab with the given key. */
    void choose(const Key& key) const {
        const auto* found = state().find(key);
        detail::require(found != nullptr, "A tab key must belong to one of the tabs.");
        found->value.template widget_node_as<detail::tab_node>()->choose();
    }

    /** Requests that the tab with the given key close. */
    void close(const Key& key) const {
        const auto* found = state().find(key);
        detail::require(found != nullptr, "A tab key must belong to one of the tabs.");
        found->value.template widget_node_as<detail::tab_node>()->close();
    }

private:
    node_type& state() const { return this->template node_as<node_type>(); }
};

/** Deduces the tab item and key types from the model source and key function. */
export template <class Selected, class Source, class KeyFunction, class Factory>
keyed_tabs(Selected, Source, KeyFunction, Factory)
    -> keyed_tabs<detail::list_value_t<Source>, std::remove_cvref_t<std::invoke_result_t<KeyFunction&, const detail::list_value_t<Source>&>>>;

}
