module;

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

#include "../input_event_codes.h"
#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "pointer-gestures-unstable-v1-client-protocol.h"
#include "primary-selection-unstable-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-dialog-v1-client-protocol.h"
#include "xdg-foreign-unstable-v2-client-protocol.h"
#include "xdg-output-unstable-v1-client-protocol.h"
#include "xdg-session-management-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-toplevel-drag-v1-client-protocol.h"
#include "xdg-toplevel-icon-v1-client-protocol.h"
#include "xdg-toplevel-tag-v1-client-protocol.h"

module aqr.platform;

import std;
import :xkb;

namespace aqr::detail {

constexpr std::uint32_t max_compositor_version = 6;
constexpr std::uint32_t max_wm_base_version = 6;
constexpr std::uint32_t max_decoration_manager_version = 1;
constexpr std::uint32_t max_cursor_shape_manager_version = 1;
constexpr std::uint32_t max_seat_version = 5;
constexpr std::uint32_t max_data_device_manager_version = 3;
constexpr std::uint32_t max_primary_selection_manager_version = 1;
constexpr std::uint32_t max_text_input_manager_version = 1;
constexpr std::uint32_t max_exporter_version = 1;
constexpr std::uint32_t max_dialog_manager_version = 1;
constexpr std::uint32_t max_activation_version = 1;
constexpr std::uint32_t max_icon_manager_version = 1;
constexpr std::uint32_t max_session_manager_version = 1;
constexpr std::uint32_t max_tag_manager_version = 1;
constexpr std::uint32_t max_toplevel_drag_manager_version = 1;
constexpr std::uint32_t max_subcompositor_version = 1;
constexpr std::uint32_t max_viewporter_version = 1;
constexpr std::uint32_t max_fractional_scale_manager_version = 1;
constexpr std::uint32_t max_pointer_gestures_version = 1;
constexpr std::uint32_t max_output_version = 4;
constexpr std::uint32_t max_output_manager_version = 3;
constexpr std::uint32_t max_layer_shell_version = 5;
// The protocol limits surrounding text to 4000 bytes.
constexpr std::size_t max_surrounding_text = 4000;

// The first is aqr::text_mime_type, and the others are the names that X11 and older clients use.
constexpr std::array<const char*, 3> text_mime_types = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"};
constexpr const char* uri_list_type = "text/uri-list";
// Holds a key for the document portal's FileTransfer interface, which sandboxed apps offer.
constexpr const char* portal_files_type = "application/vnd.portal.filetransfer";
constexpr auto drag_listing_time = std::chrono::seconds(1);
constexpr std::string_view drag_marker_prefix = "application/x-aqr-drag;id=";

class wayland_top_level;
class wayland_window;
class wayland_display;
struct wayland_seat;

class wayland_input_target {
public:
    cursor_shape cursor = cursor_shape::arrow;

    std::optional<text_input_state> text_input;
    bool changed_by_input_method = false;

    virtual void send(const mouse_event& event) = 0;
    virtual void send(const key_event& event) = 0;
    virtual void send(const text_input_event& event) = 0;
    virtual void send(const touch_event& event) = 0;
    virtual void send(const pan_event& event) = 0;
    virtual void send(const pinch_event& event) = 0;
    virtual std::optional<drop_answer> send_drop(const drop_event& event) = 0;
    virtual void send_focus(bool focused) = 0;

protected:
    ~wayland_input_target() = default;
};

template <class Options>
void send_to(const Options& options, const auto& event) {
    using event_type = std::remove_cvref_t<decltype(event)>;

    if constexpr (std::same_as<event_type, mouse_event>) {
        if (options.on_mouse) {
            invoke_callback(options.on_mouse, event);
        }
    } else if constexpr (std::same_as<event_type, key_event>) {
        if (options.on_key) {
            invoke_callback(options.on_key, event);
        }
    } else if constexpr (std::same_as<event_type, text_input_event>) {
        if (options.on_text_input) {
            invoke_callback(options.on_text_input, event);
        }
    } else if constexpr (std::same_as<event_type, touch_event>) {
        if (options.on_touch) {
            invoke_callback(options.on_touch, event);
        }
    } else if constexpr (std::same_as<event_type, pan_event>) {
        if (options.on_pan) {
            invoke_callback(options.on_pan, event);
        }
    } else {
        if (options.on_pinch) {
            invoke_callback(options.on_pinch, event);
        }
    }
}

void* bind_global(wl_registry* registry, std::uint32_t name, const wl_interface& interface, std::uint32_t offered, std::uint32_t supported) {
    return wl_registry_bind(registry, name, &interface, std::min(offered, supported));
}

void handle_wm_base_ping(void*, xdg_wm_base* wm_base, std::uint32_t serial) {
    xdg_wm_base_pong(wm_base, serial);
}

constexpr xdg_wm_base_listener wm_base_listener = {
    .ping = handle_wm_base_ping,
};

std::string errno_message(int error) {
    return std::generic_category().message(error);
}

// A closed pipe raises SIGPIPE unless the thread blocks that signal.
std::optional<std::size_t> write_some(int fd, std::span<const std::byte> data) {
    sigset_t pipe_signal;
    sigset_t previous;
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_signal, &previous);
    std::size_t total = 0;
    bool failed = false;
    bool broken = false;
    while (total < data.size()) {
        const auto written = ::write(fd, data.data() + total, data.size() - total);

        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }

            failed = errno != EAGAIN;
            broken = errno == EPIPE;
            break;
        }

        total += static_cast<std::size_t>(written);
    }

    if (broken) {
        const timespec no_wait{};
        sigtimedwait(&pipe_signal, nullptr, &no_wait);
    }

    pthread_sigmask(SIG_SETMASK, &previous, nullptr);

    if (failed) {
        return std::nullopt;
    }

    return total;
}

void write_all(int fd, std::string_view data) {
    write_some(fd, std::as_bytes(std::span(data)));
}

int poll_timeout(std::optional<std::chrono::steady_clock::time_point> deadline) {
    if (!deadline) {
        return -1;
    }

    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*deadline - std::chrono::steady_clock::now());
    return static_cast<int>(std::clamp<std::chrono::milliseconds::rep>(remaining.count(), 0, std::numeric_limits<int>::max()));
}

struct clipboard_read {
    int fd = -1;
    std::string text;
    std::function<void(std::string)> on_text;
};

struct clipboard_send {
    int fd = -1;
    clipboard_format format;
};

struct clipboard_write {
    int fd = -1;
    std::vector<std::byte> data;
    std::size_t written = 0;
};

bool is_text_type(std::string_view mime_type) {
    return std::ranges::contains(text_mime_types, mime_type);
}

std::vector<std::string> offered_types(const std::vector<clipboard_format>& formats) {
    std::vector<std::string> types;
    const auto add = [&](std::string_view type) {
        if (!std::ranges::contains(types, type)) {
            types.emplace_back(type);
        }
    };

    for (const auto& format : formats) {
        if (format.mime_type != text_mime_type) {
            add(format.mime_type);
            continue;
        }

        for (const char* type : text_mime_types) {
            add(type);
        }
    }

    return types;
}

const clipboard_format* find_format(const std::vector<clipboard_format>& formats, std::string_view mime_type) {
    const auto found = std::ranges::find(formats, mime_type, &clipboard_format::mime_type);

    if (found != formats.end()) {
        return &*found;
    }

    if (!is_text_type(mime_type)) {
        return nullptr;
    }

    const auto text = std::ranges::find(formats, text_mime_type, &clipboard_format::mime_type);
    return text != formats.end() ? &*text : nullptr;
}

struct wayland_offer {
    std::vector<std::string> mime_types;
    std::uint32_t source_actions = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    std::uint32_t action = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    std::function<void(const char* mime_type, int fd)> receive;
    std::function<void()> destroy;

    wayland_offer(std::function<void(const char*, int)> receive, std::function<void()> destroy)
        : receive(std::move(receive)), destroy(std::move(destroy)) {}
    ~wayland_offer() { destroy(); }
    wayland_offer(const wayland_offer&) = delete;
    wayland_offer& operator=(const wayland_offer&) = delete;

    bool offers(std::string_view mime_type) const { return std::ranges::contains(mime_types, mime_type); }

    const char* text_mime_type() const {
        for (const char* candidate : text_mime_types) {
            if (offers(candidate)) {
                return candidate;
            }
        }

        return nullptr;
    }

    const char* offered_type(std::string_view mime_type) const {
        if (mime_type == aqr::text_mime_type) {
            return text_mime_type();
        }

        const auto found = std::ranges::find(mime_types, mime_type);
        return found != mime_types.end() ? found->c_str() : nullptr;
    }
};

struct wayland_drag {
    std::unique_ptr<wayland_offer> offer;
    wl_data_offer* data_offer = nullptr;
    wayland_input_target* target = nullptr;
    std::uint32_t serial = 0;
    point position;
    std::vector<std::string> mime_types;
    std::vector<std::filesystem::path> paths;
    std::chrono::steady_clock::time_point listing_deadline;
    std::size_t pending_requests = 0;
    bool files = false;
    bool listing = false;
    bool listed = false;
    bool accepted = false;
    bool dropped = false;
    bool delivering = false;
    bool taken = false;
};

struct wayland_drag_source {
    wayland_display* connection = nullptr;
    wl_data_source* source = nullptr;
    wl_surface* icon = nullptr;
    wp_viewport* icon_viewport = nullptr;
    wl_buffer* icon_buffer = nullptr;
    std::vector<clipboard_format> formats;
    std::string marker;
    std::function<void(drag_result)> on_finished;
    std::uint32_t action = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    bool dropped = false;
    bool ended = false;
    xdg_toplevel_drag_v1* toplevel_drag = nullptr;
    const void* carried = nullptr;

    wayland_drag_source() = default;
    wayland_drag_source(const wayland_drag_source&) = delete;
    wayland_drag_source& operator=(const wayland_drag_source&) = delete;

    ~wayland_drag_source() {
        // Destroying it before the drag ends is a protocol error, so a drag cut short leaves it to the
        // connection.
        if (toplevel_drag && ended) {
            xdg_toplevel_drag_v1_destroy(toplevel_drag);
        }

        if (icon_viewport) {
            wp_viewport_destroy(icon_viewport);
        }

        if (icon) {
            wl_surface_destroy(icon);
        }

        if (icon_buffer) {
            wl_buffer_destroy(icon_buffer);
        }

        if (source) {
            wl_data_source_destroy(source);
        }
    }
};

// Compositors issue separate session IDs for each desktop.
std::optional<std::filesystem::path> session_file(std::string_view app_id) {
    if (app_id.empty() || app_id == "." || app_id == ".." || app_id.contains('/') || app_id.contains('\0')) {
        return std::nullopt;
    }

    std::filesystem::path state;

    if (const char* configured = std::getenv("XDG_STATE_HOME"); configured && *configured == '/') {
        state = configured;
    } else if (const char* home = std::getenv("HOME"); home && *home == '/') {
        state = std::filesystem::path(home) / ".local" / "state";
    } else {
        return std::nullopt;
    }

    std::string name = "wayland-session";

    if (const char* desktop = std::getenv("XDG_CURRENT_DESKTOP"); desktop && *desktop) {
        name += '-';

        for (const char character : std::string_view(desktop)) {
            name += std::isalnum(static_cast<unsigned char>(character)) ? character : '_';
        }
    }

    return state / app_id / name;
}

struct wayland_session {
    xdg_session_v1* session = nullptr;
    std::filesystem::path file;
    // The compositor rejects duplicate open window names.
    std::unordered_set<std::string> names;

    wayland_session() = default;
    wayland_session(const wayland_session&) = delete;
    wayland_session& operator=(const wayland_session&) = delete;

    ~wayland_session() {
        // xdg_session_v1_destroy preserves the stored placement.
        if (session) {
            xdg_session_v1_destroy(session);
        }
    }
};

void handle_session_created(void* data, xdg_session_v1*, const char* id) {
    const auto& stored = *static_cast<wayland_session*>(data);
    std::error_code error;
    std::filesystem::create_directories(stored.file.parent_path(), error);

    if (error) {
        return;
    }

    auto partial = stored.file;
    partial += ".partial";

    {
        std::ofstream output(partial, std::ios::binary | std::ios::trunc);
        output << id;

        if (!output.flush()) {
            return;
        }
    }

    std::filesystem::rename(partial, stored.file, error);
}

void handle_session_restored(void*, xdg_session_v1*) {}

void handle_session_replaced(void* data, xdg_session_v1*) {
    auto& stored = *static_cast<wayland_session*>(data);
    xdg_session_v1_destroy(stored.session);
    stored.session = nullptr;
}

constexpr xdg_session_v1_listener session_listener = {
    .created = handle_session_created,
    .restored = handle_session_restored,
    .replaced = handle_session_replaced,
};

// The compositor disconnects clients that supply invalid session IDs.
std::string stored_session_id(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    std::string id;
    std::getline(input, id, '\0');

    if (id.size() > 4000 || !valid_utf8(id)) {
        return {};
    }

    return id;
}

std::uint32_t session_reason_value(session_reason reason) {
    switch (reason) {
    case session_reason::launch:
        return XDG_SESSION_MANAGER_V1_REASON_LAUNCH;
    case session_reason::recover:
        return XDG_SESSION_MANAGER_V1_REASON_RECOVER;
    case session_reason::restore:
        return XDG_SESSION_MANAGER_V1_REASON_SESSION_RESTORE;
    }

    return XDG_SESSION_MANAGER_V1_REASON_LAUNCH;
}

std::string connection_error(wl_display* display) {
    const int error = wl_display_get_error(display);

    if (error != EPROTO) {
        return std::format("Wayland connection lost: {}", errno_message(error));
    }

    const wl_interface* interface = nullptr;
    std::uint32_t id = 0;
    const std::uint32_t code = wl_display_get_protocol_error(display, &interface, &id);
    return std::format("Wayland protocol error {} on {}", code, interface ? interface->name : "unknown interface");
}

class wayland_display;

struct wayland_output {
    wayland_display* connection = nullptr;
    std::uint32_t global_name = 0;
    wl_output* output = nullptr;
    zxdg_output_v1* logical = nullptr;
    std::string name;
    std::string description;
    std::string make;
    std::string model;
    std::int32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
    int mode_width = 0;
    int mode_height = 0;
    int refresh_millihertz = 0;
    int physical_width = 0;
    int physical_height = 0;
    int integer_scale = 1;
    std::optional<point> logical_position;
    std::optional<aqr::size> logical_size;
    bool described = false;

    wayland_output() = default;
    wayland_output(const wayland_output&) = delete;
    wayland_output& operator=(const wayland_output&) = delete;

    ~wayland_output() {
        if (logical) {
            zxdg_output_v1_destroy(logical);
        }

        if (output && wl_output_get_version(output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
            wl_output_release(output);
        } else if (output) {
            wl_output_destroy(output);
        }
    }

    monitor describe() const {
        const bool turned = transform % 2 == 1;
        const auto shown = [turned](int width, int height) { return turned ? std::pair{height, width} : std::pair{width, height}; };
        const auto [pixel_width, pixel_height] = shown(mode_width, mode_height);
        const auto [millimeters_wide, millimeters_high] = shown(physical_width, physical_height);
        const auto scale = static_cast<float>(integer_scale);
        const aqr::size size = logical_size.value_or(aqr::size{static_cast<float>(pixel_width) / scale, static_cast<float>(pixel_height) / scale});
        // wl_output before version 4 and xdg_output before version 2 give no connector name.
        std::string fallback = make.empty() || model.empty() ? make + model : make + " " + model;

        return {
            .name = name.empty() ? std::move(fallback) : name,
            .description = description,
            .make = make,
            .model = model,
            .position = logical_position,
            .size = size,
            .pixel_width = pixel_width,
            .pixel_height = pixel_height,
            .scale = size.width > 0 ? static_cast<float>(pixel_width) / size.width : scale,
            .refresh_rate = static_cast<float>(refresh_millihertz) / 1000,
            .physical_size = {static_cast<float>(millimeters_wide), static_cast<float>(millimeters_high)},
        };
    }
};

class wayland_display final : public display_backend, public std::enable_shared_from_this<wayland_display> {
public:
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    xdg_wm_base* wm_base = nullptr;
    wl_subcompositor* subcompositor = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* fractional_scale_manager = nullptr;
    zxdg_decoration_manager_v1* decoration_manager = nullptr;
    wp_cursor_shape_manager_v1* cursor_shape_manager = nullptr;
    zwp_pointer_gestures_v1* pointer_gestures = nullptr;
    wl_data_device_manager* data_device_manager = nullptr;
    zwp_primary_selection_device_manager_v1* primary_selection_manager = nullptr;
    zwp_text_input_manager_v3* text_input_manager = nullptr;
    zxdg_exporter_v2* exporter = nullptr;
    xdg_wm_dialog_v1* dialog_manager = nullptr;
    xdg_activation_v1* activation = nullptr;
    xdg_toplevel_icon_manager_v1* icon_manager = nullptr;
    xdg_session_manager_v1* session_manager = nullptr;
    xdg_toplevel_tag_manager_v1* tag_manager = nullptr;
    xdg_toplevel_drag_manager_v1* toplevel_drag_manager = nullptr;
    zxdg_output_manager_v1* output_manager = nullptr;
    zwlr_layer_shell_v1* layer_shell = nullptr;
    std::vector<std::unique_ptr<wayland_output>> outputs;
    std::function<void()> on_monitors;
    aqr::key_locks locks;
    std::function<void()> on_key_locks;
    std::unordered_map<std::string, std::unique_ptr<wayland_session>> sessions;
    xkb_context* keyboard_context = nullptr;
    xkb_compose_table* compose_table = nullptr;
    bool compose_table_loaded = false;
    std::unordered_map<std::uint32_t, std::unique_ptr<wayland_seat>> seats;
    std::unordered_map<wl_surface*, wayland_top_level*> windows;
    std::unordered_map<wl_surface*, wayland_input_target*> input_targets;
    std::vector<clipboard_read> clipboard_reads;
    std::vector<clipboard_send> clipboard_sends;
    std::vector<clipboard_write> clipboard_writes;
    std::vector<std::shared_ptr<wayland_drag>> drops;
    std::unique_ptr<wayland_drag_source> drag_source;
    std::uint64_t drags_started = 0;
    std::unique_ptr<file_dialog_backend> file_transfers;
    bool file_transfers_failed = false;

    wayland_display() = default;
    wayland_display(const wayland_display&) = delete;
    wayland_display& operator=(const wayland_display&) = delete;

    ~wayland_display() override;

