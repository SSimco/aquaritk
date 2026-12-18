module;

#include <xcb/xcb.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

module aqr.platform:x11;

import std;
import aqr.core;
import :input;
import :wait;
import :window;
import :file_dialog;
import :settings;
import :desktop;

namespace aqr::detail {

enum class x11_atom : std::uint8_t {
    wm_protocols,
    wm_delete_window,
    wm_state,
    wm_change_state,
    wm_window_role,
    wm_client_leader,
    net_wm_ping,
    net_wm_pid,
    net_wm_name,
    net_wm_icon_name,
    net_wm_icon,
    net_wm_state,
    net_wm_state_maximized_vert,
    net_wm_state_maximized_horz,
    net_wm_state_fullscreen,
    net_wm_state_hidden,
    net_wm_state_modal,
    net_wm_state_skip_taskbar,
    net_wm_state_skip_pager,
    net_wm_state_sticky,
    net_wm_state_above,
    net_wm_state_below,
    net_wm_allowed_actions,
    net_wm_action_maximize_horz,
    net_wm_action_maximize_vert,
    net_wm_action_minimize,
    net_wm_action_fullscreen,
    net_wm_window_type,
    net_wm_window_type_normal,
    net_wm_window_type_dialog,
    net_wm_window_type_popup_menu,
    net_wm_window_type_tooltip,
    net_wm_window_type_dnd,
    net_wm_window_type_dock,
    net_wm_window_type_desktop,
    net_wm_user_time,
    net_wm_strut,
    net_wm_strut_partial,
    net_wm_desktop,
    net_wm_moveresize,
    net_moveresize_window,
    net_wm_fullscreen_monitors,
    net_active_window,
    net_supported,
    net_supporting_wm_check,
    net_frame_extents,
    net_request_frame_extents,
    net_workarea,
    gtk_show_window_menu,
    motif_wm_hints,
    utf8_string,
    text,
    targets,
    multiple,
    timestamp,
    incr,
    atom_pair,
    clipboard,
    clipboard_manager,
    save_targets,
    null,
    xdnd_aware,
    xdnd_proxy,
    xdnd_enter,
    xdnd_position,
    xdnd_status,
    xdnd_leave,
    xdnd_drop,
    xdnd_finished,
    xdnd_selection,
    xdnd_type_list,
    xdnd_action_copy,
    xdnd_action_move,
    xdnd_action_link,
    xdnd_action_ask,
    xdnd_action_private,
    xdnd_action_list,
    text_plain_utf8,
    text_plain,
    text_uri_list,
    portal_files,
    edid,
    aqr_timestamp,
    xim_servers,
    xsettings_settings,
    count,
};

inline constexpr std::array<std::string_view, static_cast<std::size_t>(x11_atom::count)> x11_atom_names = {
    "WM_PROTOCOLS",
    "WM_DELETE_WINDOW",
    "WM_STATE",
    "WM_CHANGE_STATE",
    "WM_WINDOW_ROLE",
    "WM_CLIENT_LEADER",
    "_NET_WM_PING",
    "_NET_WM_PID",
    "_NET_WM_NAME",
    "_NET_WM_ICON_NAME",
    "_NET_WM_ICON",
    "_NET_WM_STATE",
    "_NET_WM_STATE_MAXIMIZED_VERT",
    "_NET_WM_STATE_MAXIMIZED_HORZ",
    "_NET_WM_STATE_FULLSCREEN",
    "_NET_WM_STATE_HIDDEN",
    "_NET_WM_STATE_MODAL",
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
    "_NET_WM_STATE_STICKY",
    "_NET_WM_STATE_ABOVE",
    "_NET_WM_STATE_BELOW",
    "_NET_WM_ALLOWED_ACTIONS",
    "_NET_WM_ACTION_MAXIMIZE_HORZ",
    "_NET_WM_ACTION_MAXIMIZE_VERT",
    "_NET_WM_ACTION_MINIMIZE",
    "_NET_WM_ACTION_FULLSCREEN",
    "_NET_WM_WINDOW_TYPE",
    "_NET_WM_WINDOW_TYPE_NORMAL",
    "_NET_WM_WINDOW_TYPE_DIALOG",
    "_NET_WM_WINDOW_TYPE_POPUP_MENU",
    "_NET_WM_WINDOW_TYPE_TOOLTIP",
    "_NET_WM_WINDOW_TYPE_DND",
    "_NET_WM_WINDOW_TYPE_DOCK",
    "_NET_WM_WINDOW_TYPE_DESKTOP",
    "_NET_WM_USER_TIME",
    "_NET_WM_STRUT",
    "_NET_WM_STRUT_PARTIAL",
    "_NET_WM_DESKTOP",
    "_NET_WM_MOVERESIZE",
    "_NET_MOVERESIZE_WINDOW",
    "_NET_WM_FULLSCREEN_MONITORS",
    "_NET_ACTIVE_WINDOW",
    "_NET_SUPPORTED",
    "_NET_SUPPORTING_WM_CHECK",
    "_NET_FRAME_EXTENTS",
    "_NET_REQUEST_FRAME_EXTENTS",
    "_NET_WORKAREA",
    "_GTK_SHOW_WINDOW_MENU",
    "_MOTIF_WM_HINTS",
    "UTF8_STRING",
    "TEXT",
    "TARGETS",
    "MULTIPLE",
    "TIMESTAMP",
    "INCR",
    "ATOM_PAIR",
    "CLIPBOARD",
    "CLIPBOARD_MANAGER",
    "SAVE_TARGETS",
    "NULL",
    "XdndAware",
    "XdndProxy",
    "XdndEnter",
    "XdndPosition",
    "XdndStatus",
    "XdndLeave",
    "XdndDrop",
    "XdndFinished",
    "XdndSelection",
    "XdndTypeList",
    "XdndActionCopy",
    "XdndActionMove",
    "XdndActionLink",
    "XdndActionAsk",
    "XdndActionPrivate",
    "XdndActionList",
    "text/plain;charset=utf-8",
    "text/plain",
    "text/uri-list",
    "application/vnd.portal.filetransfer",
    "EDID",
    "_AQR_TIMESTAMP",
    "XIM_SERVERS",
    "_XSETTINGS_SETTINGS",
};

class x11_preference_reader {
public:
    static std::unique_ptr<x11_preference_reader> connect();

