export module aqr.widgets:widget_node;

import std;
import aqr.core;
import aqr.i18n;
import aqr.a11y;
import aqr.gfx;
import aqr.layout;
import aqr.platform;
import aqr.text;
import aqr.image;
import aqr.gui;
import :source;
import :theme;
import :inherited;
import :widget;
import :accessibility;

namespace aqr {

export class widget_node;
export template <class Style>
class styled_widget_node;

namespace detail {

template <class Base>
class widget_host_node;
export struct widget_node_access;
template <class Style>
class styled_widget_host_node;

class widget_node_host final : public widget_host {
public:
    widget_node_host(node& host, widget_node& client) : widget_host(host), client_(client) {}

    widget_node& client() const { return client_; }

private:
    widget_node& client_;
};

}

/** The behavior of a custom widget. Use a node only on the UI thread. Positions use logical window coordinates. */
export class widget_node {
public:
    widget_node() = default;
    widget_node(const widget_node&) = delete;
    widget_node& operator=(const widget_node&) = delete;
    virtual ~widget_node() = default;

    /**
        Reports the widget's kind, properties and children, which the inspector and
        `element::describe()` show.
    */
    virtual void inspect(diagnostics& into) const {
        into.kind("widget");
        for_each_child([&into](const element& child) { into.child(child); });
    }

    /** Returns the outline that `element::describe()` shows for the widget. */
    std::string describe() const {
        diagnostics into;
        inspect(into);
        return into.outline();
    }

protected:
    /** Measures the preferred size in logical units at a scale given in device pixels per logical unit. */
    virtual aqr::size natural_size(float /*scale*/) { return {}; }
    /** Call measure_width before measure_height. Height can depend on the width measurement. */
    virtual axis_constraints measure_width(float scale) {
        natural_ = natural_size(scale);
        return content_sized(natural_.width);
    }
    /** Measures height at the supplied logical width. Call after `measure_width()`. */
    virtual axis_constraints measure_height(float /*width*/, float /*scale*/) { return content_sized(natural_.height); }
    /** Returns the distance from the content's top edge to its first baseline, if any. */
    virtual std::optional<float> baseline(aqr::size /*content*/) { return std::nullopt; }
    /** Places the widget's children within the supplied content rectangle. */
    virtual void arrange(rect /*content*/) {}

    /** Records the widget into the canvas. The default paints its children in order. */
    virtual void paint(canvas& target) const {
        for_each_child([&target](const element& child) { child.paint(target); });
    }

    /** Visits the widget's children. Use `attach_child()` and `detach_child()` when the children change. */
    virtual void for_each_child(const std::function<void(const element&)>& /*visit*/) const {}
    /** Visits children for accessibility. By default, visits the same children as `for_each_child()`. */
    virtual void for_each_accessibility_child(const std::function<void(const element&)>& visit) const { for_each_child(visit); }
    /** The children that Tab moves focus into, such as only the checked option of a radio group. */
    virtual void for_each_focus_child(const std::function<void(const element&)>& visit) const { for_each_child(visit); }
    /**
        The children that hit testing tries at a position, first to last. By default the last child is
        tried first, as it paints above the others. A press on a child doesn't activate it when released
        at a position where this visits no children.
    */
    virtual void for_each_hit_child(point position, const std::function<void(const element&)>& visit) const;
    /**
        Whether a position that no child takes belongs to the widget, as for a divider that reacts only
        on its handle.
    */
    virtual bool hit(point position) const { return contains(position); }

    /** Handles a mouse event. An accepted press captures later events, including outside the node bounds. */
    virtual bool on_mouse(const mouse_event& /*event*/) { return false; }
    /** Handles a scroll event and returns the unconsumed scroll delta for ancestors. */
    virtual point on_scroll(const mouse_event& event) { return !disabled() && on_mouse(event) ? point{} : event.scroll; }
    /** Returns the cursor shown over the widget. */
    virtual cursor_shape cursor() const { return cursor_shape::arrow; }