    void wait(std::optional<std::chrono::steady_clock::time_point> deadline, std::span<const wait_source> sources) override {
        // Vulkan's own roundtrips can leave events queued, and those won't wake poll().
        if (wl_display_prepare_read(display) != 0) {
            return;
        }

        wl_display_flush(display);

        std::vector<pollfd> waiting = {{.fd = wl_display_get_fd(display), .events = POLLIN, .revents = 0}};

        for (const auto& read : clipboard_reads) {
            waiting.push_back({.fd = read.fd, .events = POLLIN, .revents = 0});
        }

        for (const auto& write : clipboard_writes) {
            waiting.push_back({.fd = write.fd, .events = POLLOUT, .revents = 0});
        }

        const auto wait_for = [&](const wait_source& source) {
            const auto* native = std::get_if<posix_wait_source>(&source);
            detail::require(native != nullptr, "Wayland can only wait on POSIX descriptors");
            const auto events = static_cast<short>((native->read ? POLLIN : 0) | (native->write ? POLLOUT : 0));
            waiting.push_back({.fd = native->fd, .events = events, .revents = 0});
        };
        const auto wait_until = [&](std::optional<std::chrono::steady_clock::time_point> due) {
            if (due && (!deadline || *due < *deadline)) {
                deadline = due;
            }
        };

        for (const auto& source : sources) {
            wait_for(source);
        }

        if (file_transfers) {
            if (const auto source = file_transfers->source()) {
                wait_for(*source);
            }

            wait_until(file_transfers->deadline());
        }

        wait_until(next_repeat());
        wait_until(next_listing());

        if (!clipboard_sends.empty()) {
            wait_until(std::chrono::steady_clock::now());
        }

        poll(waiting.data(), waiting.size(), poll_timeout(deadline));
        wl_display_cancel_read(display);
    }

    std::expected<void, std::string> dispatch() override {
        // Another read can't be prepared until the queue is empty.
        while (wl_display_prepare_read(display) != 0) {
            if (wl_display_dispatch_pending(display) < 0) {
                return std::unexpected(connection_error(display));
            }
        }
        wl_display_flush(display);

        pollfd waiting = {.fd = wl_display_get_fd(display), .events = POLLIN, .revents = 0};

        if (poll(&waiting, 1, 0) > 0) {
            if (wl_display_read_events(display) < 0) {
                return std::unexpected(connection_error(display));
            }
        } else {
            wl_display_cancel_read(display);
        }

        if (wl_display_dispatch_pending(display) < 0) {
            return std::unexpected(connection_error(display));
        }

        read_clipboard();
        send_clipboard();

        if (file_transfers) {
            file_transfers->dispatch();
        }

        repeat_keys();
        list_late_drags();
        wl_display_flush(display);
        return {};
    }

    std::optional<std::chrono::steady_clock::time_point> next_repeat() const;
    void repeat_keys();
    void read_clipboard();
    void send_clipboard();
    void write_clipboard();
    void receive(const wayland_offer& offer, const char* mime_type, std::function<void(std::string)> on_data);
    void read_offer(const wayland_offer* offer, const std::string* owned_text, std::function<void(std::string)> on_text);
    std::optional<std::chrono::steady_clock::time_point> next_listing() const;
    void list_late_drags();
    void read_file_list(const std::shared_ptr<wayland_drag>& drag);
    void drop(std::shared_ptr<wayland_drag> drag);
    void retrieve_portal_files(const std::shared_ptr<wayland_drag>& drag);
    void finish_drop(wayland_drag& drag, std::vector<std::filesystem::path> paths);
    void request_drop(const std::shared_ptr<wayland_drag>& drag, std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data);
    void settle_drop(wayland_drag& drag);
    void end_drag(wl_data_source* source, std::uint32_t action);
    xkb_compose_table* compose() {
        if (!compose_table_loaded) {
            compose_table_loaded = true;
            compose_table = load_compose_table(keyboard_context);
        }

        return compose_table;
    }

    void flush() override {
        wl_display_flush(display);
    }

    std::expected<std::unique_ptr<window_backend>, std::string> create_window(
        native_window_options options, const window_backend* parent
    ) override;
    std::expected<std::unique_ptr<layer_surface_backend>, std::string> create_layer_surface(native_layer_options options) override;
    void join_session(wayland_window& window);

    std::vector<monitor> monitors() const override;
    void set_monitors_handler(std::function<void()> handler) override { on_monitors = std::move(handler); }
    aqr::key_locks key_locks() const override { return locks; }
    void set_key_locks_handler(std::function<void()> handler) override { on_key_locks = std::move(handler); }
    wl_output* find_output(const std::string& name) const;
    void output_described(wayland_output& output);
    void remove_output(std::uint32_t global_name);
    void report_monitors(const wayland_top_level& window) const;
};

struct cursor_name {
    wp_cursor_shape_device_v1_shape shape;
    // Cursor themes name some cursors after X11's font cursors, and newer ones after CSS.
    const char* legacy;
    const char* standard;
};

cursor_name cursor_names(cursor_shape shape) {
    switch (shape) {
    case cursor_shape::text:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT, "xterm", "text"};
    case cursor_shape::pointer:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER, "hand2", "pointer"};
    case cursor_shape::resize_top:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE, "top_side", "n-resize"};
    case cursor_shape::resize_bottom:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE, "bottom_side", "s-resize"};
    case cursor_shape::resize_left:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE, "left_side", "w-resize"};
    case cursor_shape::resize_right:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE, "right_side", "e-resize"};
    case cursor_shape::resize_top_left:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE, "top_left_corner", "nw-resize"};
    case cursor_shape::resize_top_right:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE, "top_right_corner", "ne-resize"};
    case cursor_shape::resize_bottom_left:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE, "bottom_left_corner", "sw-resize"};
    case cursor_shape::resize_bottom_right:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE, "bottom_right_corner", "se-resize"};
    case cursor_shape::resize_column:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COL_RESIZE, "sb_h_double_arrow", "col-resize"};
    case cursor_shape::resize_row:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE, "sb_v_double_arrow", "row-resize"};
    case cursor_shape::move:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE, "fleur", "move"};
    case cursor_shape::grab:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB, "hand1", "grab"};
    case cursor_shape::grabbing:
        return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING, "fleur", "grabbing"};
    case cursor_shape::arrow:
    case cursor_shape::hidden:
        break;
    }
    return {WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT, "left_ptr", "default"};
}

struct touch_contact {
    wayland_input_target* target = nullptr;
    point position;
};

struct wayland_seat final : keyboard_layout {
    wayland_display* connection = nullptr;
    wl_seat* seat = nullptr;
    wl_pointer* pointer = nullptr;
    wp_cursor_shape_device_v1* cursor_shape_device = nullptr;
    wayland_input_target* focus = nullptr;
    point position;
    zwp_pointer_gesture_swipe_v1* swipe = nullptr;
    wayland_input_target* swipe_target = nullptr;
    point swipe_translation;
    std::uint32_t swipe_fingers = 0;
    zwp_pointer_gesture_pinch_v1* pinch = nullptr;
    wayland_input_target* pinch_target = nullptr;
    std::uint32_t pinch_fingers = 0;
    float pinch_scale = 1;
    wl_touch* touch = nullptr;
    std::unordered_map<std::int32_t, touch_contact> contacts;
    wl_cursor_theme* cursor_theme = nullptr;
    wl_surface* cursor_surface = nullptr;
    std::uint32_t enter_serial = 0;
    std::uint32_t input_serial = 0;
    // Some compositors require a press or key serial for popup grabs.
    std::uint32_t grab_serial = 0;
    std::uint32_t button_serial = 0;
    int held_buttons = 0;

    wl_keyboard* keyboard = nullptr;
    wayland_input_target* keyboard_focus = nullptr;
    xkb_keymap* keymap = nullptr;
    xkb_state* key_state = nullptr;
    xkb_compose_state* compose_state = nullptr;
    std::int32_t repeat_rate = 25;
    std::chrono::milliseconds repeat_delay{600};
    std::optional<xkb_keycode_t> repeating_key;
    std::chrono::steady_clock::time_point next_repeat;

    wl_data_device* data_device = nullptr;
    std::unique_ptr<wayland_offer> selection;
    std::shared_ptr<wayland_drag> drag;
    wl_data_source* source = nullptr;
    std::vector<clipboard_format> source_formats;

    zwp_primary_selection_device_v1* primary_device = nullptr;
    std::unique_ptr<wayland_offer> primary;
    zwp_primary_selection_source_v1* primary_source = nullptr;
    std::string primary_text;

    zwp_text_input_v3* text_input = nullptr;
    wayland_input_target* text_input_focus = nullptr;
    bool text_input_enabled = false;
    bool text_input_password = false;
    std::size_t text_input_resets = 0;
    text_input_event pending_text_input;

    ~wayland_seat() {
        release_touch();
        release_pointer();
        release_keyboard();
        release_source();
        release_primary_source();
        selection.reset();
        drag.reset();
        primary.reset();

        if (primary_device) {
            zwp_primary_selection_device_v1_destroy(primary_device);
        }

        if (text_input) {
            zwp_text_input_v3_destroy(text_input);
        }

        if (data_device) {
            if (wl_data_device_get_version(data_device) >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION) {
                wl_data_device_release(data_device);
            } else {
                wl_data_device_destroy(data_device);
            }
        }

        if (cursor_surface) {
            wl_surface_destroy(cursor_surface);
        }

        if (cursor_theme) {
            wl_cursor_theme_destroy(cursor_theme);
        }

        if (seat) {
            if (wl_seat_get_version(seat) >= WL_SEAT_RELEASE_SINCE_VERSION) {
                wl_seat_release(seat);
            } else {
                wl_seat_destroy(seat);
            }
        }
    }

    void emit(mouse_event event) const;
    void emit(const key_event& event) const;
    void clear_focus(mouse_event_type type);
    void clear_keyboard_focus();
    key_modifiers held_modifiers() const;
    key_event make_key_event(xkb_keycode_t code, key_event_type type, bool compose);
    void release_keyboard() {
        clear_keyboard_focus();

        if (active_keyboard_layout() == this) {
            active_keyboard_layout() = nullptr;
        }

        if (compose_state) {
            xkb_compose_state_unref(std::exchange(compose_state, nullptr));
        }

        if (key_state) {
            xkb_state_unref(std::exchange(key_state, nullptr));
        }

        if (keymap) {
            xkb_keymap_unref(std::exchange(keymap, nullptr));
        }

        if (!keyboard) {
            return;
        }

        if (wl_keyboard_get_version(keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
            wl_keyboard_release(keyboard);
        } else {
            wl_keyboard_destroy(keyboard);
        }

        keyboard = nullptr;
    }
    void release_source() {
        if (source) {
            wl_data_source_destroy(std::exchange(source, nullptr));
        }

        source_formats.clear();
    }
    void release_primary_source() {
        if (primary_source) {
            zwp_primary_selection_source_v1_destroy(std::exchange(primary_source, nullptr));
        }

        primary_text.clear();
    }
    void send_text_input();
    std::string label(physical_key value) const override;
    void cancel_swipe() {
        if (auto* target = std::exchange(swipe_target, nullptr)) {
            target->send(pan_event{.phase = gesture_phase::cancel, .position = position, .delta = {}, .translation = swipe_translation, .fingers = swipe_fingers});
        }
    }
    void cancel_pinch() {
        if (auto* target = std::exchange(pinch_target, nullptr)) {
            target->send(pinch_event{.phase = gesture_phase::cancel, .position = position, .delta = {}, .scale = pinch_scale, .rotation = 0, .fingers = pinch_fingers});
        }
    }
    void cancel_touches() {
        const auto cancelled = std::exchange(contacts, {});

        for (const auto& [id, contact] : cancelled) {
            contact.target->send(touch_event{.type = touch_event_type::cancel, .id = id, .position = contact.position});
        }
    }
    void release_touch() {
        cancel_touches();

        if (!touch) {
            return;
        }

        if (wl_touch_get_version(touch) >= WL_TOUCH_RELEASE_SINCE_VERSION) {
            wl_touch_release(touch);
        } else {
            wl_touch_destroy(touch);
        }

        touch = nullptr;
    }
    void release_pointer() {
        cancel_swipe();
        cancel_pinch();

        if (swipe) {
            zwp_pointer_gesture_swipe_v1_destroy(std::exchange(swipe, nullptr));
        }

        if (pinch) {
            zwp_pointer_gesture_pinch_v1_destroy(std::exchange(pinch, nullptr));
        }

        if (cursor_shape_device) {
            wp_cursor_shape_device_v1_destroy(cursor_shape_device);
            cursor_shape_device = nullptr;
        }

        if (!pointer) {
            return;
        }

        if (wl_pointer_get_version(pointer) >= WL_POINTER_RELEASE_SINCE_VERSION) {
            wl_pointer_release(pointer);
        } else {
            wl_pointer_destroy(pointer);
        }

        pointer = nullptr;
    }
    void show_cursor(std::uint32_t serial, cursor_shape shape) {
        if (!pointer) {
            return;
        }

        if (shape == cursor_shape::hidden) {
            wl_pointer_set_cursor(pointer, serial, nullptr, 0, 0);
            return;
        }

        if (connection->cursor_shape_manager) {
            if (!cursor_shape_device) {
                cursor_shape_device = wp_cursor_shape_manager_v1_get_pointer(connection->cursor_shape_manager, pointer);
            }

            wp_cursor_shape_device_v1_set_shape(cursor_shape_device, serial, cursor_names(shape).shape);
            return;
        }

        if (!connection->shm || !connection->compositor) {
            return;
        }

        if (!cursor_theme) {
            int cursor_size = 24;

            if (const char* configured = std::getenv("XCURSOR_SIZE")) {
                const std::string_view value = configured;
                int parsed = 0;
                const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);

                if (result.ec == std::errc{} && result.ptr == value.data() + value.size() && parsed > 0) {
                    cursor_size = parsed;
                }
            }

            cursor_theme = wl_cursor_theme_load(std::getenv("XCURSOR_THEME"), cursor_size, connection->shm);
        }

        if (!cursor_theme) {
            return;
        }

        const auto names = cursor_names(shape);
        wl_cursor* cursor = wl_cursor_theme_get_cursor(cursor_theme, names.legacy);

        if (!cursor) {
            cursor = wl_cursor_theme_get_cursor(cursor_theme, names.standard);
        }

        if (!cursor || cursor->image_count == 0) {
            return;
        }

        wl_cursor_image* image = cursor->images[0];
        wl_buffer* buffer = wl_cursor_image_get_buffer(image);

        if (!buffer) {
            return;
        }

        if (!cursor_surface) {
            cursor_surface = wl_compositor_create_surface(connection->compositor);
        }

        wl_pointer_set_cursor(pointer, serial, cursor_surface, static_cast<std::int32_t>(image->hotspot_x), static_cast<std::int32_t>(image->hotspot_y));
        wl_surface_attach(cursor_surface, buffer, 0, 0);
        wl_surface_damage(cursor_surface, 0, 0, static_cast<std::int32_t>(image->width), static_cast<std::int32_t>(image->height));
        wl_surface_commit(cursor_surface);
    }
};

void set_target_cursor(wayland_display& connection, wayland_input_target& target, cursor_shape shape) {
    if (std::exchange(target.cursor, shape) == shape) {
        return;
    }

    for (auto& [name, seat] : connection.seats) {
        if (seat->focus == &target) {
            seat->show_cursor(seat->enter_serial, shape);
        }
    }
}

void forget_target(wayland_display& connection, wayland_input_target& target) {
    for (auto& [name, seat] : connection.seats) {
        if (seat->focus == &target) {
            seat->focus = nullptr;
        }

        if (seat->keyboard_focus == &target) {
            seat->keyboard_focus = nullptr;
            seat->repeating_key.reset();
        }

        if (seat->text_input_focus == &target) {
            seat->text_input_focus = nullptr;
            seat->text_input_enabled = false;
        }

        if (seat->swipe_target == &target) {
            seat->swipe_target = nullptr;
        }

        if (seat->pinch_target == &target) {
            seat->pinch_target = nullptr;
        }

        std::erase_if(seat->contacts, [&](const auto& contact) { return contact.second.target == &target; });

        if (seat->drag && seat->drag->target == &target) {
            seat->drag->target = nullptr;
        }
    }

    for (const auto& drag : connection.drops) {
        if (drag->target == &target) {
            drag->target = nullptr;
        }
    }
}

void set_target_text_input(wayland_display& connection, wayland_input_target& target, std::optional<text_input_state> state);

// A popup of a layer surface has no xdg_surface parent, and takes the layer surface instead.
std::expected<std::unique_ptr<popup_backend>, std::string> create_wayland_popup(
    const std::shared_ptr<wayland_display>& connection, xdg_surface* parent, zwlr_layer_surface_v1* layer_parent,
    wayland_input_target* parent_target, float parent_scale, native_popup_options options
);

std::expected<std::unique_ptr<child_surface_backend>, std::string> create_wayland_child(
    const std::shared_ptr<wayland_display>& connection, const surface_backend& parent, wl_surface* parent_surface
);

wayland_seat* grabbing_seat(const wayland_display& connection, const wayland_input_target* parent);
void bind_seat(wayland_display& connection, wl_registry* registry, std::uint32_t name, std::uint32_t version);
void add_seat_devices(wayland_seat& seat);
void add_pointer_gestures(wayland_seat& seat);

void handle_shm_format(void*, wl_shm*, std::uint32_t) {}

void handle_icon_size(void*, xdg_toplevel_icon_manager_v1*, std::int32_t) {}
void handle_icon_sizes_done(void*, xdg_toplevel_icon_manager_v1*) {}

constexpr xdg_toplevel_icon_manager_v1_listener icon_manager_listener = {
    .icon_size = handle_icon_size,
    .done = handle_icon_sizes_done,
};

constexpr wl_shm_listener shm_listener = {
    .format = handle_shm_format,
};

void handle_output_geometry(
    void* data, wl_output*, std::int32_t, std::int32_t, std::int32_t physical_width, std::int32_t physical_height, std::int32_t,
    const char* make, const char* model, std::int32_t transform
) {
    auto& output = *static_cast<wayland_output*>(data);
    output.physical_width = physical_width;
    output.physical_height = physical_height;
    output.make = make ? make : "";
    output.model = model ? model : "";
    output.transform = transform;
}

void handle_output_mode(void* data, wl_output*, std::uint32_t flags, std::int32_t width, std::int32_t height, std::int32_t refresh) {
    if (!(flags & WL_OUTPUT_MODE_CURRENT)) {
        return;
    }

    auto& output = *static_cast<wayland_output*>(data);
    output.mode_width = width;
    output.mode_height = height;
    output.refresh_millihertz = refresh;
}

void handle_output_done(void* data, wl_output*) {
    auto& output = *static_cast<wayland_output*>(data);
    output.connection->output_described(output);
}

void handle_output_scale(void* data, wl_output*, std::int32_t factor) {
    static_cast<wayland_output*>(data)->integer_scale = std::max(1, factor);
}

void handle_output_name(void* data, wl_output*, const char* name) {
    static_cast<wayland_output*>(data)->name = name;
}

void handle_output_description(void* data, wl_output*, const char* description) {
    static_cast<wayland_output*>(data)->description = description;
}

constexpr wl_output_listener output_listener = {
    .geometry = handle_output_geometry,
    .mode = handle_output_mode,
    .done = handle_output_done,
    .scale = handle_output_scale,
    .name = handle_output_name,
    .description = handle_output_description,
};

void handle_logical_position(void* data, zxdg_output_v1*, std::int32_t x, std::int32_t y) {
    static_cast<wayland_output*>(data)->logical_position = point{static_cast<float>(x), static_cast<float>(y)};
}

void handle_logical_size(void* data, zxdg_output_v1*, std::int32_t width, std::int32_t height) {
    static_cast<wayland_output*>(data)->logical_size = aqr::size{static_cast<float>(width), static_cast<float>(height)};
}

