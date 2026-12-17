export module aqr.controls:web_view;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import aqr.a11y;
import aqr.layout;
import aqr.widgets;
import :button;
import :menu;
import :text_input;

namespace aqr {

namespace detail {

struct web_view_link {
    signal<std::string> url{std::string{}};
    signal<std::string> title{std::string{}};
    signal<bool> loading{false};
    signal<float> progress{0.0f};
    signal<bool> can_go_back{false};
    signal<bool> can_go_forward{false};
    web_page* page = nullptr;
};

template <class T>
class web_reply {
public:
    web_reply(move_only_function<void(T)> done, T fallback) : done_(std::move(done)), fallback_(std::move(fallback)) {}
    web_reply(web_reply&& other) noexcept : done_(std::exchange(other.done_, nullptr)), fallback_(std::move(other.fallback_)) {}
    web_reply& operator=(web_reply&&) = delete;

    ~web_reply() { (*this)(std::move(fallback_)); }

    void operator()(T answer) noexcept {
        if (auto done = std::exchange(done_, nullptr)) {
            done(std::move(answer));
        }
    }

private:
    move_only_function<void(T)> done_;
    T fallback_;
};

template <class T>
void answer_once(move_only_function<void(T)>& done, T fallback) {
    done = web_reply<T>(std::move(done), std::move(fallback));
}

}

/**
    Navigates and reads the state of the web view it's attached to. Copies share the same state.
    Reads track changes in an effect. Actions do nothing while no web view shows a page.
*/
export class web_view_controller {
public:
    /** Creates a controller that can be attached to a view. */
    web_view_controller() : link_(std::make_shared<detail::web_view_link>()) {}

    /** Returns the current page URL. */
    std::string url() const { return link_->url(); }
    /** Returns the current page title. */
    std::string title() const { return link_->title(); }
    /** Returns whether the engine is loading the page. */
    bool loading() const { return link_->loading(); }
    /** Returns the current loading progress from 0 to 1. */
    float progress() const { return link_->progress(); }
    /** Returns whether the page can go to the preceding history entry. */
    bool can_go_back() const { return link_->can_go_back(); }
    /** Returns whether the page can go to the following history entry. */
    bool can_go_forward() const { return link_->can_go_forward(); }

    /** Navigates the current page to a URL. */
    void load(std::string_view url) const {
        if (auto* page = link_->page) {
            page->load(url);
        }
    }

    /** Loads standalone HTML with an optional base URL for relative resources. */
    void load_html(std::string_view html, std::string_view base_url = {}) const {
        if (auto* page = link_->page) {
            page->load_html(html, base_url);
        }
    }

    /** Reloads the current page. */
    void reload() const {
        if (auto* page = link_->page) {
            page->reload();
        }
    }

    /** Stops loading the current page. */
    void stop() const {
        if (auto* page = link_->page) {
            page->stop();
        }
    }

    /** Goes to the preceding history entry when available. */
    void back() const {
        if (auto* page = link_->page) {
            page->go_back();
        }
    }

    /** Goes to the following history entry when available. */
    void forward() const {
        if (auto* page = link_->page) {
            page->go_forward();
        }
    }

    /** Evaluates JavaScript and delivers the result to `done`. Without a page, `done` receives an immediate error. */
    void evaluate(std::string_view script, move_only_function<void(script_result)> done) const {
        if (auto* page = link_->page) {
            if (done) {
                done = [complete = std::move(done)](script_result result) mutable noexcept { complete(std::move(result)); };
            }

            page->evaluate_script(script, std::move(done));
        } else if (done) {
            detail::invoke_callback(done, std::unexpected(std::string("The web view shows no page.")));
        }
    }

    /** Sends a message from the application to the page. */
    void post(std::string_view message) const {
        if (auto* page = link_->page) {
            page->post_message(message);
        }
    }

private:
    friend class web_view;

