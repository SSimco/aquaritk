export module aqr.controls:button;

import std;
import aqr.core;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.widgets;
import :control_metrics;

namespace aqr {

/** Appearance and sizing defaults for push buttons. */
export struct button_style {
    using theme_type = control_metrics;

    text_style text{};
    std::optional<insets> padding{};
    std::optional<float> corner_radius{};
    std::optional<float> border_width{};
    std::optional<color> background{};
    std::optional<color> border{};
    std::optional<color> hover_background{};
    std::optional<color> pressed_background{};
    std::optional<color> disabled{};
    focus_ring_style focus_ring{};
    icon_style icon{};
    std::optional<float> icon_spacing{};

    bool operator==(const button_style&) const = default;
    /** Lists the button style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&button_style::corner_radius, &button_style::border_width, &button_style::background, &button_style::border, &button_style::hover_background, &button_style::pressed_background, &button_style::disabled}, nested_paint_fields(&button_style::text), nested_paint_fields(&button_style::focus_ring), nested_paint_fields(&button_style::icon)); }
};

/** Fills unset button styles from the theme and control metrics. */
export button_style resolve_style(button_style style, const theme& source, const control_metrics& metrics) {
    return {
        .text = resolve_style(std::move(style.text), source),
        .padding = style.padding.value_or(metrics.control_padding),
        .corner_radius = style.corner_radius.value_or(source.corner_radius),
        .border_width = style.border_width.value_or(source.border_width),
        .background = style.background.value_or(source.colors.control),
        .border = style.border.value_or(source.colors.border),
        .hover_background = style.hover_background.value_or(source.colors.control_hover),
        .pressed_background = style.pressed_background.value_or(source.colors.control_pressed),
        .disabled = style.disabled.value_or(source.colors.disabled),
        .focus_ring = resolve_style(style.focus_ring, source),
        .icon = resolve_style({.fill = style.icon.fill.value_or(style.text.fill.value_or(source.colors.text)), .size = style.icon.size, .tinted = style.icon.tinted}, source),
        .icon_spacing = style.icon_spacing.value_or(metrics.icon_spacing),
    };
}

/** A push button whose content is a text label or an element. Use `on_click` to handle activation. */
export template <class Content = std::string>
    requires(std::same_as<Content, std::string> || std::same_as<Content, element>)
class button : public styled_widget<button<Content>, button_style> {
    using base = styled_widget<button<Content>, button_style>;

public:
    /** Creates a button with a text source that may change. */
    explicit button(value_source<std::string> auto text)
        requires std::same_as<Content, std::string>
        : base(std::make_shared<state>()) {
        this->template node_as<state>().bind_text(as_value_factory<std::string>(std::move(text)));
    }

    /**
        Shows any content inside the button's padding, such as a card, in place of its text and icon.
        Screen readers name the button by the text inside, unless it has an accessible name.
    */
    explicit button(element content)
        requires std::same_as<Content, element>
        : base(std::make_shared<state>()) {
        this->template node_as<state>().content = std::move(content);
    }

    /** Places an icon next to the button's text. */
    button icon(value_source<image_content> auto source) const
        requires std::same_as<Content, std::string>
    {
        auto result = *this;
        this->template node_as<state>().bind_icon(as_value_factory<image_content>(std::move(source)));
        return result;
    }

    /** Registers a function to call when the button is activated. */
    button on_click(std::function<void()> handler) const {
        auto result = *this;
        this->template node_as<state>().on_click = std::make_shared<std::function<void()>>(std::move(handler));
        return result;
    }
    /** Fires the click handler on press. Use it to open a popup while the compositor can still grab the pointer. */
    button click_on_press(bool enabled = true) const {
        auto result = *this;
        this->template node_as<state>().click_on_press = enabled;
        return result;
    }

    /** Triggers the button's action programmatically. */
    void click() const {
        const element keep_alive = *this;

        if (this->template node_as<state>().disabled()) {
            return;
        }

        const auto handler = this->template node_as<state>().on_click;

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler);
        }
    }

private:
    struct state : styled_widget_node<button_style> {
        using styled_widget_node::disabled;

