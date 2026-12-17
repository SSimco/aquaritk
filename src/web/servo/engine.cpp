module aqr.web.servo;

import std;
import aqr.core;
import aqr.gfx;
import aqr.platform;
import :bridge;

namespace aqr::detail {

namespace {

constexpr log_category servo_log{"aqr.web.servo"};
std::atomic_flag servo_started;
std::mutex servo_wake_mutex;
wake_event* servo_wake_event = nullptr;
std::atomic<bool> servo_work_pending = false;

void wake_servo() noexcept {
    std::scoped_lock lock(servo_wake_mutex);
    servo_work_pending.store(true);

    if (servo_wake_event) {
        servo_wake_event->notify();
    }
}

void append_accessibility_node(const aqr_servo_accessibility_node* record, void* data) noexcept {
    constexpr auto roles = std::to_array({
        a11y::role::group,
        a11y::role::label,
        a11y::role::separator,
        a11y::role::list,
        a11y::role::document,
        a11y::role::heading,
        a11y::role::link,
    });
    static_assert(roles.size() == std::to_underlying(aqr_servo_accessibility_role::link) + 1);
    auto& tree = *static_cast<a11y::tree_update*>(data);
    a11y::node node;
    node.role = roles[std::to_underlying(record->role)];
    node.name.assign(record->name, record->name_length);
    node.bounds = {record->x, record->y, record->width, record->height};
    node.focusable = record->focusable;
    node.disabled = record->disabled;

    if (record->clickable) {
        node.actions.push_back(a11y::action::click);
    }

    if (record->parent == std::numeric_limits<std::size_t>::max()) {
        tree.root = record->id;
    } else {
        tree.nodes[record->parent].second.children.push_back(record->id);
    }

    if (record->focused) {
        tree.focus = record->id;
    }

    tree.nodes.emplace_back(record->id, std::move(node));
}

aqr_servo_modifiers servo_modifiers(key_modifiers keys) {
    return {.shift = keys.shift, .control = keys.control, .alt = keys.alt, .super = keys.super};
}

std::string servo_key_name(const key_event& event) {
    constexpr auto named = std::to_array<std::string_view>({
        "Unidentified",
        "Backspace",
        "Delete",
        "Enter",
        "Escape",
        "Tab",
        " ",
        "ArrowLeft",
        "ArrowRight",
        "ArrowUp",
        "ArrowDown",
        "Home",
        "End",
        "PageUp",
        "PageDown",
        "Insert",
        "ContextMenu",
        "Shift",
        "Control",
        "Alt",
        "Meta",
        "CapsLock",
        "NumLock",
        "ScrollLock",
        "PrintScreen",
        "Pause",
    });
    static_assert(named.size() == std::to_underlying(key::pause) + 1);

    if (event.key != key::unknown && event.key <= key::pause) {
        return std::string(named[std::to_underlying(event.key)]);
    }

    if (event.key >= key::f1 && event.key <= key::f24) {
        return std::format("F{}", 1 + std::to_underlying(event.key) - std::to_underlying(key::f1));
    }

    if (!event.text.empty()) {
        return event.text;
    }

    if (event.key >= key::a && event.key <= key::z) {
        const char first = event.modifiers.shift ? 'A' : 'a';
        return std::string(1, static_cast<char>(first + std::to_underlying(event.key) - std::to_underlying(key::a)));
    }

    if (const auto character = key_character(event.key)) {
        return std::string(1, *character);
    }

    return "Unidentified";
}

std::string_view servo_key_code(physical_key code) {
    constexpr auto names = std::to_array<std::string_view>({
        "Unidentified",
        "Backquote",
        "Backslash",
        "BracketLeft",
        "BracketRight",
        "Comma",
        "Digit0",
        "Digit1",
        "Digit2",
        "Digit3",
        "Digit4",
        "Digit5",
        "Digit6",
        "Digit7",
        "Digit8",
        "Digit9",
        "Equal",
        "IntlBackslash",
        "IntlRo",
        "IntlYen",
        "KeyA",
        "KeyB",
        "KeyC",
        "KeyD",
        "KeyE",
        "KeyF",
        "KeyG",
        "KeyH",
        "KeyI",
        "KeyJ",
        "KeyK",
        "KeyL",
        "KeyM",
        "KeyN",
        "KeyO",
        "KeyP",
        "KeyQ",
        "KeyR",
        "KeyS",
        "KeyT",
        "KeyU",
        "KeyV",
        "KeyW",
        "KeyX",
        "KeyY",
        "KeyZ",
        "Minus",
        "Period",
        "Quote",
        "Semicolon",
        "Slash",
        "AltLeft",
        "AltRight",
        "Backspace",
        "CapsLock",
        "ContextMenu",
        "ControlLeft",
        "ControlRight",
        "Enter",
        "MetaLeft",
        "MetaRight",
        "ShiftLeft",
        "ShiftRight",
        "Space",
        "Tab",
        "Convert",
        "KanaMode",
        "Lang1",
        "Lang2",
        "NonConvert",
        "Delete",
        "End",
        "Home",
        "Insert",
        "PageDown",
        "PageUp",
        "ArrowDown",
        "ArrowLeft",
        "ArrowRight",
        "ArrowUp",
        "NumLock",
        "Numpad0",
        "Numpad1",
        "Numpad2",
        "Numpad3",
        "Numpad4",
        "Numpad5",
        "Numpad6",
        "Numpad7",
        "Numpad8",
        "Numpad9",
        "NumpadAdd",
        "NumpadComma",
        "NumpadDecimal",
        "NumpadDivide",
        "NumpadEnter",
        "NumpadEqual",
        "NumpadMultiply",
        "NumpadSubtract",
        "Escape",
        "F1",
        "F2",
        "F3",
        "F4",
        "F5",
        "F6",
        "F7",
        "F8",
        "F9",
        "F10",
        "F11",
        "F12",
        "F13",
        "F14",
        "F15",
        "F16",
        "F17",
        "F18",
        "F19",
        "F20",
        "F21",
        "F22",
        "F23",
        "F24",
        "PrintScreen",
        "ScrollLock",
        "Pause",
        "AudioVolumeDown",
        "AudioVolumeMute",
        "AudioVolumeUp",
        "MediaPlayPause",
        "MediaStop",
        "MediaTrackNext",
        "MediaTrackPrevious",
    });
    static_assert(names.size() == std::to_underlying(physical_key::media_track_previous) + 1);
    return names[std::to_underlying(code)];
}

class servo_page_state {
public:
    explicit servo_page_state(web_page_host& host) : host_(&host) {}

