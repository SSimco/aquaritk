export module aqr.widgets:window;

import std;
import aqr.core;
import aqr.gfx;
import aqr.image;
import aqr.layout;
import aqr.platform;
import aqr.gui;
import :theme;
import :system_theme;
import aqr.i18n;
import :source;
import :widget;
import :title_bar;
import :when;

namespace aqr {

/** Appearance and padding for a window's content. */
export struct window_style {
    std::optional<color> background{};
    insets padding = {16, 16, 16, 16};
    float resize_border = 6;
};

namespace detail {

export struct window_access;

struct layer_options {
    std::function<shell_layer()> layer = [] { return shell_layer::top; };
    std::function<layer_anchors()> anchors = [] { return layer_anchors{}; };
    std::function<layer_margins()> margins = [] { return layer_margins{}; };
    std::function<float()> exclusive_zone = [] { return 0.0f; };
    bool auto_exclusive_zone = false;
    std::function<layer_keyboard()> keyboard = [] { return layer_keyboard::none; };
    std::function<bool()> click_through = [] { return false; };
    std::string layer_namespace;
    std::string monitor;
    std::function<void(const std::string&)> on_error;

    layer_settings current() const {
        return {
            .layer = layer(),
            .anchors = anchors(),
            .margins = margins(),
            .exclusive_zone = exclusive_zone(),
            .auto_exclusive_zone = auto_exclusive_zone,
            .keyboard = keyboard(),
            .click_through = click_through(),
        };
    }
};
}

/**
    Copies defer a close request for confirmation. The window ignores new requests until the last
    copy is destroyed.
*/
export class close_request {
public:
    /** Accepts the close request. The window can close when the last outstanding copy is released. */
    void accept() const {
        if (const auto closing = state_->closing.lock()) {
            *closing = true;
        }
    }

private:
    friend struct detail::window_access;

    struct state {
        std::weak_ptr<bool> closing;
    };

    explicit close_request(std::shared_ptr<state> shared) : state_(std::move(shared)) {}

    std::shared_ptr<state> state_;
};

/** Describes a top-level application window and its content. */
export class window {
public:
    /** Creates a window with the supplied content. */
    explicit window(element content) : state_(std::make_shared<state>(std::move(content))) { state_->build_root(); }

    /** Replaces the window's main content. */
    window content(element value) const {
        auto result = *this;
        result.state_->content = std::move(value);
        result.state_->build_root();
        result.state_->invalidate(true);
        return result;
    }

    /** Returns the main content supplied for the window. */
    const element& content() const { return state_->content; }

    /** Shows `bar`, such as an `aqr::menu_bar`, below the title bar. */
    window menu_bar(element bar) const {
        auto result = *this;
        result.state_->bar = std::move(bar);
        result.state_->build_root();
        result.state_->invalidate(true);
        return result;
    }

    /** Returns the installed menu bar, if any. */
    const std::optional<element>& menu_bar() const { return state_->bar; }

    /** Installs a custom title bar above the content and any menu bar. */
    window title_bar(element bar) const {
        auto result = *this;
        result.state_->title_bar = std::move(bar);
        result.state_->build_root();
        result.state_->invalidate(true);
        return result;
    }

    /** Returns the installed custom title bar, if any. */
    const std::optional<element>& title_bar() const { return state_->title_bar; }

    /** Returns the full window element tree, including its content and bars. */
    const element& root() const { return state_->root; }

    /** The title follows the source while the window is open. */
    window title(value_source<std::string> auto source) const {
        auto result = *this;
        state_->title = as_value_factory<std::string>(std::move(source));
        return result;
    }

    /** Returns the current window title. */
    std::string title() const { return state_->title(); }

    /** Requests an opening size in logical units. Bind `current_size()` to observe resizes. */
    window size(value_source<aqr::size> auto source) const {
        auto result = *this;
        state_->size = as_value_factory<aqr::size>(std::move(source));
        state_->size_set = true;
        return result;
    }
    /** Returns the requested size in logical units. */
    aqr::size size() const { return state_->size(); }

    /** Sets the minimum size allowed for the window. */
    window min_size(value_source<aqr::size> auto source) const {
        auto result = *this;
        state_->min_size = as_value_factory<aqr::size>(std::move(source));
        return result;
    }
    /** Returns the configured minimum size, if any. */
    std::optional<aqr::size> min_size() const { return state_->min_size ? std::optional(state_->min_size()) : std::nullopt; }

