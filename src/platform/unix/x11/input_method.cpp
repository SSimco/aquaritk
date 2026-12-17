module;

#include <errno.h>

#include <xcb-imdkit/encoding.h>
#include <xcb-imdkit/imclient.h>
#include <xcb/xcb.h>
#include <xkbcommon/xkbcommon.h>

#include "aqr_sd_bus.h"

module aqr.platform;

import std;
import :x11;
import :xkb;

namespace aqr::detail {

namespace {

constexpr log_category input_method_log{"aqr.platform.x11.input_method"};
constexpr const char* ibus_service = "org.freedesktop.IBus";
constexpr const char* ibus_path = "/org/freedesktop/IBus";
constexpr const char* ibus_context_interface = "org.freedesktop.IBus.InputContext";
constexpr std::uint32_t ibus_capabilities = 1 << 0 | 1 << 3 | 1 << 5;
constexpr std::uint32_t ibus_release = 1u << 30;
constexpr std::uint32_t ibus_purpose_free_form = 0;
constexpr std::uint32_t ibus_purpose_password = 8;
constexpr std::uint32_t ibus_hint_private = 1 << 11;

constexpr const char* fcitx_service = "org.fcitx.Fcitx5";
constexpr const char* fcitx_portal_service = "org.freedesktop.portal.Fcitx";
constexpr const char* fcitx_path = "/org/freedesktop/portal/inputmethod";
constexpr const char* fcitx_interface = "org.fcitx.Fcitx.InputMethod1";
constexpr const char* fcitx_context_interface = "org.fcitx.Fcitx.InputContext1";
// Preedit, formatted preedit and surrounding text, and for password fields, Password and Sensitive,
// from fcitx-utils/capabilityflags.h.
constexpr std::uint64_t fcitx_capabilities = 1 << 1 | 1 << 4 | 1 << 6;
constexpr std::uint64_t fcitx_password = 1 << 3 | 1ull << 36;

// Input methods take surrounding text in characters, and a long document in slices.
constexpr std::size_t surrounding_limit = 4000;

std::string_view trim_line(std::string_view text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.remove_suffix(1);
    }

    return text;
}

std::size_t character_count(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](char byte) { return (static_cast<unsigned char>(byte) & 0xc0) != 0x80; }));
}

std::optional<std::size_t> byte_offset(std::string_view text, std::size_t characters) {
    std::size_t seen = 0;

    for (std::size_t index = 0; index <= text.size(); ++index) {
        if (index == text.size() || (static_cast<unsigned char>(text[index]) & 0xc0) != 0x80) {
            if (seen == characters) {
                return index;
            }

            ++seen;
        }
    }

    return std::nullopt;
}

std::string keysym_text(xkb_keysym_t symbol) {
    std::array<char, 8> text{};
    const int length = xkb_keysym_to_utf8(symbol, text.data(), text.size());

    if (length <= 1 || (length == 2 && (static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7f))) {
        return {};
    }

    return {text.data(), static_cast<std::size_t>(length - 1)};
}

key_modifiers core_modifiers(std::uint32_t state) {
    return {.shift = (state & XCB_MOD_MASK_SHIFT) != 0, .control = (state & XCB_MOD_MASK_CONTROL) != 0, .alt = (state & XCB_MOD_MASK_1) != 0, .super = (state & XCB_MOD_MASK_4) != 0};
}

key_event symbol_event(xkb_keysym_t symbol, std::uint32_t state, bool release) {
    return {
        .type = release ? key_event_type::release : key_event_type::press,
        .key = translate_key(symbol),
        .modifiers = core_modifiers(state),
        .text = release ? std::string() : keysym_text(symbol),
    };
}

struct surrounding_slice {
    std::string text;
    std::size_t cursor = 0;
    std::size_t anchor = 0;
};

surrounding_slice slice_surrounding(const text_input_state& state) {
    const std::string_view text = state.surrounding_text;
    const std::size_t cursor = state.cursor_in_context();
    const std::size_t anchor = state.anchor_in_context();
    std::size_t start = 0;
    std::size_t end = text.size();

    if (text.size() > surrounding_limit) {
        start = cursor > surrounding_limit / 2 ? cursor - surrounding_limit / 2 : 0;
        end = std::min(text.size(), start + surrounding_limit);

        while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) {
            --start;
        }

        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) {
            ++end;
        }
    }

    const std::string_view part = text.substr(start, end - start);
    const auto characters = [&](std::size_t offset) { return character_count(part.substr(0, std::clamp(offset, start, end) - start)); };
    return {std::string(part), characters(cursor), characters(anchor)};
}

class dbus_input_method : public x11_input_method {
public:
    explicit dbus_input_method(x11_display& display) : display_(display) {}
    dbus_input_method(const dbus_input_method&) = delete;
    dbus_input_method& operator=(const dbus_input_method&) = delete;

