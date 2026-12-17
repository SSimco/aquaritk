export module aqr.widgets:title_bar;

import std;
import aqr.core;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.gui;
import :source;
import :theme;
import :widget;

namespace aqr {

/** Appearance and sizing of a window title bar and its controls. */
export struct title_bar_style {
    text_style title{};
    std::optional<color> background{};
    std::optional<color> border{};
    std::optional<float> border_width{};
    insets padding = {8, 4, 8, 4};
    float spacing = 6;
    float button_size = 24;
    float mark_size = 8;
    std::optional<float> mark_width{};
    std::optional<color> mark{};
    std::optional<color> hover_button{};
    std::optional<color> pressed_button{};
    std::optional<color> hover_close;
    std::optional<color> hover_close_mark{};

    bool operator==(const title_bar_style&) const = default;
    /** Lists the title bar style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&title_bar_style::background, &title_bar_style::border, &title_bar_style::mark_size, &title_bar_style::mark_width, &title_bar_style::mark, &title_bar_style::hover_button, &title_bar_style::pressed_button, &title_bar_style::hover_close, &title_bar_style::hover_close_mark}, nested_paint_fields(&title_bar_style::title)); }
};

/** Fills unset title bar styles from the theme. */
export title_bar_style resolve_style(title_bar_style style, const theme& source) {
    return {
        .title = resolve_style(std::move(style.title), source),
        .background = style.background.value_or(source.colors.control),
        .border = style.border.value_or(source.colors.border),
        .border_width = style.border_width.value_or(source.border_width),
        .padding = style.padding,
        .spacing = style.spacing,
        .button_size = style.button_size,
        .mark_size = style.mark_size,
        .mark_width = style.mark_width.value_or(source.border_width),
        .mark = style.mark.value_or(source.colors.text),
        .hover_button = style.hover_button.value_or(source.colors.control_hover),
        .pressed_button = style.pressed_button.value_or(source.colors.control_pressed),
        .hover_close = style.hover_close.value_or(source.colors.error),
        .hover_close_mark = style.hover_close_mark.value_or(source.colors.on_accent),
    };
}

namespace detail {

struct window_drag_presses {
    std::optional<std::chrono::steady_clock::time_point> last_press;
    point last_position;

    bool press(const mouse_event& event, const window_services* services, std::chrono::milliseconds double_click) {
        if (event.type != mouse_event_type::press || !services) {
            return false;
        }

        if (event.button == mouse_button::right) {
            if (services->show_window_menu) {
                services->show_window_menu(event.position);
            }

            return true;
        }

        if (event.button != mouse_button::left) {
            return false;
        }

        const auto now = std::chrono::steady_clock::now();
        const float dx = event.position.x - last_position.x;
        const float dy = event.position.y - last_position.y;
        const bool repeated = last_press && now - *last_press <= double_click && dx * dx + dy * dy <= 16;
        last_press = repeated ? std::nullopt : std::optional(now);
        last_position = event.position;

        if (repeated) {
            if (services->toggle_maximized) {
                services->toggle_maximized();
            }
        } else if (services->begin_move) {
            services->begin_move();
        }

        return true;
    }
};

export struct title_bar_node : styled_node<title_bar_style> {
    title_bar_node()
        : styled_node([]() { return title_bar_style{}; }) {
        for (const auto kind : {button_kind::minimize, button_kind::maximize, button_kind::close}) {
            auto button = std::make_shared<control_node>([this, kind](const node& control) {
                switch (kind) {
                case button_kind::minimize:
                    return control.translate_builtin("window_minimize", "Minimize");
                case button_kind::maximize:
                    return maximized ? control.translate_builtin("window_restore", "Restore") : control.translate_builtin("window_maximize", "Maximize");
                case button_kind::close:
                    return control.translate_builtin("window_close", "Close");
                }
                return std::string{};
            });
            button->set_focus_opted_in(true);
            button->set_activate_handler([this, kind] { activate(kind); });
            button->bind_hidden([this, kind] {
                const auto offered = actions();
                return (kind == button_kind::minimize && !offered.minimize) || (kind == button_kind::maximize && !offered.maximize);
            });
            control(kind) = element(std::move(button));
        }
    }