    x11_preference_reader() = default;
    x11_preference_reader(const x11_preference_reader&) = delete;
    x11_preference_reader& operator=(const x11_preference_reader&) = delete;
    ~x11_preference_reader();

    wait_source source() const;
    bool dispatch();
    const desktop_preferences& current() const { return current_; }

private:
    void find_owner();
    void read();

    xcb_connection_t* connection_ = nullptr;
    xcb_window_t root_ = 0;
    xcb_atom_t selection_ = 0;
    xcb_atom_t property_ = 0;
    xcb_atom_t manager_ = 0;
    xcb_window_t owner_ = 0;
    desktop_preferences current_;
};

// Core pointer grabs deliver these events even when XInput 2 is enabled.
inline constexpr std::uint32_t x11_core_pointer_events = XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
                                                         XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW;

class x11_display;
class x11_surface;
class x11_window;
class x11_layer_surface;
class x11_popup;
class x11_software_surface;

using x11_reply_handler = std::function<void(void* reply, xcb_generic_error_t* error)>;

struct x11_extension {
    bool present = false;
    std::uint8_t opcode = 0;
    std::uint8_t first_event = 0;
};

struct x11_monitor {
    aqr::monitor info;
    // X11 monitor positions use root window pixels.
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool primary = false;
    // _NET_WM_FULLSCREEN_MONITORS takes Xinerama screen indices.
    std::optional<std::uint32_t> xinerama;
};

struct x11_placement_store {
    std::filesystem::path file;
    window_placements placements;
    std::unordered_set<std::string> live;
    std::optional<std::chrono::steady_clock::time_point> save_at;
};

struct x11_owned_selection {
    xcb_timestamp_t time = 0;
    std::vector<clipboard_format> formats;
};

struct x11_outgoing_transfer {
    xcb_window_t requestor = 0;
    xcb_atom_t property = 0;
    xcb_atom_t type = 0;
    std::vector<std::byte> data;
    std::size_t sent = 0;
    bool finished = false;
    std::chrono::steady_clock::time_point deadline;
};

struct x11_incoming_transfer {
    xcb_atom_t selection = 0;
    xcb_atom_t target = 0;
    xcb_atom_t property = 0;
    xcb_atom_t type = 0;
    bool incremental = false;
    std::vector<std::byte> data{};
    std::chrono::steady_clock::time_point deadline;
    std::function<void(std::optional<std::vector<std::byte>>, xcb_atom_t)> on_done;
};

struct x11_drop {
    xcb_window_t source = 0;
    std::uint32_t version = 0;
    xcb_window_t target = 0;
    std::vector<xcb_atom_t> types;
    std::vector<std::string> mime_types;
    std::vector<std::filesystem::path> paths;
    drop_action source_actions = drop_action::none;
    drop_action proposed = drop_action::none;
    drop_action action = drop_action::none;
    point position;
    xcb_timestamp_t time = 0;
    std::chrono::steady_clock::time_point listing_deadline;
    std::size_t pending_requests = 0;
    bool types_known = false;
    bool positioned = false;
    bool files = false;
    bool listing = false;
    bool listed = false;
    bool accepted = false;
    bool dropped = false;
    bool delivering = false;
    bool taken = false;
};

struct x11_stacked_window {
    xcb_window_t window = 0;
    rect bounds;
    bool viewable = false;
};

struct x11_drag_target {
    xcb_window_t window = 0;
    // XDND sends messages to a named proxy on the target's behalf.
    xcb_window_t proxy = 0;
    std::uint32_t version = 0;
};

struct x11_drag_source {
    xcb_window_t origin = 0;
    std::vector<clipboard_format> formats;
    drop_action actions = drop_action::copy;
    std::function<void(drag_result)> on_finished;
    xcb_window_t icon = 0;
    point hotspot;
    xcb_window_t carried = 0;
    // A reparenting window manager places the carried window inside its own root child.
    xcb_window_t carried_frame = 0;
    point carried_offset;
    std::vector<x11_stacked_window> stack;
    std::unordered_map<xcb_window_t, std::optional<x11_drag_target>> targets;
    std::uint64_t lookups = 0;
    xcb_window_t over = 0;
    std::optional<x11_drag_target> target;
    int root_x = 0;
    int root_y = 0;
    xcb_timestamp_t time = 0;
    key_modifiers modifiers;
    bool waiting_status = false;
    bool position_pending = false;
    // XDND requires a status reply before sending a drop.
    bool release_pending = false;
    bool accepted = false;
    xcb_atom_t action = 0;
    bool dropped = false;
    std::optional<std::chrono::steady_clock::time_point> finish_deadline;
};

class x11_input_method {
public:
    virtual ~x11_input_method() = default;