// From version 3, wl_output.done ends a change instead.
void handle_logical_done(void* data, zxdg_output_v1*) {
    auto& output = *static_cast<wayland_output*>(data);
    output.connection->output_described(output);
}

void handle_logical_name(void* data, zxdg_output_v1*, const char* name) {
    if (auto& output = *static_cast<wayland_output*>(data); output.name.empty()) {
        output.name = name;
    }
}

void handle_logical_description(void* data, zxdg_output_v1*, const char* description) {
    if (auto& output = *static_cast<wayland_output*>(data); output.description.empty()) {
        output.description = description;
    }
}

constexpr zxdg_output_v1_listener logical_output_listener = {
    .logical_position = handle_logical_position,
    .logical_size = handle_logical_size,
    .done = handle_logical_done,
    .name = handle_logical_name,
    .description = handle_logical_description,
};

void add_logical_output(wayland_display& connection, wayland_output& output) {
    if (!connection.output_manager || output.logical) {
        return;
    }

    output.logical = zxdg_output_manager_v1_get_xdg_output(connection.output_manager, output.output);
    zxdg_output_v1_add_listener(output.logical, &logical_output_listener, &output);
}

void bind_output(wayland_display& connection, wl_registry* registry, std::uint32_t name, std::uint32_t version) {
    auto output = std::make_unique<wayland_output>();
    output->connection = &connection;
    output->global_name = name;
    output->output = static_cast<wl_output*>(bind_global(registry, name, wl_output_interface, version, max_output_version));
    wl_output_add_listener(output->output, &output_listener, output.get());
    add_logical_output(connection, *output);
    connection.outputs.push_back(std::move(output));
}

void handle_global(void* data, wl_registry* registry, std::uint32_t name, const char* interface, std::uint32_t version) {
    auto& connection = *static_cast<wayland_display*>(data);
    const std::string_view offered = interface;

    if (offered == wl_compositor_interface.name) {
        connection.compositor = static_cast<wl_compositor*>(
            bind_global(registry, name, wl_compositor_interface, version, max_compositor_version)
        );
    } else if (offered == wl_shm_interface.name) {
        connection.shm = static_cast<wl_shm*>(bind_global(registry, name, wl_shm_interface, version, 1));
        wl_shm_add_listener(connection.shm, &shm_listener, nullptr);
    } else if (offered == wl_seat_interface.name) {
        bind_seat(connection, registry, name, version);
    } else if (offered == xdg_wm_base_interface.name) {
        connection.wm_base = static_cast<xdg_wm_base*>(
            bind_global(registry, name, xdg_wm_base_interface, version, max_wm_base_version)
        );
        xdg_wm_base_add_listener(connection.wm_base, &wm_base_listener, nullptr);
    } else if (offered == zxdg_decoration_manager_v1_interface.name) {
        connection.decoration_manager = static_cast<zxdg_decoration_manager_v1*>(
            bind_global(registry, name, zxdg_decoration_manager_v1_interface, version, max_decoration_manager_version)
        );
    } else if (offered == wp_cursor_shape_manager_v1_interface.name) {
        connection.cursor_shape_manager = static_cast<wp_cursor_shape_manager_v1*>(
            bind_global(registry, name, wp_cursor_shape_manager_v1_interface, version, max_cursor_shape_manager_version)
        );
    } else if (offered == wl_data_device_manager_interface.name) {
        connection.data_device_manager = static_cast<wl_data_device_manager*>(
            bind_global(registry, name, wl_data_device_manager_interface, version, max_data_device_manager_version)
        );

        for (auto& [seat_name, seat] : connection.seats) {
            add_seat_devices(*seat);
        }
    } else if (offered == zwp_primary_selection_device_manager_v1_interface.name) {
        connection.primary_selection_manager = static_cast<zwp_primary_selection_device_manager_v1*>(
            bind_global(registry, name, zwp_primary_selection_device_manager_v1_interface, version, max_primary_selection_manager_version)
        );

        for (auto& [seat_name, seat] : connection.seats) {
            add_seat_devices(*seat);
        }
    } else if (offered == zwp_text_input_manager_v3_interface.name) {
        connection.text_input_manager = static_cast<zwp_text_input_manager_v3*>(
            bind_global(registry, name, zwp_text_input_manager_v3_interface, version, max_text_input_manager_version)
        );

        for (auto& [seat_name, seat] : connection.seats) {
            add_seat_devices(*seat);
        }
    } else if (offered == zxdg_exporter_v2_interface.name) {
        connection.exporter = static_cast<zxdg_exporter_v2*>(
            bind_global(registry, name, zxdg_exporter_v2_interface, version, max_exporter_version)
        );
    } else if (offered == xdg_wm_dialog_v1_interface.name) {
        connection.dialog_manager = static_cast<xdg_wm_dialog_v1*>(
            bind_global(registry, name, xdg_wm_dialog_v1_interface, version, max_dialog_manager_version)
        );
    } else if (offered == xdg_toplevel_icon_manager_v1_interface.name) {
        connection.icon_manager = static_cast<xdg_toplevel_icon_manager_v1*>(
            bind_global(registry, name, xdg_toplevel_icon_manager_v1_interface, version, max_icon_manager_version)
        );
        xdg_toplevel_icon_manager_v1_add_listener(connection.icon_manager, &icon_manager_listener, nullptr);
    } else if (offered == xdg_session_manager_v1_interface.name) {
        connection.session_manager = static_cast<xdg_session_manager_v1*>(
            bind_global(registry, name, xdg_session_manager_v1_interface, version, max_session_manager_version)
        );
    } else if (offered == xdg_toplevel_tag_manager_v1_interface.name) {
        connection.tag_manager = static_cast<xdg_toplevel_tag_manager_v1*>(
            bind_global(registry, name, xdg_toplevel_tag_manager_v1_interface, version, max_tag_manager_version)
        );
    } else if (offered == xdg_toplevel_drag_manager_v1_interface.name) {
        connection.toplevel_drag_manager = static_cast<xdg_toplevel_drag_manager_v1*>(
            bind_global(registry, name, xdg_toplevel_drag_manager_v1_interface, version, max_toplevel_drag_manager_version)
        );
    } else if (offered == wl_subcompositor_interface.name) {
        connection.subcompositor = static_cast<wl_subcompositor*>(
            bind_global(registry, name, wl_subcompositor_interface, version, max_subcompositor_version)
        );
    } else if (offered == wp_viewporter_interface.name) {
        connection.viewporter = static_cast<wp_viewporter*>(
            bind_global(registry, name, wp_viewporter_interface, version, max_viewporter_version)
        );
    } else if (offered == wp_fractional_scale_manager_v1_interface.name) {
        connection.fractional_scale_manager = static_cast<wp_fractional_scale_manager_v1*>(
            bind_global(registry, name, wp_fractional_scale_manager_v1_interface, version, max_fractional_scale_manager_version)
        );
    } else if (offered == xdg_activation_v1_interface.name) {
        connection.activation = static_cast<xdg_activation_v1*>(
            bind_global(registry, name, xdg_activation_v1_interface, version, max_activation_version)
        );
    } else if (offered == wl_output_interface.name) {
        bind_output(connection, registry, name, version);
    } else if (offered == zwlr_layer_shell_v1_interface.name) {
        connection.layer_shell = static_cast<zwlr_layer_shell_v1*>(
            bind_global(registry, name, zwlr_layer_shell_v1_interface, version, max_layer_shell_version)
        );
    } else if (offered == zxdg_output_manager_v1_interface.name) {
        connection.output_manager = static_cast<zxdg_output_manager_v1*>(
            bind_global(registry, name, zxdg_output_manager_v1_interface, version, max_output_manager_version)
        );

        for (const auto& output : connection.outputs) {
            add_logical_output(connection, *output);
        }
    } else if (offered == zwp_pointer_gestures_v1_interface.name) {
        connection.pointer_gestures = static_cast<zwp_pointer_gestures_v1*>(
            bind_global(registry, name, zwp_pointer_gestures_v1_interface, version, max_pointer_gestures_version)
        );

        for (auto& [seat_name, seat] : connection.seats) {
            add_pointer_gestures(*seat);
        }
    }
}

void handle_global_remove(void* data, wl_registry*, std::uint32_t name) {
    auto& connection = *static_cast<wayland_display*>(data);

    if (const auto found = connection.seats.find(name); found != connection.seats.end()) {
        found->second->clear_focus(mouse_event_type::cancel);
        found->second->clear_keyboard_focus();
        found->second->cancel_swipe();
        found->second->cancel_pinch();
        found->second->cancel_touches();
        connection.seats.erase(found);
    }

    connection.remove_output(name);
}

constexpr wl_registry_listener registry_listener = {
    .global = handle_global,
    .global_remove = handle_global_remove,
};

struct surface_scaling {
    wp_viewport* viewport = nullptr;
    wp_fractional_scale_v1* fractional = nullptr;
    int preferred_integer = 1;
    std::uint32_t preferred_fraction = 0;
    int applied_buffer_scale = 0;
    std::optional<std::pair<int, int>> applied_destination;

    surface_scaling() = default;
    surface_scaling(const surface_scaling&) = delete;
    surface_scaling& operator=(const surface_scaling&) = delete;
    ~surface_scaling() { release(); }

    // Wayland scale objects must be destroyed before their surface.
    void release() {
        if (fractional) {
            wp_fractional_scale_v1_destroy(std::exchange(fractional, nullptr));
        }

        if (viewport) {
            wp_viewport_destroy(std::exchange(viewport, nullptr));
        }
    }

    bool fractional_buffers() const { return fractional && preferred_fraction > 0; }

    float scale() const {
        return fractional_buffers() ? static_cast<float>(preferred_fraction) / 120.0f : static_cast<float>(preferred_integer);
    }

    void start(const wayland_display& connection, wl_surface* surface, float initial) {
        preferred_integer = std::max(1, static_cast<int>(std::lround(initial)));

        if (!connection.fractional_scale_manager || !connection.viewporter) {
            return;
        }

        viewport = wp_viewporter_get_viewport(connection.viewporter, surface);
        fractional = wp_fractional_scale_manager_v1_get_fractional_scale(connection.fractional_scale_manager, surface);
        preferred_fraction = static_cast<std::uint32_t>(std::lround(initial * 120.0f));
    }

    void apply(wl_surface* surface, aqr::size logical) {
        const int buffer_scale = fractional_buffers() ? 1 : preferred_integer;

        if (buffer_scale != applied_buffer_scale) {
            wl_surface_set_buffer_scale(surface, buffer_scale);
            applied_buffer_scale = buffer_scale;
        }

        if (!viewport) {
            return;
        }

        // A destination of -1 leaves surface size under buffer scale control.
        const auto whole = [](float length) { return std::max(1, static_cast<int>(std::lround(length))); };
        const auto destination = fractional_buffers() ? std::pair{whole(logical.width), whole(logical.height)} : std::pair{-1, -1};

        if (destination == applied_destination) {
            return;
        }

        wp_viewport_set_destination(viewport, destination.first, destination.second);
        applied_destination = destination;
    }
};

class wayland_software_surface final : public software_surface_backend {
public:
    wayland_software_surface(std::shared_ptr<wayland_display> connection, wl_surface* surface, bool alpha)
        : connection_(std::move(connection)), surface_(surface), alpha_(alpha) {
        for (auto& slot : slots_) {
            slot.owner = this;
        }
    }
    ~wayland_software_surface() override {
        for (auto& slot : slots_) {
            release(slot);
        }
    }
    void on_ready(std::function<void()> handler) override { ready_ = std::move(handler); }
    std::expected<std::optional<software_buffer>, std::string> acquire(int width, int height) override {
        if (width <= 0 || height <= 0 || width > std::numeric_limits<std::int32_t>::max() / 4 / height) {
            return std::unexpected("The shared-memory buffer is too large.");
        }
        for (auto& slot : slots_) {
            if (slot.busy) {
                continue;
            }
            if (slot.width != width || slot.height != height) {
                release(slot);
                const std::size_t bytes = static_cast<std::size_t>(width) * height * 4;
                const int fd = memfd_create("aqr-frame", MFD_CLOEXEC);
                if (fd < 0) {
                    return std::unexpected("Cannot create shared memory.");
                }
                if (ftruncate(fd, static_cast<off_t>(bytes)) != 0) {
                    close(fd);
                    return std::unexpected("Cannot resize shared memory.");
                }
                void* pixels = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                if (pixels == MAP_FAILED) {
                    close(fd);
                    return std::unexpected("Cannot map shared memory.");
                }
                auto* pool = wl_shm_create_pool(connection_->shm, fd, static_cast<std::int32_t>(bytes));
                close(fd);
                slot.buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, alpha_ ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
                wl_shm_pool_destroy(pool);
                slot.pixels = {static_cast<std::uint8_t*>(pixels), bytes};
                slot.width = width;
                slot.height = height;
                static constexpr wl_buffer_listener listener{.release = [](void* data, wl_buffer*) {
                    auto& slot = *static_cast<buffer_slot*>(data);
                    slot.busy = false;
                    if (slot.owner->ready_) {
                        invoke_callback(slot.owner->ready_);
                    }
                }};
                wl_buffer_add_listener(slot.buffer, &listener, &slot);
            }
            acquired_ = &slot;
            return software_buffer{width, height, static_cast<std::size_t>(width) * 4, slot.pixels, true};
        }
        return std::optional<software_buffer>{};
    }
    std::expected<void, std::string> submit() override {
        auto& slot = *acquired_;
        wl_surface_attach(surface_, slot.buffer, 0, 0);
        if (wl_surface_get_version(surface_) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION) {
            wl_surface_damage_buffer(surface_, 0, 0, slot.width, slot.height);
        } else {
            wl_surface_damage(surface_, 0, 0, std::numeric_limits<std::int32_t>::max(), std::numeric_limits<std::int32_t>::max());
        }
        slot.busy = true;
        acquired_ = nullptr;
        wl_surface_commit(surface_);
        return {};
    }

private:
    struct buffer_slot {
        wayland_software_surface* owner = nullptr;
        wl_buffer* buffer = nullptr;
        std::span<std::uint8_t> pixels;
        int width = 0, height = 0;
        bool busy = false;
    };
    static void release(buffer_slot& slot) {
        if (slot.buffer) {
            wl_buffer_destroy(std::exchange(slot.buffer, nullptr));
        }
        if (!slot.pixels.empty()) {
            munmap(slot.pixels.data(), slot.pixels.size());
            slot.pixels = {};
        }
        slot.width = slot.height = 0;
    }
    std::shared_ptr<wayland_display> connection_;
    wl_surface* surface_;
    bool alpha_;
    std::array<buffer_slot, 3> slots_;
    buffer_slot* acquired_ = nullptr;
    std::function<void()> ready_;
};

class wayland_top_level : public wayland_input_target {
public:
    std::vector<wl_output*> entered_outputs;

    virtual void send_monitors(std::vector<std::string> names) const = 0;

protected:
    ~wayland_top_level() = default;
};

template <class Interface, class Options>
class wayland_shell_surface : public Interface, public wayland_top_level {
public:
    std::shared_ptr<wayland_display> connection;
    Options options;

    wl_surface* surface = nullptr;
    wl_callback* frame_callback = nullptr;
    xdg_activation_token_v1* activation_token = nullptr;
    aqr::size current_size;
    aqr::size pending_size;
    surface_scaling scaling;
    bool is_configured = false;

    wayland_shell_surface() = default;
    wayland_shell_surface(const wayland_shell_surface&) = delete;
    wayland_shell_surface& operator=(const wayland_shell_surface&) = delete;

    ~wayland_shell_surface() override {
        if (connection) {
            forget_target(*connection, *this);
            connection->windows.erase(surface);
            connection->input_targets.erase(surface);
        }

        if (frame_callback) {
            wl_callback_destroy(frame_callback);
        }

        if (activation_token) {
            xdg_activation_token_v1_destroy(activation_token);
        }

        scaling.release();

        if (surface) {
            wl_surface_destroy(surface);
        }

        if (connection) {
            wl_display_flush(connection->display);
        }
    }

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return current_size; }
    float scale() const override { return scaling.scale(); }
    void set_buffer_scale(float) override { scaling.apply(surface, current_size); }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override {
        if (!connection->shm) {
            return std::unexpected("The compositor has no shared-memory interface.");
        }
        return std::make_unique<wayland_software_surface>(connection, surface, alpha);
    }
    void request_frame() override;
    void set_cursor(cursor_shape shape) override { set_target_cursor(*connection, *this, shape); }
    void set_clipboard(std::vector<clipboard_format> formats) override;
    bool start_drag(native_drag drag) override;
    std::vector<std::string> clipboard_mime_types() const override;
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) override;
    void set_primary_selection_text(std::string text) override;
    void request_primary_selection_text(std::function<void(std::string)> on_text) override;
    void set_text_input(std::optional<text_input_state> state) override { set_target_text_input(*connection, *this, std::move(state)); }
    void activate() override;
    native_handles handles() const override { return wayland_handles{connection->display, surface}; }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override {
        return create_wayland_child(connection, *this, surface);
    }

    void send(const mouse_event& event) override { send_to(options, event); }
    void send(const key_event& event) override { send_to(options, event); }
    void send(const text_input_event& event) override { send_to(options, event); }
    void send(const touch_event& event) override { send_to(options, event); }
    void send(const pan_event& event) override { send_to(options, event); }
    void send(const pinch_event& event) override { send_to(options, event); }
    std::optional<drop_answer> send_drop(const drop_event& event) noexcept override { return options.on_drop ? options.on_drop(event) : std::nullopt; }
    void send_focus(bool focused) override {
        if (options.on_focus) {
            invoke_callback(options.on_focus, focused);
        }
    }
    void send_monitors(std::vector<std::string> names) const override {
        if (options.on_monitors) {
            invoke_callback(options.on_monitors, std::move(names));
        }
    }

    template <class Device>
    wayland_seat* selection_seat(Device* wayland_seat::* device) const {
        wayland_seat* fallback = nullptr;

        for (auto& [name, seat] : connection->seats) {
            if (!(seat.get()->*device)) {
                continue;
            }

            if (seat->keyboard_focus == this) {
                return seat.get();
            }

            if (!fallback) {
                fallback = seat.get();
            }
        }

        return fallback;
    }

protected:
    virtual void carry_with(wayland_drag_source&, const wayland_seat&) {}
};

class wayland_window final : public wayland_shell_surface<window_backend, native_window_options> {
public:
    xdg_surface* shell_surface = nullptr;
    xdg_toplevel* toplevel = nullptr;
    zxdg_toplevel_decoration_v1* decoration = nullptr;
    zxdg_exported_v2* exported = nullptr;
    xdg_dialog_v1* dialog = nullptr;
    xdg_toplevel_session_v1* toplevel_session = nullptr;
    wayland_session* session = nullptr;
    window_state current_state;
    window_state pending_state;
    bool tiled = false;
    bool pending_tiled = false;
    window_actions offered_actions;
    aqr::size floating_size;
    std::string exported_handle;

    wayland_window() = default;