    /** Returns whether the widget accepts keyboard focus. */
    virtual bool focusable() const { return false; }
    /**
        Whether Tab stops at the widget when it takes focus. Return false for a widget reached by other
        keys, such as a tab that isn't selected.
    */
    virtual bool tab_stop() const { return true; }
    /** Runs when the widget gains or loses keyboard focus. */
    virtual void on_focus_change(bool /*focused*/) {}
    /** Runs when keyboard navigation moves focus to the widget. `backward` indicates reverse traversal. */
    virtual void on_keyboard_focus(bool /*backward*/) {}
    /** Returns whether Tab is input for this widget. Ctrl+Tab still traverses focus. */
    virtual bool uses_tab() const { return false; }
    /** Handles a key event while focused. Return true to consume it. */
    virtual bool on_key(const key_event& /*event*/) { return false; }
    /** Handles a shortcut on an initial key press. In a window, focused widgets get the key first. Return true to consume it. */
    virtual bool on_shortcut(const key_event& /*event*/) { return false; }
    /** Handles a touch contact. Return true to take the contact. */
    virtual bool on_touch(const touch_event& /*event*/) { return false; }
    /** Returns whether pressing the widget preserves another widget's keyboard focus. */
    virtual bool keeps_focus_on_press() const { return false; }
    /**
        Whether a press that the widget took ends with its release wherever the pointer is, instead of
        being cancelled when the pointer is released over something that covers the widget, such as a
        scroll bar.
    */
    virtual bool releases_anywhere() const { return false; }

    /** Returns the editing context to share with the input method, or no value when the widget takes no text. */
    virtual std::optional<text_input_state> input_method_state() const { return std::nullopt; }
    /** Applies an input method event. Return true if the widget handles it. */
    virtual bool on_text_input(const text_input_event& /*event*/) { return false; }

    /** Scrolls as needed to reveal `area` and returns its resulting position. */
    virtual rect scroll_into_view(rect area) { return area; }

    /** Fills in the accessible node. Return false to omit the widget's own node. */
    virtual bool describe_accessibility(a11y::node& /*into*/) const { return false; }
    /** Adds accessible parts that do not have separate widgets. Give each part a stable ID. */
    virtual void add_accessibility_parts(a11y::node& /*node*/, std::vector<std::pair<a11y::node_id, a11y::node>>& /*parts*/) const {}
    /** Wraps a child by its index in `for_each_accessibility_child()`. An empty child can still have a wrapper. */
    virtual std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t /*child*/) const { return std::nullopt; }
    /** Returns the accessible part that has focus, if focus belongs to a part of this widget. */
    virtual std::optional<a11y::node_id> accessibility_focus() const { return std::nullopt; }
    /** Handles an assistive technology action. Return true if it was used. */
    virtual bool accessibility_action(const a11y::action_request& /*request*/) { return false; }
    /**
        A child that screen readers name with this widget's name, description and error, such as a
        field's text editor.
    */
    virtual std::optional<a11y::node_id> labelled_child() const { return std::nullopt; }

    /** Builds a context menu for a pointer position or, without a position, for keyboard activation. */
    virtual std::optional<element> context_menu_at(std::optional<point> /*position*/) { return std::nullopt; }
    /**
        Opens a menu of the platform's own, such as a text editor's edit menu, when the widget has no
        context menu. Returns whether a menu opened.
    */
    virtual bool show_default_menu(std::optional<point> /*position*/) { return false; }

    /** Runs when the widget joins a window, after its children. */
    virtual void on_mount() {}
    /** Runs when the widget leaves its window. Stops what `on_mount` started, such as a `ticker`. */
    virtual void on_unmount() {}

    /** Schedules a new layout and repaint. */
    void invalidate_layout();
    /** Schedules a repaint without requesting new layout. */
    void invalidate_paint();
    /** Marks the widget's accessibility data for updating. */
    void invalidate_accessibility();
    /** Requests an update at the specified invalidation stage. */
    void invalidate(invalidation stage);

    /** Returns whether the widget is mounted in a window. */
    bool mounted() const;
    /** Returns the arranged bounds, excluding margins. */
    rect bounds() const;
    /** Tests whether a position lies inside the arranged bounds. */
    bool contains(point position) const;
    /** Returns the arranged bounds after removing padding. */
    rect content_bounds() const;
    /** Returns the effective device pixels per logical unit. */
    float scale() const;
    /** Returns the theme currently used by the widget. */
    const aqr::theme& theme() const;

    /**
        Returns the nearest value of type `T` that `aqr::provide` gives, or `T{}`. Effects that call it
        rerun when the value changes.
    */
    template <std::default_initializable T>
    const T& inherited() const {
        return detail::inherited_source<T>(host_ ? host_->host_node().inherited() : nullptr)();
    }
    /** Returns a signal with the nearest value of type `T` that `aqr::provide` gives, or with `T{}`. */
    template <std::default_initializable T>
    read_only_signal<T> inherited_signal() const {
        return detail::inherited_or_default<T>(host_ ? host_->host_node().inherited() : nullptr);
    }
    /** Resolves a message from AquariTK's catalog and the nearest wording overrides. */
    std::string translate_builtin(std::string_view context, std::string_view source) const {
        return detail::library_tr(context, source, inherited<translation_overrides>());
    }
    /** Returns the reading direction used for horizontal layout. */
    aqr::layout_direction layout_direction() const;
    /** Returns whether the widget lays out from right to left. */
    bool right_to_left() const { return layout_direction() == aqr::layout_direction::right_to_left; }

