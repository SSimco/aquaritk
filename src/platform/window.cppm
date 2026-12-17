module;

#include "unix/wayland/forward.h"
#include "unix/x11/forward.h"

export module aqr.platform:window;

import std;
import aqr.core;
import :input;
import :wait;

namespace aqr {

export class native_window;

/** Selects a native display backend or lets the library choose. */
export enum class display_backend_kind {
    automatic,
    wayland,
    x11,
    win32,
};

/** The current maximized, fullscreen, and decoration state of a native window. */
export struct window_state {
    bool maximized = false;
    bool fullscreen = false;
    bool server_decorated = false;

    bool operator==(const window_state&) const = default;
};

/** Window operations currently offered by the window manager or compositor. */
export struct window_actions {
    bool maximize = true;
    bool minimize = true;
    bool fullscreen = true;
    bool window_menu = true;

    bool operator==(const window_actions&) const = default;
};

/** A connected display and the geometry, scale, and mode reported by the backend. */
export struct monitor {
    /** A connector name, such as DP-1, identifies the monitor after reconnection. */
    std::string name;
    std::string description;
    std::string make;
    std::string model;
    /**
        In the desktop's coordinates: logical units on Wayland, and root window pixels on X11, where
        monitors of different scales share one pixel space. Empty where the backend can't report it.
    */
    std::optional<point> position;
    /** In logical units, as shown, after any rotation. */
    aqr::size size;
    /** The current mode in device pixels, as shown, after any rotation. */
    int pixel_width = 0;
    int pixel_height = 0;
    /** Device pixels per logical unit. */
    float scale = 1;
    /** In hertz, or zero when unknown. */
    float refresh_rate = 0;
    /** In millimeters as shown, or zero when unknown, as for projectors. */
    aqr::size physical_size;