    ~wayland_window() override {
        if (connection && connection->drag_source && connection->drag_source->carried == this) {
            connection->drag_source->carried = nullptr;
        }

        if (decoration) {
            zxdg_toplevel_decoration_v1_destroy(decoration);
        }

        if (exported) {
            zxdg_exported_v2_destroy(exported);
        }

        if (dialog) {
            xdg_dialog_v1_destroy(dialog);
        }

        if (toplevel) {
            xdg_toplevel_destroy(toplevel);
        }

        // KWin forgets placement if the toplevel leaves its session before destruction.
        if (toplevel_session) {
            xdg_toplevel_session_v1_destroy(toplevel_session);
            session->names.erase(options.session_name);
        }

        if (shell_surface) {
            xdg_surface_destroy(shell_surface);
        }
    }

    void set_title(const std::string& title) override {
        options.title = title;
        xdg_toplevel_set_title(toplevel, title.c_str());
    }

    void set_size_limits(aqr::size min, aqr::size max) override {
        // The compositor rejects a minimum size above the maximum size.
        const auto limit = [](float low, float high) {
            const auto upper = static_cast<std::int32_t>(high);
            auto lower = static_cast<std::int32_t>(std::ceil(low));

            if (upper > 0) {
                lower = std::min(lower, upper);
            }

            return std::pair{lower, upper};
        };
        const auto [min_width, max_width] = limit(min.width, max.width);
        const auto [min_height, max_height] = limit(min.height, max.height);
        xdg_toplevel_set_min_size(toplevel, min_width, min_height);
        xdg_toplevel_set_max_size(toplevel, max_width, max_height);
    }

    bool resize(aqr::size size) override {
        if (!is_configured || current_state.maximized || current_state.fullscreen || tiled) {
            return false;
        }

        current_size = floating_size = size;
        return true;
    }

    bool carries_windows() const override { return connection && connection->toplevel_drag_manager; }
    void set_decorations(bool decorations) override {
        if (!decoration || decorations == options.decorations) {
            return;
        }

        options.decorations = decorations;
        zxdg_toplevel_decoration_v1_set_mode(
            decoration, decorations ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE : ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
        );
        wl_display_flush(connection->display);
    }
    bool server_decorated() const override { return current_state.server_decorated; }
    void set_maximized(bool maximized) override {
        if (maximized) {
            xdg_toplevel_set_maximized(toplevel);
        } else {
            xdg_toplevel_unset_maximized(toplevel);
        }

        wl_display_flush(connection->display);
    }
    void set_fullscreen(bool fullscreen, const std::string& monitor) override {
        if (fullscreen) {
            xdg_toplevel_set_fullscreen(toplevel, connection->find_output(monitor));
        } else {
            xdg_toplevel_unset_fullscreen(toplevel);
        }

        wl_display_flush(connection->display);
    }
    void minimize() override {
        xdg_toplevel_set_minimized(toplevel);
        wl_display_flush(connection->display);
    }
    window_state state() const override { return current_state; }
    window_actions actions() const override { return offered_actions; }
    void begin_move() override;
    void begin_resize(window_edge edge) override;
    void show_window_menu(point position) override;
    void set_icon(int width, int height, std::span<const std::uint8_t> rgba) override;
    std::string portal_identifier() const override { return exported_handle.empty() ? std::string() : "wayland:" + exported_handle; }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override {
        return create_wayland_popup(connection, shell_surface, nullptr, this, scaling.scale(), std::move(popup_options));
    }

protected:
    void carry_with(wayland_drag_source& dragged, const wayland_seat& seat) override {
        if (options.follow_drag && toplevel) {
            xdg_toplevel_drag_v1_attach(dragged.toplevel_drag, toplevel, static_cast<std::int32_t>(seat.position.x), static_cast<std::int32_t>(seat.position.y));
            dragged.carried = this;
        }
    }
};

class wayland_popup final : public popup_backend, public wayland_input_target {
public:
    std::shared_ptr<wayland_display> connection;
    native_popup_options options;

    wl_surface* surface = nullptr;
    xdg_surface* shell_surface = nullptr;
    xdg_popup* popup = nullptr;
    wl_callback* frame_callback = nullptr;

    aqr::size current_size;
    aqr::size pending_size;
    point placed;
    surface_scaling scaling;
    bool is_configured = false;
    std::uint32_t reposition_token = 0;

    wayland_popup() = default;
    wayland_popup(const wayland_popup&) = delete;
    wayland_popup& operator=(const wayland_popup&) = delete;

    ~wayland_popup() override {
        if (connection) {
            forget_target(*connection, *this);
            connection->input_targets.erase(surface);
        }

        if (frame_callback) {
            wl_callback_destroy(frame_callback);
        }

        if (popup) {
            xdg_popup_destroy(popup);
        }

        if (shell_surface) {
            xdg_surface_destroy(shell_surface);
        }

        scaling.release();

        if (surface) {
            wl_surface_destroy(surface);
        }

        if (connection) {
            wl_display_flush(connection->display);
        }
    }

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return current_size; }
    point position() const override { return placed; }
    float scale() const override { return scaling.scale(); }
    void set_buffer_scale(float) override { scaling.apply(surface, current_size); }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override {
        if (!connection->shm) {
            return std::unexpected("The compositor has no shared-memory interface.");
        }
        return std::make_unique<wayland_software_surface>(connection, surface, alpha);
    }
    void request_frame() override;
    void set_cursor(cursor_shape shape) override { set_target_cursor(*connection, *this, shape); }
    native_handles handles() const override { return wayland_handles{connection->display, surface}; }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override {
        return create_wayland_popup(connection, shell_surface, nullptr, this, scaling.scale(), std::move(popup_options));
    }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override {
        return create_wayland_child(connection, *this, surface);
    }
    void reposition(rect anchor, point offset, aqr::size size) override;
    void set_text_input(std::optional<text_input_state> state) override { set_target_text_input(*connection, *this, std::move(state)); }

    void send(const mouse_event& event) override { send_to(options, event); }
    void send(const key_event& event) override { send_to(options, event); }
    void send(const text_input_event& event) override { send_to(options, event); }
    void send(const touch_event& event) override { send_to(options, event); }
    void send(const pan_event& event) override { send_to(options, event); }
    void send(const pinch_event& event) override { send_to(options, event); }
    std::optional<drop_answer> send_drop(const drop_event&) override { return std::nullopt; }
    void send_focus(bool focused) override {
        if (options.on_focus) {
            invoke_callback(options.on_focus, focused);
        }
    }

    xdg_positioner* make_positioner(rect anchor, aqr::size size) const;
};

class wayland_child final : public child_surface_backend {
public:
    std::shared_ptr<wayland_display> connection;
    const surface_backend* parent = nullptr;
    wl_surface* parent_surface = nullptr;

    wl_surface* surface = nullptr;
    // Wayland hides a subsurface when its role object is destroyed.
    wl_subsurface* subsurface = nullptr;
    bool synchronized = false;
    wp_viewport* viewport = nullptr;
    std::optional<std::pair<int, int>> destination;

    wayland_child() = default;
    wayland_child(const wayland_child&) = delete;
    wayland_child& operator=(const wayland_child&) = delete;

    ~wayland_child() override {
        if (viewport) {
            wp_viewport_destroy(viewport);
        }

        if (subsurface) {
            wl_subsurface_destroy(subsurface);
        }

        if (surface) {
            wl_surface_destroy(surface);
        }

        if (connection) {
            wl_display_flush(connection->display);
        }
    }

    native_handles handles() const override { return wayland_handles{connection->display, surface}; }
    float scale() const override { return viewport ? parent->scale() : 1.0f; }
    void place(rect bounds) override;
    void hide() override {
        if (!subsurface) {
            return;
        }

        wl_subsurface_destroy(std::exchange(subsurface, nullptr));
        synchronized = false;
        wl_display_flush(connection->display);
    }
    void parent_presented() override {
        if (!subsurface || !synchronized) {
            return;
        }

        wl_subsurface_set_desync(subsurface);
        synchronized = false;
        wl_display_flush(connection->display);
    }
};

void wayland_child::place(rect bounds) {
    const auto left = static_cast<int>(std::lround(bounds.x));
    const auto top = static_cast<int>(std::lround(bounds.y));
    const auto width = static_cast<int>(std::lround(bounds.x + bounds.width)) - left;
    const auto height = static_cast<int>(std::lround(bounds.y + bounds.height)) - top;

    // The viewport rejects an empty destination.
    if (width <= 0 || height <= 0) {
        hide();
        return;
    }

    // A new subsurface starts synchronized with its parent.
    if (!subsurface) {
        subsurface = wl_subcompositor_get_subsurface(connection->subcompositor, surface, parent_surface);
        synchronized = true;
    }

    wl_subsurface_set_position(subsurface, left, top);

    if (viewport && destination != std::pair{width, height}) {
        // Wayland does not clip subsurfaces to their parents. Immediate size changes can extend
        // beyond the parent before its next commit.
        if (!synchronized) {
            wl_subsurface_set_sync(subsurface);
            synchronized = true;
        }

        destination = std::pair{width, height};
        wp_viewport_set_destination(viewport, width, height);
        wl_surface_commit(surface);
    }

    wl_display_flush(connection->display);
}

std::expected<std::unique_ptr<child_surface_backend>, std::string> create_wayland_child(
    const std::shared_ptr<wayland_display>& connection, const surface_backend& parent, wl_surface* parent_surface
) {
    if (wl_display_get_error(connection->display) != 0) {
        return std::unexpected(connection_error(connection->display));
    }

    if (!connection->subcompositor) {
        return std::unexpected("The Wayland compositor doesn't offer wl_subcompositor");
    }

    auto child = std::make_unique<wayland_child>();
    child->connection = connection;
    child->parent = &parent;
    child->parent_surface = parent_surface;
    child->surface = wl_compositor_create_surface(connection->compositor);
    wl_region* region = wl_compositor_create_region(connection->compositor);
    wl_surface_set_input_region(child->surface, region);
    wl_region_destroy(region);

    if (connection->viewporter) {
        child->viewport = wp_viewporter_get_viewport(connection->viewporter, child->surface);
    }

    wl_surface_commit(child->surface);
    wl_display_flush(connection->display);
    return child;
}

std::vector<monitor> wayland_display::monitors() const {
    std::vector<monitor> listed;

    for (const auto& output : outputs) {
        if (output->described) {
            listed.push_back(output->describe());
        }
    }

    return listed;
}

wl_output* wayland_display::find_output(const std::string& name) const {
    if (name.empty()) {
        return nullptr;
    }

    const auto found = std::ranges::find_if(outputs, [&name](const auto& output) { return output->described && output->describe().name == name; });
    return found != outputs.end() ? (*found)->output : nullptr;
}

void wayland_display::report_monitors(const wayland_top_level& window) const {
    std::vector<std::string> names;

    for (const auto* entered : window.entered_outputs) {
        const auto found = std::ranges::find(outputs, entered, [](const auto& output) { return output->output; });

        if (found != outputs.end() && (*found)->described) {
            names.push_back((*found)->describe().name);
        }
    }

    window.send_monitors(std::move(names));
}

void wayland_display::output_described(wayland_output& output) {
    output.described = true;

    for (const auto& [surface, window] : windows) {
        if (std::ranges::contains(window->entered_outputs, output.output)) {
            report_monitors(*window);
        }
    }

    if (on_monitors) {
        invoke_callback(on_monitors);
    }
}

void wayland_display::remove_output(std::uint32_t global_name) {
    const auto found = std::ranges::find(outputs, global_name, [](const auto& output) { return output->global_name; });

    if (found == outputs.end()) {
        return;
    }

    const auto removed = std::move(*found);
    outputs.erase(found);

    for (const auto& [surface, window] : windows) {
        if (std::erase(window->entered_outputs, removed->output) > 0) {
            report_monitors(*window);
        }
    }

    if (removed->described && on_monitors) {
        invoke_callback(on_monitors);
    }
}

wayland_display::~wayland_display() {
    seats.clear();
    drops.clear();
    drag_source.reset();
    outputs.clear();

    if (output_manager) {
        zxdg_output_manager_v1_destroy(output_manager);
    }

    for (const auto& read : clipboard_reads) {
        close(read.fd);
    }

    for (const auto& send : clipboard_sends) {
        close(send.fd);
    }

    for (const auto& write : clipboard_writes) {
        close(write.fd);
    }

    if (compose_table) {
        xkb_compose_table_unref(compose_table);
    }

    if (keyboard_context) {
        xkb_context_unref(keyboard_context);
    }

    if (text_input_manager) {
        zwp_text_input_manager_v3_destroy(text_input_manager);
    }

    if (pointer_gestures) {
        zwp_pointer_gestures_v1_destroy(pointer_gestures);
    }

    if (exporter) {
        zxdg_exporter_v2_destroy(exporter);
    }

    if (activation) {
        xdg_activation_v1_destroy(activation);
    }

    if (icon_manager) {
        xdg_toplevel_icon_manager_v1_destroy(icon_manager);
    }

    sessions.clear();

    if (session_manager) {
        xdg_session_manager_v1_destroy(session_manager);
    }

    if (tag_manager) {
        xdg_toplevel_tag_manager_v1_destroy(tag_manager);
    }

    if (toplevel_drag_manager) {
        xdg_toplevel_drag_manager_v1_destroy(toplevel_drag_manager);
    }

    if (dialog_manager) {
        xdg_wm_dialog_v1_destroy(dialog_manager);
    }

    if (primary_selection_manager) {
        zwp_primary_selection_device_manager_v1_destroy(primary_selection_manager);
    }

    if (data_device_manager) {
        if (wl_data_device_manager_get_version(data_device_manager) >= WL_DATA_DEVICE_MANAGER_RELEASE_SINCE_VERSION) {
            wl_data_device_manager_release(data_device_manager);
        } else {
            wl_data_device_manager_destroy(data_device_manager);
        }
    }

    if (cursor_shape_manager) {
        wp_cursor_shape_manager_v1_destroy(cursor_shape_manager);
    }

    if (decoration_manager) {
        zxdg_decoration_manager_v1_destroy(decoration_manager);
    }

    if (fractional_scale_manager) {
        wp_fractional_scale_manager_v1_destroy(fractional_scale_manager);
    }

    if (viewporter) {
        wp_viewporter_destroy(viewporter);
    }

    if (subcompositor) {
        wl_subcompositor_destroy(subcompositor);
    }

    if (layer_shell) {
        if (zwlr_layer_shell_v1_get_version(layer_shell) >= ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION) {
            zwlr_layer_shell_v1_destroy(layer_shell);
        } else {
            wl_proxy_destroy(reinterpret_cast<wl_proxy*>(layer_shell));
        }
    }

    if (wm_base) {
        xdg_wm_base_destroy(wm_base);
    }

    if (shm) {
        wl_shm_destroy(shm);
    }

    if (compositor) {
        wl_compositor_destroy(compositor);
    }

    if (registry) {
        wl_registry_destroy(registry);
    }

    if (display) {
        wl_display_disconnect(display);
    }
}

key_modifiers wayland_seat::held_modifiers() const {
    return xkb_modifiers(key_state);
}

void wayland_seat::emit(mouse_event event) const {
    event.modifiers = held_modifiers();

    if (focus) {
        focus->send(event);
    }
}

void wayland_seat::emit(const key_event& event) const {
    if (keyboard_focus) {
        keyboard_focus->send(event);
    }
}

void wayland_seat::clear_keyboard_focus() {
    repeating_key.reset();

    if (compose_state) {
        xkb_compose_state_reset(compose_state);
    }

    wayland_input_target* previous = std::exchange(keyboard_focus, nullptr);

    if (previous) {
        previous->send_focus(false);
    }
}

std::string wayland_seat::label(physical_key value) const {
    if (!keymap || !key_state || value == physical_key::unidentified) {
        return {};
    }

    for (std::uint32_t candidate = 1; candidate <= KEY_MAX; ++candidate) {
        if (physical_key_from_evdev(candidate) == value) {
            return xkb_key_label(keymap, key_state, candidate + 8);
        }
    }

    return {};
}

key_event wayland_seat::make_key_event(xkb_keycode_t code, key_event_type type, bool compose) {
    const std::uint32_t native = code - 8;
    return xkb_key_event(keymap, key_state, compose ? compose_state : nullptr, code, type, physical_key_from_evdev(native), native);
}

std::optional<std::chrono::steady_clock::time_point> wayland_display::next_repeat() const {
    std::optional<std::chrono::steady_clock::time_point> earliest;

    for (const auto& [name, seat] : seats) {
        if (seat->repeating_key && (!earliest || seat->next_repeat < *earliest)) {
            earliest = seat->next_repeat;
        }
    }

    return earliest;
}

void wayland_display::repeat_keys() {
    const auto now = std::chrono::steady_clock::now();

    for (auto& [name, seat] : seats) {
        if (!seat->repeating_key || !seat->key_state || now < seat->next_repeat) {
            continue;
        }

        const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)) / seat->repeat_rate;
        seat->next_repeat = std::max(seat->next_repeat + interval, now);
        seat->emit(seat->make_key_event(*seat->repeating_key, key_event_type::repeat, false));
    }
}

void wayland_display::read_offer(const wayland_offer* offer, const std::string* owned_text, std::function<void(std::string)> on_text) {
    if (owned_text) {
        on_text(*owned_text);
        return;
    }

    const char* mime_type = offer ? offer->text_mime_type() : nullptr;

    if (!mime_type) {
        on_text({});
        return;
    }

    receive(*offer, mime_type, std::move(on_text));
}

void wayland_display::receive(const wayland_offer& offer, const char* mime_type, std::function<void(std::string)> on_data) {
    if (drag_source && offer.offers(drag_source->marker)) {
        const auto* format = find_format(drag_source->formats, mime_type);
        const auto data = format ? invoke_callback(format->data) : std::vector<std::byte>();
        on_data(std::string(reinterpret_cast<const char*>(data.data()), data.size()));
        return;
    }

    std::array<int, 2> fds{};

    if (pipe2(fds.data(), O_CLOEXEC | O_NONBLOCK) != 0) {
        on_data({});
        return;
    }

    offer.receive(mime_type, fds[1]);
    close(fds[1]);
    clipboard_reads.push_back({.fd = fds[0], .text = {}, .on_text = std::move(on_data)});
    wl_display_flush(display);
}

std::uint32_t wayland_actions(drop_action actions) {
    std::uint32_t result = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;

    if ((actions & drop_action::copy) != drop_action::none) {
        result |= WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
    }

    if ((actions & drop_action::move) != drop_action::none) {
        result |= WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE;
    }

    return result;
}

drop_action drop_actions_of(std::uint32_t actions) {
    auto result = drop_action::none;

    if ((actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) != 0) {
        result = result | drop_action::copy;
    }

    if ((actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) != 0) {
        result = result | drop_action::move;
    }

    return result;
}

bool is_drag_marker(std::string_view mime_type) {
    return mime_type.starts_with(drag_marker_prefix);
}

bool negotiates_actions(const wayland_drag& drag) {
    return wl_data_offer_get_version(drag.data_offer) >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION;
}

const char* drop_type(const wayland_drag& drag) {
    if (drag.files) {
        return drag.offer->offers(uri_list_type) ? uri_list_type : portal_files_type;
    }

    return drag.mime_types.empty() ? nullptr : drag.mime_types.front().c_str();
}