    ~title_bar_node() override {
        unmount_children();
    }

    enum class button_kind {
        minimize,
        maximize,
        close,
    };

    struct button_place {
        button_kind kind;
        rect bounds;
    };

    struct control_node : node {
        explicit control_node(std::function<std::string(const node&)> name) : name(std::move(name)) {}
        std::function<std::string(const node&)> name;

        void inspect(diagnostics& into) const override { into.kind("title_bar_button"); }

        void paint(canvas&) const override {}

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::button;
            into.name = untracked([this] { return name(*this); });
            return true;
        }
    };

    element start;
    element end;
    std::string title;
    std::optional<effect> title_binding;
    std::optional<effect> window_binding;
    signal<window_actions> actions = window_actions{};
    bool maximized = false;
    shaped_text shaped;
    float scale = 1;
    point title_origin;
    rect title_clip;
    std::vector<button_place> buttons;
    std::array<element, 3> controls;
    std::optional<button_kind> hovered;
    std::optional<button_kind> pressed;
    window_drag_presses presses;

    void bind_title(std::function<std::string()> fn) {
        title_binding.reset();
        title_binding.emplace([this, fn = std::move(fn)] {
            const auto keep_alive = shared_from_this();
            auto next = fn();

            if (next == title) {
                return;
            }

            title = std::move(next);
            invalidate_layout();
        });
    }

    void replace(element& slot, element value) {
        const auto previous = std::exchange(slot, std::move(value));
        element_access::unmount(previous);

        if (context_) {
            const auto current = slot;
            element_access::mount(current, child_context());
        }

        invalidate_layout();
    }

    std::vector<button_kind> shown_buttons() const {
        std::vector<button_kind> kinds;
        const auto offered = untracked(actions);

        if (offered.minimize) {
            kinds.push_back(button_kind::minimize);
        }

        if (offered.maximize) {
            kinds.push_back(button_kind::maximize);
        }

        kinds.push_back(button_kind::close);
        return kinds;
    }