    bool operator==(const monitor& other) const {
        const auto same_size = [](aqr::size left, aqr::size right) { return left.width == right.width && left.height == right.height; };
        const bool same_position = position.has_value() == other.position.has_value() &&
                                   (!position || (position->x == other.position->x && position->y == other.position->y));
        return name == other.name && description == other.description && make == other.make && model == other.model && same_position &&
               same_size(size, other.size) && pixel_width == other.pixel_width && pixel_height == other.pixel_height && scale == other.scale &&
               refresh_rate == other.refresh_rate && same_size(physical_size, other.physical_size);
    }
};

/** Identifies the edge or corner used for an interactive window resize. */
export enum class window_edge {
    top,
    bottom,
    left,
    right,
    top_left,
    top_right,
    bottom_left,
    bottom_right,
};

/** How a window joins or reopens a saved application session. */
export enum class session_reason {
    launch,
    recover,
    /** Restores a desktop session or an application that the system stopped to save resources. */
    restore,
};

/**
    Options and callbacks used when creating a native window.
    Session names require `app_id` and at most 1024 UTF-8 bytes. Empty or duplicate names disable placement restoration.
*/
export struct native_window_options {
    std::string title{};
    std::string app_id{};
    std::string session_name{};
    /** Only the first named window for each app_id opens the session. */
    aqr::session_reason session_reason = aqr::session_reason::launch;
    /** Keep tags untranslated so compositor rules can identify the window across locales. */
    std::string tag{};
    aqr::size size = {800, 600};
    /** The parent must already be visible. Destroy the child before the parent. */
    const native_window* parent = nullptr;
    /** Modal requests do not block parent input by themselves. */
    bool modal = false;
    bool decorations = true;
    /**
        Where the compositor supports it, the window follows an application drag at this pointer offset.
        The drag can start before the window opens or inside the window.
    */
    std::optional<point> follow_drag{};
    std::function<void(aqr::size)> on_resize{};
    std::function<void(float)> on_scale{};
    std::function<void()> on_close{};
    std::function<void(const mouse_event&)> on_mouse{};
    /** Each contact goes to the surface it began on. */
    std::function<void(const touch_event&)> on_touch{};
    /** Touchscreen pans arrive as touch events. */
    std::function<void(const pan_event&)> on_pan{};
    std::function<void(const pinch_event&)> on_pinch{};
    /**
        Enter and move return the answer at the position, or nothing to refuse. Drop follows an
        accepted move and path retrieval, without leave, and returns whether the window takes the drop.
    */
    std::function<std::optional<drop_answer>(const drop_event&)> on_drop{};
    std::function<void(const key_event&)> on_key{};
    std::function<void(bool)> on_focus{};
    std::function<void(const text_input_event&)> on_text_input{};
    std::function<void()> on_frame{};
    std::function<void(window_state)> on_state{};
    std::function<void(window_actions)> on_actions{};
    /** The names of the monitors that show part of the window, as they change. */
    std::function<void(std::vector<std::string>)> on_monitors{};
    /** On Windows, return true to claim the pan. Unclaimed pans scroll. */
    std::function<bool(const pan_event&)> on_pan_or_scroll{};
};

/**
    Below and above line the popup up with the anchor's start edge. End and start open it beside the
    anchor.
*/
export enum class popup_side {
    below,
    above,
    end,
    start,
};

/** Positions a popup relative to its parent and specifies which input and callbacks it receives. */
export struct native_popup_options {
    /** The anchor uses the parent's logical coordinates. */
    rect anchor;
    popup_side side = popup_side::below;
    layout_direction direction = layout_direction::left_to_right;
    /** Moves the popup from its position on the anchor. A flip doesn't mirror the offset. */
    point offset{};
    aqr::size size = {1, 1};
    /**
        Enables keyboard input. On Wayland, open in response to a recent button press, key press,
        or touch on the parent. A parent popup also needs a grab.
    */
    bool grab = false;
    /** Without pointer input or a grab, pointer events pass to the parent. */
    bool pointer = false;
    std::function<void(aqr::size)> on_resize{};
    std::function<void(float)> on_scale{};
    std::function<void()> on_close{};
    std::function<void()> on_frame{};
    /** Receives mouse events in popup-local logical coordinates when `pointer` or `grab` is enabled. */
    std::function<void(const mouse_event&)> on_mouse{};
    std::function<void(const touch_event&)> on_touch{};
    std::function<void(const pan_event&)> on_pan{};
    std::function<void(const pinch_event&)> on_pinch{};
    std::function<void(const key_event&)> on_key{};
    std::function<void(bool)> on_focus{};
    std::function<void(const text_input_event&)> on_text_input{};
    /** On Windows, return true to claim the pan. Unclaimed pans scroll. */
    std::function<bool(const pan_event&)> on_pan_or_scroll{};
};

/** Orders layer surfaces against each other and against windows, which sit between bottom and top. */
export enum class shell_layer {
    background,
    bottom,
    top,
    overlay,
};

/**
    A surface anchored to both edges of an axis stretches across it, and one anchored to neither is
    centered on it.
*/
export struct layer_anchors {
    bool top = false;
    bool bottom = false;
    bool left = false;
    bool right = false;

    bool operator==(const layer_anchors&) const = default;
};

/** Moves a layer surface away from the edges it's anchored to. Other margins have no effect. */
export struct layer_margins {
    float top = 0;
    float bottom = 0;
    float left = 0;
    float right = 0;

    bool operator==(const layer_margins&) const = default;
};

/** Controls whether a layer surface can take keyboard focus. */
export enum class layer_keyboard {
    /** The surface never takes keyboard focus. */
    none,
    /**
        The surface takes keyboard focus from everything else while it's shown on the top or
        overlay layer, as a lock screen or a launcher does.
    */
    exclusive,
    /**
        The surface takes keyboard focus when clicked, like a window. Compositors with version 3 or
        older of the protocol treat it as none.
    */
    on_demand,
};

/** Placement, keyboard access, and space reservation for a desktop layer surface. */
export struct layer_settings {
    shell_layer layer = shell_layer::top;
    layer_anchors anchors;
    layer_margins margins{};
    /**
        Reserves this space and the anchored edge's margin for windows and later layer surfaces to avoid.
        Zero keeps the surface outside other surfaces' reserved space. A negative value permits overlap with that space.
    */
    float exclusive_zone = 0;
    /**
        Reserves the surface's size and margin from its anchored edge, in place of exclusive_zone.
        It reserves nothing unless the surface is anchored to one edge, or to one edge and both of its
        neighbors.
    */
    bool auto_exclusive_zone = false;
    layer_keyboard keyboard = layer_keyboard::none;
    /** Pointer and touch input pass to whatever is below the surface. */
    bool click_through = false;