        std::string text;
        std::optional<effect> binding;
        std::optional<element> content;
        image_content shown_icon;
        std::optional<effect> icon_binding;
        std::shared_ptr<std::function<void()>> on_click;
        shaped_text shaped;
        float scale = 1;
        bool hovered = false;
        bool pressed = false;
        bool click_on_press = false;
        state_fade hover_fade{[this] { invalidate_paint(); }};
        state_fade press_fade{[this] { invalidate_paint(); }};

        void inspect(diagnostics& into) const override {
            into.kind("button");

            if (content) {
                into.flag("disabled", disabled()).child(*content);
            } else {
                into.add("text", text).flag("disabled", disabled());
            }
        }

        void for_each_child(const std::function<void(const element&)>& visit) const override {
            if (content) {
                visit(*content);
            }
        }

        axis_constraints measure_width(float new_scale) override {
            if (!content) {
                return styled_widget_node::measure_width(new_scale);
            }

            const auto& padding = *style().padding;
            scale = new_scale;
            return grown_by(content->measure_width(scale), padding.start + padding.end);
        }

        axis_constraints measure_height(float width, float new_scale) override {
            if (!content) {
                return styled_widget_node::measure_height(width, new_scale);
            }

            const auto& padding = *style().padding;
            const float inner = std::max(width - padding.start - padding.end, 0.0f);
            return grown_by(content->measure_height(inner, scale), padding.top + padding.bottom);
        }

        void arrange(rect) override {
            if (content) {
                const rect inner = shrunk_by(content_bounds(), *style().padding, layout_direction());
                arrange_child(*content, {inner.x, inner.y, std::max(inner.width, 0.0f), std::max(inner.height, 0.0f)});
            }
        }

        void bind_icon(std::function<image_content()> fn) {
            icon_binding.reset();
            icon_binding.emplace([this, fn = std::move(fn)] {
                const auto alive = keep_alive();
                auto next = fn();

                if (same_content(next, shown_icon)) {
                    return;
                }

                const bool had_icon = !content_empty(shown_icon);
                shown_icon = std::move(next);

                if (had_icon != !content_empty(shown_icon)) {
                    invalidate_layout();
                } else {
                    invalidate_paint();
                }
            });
        }

        float icon_width() const {
            if (content_empty(shown_icon)) {
                return 0;
            }

            return *style().icon.size + (text.empty() ? 0 : *style().icon_spacing);
        }

        void bind_text(std::function<std::string()> fn) {
            binding.emplace([this, fn = std::move(fn)] {
                const auto alive = keep_alive();
                auto next = fn();

                if (next == text) {
                    return;
                }

                text = std::move(next);
                invalidate_layout();
            });
        }

        float text_height() const {
            if (text.empty() && !content_empty(shown_icon)) {
                return 0;
            }

            return (shaped.ascent + shaped.descent) / scale;
        }

        aqr::size natural_size(float new_scale) override {
            const auto& style = this->style();
            scale = new_scale;
            shaped = shape_text(style.text, text, scale);
            const float height = content_empty(shown_icon) ? text_height() : std::max(text_height(), *style.icon.size);
            return grown_by({icon_width() + shaped.width / scale, height}, *style.padding);
        }

        std::optional<float> baseline(aqr::size size) override {
            const auto& style = this->style();

            if (content) {
                const insets& padding = *style.padding;
                const auto inner = content->baseline({std::max(size.width - padding.start - padding.end, 0.0f), std::max(size.height - padding.top - padding.bottom, 0.0f)});
                return inner ? std::optional(padding.top + *inner) : std::nullopt;
            }

            if (text.empty()) {
                return std::nullopt;
            }

            const float line = content_empty(shown_icon) ? text_height() : std::max(text_height(), *style.icon.size);
            return style.padding->top + ((line - text_height()) / 2) + (shaped.ascent / scale);
        }