drop_event drag_event(const wayland_drag& drag, drop_phase phase) {
    const bool negotiated = negotiates_actions(drag);
    const auto fallback = drag.accepted ? drop_action::copy : drop_action::none;
    return {
        .phase = phase,
        .position = drag.position,
        .mime_types = drag.mime_types,
        .files = drag.files,
        .paths = drag.paths,
        .actions = negotiated ? drop_actions_of(drag.offer->source_actions) : drop_action::copy,
        .action = negotiated ? drop_actions_of(drag.offer->action) : fallback,
        .request = {},
    };
}

void answer_drag(wayland_drag& drag, std::optional<drop_answer> answer) {
    const auto actions = answer ? wayland_actions(answer->actions) : std::uint32_t{WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE};
    drag.accepted = answer && drop_type(drag) && (!negotiates_actions(drag) || actions != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
    wl_data_offer_accept(drag.data_offer, drag.serial, drag.accepted ? drop_type(drag) : nullptr);

    if (!negotiates_actions(drag)) {
        return;
    }

    if (!drag.accepted) {
        wl_data_offer_set_actions(drag.data_offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
        return;
    }

    // The preferred action must be a single one of the actions.
    auto preferred = wayland_actions(answer->preferred) & actions;

    if (preferred != WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY && preferred != WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) {
        preferred = (actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) != 0 ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE;
    }

    wl_data_offer_set_actions(drag.data_offer, actions, preferred);
}

void send_drag(wayland_drag& drag, drop_phase phase) {
    answer_drag(drag, drag.target ? drag.target->send_drop(drag_event(drag, phase)) : std::nullopt);
}

void list_drag(wayland_drag& drag) {
    drag.listed = true;
    send_drag(drag, drop_phase::enter);
}

std::optional<std::chrono::steady_clock::time_point> wayland_display::next_listing() const {
    std::optional<std::chrono::steady_clock::time_point> next;

    for (const auto& [name, seat] : seats) {
        if (seat->drag && !seat->drag->listed && (!next || seat->drag->listing_deadline < *next)) {
            next = seat->drag->listing_deadline;
        }
    }

    return next;
}

void wayland_display::list_late_drags() {
    const auto now = std::chrono::steady_clock::now();

    for (const auto& [name, seat] : seats) {
        if (const auto drag = seat->drag; drag && !drag->listed && drag->listing_deadline <= now) {
            list_drag(*drag);
        }
    }
}

void wayland_display::read_file_list(const std::shared_ptr<wayland_drag>& drag) {
    drag->listing = true;
    drag->listing_deadline = std::chrono::steady_clock::now() + drag_listing_time;
    receive(*drag->offer, uri_list_type, [this, weak = std::weak_ptr(drag)](std::string list) {
        const auto read = weak.lock();

        if (!read) {
            return;
        }

        read->listing = false;
        read->paths = paths_from_uri_list(list);

        if (read->dropped) {
            finish_drop(*read, std::move(read->paths));
        } else if (!read->listed) {
            list_drag(*read);
        }
    });
}

void wayland_display::drop(std::shared_ptr<wayland_drag> drag) {
    drops.push_back(drag);

    if (drag->offer->offers(portal_files_type) && (sandboxed() || !drag->offer->offers(uri_list_type))) {
        retrieve_portal_files(drag);
    } else if (drag->listing) {
        drag->dropped = true;
    } else {
        finish_drop(*drag, std::move(drag->paths));
    }
}

void wayland_display::retrieve_portal_files(const std::shared_ptr<wayland_drag>& drag) {
    receive(*drag->offer, portal_files_type, [this, weak = std::weak_ptr(drag)](std::string key) {
        const auto read = weak.lock();

        if (!read) {
            return;
        }

        while (key.ends_with('\0')) {
            key.pop_back();
        }

        if (!file_transfers && !file_transfers_failed) {
            auto connected = connect_file_dialogs();
            file_transfers_failed = !connected;

            if (connected) {
                file_transfers = *std::move(connected);
            }
        }

        if (key.empty() || !file_transfers) {
            finish_drop(*read, std::move(read->paths));
            return;
        }

        file_transfers->retrieve_files(key, [this, weak](std::vector<std::filesystem::path> paths) {
            if (const auto retrieved = weak.lock()) {
                finish_drop(*retrieved, paths.empty() ? std::move(retrieved->paths) : std::move(paths));
            }
        });
    });
}

void wayland_display::finish_drop(wayland_drag& drag, std::vector<std::filesystem::path> paths) {
    const auto found = std::ranges::find_if(drops, [&](const auto& entry) { return entry.get() == &drag; });

    if (found == drops.end()) {
        return;
    }

    const auto kept = *found;
    drag.paths = std::move(paths);

    if (!drag.target) {
        settle_drop(drag);
        return;
    }

    auto event = drag_event(drag, drop_phase::drop);
    const auto open = std::make_shared<bool>(true);
    event.request = [this, weak = std::weak_ptr(kept), open](std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
        detail::require(*open, "Drop data must be requested during the drop callback");
        detail::require(static_cast<bool>(on_data), "A drop request needs a callback");

        if (const auto requested = weak.lock()) {
            request_drop(requested, mime_type, std::move(on_data));
        }
    };

    drag.delivering = true;

    drag.taken = drag.target->send_drop(event).has_value();

    *open = false;
    drag.delivering = false;
    settle_drop(drag);
}

void wayland_display::request_drop(
    const std::shared_ptr<wayland_drag>& drag, std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data
) {
    const bool listed = mime_type == aqr::text_mime_type || std::ranges::contains(drag->mime_types, mime_type);
    const char* offered = listed ? drag->offer->offered_type(mime_type) : nullptr;

    if (!offered) {
        invoke_callback(on_data, std::nullopt);
        return;
    }

    ++drag->pending_requests;
    receive(*drag->offer, offered, [this, weak = std::weak_ptr(drag), on_data = std::move(on_data)](std::string data) {
        if (const auto requested = weak.lock()) {
            --requested->pending_requests;
            settle_drop(*requested);
        }

        const auto bytes = std::as_bytes(std::span(data));
        invoke_callback(on_data, std::vector<std::byte>(bytes.begin(), bytes.end()));
    });
}

// Finishing tells the source the transfer ended, and destroying the offer without it cancels the drop.
void wayland_display::settle_drop(wayland_drag& drag) {
    if (drag.delivering || (drag.taken && drag.pending_requests > 0)) {
        return;
    }

    const auto found = std::ranges::find_if(drops, [&](const auto& entry) { return entry.get() == &drag; });

    if (found == drops.end()) {
        return;
    }

    const auto kept = std::move(*found);
    drops.erase(found);

    if (drag.taken && drag.offer->action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE &&
        wl_data_offer_get_version(drag.data_offer) >= WL_DATA_OFFER_FINISH_SINCE_VERSION) {
        wl_data_offer_finish(drag.data_offer);
    }

    wl_display_flush(display);
}

void wayland_display::read_clipboard() {
    std::vector<clipboard_read> finished;

    for (auto read = clipboard_reads.begin(); read != clipboard_reads.end();) {
        bool done = false;
        std::array<char, 4096> buffer{};
        while (true) {
            const auto count = ::read(read->fd, buffer.data(), buffer.size());

            if (count > 0) {
                read->text.append(buffer.data(), static_cast<std::size_t>(count));
                continue;
            }

            if (count < 0 && errno == EINTR) {
                continue;
            }

            done = count == 0 || errno != EAGAIN;
            break;
        }

        if (!done) {
            ++read;
            continue;
        }

        close(read->fd);
        finished.push_back(std::move(*read));
        read = clipboard_reads.erase(read);
    }

    for (auto& read : finished) {
        read.on_text(std::move(read.text));
    }
}

void wayland_display::send_clipboard() {
    while (!clipboard_sends.empty()) {
        auto send = std::move(clipboard_sends.front());
        clipboard_sends.erase(clipboard_sends.begin());
        struct close_on_exit {
            int fd;
            ~close_on_exit() {
                if (fd >= 0) {
                    close(fd);
                }
            }
        } pipe{send.fd};
        auto data = invoke_callback(send.format.data);
        fcntl(pipe.fd, F_SETFL, fcntl(pipe.fd, F_GETFL) | O_NONBLOCK);
        clipboard_writes.push_back({.fd = std::exchange(pipe.fd, -1), .data = std::move(data), .written = 0});
    }

    write_clipboard();
}

void wayland_display::write_clipboard() {
    std::erase_if(clipboard_writes, [](clipboard_write& write) {
        const auto written = write_some(write.fd, std::span(write.data).subspan(write.written));

        if (written) {
            write.written += *written;
        }

        if (written && write.written < write.data.size()) {
            return false;
        }

        close(write.fd);
        return true;
    });
}

void wayland_seat::clear_focus(mouse_event_type type) {
    held_buttons = 0;
    wayland_input_target* previous = std::exchange(focus, nullptr);

    if (previous) {
        previous->send({.type = type, .position = position});
    }
}

void handle_pointer_enter(void* data, wl_pointer*, std::uint32_t serial, wl_surface* surface, wl_fixed_t x, wl_fixed_t y) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (seat.focus) {
        seat.clear_focus(mouse_event_type::leave);
    }

    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        return;
    }

    seat.focus = found->second;
    seat.enter_serial = serial;
    seat.position = {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
    seat.show_cursor(serial, seat.focus->cursor);
    seat.emit({.type = mouse_event_type::enter, .position = seat.position});
}

void handle_pointer_leave(void* data, wl_pointer*, std::uint32_t, wl_surface*) {
    static_cast<wayland_seat*>(data)->clear_focus(mouse_event_type::leave);
}

void handle_pointer_motion(void* data, wl_pointer*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.position = {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
    seat.emit({.type = mouse_event_type::move, .position = seat.position});
}

mouse_button translate_button(std::uint32_t button) {
    switch (button) {
    case BTN_LEFT:
        return mouse_button::left;
    case BTN_MIDDLE:
        return mouse_button::middle;
    case BTN_RIGHT:
        return mouse_button::right;
    case BTN_SIDE:
    case BTN_BACK:
        return mouse_button::back;
    case BTN_EXTRA:
    case BTN_FORWARD:
        return mouse_button::forward;
    default:
        return mouse_button::other;
    }
}

void handle_pointer_button(void* data, wl_pointer*, std::uint32_t serial, std::uint32_t, std::uint32_t button, std::uint32_t state) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.input_serial = serial;

    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        seat.grab_serial = serial;
        seat.button_serial = serial;
        ++seat.held_buttons;
    } else {
        seat.held_buttons = std::max(0, seat.held_buttons - 1);
    }

    seat.emit({.type = state == WL_POINTER_BUTTON_STATE_PRESSED ? mouse_event_type::press : mouse_event_type::release, .position = seat.position, .button = translate_button(button)});
}

void handle_pointer_axis(void* data, wl_pointer*, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
    auto& seat = *static_cast<wayland_seat*>(data);
    point scroll;
    const float distance = static_cast<float>(wl_fixed_to_double(value));

    if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
        scroll.x = distance;
    } else if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        scroll.y = distance;
    } else {
        return;
    }

    seat.emit({.type = mouse_event_type::scroll, .position = seat.position, .scroll = scroll});
}

void handle_pointer_frame(void*, wl_pointer*) {}
void handle_pointer_axis_source(void*, wl_pointer*, std::uint32_t) {}
void handle_pointer_axis_stop(void*, wl_pointer*, std::uint32_t, std::uint32_t) {}
void handle_pointer_axis_discrete(void*, wl_pointer*, std::uint32_t, std::int32_t) {}

constexpr auto pointer_listener = [] {
    wl_pointer_listener listener{};
    listener.enter = handle_pointer_enter;
    listener.leave = handle_pointer_leave;
    listener.motion = handle_pointer_motion;
    listener.button = handle_pointer_button;
    listener.axis = handle_pointer_axis;
    listener.frame = handle_pointer_frame;
    listener.axis_source = handle_pointer_axis_source;
    listener.axis_stop = handle_pointer_axis_stop;
    listener.axis_discrete = handle_pointer_axis_discrete;
    return listener;
}();

void handle_swipe_begin(void* data, zwp_pointer_gesture_swipe_v1*, std::uint32_t, std::uint32_t, wl_surface* surface, std::uint32_t fingers) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.cancel_swipe();
    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        return;
    }

    seat.swipe_target = found->second;
    seat.swipe_translation = {};
    seat.swipe_fingers = fingers;
    seat.swipe_target->send(pan_event{.phase = gesture_phase::begin, .position = seat.position, .delta = {}, .translation = {}, .fingers = fingers});
}

void handle_swipe_update(void* data, zwp_pointer_gesture_swipe_v1*, std::uint32_t, wl_fixed_t dx, wl_fixed_t dy) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (!seat.swipe_target) {
        return;
    }

    const point delta{static_cast<float>(wl_fixed_to_double(dx)), static_cast<float>(wl_fixed_to_double(dy))};
    seat.swipe_translation = {seat.swipe_translation.x + delta.x, seat.swipe_translation.y + delta.y};
    seat.swipe_target->send(pan_event{.phase = gesture_phase::update, .position = seat.position, .delta = delta, .translation = seat.swipe_translation, .fingers = seat.swipe_fingers});
}

void handle_swipe_end(void* data, zwp_pointer_gesture_swipe_v1*, std::uint32_t, std::uint32_t, std::int32_t cancelled) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (auto* target = std::exchange(seat.swipe_target, nullptr)) {
        target->send(pan_event{.phase = cancelled != 0 ? gesture_phase::cancel : gesture_phase::end, .position = seat.position, .delta = {}, .translation = seat.swipe_translation, .fingers = seat.swipe_fingers});
    }
}

constexpr zwp_pointer_gesture_swipe_v1_listener swipe_listener = {
    .begin = handle_swipe_begin,
    .update = handle_swipe_update,
    .end = handle_swipe_end,
};

void handle_pinch_begin(void* data, zwp_pointer_gesture_pinch_v1*, std::uint32_t, std::uint32_t, wl_surface* surface, std::uint32_t fingers) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.cancel_pinch();
    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        return;
    }

    seat.pinch_target = found->second;
    seat.pinch_fingers = fingers;
    seat.pinch_scale = 1;
    seat.pinch_target->send(pinch_event{.phase = gesture_phase::begin, .position = seat.position, .delta = {}, .scale = 1, .rotation = 0, .fingers = fingers});
}

void handle_pinch_update(void* data, zwp_pointer_gesture_pinch_v1*, std::uint32_t, wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t scale, wl_fixed_t rotation) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (!seat.pinch_target) {
        return;
    }

    seat.pinch_scale = static_cast<float>(wl_fixed_to_double(scale));
    seat.pinch_target->send(pinch_event{
        .phase = gesture_phase::update,
        .position = seat.position,
        .delta = {static_cast<float>(wl_fixed_to_double(dx)), static_cast<float>(wl_fixed_to_double(dy))},
        .scale = seat.pinch_scale,
        .rotation = static_cast<float>(wl_fixed_to_double(rotation)),
        .fingers = seat.pinch_fingers,
    });
}

void handle_pinch_end(void* data, zwp_pointer_gesture_pinch_v1*, std::uint32_t, std::uint32_t, std::int32_t cancelled) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (auto* target = std::exchange(seat.pinch_target, nullptr)) {
        target->send(pinch_event{.phase = cancelled != 0 ? gesture_phase::cancel : gesture_phase::end, .position = seat.position, .delta = {}, .scale = seat.pinch_scale, .rotation = 0, .fingers = seat.pinch_fingers});
    }
}

constexpr zwp_pointer_gesture_pinch_v1_listener pinch_listener = {
    .begin = handle_pinch_begin,
    .update = handle_pinch_update,
    .end = handle_pinch_end,
};

// Wayland can announce pointer and gesture interfaces in either order.
void add_pointer_gestures(wayland_seat& seat) {
    if (!seat.pointer || !seat.connection->pointer_gestures) {
        return;
    }

    if (!seat.swipe) {
        seat.swipe = zwp_pointer_gestures_v1_get_swipe_gesture(seat.connection->pointer_gestures, seat.pointer);
        zwp_pointer_gesture_swipe_v1_add_listener(seat.swipe, &swipe_listener, &seat);
    }

    if (!seat.pinch) {
        seat.pinch = zwp_pointer_gestures_v1_get_pinch_gesture(seat.connection->pointer_gestures, seat.pointer);
        zwp_pointer_gesture_pinch_v1_add_listener(seat.pinch, &pinch_listener, &seat);
    }
}

point touch_point(wl_fixed_t x, wl_fixed_t y) {
    return {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
}

void handle_touch_down(void* data, wl_touch*, std::uint32_t serial, std::uint32_t, wl_surface* surface, std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.input_serial = serial;
    seat.grab_serial = serial;
    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        return;
    }

    const point position = touch_point(x, y);
    seat.contacts[id] = {.target = found->second, .position = position};
    found->second->send(touch_event{.type = touch_event_type::down, .id = id, .position = position});
}

void handle_touch_up(void* data, wl_touch*, std::uint32_t serial, std::uint32_t, std::int32_t id) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.input_serial = serial;
    const auto found = seat.contacts.find(id);

    if (found == seat.contacts.end()) {
        return;
    }

    const touch_contact contact = found->second;
    seat.contacts.erase(found);
    contact.target->send(touch_event{.type = touch_event_type::up, .id = id, .position = contact.position});
}

void handle_touch_motion(void* data, wl_touch*, std::uint32_t, std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
    auto& seat = *static_cast<wayland_seat*>(data);
    const auto found = seat.contacts.find(id);

    if (found == seat.contacts.end()) {
        return;
    }

    found->second.position = touch_point(x, y);
    found->second.target->send(touch_event{.type = touch_event_type::move, .id = id, .position = found->second.position});
}

void handle_touch_frame(void*, wl_touch*) {}

void handle_touch_cancel(void* data, wl_touch*) {
    static_cast<wayland_seat*>(data)->cancel_touches();
}

void handle_touch_shape(void*, wl_touch*, std::int32_t, wl_fixed_t, wl_fixed_t) {}
void handle_touch_orientation(void*, wl_touch*, std::int32_t, wl_fixed_t) {}

constexpr wl_touch_listener touch_listener = {
    .down = handle_touch_down,
    .up = handle_touch_up,
    .motion = handle_touch_motion,
    .frame = handle_touch_frame,
    .cancel = handle_touch_cancel,
    .shape = handle_touch_shape,
    .orientation = handle_touch_orientation,
};

void handle_keyboard_keymap(void* data, wl_keyboard*, std::uint32_t format, std::int32_t fd, std::uint32_t size) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        close(fd);
        return;
    }

    void* mapped = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (mapped == MAP_FAILED) {
        return;
    }

    // The keymap ends with a null character, which the length leaves out.
    const std::string_view text(static_cast<const char*>(mapped), size);
    xkb_keymap* keymap = xkb_keymap_new_from_buffer(
        seat.connection->keyboard_context, text.data(), text.substr(0, text.find('\0')).size(), XKB_KEYMAP_FORMAT_TEXT_V1,
        XKB_KEYMAP_COMPILE_NO_FLAGS
    );
    munmap(mapped, size);

    if (!keymap) {
        return;
    }

    xkb_state* state = xkb_state_new(keymap);

    if (!state) {
        xkb_keymap_unref(keymap);
        return;
    }

    seat.repeating_key.reset();

    if (seat.key_state) {
        xkb_state_unref(seat.key_state);
    }

    if (seat.keymap) {
        xkb_keymap_unref(seat.keymap);
    }

    seat.keymap = keymap;
    seat.key_state = state;
    active_keyboard_layout() = &seat;

    if (!seat.compose_state) {
        if (xkb_compose_table* table = seat.connection->compose()) {
            seat.compose_state = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
        }
    }
}

