export module aqr.widgets:web_engine;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import aqr.a11y;

namespace aqr {

/** A request to navigate a web page or frame. */
export struct web_navigation {
    std::string url;
    bool main_frame = true;
    /** Whether a click or another user action started it, rather than a script or a redirect. */
    bool user_initiated = false;
};

/** The kind of popup menu requested by a web page. */
export enum class web_menu_kind {
    /** A `<select>` element's options, anchored below the element. */
    options,
    /** A context menu, anchored at the pointer. */
    context,
};

/** One item in a web page's popup menu. */
export struct web_menu_item {
    std::string label{};
    bool enabled = true;
    bool separator = false;
    /** For options: whether the `<select>` element has this option chosen. */
    bool selected = false;
};

/**
    Requests carry a done function that the engine waits for. Call it once. A request dropped
    unanswered answers as if the user had cancelled it.
*/
export struct web_menu_request {
    web_menu_kind kind = web_menu_kind::context;
    std::vector<web_menu_item> items;
    /** In the page's logical coordinates. */
    rect anchor{};
    /** Takes the index of the chosen item, or nothing when the menu closes without a choice. */
    move_only_function<void(std::optional<std::size_t>)> done;
};

/** The kind of script dialog the page requests. */
export enum class web_dialog_kind {
    alert,
    confirm,
    prompt,
    /** Asks whether to leave a page with unsaved changes. */
    leave_page,
};

/** A script dialog request. Call `done` once to answer it. Dropping the request cancels it. */
export struct web_dialog_request {
    web_dialog_kind kind = web_dialog_kind::alert;
    std::string message;
    /** For prompts: the text the field starts with. */
    std::string text{};
    /**
        Takes the prompt's text, or an empty string for other kinds, when the user accepts, and
        nothing when they cancel.
    */
    move_only_function<void(std::optional<std::string>)> done;
};

/** A page's request to choose files or folders. Complete it with `done` or drop it to cancel. */
export struct web_file_request {
    bool multiple = false;
    bool folders = false;
    /** From the input element's accept attribute. */
    std::vector<std::string> mime_types{};
    /** Glob patterns, such as "*.png". */
    std::vector<std::string> patterns;
    /** Takes the chosen files, or none when the user cancels. */
    move_only_function<void(std::vector<std::filesystem::path>)> done;
};

/** The browser capability for which a page requests permission. */
export enum class web_permission {
    geolocation,
    notifications,
    camera,
    microphone,
    clipboard,
    other,
};

/** A page's permission request. Call `done` with the decision. Dropping it denies permission. */
export struct web_permission_request {
    web_permission kind = web_permission::other;
    /** The scheme, host and port of the page that asks. */
    std::string origin{};
    move_only_function<void(bool)> done;
};

/** A request to save a download. Complete it with a destination or cancel it. */
export struct web_download_request {
    std::string url;
    std::string suggested_name{};
    std::string mime_type{};
    /** Takes the path to save to, or nothing to cancel the download. */
    move_only_function<void(std::optional<std::filesystem::path>)> done;
};

/**
    What a page reports to the web view that shows it. The engine calls it on the UI thread, and
    may call it from within any web_page function.
*/
export class web_page_host {
public:
    /** Publishes a new frame backed by CPU pixels. */
    virtual void show_frame(shm_frame frame) = 0;
    /** Publishes a new frame backed by a DMA-BUF supported by the host. */
    virtual void show_frame(dmabuf_frame frame) = 0;
    /** Updates the pointer appearance over the web view. */
    virtual void set_cursor(cursor_shape shape) = 0;
    /** The caret is in the page's coordinates. Empty means the page takes no text input. */
    virtual void set_input_method(std::optional<text_input_state> state) = 0;
    /** Reports the page's current URL. */
    virtual void set_url(std::string url) = 0;
    /** Reports the page's current title. */
    virtual void set_title(std::string title) = 0;
    /** Reports loading status and progress from 0 to 1. */
    virtual void set_loading(bool loading, float progress) = 0;
    /** Reports whether the page has backward and forward history entries. */
    virtual void set_history(bool can_go_back, bool can_go_forward) = 0;
    /** A message the page's script sent to the application. */
    virtual void receive_message(std::string message) = 0;
    /** Returns false to cancel the navigation. */
    virtual bool allow_navigation(const web_navigation& navigation) = 0;
    /** Asks the web view to present a page menu. */
    virtual void show_menu(web_menu_request request) = 0;
    /** Asks the web view to present a script dialog. */
    virtual void show_dialog(web_dialog_request request) = 0;
    /** Asks the web view to choose files or folders for the page. */
    virtual void choose_files(web_file_request request) = 0;
    /** A link or script asks for a page in a new window, which the engine doesn't open itself. */
    virtual void open_window(web_navigation navigation) = 0;
    /** Asks the application to grant or deny a page permission. */
    virtual void request_permission(web_permission_request request) = 0;
    /** Asks the application for a destination for the page's download. */
    virtual void request_download(web_download_request request) = 0;
    /**
        The root of the page's accessible tree, which the engine serves, or nothing while it has
        none. Screen readers find it as the view's child.
    */
    virtual void set_accessible_tree(std::optional<a11y::embedded_tree> tree) = 0;
    /** The node bounds are in the page's logical coordinates. */
    virtual void set_accessibility_snapshot(std::optional<a11y::tree_update>) {}
    /** Reports a page error to the web view. */
    virtual void set_page_error(std::string) {}
    /** Moves keyboard focus out of the view. A true argument moves forward. */
    virtual void move_focus_out(bool) {}
    /** Copies text from the page to the system clipboard. */
    virtual void write_clipboard_text(std::string) {}
    /** Reads text for the page from the clipboard. The callback receives no value if unavailable. */
    virtual void read_clipboard_text(move_only_function<void(std::optional<std::string>)> done) { done(std::nullopt); }
    /**
        The DMA-BUF layouts and the GPU that the view's window draws with, so that the engine
        allocates frames to match. Both are empty when the window can't take DMA-BUFs, or until the
        view is in a window. Engines then send shm_frame pixels.
    */
    virtual std::vector<dmabuf_format> dmabuf_formats() const = 0;
    /** Identifies the GPU used by the host, if available, so the engine can allocate compatible buffers. */
    virtual std::optional<aqr::drm_nodes> drm_nodes() const = 0;

protected:
    ~web_page_host() = default;
};

/** A script result encoded as JSON, or an error message. */
export using script_result = std::expected<std::string, std::string>;

// GCC 16 fails in apply_identity_attributes when two importing modules each instantiate this callback type.
static_assert(sizeof(move_only_function<void(script_result)>) > 0);

/**
    One page of a web engine, which renders off-screen and takes input from the web view. Use it
    only on the UI thread.
*/
export class web_page {
public:
    virtual ~web_page() = default;