    /** Shapes text at the supplied scale using the widget theme and reading direction. */
    shaped_text shape_text(text_style style, std::string_view text, float scale, text_direction direction = text_direction::automatic) const;
    /** Lays out a paragraph at the supplied scale using the widget theme. */
    paragraph layout_text(text_style style, std::string_view text, float scale, const paragraph_options& options = {}) const;
    /** Reuses the shaping of `previous` where the text is unchanged. */
    paragraph layout_text(text_style style, std::string_view text, float scale, const paragraph_options& options, const paragraph& previous) const;

    /** Opens the platform's text edit menu below a position. Returns false when the platform has none. */
    bool show_edit_menu(point position, std::vector<edit_menu_item> items);

    /** Returns the widget's current interaction state. */
    const widget_state& state() const;
    /** Returns a signal that tracks the widget's interaction state. */
    read_only_signal<widget_state> state_signal();
    /** Returns whether the widget is effectively disabled. */
    bool disabled() const;
    /** Returns whether the widget is effectively hidden. */
    bool hidden() const;

    /** Returns whether the widget has keyboard focus. */
    bool has_focus() const;
    /** Returns whether the widget should show a keyboard focus indication. */
    bool focus_visible() const;
    /** Requests keyboard focus for this widget. */
    void focus();
    /** Draws the theme's focus ring around the area when focus is visible. */
    void paint_focus_ring(canvas& target, rect area, float radius) const;
    /** Draws the focus ring with explicit style overrides when focus is visible. */
    void paint_focus_ring(canvas& target, rect area, float radius, focus_ring_style style) const;

    /** Empty until an `aqr::widget` holds the node. */
    std::optional<a11y::node_id> accessibility_id() const;

    /** Replaces the widget's popup, as the fluent `.popup` does. */
    void set_popup(popup_options options);
    /** Closes every popup open in the widget's window, as choosing a menu item does. */
    void close_popups();
    /** Joins the text of the visible children, as an accessible name for a widget without text of its own. */
    std::string content_text() const;

    /** Attaches a new child to the widget's mount context. */
    void attach_child(const element& child);
    /** Unmounts a removed child and invalidates layout. */
    void detach_child(const element& child);
    /** The bounds argument includes child margins. Stored child bounds exclude margins. */
    void arrange_child(const element& child, rect bounds);

    /** Asks scrollable ancestors to bring the rectangle into view. */
    void scroll_to(rect area);

    /** Registers an effect that runs while the widget is mounted. */
    void add_effect(std::function<void()> fn);
    /** Registers a factory for a timer that runs while the widget is mounted. */
    void add_timer(std::function<aqr::timer()> start);

    /** Moves the keyboard focus on from the focused widget, as Tab or Shift+Tab does. */
    void move_focus(bool backward);

    /**
        The buffer formats and the GPU devices that the window can show frames from, for a widget that
        shows frames another process renders.
    */
    std::vector<dmabuf_format> dmabuf_formats() const;
    /** Returns the window's GPU device files when available. */
    std::optional<aqr::drm_nodes> drm_nodes() const;

    /** Keeps the widget alive through callbacks that can remove it. */
    std::shared_ptr<widget_node> keep_alive();

    /** Writes UTF-8 text to the clipboard through this widget's window. */
    void set_clipboard_text(std::string text);
    /**
        Requests clipboard text through this widget's window. The callback can run immediately on the UI thread
        and receives an empty string if the clipboard offers no text. It is skipped if the window service is
        unavailable or the widget has been destroyed.
    */
    void request_clipboard_text(std::function<void(std::string)> on_text);
    /** Writes the primary selection text on platforms that support it. */
    void set_primary_selection_text(std::string text);
    /**
        Requests primary selection text. The callback receives an empty string if the service offers no text.
        Callback timing and lifetime follow `request_clipboard_text()`.
    */
    void request_primary_selection_text(std::function<void(std::string)> on_text);
    /** Replaces the contents of the clipboard with the supplied formats. */
    void set_clipboard(std::vector<clipboard_format> formats);
    /** Offers an image on this widget's clipboard. */
    void set_clipboard_image(image source);
    /** Returns the MIME types currently offered on this widget's clipboard. */
    std::vector<std::string> clipboard_mime_types() const;
    /** Requests data in the specified format. An unmounted widget reports `clipboard_error::unavailable`. */
    void request_clipboard(std::string mime_type, std::function<void(clipboard_result<std::vector<std::byte>>)> on_data);
    /** Requests an image in a format the library can decode. */
    void request_clipboard_image(std::function<void(clipboard_result<image>)> on_image);
    /**
        Starts a system drag from this widget's window. Call while a mouse button is held, such as
        from a move after a press. Returns false when the drag can't start. on_finished doesn't run
        after the widget is destroyed.
    */
    bool start_drag(drag_request request);

private:
    friend class widget;
    friend class element;
    template <class>
    friend class detail::widget_host_node;
    template <class>
    friend class styled_widget_node;
    friend struct detail::widget_node_access;
    template <class, invalidation>
    friend class node_property;