    ~dbus_input_method() override {
        for (auto* slot : slots_) {
            sd_bus_slot_unref(slot);
        }

        if (bus_) {
            sd_bus_flush_close_unref(bus_);
        }
    }

    std::optional<wait_source> source() const override {
        if (!bus_ || broken_) {
            return std::nullopt;
        }

        const int events = sd_bus_get_events(bus_);
        return posix_wait_source{.fd = sd_bus_get_fd(bus_), .read = (events & 1) != 0, .write = (events & 4) != 0};
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        std::uint64_t timeout = 0;

        if (!bus_ || broken_ || sd_bus_get_timeout(bus_, &timeout) < 0 || timeout == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }

        return std::chrono::steady_clock::time_point(std::chrono::microseconds(timeout));
    }

    void dispatch() override {
        if (!bus_ || broken_) {
            return;
        }

        int status = 0;

        while ((status = sd_bus_process(bus_, nullptr)) > 0) {
        }

        if (status < 0 && status != -EAGAIN) {
            broken_ = true;
        }
    }

    void focus(xcb_window_t window, bool focused) override {
        if (focused) {
            window_ = window;
        } else if (window_ == window) {
            window_ = XCB_NONE;
        }
    }

    void update(const std::optional<text_input_state>& state, rect caret, bool) override {
        const bool active = state && window_ != XCB_NONE;

        if (active != active_) {
            active_ = active;
            call_barrier(active ? "FocusIn" : "FocusOut");

            if (active) {
                resets_ = state->resets;
                password_.reset();
            }
        }

        if (!active) {
            state_.reset();
            return;
        }

        if (state->resets != resets_) {
            resets_ = state->resets;
            call_barrier("Reset");
        }

        if (password_ != state->password) {
            password_ = state->password;
            set_content(state->password);
        }

        if (!state->password) {
            const auto slice = slice_surrounding(*state);

            if (!state_ || state_->surrounding_text != state->surrounding_text || state_->cursor != state->cursor || state_->anchor != state->anchor) {
                set_surrounding(slice);
            }
        }

        if (caret.x != caret_.x || caret.y != caret_.y || caret.width != caret_.width || caret.height != caret_.height) {
            caret_ = caret;
            set_caret(caret);
        }

        state_ = state;
    }

protected:
    void call_barrier(const char* member) {
        const xcb_window_t focused = active_ ? window_ : XCB_NONE;
        auto* barrier = new std::pair<dbus_input_method*, xcb_window_t>(this, focused);
        sd_bus_slot* slot = nullptr;

        if (sd_bus_call_method_async(bus_, &slot, service_.c_str(), context_.c_str(), context_interface_, member, handle_barrier, barrier, "") < 0) {
            delete barrier;
            current_target_ = focused;
            return;
        }

        sd_bus_slot_set_destroy_callback(slot, [](void* data) { delete static_cast<std::pair<dbus_input_method*, xcb_window_t>*>(data); });
        sd_bus_slot_set_floating(slot, 1);
        sd_bus_slot_unref(slot);
        ++barriers_;
        pending_target_ = focused;
    }

    static int handle_barrier(sd_bus_message*, void* data, sd_bus_error*) {
        auto& [method, target] = *static_cast<std::pair<dbus_input_method*, xcb_window_t>*>(data);

        if (--method->barriers_ == 0) {
            method->current_target_ = method->pending_target_;
        }

        return 0;
    }

    xcb_window_t signal_target() const { return current_target_; }

    void deliver(text_input_event event) { display_.deliver_text_input(std::move(event), signal_target()); }

    void delete_surrounding(std::int64_t offset, std::size_t count) {
        auto* target = display_.find(signal_target());

        if (!target || !target->text_input || target->text_input->password) {
            return;
        }

        const auto& state = *target->text_input;
        const auto range = character_range_to_bytes(state.surrounding_text, state.context_offset, state.cursor_in_context(), offset, count);

        if (range) {
            deliver({.delete_range = range});
        }
    }

    bool send_key(const char* member, sd_bus_message_handler_t answered, std::function<int(sd_bus_message*)> append, std::uint64_t serial) {
        if (!bus_ || broken_ || !active_) {
            return false;
        }

        sd_bus_message* call = nullptr;

        if (sd_bus_message_new_method_call(bus_, &call, service_.c_str(), context_.c_str(), context_interface_, member) < 0) {
            return false;
        }

        if (append(call) < 0) {
            sd_bus_message_unref(call);
            return false;
        }

        auto* pending = new key_call{this, serial};
        sd_bus_slot* slot = nullptr;
        const int status = sd_bus_call_async(bus_, &slot, call, answered, pending, 0);
        sd_bus_message_unref(call);

        if (status < 0) {
            delete pending;
            return false;
        }

        sd_bus_slot_set_destroy_callback(slot, [](void* data) { delete static_cast<key_call*>(data); });
        sd_bus_slot_set_floating(slot, 1);
        sd_bus_slot_unref(slot);
        return true;
    }