    bool open(Servo* engine) {
        view_.reset(aqr_servo_open_page(
            engine,
            [](void* data) noexcept { static_cast<servo_page_state*>(data)->frame_ready_ = true; },
            [](bool loading, void* data) noexcept {
                auto& page = *static_cast<servo_page_state*>(data);
                page.loading_ = loading;
                page.frame_ready_ = true;
            },
            this
        ));
        return static_cast<bool>(view_);
    }

    void close() {
        host_ = nullptr;
        view_.reset();

        for (auto& [id, request] : scripts_) {
            post_script_result(std::move(request.done), std::unexpected("The page closed."));
        }

        scripts_.clear();
    }

    void resize(int width, int height, float scale) {
        if (width <= 0 || height <= 0 || !std::isfinite(scale) || scale <= 0) {
            return;
        }

        width_ = width;
        height_ = height;
        scale_ = scale;
        aqr_servo_resize(view_.get(), static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), scale);
        wake_servo();
    }

    void set_visible(bool visible) {
        visible_ = visible;

        if (visible_) {
            wake_servo();
        }
    }

    void set_focus(bool focused) {
        focused_ = focused;
        aqr_servo_focus(view_.get(), focused);
        wake_servo();
    }

    bool mouse(const mouse_event& event) {
        if (!visible_) {
            return false;
        }

        const float x = event.position.x * scale_;
        const float y = event.position.y * scale_;

        switch (event.type) {
        case mouse_event_type::enter:
        case mouse_event_type::move:
            aqr_servo_mouse_move(view_.get(), x, y);
            break;
        case mouse_event_type::leave:
        case mouse_event_type::cancel:
            aqr_servo_mouse_leave(view_.get());
            break;
        case mouse_event_type::press:
        case mouse_event_type::release: {
            if (event.button < mouse_button::left || event.button > mouse_button::forward) {
                return false;
            }

            const auto button = static_cast<std::uint16_t>(std::to_underlying(event.button) - std::to_underlying(mouse_button::left));
            aqr_servo_mouse_button(view_.get(), x, y, button, event.type == mouse_event_type::press);
            break;
        }
        case mouse_event_type::scroll:
            // Servo's wheel deltas point in the direction the content moves.
            aqr_servo_wheel(view_.get(), x, y, -event.scroll.x * scale_, -event.scroll.y * scale_, servo_modifiers(event.modifiers));
            break;
        }

        wake_servo();
        return true;
    }