    /** Updates the page size in device pixels and its scale in device pixels per logical unit. */
    virtual void resize(int width, int height, float scale) = 0;
    /** A hidden page may stop rendering frames. */
    virtual void set_visible(bool visible) = 0;
    /** Reports whether the view gives the page keyboard focus. */
    virtual void set_focus(bool focused) = 0;

    /** Navigates to the URL. */
    virtual void load(std::string_view url) = 0;
    /** Loads an HTML document with an optional base URL for resolving relative references. */
    virtual void load_html(std::string_view html, std::string_view base_url) = 0;
    /** Reloads the current document. */
    virtual void reload() = 0;
    /** Stops the current navigation. */
    virtual void stop() = 0;
    /** Navigates to the previous history entry. */
    virtual void go_back() = 0;
    /** Navigates to the next history entry. */
    virtual void go_forward() = 0;

    /** Calls done with the result as JSON, or with an error message. */
    virtual void evaluate_script(std::string_view script, move_only_function<void(script_result)> done) = 0;
    /** Delivers a message to the page's script. */
    virtual void post_message(std::string_view message) = 0;

    /** Positions are in the page's logical coordinates. Return whether the page used the event. */
    virtual bool mouse(const mouse_event& event) = 0;
    /** Delivers a key event and returns whether the page used it. */
    virtual bool key(const key_event& event) = 0;
    /** Delivers an input method update and returns whether the page used it. */
    virtual bool text_input(const text_input_event& event) = 0;
    /** Performs an accessibility action against the page's accessible tree, if supported. */
    virtual bool accessibility_action(const a11y::action_request&) { return false; }
};

/** Makes pages for web views. Adapters for engines such as WPE WebKit or CEF implement it. */
export class web_engine {
public:
    virtual ~web_engine() = default;

    /** The host outlives the page. */
    virtual std::expected<std::unique_ptr<web_page>, std::string> create_page(web_page_host& host) = 0;
};

}