    static int answer_key(sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& pending = *static_cast<key_call*>(data);
        int used = 0;

        if (sd_bus_message_is_method_error(reply, nullptr) || sd_bus_message_read(reply, "b", &used) < 0) {
            used = 0;
        }

        pending.method->display_.key_answered(pending.serial, used != 0);
        return 0;
    }

    void call(const char* member, const char* types, auto... arguments) {
        if (bus_ && !broken_) {
            sd_bus_call_method_async(bus_, nullptr, service_.c_str(), context_.c_str(), context_interface_, member, nullptr, nullptr, types, arguments...);
        }
    }

    void watch(const char* member, sd_bus_message_handler_t handler) {
        sd_bus_slot* slot = nullptr;

        if (sd_bus_match_signal(bus_, &slot, nullptr, context_.c_str(), context_interface_, member, handler, this) >= 0) {
            slots_.push_back(slot);
        }
    }

    virtual void set_content(bool password) = 0;
    virtual void set_surrounding(const surrounding_slice& slice) = 0;
    virtual void set_caret(rect caret) = 0;

    struct key_call {
        dbus_input_method* method;
        std::uint64_t serial;
    };

    x11_display& display_;
    sd_bus* bus_ = nullptr;
    std::string service_;
    std::string context_;
    const char* context_interface_ = "";
    std::vector<sd_bus_slot*> slots_;
    xcb_window_t window_ = XCB_NONE;
    bool active_ = false;
    bool broken_ = false;
    std::size_t resets_ = 0;
    std::optional<bool> password_;
    std::optional<text_input_state> state_;
    rect caret_{-1, -1, -1, -1};
    std::size_t barriers_ = 0;
    xcb_window_t current_target_ = XCB_NONE;
    xcb_window_t pending_target_ = XCB_NONE;
};

std::optional<std::string> ibus_address(std::string_view display_name) {
    if (const char* address = std::getenv("IBUS_ADDRESS"); address && *address) {
        return std::string(address);
    }

    std::filesystem::path file;

    if (const char* configured = std::getenv("IBUS_ADDRESS_FILE"); configured && *configured) {
        file = configured;
    } else {
        std::string machine;

        for (const char* path : {"/var/lib/dbus/machine-id", "/etc/machine-id"}) {
            std::ifstream input(path);

            if (std::getline(input, machine) && !trim_line(machine).empty()) {
                machine = std::string(trim_line(machine));
                break;
            }
        }

        // IBus names the file after the display: "unix" for a local host, and the display number
        // without the screen.
        const auto colon = display_name.rfind(':');

        if (machine.empty() || colon == std::string_view::npos) {
            return std::nullopt;
        }

        std::string host(display_name.substr(0, colon));
        std::string number(display_name.substr(colon + 1));
        number = number.substr(0, number.find('.'));

        if (host.empty()) {
            host = "unix";
        }

        std::filesystem::path config;

        if (const char* home = std::getenv("XDG_CONFIG_HOME"); home && *home == '/') {
            config = home;
        } else if (const char* user = std::getenv("HOME"); user && *user == '/') {
            config = std::filesystem::path(user) / ".config";
        } else {
            return std::nullopt;
        }

        file = config / "ibus" / "bus" / std::format("{}-{}-{}", machine, host, number);
    }

    std::ifstream input(file);
    std::string line;

    while (std::getline(input, line)) {
        if (line.starts_with("IBUS_ADDRESS=")) {
            return std::string(trim_line(std::string_view(line).substr(13)));
        }
    }

    return std::nullopt;
}

// Reads an IBusText variant: a structure of its type name, attachments, the text and attributes.
std::optional<std::string> read_ibus_text(sd_bus_message* message) {
    const char* text = nullptr;

    if (sd_bus_message_enter_container(message, 'v', "(sa{sv}sv)") < 0 || sd_bus_message_enter_container(message, 'r', "sa{sv}sv") < 0 ||
        sd_bus_message_skip(message, "s") < 0 || sd_bus_message_skip(message, "a{sv}") < 0 || sd_bus_message_read(message, "s", &text) < 0 ||
        sd_bus_message_skip(message, "v") < 0 || sd_bus_message_exit_container(message) < 0 || sd_bus_message_exit_container(message) < 0) {
        return std::nullopt;
    }

    return std::string(text ? text : "");
}

class ibus_input_method final : public dbus_input_method {
public:
    explicit ibus_input_method(x11_display& display) : dbus_input_method(display) {}

    std::string_view name() const override { return "ibus"; }