    float buttons_width() const {
        const auto count = static_cast<float>(shown_buttons().size());
        return count * style.button_size + std::max(count - 1, 0.0f) * style.spacing;
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override {
        visit(start);
        visit(end);

        for (const auto& button : controls) {
            visit(button);
        }
    }

    element& control(button_kind kind) { return controls.at(std::to_underlying(kind)); }
    const element& control(button_kind kind) const { return controls.at(std::to_underlying(kind)); }

    void unmount_children() {
        for_each_child([](const element& child) { element_access::unmount(child); });
    }

    void inspect(diagnostics& into) const override { into.kind("title_bar").add("title", title).child(start).child(end); }

    void mount(const mount_context& context) override {
        const auto current_context = context;
        const auto generation = mount_generation();
        styled_node::mount(current_context);

        if (mount_generation() != generation || !context_ || context_->updates != current_context.updates) {
            return;
        }

        window_binding.emplace([this, updates = updates_] {
            const auto keep_alive = shared_from_this();
            const window_actions next_actions = updates->offered_actions();
            const bool next_maximized = updates->reported_state().maximized;

            if (next_actions != untracked(actions)) {
                actions.set(next_actions);
                invalidate_layout();
            }

            if (next_maximized != maximized) {
                invalidate_paint();
            }

            maximized = next_maximized;
        });

        for_each_child([this](const element& child) {
            if (context_) {
                element_access::mount(child, child_context());
            }
        });
    }

    void prepare() override {
        element_access::prepare(start);
        element_access::prepare(end);
    }

    void unmount() override {
        window_binding.reset();
        hovered.reset();
        pressed.reset();
        unmount_children();
        styled_node::unmount();
    }

    float title_width() const { return shaped.width / scale; }

    axis_constraints measure_width(float new_scale) override {
        scale = new_scale;
        shaped = shape_with(style.title, title, scale);
        const insets& padding = style.padding;
        const float spacing = style.spacing;
        const float sides = bounded_preferred(start.measure_width(scale)) + bounded_preferred(end.measure_width(scale));
        const float least = padding.start + padding.end + sides + buttons_width() + 2 * spacing;
        return {.min = least, .preferred = least + title_width() + spacing, .stretch = 1};
    }

    axis_constraints measure_height(float, float) override {
        const insets& padding = style.padding;
        float tallest = std::max(style.button_size, (shaped.ascent + shaped.descent) / scale);

        for (const element& child : {start, end}) {
            const float width = bounded_preferred(child.measure_width(scale));
            tallest = std::max(tallest, bounded_preferred(child.measure_height(width, scale)));
        }

        return content_sized(tallest + padding.top + padding.bottom + *style.border_width);
    }

    void arrange(rect bounds) override {
        node::arrange(bounds);
        const insets& padding = style.padding;
        const float spacing = style.spacing;
        const rect area = content_bounds();
        const rect inner{area.x + padding.start, area.y + padding.top, std::max(area.width - padding.start - padding.end, 0.0f), std::max(area.height - padding.top - padding.bottom - *style.border_width, 0.0f)};
        const auto place_side = [&](const element& child, float x) {
            const float width = bounded_preferred(child.measure_width(scale));
            const float height = std::min(bounded_preferred(child.measure_height(width, scale)), inner.height);
            element_access::arrange(child, directed({x, inner.y + (inner.height - height) / 2, width, height}, area, layout_direction()));
            return width;
        };

        buttons.clear();
        const float size = style.button_size;
        float right = inner.x + inner.width - buttons_width();
        float x = right;

        for (const button_kind kind : shown_buttons()) {
            const auto placed = directed({x, inner.y + (inner.height - size) / 2, size, size}, area, layout_direction());
            buttons.push_back({kind, placed});
            element_access::arrange(control(kind), placed);
            x += size + spacing;
        }

        right -= spacing;
        const float end_width = bounded_preferred(end.measure_width(scale));

        if (end_width > 0) {
            right -= place_side(end, right - end_width) + spacing;
        } else {
            place_side(end, right);
        }

        float left = inner.x;
        const float start_width = place_side(start, left);

        if (start_width > 0) {
            left += start_width + spacing;
        }

        const float available = std::max(right - left, 0.0f);
        const float width = title_width();
        float title_x = inner.x + (inner.width - width) / 2;

        if (title_x < left || title_x + width > right) {
            title_x = width <= available ? std::clamp(title_x, left, right - width) : left;
        }

        const float height = (shaped.ascent + shaped.descent) / scale;
        title_origin = {directed({title_x, 0, width, 0}, area, layout_direction()).x, inner.y + (inner.height - height) / 2 + shaped.ascent / scale};
        title_clip = directed({left, area.y, available, area.height}, area, layout_direction());
    }

    void paint_mark(canvas& target, const button_place& button, color fill) const {
        const float half = style.mark_size / 2;
        const float line = *style.mark_width;
        const point center{button.bounds.x + button.bounds.width / 2, button.bounds.y + button.bounds.height / 2};
        switch (button.kind) {
        case button_kind::minimize:
            target.draw_line({center.x - half, center.y + half - line / 2}, {center.x + half, center.y + half - line / 2}, line, fill);
            break;
        case button_kind::maximize:
            if (maximized) {
                const float step = half / 2;
                target.stroke_rounded_rect({center.x - half, center.y - half + step, 2 * half - step, 2 * half - step}, 0, line, fill);
                target.draw_line({center.x - half + step, center.y - half + line / 2}, {center.x + half - line / 2, center.y - half + line / 2}, line, fill);
                target.draw_line({center.x + half - line / 2, center.y - half}, {center.x + half - line / 2, center.y + half - step}, line, fill);
            } else {
                target.stroke_rounded_rect({center.x - half, center.y - half, 2 * half, 2 * half}, 0, line, fill);
            }

            break;
        case button_kind::close:
            target.draw_line({center.x - half, center.y - half}, {center.x + half, center.y + half}, line, fill);
            target.draw_line({center.x - half, center.y + half}, {center.x + half, center.y - half}, line, fill);
            break;
        }
    }

    void paint(canvas& target) const override {
        target.fill_rounded_rect(bounds_, 0, *style.background);
        const float border = *style.border_width;

        if (border > 0) {
            target.fill_rounded_rect({bounds_.x, bounds_.y + bounds_.height - border, bounds_.width, border}, 0, *style.border);
        }

        if (!title.empty()) {
            target.push_clip(title_clip);
            target.draw_text(title_origin, shaped, *style.title.fill);
            target.pop_clip();
        }

        start.paint(target);
        end.paint(target);

        for (const button_place& button : buttons) {
            const bool close = button.kind == button_kind::close;
            const bool hover = hovered == button.kind;
            color mark = *style.mark;

            if (pressed == button.kind || hover) {
                const color fill = close && hover ? *style.hover_close : pressed == button.kind ? *style.pressed_button
                                                                                                : *style.hover_button;
                target.fill_rounded_rect(button.bounds, button.bounds.width / 2, fill);

                if (close && hover) {
                    mark = *style.hover_close_mark;
                }
            }

            paint_mark(target, button, mark);
            control(button.kind).paint(target);
        }
    }

    std::optional<button_kind> button_at(point position) const {
        for (const button_place& button : buttons) {
            if (aqr::contains(button.bounds, position)) {
                return button.kind;
            }
        }

        return std::nullopt;
    }

    std::shared_ptr<node> hit_test(point position) override {
        for (const element& child : {start, end}) {
            if (auto target = child.hit_test(position)) {
                return target;
            }
        }

        return contains(position) ? shared_from_this() : nullptr;
    }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        if (!contains(position)) {
            return false;
        }

        path.push_back(shared_from_this());

        for (const element& child : {start, end}) {
            if (child.hit_path(position, path)) {
                break;
            }
        }

        return true;
    }