    /** Sets the maximum size allowed for the window. */
    window max_size(value_source<aqr::size> auto source) const {
        auto result = *this;
        state_->max_size = as_value_factory<aqr::size>(std::move(source));
        return result;
    }
    /** Returns the configured maximum size, if any. */
    std::optional<aqr::size> max_size() const { return state_->max_size ? std::optional(state_->max_size()) : std::nullopt; }

    /** Requests window manager decorations when the source is true. */
    window decorations(value_source<bool> auto source) const {
        auto result = *this;
        state_->decorations = as_value_factory<bool>(std::move(source));
        return result;
    }
    /** Returns whether window manager decorations are requested. */
    bool decorations() const { return state_->decorations(); }

    /** Includes the content minimum in the window size limits when enabled. A resizable window can grow to meet a higher minimum. */
    window fit_content(value_source<bool> auto source) const {
        auto result = *this;
        state_->fit_content = as_value_factory<bool>(std::move(source));
        return result;
    }
    /** Returns whether the window uses the content's minimum size when setting its size limits. */
    bool fit_content() const { return state_->fit_content(); }

    /** Controls whether the user can resize the window. */
    window resizable(value_source<bool> auto source) const {
        auto result = *this;
        state_->resizable = as_value_factory<bool>(std::move(source));
        return result;
    }
    /** Returns whether the window allows interactive resizing. */
    bool resizable() const { return state_->resizable(); }

    /** Binds the maximized state. The window reports native changes through the same signal. */
    window maximized(signal<bool> source) const {
        auto result = *this;
        state_->maximized = std::move(source);
        return result;
    }
    /** Returns the bound maximized state, if any. */
    const std::optional<signal<bool>>& maximized() const { return state_->maximized; }

    /** Binds the fullscreen state. The window reports native changes through the same signal. */
    window fullscreen(signal<bool> source) const {
        auto result = *this;
        state_->fullscreen = std::move(source);
        return result;
    }
    /** Returns the bound fullscreen state, if any. */
    const std::optional<signal<bool>>& fullscreen() const { return state_->fullscreen; }

    /**
        Selects the fullscreen monitor by name. A change moves a fullscreen window. Empty or unknown
        names leave the choice to the compositor.
    */
    window fullscreen_monitor(value_source<std::string> auto source) const {
        auto result = *this;
        state_->fullscreen_monitor = as_value_factory<std::string>(std::move(source));
        return result;
    }
    /** Returns the monitor name requested for fullscreen placement. */
    std::string fullscreen_monitor() const { return state_->fullscreen_monitor(); }

    /** Writes the currently permitted native window actions to `target`. */
    window actions(signal<window_actions> target) const {
        auto result = *this;
        state_->actions = std::move(target);
        return result;
    }
    /** Returns the signal to which permitted window actions are reported, if bound. */
    const std::optional<signal<window_actions>>& actions() const { return state_->actions; }

    /** Writes whether the window has native keyboard focus. */
    window focused(signal<bool> target) const {
        auto result = *this;
        state_->focused = std::move(target);
        return result;
    }
    /** Returns the signal to which focus changes are reported, if bound. */
    const std::optional<signal<bool>>& focused() const { return state_->focused; }

    /** Writes the current logical window size to `target`. */
    window current_size(signal<aqr::size> target) const {
        auto result = *this;
        state_->current_size = std::move(target);
        return result;
    }
    /** Returns the signal to which the current logical size is reported, if bound. */
    const std::optional<signal<aqr::size>>& current_size() const { return state_->current_size; }

    /** Writes the display scale in device pixels per logical unit. */
    window scale(signal<float> target) const {
        auto result = *this;
        state_->scale = std::move(target);
        return result;
    }
    /** Returns the signal to which the display scale is reported, if bound. */
    const std::optional<signal<float>>& scale() const { return state_->scale; }

    /** The names of the monitors that show part of the window, which the window writes. */
    window current_monitors(signal<std::vector<std::string>> target) const {
        auto result = *this;
        state_->current_monitors = std::move(target);
        return result;
    }
    /** Returns the signal to which monitor membership is reported, if bound. */
    const std::optional<signal<std::vector<std::string>>>& current_monitors() const { return state_->current_monitors; }

    /** Calls the handler when the user requests closure. Programmatic closure bypasses it. */
    window on_close_request(std::function<void(close_request)> handler) const {
        auto result = *this;
        state_->on_close_request = std::move(handler);
        return result;
    }
    /** Returns the handler for user close requests. */
    const std::function<void(close_request)>& on_close_request() const { return state_->on_close_request; }