    std::expected<void, std::string> start() {
        const auto address = ibus_address(display_.display_name);

        if (!address) {
            return std::unexpected("IBus isn't running for this display");
        }

        // IBus runs a bus of its own rather than using the session bus.
        if (sd_bus_new(&bus_) < 0 || sd_bus_set_address(bus_, address->c_str()) < 0 || sd_bus_set_bus_client(bus_, 1) < 0 || sd_bus_start(bus_) < 0) {
            return std::unexpected("Can't connect to IBus");
        }

        sd_bus_message* reply = nullptr;
        sd_bus_error error{};
        const char* path = nullptr;

        if (sd_bus_call_method(bus_, ibus_service, ibus_path, ibus_service, "CreateInputContext", &error, &reply, "s", "AquariTK") < 0 ||
            sd_bus_message_read(reply, "o", &path) < 0) {
            sd_bus_error_free(&error);
            sd_bus_message_unref(reply);
            return std::unexpected("IBus refused an input context");
        }

        service_ = ibus_service;
        context_ = path;
        context_interface_ = ibus_context_interface;
        sd_bus_message_unref(reply);
        call("SetCapabilities", "u", ibus_capabilities);
        watch("CommitText", handle_commit);
        watch("UpdatePreeditText", handle_preedit);
        watch("UpdatePreeditTextWithMode", handle_preedit);
        watch("ShowPreeditText", handle_show);
        watch("HidePreeditText", handle_hide);
        watch("DeleteSurroundingText", handle_delete);
        watch("ForwardKeyEvent", handle_forward);
        return {};
    }

    bool process_key(const xcb_key_press_event_t& event, std::uint64_t serial) override {
        const bool release = (event.response_type & 0x7f) == XCB_KEY_RELEASE;
        const auto symbol = static_cast<std::uint32_t>(xkb_state_key_get_one_sym(display_.key_state, event.detail));
        // IBus takes evdev codes, which are 8 less than X keycodes.
        const std::uint32_t code = event.detail - 8u;
        const std::uint32_t state = event.state | (release ? ibus_release : 0);
        return send_key("ProcessKeyEvent", answer_key, [=](sd_bus_message* call) { return sd_bus_message_append(call, "uuu", symbol, code, state); }, serial);
    }

private:
    void set_content(bool password) override {
        call("SetContentType", "uu", password ? ibus_purpose_password : ibus_purpose_free_form, password ? ibus_hint_private : 0u);
    }

    void set_surrounding(const surrounding_slice& slice) override {
        sd_bus_message* call = nullptr;

        if (sd_bus_message_new_method_call(bus_, &call, service_.c_str(), context_.c_str(), context_interface_, "SetSurroundingText") < 0) {
            return;
        }

        const bool built = sd_bus_message_open_container(call, 'v', "(sa{sv}sv)") >= 0 && sd_bus_message_open_container(call, 'r', "sa{sv}sv") >= 0 &&
                           sd_bus_message_append(call, "s", "IBusText") >= 0 && sd_bus_message_append(call, "a{sv}", 0) >= 0 &&
                           sd_bus_message_append(call, "s", slice.text.c_str()) >= 0 && sd_bus_message_open_container(call, 'v', "(sa{sv}av)") >= 0 &&
                           sd_bus_message_open_container(call, 'r', "sa{sv}av") >= 0 && sd_bus_message_append(call, "s", "IBusAttrList") >= 0 &&
                           sd_bus_message_append(call, "a{sv}", 0) >= 0 && sd_bus_message_append(call, "av", 0) >= 0 &&
                           sd_bus_message_close_container(call) >= 0 && sd_bus_message_close_container(call) >= 0 && sd_bus_message_close_container(call) >= 0 &&
                           sd_bus_message_close_container(call) >= 0 &&
                           sd_bus_message_append(call, "uu", static_cast<std::uint32_t>(slice.cursor), static_cast<std::uint32_t>(slice.anchor)) >= 0;

        if (built) {
            sd_bus_send(bus_, call, nullptr);
        }

        sd_bus_message_unref(call);
    }

    void set_caret(rect caret) override {
        call("SetCursorLocation", "iiii", static_cast<std::int32_t>(std::lround(caret.x)), static_cast<std::int32_t>(std::lround(caret.y)), static_cast<std::int32_t>(std::lround(caret.width)), static_cast<std::int32_t>(std::lround(caret.height)));
    }

    static int handle_commit(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& method = *static_cast<ibus_input_method*>(data);

        if (auto text = read_ibus_text(message)) {
            method.preedit_.clear();
            method.deliver({.commit = std::move(*text)});
        }

        return 0;
    }

