export module aqr.controls:menu;

import std;
import aqr.core;
import aqr.gui;
import aqr.i18n;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.widgets;
import :control_metrics;
import :field;
import :button;
import :checkbox;
import :radio;

namespace aqr {

/** Appearance and sizing of menu popups and their items. */
export struct menu_style {
    using theme_type = control_metrics;

    text_style text{};
    insets padding = {4, 4, 4, 4};
    insets item_padding = {10, 5, 10, 5};
    float corner_radius = 4;
    std::optional<color> highlight{};
    std::optional<color> separator{};
    std::optional<color> disabled_text;
    float separator_width = 1;
    float separator_spacing = 4;
    checkbox_style checkbox;
    radio_style radio;
    float check_spacing = 8;
    icon_style icon{};
    std::optional<color> arrow{};
    float arrow_size = 8;
    float arrow_width = 1.5f;
    float arrow_spacing = 16;
    std::optional<color> shortcut{};
    float shortcut_spacing = 24;

    bool operator==(const menu_style&) const = default;
    /** Lists the menu style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&menu_style::corner_radius, &menu_style::highlight, &menu_style::separator, &menu_style::disabled_text, &menu_style::arrow, &menu_style::arrow_width, &menu_style::shortcut}, nested_paint_fields(&menu_style::text), nested_paint_fields(&menu_style::checkbox), nested_paint_fields(&menu_style::radio), nested_paint_fields(&menu_style::icon)); }
};

/** Fills unset menu styles from the theme and control metrics. */
export menu_style resolve_style(menu_style style, const theme& source, const control_metrics& metrics) {
    style.text = resolve_style(std::move(style.text), source);
    style.highlight = style.highlight.value_or(source.colors.control_hover);
    style.separator = style.separator.value_or(source.colors.border);
    style.disabled_text = style.disabled_text.value_or(source.colors.disabled);
    style.checkbox.box_size = style.checkbox.box_size.value_or(metrics.menu_check_size);
    style.checkbox = resolve_style(std::move(style.checkbox), source, metrics);
    style.radio.circle_size = style.radio.circle_size.value_or(metrics.menu_check_size);
    style.radio = resolve_style(std::move(style.radio), source, metrics);
    style.icon = resolve_style({.fill = style.icon.fill.value_or(*style.text.fill), .size = style.icon.size, .tinted = style.icon.tinted}, source);
    style.arrow = style.arrow.value_or(source.colors.muted_text);
    style.shortcut = style.shortcut.value_or(source.colors.muted_text);
    return style;
}

namespace detail {

export class menu_item_node : public styled_widget_node<menu_style> {
public:
    menu_item_node() {
        add_effect([this] {
            std::ignore = aqr::language();
            std::ignore = inherited<translation_overrides>();

            if (shortcut) {
                invalidate_layout();
            }
        });
    }

    using styled_widget_node::bounds;
    using styled_widget_node::disabled;
    using styled_widget_node::focus;
    using styled_widget_node::has_focus;
    using styled_widget_node::hidden;
    using styled_widget_node::keep_alive;
    using styled_widget_node::set_popup;

    void bind_shortcut(std::function<std::optional<aqr::shortcut>()> source) {
        shortcut_binding.reset();
        shortcut_binding.emplace([this, source = std::move(source)] {
            const auto alive = keep_alive();
            const auto next = source();
            require(!next || next->key != key::unknown, "A shortcut needs a key.");
            shortcut = next;
            invalidate_layout();
        });
    }

    std::shared_ptr<std::function<void()>> on_click;
    std::function<bool()> checked;
    bool radio = false;
    std::optional<signal<bool>> submenu_open;
    std::optional<element> submenu_content;
    std::function<std::optional<rect>()> parent_bounds;
    std::optional<aqr::shortcut> shortcut;
    std::optional<effect> shortcut_binding;
    bool has_icon = false;
    bool check_column = false;
    bool icon_column = false;
    std::function<void(menu_item_node&)> on_highlight;

    void bind_text(std::function<std::string()> fn) {
        text_binding_.reset();
        text_binding_.emplace([this, fn = std::move(fn)] {
            auto next = fn();

            if (next == text_) {
                return;
            }

            text_ = std::move(next);
            invalidate_layout();
        });
    }

    void bind_icon(std::function<image_content()> fn) {
        has_icon = true;
        icon_binding_.reset();
        icon_binding_.emplace([this, fn = std::move(fn)] {
            auto next = fn();

            if (same_content(next, shown_icon_)) {
                return;
            }

            shown_icon_ = std::move(next);
            invalidate_paint();
        });
    }

    void bind_checked(std::function<bool()> fn) {
        checked = fn;
        check_binding_.reset();
        check_binding_.emplace([this, fn = std::move(fn)] {
            if (std::exchange(shown_checked_, fn()) != shown_checked_) {
                invalidate_paint();
            }
        });
    }