    /** Calls the handler after the window closes. */
    window on_closed(std::function<void()> handler) const {
        auto result = *this;
        state_->on_closed = std::move(handler);
        return result;
    }
    /** Returns the handler that runs after the window closes. */
    const std::function<void()>& on_closed() const { return state_->on_closed; }

    /** Handles window pointer events before dispatching them to widgets. Return true to consume an event. */
    window on_mouse(std::function<bool(const mouse_event&)> handler) const {
        auto result = *this;
        state_->on_mouse = std::move(handler);
        return result;
    }
    /** Returns the window's mouse event handler. */
    const std::function<bool(const mouse_event&)>& on_mouse() const { return state_->on_mouse; }

    /** Handles window key events before dispatching them to widgets. Return true to consume an event. */
    window on_key(std::function<bool(const key_event&)> handler) const {
        auto result = *this;
        state_->on_key = std::move(handler);
        return result;
    }
    /** Returns the window's key event handler. */
    const std::function<bool(const key_event&)>& on_key() const { return state_->on_key; }

    /** Controls whether the window hides the pointer. */
    window hide_cursor(value_source<bool> auto source) const {
        auto result = *this;
        const auto state = state_;
        state->cursor_binding.reset();
        state->cursor_binding.emplace([state = state.get(), source = as_value_factory<bool>(std::move(source))] {
            const auto keep_alive = state->shared_from_this();
            const bool next = source();

            if (std::exchange(state->cursor_hidden, next) != next) {
                state->invalidate();
            }
        });
        return result;
    }
    /** Returns whether this window currently hides the cursor. */
    bool cursor_hidden() const { return state_->cursor_hidden; }

    /** Sets the application ID used for desktop integration. */
    window app_id(std::string value) const {
        auto result = *this;
        state_->app_id = std::move(value);
        return result;
    }
    /** Returns the application ID used by the desktop. */
    const std::string& app_id() const { return state_->app_id; }

    /**
        Session restoration needs an app_id and compositor support.
        Session names must be unique among open windows and contain at most 1024 UTF-8 bytes.
    */
    window session_name(std::string value) const {
        auto result = *this;
        state_->session_name = std::move(value);
        return result;
    }
    /** Returns the name used to restore this window's placement. */
    const std::string& session_name() const { return state_->session_name; }

    /**
        The first window with a session name sends the launch reason. Set the reason before that
        window opens.
    */
    window session_reason(aqr::session_reason value) const {
        auto result = *this;
        state_->session_reason = value;
        return result;
    }
    /** Returns the configured launch reason for the window's session. */
    aqr::session_reason session_reason() const { return state_->session_reason; }

    /** Sets an untranslated window tag for compositor rules. */
    window tag(std::string value) const {
        auto result = *this;
        state_->tag = std::move(value);
        return result;
    }
    /** Returns the untranslated tag used by compositor rules. */
    const std::string& tag() const { return state_->tag; }

    /** Supplies the window icon as an image source. */
    window icon(value_source<aqr::image> auto source) const {
        auto result = *this;
        state_->icon = as_value_factory<aqr::image>(std::move(source));
        return result;
    }
    /** Returns the window icon, or an empty image if no icon is supplied. */
    aqr::image icon() const { return state_->icon ? state_->icon() : aqr::image(); }

    /** Requests an alpha channel for transparent window content. */
    window transparent(bool value) const {
        auto result = *this;
        state_->transparent = value;
        return result;
    }
    /** Returns whether the window requests an alpha channel. */
    bool transparent() const { return state_->transparent; }

    /** Uses the supplied theme signal for the window and its contents. */
    window theme(signal<aqr::theme> source) const {
        auto result = *this;
        result.state_->theme_set = true;
        result.state_->use_theme(std::move(source));
        return result;
    }
    /** Uses a theme value or factory for the window. */
    window theme(value_source<aqr::theme> auto source) const {
        if constexpr (!value_factory<decltype(source), aqr::theme>) {
            return theme(signal<aqr::theme>(std::move(source)));
        } else {
            auto result = *this;
            const auto state = state_;
            state->theme_set = true;
            state->theme_binding.reset();
            state->theme = signal<aqr::theme>(default_theme());
            state->theme_binding.emplace([state = state.get(), source = as_value_factory<aqr::theme>(std::move(source))] {
                const auto keep_alive = state->shared_from_this();
                state->theme.set(source());
            });
            state->bind_style();
            state->invalidate();
            return result;
        }
    }
    /** Returns the signal that supplies the window's theme. */
    const signal<aqr::theme>& theme() const { return state_->theme; }