void handle_keyboard_enter(void* data, wl_keyboard*, std::uint32_t serial, wl_surface* surface, wl_array*) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.clear_keyboard_focus();
    seat.input_serial = serial;
    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        return;
    }

    seat.keyboard_focus = found->second;
    seat.keyboard_focus->send_focus(true);
}

void handle_keyboard_leave(void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
    static_cast<wayland_seat*>(data)->clear_keyboard_focus();
}

void handle_keyboard_key(void* data, wl_keyboard*, std::uint32_t serial, std::uint32_t, std::uint32_t code, std::uint32_t state) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.input_serial = serial;
    seat.grab_serial = serial;

    if (!seat.key_state || !seat.keyboard_focus) {
        return;
    }

    const xkb_keycode_t keycode = code + 8;

    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (seat.repeating_key == keycode) {
            seat.repeating_key.reset();
        }

        seat.emit(seat.make_key_event(keycode, key_event_type::release, false));
        return;
    }

    if (seat.repeat_rate > 0 && xkb_keymap_key_repeats(seat.keymap, keycode)) {
        seat.repeating_key = keycode;
        seat.next_repeat = std::chrono::steady_clock::now() + seat.repeat_delay;
    } else {
        seat.repeating_key.reset();
    }

    seat.emit(seat.make_key_event(keycode, key_event_type::press, true));
}

void handle_keyboard_modifiers(void* data, wl_keyboard*, std::uint32_t serial, std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.input_serial = serial;

    if (!seat.key_state) {
        return;
    }

    xkb_state_update_mask(seat.key_state, depressed, latched, locked, 0, 0, group);
    auto& connection = *seat.connection;

    if (const auto locks = xkb_locks(seat.key_state); locks != connection.locks) {
        connection.locks = locks;

        if (connection.on_key_locks) {
            invoke_callback(connection.on_key_locks);
        }
    }
}

void handle_keyboard_repeat_info(void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.repeat_rate = std::max(rate, 0);
    seat.repeat_delay = std::chrono::milliseconds(std::max(delay, 0));

    if (seat.repeat_rate == 0) {
        seat.repeating_key.reset();
    }
}

constexpr wl_keyboard_listener keyboard_listener = {
    .keymap = handle_keyboard_keymap,
    .enter = handle_keyboard_enter,
    .leave = handle_keyboard_leave,
    .key = handle_keyboard_key,
    .modifiers = handle_keyboard_modifiers,
    .repeat_info = handle_keyboard_repeat_info,
};

void handle_offer_mime_type(void* data, wl_data_offer*, const char* mime_type) {
    static_cast<wayland_offer*>(data)->mime_types.emplace_back(mime_type);
}

void handle_offer_source_actions(void* data, wl_data_offer*, std::uint32_t actions) {
    static_cast<wayland_offer*>(data)->source_actions = actions;
}

void handle_offer_action(void* data, wl_data_offer*, std::uint32_t action) {
    static_cast<wayland_offer*>(data)->action = action;
}

constexpr wl_data_offer_listener offer_listener = {
    .offer = handle_offer_mime_type,
    .source_actions = handle_offer_source_actions,
    .action = handle_offer_action,
};

wayland_offer* offer_data(wl_data_offer* offer) {
    return offer ? static_cast<wayland_offer*>(wl_data_offer_get_user_data(offer)) : nullptr;
}

void handle_data_offer(void*, wl_data_device*, wl_data_offer* offer) {
    auto* data = new wayland_offer([offer](const char* mime_type, int fd) { wl_data_offer_receive(offer, mime_type, fd); }, [offer] { wl_data_offer_destroy(offer); });
    wl_data_offer_add_listener(offer, &offer_listener, data);
}

void handle_data_enter(void* data, wl_data_device*, std::uint32_t serial, wl_surface* surface, wl_fixed_t x, wl_fixed_t y, wl_data_offer* offer) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.drag.reset();

    // Wayland sends a null offer for a drag confined to another client.
    if (!offer) {
        return;
    }

    auto drag = std::make_shared<wayland_drag>();
    drag->offer.reset(offer_data(offer));
    drag->data_offer = offer;
    drag->serial = serial;
    drag->position = {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};
    drag->files = drag->offer->offers(uri_list_type) || drag->offer->offers(portal_files_type);
    std::ranges::copy_if(drag->offer->mime_types, std::back_inserter(drag->mime_types), [](const std::string& type) { return !is_drag_marker(type); });
    seat.drag = drag;
    const auto found = seat.connection->input_targets.find(surface);

    if (found == seat.connection->input_targets.end()) {
        drag->listed = true;
        answer_drag(*drag, std::nullopt);
        return;
    }

    drag->target = found->second;
    answer_drag(*drag, std::nullopt);

    if (drag->offer->offers(uri_list_type)) {
        seat.connection->read_file_list(drag);
    } else {
        list_drag(*drag);
    }
}

void handle_data_leave(void* data, wl_data_device*) {
    const auto drag = std::exchange(static_cast<wayland_seat*>(data)->drag, nullptr);

    if (drag && drag->listed && drag->target) {
        drag->target->send_drop(drag_event(*drag, drop_phase::leave));
    }
}

void handle_data_motion(void* data, wl_data_device*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
    const auto& drag = static_cast<wayland_seat*>(data)->drag;

    if (!drag) {
        return;
    }

    drag->position = {static_cast<float>(wl_fixed_to_double(x)), static_cast<float>(wl_fixed_to_double(y))};

    if (drag->listed && drag->target) {
        send_drag(*drag, drop_phase::move);
    }
}

// Some compositors send leave after drop.
void handle_data_drop(void* data, wl_data_device*) {
    auto& seat = *static_cast<wayland_seat*>(data);
    auto drag = std::exchange(seat.drag, nullptr);

    if (drag && drag->accepted && drag->target) {
        seat.connection->drop(std::move(drag));
    }
}

void handle_data_selection(void* data, wl_data_device*, wl_data_offer* offer) {
    static_cast<wayland_seat*>(data)->selection.reset(offer_data(offer));
}

constexpr wl_data_device_listener data_device_listener = {
    .data_offer = handle_data_offer,
    .enter = handle_data_enter,
    .leave = handle_data_leave,
    .motion = handle_data_motion,
    .drop = handle_data_drop,
    .selection = handle_data_selection,
};

void handle_source_target(void*, wl_data_source*, const char*) {}

void handle_source_send(void* data, wl_data_source* source, const char* mime_type, std::int32_t fd) {
    auto& seat = *static_cast<wayland_seat*>(data);
    const auto* format = seat.source == source ? find_format(seat.source_formats, mime_type) : nullptr;

    if (!format) {
        close(fd);
        return;
    }

    seat.connection->clipboard_sends.push_back({.fd = fd, .format = *format});
}

void handle_source_cancelled(void* data, wl_data_source* source) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (seat.source == source) {
        seat.release_source();
    } else {
        wl_data_source_destroy(source);
    }
}

void handle_source_drop_performed(void*, wl_data_source*) {}
void handle_source_finished(void*, wl_data_source*) {}
void handle_source_action(void*, wl_data_source*, std::uint32_t) {}

constexpr wl_data_source_listener source_listener = {
    .target = handle_source_target,
    .send = handle_source_send,
    .cancelled = handle_source_cancelled,
    .dnd_drop_performed = handle_source_drop_performed,
    .dnd_finished = handle_source_finished,
    .action = handle_source_action,
};

void handle_drag_source_target(void*, wl_data_source*, const char*) {}

void handle_drag_source_send(void* data, wl_data_source*, const char* mime_type, std::int32_t fd) {
    auto& dragged = *static_cast<wayland_drag_source*>(data);
    const auto* format = find_format(dragged.formats, mime_type);

    if (!format) {
        close(fd);
        return;
    }

    dragged.connection->clipboard_sends.push_back({.fd = fd, .format = *format});
}

void handle_drag_source_cancelled(void* data, wl_data_source* source) {
    static_cast<wayland_drag_source*>(data)->ended = true;
    static_cast<wayland_drag_source*>(data)->connection->end_drag(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
}

void handle_drag_source_drop_performed(void* data, wl_data_source*) {
    auto& dragged = *static_cast<wayland_drag_source*>(data);
    dragged.dropped = true;
    dragged.ended = true;
}

void handle_drag_source_finished(void* data, wl_data_source* source) {
    auto& dragged = *static_cast<wayland_drag_source*>(data);
    dragged.connection->end_drag(source, dragged.action);
}

void handle_drag_source_action(void* data, wl_data_source*, std::uint32_t action) {
    static_cast<wayland_drag_source*>(data)->action = action;
}

constexpr wl_data_source_listener drag_source_listener = {
    .target = handle_drag_source_target,
    .send = handle_drag_source_send,
    .cancelled = handle_drag_source_cancelled,
    .dnd_drop_performed = handle_drag_source_drop_performed,
    .dnd_finished = handle_drag_source_finished,
    .action = handle_drag_source_action,
};

void wayland_display::end_drag(wl_data_source* source, std::uint32_t action) {
    if (!drag_source || drag_source->source != source) {
        return;
    }

    auto on_finished = std::move(drag_source->on_finished);
    const bool dropped = drag_source->dropped;
    drag_source.reset();
    wl_display_flush(display);

    if (on_finished) {
        invoke_callback(on_finished, drag_result{.action = drop_actions_of(action), .dropped = dropped});
    }
}

void handle_primary_offer_mime_type(void* data, zwp_primary_selection_offer_v1*, const char* mime_type) {
    static_cast<wayland_offer*>(data)->mime_types.emplace_back(mime_type);
}

constexpr zwp_primary_selection_offer_v1_listener primary_offer_listener = {
    .offer = handle_primary_offer_mime_type,
};

void handle_primary_data_offer(void*, zwp_primary_selection_device_v1*, zwp_primary_selection_offer_v1* offer) {
    auto* data = new wayland_offer(
        [offer](const char* mime_type, int fd) { zwp_primary_selection_offer_v1_receive(offer, mime_type, fd); },
        [offer] { zwp_primary_selection_offer_v1_destroy(offer); }
    );
    zwp_primary_selection_offer_v1_add_listener(offer, &primary_offer_listener, data);
}

void handle_primary_selection(void* data, zwp_primary_selection_device_v1*, zwp_primary_selection_offer_v1* offer) {
    static_cast<wayland_seat*>(data)->primary.reset(
        offer ? static_cast<wayland_offer*>(zwp_primary_selection_offer_v1_get_user_data(offer)) : nullptr
    );
}

constexpr zwp_primary_selection_device_v1_listener primary_device_listener = {
    .data_offer = handle_primary_data_offer,
    .selection = handle_primary_selection,
};

void handle_primary_source_send(void* data, zwp_primary_selection_source_v1*, const char*, std::int32_t fd) {
    write_all(fd, static_cast<wayland_seat*>(data)->primary_text);
    close(fd);
}

void handle_primary_source_cancelled(void* data, zwp_primary_selection_source_v1* source) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if (seat.primary_source == source) {
        seat.release_primary_source();
    } else {
        zwp_primary_selection_source_v1_destroy(source);
    }
}

constexpr zwp_primary_selection_source_v1_listener primary_source_listener = {
    .send = handle_primary_source_send,
    .cancelled = handle_primary_source_cancelled,
};

void set_target_text_input(wayland_display& connection, wayland_input_target& target, std::optional<text_input_state> state) {
    if (state == target.text_input) {
        return;
    }

    target.text_input = std::move(state);

    for (auto& [name, seat] : connection.seats) {
        if (seat->text_input_focus == &target) {
            seat->send_text_input();
        }
    }

    target.changed_by_input_method = false;
    wl_display_flush(connection.display);
}

void wayland_seat::send_text_input() {
    const auto& state = text_input_focus ? text_input_focus->text_input : std::nullopt;

    if (!state) {
        if (std::exchange(text_input_enabled, false)) {
            zwp_text_input_v3_disable(text_input);
            zwp_text_input_v3_commit(text_input);
        }

        return;
    }

    // Enabling text input resets the protocol state, including any composition.
    const bool reset = std::exchange(text_input_resets, state->resets) != state->resets;
    const bool password_changed = std::exchange(text_input_password, state->password) != state->password;

    if ((reset || password_changed) && text_input_enabled) {
        zwp_text_input_v3_disable(text_input);
        zwp_text_input_v3_commit(text_input);
        text_input_enabled = false;
        pending_text_input = {};
    }

    if (!std::exchange(text_input_enabled, true)) {
        zwp_text_input_v3_enable(text_input);
    }

    if (state->password) {
        zwp_text_input_v3_set_surrounding_text(text_input, "", 0, 0);
    } else if (state->surrounding_text.size() <= max_surrounding_text) {
        zwp_text_input_v3_set_surrounding_text(
            text_input, state->surrounding_text.c_str(), static_cast<std::int32_t>(state->cursor_in_context()), static_cast<std::int32_t>(state->anchor_in_context())
        );
    }

    zwp_text_input_v3_set_text_change_cause(
        text_input,
        text_input_focus->changed_by_input_method ? ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_INPUT_METHOD : ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_OTHER
    );
    zwp_text_input_v3_set_content_type(
        text_input,
        state->password ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT | ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
        state->password ? ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD : ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL
    );
    zwp_text_input_v3_set_cursor_rectangle(
        text_input, static_cast<std::int32_t>(std::lround(state->caret.x)), static_cast<std::int32_t>(std::lround(state->caret.y)),
        static_cast<std::int32_t>(std::lround(state->caret.width)), static_cast<std::int32_t>(std::lround(state->caret.height))
    );
    zwp_text_input_v3_commit(text_input);
}

void handle_text_input_enter(void* data, zwp_text_input_v3*, wl_surface* surface) {
    auto& seat = *static_cast<wayland_seat*>(data);
    const auto found = seat.connection->input_targets.find(surface);
    seat.text_input_focus = found == seat.connection->input_targets.end() ? nullptr : found->second;
    seat.text_input_enabled = false;
    seat.send_text_input();
}

void handle_text_input_leave(void* data, zwp_text_input_v3*, wl_surface*) {
    auto& seat = *static_cast<wayland_seat*>(data);
    seat.text_input_focus = nullptr;
    seat.text_input_enabled = false;
    seat.pending_text_input = {};
}

void handle_text_input_preedit(void* data, zwp_text_input_v3*, const char* text, std::int32_t begin, std::int32_t end) {
    auto& pending = static_cast<wayland_seat*>(data)->pending_text_input;
    pending.preedit = text ? text : "";

    if (begin >= 0 && end >= 0) {
        pending.preedit_cursor = std::pair{static_cast<std::size_t>(begin), static_cast<std::size_t>(end)};
    } else {
        pending.preedit_cursor.reset();
    }
}

void handle_text_input_commit(void* data, zwp_text_input_v3*, const char* text) {
    static_cast<wayland_seat*>(data)->pending_text_input.commit = text ? text : "";
}

void handle_text_input_delete(void* data, zwp_text_input_v3*, std::uint32_t before, std::uint32_t after) {
    auto& pending = static_cast<wayland_seat*>(data)->pending_text_input;
    pending.delete_before = before;
    pending.delete_after = after;
}

void handle_text_input_done(void* data, zwp_text_input_v3*, std::uint32_t) {
    auto& seat = *static_cast<wayland_seat*>(data);
    text_input_event event = std::exchange(seat.pending_text_input, {});
    wayland_input_target* target = seat.text_input_focus;

    if (!target || !target->text_input) {
        return;
    }

    if (target->text_input->password) {
        event.delete_before = 0;
        event.delete_after = 0;
    }

    target->changed_by_input_method = true;
    target->send(event);
}

void handle_text_input_action(void*, zwp_text_input_v3*, std::uint32_t, std::uint32_t) {}
void handle_text_input_language(void*, zwp_text_input_v3*, const char*) {}
void handle_text_input_preedit_hint(void*, zwp_text_input_v3*, std::uint32_t, std::uint32_t, std::uint32_t) {}

constexpr zwp_text_input_v3_listener text_input_listener = {
    .enter = handle_text_input_enter,
    .leave = handle_text_input_leave,
    .preedit_string = handle_text_input_preedit,
    .commit_string = handle_text_input_commit,
    .delete_surrounding_text = handle_text_input_delete,
    .done = handle_text_input_done,
    .action = handle_text_input_action,
    .language = handle_text_input_language,
    .preedit_hint = handle_text_input_preedit_hint,
};

void add_seat_devices(wayland_seat& seat) {
    wayland_display& connection = *seat.connection;

    if (!seat.data_device && connection.data_device_manager) {
        seat.data_device = wl_data_device_manager_get_data_device(connection.data_device_manager, seat.seat);
        wl_data_device_add_listener(seat.data_device, &data_device_listener, &seat);
    }

    if (!seat.primary_device && connection.primary_selection_manager) {
        seat.primary_device = zwp_primary_selection_device_manager_v1_get_device(connection.primary_selection_manager, seat.seat);
        zwp_primary_selection_device_v1_add_listener(seat.primary_device, &primary_device_listener, &seat);
    }

    if (!seat.text_input && connection.text_input_manager) {
        seat.text_input = zwp_text_input_manager_v3_get_text_input(connection.text_input_manager, seat.seat);
        zwp_text_input_v3_add_listener(seat.text_input, &text_input_listener, &seat);
    }
}

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::set_clipboard(std::vector<clipboard_format> formats) {
    wayland_seat* seat = selection_seat(&wayland_seat::data_device);

    if (!seat) {
        return;
    }

    seat->release_source();

    if (formats.empty()) {
        wl_data_device_set_selection(seat->data_device, nullptr, seat->input_serial);
        wl_display_flush(connection->display);
        return;
    }

    seat->source = wl_data_device_manager_create_data_source(connection->data_device_manager);
    wl_data_source_add_listener(seat->source, &source_listener, seat);

    for (const auto& mime_type : offered_types(formats)) {
        wl_data_source_offer(seat->source, mime_type.c_str());
    }

    seat->source_formats = std::move(formats);
    wl_data_device_set_selection(seat->data_device, seat->source, seat->input_serial);
    wl_display_flush(connection->display);
}

wl_buffer* create_argb_buffer(
    wl_shm* shm, int buffer_width, int buffer_height, int left, int top, int width, int height, std::span<const std::uint8_t> rgba
);