    static std::shared_ptr<detail::node> make_host(std::shared_ptr<widget_node> client);
    static widget_node& client_of(detail::node& host) { return *client_if(&host); }
    static widget_node* client_if(detail::node* host) {
        auto* found = static_cast<detail::widget_node_host*>(host->hosted());
        return found ? &found->client() : nullptr;
    }

    void request_text(std::function<void(std::function<void(std::string)>)> detail::window_services::* request, std::function<void(std::string)> on_text);
    std::shared_ptr<detail::window_services> services() const;

    template <class Result>
    std::function<void(Result)> while_mounted(std::function<void(Result)> callback) {
        if (!host_) {
            return callback;
        }

        return [alive = std::weak_ptr<detail::node>(host_->host_node().shared_from_this()), callback = std::move(callback)](Result result) {
            if (alive.lock()) {
                callback(std::move(result));
            }
        };
    }

    detail::widget_host* host_ = nullptr;
    std::size_t extent_ = sizeof(widget_node);
    aqr::size natural_;
    std::vector<std::function<void()>> pending_effects_;
    std::vector<std::function<aqr::timer()>> pending_timers_;
    std::shared_ptr<detail::popup_source> pending_popup_;
    mutable std::optional<aqr::theme> inactive_theme_;
    std::unordered_map<const detail::node*, std::shared_ptr<detail::layout_scope>> item_scopes_;

    void attach_item(const element& child);
    void detach_item(const element& child);
    detail::mount_context child_context_for(const element& child, detail::mount_context context) const;
};

namespace detail {

export struct widget_node_access {
    static widget_node* client(node& host) { return widget_node::client_if(&host); }
    static void invalidate_paint(widget_node& owner) { owner.invalidate_paint(); }
    static void invalidate(widget_node& owner, invalidation stage) { owner.invalidate(stage); }
    static std::shared_ptr<update_state> updates(const widget_node& owner) { return owner.host_ ? owner.host_->host_updates() : nullptr; }
    static aqr::transform window_transform(const widget_node& owner) { return owner.host_ ? owner.host_->host_node().window_transform() : aqr::transform{}; }
    static void attach_item(widget_node& owner, const element& child) { owner.attach_item(child); }
    static void detach_item(widget_node& owner, const element& child) { owner.detach_item(child); }

    static void remeasure_items(widget_node& owner) {
        for (const auto& [child, scope] : owner.item_scopes_) {
            ++scope->generation;
        }

        owner.invalidate(invalidation::arrange);
    }
    static void invalidate_accessibility(widget_node& owner) { owner.invalidate_accessibility(); }
    static std::size_t extent(const widget_node& owner) { return owner.extent_; }
    static void add_effect(widget_node& owner, std::function<void()> fn) { owner.add_effect(std::move(fn)); }
    static bool contains(const widget_node& owner, point position) { return owner.contains(position); }
    static void scroll_to(widget_node& owner, rect area) { owner.scroll_to(area); }
    static void set_clipboard_text(widget_node& owner, std::string text) { owner.set_clipboard_text(std::move(text)); }
    static void set_primary_selection_text(widget_node& owner, std::string text) { owner.set_primary_selection_text(std::move(text)); }
};
}

/**
    A custom widget node with a resolved style. Define `Style::paint_fields()` to list the fields
    that can change with just a repaint. Use `nested_paint_fields()` for a nested style.
*/
export template <class Style>
class styled_widget_node : public widget_node {
protected:
    /** Returns the resolved style for the current layout and paint. */
    const Style& style() const;
    /** The motion that changes of style move with, for the widget's own `aqr::state_fade`s. */
    const std::optional<motion>& transition() const;

    /** Override to request the update stage needed when a style change affects custom widget behavior. */
    virtual invalidation style_invalidation(const Style& next) const { return detail::default_style_invalidation(style(), next); }

private:
    template <class>
    friend class detail::styled_widget_host_node;
    friend class widget;