    bool operator==(const layer_settings&) const = default;
};

/** Initial settings and callbacks for a native layer surface. */
export struct native_layer_options {
    /**
        Names the surface's purpose to the compositor, such as "panel" or "notifications", which
        compositor rules can match. Keep it untranslated.
    */
    std::string layer_namespace;
    /** A connector name from monitors(). Empty or unknown names let the compositor choose. */
    std::string monitor{};
    layer_settings settings;
    aqr::size size = {1, 1};
    std::function<void(aqr::size)> on_resize{};
    std::function<void(float)> on_scale{};
    /** Runs when the compositor removes the surface, for example after monitor disconnection. */
    std::function<void()> on_close{};
    std::function<void(const mouse_event&)> on_mouse{};
    std::function<void(const touch_event&)> on_touch{};
    std::function<void(const pan_event&)> on_pan{};
    std::function<void(const pinch_event&)> on_pinch{};
    std::function<std::optional<drop_answer>(const drop_event&)> on_drop{};
    std::function<void(const key_event&)> on_key{};
    std::function<void(bool)> on_focus{};
    std::function<void(const text_input_event&)> on_text_input{};
    std::function<void()> on_frame{};
    std::function<void(std::vector<std::string>)> on_monitors{};
    /** On Windows, return true to claim the pan. Unclaimed pans scroll. */
    std::function<bool(const pan_event&)> on_pan_or_scroll{};
};

/** Backends translate this type to the names their platform uses for UTF-8 text. */
export constexpr std::string_view text_mime_type = "text/plain;charset=utf-8";

/** Offers data in one MIME type. The function supplies the bytes on demand on the UI thread. */
export struct clipboard_format {
    std::string mime_type;
    std::function<std::vector<std::byte>()> data;
};

/** The data, available actions, and optional icon for an application-initiated drag. */
export struct native_drag {
    /** Supplies the advertised formats. Each data callback runs when the drop target requests its bytes. */
    std::vector<clipboard_format> formats;
    drop_action actions = drop_action::copy;
    /** Icon width in source pixels, before applying `icon_scale`. */
    int icon_width = 0;
    int icon_height = 0;
    /** Premultiplied RGBA at `icon_scale` pixels per logical unit. An empty buffer omits the icon. */
    std::vector<std::uint8_t> icon_pixels{};
    float icon_scale = 1;
    /** The pointer's place in the icon, in logical units. */
    point hotspot{};
    std::function<void(drag_result)> on_finished;
};

/** Borrowed Wayland display and surface handles. */
export struct wayland_handles {
    wl_display* display = nullptr;
    wl_surface* surface = nullptr;
};

/** Contains an HINSTANCE and HWND as void* handles. */
export struct win32_handles {
    void* instance = nullptr;
    void* window = nullptr;
};

/** The window is an xcb_window_t. */
export struct x11_handles {
    xcb_connection_t* connection = nullptr;
    std::uint32_t window = 0;
};

/** Borrowed native handles whose alternatives identify the window system. */
export using native_handles = std::variant<wayland_handles, win32_handles, x11_handles>;

/** An item of the platform's text edit menu. */
export struct edit_menu_item {
    std::string label;
    bool enabled = true;
    std::function<void()> action;
};

namespace detail {

export class popup_backend;

export class child_surface_backend {
public:
    virtual ~child_surface_backend() = default;

    virtual native_handles handles() const = 0;
    virtual float scale() const = 0;
    virtual void place(rect bounds) = 0;
    virtual void hide() = 0;
    virtual void parent_presented() = 0;
};

export struct software_buffer {
    int width = 0;
    int height = 0;
    std::size_t stride = 0;
    std::span<std::uint8_t> pixels;
    bool bgra = true;
};

export class software_surface_backend {
public:
    virtual ~software_surface_backend() = default;
    virtual bool supports_alpha() const { return true; }
    // Some platforms defer buffer reuse until their presentation callback.
    virtual std::expected<std::optional<software_buffer>, std::string> acquire(int width, int height) = 0;
    virtual std::expected<void, std::string> submit() = 0;
    virtual void on_ready(std::function<void()> handler) = 0;
};

export class surface_backend {
public:
    virtual ~surface_backend() = default;

    virtual bool show_edit_menu(point, std::vector<edit_menu_item>) { return false; }