    const std::string& text() const { return text_; }
    const image_content& icon() const { return shown_icon_; }
    std::string shortcut_label() const { return shortcut ? shortcut_text(*shortcut, inherited<translation_overrides>()) : std::string{}; }

    void inspect(diagnostics& into) const override {
        if (submenu_open) {
            into.kind("submenu").add("text", text_);
        } else if (checked) {
            into.kind(radio ? "menu_radio" : "menu_check").add("text", text_).add("checked", shown_checked_);
        } else {
            into.kind("menu_item").add("text", text_);
        }
    }

    aqr::size natural_size(float new_scale) override {
        const auto& style = this->style();
        scale_ = new_scale;
        shaped_ = shape_text(style.text, text_, scale_);
        shaped_shortcut_ = shortcut ? shape_text(style.text, shortcut_label(), scale_) : shaped_text{};
        float width = shaped_.width / scale_;

        if (check_column || icon_column) {
            width += mark_width() + style.check_spacing;
        }

        if (submenu_open) {
            width += style.arrow_spacing + style.arrow_size / 2;
        }

        if (shortcut) {
            width += style.shortcut_spacing + shaped_shortcut_.width / scale_;
        }

        float height = (shaped_.ascent + shaped_.descent) / scale_;

        if (checked) {
            height = std::max(height, radio ? *style.radio.circle_size : *style.checkbox.box_size);
        }

        if (has_icon) {
            height = std::max(height, *style.icon.size);
        }

        return grown_by({width, height}, style.item_padding);
    }

    bool highlighted() const {
        return hovered_ || focus_visible() || (submenu_open && untracked([&] { return (*submenu_open)(); }));
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();

        if (highlighted()) {
            target.fill_rounded_rect(bounds(), style.corner_radius, *style.highlight);
        }

        const rect area = shrunk_by(content_bounds(), style.item_padding, layout_direction());
        const auto place = [&](rect part) { return directed(part, area, layout_direction()); };
        float x = area.x;

        if (check_column && checked) {
            const float size = radio ? *style.radio.circle_size : *style.checkbox.box_size;
            const rect box = place({x + (mark_width() - size) / 2, area.y + (area.height - size) / 2, size, size});
            const auto mark = disabled() ? style.disabled_text : std::nullopt;

            if (radio) {
                paint_radio(target, box, style.radio, shown_checked_, 0, mark);
            } else {
                paint_checkbox(target, box, style.checkbox, shown_checked_ ? check_mark::check : check_mark::none, 0, mark);
            }
        } else if (icon_column) {
            auto icon = style.icon;

            if (disabled()) {
                icon.fill = style.disabled_text;
            }

            const rect box = place({x + (mark_width() - *icon.size) / 2, area.y + (area.height - *icon.size) / 2, *icon.size, *icon.size});
            paint_icon(target, {box.x, box.y}, shown_icon_, icon);
        }

        if (check_column || icon_column) {
            x += mark_width() + style.check_spacing;
        }

        const float line = (shaped_.ascent + shaped_.descent) / scale_;
        const float baseline = area.y + (area.height - line) / 2 + shaped_.ascent / scale_;
        target.draw_text({place({x, 0, shaped_.width / scale_, 0}).x, baseline}, shaped_, disabled() ? *style.disabled_text : *style.text.fill);

        if (shortcut) {
            const float width = shaped_shortcut_.width / scale_;
            target.draw_text({place({area.x + area.width - width, 0, width, 0}).x, baseline}, shaped_shortcut_, disabled() ? *style.disabled_text : *style.shortcut);
        }

        if (submenu_open) {
            const rect arrow = place({area.x + area.width - style.arrow_size / 2, area.y + (area.height - style.arrow_size) / 2, style.arrow_size / 2, style.arrow_size});
            paint_side_chevron(target, arrow, style.arrow_width, *style.arrow, !right_to_left());
        }
    }

    bool focusable() const override { return !disabled(); }

    void on_focus_change(bool) override { invalidate_paint(); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = !checked ? a11y::role::menu_item : radio ? a11y::role::radio_menu_item
                                                             : a11y::role::check_menu_item;
        into.name = text_;

        if (checked) {
            into.checked = shown_checked_ ? a11y::checked_state::checked : a11y::checked_state::unchecked;
        }

        if (shortcut) {
            into.shortcut = shortcut_label();
        }

        into.actions = {a11y::action::click};
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click) {
            return false;
        }

        activate();
        return true;
    }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
            if (std::exchange(hovered_, true)) {
                return false;
            }

            focus();

            if (on_highlight) {
                on_highlight(*this);
            }

            if (submenu_open) {
                submenu_open->set(true);
            }