    std::shared_ptr<detail::web_view_link> link_;
};

/**
    Shows a web page with the same clips, transforms, and stacking as other widgets.
    The page exists while the view is mounted.
*/
export class web_view : public widget {
public:
    /** Receives a message sent by the page. */
    using message_handler = std::function<void(const std::string&)>;
    /** Returns whether the application allows a navigation. */
    using navigation_handler = std::function<bool(const web_navigation&)>;
    /** Receives an error from the web view. */
    using error_handler = std::function<void(const std::string&)>;
    /** Handles a dialog request from the page. */
    using dialog_handler = std::function<void(web_dialog_request)>;
    /** Handles a request to choose files or folders. */
    using file_handler = std::function<void(web_file_request)>;
    /** Handles a request to open a new window. */
    using window_handler = std::function<void(const web_navigation&)>;
    /** Handles a request for a browser capability. */
    using permission_handler = std::function<void(web_permission_request)>;
    /** Handles a request to save a download. */
    using download_handler = std::function<void(web_download_request)>;

    /** Creates a web view that obtains its page from the supplied engine. */
    explicit web_view(std::shared_ptr<web_engine> engine) : widget(std::make_shared<state>()) {
        detail::require(static_cast<bool>(engine), "A web view needs an engine.");
        node_as<state>().engine = std::move(engine);
    }

    /** Loads each URL the source gives, including the first. */
    web_view source(value_source<std::string> auto url) const {
        node_as<state>().bind_source(as_value_factory<std::string>(std::move(url)));
        return *this;
    }

    /** One controller follows one view. Attaching it to another view moves it. */
    web_view controller(const web_view_controller& target) const {
        node_as<state>().link = target.link_;
        return *this;
    }

    /** Registers the function that receives messages sent by the page. */
    web_view on_message(message_handler handler) const {
        node_as<state>().message = std::move(handler);
        return *this;
    }

    /** The handler returns false to cancel a navigation. */
    web_view on_navigation(navigation_handler handler) const {
        node_as<state>().navigation = std::move(handler);
        return *this;
    }

    /** Reports an engine that can't make a page. */
    web_view on_error(error_handler handler) const {
        node_as<state>().error = std::move(handler);
        return *this;
    }

    /** Shows the page's alerts, confirmations and prompts, in place of the popup over the view. */
    web_view on_dialog(dialog_handler handler) const {
        node_as<state>().dialog = std::move(handler);
        return *this;
    }

    /** Chooses files for the page's file inputs, in place of the desktop's file dialog. */
    web_view on_file_request(file_handler handler) const {
        node_as<state>().files = std::move(handler);
        return *this;
    }

    /** Without a handler, requests for new windows do nothing. */
    web_view on_new_window(window_handler handler) const {
        node_as<state>().new_window = std::move(handler);
        return *this;
    }

    /** Without a handler, the view denies permissions. */
    web_view on_permission(permission_handler handler) const {
        node_as<state>().permission = std::move(handler);
        return *this;
    }

    /** Without a handler, the view cancels downloads. */
    web_view on_download(download_handler handler) const {
        node_as<state>().download = std::move(handler);
        return *this;
    }

private:
    struct state final : widget_node, web_page_host {
        std::shared_ptr<web_engine> engine;
        std::shared_ptr<detail::web_view_link> link = std::make_shared<detail::web_view_link>();
        std::function<std::string()> source;
        bool source_bound = false;
        message_handler message;
        navigation_handler navigation;
        error_handler error;
        dialog_handler dialog;
        file_handler files;
        window_handler new_window;
        permission_handler permission;
        download_handler download;
        std::optional<signal<bool>> popup_open;
        std::function<void()> popup_dismissed;
        std::optional<effect> popup_watch;
        std::optional<file_dialog> file_chooser;
        std::optional<a11y::embedded_tree> accessible_tree;
        std::optional<a11y::tree_update> accessibility_snapshot;
        std::unique_ptr<web_page> page;
        external_image frames;
        float frame_scale = 1;
        cursor_shape shape = cursor_shape::arrow;
        std::optional<text_input_state> input_state;
        mutable std::optional<std::tuple<int, int, float>> reported;