    static std::shared_ptr<detail::node> make_host(std::shared_ptr<styled_widget_node> client);
};

namespace detail {

template <class Base>
class widget_host_node : public Base {
public:
    template <class... Args>
    explicit widget_host_node(std::shared_ptr<widget_node> client, Args&&... args)
        : Base(std::forward<Args>(args)...),
          client_((require(client != nullptr, "A widget needs a node."), std::move(client))),
          host_(*this, *client_) {
        require(client_->host_ == nullptr, "A widget_node can belong to only one widget.");
        client_->host_ = &host_;

        for (auto& fn : std::exchange(client_->pending_effects_, {})) {
            this->add_effect(std::move(fn));
        }

        for (auto& start : std::exchange(client_->pending_timers_, {})) {
            this->add_timer(std::move(start));
        }

        if (client_->pending_popup_) {
            this->set_popup(std::exchange(client_->pending_popup_, nullptr));
        }
    }

    ~widget_host_node() override {
        for (const auto& child : children()) {
            element_access::unmount(child);
        }

        client_->host_ = nullptr;
    }

    widget_host_node(const widget_host_node&) = delete;
    widget_host_node& operator=(const widget_host_node&) = delete;

    widget_host* hosted() override { return &host_; }

    void inspect(diagnostics& into) const override { client_->inspect(into); }

    void mount(const mount_context& context) override {
        const auto current_context = context;
        const auto generation = this->mount_generation();
        Base::mount(current_context);

        if (this->mount_generation() != generation || !this->context_ || this->context_->updates != current_context.updates ||
            this->context_->inherited != current_context.inherited) {
            return;
        }

        const auto child_context = this->child_context();

        for (const auto& child : children()) {
            element_access::mount(child, client_->child_context_for(child, child_context));
        }

        if (!std::exchange(hooked_, true)) {
            client_->on_mount();
        }
    }

    void prepare() override {
        for (const auto& child : children()) {
            element_access::prepare(child);
        }
    }

    void unmount() override {
        for (const auto& child : children()) {
            element_access::unmount(child);
        }

        theme_binding_.reset();
        Base::unmount();

        if (std::exchange(hooked_, false)) {
            client_->on_unmount();
        }
    }

    axis_constraints measure_width(float scale) override { return client_->measure_width(scale); }
    axis_constraints measure_height(float width, float scale) override { return client_->measure_height(width, scale); }
    std::optional<float> baseline(aqr::size content) override { return client_->baseline(content); }

    void arrange(rect bounds) override {
        Base::arrange(bounds);
        client_->arrange(this->content_bounds());
    }

    void paint(canvas& target) const override { client_->paint(target); }

    void for_each_child(const std::function<void(const element&)>& visit) const override { client_->for_each_child(visit); }
    void for_each_accessibility_child(const std::function<void(const element&)>& visit) const override { client_->for_each_accessibility_child(visit); }
    void for_each_focus_child(const std::function<void(const element&)>& visit) const override { client_->for_each_focus_child(visit); }

    std::shared_ptr<node> hit_test(point position) override {
        for (const auto& child : hit_children(position)) {
            if (auto target = child.hit_test(position)) {
                return target;
            }
        }

        return client_->hit(position) ? this->shared_from_this() : nullptr;
    }

    bool hit_path(point position, std::vector<std::shared_ptr<node>>& path) override {
        const auto current = hit_children(position);
        const bool inside = client_->hit(position);

        if (inside) {
            path.push_back(this->shared_from_this());
        }

        for (const auto& child : current) {
            if (child.hit_path(position, path)) {
                return true;
            }
        }

        return inside;
    }

    bool allows_input(point position) const override { return !hit_children(position).empty(); }
    bool releases_anywhere() const override { return client_->releases_anywhere(); }

    bool on_mouse(const mouse_event& event) override { return client_->on_mouse(event); }
    point on_scroll(const mouse_event& event) override { return client_->on_scroll(event); }
    cursor_shape cursor() const override { return client_->cursor(); }
    bool accepts_focus() const override { return client_->focusable() || this->focus_opted_in(); }
    void on_focus_change(bool focused) override { client_->on_focus_change(focused); }
    void on_keyboard_focus(bool backward) override { client_->on_keyboard_focus(backward); }
    bool uses_tab() const override { return client_->uses_tab(); }
    bool tab_stop() const override { return Base::tab_stop() && client_->tab_stop(); }
    bool on_key(const key_event& event) override { return client_->on_key(event); }
    bool on_shortcut(const key_event& event) override { return client_->on_shortcut(event); }
    bool on_touch(const touch_event& event) override { return client_->on_touch(event); }
    bool keeps_focus_on_press() const override { return client_->keeps_focus_on_press(); }
    std::optional<text_input_state> input_method_state() const override { return client_->input_method_state(); }
    bool on_text_input(const text_input_event& event) override { return client_->on_text_input(event); }
    rect scroll_into_view(rect area) override { return client_->scroll_into_view(area); }
    bool describe_accessibility(a11y::node& into) const override { return client_->describe_accessibility(into); }
    bool accessibility_action(const a11y::action_request& request) override { return client_->accessibility_action(request) || Base::accessibility_action(request); }