            invalidate_paint();
            return true;
        case mouse_event_type::leave:
            if (!std::exchange(hovered_, false)) {
                return false;
            }

            invalidate_paint();
            return true;
        case mouse_event_type::press:
            return event.button == mouse_button::left && contains(event.position);
        case mouse_event_type::release:
            if (event.button != mouse_button::left) {
                return false;
            }

            if (contains(event.position)) {
                activate();
            }

            return true;
        default:
            return false;
        }
    }

    bool on_key(const key_event& event) override {
        if (event.type != key_event_type::press || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
            return false;
        }

        if (event.key == key::enter || event.key == key::space || (submenu_open && directed_key(event.key, layout_direction()) == key::right)) {
            activate();
            return true;
        }

        return false;
    }

    bool on_shortcut(const key_event& event) override {
        if (!shortcut || disabled() || submenu_open || !shortcut->matches(event)) {
            return false;
        }

        activate();
        return true;
    }

    void activate() {
        if (disabled()) {
            return;
        }

        if (submenu_open) {
            if (on_highlight) {
                on_highlight(*this);
            }

            submenu_open->set(true);
            return;
        }

        const auto handler = on_click;
        close_popups();

        if (handler && *handler) {
            aqr::detail::invoke_callback(*handler);
        }
    }

    void close_submenu() {
        if (submenu_open && untracked([&] { return (*submenu_open)(); })) {
            submenu_open->set(false);
        }
    }

private:
    float mark_width() const {
        const auto& style = this->style();
        float width = check_column ? std::max(*style.checkbox.box_size, *style.radio.circle_size) : 0;
        return icon_column ? std::max(width, *style.icon.size) : width;
    }

    std::string text_;
    std::optional<effect> text_binding_;
    std::optional<effect> check_binding_;
    image_content shown_icon_;
    std::optional<effect> icon_binding_;
    bool shown_checked_ = false;
    shaped_text shaped_;
    shaped_text shaped_shortcut_;
    float scale_ = 1;
    bool hovered_ = false;
};

class menu_separator_node : public styled_widget_node<menu_style> {
public:
    using styled_widget_node::hidden;

    void inspect(diagnostics& into) const override { into.kind("menu_separator"); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::separator;
        into.orientation = a11y::orientation::horizontal;
        return true;
    }

    aqr::size natural_size(float) override { return {0, style().separator_width + style().separator_spacing * 2}; }

    void paint(canvas& target) const override {
        const auto& style = this->style();
        const rect area = content_bounds();
        target.fill_rounded_rect({area.x, area.y + style.separator_spacing, area.width, style.separator_width}, 0, *style.separator);
    }
};
}

/** A menu item that runs an action when activated. */
export class menu_item : public styled_widget<menu_item, menu_style> {
public:
    /** Creates an action item with a text label. */
    explicit menu_item(value_source<std::string> auto text) : styled_widget(std::make_shared<detail::menu_item_node>()) {
        node_as<detail::menu_item_node>().bind_text(as_value_factory<std::string>(std::move(text)));
    }

    /** Registers the function called when the item is activated. */
    menu_item on_click(std::function<void()> handler) const {
        auto result = *this;
        node_as<detail::menu_item_node>().on_click = std::make_shared<std::function<void()>>(std::move(handler));
        return result;
    }

    /** Displays an icon next to the item label. */
    menu_item icon(value_source<image_content> auto source) const {
        auto result = *this;
        node_as<detail::menu_item_node>().bind_icon(as_value_factory<image_content>(std::move(source)));
        return result;
    }

    /** Assigns a fixed shortcut to the item. */
    menu_item shortcut(aqr::shortcut keys) const { return shortcut<aqr::shortcut>(keys); }

    /** Makes the item's shortcut follow a value source. */
    template <value_source<std::optional<aqr::shortcut>> Source>
    menu_item shortcut(Source keys) const {
        auto result = *this;
        node_as<detail::menu_item_node>().bind_shortcut(as_value_factory<std::optional<aqr::shortcut>>(std::move(keys)));
        return result;
    }

    /** Activates the item's action programmatically. */
    void click() const { node_as<detail::menu_item_node>().activate(); }
};

/** A menu item that toggles a bound boolean. */
export class menu_check : public styled_widget<menu_check, menu_style> {
public:
    /** Creates a menu item that toggles the supplied boolean binding. */
    menu_check(value_source<std::string> auto text, binding_source<bool> auto source) : styled_widget(std::make_shared<detail::menu_item_node>()) {
        auto& state = node_as<detail::menu_item_node>();
        const auto checked = as_binding<bool>(std::move(source));
        state.bind_text(as_value_factory<std::string>(std::move(text)));
        state.bind_checked([checked] { return checked(); });
        state.on_click = std::make_shared<std::function<void()>>([checked, handler = handler_] {
            const bool next = !untracked([&] { return checked(); });
            checked.set(next);

            if (*handler) {
                aqr::detail::invoke_callback(*handler, next);
            }
        });
    }