    virtual std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool) {
        return std::unexpected("This platform cannot present software pixels.");
    }
    virtual bool configured() const = 0;
    virtual aqr::size size() const = 0;
    virtual float scale() const = 0;
    virtual void set_buffer_scale(float scale) = 0;
    virtual void request_frame() = 0;
    virtual void set_cursor(cursor_shape shape) = 0;
    virtual native_handles handles() const = 0;
    virtual std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options options) = 0;
    virtual std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() = 0;
};

class popup_backend : public surface_backend {
public:
    virtual void reposition(rect anchor, point offset, aqr::size size) = 0;
    virtual void set_text_input(std::optional<text_input_state> state) = 0;
    virtual point position() const = 0;
};

class top_level_backend : public surface_backend {
public:
    virtual void set_clipboard(std::vector<clipboard_format> formats) = 0;
    virtual std::vector<std::string> clipboard_mime_types() const = 0;
    virtual void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) = 0;
    virtual bool start_drag(native_drag drag) = 0;
    virtual bool carries_windows() const { return false; }
    virtual void set_primary_selection_text(std::string text) = 0;
    virtual void request_primary_selection_text(std::function<void(std::string)> on_text) = 0;
    virtual void set_text_input(std::optional<text_input_state> state) = 0;
    virtual void activate() = 0;
    // The XDG desktop portal requires a backend-specific parent identifier.
    virtual std::string portal_identifier() const { return {}; }
    // Accessibility and input methods use desktop coordinates. X11 uses root window pixels.
    // Wayland provides no global window position, so it uses window coordinates.
    virtual rect to_desktop(rect logical) const { return logical; }
    virtual point from_desktop(point desktop) const { return desktop; }
};

class window_backend : public top_level_backend {
public:
    virtual void set_title(const std::string& title) = 0;
    virtual void set_size_limits(aqr::size min, aqr::size max) = 0;
    virtual bool resize(aqr::size size) = 0;
    virtual void set_decorations(bool decorations) = 0;
    virtual bool server_decorated() const = 0;
    virtual void set_maximized(bool maximized) = 0;
    virtual void set_fullscreen(bool fullscreen, const std::string& monitor) = 0;
    virtual void minimize() = 0;
    virtual window_state state() const = 0;
    virtual window_actions actions() const = 0;
    virtual void begin_move() = 0;
    virtual void begin_resize(window_edge edge) = 0;
    virtual void show_window_menu(point position) = 0;
    virtual void set_icon(int width, int height, std::span<const std::uint8_t> rgba) = 0;
};

class layer_surface_backend : public top_level_backend {
public:
    virtual void set_settings(const layer_settings& settings) = 0;
    virtual void request_size(aqr::size size) = 0;
};

struct window_token_state {
    top_level_backend* backend;
};

export struct window_token_access;

class display_backend {
public:
    virtual ~display_backend() = default;

    virtual void wait(std::optional<std::chrono::steady_clock::time_point> deadline, std::span<const wait_source> sources) = 0;
    virtual std::expected<void, std::string> dispatch() = 0;
    virtual void flush() = 0;
    virtual std::expected<std::unique_ptr<window_backend>, std::string> create_window(
        native_window_options options, const window_backend* parent
    ) = 0;
    virtual std::expected<std::unique_ptr<layer_surface_backend>, std::string> create_layer_surface(native_layer_options) {
        return std::unexpected("The display backend doesn't support layer surfaces");
    }
    virtual std::vector<monitor> monitors() const { return {}; }
    virtual void set_monitors_handler(std::function<void()>) {}
    virtual aqr::key_locks key_locks() const { return {}; }
    virtual void set_key_locks_handler(std::function<void()>) {}
    virtual void set_modal_loop_handler(std::function<void()>) {}
    virtual bool system_drag_active() const { return false; }
};

}

/**
    A non-owning reference to a native window. Use it only on the UI thread.
    Moving the window preserves its tokens, and destroying the window invalidates them.
*/
export class native_window_token {
public:
    /** Creates a token that refers to no window. */
    native_window_token() = default;

    /** Returns whether the referenced window is still alive. */
    bool valid() const { return !state_.expired(); }

    /** Returns the current platform handles if the window is still alive. */
    std::optional<native_handles> handles() const {
        if (const auto state = state_.lock()) {
            return state->backend->handles();
        }

        return std::nullopt;
    }