    virtual std::string_view name() const = 0;
    virtual std::optional<wait_source> source() const { return std::nullopt; }
    virtual std::optional<std::chrono::steady_clock::time_point> deadline() const { return std::nullopt; }
    virtual void dispatch() {}
    virtual bool filter_event(xcb_generic_event_t*) { return false; }
    virtual bool handles_password() const { return true; }
    // XIM can return an unused key as a new X event instead of answering the original request.
    virtual bool answers_keys() const { return true; }
    virtual bool process_key(const xcb_key_press_event_t& event, std::uint64_t serial) = 0;
    virtual void focus(xcb_window_t window, bool focused) = 0;
    virtual void update(const std::optional<text_input_state>& state, rect caret, bool reset) = 0;
};

std::unique_ptr<x11_input_method> create_input_method(x11_display& display);

class x11_layout final : public keyboard_layout {
public:
    const x11_display* display = nullptr;

    std::string label(physical_key value) const override;
};

class x11_display final : public display_backend, public std::enable_shared_from_this<x11_display> {
public:
    xcb_connection_t* connection = nullptr;
    int screen_number = 0;
    xcb_screen_t* screen = nullptr;
    xcb_window_t root = 0;
    std::array<xcb_atom_t, static_cast<std::size_t>(x11_atom::count)> atoms{};
    std::string display_name;

    x11_extension xkb;
    x11_extension xinput;
    x11_extension randr;
    x11_extension xfixes;
    x11_extension shape;
    x11_extension shm;
    x11_extension present;
    std::uint16_t xinput_minor = 0;
    bool shm_fd = false;
    std::uint32_t maximum_request_bytes = 0;

    xcb_visualid_t argb_visual = 0;
    xcb_colormap_t argb_colormap = 0;
    xcb_atom_t compositing_selection = 0;
    bool composited = false;

    std::vector<xcb_atom_t> supported;
    xcb_window_t wm_check = 0;
    xcb_window_t helper = 0;
    xcb_timestamp_t last_time = 0;
    xcb_timestamp_t user_time = 0;

    struct pending_reply {
        unsigned int sequence = 0;
        x11_reply_handler handler;
        bool ready = false;
        void* reply = nullptr;
        xcb_generic_error_t* error = nullptr;
    };
    std::deque<pending_reply> replies;
    std::deque<xcb_generic_event_t*> queued;
    bool barrier_needed = false;