    /** Calls the handler after the item's checked state changes through activation. */
    menu_check on_change(std::function<void(bool)> handler) const {
        auto result = *this;
        *handler_ = std::move(handler);
        return result;
    }

    /** Assigns a fixed shortcut that toggles the item. */
    menu_check shortcut(aqr::shortcut keys) const { return shortcut<aqr::shortcut>(keys); }

    /** Follows a reactive shortcut source for the toggle. */
    template <value_source<std::optional<aqr::shortcut>> Source>
    menu_check shortcut(Source keys) const {
        auto result = *this;
        node_as<detail::menu_item_node>().bind_shortcut(as_value_factory<std::optional<aqr::shortcut>>(std::move(keys)));
        return result;
    }

    /** Activates the item programmatically, toggling its bound value. */
    void click() const { node_as<detail::menu_item_node>().activate(); }

private:
    std::shared_ptr<std::function<void(bool)>> handler_ = std::make_shared<std::function<void(bool)>>();
};

/** A menu item that selects a particular value in a binding. */
export template <std::equality_comparable Value>
class menu_radio : public styled_widget<menu_radio<Value>, menu_style> {
    using base = styled_widget<menu_radio<Value>, menu_style>;

public:
    /** Creates an item that selects `option` in a shared signal. */
    menu_radio(value_source<std::string> auto text, signal<Value> value, Value option)
        : base(std::make_shared<detail::menu_item_node>()) {
        auto& state = item();
        state.radio = true;
        state.bind_text(as_value_factory<std::string>(std::move(text)));
        state.bind_checked([value, option] { return value() == option; });
        state.on_click = std::make_shared<std::function<void()>>([value, option = std::move(option), handler = handler_] {
            if (untracked([&] { return value() == option; })) {
                return;
            }

            value.set(option);

            if (*handler) {
                aqr::detail::invoke_callback(*handler, option);
            }
        });
    }

    /** Calls the handler when this item selects its value. */
    menu_radio on_change(std::function<void(const Value&)> handler) const {
        auto result = *this;
        *handler_ = std::move(handler);
        return result;
    }

    /** Assigns a fixed shortcut that selects this option. */
    menu_radio shortcut(aqr::shortcut keys) const { return shortcut<aqr::shortcut>(keys); }

    /** Follows a reactive shortcut source for selecting this option. */
    template <value_source<std::optional<aqr::shortcut>> Source>
    menu_radio shortcut(Source keys) const {
        auto result = *this;
        item().bind_shortcut(as_value_factory<std::optional<aqr::shortcut>>(std::move(keys)));
        return result;
    }

    /** Activates the item programmatically, selecting its value. */
    void click() const { item().activate(); }

private:
    detail::menu_item_node& item() const { return this->template node_as<detail::menu_item_node>(); }

    std::shared_ptr<std::function<void(const Value&)>> handler_ = std::make_shared<std::function<void(const Value&)>>();
};

/** Draws a divider between items in a menu. */
export class menu_separator : public styled_widget<menu_separator, menu_style> {
public:
    /** Creates an inactive divider item. */
    menu_separator() : styled_widget(std::make_shared<detail::menu_separator_node>()) {}
};

namespace detail {

struct menu_bar_keys {
    std::function<bool(const key_event&)> handle;
};

export template <class T>
concept menu_items = std::convertible_to<T, element> || (std::ranges::input_range<T> && std::convertible_to<std::ranges::range_reference_t<T>, element>);

std::vector<element> flatten_menu_items(menu_items auto... parts) {
    std::vector<element> items;
    [[maybe_unused]] const auto append = [&](auto& part) {
        if constexpr (std::convertible_to<decltype(part), element>) {
            items.emplace_back(std::move(part));
        } else {
            for (auto&& item : part) {
                items.emplace_back(std::forward<decltype(item)>(item));
            }
        }
    };
    (append(parts), ...);
    return items;
}
}

/** A popup menu made from items and nested submenus. */
export class menu : public styled_widget<menu, menu_style> {
public:
    /** Builds a menu from its items in display order. */
    explicit menu(detail::menu_items auto... items) : styled_widget(std::make_shared<state>(detail::flatten_menu_items(std::move(items)...))) {
        node_as<state>().adopt_items();
    }

    /** Returns the menu's items in display order. */
    std::vector<element> items() const { return node_as<state>().items; }

private:
    friend class submenu;

    struct state : styled_widget_node<menu_style> {
        explicit state(std::vector<element> items) : items(items), content(aqr::column(std::move(items)).spacing(0)) {}

        using styled_widget_node::bounds;
        using styled_widget_node::keep_alive;
        using styled_widget_node::style;