    void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
        client_->add_accessibility_parts(into, parts);
    }

    std::optional<std::pair<a11y::node_id, a11y::node>> accessibility_wrapper(std::size_t child) const override {
        return client_->accessibility_wrapper(child);
    }

    std::optional<a11y::node_id> accessibility_focus() const override { return client_->accessibility_focus(); }
    std::optional<a11y::node_id> accessibility_editor() const override { return client_->labelled_child(); }

    bool open_default_context_menu(std::optional<point> position) override { return client_->show_default_menu(position); }

    std::shared_ptr<popup_source> context_menu_at(std::optional<point> position) override {
        auto content = client_->context_menu_at(position);

        if (!content) {
            return Base::context_menu_at(position);
        }

        this->set_part_menu(std::make_shared<popup_source>(popup_source{
            .open = signal<bool>(false),
            .content = std::move(*content),
            .side = popup_side::below,
            .framed = {},
            .anchor = {},
            .grab = true,
        }));
        return this->part_menu();
    }

protected:
    void bind_theme(const signal<aqr::theme>& source) override {
        if constexpr (std::same_as<Base, node>) {
            theme_binding_.reset();
            theme_binding_.emplace([this, source] {
                source();
                this->updates_->window_active();
                this->invalidate_layout();
            });
        } else {
            Base::bind_theme(source);
        }
    }

private:
    std::vector<element> children() const {
        std::vector<element> result;
        client_->for_each_child([&result](const element& child) { result.push_back(child); });
        return result;
    }

    std::vector<element> hit_children(point position) const {
        std::vector<element> result;
        client_->for_each_hit_child(position, [&result](const element& child) { result.push_back(child); });
        return result;
    }

    std::shared_ptr<widget_node> client_;
    widget_node_host host_;
    std::optional<effect> theme_binding_;
    bool hooked_ = false;
};

template <class Style>
class styled_widget_host_node final : public widget_host_node<styled_node<Style>> {
public:
    explicit styled_widget_host_node(std::shared_ptr<styled_widget_node<Style>> client)
        : widget_host_node<styled_node<Style>>(client, []() { return Style{}; }),
          styled_(client.get()) {}

protected:
    invalidation style_invalidation(const Style& next) const override { return styled_->style_invalidation(next); }

private:
    styled_widget_node<Style>* styled_;
};

}

template <class Style>
const Style& styled_widget_node<Style>::style() const {
    detail::require(host_ != nullptr, "A styled_widget_node has a style only while a widget shows it.");
    return static_cast<detail::styled_node<Style>&>(host_->host_node()).style;
}

template <class Style>
const std::optional<motion>& styled_widget_node<Style>::transition() const {
    detail::require(host_ != nullptr, "A styled_widget_node has a transition only while a widget shows it.");
    return static_cast<detail::styled_node<Style>&>(host_->host_node()).transition();
}

template <class Style>
std::shared_ptr<detail::node> styled_widget_node<Style>::make_host(std::shared_ptr<styled_widget_node> client) {
    return std::make_shared<detail::styled_widget_host_node<Style>>(std::move(client));
}

std::shared_ptr<detail::node> widget_node::make_host(std::shared_ptr<widget_node> client) {
    return std::make_shared<detail::widget_host_node<detail::node>>(std::move(client));
}

void widget_node::invalidate_layout() {
    if (host_) {
        host_->host_node().invalidate_layout();
    }
}

void widget_node::invalidate_paint() {
    if (host_) {
        host_->host_node().invalidate_paint();
    }
}

void widget_node::invalidate_accessibility() {
    if (host_) {
        host_->host_node().invalidate_accessibility();
    }
}

void widget_node::invalidate(invalidation stage) {
    if (host_) {
        host_->host_node().invalidate(stage);
    }
}

bool widget_node::mounted() const {
    return host_ && host_->host_node().theme_source();
}

rect widget_node::bounds() const {
    return host_ ? host_->host_node().bounds() : rect{};
}