        class page_watch final : public paint_watch {
        public:
            explicit page_watch(state& node) : paint_watch(node), node_(node) {}

            void forget() { forget_shown(); }

        protected:
            void shown_changed(bool shown) override {
                if (node_.page) {
                    node_.page->set_visible(shown);
                }
            }

        private:
            state& node_;
        };

        mutable page_watch watch{*this};

        ~state() override { close_page(); }

        void inspect(diagnostics& into) const override {
            const auto url = untracked([&] { return link->url(); });
            into.kind("web_view").add("url", url, url);
        }

        void bind_source(std::function<std::string()> fn) {
            source = std::move(fn);

            if (!source_bound) {
                source_bound = true;
                add_effect([this] {
                    auto next = source();

                    if (page) {
                        page->load(next);
                    }
                });
            }
        }

        void on_mount() override {
            if (!page) {
                open_page();
            }
        }

        void on_unmount() override { close_page(); }

        void open_page() {
            auto created = engine->create_page(*this);

            if (!created) {
                if (error) {
                    detail::invoke_callback(error, created.error());
                }

                return;
            }

            page = *std::move(created);
            link->page = page.get();

            if (source) {
                page->load(untracked(source));
            }
        }

        void close_page() {
            close_popup();
            file_chooser.reset();

            if (link->page == page.get()) {
                link->page = nullptr;
            }

            const auto closed = std::exchange(page, nullptr);
            frames.clear();
            frame_scale = 1;
            reported.reset();
            watch.forget();
            input_state.reset();
            accessible_tree.reset();
            accessibility_snapshot.reset();
            shape = cursor_shape::arrow;
        }

        void paint(canvas& target) const override {
            const rect area = content_bounds();
            const float scale = target.scale();

            if (page && area.width > 0 && area.height > 0) {
                const std::tuple next{static_cast<int>(std::lround(area.width * scale)), static_cast<int>(std::lround(area.height * scale)), scale};

                if (next != reported) {
                    reported = next;
                    page->resize(std::get<0>(next), std::get<1>(next), scale);
                }
            }

            watch.painted(page && area.width > 0 && area.height > 0 && target.opacity() > 0);

            if (frames.empty() || !reported) {
                return;
            }

            target.push_clip(area);
            target.draw_external({area.x, area.y, static_cast<float>(frames.width()) / frame_scale, static_cast<float>(frames.height()) / frame_scale}, frames);
            target.pop_clip();
        }

        bool releases_anywhere() const override { return true; }

        bool on_mouse(const mouse_event& event) override {
            if (!page) {
                return false;
            }

            const rect area = content_bounds();
            auto local = event;
            local.position = {event.position.x - area.x, event.position.y - area.y};
            return page->mouse(local);
        }

        cursor_shape cursor() const override { return shape; }
        bool focusable() const override { return true; }
        bool on_key(const key_event& event) override { return page && page->key(event); }

        void on_focus_change(bool focused) override {
            if (page) {
                page->set_focus(focused);
            }
        }

        std::optional<text_input_state> input_method_state() const override {
            if (!input_state) {
                return std::nullopt;
            }

            const rect area = content_bounds();
            auto shown = *input_state;
            shown.caret.x += area.x;
            shown.caret.y += area.y;
            return shown;
        }

        bool on_text_input(const text_input_event& event) override { return page && page->text_input(event); }

        bool describe_accessibility(a11y::node& into) const override {
            into.role = a11y::role::group;
            into.name = untracked([&] { return link->title(); });
            into.focusable = true;
            into.embedded = accessible_tree;
            return true;
        }

        void add_accessibility_parts(a11y::node& into, std::vector<std::pair<a11y::node_id, a11y::node>>& parts) const override {
            if (accessibility_snapshot && accessibility_snapshot->root) {
                into.children.push_back(accessibility_snapshot->root);
                parts = accessibility_snapshot->nodes;
                const rect area = content_bounds();

                for (auto& [id, part] : parts) {
                    a11y::translate(part, {area.x, area.y});
                }
            }
        }