        void paint(canvas& target) const override {
            const auto& style = this->style();
            const bool off = disabled();
            const color active = style.hover_background->mix(*style.pressed_background, press_fade());
            const color background = off ? *style.background : style.background->mix(active, hover_fade());
            target.fill_rounded_rect(bounds(), *style.corner_radius, background);
            target.stroke_rounded_rect(bounds(), *style.corner_radius, *style.border_width, *style.border);

            if (content) {
                content->paint(target);

                if (focus_visible()) {
                    paint_focus_ring(target, bounds(), *style.corner_radius, style.focus_ring);
                }

                return;
            }

            const rect area = shrunk_by(content_bounds(), *style.padding, layout_direction());
            const float text_height = this->text_height();
            float line_height = text_height;

            if (!content_empty(shown_icon)) {
                line_height = std::max(text_height, *style.icon.size);
                auto icon = style.icon;

                if (off) {
                    icon.fill = style.disabled;
                }

                const rect box = directed({area.x, area.y + (line_height - *style.icon.size) / 2, *style.icon.size, *style.icon.size}, area, layout_direction());
                paint_icon(target, {box.x, box.y}, shown_icon, icon);
            }

            const rect line = directed({area.x + icon_width(), 0, shaped.width / scale, 0}, area, layout_direction());
            target.draw_text({line.x, area.y + (line_height - text_height) / 2 + shaped.ascent / scale}, shaped, off ? *style.disabled : *style.text.fill);

            if (focus_visible()) {
                paint_focus_ring(target, bounds(), *style.corner_radius, style.focus_ring);
            }
        }

        bool focusable() const override { return true; }

        void on_focus_change(bool) override { invalidate_paint(); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::button;
            into.name = content ? content_text() : text;
            into.actions = {a11y::action::click};
            return true;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (request.action != a11y::action::click) {
                return false;
            }

            const auto handler = on_click;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler);
            }

            return true;
        }

        bool on_key(const key_event& event) override {
            if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            if (event.key != key::space && event.key != key::enter) {
                return false;
            }

            const auto handler = on_click;

            if (handler && *handler) {
                aqr::detail::invoke_callback(*handler);
            }

            return true;
        }

        bool on_mouse(const mouse_event& event) override {
            const bool used = handle_mouse(event);
            hover_fade.set(hovered, transition());
            press_fade.set(hovered && pressed, transition());
            return used;
        }

        bool handle_mouse(const mouse_event& event) {
            switch (event.type) {
            case mouse_event_type::enter:
                return !std::exchange(hovered, true);
            case mouse_event_type::leave:
                return std::exchange(hovered, false);
            case mouse_event_type::press:
                if (event.button != mouse_button::left || !contains(event.position)) {
                    return false;
                }

                if (click_on_press) {
                    if (const auto handler = on_click; handler && *handler) {
                        aqr::detail::invoke_callback(*handler);
                    }
                }

                return !std::exchange(pressed, true);
            case mouse_event_type::release: {
                if (event.button != mouse_button::left || !std::exchange(pressed, false)) {
                    return false;
                }

                const auto handler = on_click;

                if (!click_on_press && contains(event.position) && handler && *handler) {
                    aqr::detail::invoke_callback(*handler);
                }

                return true;
            }
            case mouse_event_type::cancel:
                return std::exchange(pressed, false);
            default:
                return false;
            }
        }
    };
};

/** Deduces a text button from a string value, signal, or factory. */
export template <value_source<std::string> Source>
button(Source) -> button<std::string>;

/** Deduces a content button from a child element. */
export button(element) -> button<element>;

/** A button with a text label and optional icon. */
export using text_button = button<std::string>;
/** A button that hosts an arbitrary child element. */
export using content_button = button<element>;

/** Uses label as the tooltip and accessible name for the icon button. */
export text_button icon_button(value_source<image_content> auto icon, value_source<std::string> auto label) {
    return button("").icon(std::move(icon)).tooltip(std::move(label));
}

}