    bool key(const key_event& event) const {
        if (!focused_ || !visible_) {
            return false;
        }

        const auto name = servo_key_name(event);
        const aqr_servo_key_event input{
            .key = name.c_str(),
            .code = servo_key_code(event.code).data(),
            .location = static_cast<std::uint32_t>(event.location),
            .pressed = event.type != key_event_type::release,
            .repeat = event.type == key_event_type::repeat,
            .modifiers = servo_modifiers(event.modifiers),
        };
        aqr_servo_key(view_.get(), &input);
        wake_servo();
        return true;
    }

    void load(std::string_view url) {
        if (!host_) {
            return;
        }

        if (url.contains('\0') || !valid_utf8(url)) {
            log_warning(servo_log, "Servo needs a UTF-8 URL without embedded NULs.");
            return;
        }

        web_navigation navigation{.url = std::string(url)};

        if (!host_->allow_navigation(navigation) || !host_) {
            return;
        }

        pending_url_ = std::move(navigation.url);
        wake_servo();
    }

    void reload() {
        if (!url_.empty()) {
            load(url_);
        }
    }

    void evaluate(std::string_view script, move_only_function<void(script_result)> done) {
        if (done) {
            scripts_.emplace(next_script_id_++, script_request{std::string(script), std::move(done)});
            wake_servo();
        }
    }

    bool accessibility_action(const a11y::action_request& request) {
        if (!view_ || request.action != a11y::action::click || !aqr_servo_accessibility_click(view_.get(), request.target)) {
            return false;
        }

        wake_servo();
        return true;
    }

    void update() {
        if (!host_) {
            return;
        }

        // Servo can discard a load while the initial about:blank navigation is pending.
        if (!loading_ && pending_url_) {
            auto url = std::exchange(pending_url_, std::nullopt);

            if (aqr_servo_load(view_.get(), url->c_str())) {
                loading_ = true;
                url_ = std::move(*url);
                host_->set_url(url_);
            } else {
                log_warning(servo_log, "Servo could not parse the URL.");
            }
        }

        if (!host_) {
            return;
        }

        if (!loading_) {
            start_scripts();
        }

        update_accessibility();

        if (!host_ || !visible_ || !std::exchange(frame_ready_, false)) {
            return;
        }

        shm_frame frame;
        aqr_servo_paint(view_.get(), loading_ ? nullptr : copy_frame, &frame);

        if (frame.width == width_ && frame.height == height_) {
            host_->show_frame(std::move(frame));
        }
    }

private:
    struct script_request {
        std::optional<std::string> script;
        move_only_function<void(script_result)> done;
    };

    void update_accessibility() {
        a11y::tree_update tree;

        if (!aqr_servo_accessibility_snapshot(view_.get(), scale_, []() noexcept { return a11y::new_node_id(); }, append_accessibility_node, &tree)) {
            return;
        }

        if (tree.root) {
            host_->set_accessibility_snapshot(std::move(tree));
        } else {
            host_->set_accessibility_snapshot(std::nullopt);
        }
    }

    void start_scripts() {
        for (auto next = scripts_.begin(); next != scripts_.end();) {
            auto& [id, request] = *next++;

            if (auto script = std::exchange(request.script, std::nullopt)) {
                aqr_servo_evaluate(view_.get(), script->data(), script->size(), id, script_finished);
            }
        }
    }

    static void post_script_result(move_only_function<void(script_result)> done, script_result result) {
        ui_scheduler().post([done = std::move(done), result = std::move(result)]() mutable { done(std::move(result)); });
    }

    static void script_finished(std::uint64_t id, bool success, const char* text, std::size_t length, void* user_data) noexcept {
        auto& page = *static_cast<servo_page_state*>(user_data);
        auto request = page.scripts_.extract(id);

        if (!request.empty()) {
            std::string value(text, length);
            auto result = success ? script_result(std::move(value)) : script_result(std::unexpected(std::move(value)));
            post_script_result(std::move(request.mapped().done), std::move(result));
        }
    }

    static void copy_frame(const std::uint8_t* data, std::uint32_t width, std::uint32_t height, void* user_data) noexcept {
        const auto* begin = reinterpret_cast<const std::byte*>(data);
        const auto bytes = static_cast<std::size_t>(width) * height * 4;
        std::vector<std::byte> owned(begin, begin + bytes);
        const std::span<const std::byte> pixels = owned;
        auto& frame = *static_cast<shm_frame*>(user_data);
        frame = shm_frame{
            .width = static_cast<int>(width),
            .height = static_cast<int>(height),
            .format = pixel_format::rgbx8,
            .pixels = pixels,
            .damage = {},
            .release = [owned = std::move(owned)] {},
        };
    }