    /**
        Overrides individual messages in the window's built-in controls.
        Windows inherit overrides from the subtree where they are mounted.
    */
    window translation_overrides(value_source<aqr::translation_overrides> auto source) const {
        auto result = *this;
        const auto state = state_;
        state->wording_binding.reset();

        if constexpr (value_factory<decltype(source), aqr::translation_overrides>) {
            state->wording.emplace(aqr::translation_overrides{});
            state->wording_binding.emplace([state = state.get(), source = as_value_factory<aqr::translation_overrides>(std::move(source))] {
                const auto keep_alive = state->shared_from_this();
                state->wording->set(source());
            });
        } else {
            state->wording.emplace(aqr::translation_overrides(std::move(source)));
        }

        return result;
    }

    /** Replaces the style source and clears earlier `background()` and `padding()` overrides. */
    window style(value_source<window_style> auto source) const {
        auto result = *this;
        state_->background = {};
        state_->padding = {};
        state_->style_source = as_value_factory<window_style>(std::move(source));
        state_->bind_style();
        return result;
    }
    /** Returns the current window style. */
    const window_style& style() const { return state_->style; }

    /** Overrides the window background color. */
    window background(value_source<color> auto source) const {
        auto result = *this;
        state_->background = as_value_factory<color>(std::move(source));
        state_->bind_style();
        return result;
    }
    /** Sets the padding around the main window content. */
    window padding(value_source<insets> auto source) const {
        auto result = *this;
        state_->padding = as_value_factory<insets>(std::move(source));
        state_->bind_style();
        return result;
    }

private:
    friend struct detail::window_access;
    struct state;

    struct frame_node : detail::node {
        frame_node(std::vector<element> bars, element content, std::weak_ptr<const state> owner)
            : bars(std::move(bars)), content(std::move(content)), owner(std::move(owner)) {}

        std::vector<element> bars;
        element content;
        std::weak_ptr<const state> owner;

        insets content_padding() const {
            const auto shown = owner.lock();
            return shown ? shown->style.padding : insets{};
        }

        void inspect(diagnostics& into) const override {
            for (const element& bar : bars) {
                if (detail::element_access::participates_in_layout(bar)) {
                    into.kind("window").child(bar);
                }
            }

            into.child(content);
        }

        void mount(const detail::mount_context& context) override {
            auto local = context;

            const auto shown = owner.lock();
            const auto wording = shown ? shown->wording : std::nullopt;

            if (wording) {
                local.inherited = local.inherited.with(*wording);
            }

            node::mount(local);

            if (wording && (!wording_source || !wording_source->same_source(*wording))) {
                wording_source = wording;
                wording_watch.emplace([this, wording = *wording] {
                    std::ignore = wording();
                    invalidate_accessibility();
                });
            } else if (!wording) {
                wording_source.reset();
                wording_watch.reset();
            }

            const auto children_context = child_context();

            for (const element& bar : bars) {
                detail::element_access::mount(bar, children_context);
            }

            detail::element_access::mount(content, children_context);
        }

        std::optional<signal<aqr::translation_overrides>> wording_source;
        std::optional<effect> wording_watch;

        void unmount() override {
            wording_watch.reset();
            wording_source.reset();

            for (const element& bar : bars) {
                detail::element_access::unmount(bar);
            }

            detail::element_access::unmount(content);
            node::unmount();
        }

        void prepare() override {
            for (const element& bar : bars) {
                detail::element_access::prepare(bar);
            }

            detail::element_access::prepare(content);
        }

        void for_each_child(const std::function<void(const element&)>& visit) const override {
            for (const element& bar : bars) {
                visit(bar);
            }

            visit(content);
        }

        axis_constraints measure_width(float scale) override {
            const insets around = content_padding();
            std::vector<axis_constraints> widths;

            for (const element& bar : bars) {
                widths.push_back(bar.measure_width(scale));
            }

            widths.push_back(grown_by(content.measure_width(scale), around.start + around.end));
            return combine_across(widths);
        }

        axis_constraints measure_height(float width, float scale) override {
            const insets around = content_padding();
            const float inner = std::max(width - around.start - around.end, 0.0f);
            std::vector<axis_constraints> heights;

            for (const element& bar : bars) {
                heights.push_back(bar.measure_height(width, scale));
            }

            heights.push_back(grown_by(content.measure_height(inner, scale), around.top + around.bottom));
            return combine_along(heights, 0, main_alignment::stretch);
        }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            float y = bounds.y;

            for (const element& bar : bars) {
                const float height = std::min(bounded_preferred(bar.measure_height(bounds.width, layout_scale())), bounds.y + bounds.height - y);
                detail::element_access::arrange(bar, {bounds.x, y, bounds.width, height});
                y += height;
            }