void show_drag_icon(const wayland_display& connection, wayland_drag_source& dragged, const native_drag& drag) {
    dragged.icon_buffer = create_argb_buffer(connection.shm, drag.icon_width, drag.icon_height, 0, 0, drag.icon_width, drag.icon_height, drag.icon_pixels);

    if (!dragged.icon_buffer) {
        return;
    }

    const int width = std::max(1, static_cast<int>(std::lround(static_cast<float>(drag.icon_width) / drag.icon_scale)));
    const int height = std::max(1, static_cast<int>(std::lround(static_cast<float>(drag.icon_height) / drag.icon_scale)));

    if (connection.viewporter && (width != drag.icon_width || height != drag.icon_height)) {
        dragged.icon_viewport = wp_viewporter_get_viewport(connection.viewporter, dragged.icon);
        wp_viewport_set_destination(dragged.icon_viewport, width, height);
    }

    const auto x = static_cast<std::int32_t>(-std::lround(drag.hotspot.x));
    const auto y = static_cast<std::int32_t>(-std::lround(drag.hotspot.y));

    if (wl_surface_get_version(dragged.icon) >= WL_SURFACE_OFFSET_SINCE_VERSION) {
        wl_surface_offset(dragged.icon, x, y);
        wl_surface_attach(dragged.icon, dragged.icon_buffer, 0, 0);
    } else {
        wl_surface_attach(dragged.icon, dragged.icon_buffer, x, y);
    }

    wl_surface_damage(dragged.icon, 0, 0, width, height);
    wl_surface_commit(dragged.icon);
}

template <class Interface, class Options>
bool wayland_shell_surface<Interface, Options>::start_drag(native_drag drag) {
    wayland_seat* seat = nullptr;

    for (const auto& [name, candidate] : connection->seats) {
        if (candidate->focus == this && candidate->held_buttons > 0 && candidate->data_device) {
            seat = candidate.get();
            break;
        }
    }

    if (!seat || !connection->data_device_manager || wayland_actions(drag.actions) == WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE) {
        return false;
    }

    if (connection->drag_source) {
        connection->end_drag(connection->drag_source->source, WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
    }

    auto dragged = std::make_unique<wayland_drag_source>();
    dragged->connection = connection.get();
    dragged->source = wl_data_device_manager_create_data_source(connection->data_device_manager);
    dragged->formats = std::move(drag.formats);
    dragged->marker = std::format("{}{}.{}", drag_marker_prefix, getpid(), ++connection->drags_started);
    dragged->on_finished = std::move(drag.on_finished);
    wl_data_source_add_listener(dragged->source, &drag_source_listener, dragged.get());

    for (const auto& mime_type : offered_types(dragged->formats)) {
        wl_data_source_offer(dragged->source, mime_type.c_str());
    }

    wl_data_source_offer(dragged->source, dragged->marker.c_str());

    if (wl_data_source_get_version(dragged->source) >= WL_DATA_SOURCE_SET_ACTIONS_SINCE_VERSION) {
        wl_data_source_set_actions(dragged->source, wayland_actions(drag.actions));
    }

    if (!drag.icon_pixels.empty() && connection->shm) {
        dragged->icon = wl_compositor_create_surface(connection->compositor);
    }

    if (connection->toplevel_drag_manager) {
        dragged->toplevel_drag = xdg_toplevel_drag_manager_v1_get_xdg_toplevel_drag(connection->toplevel_drag_manager, dragged->source);
        carry_with(*dragged, *seat);
    }

    wl_data_device_start_drag(seat->data_device, dragged->source, surface, dragged->icon, seat->button_serial);

    if (dragged->icon) {
        show_drag_icon(*connection, *dragged, drag);
    }

    connection->drag_source = std::move(dragged);
    wl_display_flush(connection->display);
    return true;
}

template <class Interface, class Options>
std::vector<std::string> wayland_shell_surface<Interface, Options>::clipboard_mime_types() const {
    const wayland_seat* seat = selection_seat(&wayland_seat::data_device);

    if (!seat) {
        return {};
    }

    if (seat->source) {
        return offered_types(seat->source_formats);
    }

    return seat->selection ? seat->selection->mime_types : std::vector<std::string>();
}

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
    wayland_seat* seat = selection_seat(&wayland_seat::data_device);

    if (!seat) {
        return on_data(std::nullopt);
    }

    if (seat->source) {
        const auto* format = find_format(seat->source_formats, mime_type);

        if (!format) {
            return on_data(std::nullopt);
        }

        const auto data = format->data;
        return on_data(data());
    }

    const char* offered = seat->selection ? seat->selection->offered_type(mime_type) : nullptr;

    if (!offered) {
        return on_data(std::nullopt);
    }

    connection->receive(*seat->selection, offered, [on_data = std::move(on_data)](std::string bytes) {
        const auto view = std::as_bytes(std::span(bytes));
        on_data(std::vector<std::byte>(view.begin(), view.end()));
    });
}

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::set_primary_selection_text(std::string text) {
    wayland_seat* seat = selection_seat(&wayland_seat::primary_device);

    if (!seat) {
        return;
    }

    seat->release_primary_source();
    seat->primary_source = zwp_primary_selection_device_manager_v1_create_source(connection->primary_selection_manager);
    zwp_primary_selection_source_v1_add_listener(seat->primary_source, &primary_source_listener, seat);

    for (const char* mime_type : text_mime_types) {
        zwp_primary_selection_source_v1_offer(seat->primary_source, mime_type);
    }

    seat->primary_text = std::move(text);
    zwp_primary_selection_device_v1_set_selection(seat->primary_device, seat->primary_source, seat->input_serial);
    wl_display_flush(connection->display);
}

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::request_primary_selection_text(std::function<void(std::string)> on_text) {
    wayland_seat* seat = selection_seat(&wayland_seat::primary_device);

    if (!seat) {
        return on_text({});
    }

    connection->read_offer(seat->primary.get(), seat->primary_source ? &seat->primary_text : nullptr, std::move(on_text));
}

void handle_seat_capabilities(void* data, wl_seat* native_seat, std::uint32_t capabilities) {
    auto& seat = *static_cast<wayland_seat*>(data);

    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0) {
        if (!seat.pointer) {
            seat.pointer = wl_seat_get_pointer(native_seat);
            wl_pointer_add_listener(seat.pointer, &pointer_listener, &seat);
            add_pointer_gestures(seat);
        }
    } else {
        seat.clear_focus(mouse_event_type::cancel);
        seat.release_pointer();
    }

    if ((capabilities & WL_SEAT_CAPABILITY_TOUCH) != 0) {
        if (!seat.touch) {
            seat.touch = wl_seat_get_touch(native_seat);
            wl_touch_add_listener(seat.touch, &touch_listener, &seat);
        }
    } else {
        seat.release_touch();
    }

    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0) {
        if (!seat.keyboard) {
            seat.keyboard = wl_seat_get_keyboard(native_seat);
            wl_keyboard_add_listener(seat.keyboard, &keyboard_listener, &seat);
        }
    } else {
        seat.release_keyboard();
    }
}

void handle_seat_name(void*, wl_seat*, const char*) {}

constexpr wl_seat_listener seat_listener = {
    .capabilities = handle_seat_capabilities,
    .name = handle_seat_name,
};

void bind_seat(wayland_display& connection, wl_registry* registry, std::uint32_t name, std::uint32_t version) {
    auto seat = std::make_unique<wayland_seat>();
    seat->connection = &connection;
    seat->seat = static_cast<wl_seat*>(bind_global(registry, name, wl_seat_interface, version, max_seat_version));
    wl_seat_add_listener(seat->seat, &seat_listener, seat.get());
    add_seat_devices(*seat);
    connection.seats.emplace(name, std::move(seat));
}

template <class Target>
void handle_surface_enter(void* data, wl_surface*, wl_output* output) {
    if constexpr (std::derived_from<Target, wayland_top_level>) {
        auto& window = *static_cast<Target*>(data);

        if (!std::ranges::contains(window.entered_outputs, output)) {
            window.entered_outputs.push_back(output);
            window.connection->report_monitors(window);
        }
    }
}

template <class Target>
void handle_surface_leave(void* data, wl_surface*, wl_output* output) {
    if constexpr (std::derived_from<Target, wayland_top_level>) {
        auto& window = *static_cast<Target*>(data);

        if (std::erase(window.entered_outputs, output) > 0) {
            window.connection->report_monitors(window);
        }
    }
}

template <class Target>
void handle_surface_scale(void* data, wl_surface*, std::int32_t scale) {
    auto& window = *static_cast<Target*>(data);
    const float before = window.scaling.scale();
    window.scaling.preferred_integer = std::max(1, scale);

    if (window.scaling.scale() != before && window.options.on_scale) {
        invoke_callback(window.options.on_scale, window.scaling.scale());
    }
}

template <class Target>
void handle_fractional_scale(void* data, wp_fractional_scale_v1*, std::uint32_t scale) {
    auto& window = *static_cast<Target*>(data);
    const float before = window.scaling.scale();
    window.scaling.preferred_fraction = scale;

    if (window.scaling.scale() != before && window.options.on_scale) {
        invoke_callback(window.options.on_scale, window.scaling.scale());
    }
}

template <class Target>
constexpr wp_fractional_scale_v1_listener fractional_scale_listener = {
    .preferred_scale = handle_fractional_scale<Target>,
};

void handle_surface_transform(void*, wl_surface*, std::uint32_t) {}

template <class Target>
constexpr wl_surface_listener surface_listener = {
    .enter = handle_surface_enter<Target>,
    .leave = handle_surface_leave<Target>,
    .preferred_buffer_scale = handle_surface_scale<Target>,
    .preferred_buffer_transform = handle_surface_transform,
};

template <class Target>
void handle_shell_surface_configure(void* data, xdg_surface* shell_surface, std::uint32_t serial) {
    auto& window = *static_cast<Target*>(data);
    xdg_surface_ack_configure(shell_surface, serial);

    const bool resized = !window.is_configured || window.pending_size.width != window.current_size.width ||
                         window.pending_size.height != window.current_size.height;
    window.is_configured = true;
    window.current_size = window.pending_size;

    if constexpr (std::same_as<Target, wayland_window>) {
        const bool changed = window.pending_state != window.current_state;
        window.current_state = window.pending_state;
        window.tiled = window.pending_tiled;

        if (!window.current_state.maximized && !window.current_state.fullscreen) {
            window.floating_size = window.current_size;
        }

        if (resized && window.options.on_resize) {
            invoke_callback(window.options.on_resize, window.current_size);
        }

        if (changed && window.options.on_state) {
            invoke_callback(window.options.on_state, window.current_state);
        }
    } else {
        if (resized && window.options.on_resize) {
            invoke_callback(window.options.on_resize, window.current_size);
        }
    }
}

template <class Target>
constexpr xdg_surface_listener shell_surface_listener = {
    .configure = handle_shell_surface_configure<Target>,
};

std::span<const std::uint32_t> array_values(const wl_array* array) {
    return {static_cast<const std::uint32_t*>(array->data), array->size / sizeof(std::uint32_t)};
}

void handle_toplevel_configure(void* data, xdg_toplevel*, std::int32_t width, std::int32_t height, wl_array* states) {
    auto& window = *static_cast<wayland_window*>(data);
    window_state state{.server_decorated = window.pending_state.server_decorated};

    for (const std::uint32_t value : array_values(states)) {
        if (value == XDG_TOPLEVEL_STATE_MAXIMIZED) {
            state.maximized = true;
        }

        if (value == XDG_TOPLEVEL_STATE_FULLSCREEN) {
            state.fullscreen = true;
        }
    }

    window.pending_state = state;
    window.pending_tiled = std::ranges::any_of(array_values(states), [](std::uint32_t value) {
        return value == XDG_TOPLEVEL_STATE_TILED_LEFT || value == XDG_TOPLEVEL_STATE_TILED_RIGHT || value == XDG_TOPLEVEL_STATE_TILED_TOP ||
               value == XDG_TOPLEVEL_STATE_TILED_BOTTOM;
    });
    // Zero leaves a dimension under client control, including after maximized or fullscreen states.
    const bool floating = !state.maximized && !state.fullscreen;

    if (width > 0) {
        window.pending_size.width = static_cast<float>(width);
    } else if (floating) {
        window.pending_size.width = window.floating_size.width;
    }

    if (height > 0) {
        window.pending_size.height = static_cast<float>(height);
    } else if (floating) {
        window.pending_size.height = window.floating_size.height;
    }
}

void handle_toplevel_close(void* data, xdg_toplevel*) {
    auto& window = *static_cast<wayland_window*>(data);

    if (window.options.on_close) {
        invoke_callback(window.options.on_close);
    }
}

void handle_toplevel_bounds(void*, xdg_toplevel*, std::int32_t, std::int32_t) {}
void handle_toplevel_capabilities(void* data, xdg_toplevel*, wl_array* capabilities) {
    auto& window = *static_cast<wayland_window*>(data);
    window_actions offered{.maximize = false, .minimize = false, .fullscreen = false, .window_menu = false};

    for (const std::uint32_t value : array_values(capabilities)) {
        if (value == XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE) {
            offered.maximize = true;
        }

        if (value == XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE) {
            offered.minimize = true;
        }

        if (value == XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN) {
            offered.fullscreen = true;
        }

        if (value == XDG_TOPLEVEL_WM_CAPABILITIES_WINDOW_MENU) {
            offered.window_menu = true;
        }
    }

    window.offered_actions = offered;

    if (window.options.on_actions) {
        invoke_callback(window.options.on_actions, offered);
    }
}

constexpr xdg_toplevel_listener toplevel_listener = {
    .configure = handle_toplevel_configure,
    .close = handle_toplevel_close,
    .configure_bounds = handle_toplevel_bounds,
    .wm_capabilities = handle_toplevel_capabilities,
};

void handle_decoration_configure(void* data, zxdg_toplevel_decoration_v1*, std::uint32_t mode) {
    static_cast<wayland_window*>(data)->pending_state.server_decorated = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
}

constexpr zxdg_toplevel_decoration_v1_listener decoration_listener = {
    .configure = handle_decoration_configure,
};

void handle_exported_handle(void* data, zxdg_exported_v2*, const char* handle) {
    static_cast<wayland_window*>(data)->exported_handle = handle;
}

constexpr zxdg_exported_v2_listener exported_listener = {
    .handle = handle_exported_handle,
};

template <class Target>
void handle_activation_done(void* data, xdg_activation_token_v1* token, const char* value) {
    auto& window = *static_cast<Target*>(data);
    xdg_activation_token_v1_destroy(token);
    window.activation_token = nullptr;
    xdg_activation_v1_activate(window.connection->activation, value, window.surface);
}

template <class Target>
constexpr xdg_activation_token_v1_listener activation_token_listener = {
    .done = handle_activation_done<Target>,
};

void wayland_window::begin_move() {
    if (wayland_seat* seat = grabbing_seat(*connection, this)) {
        xdg_toplevel_move(toplevel, seat->seat, seat->grab_serial);
    }

    wl_display_flush(connection->display);
}

void wayland_window::begin_resize(window_edge edge) {
    static constexpr std::array edges = {
        XDG_TOPLEVEL_RESIZE_EDGE_TOP,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM,
        XDG_TOPLEVEL_RESIZE_EDGE_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_RIGHT,
        XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT,
    };

    if (wayland_seat* seat = grabbing_seat(*connection, this)) {
        xdg_toplevel_resize(toplevel, seat->seat, seat->grab_serial, edges[static_cast<std::size_t>(edge)]);
    }

    wl_display_flush(connection->display);
}

void wayland_window::show_window_menu(point position) {
    if (wayland_seat* seat = grabbing_seat(*connection, this)) {
        xdg_toplevel_show_window_menu(
            toplevel, seat->seat, seat->grab_serial, static_cast<std::int32_t>(position.x), static_cast<std::int32_t>(position.y)
        );
    }

    wl_display_flush(connection->display);
}

wl_buffer* create_argb_buffer(
    wl_shm* shm, int buffer_width, int buffer_height, int left, int top, int width, int height, std::span<const std::uint8_t> rgba
) {
    const auto stride = static_cast<std::size_t>(buffer_width) * 4;
    const std::size_t bytes = stride * static_cast<std::size_t>(buffer_height);
    const int fd = memfd_create("aqr-pixels", MFD_CLOEXEC);

    if (fd < 0) {
        return nullptr;
    }

    void* mapped = MAP_FAILED;

    if (ftruncate(fd, static_cast<off_t>(bytes)) == 0) {
        mapped = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    }

    if (mapped == MAP_FAILED) {
        close(fd);
        return nullptr;
    }

    const std::span target(static_cast<std::uint8_t*>(mapped), bytes);
    std::ranges::fill(target, std::uint8_t{0});

    // WL_SHM_FORMAT_ARGB8888 stores pixels as BGRA bytes in little-endian order.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto from = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
            const auto to = static_cast<std::size_t>(top + y) * stride + static_cast<std::size_t>(left + x) * 4;
            target[to] = rgba[from + 2];
            target[to + 1] = rgba[from + 1];
            target[to + 2] = rgba[from];
            target[to + 3] = rgba[from + 3];
        }
    }

    munmap(mapped, bytes);
    wl_shm_pool* pool = wl_shm_create_pool(shm, fd, static_cast<std::int32_t>(bytes));
    close(fd);
    wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, buffer_width, buffer_height, static_cast<std::int32_t>(stride), WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    return buffer;
}

void wayland_window::set_icon(int width, int height, std::span<const std::uint8_t> rgba) {
    if (!connection->icon_manager || !connection->shm) {
        return;
    }

    if (rgba.empty()) {
        xdg_toplevel_icon_manager_v1_set_icon(connection->icon_manager, toplevel, nullptr);
        wl_display_flush(connection->display);
        return;
    }

    // The icon protocol requires square buffers.
    const int side = std::max(width, height);
    wl_buffer* buffer = create_argb_buffer(connection->shm, side, side, (side - width) / 2, (side - height) / 2, width, height, rgba);

    if (!buffer) {
        return;
    }

    xdg_toplevel_icon_v1* icon = xdg_toplevel_icon_manager_v1_create_icon(connection->icon_manager);
    xdg_toplevel_icon_v1_add_buffer(icon, buffer, 1);
    xdg_toplevel_icon_manager_v1_set_icon(connection->icon_manager, toplevel, icon);
    // The toplevel retains the icon. The buffer is required only for the icon object lifetime.
    xdg_toplevel_icon_v1_destroy(icon);
    wl_buffer_destroy(buffer);
    wl_display_flush(connection->display);
}

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::activate() {
    if (!connection->activation) {
        return;
    }

    if (activation_token) {
        xdg_activation_token_v1_destroy(activation_token);
    }

    activation_token = xdg_activation_v1_get_activation_token(connection->activation);
    xdg_activation_token_v1_add_listener(activation_token, &activation_token_listener<wayland_shell_surface>, this);

    // Activation tokens require recent input on a focused surface.
    for (const auto& [name, seat] : connection->seats) {
        const wayland_input_target* source = seat->focus ? seat->focus : seat->keyboard_focus;

        if (!source) {
            continue;
        }

        xdg_activation_token_v1_set_serial(activation_token, seat->input_serial, seat->seat);

        for (const auto& [focused_surface, target] : connection->input_targets) {
            if (target == source) {
                xdg_activation_token_v1_set_surface(activation_token, focused_surface);
            }
        }

        break;
    }

    xdg_activation_token_v1_commit(activation_token);
    wl_display_flush(connection->display);
}

template <class Target>
void handle_frame_done(void* data, wl_callback* callback, std::uint32_t) {
    auto& window = *static_cast<Target*>(data);
    wl_callback_destroy(callback);
    window.frame_callback = nullptr;

    if (window.options.on_frame) {
        invoke_callback(window.options.on_frame);
    }
}

