export module aqr.widgets:native_view;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import :source;
import :widget;
import :widget_node;

namespace aqr {

/** Physical buffer width and height with the scale in device pixels per logical unit. */
export struct native_view_size {
    int width = 0;
    int height = 0;
    float scale = 1;

    bool operator==(const native_view_size&) const = default;
};

/**
    Tells a widget node when it stops being painted and when it is painted again, as when it scrolls out
    of view or a parent stops painting it. A node holds a class derived from `paint_watch`, calls
    `painted` from its `paint`, and overrides `shown_changed`, such as to pause work while hidden.
*/
export class paint_watch {
public:
    /** Creates a paint watcher for the node that calls `painted()`. */
    explicit paint_watch(widget_node& owner) : owner_(owner), relay_(std::make_shared<relay>(*this)) {}
    paint_watch(const paint_watch&) = delete;
    paint_watch& operator=(const paint_watch&) = delete;
    virtual ~paint_watch() { relay_->watch = nullptr; }

    /** Records that the owner painted in this frame. `shown` false counts as hidden, as for an empty area. */
    void painted(bool shown = true) const {
        painted_ = true;

        if (const auto updates = detail::widget_node_access::updates(owner_)) {
            auto& owners = updates->child_surfaces;

            if (std::ranges::none_of(owners, [&](const auto& owner) { return owner.lock() == relay_; })) {
                owners.push_back(std::static_pointer_cast<detail::child_surface_owner>(relay_));
            }
        }

        set_shown(shown);
    }

    /** Returns whether the owner was shown in the most recent frame. */
    bool shown() const { return shown_; }

protected:
    /** Returns the widget node that owns this watcher. */
    widget_node& owner() const { return owner_; }

    /** Runs when the owner is shown in a frame after it wasn't, and when a frame ends without showing it. */
    virtual void shown_changed(bool /*shown*/) {}
    /** Runs after the window presents a frame. */
    virtual void frame_presented() {}
    /** Runs when the window gives up its surfaces, as when it closes. */
    virtual void window_released() { set_shown(false); }

    /** Updates the visibility state and calls `shown_changed` if it changed. */
    void set_shown(bool next) const {
        if (std::exchange(shown_, next) != next) {
            const_cast<paint_watch&>(*this).shown_changed(next);
        }
    }

    /** Marks the owner as hidden without running `shown_changed`. */
    void forget_shown() { shown_ = false; }

private:
    struct relay final : detail::child_surface_owner {
        explicit relay(paint_watch& watch) : watch(&watch) {}

        paint_watch* watch;

        void begin_paint() override {
            if (watch) {
                watch->painted_ = false;
            }
        }

        void end_paint() override {
            if (watch && !watch->painted_) {
                watch->set_shown(false);
            }
        }

        void presented() override {
            if (watch) {
                watch->frame_presented();
            }
        }

        void release_surface() override {
            if (watch) {
                watch->window_released();
            }
        }
    };

    widget_node& owner_;
    std::shared_ptr<relay> relay_;
    mutable bool painted_ = false;
    mutable bool shown_ = false;
};

/**
    A native surface of the platform's own, which covers an area of its owner while the owner is
    painted, for content that another toolkit or a render thread draws. A node holds a class derived
    from `child_surface`, calls `place` from its `paint` and `release` from its `on_unmount`, and
    overrides the hooks. Hooks run on the UI thread. The surface covers the window's content.
*/
export class child_surface : public paint_watch {
public:
    using paint_watch::paint_watch;

    /**
        Shows the surface over `area`, and creates it the first time. The surface hides while the area is
        empty, clipped, transformed or transparent.
    */
    void place(canvas& target, rect area) const {
        const bool clipped = !target.clip_contains(area);
        const bool transformed = detail::widget_node_access::window_transform(owner()) != aqr::transform{};

        if (area.width <= 0 || area.height <= 0 || clipped || transformed || target.opacity() <= 0 || !create()) {
            painted(false);
            return;
        }

        target.hold_in_place();
        const auto whole = [](float from, float length) {
            return static_cast<int>(std::lround(from + length)) - static_cast<int>(std::lround(from));
        };
        const float scale = surface_->scale();
        const auto pixels = [scale](int length) { return static_cast<int>(std::lround(static_cast<float>(length) * scale)); };
        const native_view_size next{.width = pixels(whole(area.x, area.width)), .height = pixels(whole(area.y, area.height)), .scale = scale};
        auto& self = const_cast<child_surface&>(*this);

        if (next != reported_) {
            const bool attaching = !reported_;
            reported_ = next;

            if (attaching) {
                self.attached(surface_->handles(), next);
            } else {
                self.resized(next);
            }
        }

        if (!surface_) {
            return;
        }

        surface_->place(area);
        painted(true);
    }