        std::optional<a11y::node_id> accessibility_focus() const override {
            return accessibility_snapshot ? accessibility_snapshot->focus : std::nullopt;
        }

        bool accessibility_action(const a11y::action_request& request) override {
            if (!page || !accessibility_snapshot ||
                !std::ranges::contains(accessibility_snapshot->nodes, request.target, [](const auto& part) { return part.first; })) {
                return false;
            }

            if (request.action == a11y::action::focus) {
                focus();
            }

            return page && page->accessibility_action(request);
        }

        std::vector<dmabuf_format> dmabuf_formats() const override { return widget_node::dmabuf_formats(); }

        std::optional<aqr::drm_nodes> drm_nodes() const override { return widget_node::drm_nodes(); }

        void show_frame(shm_frame frame) override {
            follow_scale(frame.width, frame.height);
            frames.update(std::move(frame));
            invalidate_paint();
        }

        void show_frame(dmabuf_frame frame) override {
            follow_scale(frame.width, frame.height);
            frames.update(std::move(frame));
            invalidate_paint();
        }

        void follow_scale(int width, int height) {
            if (reported && (frames.empty() || (std::get<0>(*reported) == width && std::get<1>(*reported) == height))) {
                frame_scale = std::get<2>(*reported);
            }
        }

        void set_cursor(cursor_shape next) override {
            if (std::exchange(shape, next) != next) {
                invalidate_paint();
            }
        }

        void set_input_method(std::optional<text_input_state> next) override {
            if (next != input_state) {
                input_state = std::move(next);
                invalidate_paint();
            }
        }

        void set_url(std::string url) override { link->url.set(std::move(url)); }

        void set_title(std::string title) override {
            link->title.set(std::move(title));
            invalidate_accessibility();
        }

        void set_loading(bool loading, float progress) override {
            link->loading.set(loading);
            link->progress.set(std::clamp(progress, 0.0f, 1.0f));
        }

        void set_history(bool can_go_back, bool can_go_forward) override {
            link->can_go_back.set(can_go_back);
            link->can_go_forward.set(can_go_forward);
        }

        void receive_message(std::string text) override {
            if (message) {
                detail::invoke_callback(message, text);
            }
        }

        bool allow_navigation(const web_navigation& next) override { return !navigation || detail::invoke_callback(navigation, next); }

        void open_popup(element content, rect anchor, std::function<void()> dismissed, signal<bool> open = signal<bool>(true)) {
            close_popup();
            open.set(true);
            popup_open = open;
            popup_dismissed = std::move(dismissed);
            set_popup({.open = open, .content = std::move(content), .side = popup_side::below, .placement = [anchor] { return popup_placement{.anchor = anchor}; }});
            popup_watch.emplace([this, open] {
                if (!open()) {
                    if (auto dismissed = std::exchange(popup_dismissed, nullptr)) {
                        dismissed();
                    }
                }
            });
        }

        void close_popup() {
            if (popup_open) {
                std::exchange(popup_open, std::nullopt)->set(false);
            }

            if (auto dismissed = std::exchange(popup_dismissed, nullptr)) {
                dismissed();
            }
        }

        void show_menu(web_menu_request request) override {
            detail::answer_once(request.done, std::optional<std::size_t>{});
            const auto reply = std::make_shared<move_only_function<void(std::optional<std::size_t>)>>(std::move(request.done));
            std::vector<element> items;

            for (const auto& [index, item] : std::views::enumerate(request.items)) {
                if (item.separator) {
                    items.push_back(menu_separator());
                } else {
                    items.push_back(menu_item(item.label).on_click([reply, chosen = static_cast<std::size_t>(index)] { (*reply)(chosen); }).disabled(!item.enabled));
                }
            }

            const rect area = content_bounds();
            const bool options = request.kind == web_menu_kind::options;
            const rect anchor{area.x + request.anchor.x, area.y + request.anchor.y, options ? request.anchor.width : 0, options ? request.anchor.height : 0};
            open_popup(aqr::menu(std::move(items)), anchor, [reply] { (*reply)(std::nullopt); });
        }