    static int handle_preedit(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& method = *static_cast<ibus_input_method*>(data);
        auto text = read_ibus_text(message);
        std::uint32_t cursor = 0;
        int visible = 0;

        if (!text || sd_bus_message_read(message, "ub", &cursor, &visible) < 0) {
            return 0;
        }

        method.preedit_ = std::move(*text);
        method.preedit_cursor_ = cursor;
        method.preedit_visible_ = visible != 0;
        method.send_preedit();
        return 0;
    }

    static int handle_show(sd_bus_message*, void* data, sd_bus_error*) {
        auto& method = *static_cast<ibus_input_method*>(data);
        method.preedit_visible_ = true;
        method.send_preedit();
        return 0;
    }

    static int handle_hide(sd_bus_message*, void* data, sd_bus_error*) {
        auto& method = *static_cast<ibus_input_method*>(data);
        method.preedit_visible_ = false;
        method.send_preedit();
        return 0;
    }

    static int handle_delete(sd_bus_message* message, void* data, sd_bus_error*) {
        std::int32_t offset = 0;
        std::uint32_t count = 0;

        if (sd_bus_message_read(message, "iu", &offset, &count) >= 0) {
            static_cast<ibus_input_method*>(data)->delete_surrounding(offset, count);
        }

        return 0;
    }

    static int handle_forward(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& method = *static_cast<ibus_input_method*>(data);
        std::uint32_t symbol = 0;
        std::uint32_t code = 0;
        std::uint32_t state = 0;

        if (sd_bus_message_read(message, "uuu", &symbol, &code, &state) >= 0) {
            method.display_.deliver_key(method.signal_target(), symbol_event(symbol, state, (state & ibus_release) != 0));
        }

        return 0;
    }

    void send_preedit() {
        if (!preedit_visible_) {
            deliver({});
            return;
        }

        const auto cursor = byte_offset(preedit_, preedit_cursor_).value_or(preedit_.size());
        deliver({.preedit = preedit_, .preedit_cursor = std::pair{cursor, cursor}});
    }

    std::string preedit_;
    std::uint32_t preedit_cursor_ = 0;
    bool preedit_visible_ = false;
};

class fcitx_input_method final : public dbus_input_method {
public:
    explicit fcitx_input_method(x11_display& display) : dbus_input_method(display) {}

    std::string_view name() const override { return "fcitx"; }

    std::expected<void, std::string> start() {
        if (sd_bus_open_user(&bus_) < 0) {
            return std::unexpected("Can't connect to the session bus");
        }

        for (const char* candidate : {fcitx_service, fcitx_portal_service}) {
            sd_bus_message* reply = nullptr;
            sd_bus_error error{};
            const char* path = nullptr;
            const std::string display = std::format("x11:{}", display_.display_name);
            const int status = sd_bus_call_method(
                bus_, candidate, fcitx_path, fcitx_interface, "CreateInputContext", &error, &reply, "a(ss)", 2, "program", "AquariTK", "display", display.c_str()
            );

            if (status >= 0 && sd_bus_message_read(reply, "o", &path) >= 0) {
                service_ = candidate;
                context_ = path;
                context_interface_ = fcitx_context_interface;
                sd_bus_message_unref(reply);
                break;
            }

            sd_bus_error_free(&error);
            sd_bus_message_unref(reply);
        }

        if (context_.empty()) {
            return std::unexpected("Fcitx 5 isn't running");
        }

        call("SetCapability", "t", fcitx_capabilities);
        watch("CommitString", handle_commit);
        watch("UpdateFormattedPreedit", handle_preedit);
        watch("DeleteSurroundingText", handle_delete);
        watch("ForwardKey", handle_forward);
        return {};
    }

    bool process_key(const xcb_key_press_event_t& event, std::uint64_t serial) override {
        const bool release = (event.response_type & 0x7f) == XCB_KEY_RELEASE;
        const auto symbol = static_cast<std::uint32_t>(xkb_state_key_get_one_sym(display_.key_state, event.detail));
        const std::uint32_t code = event.detail;
        const std::uint32_t state = event.state;
        const std::uint32_t time = event.time;
        return send_key(
            "ProcessKeyEvent", answer_key,
            [=](sd_bus_message* call) { return sd_bus_message_append(call, "uuubu", symbol, code, state, release ? 1 : 0, time); }, serial
        );
    }

private:
    void set_content(bool password) override { call("SetCapability", "t", fcitx_capabilities | (password ? fcitx_password : 0)); }

    void set_surrounding(const surrounding_slice& slice) override {
        call("SetSurroundingText", "suu", slice.text.c_str(), static_cast<std::uint32_t>(slice.cursor), static_cast<std::uint32_t>(slice.anchor));
    }

    void set_caret(rect caret) override {
        call("SetCursorRect", "iiii", static_cast<std::int32_t>(std::lround(caret.x)), static_cast<std::int32_t>(std::lround(caret.y)), static_cast<std::int32_t>(std::lround(caret.width)), static_cast<std::int32_t>(std::lround(caret.height)));
    }