    std::unordered_map<xcb_window_t, x11_surface*> surfaces;
    std::vector<x11_popup*> grabs;
    x11_surface* focused_window = nullptr;
    x11_surface* keyboard_target = nullptr;
    x11_surface* pointer_target = nullptr;
    point pointer_position;
    int pointer_root_x = 0;
    int pointer_root_y = 0;
    int held_buttons = 0;
    xcb_timestamp_t press_time = 0;
    std::uint16_t pointer_device = 0;
    std::uint16_t keyboard_device_xi = 0;

    struct scroll_axis {
        std::uint16_t number = 0;
        bool horizontal = false;
        double increment = 1;
        std::optional<double> last;
    };
    std::unordered_map<std::uint16_t, std::vector<scroll_axis>> scroll_axes;

    struct touch_contact {
        xcb_window_t window = 0;
        point position;
    };
    std::unordered_map<std::uint32_t, touch_contact> contacts;
    xcb_window_t swipe_window = 0;
    point swipe_translation;
    std::uint32_t swipe_fingers = 0;
    xcb_window_t pinch_window = 0;
    float pinch_scale = 1;
    std::uint32_t pinch_fingers = 0;

    xkb_context* keyboard_context = nullptr;
    xkb_keymap* keymap = nullptr;
    xkb_state* key_state = nullptr;
    xkb_compose_table* compose_table = nullptr;
    xkb_compose_state* compose_state = nullptr;
    std::int32_t keyboard_device = -1;
    x11_layout layout;
    bool detectable_repeat = false;
    std::unordered_set<xcb_keycode_t> held_keys;
    aqr::key_locks locks;
    std::function<void()> on_key_locks;

    void* cursor_context = nullptr;
    std::unordered_map<int, std::uint32_t> cursors;

    std::unique_ptr<x11_input_method> input_method;
    bool input_method_started = false;
    std::uint64_t input_generation = 0;
    struct key_waiting {
        std::uint64_t serial = 0;
        xcb_window_t target = 0;
        key_event event;
        bool answered = false;
        bool used = false;
    };
    std::deque<key_waiting> keys_waiting;
    std::uint64_t key_serial = 0;

    std::vector<x11_monitor> monitor_list;
    int root_width = 0;
    int root_height = 0;
    aqr::size root_physical_size;
    std::function<void()> on_monitors;
    scale_settings scales;
    std::optional<rect> work_area;

    std::unordered_map<xcb_atom_t, x11_owned_selection> owned;
    std::unordered_map<xcb_atom_t, std::vector<std::string>> offered_types;
    std::vector<x11_outgoing_transfer> outgoing;
    std::vector<x11_incoming_transfer> incoming;
    std::vector<xcb_atom_t> free_properties;
    std::size_t properties_made = 0;
    std::function<void()> on_timestamp;

    std::shared_ptr<x11_drop> drop;
    std::vector<std::shared_ptr<x11_drop>> drops;
    std::unique_ptr<x11_drag_source> drag_source;
    std::unique_ptr<file_dialog_backend> file_transfers;
    bool file_transfers_failed = false;

    std::unordered_map<std::string, x11_placement_store> placement_stores;

    x11_display() = default;
    x11_display(const x11_display&) = delete;
    x11_display& operator=(const x11_display&) = delete;
    ~x11_display() override;

    xcb_atom_t atom(x11_atom name) const { return atoms[static_cast<std::size_t>(name)]; }
    bool supports(x11_atom name) const { return std::ranges::contains(supported, atom(name)); }
    bool window_manager() const { return wm_check != 0; }

    void wait(std::optional<std::chrono::steady_clock::time_point> deadline, std::span<const wait_source> sources) override;
    std::expected<void, std::string> dispatch() override;
    void flush() override;
    std::expected<std::unique_ptr<window_backend>, std::string> create_window(native_window_options options, const window_backend* parent) override;
    std::expected<std::unique_ptr<layer_surface_backend>, std::string> create_layer_surface(native_layer_options options) override;
    std::vector<monitor> monitors() const override;
    void set_monitors_handler(std::function<void()> handler) override { on_monitors = std::move(handler); }
    aqr::key_locks key_locks() const override { return locks; }
    void set_key_locks_handler(std::function<void()> handler) override { on_key_locks = std::move(handler); }

    void expect(unsigned int sequence, x11_reply_handler handler);
    void expect_checked(unsigned int sequence, std::function<void(xcb_generic_error_t*)> handler);
    std::string connection_error() const;
    std::optional<std::chrono::steady_clock::time_point> next_deadline() const;
    void collect();
    bool collect_replies();
    bool handle_reply(std::optional<std::uint16_t> before = {});
    void handle_event(xcb_generic_event_t* event);
    void handle_generic_event(xcb_generic_event_t* event);
    void handle_client_message(const xcb_client_message_event_t& event);
    void handle_property(const xcb_property_notify_event_t& event);
    void run_timers();