            detail::element_access::arrange(content, shrunk_by({bounds.x, y, bounds.width, bounds.y + bounds.height - y}, content_padding(), layout_direction()));
        }

        void paint(canvas& target) const override {
            content.paint(target);

            for (const element& bar : bars | std::views::reverse) {
                bar.paint(target);
            }
        }

        std::shared_ptr<detail::node> hit_test(point position) override {
            for (const element& bar : bars) {
                if (auto target = bar.hit_test(position)) {
                    return target;
                }
            }

            return content.hit_test(position);
        }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            if (!contains(position)) {
                return false;
            }

            path.push_back(shared_from_this());

            for (const element& bar : bars) {
                if (bar.hit_path(position, path)) {
                    return true;
                }
            }

            content.hit_path(position, path);
            return true;
        }
    };

    struct state : std::enable_shared_from_this<state> {
        explicit state(element content) : content(std::move(content)) {}

        element content;
        std::optional<element> bar;
        std::optional<element> title_bar;
        element root;
        std::function<std::string()> title = [] { return std::string{}; };
        std::function<aqr::size()> size = [] { return aqr::size{800, 600}; };
        bool size_set = false;
        std::function<aqr::size()> min_size;
        std::function<aqr::size()> max_size;
        std::function<bool()> fit_content = [] { return true; };
        std::function<bool()> decorations = [] { return true; };
        std::function<bool()> resizable = [] { return true; };
        std::optional<signal<bool>> maximized;
        std::optional<signal<bool>> fullscreen;
        std::function<std::string()> fullscreen_monitor = [] { return std::string{}; };
        std::optional<signal<window_actions>> actions;
        std::optional<signal<bool>> focused;
        std::optional<signal<aqr::size>> current_size;
        std::optional<signal<float>> scale;
        std::optional<signal<std::vector<std::string>>> current_monitors;
        std::function<void(close_request)> on_close_request;
        std::function<void()> on_closed;
        std::function<bool(const mouse_event&)> on_mouse;
        std::function<bool(const key_event&)> on_key;
        bool cursor_hidden = false;
        std::optional<effect> cursor_binding;
        signal<bool> server_decorated = true;
        std::string app_id;
        std::string session_name;
        aqr::session_reason session_reason = aqr::session_reason::launch;
        std::string tag;
        std::function<aqr::image()> icon;
        bool transparent = false;
        signal<aqr::theme> theme = preferred_theme();
        std::optional<signal<aqr::translation_overrides>> wording;
        std::optional<effect> wording_binding;
        window_style style;
        std::function<window_style()> style_source = []() { return window_style{}; };
        std::function<color()> background;
        std::function<insets()> padding;
        std::optional<effect> theme_binding{std::in_place, [this] { theme.set(preferred_theme()); }};
        std::optional<effect> style_binding;
        bool theme_set = false;
        std::shared_ptr<detail::layer_options> layer;

        void use_theme(signal<aqr::theme> source) {
            theme_binding.reset();
            theme = std::move(source);
            bind_style();
            invalidate();
        }

        void build_root() {
            std::vector<element> bars;
            bars.push_back(title_bar ? *title_bar : client_title_bar());

            if (bar) {
                bars.push_back(*bar);
            }

            root = element(std::make_shared<frame_node>(std::move(bars), content, weak_from_this()));
        }

        // GNOME lacks xdg-decoration support.
        element client_title_bar() {
            const std::weak_ptr<state> self = weak_from_this();
            return aqr::when(
                [self] {
                    const auto shown = self.lock();
                    return shown && shown->decorations() && !shown->server_decorated();
                },
                [self] {
                    return aqr::title_bar([self] {
                        const auto shown = self.lock();
                        return shown ? shown->title() : std::string();
                    });
                }
            );
        }

        void invalidate(bool layout = false) {
            if (const auto updates = detail::element_access::updates(root)) {
                updates->needs_layout = updates->needs_layout || layout;
                updates->needs_paint = true;
            }
        }

        void apply_style() {
            const detail::theme_scope scope{read_only_signal<aqr::theme>(theme)};
            theme();
            auto next = style_source();

            if (background) {
                next.background = background();
            }

            if (padding) {
                next.padding = padding();
            }

            const bool layout = style.padding != next.padding;
            style = next;
            invalidate(layout);
        }

        void bind_style() {
            style_binding.reset();

            style_binding.emplace([this] {
                const auto keep_alive = shared_from_this();
                apply_style();
            });
        }
    };

    std::shared_ptr<state> state_;
};

}