    web_page_host* host_;
    std::unique_ptr<aqr_servo_view, decltype(&aqr_servo_close_page)> view_{nullptr, aqr_servo_close_page};
    std::string url_;
    std::optional<std::string> pending_url_;
    std::map<std::uint64_t, script_request> scripts_;
    std::uint64_t next_script_id_ = 0;
    int width_ = 1;
    int height_ = 1;
    float scale_ = 1.f;
    bool visible_ = false;
    bool focused_ = false;
    bool loading_ = true;
    bool frame_ready_ = false;
};

class servo_page final : public web_page {
public:
    servo_page(std::shared_ptr<web_engine> engine, std::shared_ptr<servo_page_state> state)
        : engine_(std::move(engine)), state_(std::move(state)) {}

    ~servo_page() override { state_->close(); }

    void resize(int width, int height, float scale) override { state_->resize(width, height, scale); }
    void set_visible(bool visible) override { state_->set_visible(visible); }
    void set_focus(bool focused) override { state_->set_focus(focused); }

    void load(std::string_view url) override {
        const auto state = state_;
        state->load(url);
    }

    void load_html(std::string_view html, std::string_view base_url) override {
        if (!base_url.empty()) {
            log_warning(servo_log, "Servo supports standalone HTML only.");
            return;
        }

        constexpr std::string_view hex = "0123456789ABCDEF";
        std::string url = "data:text/html;charset=utf-8,";

        for (const unsigned char byte : html) {
            url += '%';
            url += hex[byte >> 4];
            url += hex[byte & 0xf];
        }

        load(url);
    }

    void reload() override {
        const auto state = state_;
        state->reload();
    }

    void stop() override {}
    void go_back() override {}
    void go_forward() override {}

    void evaluate_script(std::string_view script, move_only_function<void(script_result)> done) override {
        state_->evaluate(script, std::move(done));
    }

    void post_message(std::string_view) override {}
    bool mouse(const mouse_event& event) override { return state_->mouse(event); }
    bool key(const key_event& event) override { return state_->key(event); }
    bool text_input(const text_input_event&) override { return false; }
    bool accessibility_action(const a11y::action_request& request) override { return state_->accessibility_action(request); }

private:
    std::shared_ptr<web_engine> engine_;
    std::shared_ptr<servo_page_state> state_;
};

class servo_engine final : public web_engine, public event_source, public std::enable_shared_from_this<servo_engine> {
public:
    explicit servo_engine(wake_event wake) : wake_(std::move(wake)) {
        registration_ = add_event_source(*this);
        {
            std::scoped_lock lock(servo_wake_mutex);
            servo_wake_event = &wake_;
        }

        servo_ = aqr_servo_start(wake_servo);
    }

    ~servo_engine() override {
        registration_.reset();
        {
            std::scoped_lock lock(servo_wake_mutex);
            servo_wake_event = nullptr;
        }
        aqr_servo_stop(servo_);
    }

    std::expected<std::unique_ptr<web_page>, std::string> create_page(web_page_host& host) override {
        auto page = std::make_shared<servo_page_state>(host);

        if (!page->open(servo_)) {
            return std::unexpected("Could not create Servo's software rendering context.");
        }

        std::erase_if(pages_, [](const auto& existing) { return existing.expired(); });
        pages_.push_back(page);
        return std::make_unique<servo_page>(shared_from_this(), std::move(page));
    }

    void prepare(std::vector<wait_source>& sources, std::optional<std::chrono::steady_clock::time_point>&) override {
        sources.push_back(wake_.source());
    }

    void dispatch() override {
        wake_.clear();

        if (!servo_work_pending.exchange(false)) {
            return;
        }

        const auto engine = shared_from_this();
        aqr_servo_dispatch(servo_);

        for (const auto& weak : std::vector(pages_)) {
            if (const auto page = weak.lock()) {
                page->update();
            }
        }
    }

private:
    wake_event wake_;
    event_source_registration registration_;
    Servo* servo_;
    std::vector<std::weak_ptr<servo_page_state>> pages_;
};

}

}

namespace aqr {

std::expected<std::shared_ptr<web_engine>, std::string> create_servo_engine() {
    auto wake = detail::wake_event::create();

    if (!wake) {
        return std::unexpected(std::move(wake).error());
    }

    if (detail::servo_started.test_and_set()) {
        return std::unexpected("Servo can only be started once per process.");
    }

    return std::make_shared<detail::servo_engine>(*std::move(wake));
}

}