    x11_surface* find(xcb_window_t window) const;
    x11_window* find_window(xcb_window_t window) const;

    // EWMH requests use 32-bit client messages addressed to the root.
    void send_root_message(xcb_window_t window, x11_atom type, std::array<std::uint32_t, 5> data);
    void set_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, std::uint8_t format, std::span<const std::byte> data);
    void set_atoms(xcb_window_t window, xcb_atom_t property, std::span<const xcb_atom_t> values);
    void set_cardinals(xcb_window_t window, xcb_atom_t property, std::span<const std::uint32_t> values);
    void set_text(xcb_window_t window, xcb_atom_t property, std::string_view text);
    void read_supported();
    void read_compositing();
    void read_resources();
    void update_time(xcb_timestamp_t time);
    xcb_timestamp_t current_time() const { return last_time; }
    std::string atom_name(xcb_atom_t value);
    xcb_atom_t intern(std::string_view name);

    void refresh_monitors(bool root_resized = false);
    void place_layer_surfaces();
    void read_work_area();
    std::vector<rect> monitor_rects() const;
    std::optional<std::size_t> monitor_for(rect area, std::optional<std::size_t> previous) const;
    float initial_scale() const;
    void update_window_scales();

    std::expected<void, std::string> start_keyboard();
    void reload_keymap();
    void handle_xkb(xcb_generic_event_t* event);
    void handle_key(const xcb_key_press_event_t& event);
    void deliver_key(xcb_window_t target, const key_event& event);
    key_event make_key_event(xcb_keycode_t keycode, key_event_type type, bool compose);
    key_modifiers xkb_modifiers_now() const;
    void update_key_locks();
    void handle_focus(const xcb_focus_in_event_t& event, bool focused);
    void update_keyboard_target();
    void start_pointer();
    std::uint32_t core_event_mask(bool pointer) const;
    // XInput 2.4 gesture events need a second mask word.
    std::array<std::uint32_t, 2> xi_pointer_mask(bool touch) const;
    void select_input(xcb_window_t window, bool pointer, bool touch);
    void query_scroll_axes(std::uint16_t device);
    void handle_xi2(xcb_generic_event_t* event);
    void handle_core_pointer(xcb_generic_event_t* event);
    void pointer_moved(x11_surface* target, point position, int root_x, int root_y);
    void pointer_left(x11_surface* target);
    void pointer_button(x11_surface* target, std::uint32_t button, bool pressed, xcb_timestamp_t time);
    void scroll(x11_surface* target, point delta);
    void cancel_contacts();
    void cancel_gestures();
    void forget(x11_surface& surface);
    std::uint32_t cursor(cursor_shape shape);
    void release_cursors();
    void ungrab_pointer();
    x11_surface* text_input_target() const;
    void text_input_changed(x11_surface& surface);
    void deliver_text_input(text_input_event event, xcb_window_t target);
    void key_answered(std::uint64_t serial, bool used);
    void flush_keys();

    void dismiss_grabs();
    bool grab_click(xcb_window_t window, point position);

    void own_selection(xcb_atom_t selection, std::vector<clipboard_format> formats);
    void disown_selection(xcb_atom_t selection);
    std::vector<std::string> selection_types(xcb_atom_t selection) const;
    void request_selection(xcb_atom_t selection, std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data);
    void convert(xcb_atom_t selection, xcb_atom_t target, xcb_window_t requestor, xcb_timestamp_t time, std::function<void(std::optional<std::vector<std::byte>>, xcb_atom_t)> on_done);
    void handle_selection_request(const xcb_selection_request_event_t& event);
    void handle_selection_notify(const xcb_selection_notify_event_t& event);
    void handle_selection_clear(const xcb_selection_clear_event_t& event);
    void handle_owner_change(xcb_atom_t selection, xcb_window_t owner);
    bool handle_transfer_property(const xcb_property_notify_event_t& event);
    void read_targets(xcb_atom_t selection);
    void expire_transfers();
    void hand_over_clipboard();
    xcb_atom_t take_property();
    void release_property(xcb_atom_t property);