namespace aqr::detail {

export struct window_access {
    static void inherit(const window& target, const signal<aqr::theme>& theme) {
        if (!target.state_->theme_set) {
            target.state_->use_theme(theme);
        }
    }

    static bool size_set(const window& target) { return target.state_->size_set; }

    static const std::shared_ptr<layer_options>& layer(const window& target) { return target.state_->layer; }
    static void set_layer(const window& target, std::shared_ptr<layer_options> options) { target.state_->layer = std::move(options); }

    static void follow_decorations(const window& target, bool server_decorated) { target.state_->server_decorated.set(server_decorated); }

    static close_request make_close_request(const std::shared_ptr<bool>& closing, std::weak_ptr<const void>& pending) {
        auto shared = std::make_shared<close_request::state>(closing);
        pending = shared;
        return close_request(std::move(shared));
    }
};

export struct window_request : node {
    window_request(signal<bool> open, std::function<window()> factory, bool modal)
        : open(std::move(open)), factory(std::move(factory)), modal(modal) {}

    signal<bool> open;
    std::function<window()> factory;
    bool modal = false;
    std::function<point()> follow_drag;
    bool layer = false;

    void inspect(diagnostics& into) const override {
        into.kind(layer ? "layer_surface_when" : (modal ? "dialog" : "window_when"));
    }

    void mount(const mount_context& context) override {
        node::mount(context);
        auto& requests = updates_->window_requests;
        std::erase_if(requests, [](const std::weak_ptr<node>& request) { return request.expired(); });

        if (std::ranges::none_of(requests, [this](const std::weak_ptr<node>& request) { return request.lock().get() == this; })) {
            requests.push_back(weak_from_this());
        }
    }

    bool participates_in_layout() const override { return false; }
    void paint(canvas&) const override {}
    std::shared_ptr<node> hit_test(point) override { return nullptr; }
    bool hit_path(point, std::vector<std::shared_ptr<node>>&) override { return false; }
};

export std::vector<std::shared_ptr<window_request>> open_windows(const element& root) {
    std::vector<std::shared_ptr<window_request>> found;
    const auto updates = element_access::updates(root);

    if (!updates) {
        return found;
    }

    std::erase_if(updates->window_requests, [](const std::weak_ptr<node>& request) { return request.expired(); });

    for (const auto& request : updates->window_requests) {
        auto shown = std::static_pointer_cast<window_request>(request.lock());

        if (shown->mounted_in(*updates) && untracked(shown->open)) {
            found.push_back(std::move(shown));
        }
    }

    return found;
}

}

namespace aqr {

/** Opens a window while its signal is true. Closing the window writes false. */
export class window_when : public element {
public:
    /** Connects an open signal to a factory that creates the window. */
    window_when(signal<bool> open, std::function<window()> factory)
        : element(std::make_shared<detail::window_request>(std::move(open), std::move(factory), false)) {
        detail::require(static_cast<bool>(node_as<detail::window_request>().factory), "window_when needs a factory");
    }

    /**
        Moves the window with an application drag that starts before the window opens or inside the window.
        An existing drag uses offset when the window opens. A drag inside the window uses the press position.
        Drop events reach the windows below, which can accept the panel or tab.
        On Wayland, requires xdg-toplevel-drag. Without backend support, the system places the window.
    */
    window_when follow_drag(value_source<point> auto offset) const {
        node_as<detail::window_request>().follow_drag = as_value_factory<point>(std::move(offset));
        return *this;
    }
};

/** Opens a modal dialog while its signal is true. Closing the dialog writes false. */
export class dialog : public element {
public:
    /** Connects an open signal to a factory that creates the modal window. */
    dialog(signal<bool> open, std::function<window()> factory)
        : element(std::make_shared<detail::window_request>(std::move(open), std::move(factory), true)) {
        detail::require(static_cast<bool>(node_as<detail::window_request>().factory), "dialog needs a factory");
    }
};

namespace detail {
struct layer_surface_access;
}

/**
    Shows content on a desktop shell layer, outside the window stack.
    Use it for panels, docks, notifications, on-screen displays, or lock screens.
    Open it with aqr::run or layer_surface_when. The surface size follows its content or size.
*/
export class layer_surface {
public:
    /** Creates a desktop layer surface description around the given content. */
    explicit layer_surface(element content) : window_(aqr::window(std::move(content)).decorations(false)) {
        detail::window_access::set_layer(window_, options_);
    }