        std::vector<element> items;
        element content;
        std::optional<signal<bool>> parent_open;

        std::vector<detail::menu_item_node*> item_nodes() const {
            std::vector<detail::menu_item_node*> found;

            for (const auto& child : items) {
                if (auto* item = child.widget_node_as<detail::menu_item_node>()) {
                    found.push_back(item);
                }
            }

            return found;
        }

        void adopt_items() {
            const auto found = item_nodes();
            const bool checks = std::ranges::any_of(found, [](const auto* item) { return static_cast<bool>(item->checked); });
            const bool icons = std::ranges::any_of(found, [](const auto* item) { return item->has_icon; });
            const auto self = std::weak_ptr(std::static_pointer_cast<state>(keep_alive()));

            for (auto* item : found) {
                item->parent_bounds = [self]() -> std::optional<rect> {
                    const auto shown = self.lock();
                    return shown ? std::optional(shown->bounds()) : std::nullopt;
                };
                item->check_column = checks;
                item->icon_column = icons;
                item->on_highlight = [this](detail::menu_item_node& highlighted) {
                    for (auto* other : item_nodes()) {
                        if (other != &highlighted) {
                            other->close_submenu();
                        }
                    }
                };
            }
        }

        void inspect(diagnostics& into) const override { into.kind("menu").children(items); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::menu;
            into.orientation = a11y::orientation::vertical;
            return true;
        }

        void on_mount() override { adopt_items(); }

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        axis_constraints measure_width(float scale) override {
            const auto& padding = style().padding;
            return grown_by(content.measure_width(scale), padding.start + padding.end);
        }

        axis_constraints measure_height(float width, float scale) override {
            const auto& padding = style().padding;
            return grown_by(content.measure_height(std::max(width - padding.start - padding.end, 0.0f), scale), padding.top + padding.bottom);
        }

        void arrange(rect area) override { arrange_child(content, shrunk_by(area, style().padding, layout_direction())); }

        void paint(canvas& target) const override { content.paint(target); }

        bool on_key(const key_event& event) override {
            if (event.type == key_event_type::release || event.modifiers.control || event.modifiers.alt || event.modifiers.super) {
                return false;
            }

            key_event logical = event;
            logical.key = directed_key(event.key, layout_direction());

            if (logical.key == key::left && parent_open) {
                parent_open->set(false);
                return true;
            }

            const auto bar_keys = untracked(inherited_signal<detail::menu_bar_keys>()).handle;

            if (bar_keys && bar_keys(logical)) {
                return true;
            }

            if (event.key != key::up && event.key != key::down && event.key != key::home && event.key != key::end) {
                return false;
            }

            auto found = item_nodes();
            std::erase_if(found, [](const auto* item) { return item->disabled(); });

            if (found.empty()) {
                return true;
            }

            const auto current = std::ranges::find_if(found, [](const auto* item) { return item->has_focus(); });
            std::size_t next = 0;

            if (event.key == key::end || (event.key == key::up && current == found.end())) {
                next = found.size() - 1;
            } else if (current != found.end() && event.key != key::home) {
                const auto index = static_cast<std::size_t>(current - found.begin());
                next = event.key == key::down ? (index + 1) % found.size() : (index + found.size() - 1) % found.size();
            }

            found.at(next)->focus();

            if (found.at(next)->on_highlight) {
                found.at(next)->on_highlight(*found.at(next));
            }

            invalidate_paint();
            return true;
        }
    };
};

/** A menu item that opens its own menu. */
export class submenu : public styled_widget<submenu, menu_style> {
public:
    /** Builds a labeled submenu containing the supplied items. */
    explicit submenu(value_source<std::string> auto text, detail::menu_items auto... items) : styled_widget(std::make_shared<detail::menu_item_node>()) {
        auto& state = node_as<detail::menu_item_node>();
        state.bind_text(as_value_factory<std::string>(std::move(text)));
        const signal<bool> open = false;
        state.submenu_open = open;
        const aqr::menu content(std::move(items)...);
        auto& list = *content.widget_node_as<menu::state>();
        list.parent_open = open;
        state.submenu_content = content;
        state.set_popup({
            .open = open,
            .content = content,
            .side = popup_side::end,
            .click = outside_click::passes,
            .placement = [item = std::weak_ptr(std::static_pointer_cast<detail::menu_item_node>(state.keep_alive())), list = std::weak_ptr(std::static_pointer_cast<menu::state>(list.keep_alive()))] {
                return placement(*item.lock(), *list.lock());
            },
        });
    }

    /** Displays an icon next to the submenu label. */
    submenu icon(value_source<image_content> auto source) const {
        auto result = *this;
        node_as<detail::menu_item_node>().bind_icon(as_value_factory<image_content>(std::move(source)));
        return result;
    }