    static int handle_commit(sd_bus_message* message, void* data, sd_bus_error*) {
        const char* text = nullptr;

        if (sd_bus_message_read(message, "s", &text) >= 0) {
            static_cast<fcitx_input_method*>(data)->deliver({.commit = text ? text : ""});
        }

        return 0;
    }

    static int handle_preedit(sd_bus_message* message, void* data, sd_bus_error*) {
        std::string preedit;

        if (sd_bus_message_enter_container(message, 'a', "(si)") < 0) {
            return 0;
        }

        for (;;) {
            const char* part = nullptr;
            std::int32_t format = 0;
            const int status = sd_bus_message_read(message, "(si)", &part, &format);

            if (status <= 0) {
                break;
            }

            preedit += part ? part : "";
        }

        std::int32_t cursor = -1;

        if (sd_bus_message_exit_container(message) < 0 || sd_bus_message_read(message, "i", &cursor) < 0) {
            return 0;
        }

        // Fcitx gives the cursor in bytes, or -1 to hide it.
        text_input_event event{.preedit = preedit};

        if (cursor >= 0 && static_cast<std::size_t>(cursor) <= preedit.size()) {
            event.preedit_cursor = std::pair{static_cast<std::size_t>(cursor), static_cast<std::size_t>(cursor)};
        }

        static_cast<fcitx_input_method*>(data)->deliver(std::move(event));
        return 0;
    }

    static int handle_delete(sd_bus_message* message, void* data, sd_bus_error*) {
        std::int32_t offset = 0;
        std::uint32_t count = 0;

        if (sd_bus_message_read(message, "iu", &offset, &count) >= 0) {
            static_cast<fcitx_input_method*>(data)->delete_surrounding(offset, count);
        }

        return 0;
    }

    static int handle_forward(sd_bus_message* message, void* data, sd_bus_error*) {
        auto& method = *static_cast<fcitx_input_method*>(data);
        std::uint32_t symbol = 0;
        std::uint32_t state = 0;
        int release = 0;

        if (sd_bus_message_read(message, "uub", &symbol, &state, &release) >= 0) {
            method.display_.deliver_key(method.signal_target(), symbol_event(symbol, state, release != 0));
        }

        return 0;
    }
};

class xim_input_method final : public x11_input_method {
public:
    explicit xim_input_method(x11_display& display) : display_(display) {}
    xim_input_method(const xim_input_method&) = delete;
    xim_input_method& operator=(const xim_input_method&) = delete;

    ~xim_input_method() override {
        if (im_) {
            xcb_xim_close(im_);
            xcb_xim_destroy(im_);
        }
    }

    std::string_view name() const override { return "xim"; }
    bool handles_password() const override { return false; }
    bool answers_keys() const override { return false; }

    std::expected<void, std::string> start() {
        xcb_compound_text_init();
        im_ = xcb_xim_create(display_.connection, display_.screen_number, nullptr);

        if (!im_) {
            return std::unexpected("Can't create an XIM client");
        }

        static constexpr auto callbacks = [] {
            xcb_xim_im_callback table{};
            table.forward_event = handle_forward;
            table.commit_string = handle_commit;
            table.preedit_draw = handle_preedit_draw;
            table.preedit_caret = handle_preedit_caret;
            table.preedit_done = handle_preedit_done;
            table.disconnected = handle_disconnected;
            return table;
        }();
        xcb_xim_set_im_callback(im_, &callbacks, this);
        xcb_xim_set_use_utf8_string(im_, true);

        if (!xcb_xim_open(im_, handle_open, true, this)) {
            return std::unexpected("Can't open the XIM server");
        }

        return {};
    }

    bool filter_event(xcb_generic_event_t* event) override { return im_ && xcb_xim_filter_event(im_, event); }

    bool process_key(const xcb_key_press_event_t& event, std::uint64_t) override {
        if (!im_ || !ic_ || !focused_) {
            return false;
        }

        auto forwarded = event;
        return xcb_xim_forward_event(im_, ic_, &forwarded);
    }

    void focus(xcb_window_t window, bool focused) override {
        if (focused) {
            window_ = window;
        } else if (window_ == window) {
            window_ = XCB_NONE;
        }
    }