    /** Compares window identity, which tokens retain after the window is destroyed. */
    bool operator==(const native_window_token& other) const {
        return !state_.owner_before(other.state_) && !other.state_.owner_before(state_);
    }

private:
    friend class native_top_level;
    friend struct detail::window_token_access;

    explicit native_window_token(const std::shared_ptr<detail::window_token_state>& state) : state_(state) {}

    std::weak_ptr<detail::window_token_state> state_;
};

namespace detail {

export struct window_token_access {
    static top_level_backend* backend(const native_window_token& token) {
        const auto state = token.state_.lock();
        return state ? state->backend : nullptr;
    }
};

}

/** A connection to the window system. The connection stays open while a display copy or its windows exist. */
export class native_display {
public:
    /** Connects to the display using the configured backend selection. */
    static std::expected<native_display, std::string> connect(const std::string& name = {});
    /** Connects to the named display using an explicit backend, or tries available backends in automatic mode. */
    static std::expected<native_display, std::string> connect(const std::string& name, display_backend_kind backend);

    /** Returns the backend that opened this connection. */
    display_backend_kind backend() const { return kind_; }

    /**
        Waits for display activity, an additional source, or the deadline. Backends can wake earlier for work such as key repeat.
    */
    void wait(
        std::optional<std::chrono::steady_clock::time_point> deadline = {}, std::span<const wait_source> sources = {}
    ) const {
        backend_->wait(deadline, sources);
    }

    /**
        Processes pending platform events and runs their callbacks on the calling thread.
        Do not destroy a window from its own callback.
    */
    std::expected<void, std::string> dispatch() const { return backend_->dispatch(); }
    /** Flushes queued requests to the display server. */
    void flush() const { backend_->flush(); }

    /** Lists connected monitors. The list is empty where the backend cannot enumerate them. */
    std::vector<monitor> monitors() const { return backend_->monitors(); }

    /** Registers a handler called from `dispatch()` when a monitor is connected, disconnected, or changes. */
    void on_monitors_changed(std::function<void()> handler) const { backend_->set_monitors_handler(std::move(handler)); }

    /**
        All false where the backend can't report them. Wayland and Windows see changes only while one
        of the application's windows has keyboard focus.
    */
    aqr::key_locks key_locks() const { return backend_->key_locks(); }

    /**
        Called from dispatch() when a lock key toggles. On Linux, the change follows the lock key's
        own key event.
    */
    void on_key_locks_changed(std::function<void()> handler) const { backend_->set_key_locks_handler(std::move(handler)); }

    /**
        Windows dispatch() remains inside system move, resize, and menu loops. The handler runs after
        pending callbacks on resize and about once per frame. It permits layout and paint. It must
        not call wait() or dispatch(). Backends without system loops never call it.
    */
    void on_modal_loop(std::function<void()> handler) const { backend_->set_modal_loop_handler(std::move(handler)); }
    /** Returns whether the platform is currently running a system drag operation. */
    bool system_drag_active() const { return backend_->system_drag_active(); }

private:
    friend class native_window;
    friend class native_layer_surface;

    explicit native_display(std::shared_ptr<detail::display_backend> backend, display_backend_kind kind)
        : backend_(std::move(backend)), kind_(kind) {}

    std::shared_ptr<detail::display_backend> backend_;
    display_backend_kind kind_;
};

/** A platform surface that can receive rendered frames. Wait for `configured()` before the first presentation. */
export class native_surface {
public:
    /** Returns whether the platform has configured the surface for presentation. */
    bool configured() const { return backend_->configured(); }

    /** Returns the surface size in logical units. Multiply by `scale()` and round to obtain buffer pixels. */
    aqr::size size() const { return backend_->size(); }

    /** Scale uses device pixels per logical unit and can be fractional. */
    float scale() const { return backend_->scale(); }

    /** Applies the scale for subsequent presentation buffers where the backend supports it. */
    void set_buffer_scale(float scale) { backend_->set_buffer_scale(scale); }

    /**
        Hidden surfaces can defer callbacks. Wayland applies frame requests with the next presented
        buffer.
    */
    void request_frame() { backend_->request_frame(); }

    /** Sets the pointer shape shown over this surface. */
    void set_cursor(cursor_shape shape) { backend_->set_cursor(shape); }