    bool set_hovered(std::optional<button_kind> next) {
        if (std::exchange(hovered, next) == next) {
            return false;
        }

        invalidate_paint();
        return true;
    }

    void activate(button_kind kind) const {
        const auto& services = updates_->services;

        if (!services) {
            return;
        }

        const auto& action = kind == button_kind::minimize ? services->minimize : kind == button_kind::maximize ? services->toggle_maximized
                                                                                                                : services->close;

        if (action) {
            action();
        }
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move:
            return set_hovered(button_at(event.position));
        case mouse_event_type::leave:
            return set_hovered(std::nullopt);
        case mouse_event_type::press: {
            if (const auto kind = button_at(event.position)) {
                if (event.button != mouse_button::left) {
                    return true;
                }

                pressed = kind;
                invalidate_paint();
                return true;
            }

            return presses.press(event, updates_->services.get(), untracked(system_preferences().input).double_click_interval);
        }
        case mouse_event_type::release: {
            if (event.button != mouse_button::left || !pressed) {
                return false;
            }

            const auto kind = std::exchange(pressed, std::nullopt);
            invalidate_paint();

            if (button_at(event.position) == kind) {
                activate(*kind);
            }

            return true;
        }
        case mouse_event_type::cancel:
            if (pressed) {
                invalidate_paint();
            }

            pressed.reset();
            return false;
        default:
            return false;
        }
    }
};

}

/** A title bar with window dragging and controls for platform window actions. */
export class title_bar : public styled_widget<title_bar, title_bar_style> {
public:
    /** Creates a title bar with a title that can follow a source. */
    explicit title_bar(value_source<std::string> auto title)
        : styled_widget(std::make_shared<detail::title_bar_node>()) {
        node_as<detail::title_bar_node>().bind_title(as_value_factory<std::string>(std::move(title)));
    }

    /** Sets the text shown in the title bar. */
    title_bar title(value_source<std::string> auto source) const {
        node_as<detail::title_bar_node>().bind_title(as_value_factory<std::string>(std::move(source)));
        return *this;
    }

    /** Sets custom content at the title bar's start edge. */
    title_bar start(element content) const {
        auto& state = node_as<detail::title_bar_node>();
        state.replace(state.start, std::move(content));
        return *this;
    }

    /** Sets custom content at the title bar's end edge. */
    title_bar end(element content) const {
        auto& state = node_as<detail::title_bar_node>();
        state.replace(state.end, std::move(content));
        return *this;
    }
};

}