    void handle_xdnd(const xcb_client_message_event_t& event);
    void drop_enter(const xcb_client_message_event_t& event);
    void drop_position(const xcb_client_message_event_t& event);
    void drop_leave();
    void drop_drop(const xcb_client_message_event_t& event);
    void answer_drop(x11_drop& drop, std::optional<drop_answer> answer);
    void send_drop_event(x11_drop& drop, drop_phase phase);
    void list_drop(x11_drop& drop);
    void finish_drop(x11_drop& drop, std::vector<std::filesystem::path> paths);
    void settle_drop(x11_drop& drop);
    void retrieve_portal_files(const std::shared_ptr<x11_drop>& drop);
    void list_late_drops();
    bool start_drag(x11_surface& surface, native_drag drag);
    void drag_motion(int root_x, int root_y, xcb_timestamp_t time, key_modifiers modifiers);
    void drag_released(xcb_timestamp_t time);
    void drag_key(const key_event& event);
    void end_drag(bool dropped, drop_action action);
    void drag_status(const xcb_client_message_event_t& event);
    void drag_finished(const xcb_client_message_event_t& event);
    void send_drag_position();
    void find_drag_target();
    void restack(const xcb_generic_event_t& event);
    void carry(x11_window& window, point offset);
    xcb_window_t make_drag_icon(const native_drag& drag);
    void resolve_drag_target(xcb_window_t top, xcb_window_t window, int depth, std::uint64_t lookup);
    void send_xdnd(const x11_drag_target& target, x11_atom type, std::array<std::uint32_t, 4> data);
    void set_drag_target(std::optional<x11_drag_target> target);

    x11_placement_store* placement_store(std::string_view app_id);
    void save_placements();

    file_dialog_backend* transfers();
};

class x11_surface {
public:
    std::shared_ptr<x11_display> display;
    xcb_window_t window = 0;
    xcb_visualid_t visual = 0;
    std::uint8_t depth = 0;
    int pixel_width = 1;
    int pixel_height = 1;
    // The X11 root origin refers to the window content even if the manager reparents it.
    int root_x = 0;
    int root_y = 0;
    float current_scale = 1;
    bool mapped = false;
    bool is_configured = false;
    bool reparented = false;
    cursor_shape cursor = cursor_shape::arrow;
    std::optional<text_input_state> text_input;
    bool changed_by_input_method = false;
    bool frame_requested = false;
    bool frame_pending = false;
    std::chrono::steady_clock::time_point last_frame;
    std::optional<std::chrono::steady_clock::time_point> frame_due;
    std::uint32_t present_event = 0;
    std::uint32_t present_serial = 0;
    x11_software_surface* software = nullptr;
    std::optional<std::size_t> monitor;

    x11_surface() = default;
    x11_surface(const x11_surface&) = delete;
    x11_surface& operator=(const x11_surface&) = delete;
    virtual ~x11_surface() = default;

    aqr::size logical_size() const {
        return {static_cast<float>(pixel_width) / current_scale, static_cast<float>(pixel_height) / current_scale};
    }
    rect root_rect() const {
        return {static_cast<float>(root_x), static_cast<float>(root_y), static_cast<float>(pixel_width), static_cast<float>(pixel_height)};
    }
    point to_logical(double x, double y) const {
        return {static_cast<float>(x / current_scale), static_cast<float>(y / current_scale)};
    }
    rect to_root(rect logical) const;
    point from_root(point desktop) const;

    virtual bool takes_pointer() const { return true; }
    virtual bool popup() const { return false; }
    virtual x11_surface* parent_surface() const { return nullptr; }
    virtual void send(const mouse_event& event) = 0;
    virtual void send(const key_event& event) = 0;
    virtual void send(const text_input_event& event) = 0;
    virtual void send(const touch_event& event) = 0;
    virtual void send(const pan_event& event) = 0;
    virtual void send(const pinch_event& event) = 0;
    virtual void send_focus(bool focused) = 0;
    virtual void send_frame() = 0;
    virtual void configured(int x, int y, int width, int height, bool root_position) = 0;
    virtual void moved(int x, int y);
    virtual void became_configured() = 0;
    virtual void scale_changed(float scale) = 0;
    virtual void closed() {}

    void request_frame_at(std::chrono::steady_clock::time_point now);
    void schedule_frame();
    void deliver_frame();
    void set_cursor_shape(cursor_shape shape);
    void set_text_input_state(std::optional<text_input_state> state);
    void track_root_position();
    void map_changed(bool now_mapped);
    std::expected<std::unique_ptr<software_surface_backend>, std::string> software_surface(bool alpha);
    std::expected<std::unique_ptr<popup_backend>, std::string> make_popup(native_popup_options options);
    std::expected<std::unique_ptr<child_surface_backend>, std::string> make_child(const surface_backend& backend);
    void forget();
};