    /**
        Destroys the surface, as when the owner leaves its window. A later `place` tries again to create
        a surface that failed.
    */
    void release() {
        failed_ = false;

        if (!surface_) {
            return;
        }

        const auto released = std::exchange(surface_, std::nullopt);
        reported_.reset();
        forget_shown();
        detached();
    }

protected:
    /** Runs when the surface is created. The handles stay valid until `detached` returns. */
    virtual void attached(const native_handles& /*handles*/, native_view_size /*size*/) {}
    /** Runs when the surface's buffer size or scale changes. */
    virtual void resized(native_view_size /*size*/) {}
    /** Runs before the surface is destroyed. Release what depends on its handles before returning. */
    virtual void detached() {}
    /** Runs when the platform fails to create the surface. */
    virtual void failed(const std::string& /*message*/) {}
    /** Runs when the surface shows or hides. A hidden surface can keep its buffers and stop drawing. */
    virtual void visibility_changed(bool /*visible*/) {}

    void shown_changed(bool shown) override {
        if (!shown && surface_) {
            surface_->hide();
        }

        visibility_changed(shown);
    }

    void frame_presented() override {
        if (surface_) {
            surface_->parent_presented();
        }
    }

    void window_released() override { release(); }

private:
    bool create() const {
        if (surface_) {
            return true;
        }

        const auto updates = detail::widget_node_access::updates(owner());

        if (failed_ || !updates || !updates->services || !updates->services->create_child_surface) {
            return false;
        }

        auto created = updates->services->create_child_surface();

        if (!created) {
            failed_ = true;
            const_cast<child_surface&>(*this).failed(created.error());
            return false;
        }

        surface_.emplace(*std::move(created));
        return true;
    }

    mutable std::optional<native_child_surface> surface_;
    mutable std::optional<native_view_size> reported_;
    mutable bool failed_ = false;
};

namespace detail {

class native_view_node final : public widget_node {
public:
    std::function<void(const native_handles&, native_view_size)> attach;
    std::function<void(native_view_size)> resize;
    std::function<void()> detach;
    std::function<void(const std::string&)> error;
    std::function<bool(const mouse_event&)> mouse;
    std::function<bool(const key_event&)> key;
    std::function<void(bool)> focus_handler;
    std::function<void(bool)> visibility;
    std::function<bool(const text_input_event&)> text_input;

    void inspect(diagnostics& into) const override { into.kind("native_view"); }

    void bind_cursor(std::function<cursor_shape()> fn) {
        cursor_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            const auto next = fn();

            if (std::exchange(shape_, next) != next) {
                invalidate_paint();
            }
        });
    }

    void bind_input_method(std::function<std::optional<text_input_state>()> fn) {
        input_binding_.emplace([this, fn = std::move(fn)] {
            const auto alive = keep_alive();
            auto next = fn();

            if (next != input_state_) {
                input_state_ = std::move(next);
                invalidate_paint();
            }
        });
    }

protected:
    void paint(canvas& target) const override { surface_.place(target, content_bounds()); }

    void on_unmount() override { surface_.release(); }

    bool releases_anywhere() const override { return true; }

    bool on_mouse(const mouse_event& event) override {
        if (!mouse) {
            return false;
        }

        const rect area = content_bounds();
        auto local = event;
        local.position = {event.position.x - area.x, event.position.y - area.y};
        return invoke_callback(mouse, local);
    }

    cursor_shape cursor() const override { return shape_; }
    bool focusable() const override { return static_cast<bool>(key); }
    bool on_key(const key_event& event) override { return key && invoke_callback(key, event); }

    void on_focus_change(bool focused) override {
        if (focus_handler) {
            invoke_callback(focus_handler, focused);
        }
    }

    std::optional<text_input_state> input_method_state() const override {
        if (!input_state_) {
            return std::nullopt;
        }

        const rect area = content_bounds();
        auto shown = *input_state_;
        shown.caret.x += area.x;
        shown.caret.y += area.y;
        return shown;
    }

    bool on_text_input(const text_input_event& event) override { return text_input && invoke_callback(text_input, event); }

private:
    class surface final : public child_surface {
    public:
        explicit surface(native_view_node& node) : child_surface(node), node_(node) {}

    protected:
        void attached(const native_handles& handles, native_view_size size) override {
            if (node_.attach) {
                invoke_callback(node_.attach, handles, size);
            }
        }

        void resized(native_view_size size) override {
            if (node_.resize) {
                invoke_callback(node_.resize, size);
            }
        }

        void detached() override {
            if (node_.detach) {
                invoke_callback(node_.detach);
            }
        }