    /** Requests that the submenu show or hide its popup. */
    void set_open(bool shown) const { node_as<detail::menu_item_node>().submenu_open->set(shown); }
    /** Returns whether the submenu is open. */
    bool is_open() const {
        return untracked([&] { return (*node_as<detail::menu_item_node>().submenu_open)(); });
    }

private:
    static popup_placement placement(const detail::menu_item_node& item, const menu::state& list) {
        rect anchor = item.bounds();

        if (const auto parent = item.parent_bounds ? item.parent_bounds() : std::nullopt) {
            anchor.x = parent->x;
            anchor.width = parent->width;
        }

        return {.anchor = anchor, .offset = {0, -list.style().padding.top}};
    }
};

/** Creates a text button that opens a popup menu containing the given items. */
export template <class... Items>
text_button menu_button(value_source<std::string> auto text, Items&&... items) {
    const signal<bool> open = false;
    return button(std::move(text))
        .click_on_press()
        .on_click([open] { open.set(!untracked([&] { return open(); })); })
        .popup(open, menu(std::forward<Items>(items)...));
}

/** Appearance and spacing for menu bar titles. */
export struct menu_bar_style {
    text_style text;
    insets padding = {4, 2, 4, 2};
    insets item_padding = {10, 4, 10, 4};
    float corner_radius = 4;
    std::optional<color> highlight;
    std::optional<color> disabled;

    bool operator==(const menu_bar_style&) const = default;
    /** Lists the menu bar style fields that can change without relayout. */
    static constexpr auto paint_fields() { return std::tuple_cat(std::tuple{&menu_bar_style::corner_radius, &menu_bar_style::highlight, &menu_bar_style::disabled}, nested_paint_fields(&menu_bar_style::text)); }
};

/** Fills unset menu bar styles from the theme. */
export menu_bar_style resolve_style(menu_bar_style style, const theme& source) {
    style.text = resolve_style(std::move(style.text), source);
    style.highlight = style.highlight.value_or(source.colors.control_hover);
    style.disabled = style.disabled.value_or(source.colors.disabled);
    return style;
}

namespace detail {

export class menu_bar_item_node;
class menu_bar_node;

struct menu_bar_control {
    signal<std::optional<std::size_t>> open{std::nullopt};
    std::vector<signal<bool>> menus;
    std::vector<std::weak_ptr<menu_bar_item_node>> titles;
    std::vector<std::unique_ptr<effect>> followers;
    std::weak_ptr<menu_bar_node> row;
    bool from_keyboard = false;

    popup_placement placement(std::size_t index) const;
    bool enabled(std::size_t index) const;

    void show(std::optional<std::size_t> index, bool keyboard) {
        if (index && !enabled(*index)) {
            return;
        }

        for (std::size_t other = 0; other < menus.size(); ++other) {
            if (other != index) {
                menus.at(other).set(false);
            }
        }

        if (index) {
            from_keyboard = keyboard;
            menus.at(*index).set(true);
        }

        open.set(index);
    }

    std::optional<std::size_t> next_enabled(std::size_t from, bool forward) const {
        const std::size_t count = menus.size();

        for (std::size_t step = 0; step < count; ++step) {
            const std::size_t index = forward ? (from + step) % count : (from + count - step) % count;

            if (enabled(index)) {
                return index;
            }
        }

        return std::nullopt;
    }

    void follow(std::size_t index) {
        followers.push_back(std::make_unique<effect>([this, index] {
            if (!menus.at(index)() && untracked([&] { return open(); }) == index) {
                open.set(std::nullopt);
            }
        }));
    }

    bool handle_key(const key_event& event) {
        const auto index = untracked([&] { return open(); });

        if (!index) {
            return false;
        }

        if (event.key == key::f10 && !event.modifiers.shift) {
            show(std::nullopt, false);
            return true;
        }

        if (event.key != key::left && event.key != key::right) {
            return false;
        }

        const std::size_t count = menus.size();
        const bool forward = event.key == key::right;
        show(next_enabled(forward ? (*index + 1) % count : (*index + count - 1) % count, forward), true);
        return true;
    }
};

export class menu_bar_item_node : public styled_widget_node<menu_bar_style> {
public:
    menu_bar_item_node() {
        add_effect([this] {
            if (std::exchange(shown_open_, open()) != shown_open_) {
                invalidate_paint();
            }
        });
    }

    using styled_widget_node::bounds;
    using styled_widget_node::disabled;
    using styled_widget_node::keep_alive;

    std::shared_ptr<menu_bar_control> bar;
    std::size_t index = 0;
    signal<bool> open{false};
    element content;

    void bind_text(std::function<std::string()> fn) {
        text_binding_.reset();
        text_binding_.emplace([this, fn = std::move(fn)] {
            auto next = fn();

            if (next == text_) {
                return;
            }

            text_ = std::move(next);
            invalidate_layout();
        });
    }