    /** Asks the system to show its text editing menu at a logical surface position. Returns false if unavailable. */
    bool show_edit_menu(point position, std::vector<edit_menu_item> items) {
        return backend_->show_edit_menu(position, std::move(items));
    }

    std::expected<std::unique_ptr<detail::software_surface_backend>, std::string> create_software_surface(bool alpha) const {
        return backend_->create_software_surface(alpha);
    }

    /** Returns the platform handles borrowed from this surface. */
    native_handles handles() const { return backend_->handles(); }

protected:
    friend class native_popup;
    friend class native_child_surface;

    native_surface(native_surface&&) noexcept = default;
    native_surface& operator=(native_surface&&) noexcept = default;

    explicit native_surface(std::unique_ptr<detail::surface_backend> backend) : backend_(std::move(backend)) {}

    std::unique_ptr<detail::surface_backend> backend_;
};

export class native_popup;

/** A top-level surface that can participate in clipboard, drag-and-drop, and text input operations. */
export class native_top_level : public native_surface {
public:
    native_top_level(native_top_level&&) noexcept = default;

    native_top_level& operator=(native_top_level&& other) noexcept {
        if (this != &other) {
            token_.reset();
            backend_ = std::move(other.backend_);
            token_ = std::move(other.token_);
        }

        return *this;
    }

    /** Replaces the clipboard with the listed formats. Each format must provide a MIME type and a data callback. */
    void set_clipboard(std::vector<clipboard_format> formats) {
        for (const auto& format : formats) {
            detail::require(!format.mime_type.empty() && static_cast<bool>(format.data), "A clipboard format needs a MIME type and data");
        }

        top_level().set_clipboard(std::move(formats));
    }

    /** Replaces all clipboard formats with UTF-8 text. */
    void set_clipboard_text(std::string text) {
        const auto view = std::as_bytes(std::span(text));
        auto bytes = std::make_shared<const std::vector<std::byte>>(view.begin(), view.end());
        top_level().set_clipboard({{.mime_type = std::string(text_mime_type), .data = [bytes] { return *bytes; }}});
    }

    /** The types of the clipboard's content, in the order its owner offered them. */
    std::vector<std::string> clipboard_mime_types() const { return top_level().clipboard_mime_types(); }

    /** The callback can run immediately if the data is available. Otherwise, dispatch() calls it. */
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
        top_level().request_clipboard(mime_type, [on_data = std::move(on_data)](std::optional<std::vector<std::byte>> bytes) {
            detail::invoke_callback(on_data, std::move(bytes));
        });
    }

    /** Calls back with empty text when the clipboard holds no text. */
    void request_clipboard_text(std::function<void(std::string)> on_text) {
        top_level().request_clipboard(text_mime_type, [on_text = std::move(on_text)](std::optional<std::vector<std::byte>> bytes) {
            detail::invoke_callback(on_text, bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string());
        });
    }

    /** Returns whether the backend supports moving an application window with a drag. */
    bool carries_windows() const { return top_level().carries_windows(); }

    /**
        Call while a mouse button is held in this window, such as from a move after a press. Returns
        false, without calling on_finished, when the system can't start a drag.
    */
    bool start_drag(native_drag drag) {
        for (const auto& format : drag.formats) {
            detail::require(!format.mime_type.empty() && static_cast<bool>(format.data), "A dragged format needs a MIME type and data");
        }

        detail::require(!drag.formats.empty(), "A drag needs at least one format");
        detail::require(drag.actions != drop_action::none, "A drag needs at least one action");
        detail::require(drag.icon_scale > 0 && std::isfinite(drag.icon_scale), "A drag icon's scale must be finite and positive");
        detail::require(drag.icon_pixels.empty() || (drag.icon_width > 0 && drag.icon_height > 0 && drag.icon_pixels.size() == static_cast<std::size_t>(drag.icon_width) * static_cast<std::size_t>(drag.icon_height) * 4), "A drag icon needs 4 bytes for each pixel");
        return top_level().start_drag(std::move(drag));
    }

    /** Without primary selection support, writes do nothing and reads return empty text. */
    void set_primary_selection_text(std::string text) { top_level().set_primary_selection_text(std::move(text)); }
    /** Requests the primary selection text. The callback receives empty text if primary selection is unavailable. */
    void request_primary_selection_text(std::function<void(std::string)> on_text) {
        top_level().request_primary_selection_text([on_text = std::move(on_text)](std::string text) {
            detail::invoke_callback(on_text, std::move(text));
        });
    }

    /** Updates the input method context. Pass no state when there is no focused text input. */
    void set_text_input(std::optional<text_input_state> state) { top_level().set_text_input(std::move(state)); }

    /** Returns a non-owning token that follows this window across moves. */
    native_window_token token() const { return native_window_token{token_}; }

    /** Requests that the window system activate the surface. */
    void activate() { top_level().activate(); }