bool widget_node::contains(point position) const {
    return host_ && host_->host_node().contains(position);
}

rect widget_node::content_bounds() const {
    return host_ ? host_->host_content_bounds() : rect{};
}

float widget_node::scale() const {
    return host_ ? host_->host_scale() : 1;
}

const aqr::theme& widget_node::theme() const {
    const auto* source = host_ ? host_->host_node().theme_source() : nullptr;

    if (!source) {
        return default_theme();
    }

    const aqr::theme& current = untracked([source]() -> const aqr::theme& { return (*source)(); });

    if (!current.inactive_colors || untracked(host_->host_updates()->window_active)) {
        return current;
    }

    inactive_theme_ = current;
    inactive_theme_->colors = *current.inactive_colors;
    return *inactive_theme_;
}

shaped_text widget_node::shape_text(text_style style, std::string_view text, float scale, text_direction direction) const {
    return detail::shape_with(resolve_style(std::move(style), theme()), text, scale, direction, text_fallback(layout_direction()));
}

paragraph widget_node::layout_text(text_style style, std::string_view text, float scale, const paragraph_options& options) const {
    return detail::layout_with(resolve_style(std::move(style), theme()), text, scale, options);
}

paragraph widget_node::layout_text(text_style style, std::string_view text, float scale, const paragraph_options& options, const paragraph& previous) const {
    return detail::layout_with(resolve_style(std::move(style), theme()), text, scale, options, previous);
}

bool widget_node::show_edit_menu(point position, std::vector<edit_menu_item> items) {
    const auto services = this->services();

    if (!host_ || !services || !services->show_edit_menu) {
        return false;
    }

    const rect anchor = host_->host_node().to_window({position.x, position.y, 0, 0});
    return services->show_edit_menu({anchor.x, anchor.y}, std::move(items));
}

aqr::layout_direction widget_node::layout_direction() const {
    return host_ ? host_->host_node().layout_direction() : aqr::layout_direction::left_to_right;
}

const widget_state& widget_node::state() const {
    static const widget_state none;
    return host_ ? host_->host_node().current_state() : none;
}

read_only_signal<widget_state> widget_node::state_signal() {
    detail::require(host_ != nullptr, "A widget_node has a state signal only while a widget shows it.");
    return read_only_signal<widget_state>(host_->host_node().state_signal());
}

bool widget_node::disabled() const {
    return host_ && host_->host_node().disabled();
}

bool widget_node::hidden() const {
    return host_ && host_->host_node().hidden();
}

bool widget_node::has_focus() const {
    return host_ && host_->host_node().has_focus();
}

bool widget_node::focus_visible() const {
    return host_ && host_->host_node().focus_visible();
}

void widget_node::focus() {
    if (host_) {
        host_->host_node().focus();
    }
}

void widget_node::paint_focus_ring(canvas& target, rect area, float radius) const {
    paint_focus_ring(target, area, radius, {});
}

void widget_node::paint_focus_ring(canvas& target, rect area, float radius, focus_ring_style style) const {
    detail::paint_focus_ring(target, area, radius, resolve_style(std::move(style), theme()));
}

std::optional<a11y::node_id> widget_node::accessibility_id() const {
    return host_ ? std::optional(host_->host_node().accessibility_id()) : std::nullopt;
}

std::string widget_node::content_text() const {
    return host_ ? detail::content_text(host_->host_node()) : std::string{};
}

void widget_node::set_popup(popup_options options) {
    auto source = detail::make_popup_source(std::move(options));

    if (host_) {
        host_->host_node().set_popup(std::move(source));
    } else {
        pending_popup_ = std::move(source);
    }
}

void widget_node::close_popups() {
    const auto close = host_ ? host_->host_updates()->close_popups : nullptr;

    if (close) {
        close();
    }
}

void widget_node::for_each_hit_child(point, const std::function<void(const element&)>& visit) const {
    std::vector<element> children;
    for_each_child([&children](const element& child) { children.push_back(child); });

    for (const auto& child : children | std::views::reverse) {
        visit(child);
    }
}

void widget_node::attach_child(const element& child) {
    if (host_) {
        host_->attach_child(child);
    }
}

void widget_node::detach_child(const element& child) {
    detail::element_access::unmount(child);
    invalidate_layout();
}

void widget_node::attach_item(const element& child) {
    auto scope = std::make_shared<detail::layout_scope>();
    item_scopes_.insert_or_assign(detail::element_access::node_of(child).get(), scope);

    if (host_) {
        host_->attach_item(child, scope);
    }
}