class x11_window final : public window_backend, public x11_surface {
public:
    native_window_options options;
    xcb_window_t parent_window = 0;
    window_state current_state;
    window_actions offered_actions;
    bool hidden = false;
    std::array<std::uint32_t, 4> frame_extents{};
    aqr::size requested_size;
    aqr::size min_size;
    aqr::size max_size;
    aqr::size normal_size;
    int normal_x = 0;
    int normal_y = 0;
    x11_placement_store* placements = nullptr;
    bool user_position = false;
    bool start_maximized = false;
    bool start_fullscreen = false;

    x11_window() = default;
    ~x11_window() override;

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return logical_size(); }
    float scale() const override { return current_scale; }
    void set_buffer_scale(float) override {}
    void request_frame() override { request_frame_at(std::chrono::steady_clock::now()); }
    void set_cursor(cursor_shape shape) override { set_cursor_shape(shape); }
    native_handles handles() const override { return x11_handles{display->connection, window}; }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override { return software_surface(alpha); }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override { return make_popup(std::move(popup_options)); }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override { return make_child(*this); }

    void set_title(const std::string& title) override;
    void set_size_limits(aqr::size min, aqr::size max) override;
    bool resize(aqr::size size) override;
    void set_clipboard(std::vector<clipboard_format> formats) override;
    std::vector<std::string> clipboard_mime_types() const override;
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) override;
    bool start_drag(native_drag drag) override;
    bool carries_windows() const override;
    void set_primary_selection_text(std::string text) override;
    void request_primary_selection_text(std::function<void(std::string)> on_text) override;
    void set_text_input(std::optional<text_input_state> state) override { set_text_input_state(std::move(state)); }
    void activate() override;
    void set_decorations(bool decorations) override;
    bool server_decorated() const override { return current_state.server_decorated; }
    void set_maximized(bool maximized) override;
    void set_fullscreen(bool fullscreen, const std::string& monitor) override;
    void minimize() override;
    window_state state() const override { return current_state; }
    window_actions actions() const override { return offered_actions; }
    void begin_move() override;
    void begin_resize(window_edge edge) override;
    void show_window_menu(point position) override;
    void set_icon(int width, int height, std::span<const std::uint8_t> rgba) override;
    std::string portal_identifier() const override { return std::format("x11:{:x}", window); }
    rect to_desktop(rect logical) const override;
    point from_desktop(point desktop) const override;

    void send(const mouse_event& event) override;
    void send(const key_event& event) override;
    void send(const text_input_event& event) override;
    void send(const touch_event& event) override;
    void send(const pan_event& event) override;
    void send(const pinch_event& event) override;
    std::optional<drop_answer> send_drop(const drop_event& event) noexcept { return options.on_drop ? options.on_drop(event) : std::nullopt; }
    void send_focus(bool focused) override;
    void send_frame() override;
    void configured(int x, int y, int width, int height, bool root_position) override;
    void moved(int x, int y) override;
    void became_configured() override;
    void scale_changed(float scale) override;
    void closed() override;

    void apply_size_hints();
    void apply_decorations();
    void read_state();
    void read_frame_extents();
    void read_allowed_actions();
    void update_actions(window_actions actions);
    void change_state(bool add, x11_atom first, std::optional<x11_atom> second = {});
    void report_monitors();
    void remember_placement();
    void restore_placement(window_placement placement, const x11_window* parent);
    std::vector<std::string> shown_on;
};

class x11_layer_surface final : public layer_surface_backend, public x11_surface {
public:
    native_layer_options options;
    aqr::size requested;
    std::string placed_on;

    x11_layer_surface() = default;
    ~x11_layer_surface() override;

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return logical_size(); }
    float scale() const override { return current_scale; }
    void set_buffer_scale(float) override {}
    void request_frame() override { request_frame_at(std::chrono::steady_clock::now()); }
    void set_cursor(cursor_shape shape) override { set_cursor_shape(shape); }
    native_handles handles() const override { return x11_handles{display->connection, window}; }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override { return software_surface(alpha); }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override { return make_popup(std::move(popup_options)); }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override { return make_child(*this); }

    void set_clipboard(std::vector<clipboard_format> formats) override;
    std::vector<std::string> clipboard_mime_types() const override;
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) override;
    bool start_drag(native_drag drag) override;
    void set_primary_selection_text(std::string text) override;
    void request_primary_selection_text(std::function<void(std::string)> on_text) override;
    void set_text_input(std::optional<text_input_state> state) override { set_text_input_state(std::move(state)); }
    void activate() override;
    rect to_desktop(rect logical) const override;
    point from_desktop(point desktop) const override;
    void set_settings(const layer_settings& settings) override;
    void request_size(aqr::size size) override;

    void send(const mouse_event& event) override;
    void send(const key_event& event) override;
    void send(const text_input_event& event) override;
    void send(const touch_event& event) override;
    void send(const pan_event& event) override;
    void send(const pinch_event& event) override;
    void send_focus(bool focused) override;
    void send_frame() override;
    void configured(int x, int y, int width, int height, bool root_position) override;
    void became_configured() override;
    void scale_changed(float scale) override;

    void monitors_changed();
    void place();
    void apply_layer();
    void apply_keyboard();
    void apply_input_shape();
    void apply_strut();
    const x11_monitor* chosen_monitor() const;
    void report_monitors();
    std::vector<std::string> shown_on;
};