protected:
    explicit native_top_level(std::unique_ptr<detail::top_level_backend> backend)
        : native_surface(std::move(backend)), token_(std::make_shared<detail::window_token_state>(&top_level())) {}

    detail::top_level_backend& top_level() const { return static_cast<detail::top_level_backend&>(*backend_); }

private:
    std::shared_ptr<detail::window_token_state> token_;
};

/** A top-level window managed by the native window system. */
export class native_window : public native_top_level {
public:
    /** Opens a platform window. Returns a backend error if it cannot be created. */
    static std::expected<native_window, std::string> create(const native_display& display, native_window_options options) {
        detail::require(options.session_name.size() <= 1024 && detail::valid_utf8(options.session_name), "A session name must be UTF-8 of at most 1024 bytes");
        const auto* parent = options.parent ? &options.parent->window() : nullptr;
        auto backend = display.backend_->create_window(std::move(options), parent);

        if (!backend) {
            return std::unexpected(std::move(backend).error());
        }

        return native_window{*std::move(backend)};
    }

    /** Changes the title displayed by the window system. */
    void set_title(const std::string& title) { window().set_title(title); }

    /** Zero means no limit. Limits apply with the next presented buffer. */
    void set_size_limits(aqr::size min, aqr::size max) {
        detail::require(min.width >= 0 && min.height >= 0 && max.width >= 0 && max.height >= 0, "Size limits can't be negative");
        detail::require((max.width == 0 || min.width <= max.width) && (max.height == 0 || min.height <= max.height), "A window's minimum size can't exceed its maximum");
        window().set_size_limits(min, max);
    }

    /**
        Resize requires a configured window without maximized, fullscreen or tiled state. It applies
        with the next presented buffer.
    */
    bool resize(aqr::size size) {
        detail::require(std::isfinite(size.width) && std::isfinite(size.height) && size.width > 0 && size.height > 0, "A window's size must be finite and positive");
        return window().resize(size);
    }

    /** Requests whether the window system should draw decorations. */
    void set_decorations(bool decorations) { window().set_decorations(decorations); }

    /** False until the compositor answers, or if it cannot draw decorations. */
    bool server_decorated() const { return window().server_decorated(); }

    /** Requests maximization or restoration of the window. */
    void set_maximized(bool maximized) { window().set_maximized(maximized); }
    /** Backends that can't choose the monitor, or don't know its name, let the compositor choose. */
    void set_fullscreen(bool fullscreen, const std::string& monitor = {}) { window().set_fullscreen(fullscreen, monitor); }

    /** The compositor does not report when a minimized window becomes visible again. */
    void minimize() { window().minimize(); }

    /** Reports the window state last received from the backend. */
    window_state state() const { return window().state(); }
    /** Reports operations currently offered for this window. */
    window_actions actions() const { return window().actions(); }

    /** Starts an interactive move. Call during a button press event in this window. */
    void begin_move() { window().begin_move(); }
    /** Starts an interactive resize at the given edge. Call during a button press event in this window. */
    void begin_resize(window_edge edge) { window().begin_resize(edge); }

    /** Call during a button press event. Backends without a system menu ignore the request. */
    void show_window_menu(point position) { window().show_window_menu(position); }

    /** Pixels must use premultiplied RGBA. Empty pixels restore the app ID icon. */
    void set_icon(int width, int height, std::span<const std::uint8_t> rgba) {
        detail::require(rgba.empty() || (width > 0 && height > 0 && rgba.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4), "An icon needs 4 bytes for each pixel");
        window().set_icon(width, height, rgba);
    }

private:
    explicit native_window(std::unique_ptr<detail::window_backend> backend) : native_top_level(std::move(backend)) {}

    detail::window_backend& window() const { return static_cast<detail::window_backend&>(*backend_); }
};