    void show_popup(std::function<bool()> show_focus, std::function<popup_placement()> placement) {
        set_popup({.open = open, .content = content, .side = popup_side::below, .show_focus = std::move(show_focus), .placement = std::move(placement)});
    }

    bool is_open() const {
        return untracked([&] { return open(); });
    }

    void inspect(diagnostics& into) const override { into.kind("menu_bar_item").add("text", text_).flag("disabled", disabled()); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::menu_item;
        into.name = text_;
        into.actions = {a11y::action::click};
        return true;
    }

    bool accessibility_action(const a11y::action_request& request) override {
        if (request.action != a11y::action::click || !bar) {
            return false;
        }

        bar->show(is_open() ? std::nullopt : std::optional(index), true);
        return true;
    }

    aqr::size natural_size(float new_scale) override {
        const auto& style = this->style();
        scale_ = new_scale;
        shaped_ = shape_text(style.text, text_, scale_);
        return grown_by({shaped_.width / scale_, (shaped_.ascent + shaped_.descent) / scale_}, style.item_padding);
    }

    void paint(canvas& target) const override {
        const auto& style = this->style();

        if (hovered_ || shown_open_) {
            target.fill_rounded_rect(bounds(), style.corner_radius, *style.highlight);
        }

        const rect area = shrunk_by(content_bounds(), style.item_padding, layout_direction());
        const float line = (shaped_.ascent + shaped_.descent) / scale_;
        target.draw_text({area.x, area.y + (area.height - line) / 2 + shaped_.ascent / scale_}, shaped_, disabled() ? *style.disabled : *style.text.fill);
    }

    bool keeps_focus_on_press() const override { return true; }

    bool on_mouse(const mouse_event& event) override {
        switch (event.type) {
        case mouse_event_type::enter:
            if (std::exchange(hovered_, true)) {
                return false;
            }

            if (bar && untracked([&] { return bar->open(); }).has_value() && !is_open()) {
                bar->show(index, false);
            }

            invalidate_paint();
            return true;
        case mouse_event_type::leave:
            if (!std::exchange(hovered_, false)) {
                return false;
            }

            invalidate_paint();
            return true;
        case mouse_event_type::press:
            if (event.button != mouse_button::left || !contains(event.position) || !bar) {
                return false;
            }

            bar->show(is_open() ? std::nullopt : std::optional(index), false);
            return true;
        case mouse_event_type::release:
            return event.button == mouse_button::left;
        default:
            return false;
        }
    }

private:
    std::string text_;
    std::optional<effect> text_binding_;
    shaped_text shaped_;
    float scale_ = 1;
    bool hovered_ = false;
    bool shown_open_ = false;
};

class menu_bar_title : public styled_widget<menu_bar_title, menu_bar_style> {
public:
    menu_bar_title() : styled_widget(std::make_shared<menu_bar_item_node>()) {}

    menu_bar_item_node& state() const { return node_as<menu_bar_item_node>(); }
};

class menu_bar_node : public styled_widget_node<menu_bar_style> {
public:
    menu_bar_node(element content, std::vector<element> titles)
        : titles_(std::move(titles)),
          content_(provide(
              signal<menu_bar_keys>(menu_bar_keys{.handle = [bar = std::weak_ptr(bar)](const key_event& event) {
                  const auto shown = bar.lock();
                  return shown && shown->handle_key(event);
              }}),
              std::move(content)
          )) {}

    using styled_widget_node::bounds;
    using styled_widget_node::keep_alive;

    std::shared_ptr<menu_bar_control> bar = std::make_shared<menu_bar_control>();

    void inspect(diagnostics& into) const override { into.kind("menu_bar").children(titles_); }

    bool describe_accessibility(a11y::node& into) const override {
        into.role = a11y::role::menu_bar;
        into.orientation = a11y::orientation::horizontal;
        return true;
    }

    void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content_); }

    axis_constraints measure_width(float scale) override {
        const auto& padding = style().padding;
        return grown_by(content_.measure_width(scale), padding.start + padding.end);
    }

    axis_constraints measure_height(float width, float scale) override {
        const auto& padding = style().padding;
        return grown_by(content_.measure_height(std::max(width - padding.start - padding.end, 0.0f), scale), padding.top + padding.bottom);
    }

    void arrange(rect area) override { arrange_child(content_, shrunk_by(area, style().padding, layout_direction())); }

    void paint(canvas& target) const override { content_.paint(target); }

    bool keeps_focus_on_press() const override { return true; }

    bool on_shortcut(const key_event& event) override {
        if (event.key != key::f10 || event.modifiers.shift || event.modifiers.control || event.modifiers.alt || event.modifiers.super ||
            bar->menus.empty()) {
            return false;
        }

        const auto first = bar->next_enabled(0, true);

        if (!first) {
            return false;
        }

        bar->show(first, true);
        return true;
    }