    void update(const std::optional<text_input_state>& state, rect caret, bool) override {
        const bool active = state && !state->password && window_ != XCB_NONE;

        if (!ic_ && active && opened_ && !creating_) {
            create_context();
        }

        if (!ic_) {
            return;
        }

        if (active && window_ != focus_window_) {
            focus_window_ = window_;
            xcb_xim_set_ic_values(im_, ic_, nullptr, nullptr, XCB_XIM_XNFocusWindow, &focus_window_, nullptr);
        }

        if (active != focused_) {
            focused_ = active;

            if (active) {
                xcb_xim_set_ic_focus(im_, ic_);
            } else {
                xcb_xim_unset_ic_focus(im_, ic_);
            }
        }

        if (active && state->resets != resets_) {
            resets_ = state->resets;
            preedit_.clear();
            xcb_xim_reset_ic(im_, ic_, nullptr, nullptr);
        }

        // The spot is the caret's place in the focus window.
        if (auto* target = display_.find(window_); active && target) {
            const xcb_point_t spot{
                static_cast<std::int16_t>(std::lround(caret.x) - target->root_x),
                static_cast<std::int16_t>(std::lround(caret.y + caret.height) - target->root_y),
            };

            if (spot.x != spot_.x || spot.y != spot_.y) {
                spot_ = spot;
                xcb_xim_nested_list list = xcb_xim_create_nested_list(im_, XCB_XIM_XNSpotLocation, &spot_, nullptr);
                xcb_xim_set_ic_values(im_, ic_, nullptr, nullptr, XCB_XIM_XNPreeditAttributes, &list, nullptr);
                std::free(list.data);
            }
        }

        display_.flush();
    }

private:
    void create_context() {
        if (window_ == XCB_NONE) {
            return;
        }

        creating_ = true;
        client_window_ = window_;
        const std::uint32_t style = XCB_IM_PreeditCallbacks | XCB_IM_StatusNothing;
        xcb_xim_create_ic(im_, handle_context, this, XCB_XIM_XNInputStyle, &style, XCB_XIM_XNClientWindow, &client_window_, XCB_XIM_XNFocusWindow, &client_window_, nullptr);
        focus_window_ = client_window_;
    }

    std::string decode(const char* text, std::size_t length) const {
        if (xcb_xim_get_encoding(im_) == XCB_XIM_UTF8_STRING) {
            return {text, length};
        }

        std::size_t converted = 0;
        char* utf8 = xcb_compound_text_to_utf8(text, length, &converted);

        if (!utf8) {
            return {};
        }

        std::string result(utf8, converted);
        std::free(utf8);
        return result;
    }

    void send_preedit() {
        std::string text;

        for (const auto& part : preedit_) {
            text += part;
        }

        std::size_t cursor = 0;

        for (std::size_t index = 0; index < std::min<std::size_t>(caret_, preedit_.size()); ++index) {
            cursor += preedit_[index].size();
        }

        display_.deliver_text_input({.preedit = text, .preedit_cursor = text.empty() ? std::nullopt : std::optional(std::pair{cursor, cursor})}, XCB_NONE);
    }

    static void handle_open(xcb_xim_t*, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        method.opened_ = true;

        if (auto* target = method.display_.text_input_target()) {
            method.window_ = target->window;
            method.create_context();
        }
    }

    static void handle_context(xcb_xim_t*, xcb_xic_t ic, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        method.creating_ = false;
        method.ic_ = ic;

        if (auto* target = method.display_.text_input_target(); ic && target) {
            method.focused_ = false;
            method.display_.text_input_changed(*target);
        }
    }

    static void handle_forward(xcb_xim_t*, xcb_xic_t, xcb_key_press_event_t* event, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        const bool release = (event->response_type & 0x7f) == XCB_KEY_RELEASE;

        if (auto* target = method.display_.keyboard_target) {
            method.display_.deliver_key(target->window, method.display_.make_key_event(event->detail, release ? key_event_type::release : key_event_type::press, false));
        }
    }

    static void handle_commit(xcb_xim_t*, xcb_xic_t, std::uint32_t flag, char* text, std::uint32_t length, std::uint32_t* symbols, std::size_t symbol_count, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);