class x11_popup final : public popup_backend, public x11_surface {
public:
    native_popup_options options;
    x11_surface* parent = nullptr;
    point placed;
    bool grabbing = false;

    x11_popup() = default;
    ~x11_popup() override;

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return logical_size(); }
    float scale() const override { return current_scale; }
    void set_buffer_scale(float) override {}
    void request_frame() override { request_frame_at(std::chrono::steady_clock::now()); }
    void set_cursor(cursor_shape shape) override { set_cursor_shape(shape); }
    native_handles handles() const override { return x11_handles{display->connection, window}; }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override { return software_surface(alpha); }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override { return make_popup(std::move(popup_options)); }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override { return make_child(*this); }
    void reposition(rect anchor, point offset, aqr::size size) override;
    void set_text_input(std::optional<text_input_state> state) override { set_text_input_state(std::move(state)); }
    point position() const override { return placed; }

    bool takes_pointer() const override { return options.grab || options.pointer; }
    bool popup() const override { return true; }
    x11_surface* parent_surface() const override { return parent; }
    void send(const mouse_event& event) override;
    void send(const key_event& event) override;
    void send(const text_input_event& event) override;
    void send(const touch_event& event) override;
    void send(const pan_event& event) override;
    void send(const pinch_event& event) override;
    void send_focus(bool focused) override;
    void send_frame() override;
    void configured(int x, int y, int width, int height, bool root_position) override;
    void became_configured() override;
    void scale_changed(float scale) override;
    void closed() override;

    void place(rect anchor, aqr::size size);
    void grab();
};

class x11_child final : public child_surface_backend {
public:
    std::shared_ptr<x11_display> display;
    const surface_backend* parent = nullptr;
    xcb_window_t window = 0;
    bool shown = false;

    x11_child() = default;
    x11_child(const x11_child&) = delete;
    x11_child& operator=(const x11_child&) = delete;
    ~x11_child() override;

    native_handles handles() const override { return x11_handles{display->connection, window}; }
    float scale() const override { return parent->scale(); }
    void place(rect bounds) override;
    void hide() override;
    void parent_presented() override {}
};

class x11_software_surface final : public software_surface_backend {
public:
    x11_software_surface(std::shared_ptr<x11_display> display, x11_surface& surface, bool alpha);
    ~x11_software_surface() override;
    x11_software_surface(const x11_software_surface&) = delete;
    x11_software_surface& operator=(const x11_software_surface&) = delete;

    bool supports_alpha() const override;
    std::expected<std::optional<software_buffer>, std::string> acquire(int width, int height) override;
    std::expected<void, std::string> submit() override;
    void on_ready(std::function<void()> handler) override { ready_ = std::move(handler); }

    void uploaded(std::uint32_t segment);
    void idle(std::uint32_t pixmap);
    void expose(int x, int y, int width, int height);
    void detach() { surface_ = nullptr; }

private:
    struct slot {
        std::uint32_t pixmap = 0;
        std::uint32_t segment = 0;
        std::span<std::uint8_t> pixels;
        std::vector<std::uint8_t> memory;
        int width = 0;
        int height = 0;
        bool uploading = false;
        bool presenting = false;
    };

    void release(slot& buffer);
    std::expected<void, std::string> allocate(slot& buffer, int width, int height);
    void upload(slot& buffer);
    void ready();

    std::shared_ptr<x11_display> display_;
    x11_surface* surface_;
    bool alpha_;
    bool swap_bytes_ = false;
    bool bgra_ = true;
    std::uint32_t gc_ = 0;
    std::array<slot, 3> slots_;
    slot* acquired_ = nullptr;
    slot* retained_ = nullptr;
    std::function<void()> ready_;
};

}