template <class Target>
constexpr wl_callback_listener frame_listener = {
    .done = handle_frame_done<Target>,
};

template <class Interface, class Options>
void wayland_shell_surface<Interface, Options>::request_frame() {
    if (frame_callback) {
        return;
    }

    frame_callback = wl_surface_frame(surface);
    wl_callback_add_listener(frame_callback, &frame_listener<wayland_shell_surface>, this);
}

void wayland_popup::request_frame() {
    if (frame_callback) {
        return;
    }

    frame_callback = wl_surface_frame(surface);
    wl_callback_add_listener(frame_callback, &frame_listener<wayland_popup>, this);
}

void handle_popup_configure(void* data, xdg_popup*, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
    auto& popup = *static_cast<wayland_popup*>(data);
    popup.placed = {static_cast<float>(x), static_cast<float>(y)};
    popup.pending_size = {static_cast<float>(width), static_cast<float>(height)};
}

void handle_popup_done(void* data, xdg_popup*) {
    auto& popup = *static_cast<wayland_popup*>(data);

    if (popup.options.on_close) {
        invoke_callback(popup.options.on_close);
    }
}

void handle_popup_repositioned(void*, xdg_popup*, std::uint32_t) {}

constexpr xdg_popup_listener popup_listener = {
    .configure = handle_popup_configure,
    .popup_done = handle_popup_done,
    .repositioned = handle_popup_repositioned,
};

xdg_positioner* wayland_popup::make_positioner(rect anchor, aqr::size size) const {
    xdg_positioner* positioner = xdg_wm_base_create_positioner(connection->wm_base);
    xdg_positioner_set_size(positioner, std::max(static_cast<int>(std::ceil(size.width)), 1), std::max(static_cast<int>(std::ceil(size.height)), 1));
    const int left = static_cast<int>(std::floor(anchor.x));
    const int top = static_cast<int>(std::floor(anchor.y));
    xdg_positioner_set_anchor_rect(
        positioner, left, top, std::max(static_cast<int>(std::ceil(anchor.x + anchor.width)) - left, 1),
        std::max(static_cast<int>(std::ceil(anchor.y + anchor.height)) - top, 1)
    );
    xdg_positioner_set_offset(positioner, static_cast<int>(std::round(options.offset.x)), static_cast<int>(std::round(options.offset.y)));
    constexpr std::uint32_t slide = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y;
    const bool right_to_left = options.direction == layout_direction::right_to_left;

    switch (options.side) {
    case popup_side::below:
        xdg_positioner_set_anchor(positioner, right_to_left ? XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT : XDG_POSITIONER_ANCHOR_BOTTOM_LEFT);
        xdg_positioner_set_gravity(positioner, right_to_left ? XDG_POSITIONER_GRAVITY_BOTTOM_LEFT : XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        xdg_positioner_set_constraint_adjustment(positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y | slide);
        break;
    case popup_side::above:
        xdg_positioner_set_anchor(positioner, right_to_left ? XDG_POSITIONER_ANCHOR_TOP_RIGHT : XDG_POSITIONER_ANCHOR_TOP_LEFT);
        xdg_positioner_set_gravity(positioner, right_to_left ? XDG_POSITIONER_GRAVITY_TOP_LEFT : XDG_POSITIONER_GRAVITY_TOP_RIGHT);
        xdg_positioner_set_constraint_adjustment(positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y | slide);
        break;
    case popup_side::end:
    case popup_side::start:
        if ((options.side == popup_side::end) != right_to_left) {
            xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_RIGHT);
            xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        } else {
            xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
            xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_LEFT);
        }

        xdg_positioner_set_constraint_adjustment(positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X | slide);
        break;
    }

    if (xdg_positioner_get_version(positioner) >= XDG_POSITIONER_SET_REACTIVE_SINCE_VERSION) {
        xdg_positioner_set_reactive(positioner);
    }

    return positioner;
}

void wayland_popup::reposition(rect anchor, point offset, aqr::size size) {
    options.offset = offset;

    if (xdg_popup_get_version(popup) >= XDG_POPUP_REPOSITION_SINCE_VERSION) {
        xdg_positioner* positioner = make_positioner(anchor, size);
        xdg_popup_reposition(popup, positioner, ++reposition_token);
        xdg_positioner_destroy(positioner);
    } else if (size.width != current_size.width || size.height != current_size.height) {
        // Compositors without reposition support still resize popups to match new buffers.
        current_size = size;

        if (options.on_resize) {
            invoke_callback(options.on_resize, size);
        }
    }

    wl_display_flush(connection->display);
}

wayland_seat* grabbing_seat(const wayland_display& connection, const wayland_input_target* parent) {
    wayland_seat* pointing = nullptr;

    for (const auto& [name, seat] : connection.seats) {
        if (seat->keyboard_focus == parent) {
            return seat.get();
        }

        if (seat->focus == parent && !pointing) {
            pointing = seat.get();
        }
    }

    return pointing;
}

std::expected<std::unique_ptr<popup_backend>, std::string> create_wayland_popup(
    const std::shared_ptr<wayland_display>& connection, xdg_surface* parent, zwlr_layer_surface_v1* layer_parent,
    wayland_input_target* parent_target, float parent_scale, native_popup_options options
) {
    if (wl_display_get_error(connection->display) != 0) {
        return std::unexpected(connection_error(connection->display));
    }

    auto popup = std::make_unique<wayland_popup>();
    popup->connection = connection;
    popup->options = std::move(options);
    popup->current_size = popup->options.size;
    popup->pending_size = popup->options.size;
    popup->surface = wl_compositor_create_surface(connection->compositor);
    wl_surface_add_listener(popup->surface, &surface_listener<wayland_popup>, popup.get());
    popup->scaling.start(*connection, popup->surface, parent_scale);

    if (popup->scaling.fractional) {
        wp_fractional_scale_v1_add_listener(popup->scaling.fractional, &fractional_scale_listener<wayland_popup>, popup.get());
    }

    if (popup->options.grab || popup->options.pointer) {
        connection->input_targets.emplace(popup->surface, popup.get());
    } else {
        wl_region* region = wl_compositor_create_region(connection->compositor);
        wl_surface_set_input_region(popup->surface, region);
        wl_region_destroy(region);
    }

    popup->shell_surface = xdg_wm_base_get_xdg_surface(connection->wm_base, popup->surface);
    xdg_surface_add_listener(popup->shell_surface, &shell_surface_listener<wayland_popup>, popup.get());

    xdg_positioner* positioner = popup->make_positioner(popup->options.anchor, popup->options.size);
    popup->popup = xdg_surface_get_popup(popup->shell_surface, parent, positioner);
    xdg_positioner_destroy(positioner);
    xdg_popup_add_listener(popup->popup, &popup_listener, popup.get());

    if (layer_parent) {
        zwlr_layer_surface_v1_get_popup(layer_parent, popup->popup);
    }

    // Wayland requires a popup grab before the first commit. Without a seat, the compositor
    // dismisses the popup.
    if (popup->options.grab) {
        if (wayland_seat* seat = grabbing_seat(*connection, parent_target)) {
            xdg_popup_grab(popup->popup, seat->seat, seat->grab_serial);
        } else if (!connection->seats.empty()) {
            xdg_popup_grab(popup->popup, connection->seats.begin()->second->seat, 0);
        }
    }

    wl_surface_commit(popup->surface);
    wl_display_flush(connection->display);

    return popup;
}

std::expected<std::unique_ptr<window_backend>, std::string> wayland_display::create_window(
    native_window_options options, const window_backend* parent
) {
    if (wl_display_get_error(display) != 0) {
        return std::unexpected(connection_error(display));
    }

    auto window = std::make_unique<wayland_window>();
    window->connection = shared_from_this();
    window->options = std::move(options);
    window->current_size = window->options.size;
    window->pending_size = window->options.size;
    window->floating_size = window->options.size;

    window->surface = wl_compositor_create_surface(compositor);
    wl_surface_add_listener(window->surface, &surface_listener<wayland_window>, window.get());
    window->scaling.start(*this, window->surface, 1);

    if (window->scaling.fractional) {
        wp_fractional_scale_v1_add_listener(window->scaling.fractional, &fractional_scale_listener<wayland_window>, window.get());
    }

    windows.emplace(window->surface, window.get());
    input_targets.emplace(window->surface, window.get());

    window->shell_surface = xdg_wm_base_get_xdg_surface(wm_base, window->surface);
    xdg_surface_add_listener(window->shell_surface, &shell_surface_listener<wayland_window>, window.get());

    window->toplevel = xdg_surface_get_toplevel(window->shell_surface);
    xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window.get());
    xdg_toplevel_set_title(window->toplevel, window->options.title.c_str());

    if (!window->options.app_id.empty()) {
        xdg_toplevel_set_app_id(window->toplevel, window->options.app_id.c_str());
    }

    window->options.parent = nullptr;

    if (parent) {
        xdg_toplevel_set_parent(window->toplevel, static_cast<const wayland_window*>(parent)->toplevel);
    }

    if (window->options.modal && parent && dialog_manager) {
        window->dialog = xdg_wm_dialog_v1_get_xdg_dialog(dialog_manager, window->toplevel);
        xdg_dialog_v1_set_modal(window->dialog);
    }

    if (decoration_manager) {
        window->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(decoration_manager, window->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(window->decoration, &decoration_listener, window.get());
        zxdg_toplevel_decoration_v1_set_mode(
            window->decoration,
            window->options.decorations ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE : ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
        );
    }

    if (exporter) {
        window->exported = zxdg_exporter_v2_export_toplevel(exporter, window->surface);
        zxdg_exported_v2_add_listener(window->exported, &exported_listener, window.get());
    }

    if (tag_manager && !window->options.tag.empty()) {
        xdg_toplevel_tag_manager_v1_set_toplevel_tag(tag_manager, window->toplevel, window->options.tag.c_str());
    }

    if (const auto offset = window->options.follow_drag; offset && drag_source && drag_source->toplevel_drag && !drag_source->ended && !drag_source->carried) {
        xdg_toplevel_drag_v1_attach(drag_source->toplevel_drag, window->toplevel, static_cast<std::int32_t>(offset->x), static_cast<std::int32_t>(offset->y));
        drag_source->carried = window.get();
    }

    join_session(*window);

    // A first commit without a buffer requests the initial configure event.
    wl_surface_commit(window->surface);
    wl_display_flush(display);

    return window;
}

class wayland_layer_surface final : public wayland_shell_surface<layer_surface_backend, native_layer_options> {
public:
    zwlr_layer_surface_v1* layer = nullptr;
    aqr::size requested;

    wayland_layer_surface() = default;

    ~wayland_layer_surface() override {
        if (layer) {
            zwlr_layer_surface_v1_destroy(layer);
        }
    }

    void set_settings(const layer_settings& settings) override {
        if (settings == options.settings) {
            return;
        }

        apply(settings);
        wl_surface_commit(surface);
        wl_display_flush(connection->display);
    }

    void request_size(aqr::size size) override {
        if (size.width == requested.width && size.height == requested.height) {
            return;
        }

        requested = size;
        send_size();
        wl_surface_commit(surface);
        wl_display_flush(connection->display);
    }

    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override {
        return create_wayland_popup(connection, nullptr, layer, this, scaling.scale(), std::move(popup_options));
    }

    // Layer-shell settings are double-buffered.
    void apply(const layer_settings& settings) {
        const layer_settings previous = std::exchange(options.settings, settings);

        if (settings.layer != previous.layer && zwlr_layer_surface_v1_get_version(layer) >= ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION) {
            zwlr_layer_surface_v1_set_layer(layer, layer_value(settings.layer));
        }

        const auto& anchors = settings.anchors;
        std::uint32_t edges = 0;
        edges |= anchors.top ? ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP : 0;
        edges |= anchors.bottom ? ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM : 0;
        edges |= anchors.left ? ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT : 0;
        edges |= anchors.right ? ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT : 0;
        zwlr_layer_surface_v1_set_anchor(layer, edges);
        const auto& margins = settings.margins;
        zwlr_layer_surface_v1_set_margin(layer, units(margins.top), units(margins.right), units(margins.bottom), units(margins.left));
        send_exclusive_zone();
        zwlr_layer_surface_v1_set_keyboard_interactivity(layer, keyboard_value(settings.keyboard));
        send_size();

        if (settings.click_through) {
            wl_region* region = wl_compositor_create_region(connection->compositor);
            wl_surface_set_input_region(surface, region);
            wl_region_destroy(region);
        } else {
            wl_surface_set_input_region(surface, nullptr);
        }
    }

    // Zero leaves an axis to the compositor, which the protocol allows only for an axis anchored at
    // both edges.
    void send_size() {
        const auto& anchors = options.settings.anchors;
        const std::uint32_t width = anchors.left && anchors.right ? 0 : std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::ceil(requested.width)));
        const std::uint32_t height = anchors.top && anchors.bottom ? 0 : std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::ceil(requested.height)));
        zwlr_layer_surface_v1_set_size(layer, width, height);
    }

    void send_exclusive_zone() {
        const auto& settings = options.settings;

        if (!settings.auto_exclusive_zone) {
            const float zone = settings.exclusive_zone < 0 ? -1 : std::round(settings.exclusive_zone);
            zwlr_layer_surface_v1_set_exclusive_zone(layer, static_cast<std::int32_t>(zone));
            return;
        }

        // Compositors add the margin on the anchored edge to the zone.
        const auto& anchors = settings.anchors;
        float zone = 0;

        if (anchors.top != anchors.bottom && anchors.left == anchors.right) {
            zone = current_size.height;
        } else if (anchors.left != anchors.right && anchors.top == anchors.bottom) {
            zone = current_size.width;
        }

        zwlr_layer_surface_v1_set_exclusive_zone(layer, units(zone));
    }

    static std::int32_t units(float value) { return static_cast<std::int32_t>(std::lround(value)); }

    static std::uint32_t layer_value(shell_layer value) {
        switch (value) {
        case shell_layer::background:
            return ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
        case shell_layer::bottom:
            return ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
        case shell_layer::top:
            return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
        case shell_layer::overlay:
            return ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
        }
        return ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }

    std::uint32_t keyboard_value(layer_keyboard value) const {
        switch (value) {
        case layer_keyboard::none:
            return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
        case layer_keyboard::exclusive:
            return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
        case layer_keyboard::on_demand:
            if (zwlr_layer_surface_v1_get_version(layer) >= ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND_SINCE_VERSION) {
                return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
            }

            return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
        }
        return ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    }
};

void handle_layer_configure(void* data, zwlr_layer_surface_v1* layer, std::uint32_t serial, std::uint32_t width, std::uint32_t height) {
    auto& shown = *static_cast<wayland_layer_surface*>(data);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    // Zero leaves a dimension to the client.
    const aqr::size size{
        width > 0 ? static_cast<float>(width) : std::ceil(shown.requested.width),
        height > 0 ? static_cast<float>(height) : std::ceil(shown.requested.height),
    };
    const bool resized = !shown.is_configured || size.width != shown.current_size.width || size.height != shown.current_size.height;
    shown.is_configured = true;
    shown.current_size = size;

    if (!resized) {
        return;
    }

    if (shown.options.settings.auto_exclusive_zone) {
        shown.send_exclusive_zone();
    }

    if (shown.options.on_resize) {
        invoke_callback(shown.options.on_resize, size);
    }
}

void handle_layer_closed(void* data, zwlr_layer_surface_v1*) {
    auto& shown = *static_cast<wayland_layer_surface*>(data);

    if (shown.options.on_close) {
        invoke_callback(shown.options.on_close);
    }
}

constexpr zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = handle_layer_configure,
    .closed = handle_layer_closed,
};

std::expected<std::unique_ptr<layer_surface_backend>, std::string> wayland_display::create_layer_surface(native_layer_options options) {
    if (wl_display_get_error(display) != 0) {
        return std::unexpected(connection_error(display));
    }

    if (!layer_shell) {
        return std::unexpected("The Wayland compositor doesn't offer zwlr_layer_shell_v1");
    }

    auto shown = std::make_unique<wayland_layer_surface>();
    shown->connection = shared_from_this();
    shown->options = std::move(options);
    shown->requested = shown->options.size;
    shown->current_size = shown->options.size;
    shown->pending_size = shown->options.size;

    shown->surface = wl_compositor_create_surface(compositor);
    wl_surface_add_listener(shown->surface, &surface_listener<wayland_layer_surface>, shown.get());
    shown->scaling.start(*this, shown->surface, 1);

    if (shown->scaling.fractional) {
        wp_fractional_scale_v1_add_listener(shown->scaling.fractional, &fractional_scale_listener<wayland_layer_surface>, shown.get());
    }

    windows.emplace(shown->surface, shown.get());
    input_targets.emplace(shown->surface, shown.get());

    const layer_settings settings = shown->options.settings;
    shown->layer = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, shown->surface, find_output(shown->options.monitor), wayland_layer_surface::layer_value(settings.layer),
        shown->options.layer_namespace.c_str()
    );
    zwlr_layer_surface_v1_add_listener(shown->layer, &layer_surface_listener, shown.get());
    shown->apply(settings);
    wl_surface_commit(shown->surface);
    wl_display_flush(display);

    return shown;
}

void wayland_display::join_session(wayland_window& window) {
    const auto& name = window.options.session_name;

    if (!session_manager || name.empty()) {
        return;
    }

    auto& session = sessions[window.options.app_id];

    if (!session) {
        const auto file = session_file(window.options.app_id);

        if (!file) {
            sessions.erase(window.options.app_id);
            return;
        }

        session = std::make_unique<wayland_session>();
        session->file = *file;
        const auto id = stored_session_id(*file);
        session->session = xdg_session_manager_v1_get_session(
            session_manager, session_reason_value(window.options.session_reason), id.empty() ? nullptr : id.c_str()
        );
        xdg_session_v1_add_listener(session->session, &session_listener, session.get());
    }

    if (!session->session || !session->names.insert(name).second) {
        return;
    }

    window.toplevel_session = xdg_session_v1_restore_toplevel(session->session, window.toplevel, name.c_str());
    window.session = session.get();
}

std::expected<std::shared_ptr<display_backend>, std::string> connect_wayland(const std::string& name) {
    auto connection = std::make_shared<wayland_display>();
    connection->display = wl_display_connect(name.empty() ? nullptr : name.c_str());

    if (!connection->display) {
        return std::unexpected(
            std::format("Can't connect to a Wayland compositor: {}", errno_message(errno))
        );
    }

    connection->keyboard_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    if (!connection->keyboard_context) {
        return std::unexpected("Can't create an xkbcommon context");
    }

    connection->registry = wl_display_get_registry(connection->display);
    wl_registry_add_listener(connection->registry, &registry_listener, connection.get());

    if (wl_display_roundtrip(connection->display) < 0) {
        return std::unexpected(connection_error(connection->display));
    }

    if (!connection->compositor) {
        return std::unexpected("The Wayland compositor doesn't offer wl_compositor");
    }

    if (!connection->wm_base) {
        return std::unexpected("The Wayland compositor doesn't offer xdg_wm_base");
    }

    // Bound outputs send their descriptions in a subsequent roundtrip.
    if (!connection->outputs.empty() && wl_display_roundtrip(connection->display) < 0) {
        return std::unexpected(connection_error(connection->display));
    }

    return connection;
}

}