/**
    On Wayland, create requires compositor support for wlr-layer-shell. GNOME does not support this protocol.
    On X11 and Windows, the library places a window above or below other windows.
    Space reservation depends on window manager or shell support.
*/
export class native_layer_surface : public native_top_level {
public:
    /** Creates a native layer surface, or returns an error if the backend cannot open one. */
    static std::expected<native_layer_surface, std::string> create(const native_display& display, native_layer_options options) {
        detail::require(std::isfinite(options.size.width) && std::isfinite(options.size.height) && options.size.width >= 0 && options.size.height >= 0, "A layer surface's size must be finite and not negative");
        auto backend = display.backend_->create_layer_surface(std::move(options));

        if (!backend) {
            return std::unexpected(std::move(backend).error());
        }

        return native_layer_surface{*std::move(backend)};
    }

    /** Updates the layer, placement, or input settings of the surface. */
    void set_settings(const layer_settings& settings) { layer().set_settings(settings); }

    /** The compositor confirms the size with a resize after the next presented buffer. */
    void request_size(aqr::size size) {
        detail::require(std::isfinite(size.width) && std::isfinite(size.height) && size.width >= 0 && size.height >= 0, "A layer surface's size must be finite and not negative");
        layer().request_size(size);
    }

private:
    explicit native_layer_surface(std::unique_ptr<detail::layer_surface_backend> backend) : native_top_level(std::move(backend)) {}

    detail::layer_surface_backend& layer() const { return static_cast<detail::layer_surface_backend&>(*backend_); }
};

/**
    A transient surface anchored to another native surface. On Wayland, the parent must have a
    buffer before the popup can be mapped. Destroy the popup before its parent.
*/
export class native_popup : public native_surface {
public:
    /** Creates a popup for the given parent surface or returns a backend error. */
    static std::expected<native_popup, std::string> create(const native_surface& parent, native_popup_options options) {
        auto backend = parent.backend_->create_popup(std::move(options));

        if (!backend) {
            return std::unexpected(std::move(backend).error());
        }

        return native_popup{*std::move(backend)};
    }

    /** Requests new popup geometry relative to the parent in logical units. */
    void reposition(rect anchor, aqr::size size, point offset = {}) { popup().reposition(anchor, offset, size); }

    /** Returns the popup position relative to its parent. */
    point position() const { return popup().position(); }

    /** Updates the input method context while the popup owns text input. */
    void set_text_input(std::optional<text_input_state> state) { popup().set_text_input(std::move(state)); }

private:
    explicit native_popup(std::unique_ptr<detail::popup_backend> backend) : native_surface(std::move(backend)) {}

    detail::popup_backend& popup() const { return static_cast<detail::popup_backend&>(*backend_); }
};

export class native_child_surface;

namespace detail {
export native_child_surface make_child_surface(std::unique_ptr<child_surface_backend> backend);
}

/**
    Frames support presentation from any thread. Destroy handle-dependent objects before the surface.
    Destroy the surface before its parent.
*/
export class native_child_surface {
public:
    /** Creates a child surface for an independent renderer inside the parent surface. */
    static std::expected<native_child_surface, std::string> create(const native_surface& parent) {
        auto backend = parent.backend_->create_child();

        if (!backend) {
            return std::unexpected(std::move(backend).error());
        }

        return native_child_surface{*std::move(backend)};
    }

    /** Borrows the native handles for creating renderer-specific resources. */
    native_handles handles() const { return backend_->handles(); }

    /** Without compositor scaling, scale is 1 and buffers must match the logical size. */
    float scale() const { return backend_->scale(); }

    /** On Wayland, placement and child frames wait for the parent's next buffer. */
    void place(rect bounds) { backend_->place(bounds); }

    /** Notifies the child that its parent has presented a buffer. */
    void parent_presented() { backend_->parent_presented(); }

    /** Hides the child surface until it is placed again. */
    void hide() { backend_->hide(); }

private:
    friend native_child_surface detail::make_child_surface(std::unique_ptr<detail::child_surface_backend> backend);

    explicit native_child_surface(std::unique_ptr<detail::child_surface_backend> backend) : backend_(std::move(backend)) {}

    std::unique_ptr<detail::child_surface_backend> backend_;
};

namespace detail {
export native_child_surface make_child_surface(std::unique_ptr<child_surface_backend> backend) {
    return native_child_surface{std::move(backend)};
}
}

}