    /** Defaults to shell_layer::top. */
    layer_surface layer(value_source<shell_layer> auto source) const {
        options_->layer = as_value_factory<shell_layer>(std::move(source));
        return *this;
    }

    /** Sets the edges that anchor the surface to its display. */
    layer_surface anchors(value_source<layer_anchors> auto source) const {
        options_->anchors = as_value_factory<layer_anchors>(std::move(source));
        return *this;
    }

    /** Sets the distances from anchored edges in logical units. */
    layer_surface margins(value_source<layer_margins> auto source) const {
        options_->margins = as_value_factory<layer_margins>(std::move(source));
        return *this;
    }

    /** Requests a fixed amount of screen space reserved from other surfaces. */
    layer_surface exclusive_zone(value_source<float> auto source) const {
        options_->auto_exclusive_zone = false;
        options_->exclusive_zone = as_value_factory<float>(std::move(source));
        return *this;
    }

    /** Reserves space from the anchored edge based on the surface's size and margin. */
    layer_surface auto_exclusive_zone() const {
        options_->auto_exclusive_zone = true;
        return *this;
    }

    /** Defaults to layer_keyboard::none. */
    layer_surface keyboard(value_source<layer_keyboard> auto source) const {
        options_->keyboard = as_value_factory<layer_keyboard>(std::move(source));
        return *this;
    }

    /** Makes the surface pass pointer and touch input through when enabled. */
    layer_surface click_through(value_source<bool> auto source) const {
        options_->click_through = as_value_factory<bool>(std::move(source));
        return *this;
    }

    /** Sets the untranslated purpose name that the compositor reads when opening the surface. */
    layer_surface layer_namespace(std::string value) const {
        options_->layer_namespace = std::move(value);
        return *this;
    }

    /** Selects the monitor by name when the surface opens. */
    layer_surface monitor(std::string value) const {
        options_->monitor = std::move(value);
        return *this;
    }

    /** Sets the requested surface size in logical units. */
    layer_surface size(value_source<aqr::size> auto source) const {
        std::ignore = window_.size(std::move(source));
        return *this;
    }

    /**
        Called with the reason when the surface can't open, after its `layer_surface_when` signal
        becomes false. Without a handler, the reason goes to standard error.
    */
    layer_surface on_error(std::function<void(const std::string&)> handler) const {
        options_->on_error = std::move(handler);
        return *this;
    }

    /** Replaces the element shown on the surface. */
    layer_surface content(element value) const {
        std::ignore = window_.content(std::move(value));
        return *this;
    }

    /** Uses an existing theme signal for the surface. */
    layer_surface theme(signal<aqr::theme> source) const {
        std::ignore = window_.theme(std::move(source));
        return *this;
    }
    /** Uses a theme value or factory for the layer surface. */
    layer_surface theme(value_source<aqr::theme> auto source) const {
        std::ignore = window_.theme(std::move(source));
        return *this;
    }

    /** Overrides individual messages in the surface's built-in controls. */
    layer_surface translation_overrides(value_source<aqr::translation_overrides> auto source) const {
        std::ignore = window_.translation_overrides(std::move(source));
        return *this;
    }

    /** Sets the surface style source. */
    layer_surface style(value_source<window_style> auto source) const {
        std::ignore = window_.style(std::move(source));
        return *this;
    }

    /** Overrides the background color of the layer surface. */
    layer_surface background(value_source<color> auto source) const {
        std::ignore = window_.background(std::move(source));
        return *this;
    }

    /** Sets the padding around the layer surface's content. */
    layer_surface padding(value_source<insets> auto source) const {
        std::ignore = window_.padding(std::move(source));
        return *this;
    }

    /** Gives the surface an alpha channel, for rounded corners and shadows. */
    layer_surface transparent(bool value) const {
        std::ignore = window_.transparent(value);
        return *this;
    }

    /** Controls whether the surface hides the pointer. */
    layer_surface hide_cursor(value_source<bool> auto source) const {
        std::ignore = window_.hide_cursor(std::move(source));
        return *this;
    }

    /** Writes whether the surface has native keyboard focus. */
    layer_surface focused(signal<bool> target) const {
        std::ignore = window_.focused(std::move(target));
        return *this;
    }

    /** Reports the surface's logical size to the signal. */
    layer_surface current_size(signal<aqr::size> target) const {
        std::ignore = window_.current_size(std::move(target));
        return *this;
    }

    /** Reports the surface's device pixels per logical unit to the signal. */
    layer_surface scale(signal<float> target) const {
        std::ignore = window_.scale(std::move(target));
        return *this;
    }