private:
    std::vector<element> titles_;
    element content_;
};

popup_placement menu_bar_control::placement(std::size_t index) const {
    const auto title = titles.at(index).lock();
    rect anchor = title->bounds();

    if (const auto shown = row.lock()) {
        anchor.y = shown->bounds().y;
        anchor.height = shown->bounds().height;
    }

    return {.anchor = anchor, .offset = {}};
}

bool menu_bar_control::enabled(std::size_t index) const {
    const auto title = titles.at(index).lock();
    return title && !title->disabled();
}

class menu_bar_row : public styled_widget<menu_bar_row, menu_bar_style> {
public:
    menu_bar_row(element content, std::vector<element> titles) : styled_widget(std::make_shared<menu_bar_node>(std::move(content), std::move(titles))) {}

    menu_bar_node& state() const { return node_as<menu_bar_node>(); }
};

export struct menu_bar_access;

}

/** A menu title and its popup for use in a menu bar. */
export class menu_bar_item {
public:
    /** Creates a menu bar title and the items in its popup. */
    explicit menu_bar_item(value_source<std::string> auto text, detail::menu_items auto... items) {
        auto& state = title_.state();
        state.bind_text(as_value_factory<std::string>(std::move(text)));
        state.content = menu(std::move(items)...);
        state.show_popup({}, {});
    }

    /** Sets the style source for this title. */
    menu_bar_item style(value_source<menu_bar_style> auto source) const {
        title_.style(std::move(source));
        return *this;
    }

    /** Observes pointer, focus, and interaction state for the menu title. */
    read_only_signal<widget_state> observe_state() const { return title_.observe_state(); }

    /** Disables interaction with this title while the source is true. */
    menu_bar_item disabled(value_source<bool> auto source) const {
        title_.disabled(std::move(source));
        return *this;
    }

    /** Returns whether this title's popup is open. */
    bool is_open() const { return title_.state().is_open(); }

    /** Returns the content shown in the popup. */
    element content() const { return title_.state().content; }

private:
    friend class menu_bar;

    detail::menu_bar_title title_;

    void join(const std::shared_ptr<detail::menu_bar_control>& bar, std::size_t index) const {
        auto& state = title_.state();
        state.bar = bar;
        state.index = index;
        bar->menus.push_back(state.open);
        bar->titles.push_back(std::static_pointer_cast<detail::menu_bar_item_node>(state.keep_alive()));
        bar->follow(index);
        state.show_popup(
            [bar = std::weak_ptr(bar)] {
                const auto shown = bar.lock();
                return shown && shown->from_keyboard;
            },
            [bar = std::weak_ptr(bar), index] { return bar.lock()->placement(index); }
        );
    }
};

/** A row of menus for a window. Menu presses preserve keyboard focus. */
export class menu_bar {
public:
    /** Creates a bar from its top-level menu titles. */
    explicit menu_bar(const std::same_as<menu_bar_item> auto&... titles)
        : row_(aqr::row(titles.title_...).spacing(0).alignment(main_alignment::start), std::vector<element>{titles.title_...}) {
        row_.state().bar->row = std::static_pointer_cast<detail::menu_bar_node>(row_.state().keep_alive());
        std::size_t index = 0;
        (titles.join(row_.state().bar, index++), ...);
    }

    /** Sets the style source used by the menu bar. */
    menu_bar style(value_source<menu_bar_style> auto source) const {
        row_.style(std::move(source));
        return *this;
    }

    /** Observes interaction state of the menu bar. */
    read_only_signal<widget_state> observe_state() const { return row_.observe_state(); }

    /** Disables interaction with the whole menu bar while the source is true. */
    menu_bar disabled(value_source<bool> auto source) const {
        row_.disabled(std::move(source));
        return *this;
    }

    /** Returns the zero-based index of the open menu, if any. */
    std::optional<std::size_t> open_menu() const { return row_.state().bar->open(); }

    /** Opens the menu at the given zero-based index. */
    void open(std::size_t index) const {
        detail::require(index < row_.state().bar->menus.size(), "The menu bar has no menu at this index.");
        row_.state().bar->show(index, false);
    }

    /** Closes the open menu, if any. */
    void close() const { row_.state().bar->show(std::nullopt, false); }

    /** Returns a text outline of the menu bar and its elements. */
    std::string describe() const { return row_.describe(); }

    /** Lets `window::menu_bar` take the bar. */
    operator element() const { return row_; }

private:
    friend struct detail::menu_bar_access;

    detail::menu_bar_row row_;
};

namespace detail {

export struct menu_bar_access {
    static element row(const aqr::menu_bar& bar) { return bar.row_; }
};

}

}