        // XLookupChars is 2 and XLookupKeySym is 4.
        if ((flag & 2) != 0 && text) {
            method.preedit_.clear();
            method.display_.deliver_text_input({.commit = method.decode(text, length)}, XCB_NONE);
        } else if ((flag & 4) != 0 && symbol_count > 0) {
            if (auto* target = method.display_.keyboard_target) {
                method.display_.deliver_key(target->window, symbol_event(symbols[0], 0, false));
            }
        }
    }

    static void handle_preedit_draw(xcb_xim_t*, xcb_xic_t, xcb_im_preedit_draw_fr_t* frame, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        // Status bit 1 means the frame carries no string.
        const std::string text = (frame->status & 1) != 0 ? std::string()
                                                          : method.decode(reinterpret_cast<const char*>(frame->preedit_string), frame->length_of_preedit_string);
        std::vector<std::string> characters;

        for (std::size_t index = 0; index < text.size();) {
            std::size_t length = 1;

            while (index + length < text.size() && (static_cast<unsigned char>(text[index + length]) & 0xc0) == 0x80) {
                ++length;
            }

            characters.emplace_back(text.substr(index, length));
            index += length;
        }

        const std::size_t first = std::min<std::size_t>(frame->chg_first, method.preedit_.size());
        const std::size_t count = std::min<std::size_t>(frame->chg_length, method.preedit_.size() - first);
        method.preedit_.erase(method.preedit_.begin() + static_cast<std::ptrdiff_t>(first), method.preedit_.begin() + static_cast<std::ptrdiff_t>(first + count));
        method.preedit_.insert(method.preedit_.begin() + static_cast<std::ptrdiff_t>(first), characters.begin(), characters.end());
        method.caret_ = frame->caret;
        method.send_preedit();
    }

    static void handle_preedit_caret(xcb_xim_t*, xcb_xic_t, xcb_im_preedit_caret_fr_t* frame, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        method.caret_ = frame->position;
        method.send_preedit();
    }

    static void handle_preedit_done(xcb_xim_t*, xcb_xic_t, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        method.preedit_.clear();
        method.send_preedit();
    }

    static void handle_disconnected(xcb_xim_t*, void* data) {
        auto& method = *static_cast<xim_input_method*>(data);
        method.ic_ = 0;
        method.opened_ = false;
        method.focused_ = false;
    }

    x11_display& display_;
    xcb_xim_t* im_ = nullptr;
    xcb_xic_t ic_ = 0;
    bool opened_ = false;
    bool creating_ = false;
    bool focused_ = false;
    xcb_window_t window_ = XCB_NONE;
    xcb_window_t client_window_ = XCB_NONE;
    xcb_window_t focus_window_ = XCB_NONE;
    std::size_t resets_ = 0;
    xcb_point_t spot_{-1, -1};
    std::vector<std::string> preedit_;
    std::uint32_t caret_ = 0;
};

bool xim_servers(const x11_display& display) {
    auto* reply = xcb_get_property_reply(
        display.connection, xcb_get_property(display.connection, 0, display.root, display.atom(x11_atom::xim_servers), XCB_ATOM_ATOM, 0, 64), nullptr
    );
    const bool found = reply && reply->type == XCB_ATOM_ATOM && xcb_get_property_value_length(reply) > 0;
    std::free(reply);
    return found;
}

template <class Method>
std::unique_ptr<x11_input_method> try_start(x11_display& display, std::string& errors) {
    auto method = std::make_unique<Method>(display);

    if (auto started = method->start(); !started) {
        errors += std::format("{}: {}; ", method->name(), started.error());
        return nullptr;
    }

    return method;
}

}

std::unique_ptr<x11_input_method> create_input_method(x11_display& display) {
    const char* configured = std::getenv("AQR_IM_MODULE");
    std::string_view module = configured && *configured ? configured : "auto";
    std::string errors;

    if (module == "compose") {
        return nullptr;
    }

    const auto start = [&](std::string_view name) -> std::unique_ptr<x11_input_method> {
        if (name == "ibus") {
            return try_start<ibus_input_method>(display, errors);
        }

        if (name == "fcitx") {
            return try_start<fcitx_input_method>(display, errors);
        }

        if (name == "xim") {
            if (!xim_servers(display)) {
                errors += "xim: no XIM server is running; ";
                return nullptr;
            }

            return try_start<xim_input_method>(display, errors);
        }

        return nullptr;
    };

    if (module != "auto") {
        if (module != "ibus" && module != "fcitx" && module != "xim") {
            log_warning(input_method_log, "AQR_IM_MODULE \"{}\" isn't ibus, fcitx, xim, compose or auto. Using compose.", module);
            return nullptr;
        }

        auto method = start(module);

        if (!method) {
            log_warning(input_method_log, "The {} input method is unavailable ({}). Using compose.", module, errors);
        }

        return method;
    }

    // XMODIFIERS names the input method that the session chose, as @im=name.
    std::vector<std::string_view> order;

    if (const char* modifiers = std::getenv("XMODIFIERS")) {
        const std::string_view value = modifiers;

        if (const auto at = value.find("@im="); at != std::string_view::npos) {
            const std::string_view named = value.substr(at + 4, value.find('@', at + 4) - (at + 4));

            if (named.starts_with("fcitx")) {
                order.push_back("fcitx");
            } else if (named == "ibus") {
                order.push_back("ibus");
            } else if (!named.empty() && named != "none") {
                order.push_back("xim");
            }
        }
    }

    for (const std::string_view name : {"fcitx", "ibus", "xim"}) {
        if (!std::ranges::contains(order, name)) {
            order.push_back(name);
        }
    }

    for (const auto name : order) {
        if (auto method = start(name)) {
            log_info(input_method_log, "Using the {} input method", name);
            return method;
        }
    }

    log_debug(input_method_log, "No input method is available ({}). Using compose.", errors);
    return nullptr;
}

}