        void show_dialog(web_dialog_request request) override {
            detail::answer_once(request.done, std::optional<std::string>{});

            if (dialog) {
                detail::invoke_callback(dialog, std::move(request));
                return;
            }

            const auto reply = std::make_shared<move_only_function<void(std::optional<std::string>)>>(std::move(request.done));
            const signal<bool> open(true);
            const signal<std::string> text(request.text);
            const bool prompt = request.kind == web_dialog_kind::prompt;
            std::vector<element> parts{label(request.message)};

            if (prompt) {
                parts.push_back(text_input(binding<std::string>(text)));
            }

            const auto answer = [reply, open](std::optional<std::string> value) {
                (*reply)(std::move(value));
                open.set(false);
            };
            std::vector<element> buttons;

            if (request.kind != web_dialog_kind::alert) {
                buttons.push_back(button(request.kind == web_dialog_kind::leave_page ? "Stay" : "Cancel").on_click([answer] { answer(std::nullopt); }));
            }

            buttons.push_back(button(request.kind == web_dialog_kind::leave_page ? "Leave" : "OK").on_click([answer, text, prompt] { answer(prompt ? text() : std::string()); }));
            parts.push_back(row(std::move(buttons)).spacing(8));
            const rect area = content_bounds();
            open_popup(column(std::move(parts)).spacing(8).padding(insets::uniform(12)), {area.x + area.width / 2, area.y, 0, 0}, [reply] { (*reply)(std::nullopt); }, open);
        }

        void choose_files(web_file_request request) override {
            detail::answer_once(request.done, std::vector<std::filesystem::path>{});

            if (files) {
                detail::invoke_callback(files, std::move(request));
                return;
            }

            open_file_options options{.multiple = request.multiple};

            if (!request.patterns.empty() || !request.mime_types.empty()) {
                options.filters.push_back({.name = "Accepted files", .patterns = std::move(request.patterns), .mime_types = std::move(request.mime_types)});
            }

            auto reply = std::make_shared<move_only_function<void(std::vector<std::filesystem::path>)>>(std::move(request.done));
            file_chooser = detail::choose_file_paths(std::move(options), request.folders, [reply](std::vector<std::filesystem::path> paths) {
                (*reply)(std::move(paths));
            });
        }

        void set_accessible_tree(std::optional<a11y::embedded_tree> tree) override {
            if (tree != accessible_tree) {
                accessible_tree = std::move(tree);
                invalidate_accessibility();
            }
        }

        void set_accessibility_snapshot(std::optional<a11y::tree_update> next) override {
            accessibility_snapshot = std::move(next);
            invalidate_accessibility();
        }

        void set_page_error(std::string description) override {
            if (error) {
                detail::invoke_callback(error, description);
            }
        }

        void move_focus_out(bool backward) override {
            if (has_focus()) {
                move_focus(backward);
            }
        }

        void write_clipboard_text(std::string text) override { set_clipboard_text(std::move(text)); }

        void read_clipboard_text(move_only_function<void(std::optional<std::string>)> done) override {
            if (!mounted()) {
                detail::invoke_callback(done, std::nullopt);
                return;
            }

            auto reply = std::make_shared<move_only_function<void(std::optional<std::string>)>>(std::move(done));
            request_clipboard_text([reply](std::string text) { (*reply)(std::move(text)); });
        }

        void open_window(web_navigation next) override {
            if (new_window) {
                detail::invoke_callback(new_window, next);
            }
        }

        void request_permission(web_permission_request request) override {
            detail::answer_once(request.done, false);

            if (permission) {
                detail::invoke_callback(permission, std::move(request));
            }
        }

        void request_download(web_download_request request) override {
            detail::answer_once(request.done, std::optional<std::filesystem::path>{});

            if (download) {
                detail::invoke_callback(download, std::move(request));
            }
        }
    };
};

}