    /** Reports the names of the monitors showing the surface. */
    layer_surface current_monitors(signal<std::vector<std::string>> target) const {
        std::ignore = window_.current_monitors(std::move(target));
        return *this;
    }

    /** Called after the surface closes, including when the compositor removes it. */
    layer_surface on_closed(std::function<void()> handler) const {
        std::ignore = window_.on_closed(std::move(handler));
        return *this;
    }

    /** Handles mouse events before sending them to the surface's child widgets. */
    layer_surface on_mouse(std::function<bool(const mouse_event&)> handler) const {
        std::ignore = window_.on_mouse(std::move(handler));
        return *this;
    }

    /** Handles key events before sending them to the surface's child widgets. */
    layer_surface on_key(std::function<bool(const key_event&)> handler) const {
        std::ignore = window_.on_key(std::move(handler));
        return *this;
    }

    /** Returns the element shown in the layer surface. */
    const element& content() const { return window_.content(); }

private:
    friend struct detail::layer_surface_access;

    aqr::window window_;
    std::shared_ptr<detail::layer_options> options_ = std::make_shared<detail::layer_options>();
};

namespace detail {

struct layer_surface_access {
    static const aqr::window& window_of(const layer_surface& surface) { return surface.window_; }
};
}

/**
    Opens a layer surface while the signal is true, and writes false when the compositor removes
    it or it can't open.
*/
export class layer_surface_when : public element {
public:
    /** Connects an open signal to a factory that creates a layer surface. */
    layer_surface_when(signal<bool> open, std::function<layer_surface()> factory)
        : element(std::make_shared<detail::window_request>(std::move(open), window_factory(std::move(factory)), false)) {
        node_as<detail::window_request>().layer = true;
    }

private:
    static std::function<window()> window_factory(std::function<layer_surface()> factory) {
        detail::require(static_cast<bool>(factory), "layer_surface_when needs a factory");
        return [factory = std::move(factory)] { return detail::layer_surface_access::window_of(factory()); };
    }
};

/** Minimizes the window that is handling input. */
export void minimize_window() {
    if (const auto& services = detail::input_window(); services && services->minimize) {
        services->minimize();
    }
}

/** Toggles maximization of the window that is handling input. */
export void toggle_maximize_window() {
    if (const auto& services = detail::input_window(); services && services->toggle_maximized) {
        services->toggle_maximized();
    }
}

/** Requests programmatic closure of the window that is handling input. */
export void close_window() {
    if (const auto& services = detail::input_window(); services && services->close) {
        services->close();
    }
}

/** Makes its content act as a draggable region of the native window. */
export class window_drag : public element {
public:
    /** Makes the given child act as a window dragging region. */
    explicit window_drag(element content) : element(std::make_shared<state>(std::move(content))) {}

private:
    struct state : detail::node {
        explicit state(element content) : content(std::move(content)) {}

        element content;
        detail::window_drag_presses presses;

        void for_each_child(const std::function<void(const element&)>& visit) const override { visit(content); }

        void inspect(diagnostics& into) const override { into.kind("window_drag").child(content); }

        void mount(const detail::mount_context& context) override {
            node::mount(context);
            detail::element_access::mount(content, child_context());
        }

        void prepare() override { detail::element_access::prepare(content); }

        void unmount() override {
            detail::element_access::unmount(content);
            node::unmount();
        }

        bool participates_in_layout() const override { return detail::element_access::participates_in_layout(content); }

        std::optional<cross_alignment> self_alignment() const override { return detail::element_access::self_alignment(content); }
        int layout_order() const override { return detail::element_access::layout_order(content); }

        axis_constraints measure_width(float scale) override { return content.measure_width(scale); }

        axis_constraints measure_height(float width, float scale) override { return content.measure_height(width, scale); }

        void arrange(rect bounds) override {
            node::arrange(bounds);
            detail::element_access::arrange(content, content_bounds());
        }

        void paint(canvas& target) const override { content.paint(target); }

        std::shared_ptr<detail::node> hit_test(point position) override {
            if (auto target = content.hit_test(position)) {
                return target;
            }

            return contains(position) ? shared_from_this() : nullptr;
        }

        bool hit_path(point position, std::vector<std::shared_ptr<detail::node>>& path) override {
            const std::size_t start = path.size();
            path.push_back(shared_from_this());

            if (content.hit_path(position, path) || contains(position)) {
                return true;
            }

            path.resize(start);
            return false;
        }

        bool on_mouse(const mouse_event& event) override {
            return presses.press(event, updates_->services.get(), untracked(system_preferences().input).double_click_interval);
        }
    };
};

}