        void failed(const std::string& message) override {
            if (node_.error) {
                invoke_callback(node_.error, message);
            }
        }

        void visibility_changed(bool visible) override {
            if (node_.visibility) {
                invoke_callback(node_.visibility, visible);
            }
        }

    private:
        native_view_node& node_;
    };

    mutable surface surface_{*this};
    cursor_shape shape_ = cursor_shape::arrow;
    std::optional<effect> cursor_binding_;
    std::optional<text_input_state> input_state_;
    std::optional<effect> input_binding_;
};

}

/**
    Shows a native rendering surface in a widget. Its surface covers other window content.
    Surface callbacks run on the UI thread. Synchronize access from rendering threads.
*/
export class native_view : public widget {
public:
    /** Receives the native handles and initial buffer size. */
    using attach_handler = std::function<void(const native_handles&, native_view_size)>;
    /** Receives the changed buffer dimensions or display scale. */
    using resize_handler = std::function<void(native_view_size)>;
    /** Receives a surface creation error. */
    using error_handler = std::function<void(const std::string&)>;
    /** Returns whether the embedded view used a mouse event. */
    using mouse_handler = std::function<bool(const mouse_event&)>;
    /** Returns whether the embedded view used a key event. */
    using key_handler = std::function<bool(const key_event&)>;
    /** Returns whether the embedded view used an input method event. */
    using text_input_handler = std::function<bool(const text_input_event&)>;

    /** Creates a widget that allocates its native surface when first shown. */
    native_view() : widget(std::make_shared<detail::native_view_node>()) {}

    /** Installs the callback that creates renderer resources from the native handles. */
    native_view on_attach(attach_handler handler) const {
        state().attach = std::move(handler);
        return *this;
    }

    /** Installs the callback for changes to buffer size or scale. */
    native_view on_resize(resize_handler handler) const {
        state().resize = std::move(handler);
        return *this;
    }

    /**
        The surface handles expire when this callback returns. Release dependent resources before
        return.
    */
    native_view on_detach(std::function<void()> handler) const {
        state().detach = std::move(handler);
        return *this;
    }

    /** Handles failure to create the underlying surface. */
    native_view on_error(error_handler handler) const {
        state().error = std::move(handler);
        return *this;
    }

    /** Passes mouse input to the embedded renderer. */
    native_view on_mouse(mouse_handler handler) const {
        state().mouse = std::move(handler);
        return *this;
    }

    /** Passes key input to the embedded renderer. */
    native_view on_key(key_handler handler) const {
        state().key = std::move(handler);
        return *this;
    }

    /** Reports when the view gains or loses keyboard focus. */
    native_view on_focus(std::function<void(bool)> handler) const {
        state().focus_handler = std::move(handler);
        return *this;
    }

    /**
        A hidden surface can retain buffers and stop frame callbacks. Detach calls on_detach instead.
        Stop render threads in both cases.
    */
    native_view on_visible(std::function<void(bool)> handler) const {
        state().visibility = std::move(handler);
        return *this;
    }

    /** Makes the view publish the supplied input method context. */
    native_view input_method(value_source<std::optional<text_input_state>> auto source) const {
        state().bind_input_method(as_value_factory<std::optional<text_input_state>>(std::move(source)));
        return *this;
    }

    /** Passes text input method events to the embedded view. */
    native_view on_text_input(text_input_handler handler) const {
        state().text_input = std::move(handler);
        return *this;
    }

    /** Sets the pointer shape over the native view. */
    native_view cursor(value_source<cursor_shape> auto shape) const {
        state().bind_cursor(as_value_factory<cursor_shape>(std::move(shape)));
        return *this;
    }

private:
    detail::native_view_node& state() const { return node_as<detail::native_view_node>(); }
};

namespace detail {

export void begin_child_surfaces(update_state& updates) {
    std::erase_if(updates.child_surfaces, [](const auto& owner) { return owner.expired(); });

    for (const auto& owner : updates.child_surfaces) {
        if (const auto alive = owner.lock()) {
            alive->begin_paint();
        }
    }
}

export void end_child_surfaces(update_state& updates) {
    for (const auto& owner : updates.child_surfaces) {
        if (const auto alive = owner.lock()) {
            alive->end_paint();
        }
    }
}

export void presented_child_surfaces(update_state& updates) {
    for (const auto& owner : updates.child_surfaces) {
        if (const auto alive = owner.lock()) {
            alive->presented();
        }
    }
}

export void release_child_surfaces(update_state& updates) {
    for (const auto& owner : std::exchange(updates.child_surfaces, {})) {
        if (const auto alive = owner.lock()) {
            alive->release_surface();
        }
    }
}

}

}