void widget_node::detach_item(const element& child) {
    item_scopes_.erase(detail::element_access::node_of(child).get());
    detail::element_access::unmount(child);
    invalidate(invalidation::arrange);
}

detail::mount_context widget_node::child_context_for(const element& child, detail::mount_context context) const {
    if (const auto found = item_scopes_.find(detail::element_access::node_of(child).get()); found != item_scopes_.end()) {
        context.layout = found->second;
    }

    return context;
}

void widget_node::arrange_child(const element& child, rect bounds) {
    detail::element_access::arrange(child, bounds);
}

void widget_node::scroll_to(rect area) {
    if (!host_) {
        return;
    }

    if (const auto root = host_->host_updates()->root.lock()) {
        detail::scroll_into_view(element(root), host_->host_node(), area);
    }
}

void widget_node::add_effect(std::function<void()> fn) {
    if (host_) {
        host_->host_node().add_effect(std::move(fn));
    } else {
        pending_effects_.push_back(std::move(fn));
    }
}

void widget_node::add_timer(std::function<aqr::timer()> start) {
    if (host_) {
        host_->host_node().add_timer(std::move(start));
    } else {
        pending_timers_.push_back(std::move(start));
    }
}

std::shared_ptr<widget_node> widget_node::keep_alive() {
    return host_ ? std::shared_ptr<widget_node>(host_->host_node().shared_from_this(), this) : nullptr;
}

void widget_node::set_clipboard_text(std::string text) {
    const auto& services = host_ ? host_->host_updates()->services : nullptr;

    if (services && services->set_clipboard_text) {
        services->set_clipboard_text(std::move(text));
    }
}

void widget_node::set_primary_selection_text(std::string text) {
    const auto& services = host_ ? host_->host_updates()->services : nullptr;

    if (services && services->set_primary_selection_text) {
        services->set_primary_selection_text(std::move(text));
    }
}

void widget_node::set_clipboard(std::vector<clipboard_format> formats) {
    detail::set_clipboard(services().get(), std::move(formats));
}

void widget_node::set_clipboard_image(image source) {
    detail::set_clipboard_image(services().get(), std::move(source));
}

std::vector<std::string> widget_node::clipboard_mime_types() const {
    return detail::clipboard_mime_types(services().get());
}

void widget_node::request_clipboard(std::string mime_type, std::function<void(clipboard_result<std::vector<std::byte>>)> on_data) {
    detail::require(static_cast<bool>(on_data), "A clipboard request needs a callback");
    detail::request_clipboard(services().get(), std::move(mime_type), while_mounted(std::move(on_data)));
}

void widget_node::request_clipboard_image(std::function<void(clipboard_result<image>)> on_image) {
    detail::require(static_cast<bool>(on_image), "A clipboard request needs a callback");
    detail::request_clipboard_image(services().get(), while_mounted(std::move(on_image)));
}

bool widget_node::start_drag(drag_request request) {
    if (request.on_finished) {
        request.on_finished = while_mounted(std::move(request.on_finished));
    }

    return detail::start_drag(services().get(), std::move(request));
}

std::shared_ptr<detail::window_services> widget_node::services() const {
    return host_ ? host_->host_updates()->services : nullptr;
}

void widget_node::move_focus(bool backward) {
    if (!host_) {
        return;
    }

    if (auto root = host_->host_updates()->root.lock()) {
        detail::move_focus(detail::element_access::from_node(std::move(root)), backward);
    }
}

std::vector<dmabuf_format> widget_node::dmabuf_formats() const {
    const auto found = services();
    return found && found->dmabuf_formats ? found->dmabuf_formats() : std::vector<dmabuf_format>{};
}

std::optional<aqr::drm_nodes> widget_node::drm_nodes() const {
    const auto found = services();
    return found && found->drm_nodes ? found->drm_nodes() : std::nullopt;
}

void widget_node::request_clipboard_text(std::function<void(std::string)> on_text) {
    request_text(&detail::window_services::request_clipboard_text, std::move(on_text));
}

void widget_node::request_primary_selection_text(std::function<void(std::string)> on_text) {
    request_text(&detail::window_services::request_primary_selection_text, std::move(on_text));
}

void widget_node::request_text(std::function<void(std::function<void(std::string)>)> detail::window_services::* request, std::function<void(std::string)> on_text) {
    if (!host_) {
        return;
    }

    const auto services = host_->host_updates()->services;

    if (!services || !((*services).*request)) {
        return;
    }

    ((*services).*request)([alive = std::weak_ptr<detail::node>(host_->host_node().shared_from_this()), on_text = std::move(on_text)](std::string text) {
        if (alive.lock()) {
            on_text(std::move(text));
        }
    });
}

}
