module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <bcrypt.h>
#include <directmanipulation.h>
#include <dwmapi.h>
#include <imm.h>
#include <interactioncontext.h>
#include <ole2.h>
#include <propsys.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shlobj.h>
#include <shlwapi.h>

module aqr.platform;

import std;

namespace aqr::detail {

std::vector<std::byte> win32_png_to_dib(std::span<const std::byte> bytes);
std::vector<std::byte> win32_dib_to_png(std::span<const std::byte> bytes);
class win32_text_services;
std::shared_ptr<win32_text_services> create_win32_text_services();
bool sync_win32_text_services(win32_text_services&, HWND window, HWND target, const std::optional<text_input_state>& state, RECT caret, std::function<void(text_input_event)> send);
void clear_win32_text_services(win32_text_services&);
void dispatch_win32_text_services(win32_text_services&);
bool key_win32_text_services(const win32_text_services&, const MSG& message);

namespace {

constexpr float wheel_notch_per_line = 5;
// Windows marks mouse messages that it makes from touch input with this signature.
constexpr LPARAM touch_signature_mask = 0xFFFFFF80;
constexpr LPARAM touch_signature = 0xFF515780;
// Since Windows 10 1607, this flag prevents ToUnicodeEx from consuming dead keys.
constexpr UINT keep_keyboard_state = 0x4;
constexpr wchar_t surface_class_name[] = L"AquariTKSurface";
constexpr UINT_PTR modal_timer_id = 1;
// DirectManipulation advances only on an explicit update.
constexpr UINT_PTR touchpad_timer_id = 2;
constexpr UINT_PTR drag_timer_id = 3;
constexpr UINT_PTR placement_timer_id = 4;
constexpr std::string_view uri_list_mime_type = "text/uri-list";
constexpr auto touchpad_idle_time = std::chrono::seconds(1);
// DirectManipulation moves content within a viewport, which only needs room to move.
constexpr RECT touchpad_viewport{0, 0, 1000, 1000};
constexpr wchar_t child_class_name[] = L"AquariTKChildSurface";
constexpr wchar_t helper_class_name[] = L"AquariTKHelper";
constexpr std::string_view windows_png_format = "PNG";
constexpr std::string_view png_mime_type = "image/png";

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string narrow(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
    return result;
}

std::string last_error() {
    return std::system_category().message(static_cast<int>(GetLastError()));
}

HINSTANCE this_module() {
    HMODULE module = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&this_module), &module
    );
    return module;
}

float dpi_scale(UINT dpi) {
    return static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI;
}

LONG to_pixels(float logical, float scale) {
    return std::lround(logical * scale);
}

std::string to_crlf(std::string_view text) {
    std::string result;
    result.reserve(text.size());

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == '\n' && (index == 0 || text[index - 1] != '\r')) {
            result += '\r';
        }

        result += text[index];
    }

    return result;
}

std::string from_crlf(std::string_view text) {
    std::string result;
    result.reserve(text.size());

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == '\r' && index + 1 < text.size() && text[index + 1] == '\n') {
            continue;
        }

        result += text[index];
    }

    return result;
}

bool is_text_type(std::string_view mime_type) {
    return mime_type == text_mime_type || mime_type == "text/plain";
}

key_modifiers held_modifiers() {
    const auto down = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
    return {.shift = down(VK_SHIFT), .control = down(VK_CONTROL), .alt = down(VK_MENU), .super = down(VK_LWIN) || down(VK_RWIN)};
}

aqr::key_locks toggled_locks() {
    const auto toggled = [](int key) { return (GetKeyState(key) & 1) != 0; };
    return {.caps_lock = toggled(VK_CAPITAL), .num_lock = toggled(VK_NUMLOCK), .scroll_lock = toggled(VK_SCROLL)};
}

physical_key extended_physical_key(unsigned code) {
    switch (code) {
    case 0x1C:
        return physical_key::numpad_enter;
    case 0x1D:
        return physical_key::control_right;
    case 0x35:
        return physical_key::numpad_divide;
    case 0x37:
        return physical_key::print_screen;
    case 0x38:
        return physical_key::alt_right;
    case 0x45:
        return physical_key::num_lock;
    case 0x46:
        return physical_key::pause;
    case 0x47:
        return physical_key::home;
    case 0x48:
        return physical_key::arrow_up;
    case 0x49:
        return physical_key::page_up;
    case 0x4B:
        return physical_key::arrow_left;
    case 0x4D:
        return physical_key::arrow_right;
    case 0x4F:
        return physical_key::end;
    case 0x50:
        return physical_key::arrow_down;
    case 0x51:
        return physical_key::page_down;
    case 0x52:
        return physical_key::insert;
    case 0x53:
        return physical_key::del;
    case 0x5B:
        return physical_key::meta_left;
    case 0x5C:
        return physical_key::meta_right;
    case 0x5D:
        return physical_key::context_menu;
    case 0x10:
        return physical_key::media_track_previous;
    case 0x19:
        return physical_key::media_track_next;
    case 0x20:
        return physical_key::audio_volume_mute;
    case 0x22:
        return physical_key::media_play_pause;
    case 0x24:
        return physical_key::media_stop;
    case 0x2E:
        return physical_key::audio_volume_down;
    case 0x30:
        return physical_key::audio_volume_up;
    default:
        return physical_key::unidentified;
    }
}

physical_key physical_key_from_scancode(unsigned code, bool extended) {
    using enum physical_key;

    if (extended) {
        return extended_physical_key(code);
    }

    static constexpr std::array<physical_key, 0x5A> main_block = {
        unidentified,
        escape,
        digit_1,
        digit_2,
        digit_3,
        digit_4,
        digit_5,
        digit_6,
        digit_7,
        digit_8,
        digit_9,
        digit_0,
        minus,
        equal,
        backspace,
        tab,
        key_q,
        key_w,
        key_e,
        key_r,
        key_t,
        key_y,
        key_u,
        key_i,
        key_o,
        key_p,
        bracket_left,
        bracket_right,
        enter,
        control_left,
        key_a,
        key_s,
        key_d,
        key_f,
        key_g,
        key_h,
        key_j,
        key_k,
        key_l,
        semicolon,
        quote,
        backquote,
        shift_left,
        backslash,
        key_z,
        key_x,
        key_c,
        key_v,
        key_b,
        key_n,
        key_m,
        comma,
        period,
        slash,
        shift_right,
        numpad_multiply,
        alt_left,
        space,
        caps_lock,
        f1,
        f2,
        f3,
        f4,
        f5,
        // Windows reports Pause as 0x45 without the extended flag, and Num Lock with it.
        f6,
        f7,
        f8,
        f9,
        f10,
        pause,
        scroll_lock,
        numpad_7,
        numpad_8,
        numpad_9,
        numpad_subtract,
        numpad_4,
        numpad_5,
        numpad_6,
        numpad_add,
        numpad_1,
        numpad_2,
        numpad_3,
        numpad_0,
        numpad_decimal,
        unidentified,
        unidentified,
        intl_backslash,
        f11,
        f12,
        numpad_equal,
    };

    if (code < main_block.size()) {
        return main_block.at(code);
    }

    if (code >= 0x64 && code <= 0x6E) {
        return static_cast<physical_key>(std::to_underlying(f13) + (code - 0x64));
    }

    switch (code) {
    case 0x70:
        return kana_mode;
    case 0x71:
        return lang_2;
    case 0x72:
        return lang_1;
    case 0x73:
        return intl_ro;
    case 0x76:
        return f24;
    case 0x79:
        return convert;
    case 0x7B:
        return non_convert;
    case 0x7D:
        return intl_yen;
    case 0x7E:
        return numpad_comma;
    default:
        return unidentified;
    }
}

key named_key(UINT virtual_key) {
    switch (virtual_key) {
    case VK_BACK:
        return key::backspace;
    case VK_DELETE:
        return key::del;
    case VK_RETURN:
        return key::enter;
    case VK_ESCAPE:
        return key::escape;
    case VK_TAB:
        return key::tab;
    case VK_SPACE:
        return key::space;
    case VK_LEFT:
        return key::left;
    case VK_RIGHT:
        return key::right;
    case VK_UP:
        return key::up;
    case VK_DOWN:
        return key::down;
    case VK_HOME:
        return key::home;
    case VK_END:
        return key::end;
    case VK_PRIOR:
        return key::page_up;
    case VK_NEXT:
        return key::page_down;
    case VK_INSERT:
        return key::insert;
    case VK_APPS:
        return key::menu;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
        return key::shift;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
        return key::control;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
        return key::alt;
    case VK_LWIN:
    case VK_RWIN:
        return key::super;
    case VK_CAPITAL:
        return key::caps_lock;
    case VK_NUMLOCK:
        return key::num_lock;
    case VK_SCROLL:
        return key::scroll_lock;
    case VK_SNAPSHOT:
        return key::print_screen;
    case VK_PAUSE:
        return key::pause;
    case VK_ADD:
        return key::plus;
    case VK_SUBTRACT:
        return key::minus;
    case VK_MULTIPLY:
        return key::asterisk;
    case VK_DIVIDE:
        return key::slash;
    case VK_DECIMAL:
        return key::period;
    default:
        break;
    }

    if (virtual_key >= VK_F1 && virtual_key <= VK_F24) {
        return static_cast<key>(std::to_underlying(key::f1) + (virtual_key - VK_F1));
    }

    if (virtual_key >= VK_NUMPAD0 && virtual_key <= VK_NUMPAD9) {
        return static_cast<key>(std::to_underlying(key::digit_0) + (virtual_key - VK_NUMPAD0));
    }

    if (virtual_key >= 'A' && virtual_key <= 'Z') {
        return static_cast<key>(std::to_underlying(key::a) + (virtual_key - 'A'));
    }

    return key::unknown;
}

key symbol_key(UINT virtual_key, UINT scancode, key_modifiers& modifiers) {
    std::array<BYTE, 256> state{};

    if (!GetKeyboardState(state.data())) {
        return key::unknown;
    }

    for (const int modifier : {VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU}) {
        state.at(static_cast<std::size_t>(modifier)) = 0;
    }

    const HKL layout = GetKeyboardLayout(0);
    const auto character = [&](bool shift) -> std::optional<wchar_t> {
        state.at(VK_SHIFT) = shift ? 0x80 : 0;
        state.at(VK_LSHIFT) = shift ? 0x80 : 0;
        state.at(VK_RSHIFT) = 0;
        std::array<wchar_t, 4> buffer{};

        if (ToUnicodeEx(virtual_key, scancode, state.data(), buffer.data(), static_cast<int>(buffer.size()), keep_keyboard_state, layout) != 1) {
            return std::nullopt;
        }

        return buffer[0];
    };
    const auto typed = character(modifiers.shift);

    if (!typed || *typed >= 0x80) {
        return key::unknown;
    }

    const key found = key_for_character(static_cast<char>(*typed));

    if (found != key::unknown && modifiers.shift && character(false) != typed) {
        modifiers.shift = false;
    }

    return found;
}

std::string typed_text(std::wstring_view text) {
    if (text.size() == 1 && (text[0] < 0x20 || text[0] == 0x7f)) {
        return {};
    }

    return narrow(text);
}

LPCWSTR cursor_resource(cursor_shape shape) {
    switch (shape) {
    case cursor_shape::arrow:
        return IDC_ARROW;
    case cursor_shape::text:
        return IDC_IBEAM;
    case cursor_shape::pointer:
        return IDC_HAND;
    case cursor_shape::resize_top:
    case cursor_shape::resize_bottom:
    case cursor_shape::resize_row:
        return IDC_SIZENS;
    case cursor_shape::resize_left:
    case cursor_shape::resize_right:
    case cursor_shape::resize_column:
        return IDC_SIZEWE;
    case cursor_shape::resize_top_left:
    case cursor_shape::resize_bottom_right:
        return IDC_SIZENWSE;
    case cursor_shape::resize_top_right:
    case cursor_shape::resize_bottom_left:
        return IDC_SIZENESW;
    // Windows has no hand cursors for grabbing.
    case cursor_shape::move:
    case cursor_shape::grab:
    case cursor_shape::grabbing:
        return IDC_SIZEALL;
    case cursor_shape::hidden:
        return nullptr;
    }

    return IDC_ARROW;
}

void show_cursor(cursor_shape shape) {
    const LPCWSTR resource = cursor_resource(shape);
    SetCursor(resource ? LoadCursorW(nullptr, resource) : nullptr);
}

WPARAM hit_test_for(window_edge edge) {
    switch (edge) {
    case window_edge::top:
        return HTTOP;
    case window_edge::bottom:
        return HTBOTTOM;
    case window_edge::left:
        return HTLEFT;
    case window_edge::right:
        return HTRIGHT;
    case window_edge::top_left:
        return HTTOPLEFT;
    case window_edge::top_right:
        return HTTOPRIGHT;
    case window_edge::bottom_left:
        return HTBOTTOMLEFT;
    case window_edge::bottom_right:
        return HTBOTTOMRIGHT;
    }

    return HTCAPTION;
}

LPARAM screen_lparam(POINT point) {
    return MAKELPARAM(static_cast<WORD>(static_cast<SHORT>(point.x)), static_cast<WORD>(static_cast<SHORT>(point.y)));
}

POINT lparam_point(LPARAM lparam) {
    return {static_cast<SHORT>(LOWORD(lparam)), static_cast<SHORT>(HIWORD(lparam))};
}

std::string monitor_name(const MONITORINFOEXW& info) {
    std::wstring_view device = info.szDevice;
    constexpr std::wstring_view prefix = L"\\\\.\\";

    if (device.starts_with(prefix)) {
        device.remove_prefix(prefix.size());
    }

    return narrow(device);
}

std::unordered_map<std::wstring, std::wstring> friendly_monitor_names() {
    UINT32 path_count = 0;
    UINT32 mode_count = 0;

    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
        return {};
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr) != ERROR_SUCCESS) {
        return {};
    }

    std::unordered_map<std::wstring, std::wstring> names;

    for (const auto& path : std::span(paths).first(path_count)) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof target;
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS && DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS) {
            names.emplace(source.viewGdiDeviceName, target.monitorFriendlyDeviceName);
        }
    }

    return names;
}

std::vector<HMONITOR> monitor_handles(const RECT* within) {
    std::vector<HMONITOR> found;
    EnumDisplayMonitors(
        nullptr, within,
        [](HMONITOR handle, HDC, LPRECT, LPARAM data) -> BOOL {
            reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(handle);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found)
    );
    return found;
}

std::optional<MONITORINFOEXW> monitor_info(HMONITOR handle) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;

    if (!GetMonitorInfoW(handle, &info)) {
        return std::nullopt;
    }

    return info;
}

HMONITOR find_monitor(const std::string& name) {
    for (const HMONITOR handle : monitor_handles(nullptr)) {
        if (const auto info = monitor_info(handle); info && monitor_name(*info) == name) {
            return handle;
        }
    }

    return nullptr;
}

std::vector<std::string> monitor_names_of(HWND window) {
    RECT bounds{};
    GetWindowRect(window, &bounds);
    std::vector<std::string> names;

    for (const HMONITOR handle : monitor_handles(&bounds)) {
        if (const auto info = monitor_info(handle)) {
            names.push_back(monitor_name(*info));
        }
    }

    return names;
}

HGLOBAL global_copy(std::span<const std::byte> bytes) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, std::max<std::size_t>(bytes.size(), 1));

    if (!memory) {
        return nullptr;
    }

    if (void* locked = GlobalLock(memory)) {
        std::ranges::copy(bytes, static_cast<std::byte*>(locked));
        GlobalUnlock(memory);
    }

    return memory;
}

// Windows versions before 10 20H1 ignore the dark frame attribute.
void follow_system_theme(HWND window) {
    DWORD light = 1;
    DWORD size = sizeof light;
    RegGetValueW(
        HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr,
        &light, &size
    );
    const BOOL dark = light == 0;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
}

// The shell uses the app ID to group taskbar windows.
void set_app_id(HWND window, std::string_view app_id) {
    // PKEY_AppUserModel_ID uses this GUID and property ID.
    constexpr PROPERTYKEY app_id_key{{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
    IPropertyStore* store = nullptr;

    if (FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&store)))) {
        return;
    }

    PROPVARIANT value{};

    if (!app_id.empty()) {
        const std::wstring wide = widen(app_id);
        const std::size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
        value.vt = VT_LPWSTR;
        value.pwszVal = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));

        if (value.pwszVal) {
            std::memcpy(value.pwszVal, wide.c_str(), bytes);
        } else {
            value.vt = VT_EMPTY;
        }
    }

    store->SetValue(app_id_key, value);
    store->Commit();
    PropVariantClear(&value);
    store->Release();
}

std::chrono::steady_clock::duration refresh_period() {
    DWM_TIMING_INFO timing{};
    timing.cbSize = sizeof timing;

    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &timing)) && timing.rateRefresh.uiNumerator > 0) {
        const double seconds = static_cast<double>(timing.rateRefresh.uiDenominator) / timing.rateRefresh.uiNumerator;
        return std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds));
    }

    return std::chrono::microseconds(16'667);
}

class win32_display;
class win32_window;
class win32_layer_surface;
class win32_popup;

}

std::optional<std::intptr_t> answer_object_request(void* window, std::uintptr_t wparam, std::intptr_t lparam);

namespace {

class win32_target {
public:
    std::shared_ptr<win32_display> connection;
    HWND hwnd = nullptr;
    float pixel_scale = 1;
    aqr::size logical_size;
    cursor_shape cursor = cursor_shape::arrow;
    std::optional<text_input_state> text_input;
    std::optional<point> last_pointer;
    std::vector<UINT32> contacts;
    std::function<void(HDC)> software_paint;
    std::expected<std::unique_ptr<software_surface_backend>, std::string> make_software_surface(bool alpha);
    bool edit_menu(point position, std::vector<edit_menu_item> items);
    bool frame_requested = false;
    bool is_configured = false;
    std::optional<aqr::size> pending_size;
    bool resize_pending = false;
    bool scale_pending = false;
    bool close_pending = false;
    std::optional<bool> focus_pending;
    bool reported_focus = false;

    win32_target() = default;
    win32_target(const win32_target&) = delete;
    win32_target& operator=(const win32_target&) = delete;
    virtual ~win32_target() = default;

    virtual void send(const mouse_event& event) = 0;
    virtual void send(const key_event& event) = 0;
    virtual void send(const text_input_event& event) = 0;
    virtual void send(const touch_event& event) = 0;
    virtual void send(const pinch_event& event) = 0;
    virtual bool send_pan(const pan_event& event) = 0;
    virtual win32_window& root() = 0;
    virtual bool takes_pointer() const { return true; }
    virtual LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam);

    virtual void notify() = 0;
    virtual bool notifications_pending() const {
        return resize_pending || scale_pending || close_pending || (focus_pending && *focus_pending != reported_focus);
    }
    virtual void notify_frame() = 0;

    point to_logical(POINT client) const {
        return {static_cast<float>(client.x) / pixel_scale, static_cast<float>(client.y) / pixel_scale};
    }

    POINT to_screen(point logical) const {
        POINT result{to_pixels(logical.x, pixel_scale), to_pixels(logical.y, pixel_scale)};
        ClientToScreen(hwnd, &result);
        return result;
    }

    void follow_client_size(int width, int height) {
        const aqr::size current = pending_size.value_or(logical_size);
        aqr::size next = current;

        if (to_pixels(next.width, pixel_scale) != width) {
            next.width = static_cast<float>(width) / pixel_scale;
        }

        if (to_pixels(next.height, pixel_scale) != height) {
            next.height = static_cast<float>(height) / pixel_scale;
        }

        if (next.width != current.width || next.height != current.height) {
            pending_size = next;
            resize_pending = true;
        }
    }

    void apply_cursor(cursor_shape shape);
    void apply_text_input(std::optional<text_input_state> state);
    void destroy();
    LRESULT handle_touch(UINT message, WPARAM wparam, LPARAM lparam);

protected:
    template <class Options>
    void notify_common(const Options& options, const auto& notify_window) {
        is_configured = true;

        if (const auto size = std::exchange(pending_size, std::nullopt)) {
            logical_size = *size;
        }

        if (std::exchange(scale_pending, false) && options.on_scale) {
            invoke_callback(options.on_scale, pixel_scale);
        }

        if (std::exchange(resize_pending, false) && options.on_resize) {
            invoke_callback(options.on_resize, logical_size);
        }

        notify_window();

        if (focus_pending && *focus_pending != reported_focus) {
            reported_focus = *std::exchange(focus_pending, std::nullopt);

            if (options.on_focus) {
                invoke_callback(options.on_focus, reported_focus);
            }
        }

        focus_pending.reset();

        if (std::exchange(close_pending, false) && options.on_close) {
            invoke_callback(options.on_close);
        }
    }
};

class win32_software_surface final : public software_surface_backend {
public:
    win32_software_surface(win32_target& target, bool alpha) : target_(target), previous_style_(GetWindowLongPtrW(target.hwnd, GWL_EXSTYLE)), requested_alpha_(alpha) {
        alpha_ = alpha && !(GetWindowLongPtrW(target.hwnd, GWL_STYLE) & WS_CAPTION);
        if (alpha_) {
            SetWindowLongPtrW(target.hwnd, GWL_EXSTYLE, previous_style_ | WS_EX_LAYERED);
        }
        target_.software_paint = [this](HDC destination) {
            if (bitmap_ && !alpha_) {
                BitBlt(destination, 0, 0, width_, height_, dc_, 0, 0, SRCCOPY);
            }
        };
    }
    ~win32_software_surface() override {
        target_.software_paint = {};
        reset();
        if (alpha_) {
            SetWindowLongPtrW(target_.hwnd, GWL_EXSTYLE, (GetWindowLongPtrW(target_.hwnd, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED)) | (previous_style_ & WS_EX_LAYERED));
        }
    }
    bool supports_alpha() const override { return alpha_; }
    void on_ready(std::function<void()>) override {}
    std::expected<std::optional<software_buffer>, std::string> acquire(int width, int height) override {
        const bool alpha = requested_alpha_ && !(GetWindowLongPtrW(target_.hwnd, GWL_STYLE) & WS_CAPTION);
        if (alpha != alpha_) {
            const auto style = GetWindowLongPtrW(target_.hwnd, GWL_EXSTYLE);
            SetWindowLongPtrW(target_.hwnd, GWL_EXSTYLE, alpha ? style | WS_EX_LAYERED : style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
            alpha_ = alpha;
        }
        GdiFlush();
        if (width != width_ || height != height_) {
            reset();
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            dc_ = CreateCompatibleDC(nullptr);
            void* pixels = nullptr;
            bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (!dc_ || !bitmap_) {
                reset();
                return std::unexpected("Cannot create the window bitmap.");
            }
            previous_bitmap_ = SelectObject(dc_, bitmap_);
            width_ = width;
            height_ = height;
            pixels_ = {static_cast<std::uint8_t*>(pixels), static_cast<std::size_t>(width) * height * 4};
        }
        return software_buffer{width_, height_, static_cast<std::size_t>(width_) * 4, pixels_, true};
    }
    std::expected<void, std::string> submit() override {
        BOOL result = FALSE;
        if (alpha_) {
            SIZE size{width_, height_};
            POINT source{};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            result = UpdateLayeredWindow(target_.hwnd, nullptr, nullptr, &size, dc_, &source, 0, &blend, ULW_ALPHA);
        } else {
            HDC destination = GetDC(target_.hwnd);
            result = BitBlt(destination, 0, 0, width_, height_, dc_, 0, 0, SRCCOPY);
            ReleaseDC(target_.hwnd, destination);
        }
        if (!result) {
            return std::unexpected("Cannot present the window bitmap.");
        }
        return {};
    }

private:
    void reset() {
        GdiFlush();
        if (previous_bitmap_) {
            SelectObject(dc_, std::exchange(previous_bitmap_, nullptr));
        }
        if (bitmap_) {
            DeleteObject(std::exchange(bitmap_, nullptr));
        }
        if (dc_) {
            DeleteDC(std::exchange(dc_, nullptr));
        }
        pixels_ = {};
        width_ = height_ = 0;
    }
    win32_target& target_;
    LONG_PTR previous_style_;
    bool requested_alpha_ = false;
    bool alpha_ = false;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_bitmap_ = nullptr;
    std::span<std::uint8_t> pixels_;
    int width_ = 0, height_ = 0;
};

std::expected<std::unique_ptr<software_surface_backend>, std::string> win32_target::make_software_surface(bool alpha) {
    return std::make_unique<win32_software_surface>(*this, alpha);
}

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
    } else if constexpr (std::same_as<event_type, touch_event>) {
        if (options.on_touch) {
            invoke_callback(options.on_touch, event);
        }
    } else if constexpr (std::same_as<event_type, pinch_event>) {
        if (options.on_pinch) {
            invoke_callback(options.on_pinch, event);
        }
    } else {
        if (options.on_text_input) {
            invoke_callback(options.on_text_input, event);
        }
    }
}

bool deliver_pan(const auto& options, const pan_event& event) {
    if (options.on_pan_or_scroll) {
        return invoke_callback(options.on_pan_or_scroll, event);
    }

    if (options.on_pan) {
        invoke_callback(options.on_pan, event);
        return true;
    }

    return false;
}

class win32_display final : public display_backend, public keyboard_layout, public std::enable_shared_from_this<win32_display> {
public:
    HINSTANCE instance = nullptr;
    HWND helper = nullptr;
    std::unordered_map<HWND, win32_target*> targets;
    std::vector<win32_popup*> grabs;
    win32_target* hovered = nullptr;
    win32_target* pressed = nullptr;
    unsigned buttons_down = 0;
    bool changing_capture = false;
    win32_window* focused = nullptr;
    win32_target* keyboard_target = nullptr;
    std::vector<std::pair<UINT, clipboard_format>> clipboard;
    std::string primary_selection;
    std::shared_ptr<win32_text_services> text_services;
    bool tsf_active = false;
    std::uint64_t ime_generation = 0;
    std::set<std::pair<std::string, std::string>> named_windows;
    std::function<void()> on_monitors;
    bool monitors_pending = false;
    aqr::key_locks locks = toggled_locks();
    std::function<void()> on_key_locks;
    std::vector<std::function<void()>> deferred;
    // File drops need OLE, which fails when the thread already joined the multithreaded apartment.
    bool ole_initialized = false;
    bool drag_pending = false;
    HWND drag_window = nullptr;
    HWND carried_window = nullptr;
    point carry_offset;
    bool carried_enabled = false;
    std::function<void()> on_modal_loop;
    int modal_loops = 0;
    bool in_modal_tick = false;
    std::chrono::steady_clock::duration frame_period = refresh_period();
    std::chrono::steady_clock::time_point last_frame;

    win32_display() = default;
    win32_display(const win32_display&) = delete;
    win32_display& operator=(const win32_display&) = delete;

    ~win32_display() override {
        if (active_keyboard_layout() == this) {
            active_keyboard_layout() = nullptr;
        }

        if (helper) {
            DestroyWindow(helper);
        }

        text_services.reset();

        if (ole_initialized) {
            OleUninitialize();
        }
    }

    void wait(std::optional<std::chrono::steady_clock::time_point> deadline, std::span<const wait_source> sources) override {
        if (work_pending()) {
            return;
        }

        std::vector<HANDLE> handles;

        for (const auto& source : sources) {
            if (const auto* native = std::get_if<win32_wait_source>(&source); native && native->handle) {
                handles.push_back(native->handle);
            }
        }

        detail::require(handles.size() < MAXIMUM_WAIT_OBJECTS, "Windows can wait on at most 63 sources");

        if (const auto frame = next_frame(); frame && (!deadline || *frame < *deadline)) {
            deadline = frame;
        }

        DWORD timeout = INFINITE;

        if (deadline) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*deadline - std::chrono::steady_clock::now()).count();
            timeout = static_cast<DWORD>(std::clamp<long long>(left, 0, INFINITE - 1));
        }

        MsgWaitForMultipleObjectsEx(static_cast<DWORD>(handles.size()), handles.data(), timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

    std::expected<void, std::string> dispatch() override {
        MSG message{};

        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message != WM_QUIT && !(tsf_active && key_win32_text_services(*text_services, message))) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            run_deferred();
        }

        run_deferred();
        notify();
        run_frames();
        return {};
    }

    void flush() override {}

    std::expected<std::unique_ptr<window_backend>, std::string> create_window(native_window_options options, const window_backend* parent) override;
    std::expected<std::unique_ptr<layer_surface_backend>, std::string> create_layer_surface(native_layer_options options) override;
    void attach_input(win32_window& window);
    bool start_drag(win32_window& window, native_drag drag);
    void carry(win32_window& window);
    void move_carried_window();

    std::vector<monitor> monitors() const override;
    void set_monitors_handler(std::function<void()> handler) override { on_monitors = std::move(handler); }
    aqr::key_locks key_locks() const override { return locks; }
    void set_key_locks_handler(std::function<void()> handler) override { on_key_locks = std::move(handler); }

    void update_key_locks() {
        if (const auto current = toggled_locks(); current != locks) {
            locks = current;

            if (on_key_locks) {
                invoke_callback(on_key_locks);
            }
        }
    }
    void set_modal_loop_handler(std::function<void()> handler) override { on_modal_loop = std::move(handler); }
    bool system_drag_active() const override { return drag_window != nullptr; }

    void modal_tick() {
        if (in_modal_tick) {
            return;
        }

        struct tick_scope {
            bool& running;
            explicit tick_scope(bool& flag) : running(flag) { running = true; }
            ~tick_scope() { running = false; }
            tick_scope(const tick_scope&) = delete;
            tick_scope& operator=(const tick_scope&) = delete;
        } scope(in_modal_tick);

        notify();
        run_frames();

        if (on_modal_loop) {
            invoke_callback(on_modal_loop);
        }
    }

    UINT modal_timer_period() const {
        return static_cast<UINT>(std::max<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(frame_period).count(), 1));
    }

    std::string label(physical_key value) const override;

    win32_target* find(HWND hwnd) const {
        const auto found = targets.find(hwnd);
        return found == targets.end() ? nullptr : found->second;
    }

    void defer(std::function<void()> action) { deferred.push_back(std::move(action)); }

    win32_target* target_at(POINT screen) const {
        HWND hit = WindowFromPoint(screen);

        while (hit && (GetWindowLongPtrW(hit, GWL_STYLE) & WS_CHILD) != 0 && !find(hit)) {
            hit = GetAncestor(hit, GA_PARENT);
        }

        while (hit) {
            auto* target = find(hit);

            if (!target) {
                return nullptr;
            }

            if (target->takes_pointer()) {
                return target;
            }

            do {
                hit = GetWindow(hit, GW_HWNDNEXT);
            } while (hit && !contains(hit, screen));
        }

        return nullptr;
    }

    static bool contains(HWND hwnd, POINT screen) {
        RECT bounds{};
        return IsWindowVisible(hwnd) && GetWindowRect(hwnd, &bounds) && PtInRect(&bounds, screen);
    }

    void route_mouse(win32_target& receiver, UINT message, WPARAM wparam, LPARAM lparam);
    void deliver_scroll(win32_target& receiver, point scroll);
    void hover(win32_target* target, POINT screen);
    void cancel_press();
    void update_capture();
    void dismiss_grabs();
    void update_keyboard();
    void forget(win32_target& target);
    void deliver_key(win32_window& window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT deliver_composition(win32_window& window, LPARAM lparam);

    bool open_clipboard() const {
        // Another application can hold the clipboard open for a moment.
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (OpenClipboard(helper)) {
                return true;
            }

            Sleep(1);
        }

        return false;
    }

    static UINT clipboard_id(std::string_view mime_type) {
        if (is_text_type(mime_type)) {
            return CF_UNICODETEXT;
        }

        return RegisterClipboardFormatW(widen(mime_type == png_mime_type ? windows_png_format : mime_type).c_str());
    }

    static std::string mime_type_of(UINT format) {
        if (format == CF_DIB || format == CF_DIBV5) {
            return std::string(png_mime_type);
        }

        if (format == CF_UNICODETEXT) {
            return std::string(text_mime_type);
        }

        // Registered formats start at 0xC000. The others are the system's, which have no MIME type.
        if (format < 0xC000) {
            return {};
        }

        std::array<wchar_t, 256> name{};
        const int length = GetClipboardFormatNameW(format, name.data(), static_cast<int>(name.size()));
        const std::string found = narrow({name.data(), static_cast<std::size_t>(std::max(length, 0))});
        return found == windows_png_format ? std::string(png_mime_type) : found;
    }

    void set_clipboard(std::vector<clipboard_format> formats) {
        if (!open_clipboard()) {
            return;
        }

        EmptyClipboard();
        clipboard.clear();

        for (auto& format : formats) {
            const UINT id = clipboard_id(format.mime_type);

            if (id == 0 || std::ranges::contains(clipboard, id, &std::pair<UINT, clipboard_format>::first)) {
                continue;
            }

            if (format.mime_type == png_mime_type) {
                clipboard.emplace_back(CF_DIBV5, format);
                SetClipboardData(CF_DIBV5, nullptr);
            }

            clipboard.emplace_back(id, std::move(format));
            // Rendered with WM_RENDERFORMAT when an application pastes it.
            SetClipboardData(id, nullptr);
        }

        CloseClipboard();
    }

    std::vector<std::string> clipboard_mime_types() const {
        if (!open_clipboard()) {
            return {};
        }

        std::vector<std::string> types;

        for (UINT format = EnumClipboardFormats(0); format != 0; format = EnumClipboardFormats(format)) {
            if (auto type = mime_type_of(format); !type.empty() && !std::ranges::contains(types, type)) {
                types.push_back(std::move(type));
            }
        }

        CloseClipboard();
        return types;
    }

    std::optional<std::vector<std::byte>> read_clipboard(std::string_view mime_type) const {
        UINT id = clipboard_id(mime_type);

        if (GetClipboardOwner() == helper) {
            const auto found = std::ranges::find(clipboard, id, &std::pair<UINT, clipboard_format>::first);
            return found == clipboard.end() ? std::nullopt : std::optional(invoke_callback(found->second.data));
        }

        if (!open_clipboard()) {
            return std::nullopt;
        }

        std::optional<std::vector<std::byte>> result;
        HANDLE data = GetClipboardData(id);

        if (!data && mime_type == png_mime_type) {
            id = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5 : CF_DIB;
            data = GetClipboardData(id);
        }

        if (data) {
            if (const void* locked = GlobalLock(data)) {
                const std::size_t size = GlobalSize(data);

                if (id == CF_UNICODETEXT) {
                    const std::wstring_view wide(static_cast<const wchar_t*>(locked), size / sizeof(wchar_t));
                    const std::string text = from_crlf(narrow(wide.substr(0, wide.find(L'\0'))));
                    const auto bytes = std::as_bytes(std::span(text));
                    result.emplace(bytes.begin(), bytes.end());
                } else {
                    const std::span bytes(static_cast<const std::byte*>(locked), size);
                    result.emplace(bytes.begin(), bytes.end());
                }

                GlobalUnlock(data);
            }
        }

        CloseClipboard();

        if (result && (id == CF_DIBV5 || id == CF_DIB)) {
            auto png = win32_dib_to_png(*result);
            return png.empty() ? std::nullopt : std::optional(std::move(png));
        }

        return result;
    }

    HGLOBAL render(UINT id) const {
        const auto found = std::ranges::find(clipboard, id, &std::pair<UINT, clipboard_format>::first);

        if (found == clipboard.end()) {
            return nullptr;
        }

        const auto bytes = found->second.data();

        if (id == CF_DIBV5) {
            const auto dib = win32_png_to_dib(bytes);
            return dib.empty() ? nullptr : global_copy(dib);
        }

        if (id != CF_UNICODETEXT) {
            return global_copy(bytes);
        }

        std::wstring wide = widen(to_crlf({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
        wide += L'\0';
        return global_copy(std::as_bytes(std::span(wide)));
    }

    LRESULT handle_helper(UINT message, WPARAM wparam, LPARAM lparam) {
        switch (message) {
        case WM_RENDERFORMAT:
            if (HGLOBAL data = render(static_cast<UINT>(wparam))) {
                SetClipboardData(static_cast<UINT>(wparam), data);
            }

            return 0;
        case WM_RENDERALLFORMATS:
            if (OpenClipboard(helper)) {
                if (GetClipboardOwner() == helper) {
                    for (const auto& [id, format] : clipboard) {
                        if (HGLOBAL data = render(id)) {
                            SetClipboardData(id, data);
                        }
                    }
                }

                CloseClipboard();
            }

            return 0;
        case WM_TIMER:
            if (wparam == drag_timer_id && drag_window) {
                move_carried_window();
                modal_tick();
                return 0;
            }

            return DefWindowProcW(helper, message, wparam, lparam);
        case WM_DESTROYCLIPBOARD:
            clipboard.clear();
            return 0;
        case WM_DISPLAYCHANGE:
            frame_period = refresh_period();
            monitors_pending = true;
            return 0;
        default:
            return DefWindowProcW(helper, message, wparam, lparam);
        }
    }

private:
    void run_deferred() {
        for (;;) {
            if (text_services) {
                dispatch_win32_text_services(*text_services);
            }

            if (deferred.empty()) {
                return;
            }

            auto actions = std::exchange(deferred, {});

            for (auto& action : actions) {
                action();
            }
        }
    }

    std::vector<win32_target*> snapshot() const {
        std::vector<win32_target*> result;
        result.reserve(targets.size());

        for (const auto& [hwnd, target] : targets) {
            result.push_back(target);
        }

        return result;
    }

    bool alive(const win32_target* target) const {
        return std::ranges::any_of(targets, [target](const auto& entry) { return entry.second == target; });
    }

    bool work_pending() const {
        return monitors_pending || !deferred.empty() ||
               std::ranges::any_of(targets, [](const auto& entry) { return entry.second->notifications_pending(); });
    }

    void notify() {
        for (win32_target* target : snapshot()) {
            if (alive(target)) {
                target->notify();
            }
        }

        if (std::exchange(monitors_pending, false) && on_monitors) {
            invoke_callback(on_monitors);
        }
    }

    bool frame_due(const win32_target& target) const;

    std::optional<std::chrono::steady_clock::time_point> next_frame() const {
        const bool requested = std::ranges::any_of(targets, [this](const auto& entry) { return frame_due(*entry.second); });
        return requested ? std::optional(last_frame + frame_period) : std::nullopt;
    }

    // Windows has no frame callbacks, so frames follow the refresh rate while the window shows.
    void run_frames() {
        const auto now = std::chrono::steady_clock::now();

        if (now < last_frame + frame_period) {
            return;
        }

        bool ran = false;

        for (win32_target* target : snapshot()) {
            if (alive(target) && frame_due(*target)) {
                target->frame_requested = false;
                ran = true;
                target->notify_frame();
            }
        }

        if (ran) {
            last_frame = now;
        }
    }
};

LRESULT CALLBACK surface_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
    if (message == WM_NCCREATE) {
        const auto* created = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        auto* target = static_cast<win32_target*>(created->lpCreateParams);
        target->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(target));
    }

    auto* target = reinterpret_cast<win32_target*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (!target || !target->connection) {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    return target->handle(message, wparam, lparam);
}

LRESULT CALLBACK child_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

LRESULT CALLBACK helper_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
    if (message == WM_NCCREATE) {
        const auto* created = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created->lpCreateParams));
    }

    auto* display = reinterpret_cast<win32_display*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (!display || !display->helper) {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    return display->handle_helper(message, wparam, lparam);
}

class win32_window final : public window_backend, public win32_target {
public:
    native_window_options options;
    window_state current_state;
    window_state reported_state;
    bool state_pending = false;
    window_actions offered_actions;
    window_actions reported_actions;
    bool actions_pending = false;
    std::vector<std::string> current_monitors;
    bool monitors_pending = false;
    aqr::size min_size;
    aqr::size max_size;
    HICON icon = nullptr;
    class drop_target* drops = nullptr;
    struct touchpad_release {
        void operator()(class touchpad_gestures* gestures) const;
    };

    std::unique_ptr<class touchpad_gestures, touchpad_release> touchpad;

    struct restore_point {
        LONG_PTR style = 0;
        WINDOWPLACEMENT placement{};
    };

    std::optional<restore_point> windowed;
    std::optional<window_placement> placement;
    std::filesystem::path placement_path;
    std::wstring tag_property;
    bool owns_placement = false;
    bool placement_dirty = false;

    std::optional<window_placement> load_placement(const win32_window* parent);
    void remember_placement();
    void save_placement();
    void restore_placement(const window_placement& saved, const win32_window* parent, RECT& bounds);
    std::function<std::optional<LRESULT>(UINT, WPARAM, LPARAM)> intercept;

    win32_window() = default;

    ~win32_window() override;

    DWORD style() const { return WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS; }

    // Wine frame sizes can differ from AdjustWindowRectEx results because the host desktop draws
    // the frame.
    SIZE frame_size() const {
        if (windowed) {
            return {0, 0};
        }

        RECT outer{};
        RECT client{};

        // A minimized window has no client area to measure.
        if (!IsIconic(hwnd) && GetWindowRect(hwnd, &outer) && GetClientRect(hwnd, &client)) {
            return {(outer.right - outer.left) - client.right, (outer.bottom - outer.top) - client.bottom};
        }

        if (!options.decorations) {
            return {0, 0};
        }

        RECT bounds{};
        AdjustWindowRectExForDpi(&bounds, style(), FALSE, 0, GetDpiForWindow(hwnd));
        return {bounds.right - bounds.left, bounds.bottom - bounds.top};
    }

    void set_title(const std::string& title) override {
        options.title = title;
        SetWindowTextW(hwnd, widen(title).c_str());
    }

    void set_size_limits(aqr::size min, aqr::size max) override {
        min_size = min;
        max_size = max;
        const bool fixed = min.width > 0 && min.width == max.width && min.height > 0 && min.height == max.height;
        const window_actions next{.maximize = !fixed, .minimize = true, .fullscreen = !fixed, .window_menu = true};

        if (next != offered_actions) {
            offered_actions = next;
            actions_pending = true;
            LONG_PTR current = GetWindowLongPtrW(hwnd, GWL_STYLE);
            current = fixed ? current & ~static_cast<LONG_PTR>(WS_MAXIMIZEBOX) : current | WS_MAXIMIZEBOX;
            SetWindowLongPtrW(hwnd, GWL_STYLE, current);
        }

        RECT bounds{};
        GetWindowRect(hwnd, &bounds);
        SetWindowPos(
            hwnd, nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
        );
    }

    bool resize(aqr::size size) override {
        if (current_state.maximized || current_state.fullscreen || IsIconic(hwnd)) {
            return false;
        }

        const SIZE frame = frame_size();
        SetWindowPos(
            hwnd, nullptr, 0, 0, to_pixels(size.width, pixel_scale) + frame.cx, to_pixels(size.height, pixel_scale) + frame.cy,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
        );
        logical_size = size;
        pending_size.reset();
        resize_pending = false;
        return true;
    }

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return logical_size; }
    float scale() const override { return pixel_scale; }
    void set_buffer_scale(float) override {}
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override {
        return make_software_surface(alpha);
    }
    void request_frame() override { frame_requested = true; }
    void set_cursor(cursor_shape shape) override { apply_cursor(shape); }
    native_handles handles() const override { return win32_handles{.instance = connection->instance, .window = hwnd}; }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override;
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override;

    void set_clipboard(std::vector<clipboard_format> formats) override { connection->set_clipboard(std::move(formats)); }
    bool start_drag(native_drag drag) override { return connection->start_drag(*this, std::move(drag)); }
    bool carries_windows() const override { return connection->ole_initialized; }
    std::vector<std::string> clipboard_mime_types() const override { return connection->clipboard_mime_types(); }
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) override {
        on_data(connection->read_clipboard(mime_type));
    }
    void set_primary_selection_text(std::string text) override { connection->primary_selection = std::move(text); }
    void request_primary_selection_text(std::function<void(std::string)> on_text) override { on_text(connection->primary_selection); }
    void set_text_input(std::optional<text_input_state> state) override { apply_text_input(std::move(state)); }

    void activate() override {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }

        SetForegroundWindow(hwnd);
    }

    void set_decorations(bool decorations) override {
        if (decorations == options.decorations) {
            return;
        }

        options.decorations = decorations;
        current_state.server_decorated = decorations;
        state_pending = true;
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool server_decorated() const override { return reported_state.server_decorated; }

    void set_maximized(bool maximized) override {
        if (!windowed) {
            ShowWindow(hwnd, maximized ? SW_MAXIMIZE : SW_RESTORE);
        }
    }

    void set_fullscreen(bool fullscreen, const std::string& monitor) override;

    void minimize() override { ShowWindow(hwnd, SW_MINIMIZE); }
    window_state state() const override { return reported_state; }
    window_actions actions() const override { return reported_actions; }
    void begin_move() override { begin_drag(HTCAPTION); }
    void begin_resize(window_edge edge) override { begin_drag(hit_test_for(edge)); }
    void show_window_menu(point position) override;
    void set_icon(int width, int height, std::span<const std::uint8_t> rgba) override;

    void send(const mouse_event& event) override { send_to(options, event); }
    void send(const key_event& event) override { send_to(options, event); }
    void send(const text_input_event& event) override { send_to(options, event); }
    void send(const touch_event& event) override { send_to(options, event); }
    void send(const pinch_event& event) override { send_to(options, event); }
    bool send_pan(const pan_event& event) override { return deliver_pan(options, event); }
    bool touchpad_pointer(UINT32 id);
    bool show_edit_menu(point position, std::vector<edit_menu_item> items) override { return edit_menu(position, std::move(items)); }
    win32_window& root() override { return *this; }
    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam) override;

    bool notifications_pending() const override {
        return win32_target::notifications_pending() || state_pending || actions_pending || monitors_pending;
    }

    void notify() override {
        notify_common(options, [this] {
            if (std::exchange(state_pending, false)) {
                reported_state = current_state;

                if (options.on_state) {
                    invoke_callback(options.on_state, reported_state);
                }
            }

            if (std::exchange(actions_pending, false)) {
                reported_actions = offered_actions;

                if (options.on_actions) {
                    invoke_callback(options.on_actions, reported_actions);
                }
            }

            if (std::exchange(monitors_pending, false) && options.on_monitors) {
                invoke_callback(options.on_monitors, current_monitors);
            }
        });
    }

    void notify_frame() override {
        if (options.on_frame) {
            invoke_callback(options.on_frame);
        }
    }

    void follow_monitors() {
        auto names = monitor_names_of(hwnd);

        if (names != current_monitors) {
            current_monitors = std::move(names);
            monitors_pending = true;
        }
    }

    void set_state(window_state next) {
        if (next != current_state) {
            current_state = next;
            state_pending = true;
        }
    }

private:
    // Windows move and resize loops wait for the initiating message handler to return.
    void begin_drag(WPARAM hit) {
        connection->defer([display = connection.get(), window = hwnd, hit] {
            if (!display->find(window)) {
                return;
            }

            display->cancel_press();
            POINT cursor{};
            GetCursorPos(&cursor);
            SendMessageW(window, WM_NCLBUTTONDOWN, hit, screen_lparam(cursor));
        });
    }
};

class win32_popup final : public popup_backend, public win32_target {
public:
    native_popup_options options;
    win32_target* parent = nullptr;
    point placed;

    win32_popup() = default;

    ~win32_popup() override { destroy(); }

    bool configured() const override { return is_configured; }
    aqr::size size() const override { return logical_size; }
    float scale() const override { return pixel_scale; }
    void set_buffer_scale(float) override {}
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override {
        return make_software_surface(alpha);
    }
    void request_frame() override { frame_requested = true; }
    void set_cursor(cursor_shape shape) override { apply_cursor(shape); }
    native_handles handles() const override { return win32_handles{.instance = connection->instance, .window = hwnd}; }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override;
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override;
    void reposition(rect anchor, point offset, aqr::size size) override {
        options.offset = offset;
        place(anchor, size);
    }
    void set_text_input(std::optional<text_input_state> state) override { apply_text_input(std::move(state)); }
    point position() const override { return placed; }

    void send(const mouse_event& event) override { send_to(options, event); }
    void send(const key_event& event) override { send_to(options, event); }
    void send(const text_input_event& event) override { send_to(options, event); }
    void send(const touch_event& event) override { send_to(options, event); }
    void send(const pinch_event& event) override { send_to(options, event); }
    bool send_pan(const pan_event& event) override { return deliver_pan(options, event); }
    bool show_edit_menu(point position, std::vector<edit_menu_item> items) override { return edit_menu(position, std::move(items)); }
    win32_window& root() override { return parent->root(); }
    bool takes_pointer() const override { return options.pointer || options.grab; }

    void notify() override {
        notify_common(options, [] {});
    }

    void notify_frame() override {
        if (options.on_frame) {
            invoke_callback(options.on_frame);
        }
    }

    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam) override {
        switch (message) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_POINTERACTIVATE:
            return PA_NOACTIVATE;
        case WM_NCHITTEST:
            return takes_pointer() ? HTCLIENT : HTTRANSPARENT;
        case WM_DPICHANGED:
            return 0;
        default:
            return win32_target::handle(message, wparam, lparam);
        }
    }

    void place(rect anchor, aqr::size size) {
        options.anchor = anchor;
        pixel_scale = parent->pixel_scale;
        POINT origin{0, 0};
        ClientToScreen(parent->hwnd, &origin);
        const RECT around{
            origin.x + to_pixels(anchor.x, pixel_scale),
            origin.y + to_pixels(anchor.y, pixel_scale),
            origin.x + to_pixels(anchor.x + anchor.width, pixel_scale),
            origin.y + to_pixels(anchor.y + anchor.height, pixel_scale),
        };
        const LONG width = std::max<LONG>(to_pixels(size.width, pixel_scale), 1);
        const LONG height = std::max<LONG>(to_pixels(size.height, pixel_scale), 1);
        MONITORINFO info{};
        info.cbSize = sizeof info;
        GetMonitorInfoW(MonitorFromRect(&around, MONITOR_DEFAULTTONEAREST), &info);
        const RECT area = info.rcWork;
        const bool right_to_left = options.direction == layout_direction::right_to_left;
        LONG x = right_to_left ? around.right - width : around.left;
        LONG y = around.bottom;

        switch (options.side) {
        case popup_side::below:
            if (y + height > area.bottom && around.top - height >= area.top) {
                y = around.top - height;
            }

            break;
        case popup_side::above:
            y = around.top - height;

            if (y < area.top && around.bottom + height <= area.bottom) {
                y = around.bottom;
            }

            break;
        case popup_side::end:
        case popup_side::start:
            y = around.top;

            if ((options.side == popup_side::end) != right_to_left) {
                x = around.right;

                if (x + width > area.right && around.left - width >= area.left) {
                    x = around.left - width;
                }
            } else {
                x = around.left - width;

                if (x < area.left && around.right + width <= area.right) {
                    x = around.right;
                }
            }

            break;
        }

        x += to_pixels(options.offset.x, pixel_scale);
        y += to_pixels(options.offset.y, pixel_scale);
        x = std::clamp(x, area.left, std::max(area.left, area.right - width));
        y = std::clamp(y, area.top, std::max(area.top, area.bottom - height));
        placed = {static_cast<float>(x - origin.x) / pixel_scale, static_cast<float>(y - origin.y) / pixel_scale};
        SetWindowPos(hwnd, HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);

        const aqr::size current = pending_size.value_or(logical_size);

        if (size.width != current.width || size.height != current.height) {
            pending_size = size;
            resize_pending = true;
        }
    }
};

class win32_child final : public child_surface_backend {
public:
    HWND hwnd = nullptr;
    HINSTANCE instance = nullptr;
    const win32_target* parent = nullptr;

    win32_child() = default;
    win32_child(const win32_child&) = delete;
    win32_child& operator=(const win32_child&) = delete;

    ~win32_child() override {
        if (hwnd) {
            DestroyWindow(hwnd);
        }
    }

    native_handles handles() const override { return win32_handles{.instance = instance, .window = hwnd}; }

    // Windows does not scale child window buffers.
    float scale() const override { return parent->pixel_scale; }

    void place(rect bounds) override {
        const float scale = parent->pixel_scale;
        const LONG left = to_pixels(bounds.x, scale);
        const LONG top = to_pixels(bounds.y, scale);
        SetWindowPos(
            hwnd, HWND_TOP, left, top, std::max<LONG>(to_pixels(bounds.x + bounds.width, scale) - left, 1),
            std::max<LONG>(to_pixels(bounds.y + bounds.height, scale) - top, 1), SWP_NOACTIVATE | SWP_SHOWWINDOW
        );
    }

    void hide() override { ShowWindow(hwnd, SW_HIDE); }

    void parent_presented() override {}
};

std::expected<std::unique_ptr<child_surface_backend>, std::string> create_win32_child(const win32_target& parent) {
    auto child = std::make_unique<win32_child>();
    child->instance = parent.connection->instance;
    child->parent = &parent;
    child->hwnd = CreateWindowExW(
        WS_EX_NOPARENTNOTIFY, child_class_name, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1, parent.hwnd, nullptr, child->instance, nullptr
    );

    if (!child->hwnd) {
        return std::unexpected("Can't create a child window: " + last_error());
    }

    return child;
}

std::expected<std::unique_ptr<popup_backend>, std::string> create_win32_popup(win32_target& parent, native_popup_options options) {
    auto popup = std::make_unique<win32_popup>();
    popup->connection = parent.connection;
    popup->parent = &parent;
    popup->pixel_scale = parent.pixel_scale;
    popup->logical_size = options.size;
    popup->options = std::move(options);
    const HWND created = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, surface_class_name, L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1, parent.hwnd, nullptr,
        popup->connection->instance, static_cast<win32_target*>(popup.get())
    );

    if (!created) {
        popup->connection = nullptr;
        return std::unexpected("Can't create a popup window: " + last_error());
    }

    auto& display = *popup->connection;
    display.targets.emplace(created, popup.get());
    popup->resize_pending = true;
    popup->scale_pending = popup->pixel_scale != 1;
    popup->place(popup->options.anchor, popup->options.size);

    if (popup->options.grab) {
        display.grabs.push_back(popup.get());
        display.update_capture();
        display.update_keyboard();
    }

    return popup;
}

std::expected<std::unique_ptr<popup_backend>, std::string> win32_window::create_popup(native_popup_options popup_options) {
    return create_win32_popup(*this, std::move(popup_options));
}

std::expected<std::unique_ptr<child_surface_backend>, std::string> win32_window::create_child() {
    return create_win32_child(*this);
}

std::expected<std::unique_ptr<popup_backend>, std::string> win32_popup::create_popup(native_popup_options popup_options) {
    return create_win32_popup(*this, std::move(popup_options));
}

std::expected<std::unique_ptr<child_surface_backend>, std::string> win32_popup::create_child() {
    return create_win32_child(*this);
}

// DefWindowProc converts unhandled touch input into mouse messages. Pen input remains mouse input.
LRESULT win32_target::handle_touch(UINT message, WPARAM wparam, LPARAM lparam) {
    const UINT32 id = GET_POINTERID_WPARAM(wparam);
    POINTER_INPUT_TYPE type = PT_POINTER;

    if (!GetPointerType(id, &type)) {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    if (type != PT_TOUCH) {
        return type == PT_TOUCHPAD && root().touchpad_pointer(id) ? 0 : DefWindowProcW(hwnd, message, wparam, lparam);
    }

    const auto tracked = std::ranges::find(contacts, id);
    const auto forget = [&] { std::erase(contacts, id); };
    POINTER_INFO info{};
    std::optional<point> position;

    if (GetPointerInfo(id, &info)) {
        POINT client = info.ptPixelLocation;
        ScreenToClient(hwnd, &client);
        position = to_logical(client);
    }

    const point at = position.value_or(point{});
    const bool cancelled = (info.pointerFlags & POINTER_FLAG_CANCELED) != 0;
    const auto touch = [&](touch_event_type kind) { send(touch_event{.type = kind, .id = static_cast<std::int32_t>(id), .position = at}); };

    switch (message) {
    case WM_POINTERDOWN:
        if (tracked == contacts.end()) {
            contacts.push_back(id);
            touch(touch_event_type::down);
        }

        break;
    case WM_POINTERUPDATE:
        if (tracked != contacts.end()) {
            if (cancelled) {
                forget();
                touch(touch_event_type::cancel);
            } else if (IS_POINTER_INCONTACT_WPARAM(wparam)) {
                touch(touch_event_type::move);
            }
        }

        break;
    case WM_POINTERUP:
        if (tracked != contacts.end()) {
            forget();
            touch(cancelled ? touch_event_type::cancel : touch_event_type::up);
        }

        break;
    default:
        if (tracked != contacts.end()) {
            forget();
            touch(touch_event_type::cancel);
        }

        break;
    }

    return 0;
}

FORMATETC drag_format(UINT id) {
    return {static_cast<CLIPFORMAT>(id), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
}

DWORD native_effects(drop_action actions) {
    DWORD result = DROPEFFECT_NONE;

    for (const auto [action, effect] : {std::pair{drop_action::copy, DROPEFFECT_COPY}, {drop_action::move, DROPEFFECT_MOVE}, {drop_action::link, DROPEFFECT_LINK}}) {
        if ((actions & action) != drop_action::none) {
            result |= effect;
        }
    }

    return result;
}

drop_action drop_actions(DWORD effects) {
    drop_action result = drop_action::none;

    for (const auto [action, effect] : {std::pair{drop_action::copy, DROPEFFECT_COPY}, {drop_action::move, DROPEFFECT_MOVE}, {drop_action::link, DROPEFFECT_LINK}}) {
        if ((effects & effect) != 0) {
            result = result | action;
        }
    }

    return result;
}

HGLOBAL drag_files(std::span<const std::byte> bytes) {
    std::wstring paths;
    const std::string_view list(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    for (const auto line : list | std::views::split('\n')) {
        std::wstring uri = widen({line.begin(), line.end()});

        if (uri.ends_with(L'\r')) {
            uri.pop_back();
        }

        std::wstring path(32768, L'\0');
        DWORD length = static_cast<DWORD>(path.size());

        if (uri.starts_with(L"file:") && SUCCEEDED(PathCreateFromUrlW(uri.c_str(), path.data(), &length, 0))) {
            paths.append(path.c_str());
            paths += L'\0';
        }
    }

    if (paths.empty()) {
        return nullptr;
    }

    paths += L'\0';
    const DROPFILES header{.pFiles = sizeof(DROPFILES), .pt = {}, .fNC = FALSE, .fWide = TRUE};
    const auto name_bytes = std::as_bytes(std::span(paths));
    std::vector<std::byte> buffer(sizeof header + name_bytes.size());
    std::memcpy(buffer.data(), &header, sizeof header);
    std::ranges::copy(name_bytes, buffer.begin() + sizeof header);
    return global_copy(buffer);
}

HGLOBAL drag_data(UINT id, std::span<const std::byte> bytes) {
    if (id == CF_HDROP) {
        return drag_files(bytes);
    }

    if (id == CF_DIBV5) {
        const auto dib = win32_png_to_dib(bytes);
        return dib.empty() ? nullptr : global_copy(dib);
    }

    if (id == CF_UNICODETEXT) {
        std::wstring text = widen(to_crlf({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
        text += L'\0';
        return global_copy(std::as_bytes(std::span(text)));
    }

    return global_copy(bytes);
}

class drag_source final : public IDataObject, public IDropSource {
public:
    drag_source(win32_display& display, HWND window, native_drag drag, DWORD button)
        : display_(display), window_(window), drag_(std::move(drag)), button_(button) {
        for (std::size_t index = 0; index < drag_.formats.size(); ++index) {
            const auto& mime = drag_.formats[index].mime_type;
            const UINT id = win32_display::clipboard_id(mime);

            if (id != 0 && !std::ranges::contains(formats_, id, &std::pair<UINT, std::size_t>::first)) {
                formats_.emplace_back(id, index);
            }

            if (mime == uri_list_mime_type) {
                formats_.emplace_back(CF_HDROP, index);
            } else if (mime == png_mime_type) {
                formats_.emplace_back(CF_DIBV5, index);
            }
        }
    }

    ~drag_source() {
        while (shell_formats_) {
            auto current = std::move(shell_formats_);
            shell_formats_ = std::move(current->next);
            ReleaseStgMedium(&current->medium);
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) {
            return E_POINTER;
        }

        *out = nullptr;

        if (id == __uuidof(IUnknown) || id == __uuidof(IDataObject)) {
            *out = static_cast<IDataObject*>(this);
        } else if (id == __uuidof(IDropSource)) {
            *out = static_cast<IDropSource*>(this);
        } else {
            return E_NOINTERFACE;
        }

        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;

        if (left == 0) {
            delete this;
        }

        return left;
    }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format) override {
        if (!format || format->lindex != -1 || format->dwAspect != DVASPECT_CONTENT || (format->tymed & TYMED_HGLOBAL) == 0) {
            return DV_E_FORMATETC;
        }

        return std::ranges::contains(formats_, format->cfFormat, &std::pair<UINT, std::size_t>::first) || shell_format(format->cfFormat)
                   ? S_OK
                   : DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format, STGMEDIUM* medium) noexcept override {
        if (!medium) {
            return E_POINTER;
        }

        *medium = {};

        if (finished_ || FAILED(QueryGetData(format))) {
            return DV_E_FORMATETC;
        }

        if (const auto* found = shell_format(format->cfFormat)) {
            medium->hGlobal = static_cast<HGLOBAL>(OleDuplicateData(found->medium.hGlobal, format->cfFormat, 0));
        } else {
            const auto data = std::ranges::find(formats_, format->cfFormat, &std::pair<UINT, std::size_t>::first);
            medium->hGlobal = drag_data(format->cfFormat, drag_.formats[data->second].data());
        }

        if (!medium->hGlobal) {
            return E_FAIL;
        }

        medium->tymed = TYMED_HGLOBAL;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC* format, STGMEDIUM* medium, BOOL release) noexcept override {
        if (!format || !medium || medium->tymed != TYMED_HGLOBAL || !medium->hGlobal) {
            return DV_E_FORMATETC;
        }

        auto& position = shell_format_position(format->cfFormat);
        std::unique_ptr<stored_format> added;

        if (!position || position->id != format->cfFormat) {
            added.reset(new (std::nothrow) stored_format{.id = format->cfFormat, .medium = {}, .next = nullptr});

            if (!added) {
                return E_OUTOFMEMORY;
            }
        }

        STGMEDIUM copy = *medium;

        if (!release) {
            copy.hGlobal = static_cast<HGLOBAL>(OleDuplicateData(medium->hGlobal, format->cfFormat, 0));
            copy.pUnkForRelease = nullptr;

            if (!copy.hGlobal) {
                return E_OUTOFMEMORY;
            }
        }

        if (added) {
            added->medium = copy;
            added->next = std::move(position);
            position = std::move(added);
        } else {
            auto previous = std::exchange(position->medium, copy);
            ReleaseStgMedium(&previous);
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC** out) noexcept override {
        if (direction != DATADIR_GET) {
            return E_NOTIMPL;
        }

        if (!out) {
            return E_POINTER;
        }

        *out = nullptr;
        std::size_t capacity = formats_.size();

        for (auto* current = shell_formats_.get(); current; current = current->next.get()) {
            ++capacity;
        }

        if (capacity > UINT_MAX || capacity > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(FORMATETC)) {
            return E_OUTOFMEMORY;
        }

        const std::unique_ptr<FORMATETC[]> formats(new (std::nothrow) FORMATETC[capacity]);

        if (!formats) {
            return E_OUTOFMEMORY;
        }

        std::size_t count = 0;

        for (const auto& [id, index] : formats_) {
            formats[count++] = drag_format(id);
        }

        for (auto* current = shell_formats_.get(); current; current = current->next.get()) {
            if (!std::ranges::contains(std::span(formats.get(), count), current->id, &FORMATETC::cfFormat)) {
                formats[count++] = drag_format(current->id);
            }
        }

        return SHCreateStdEnumFmtEtc(static_cast<UINT>(count), formats.get(), out);
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return DATA_E_FORMATETC; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
        if (out) {
            out->ptd = nullptr;
        }

        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override {
        if (escape || !display_.find(window_)) {
            return DRAGDROP_S_CANCEL;
        }

        released_ = (keys & button_) == 0;
        return released_ ? DRAGDROP_S_DROP : S_OK;
    }

    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

    void set_image() {
        if (drag_.icon_pixels.empty() || drag_.icon_width <= 0 || drag_.icon_height <= 0 || !(drag_.icon_scale > 0)) {
            return;
        }

        const int width = drag_.icon_width;
        const int height = drag_.icon_height;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);

        if (!bitmap) {
            return;
        }

        const auto source = std::span(drag_.icon_pixels);
        auto* target = static_cast<std::uint8_t*>(pixels);

        for (std::size_t offset = 0; offset + 3 < source.size(); offset += 4) {
            target[offset] = source[offset + 2];
            target[offset + 1] = source[offset + 1];
            target[offset + 2] = source[offset];
            target[offset + 3] = source[offset + 3];
        }

        IDragSourceHelper* helper = nullptr;
        HRESULT result = CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper));

        if (SUCCEEDED(result)) {
            const float bitmap_scale = drag_.icon_scale;
            SHDRAGIMAGE image{
                .sizeDragImage = {width, height},
                .ptOffset = {std::clamp(to_pixels(drag_.hotspot.x, bitmap_scale), 0L, width - 1L), std::clamp(to_pixels(drag_.hotspot.y, bitmap_scale), 0L, height - 1L)},
                .hbmpDragImage = bitmap,
                .crColorKey = CLR_NONE,
            };
            result = helper->InitializeFromBitmap(&image, this);
            helper->Release();
        }

        if (FAILED(result)) {
            DeleteObject(bitmap);
        }
    }

    DWORD effects() const { return native_effects(drag_.actions); }

    void finish(DWORD effect) {
        finished_ = true;

        if (drag_.on_finished) {
            invoke_callback(drag_.on_finished, drag_result{.action = drop_actions(effect), .dropped = released_});
        }
    }

private:
    struct stored_format {
        UINT id;
        STGMEDIUM medium{};
        std::unique_ptr<stored_format> next;
    };

    std::unique_ptr<stored_format>& shell_format_position(UINT id) {
        auto* position = &shell_formats_;

        while (*position && (*position)->id < id) {
            position = &(*position)->next;
        }

        return *position;
    }

    const stored_format* shell_format(UINT id) {
        const auto& position = shell_format_position(id);
        return position && position->id == id ? position.get() : nullptr;
    }

    std::atomic<ULONG> references_ = 1;
    win32_display& display_;
    HWND window_;
    native_drag drag_;
    DWORD button_;
    bool released_ = false;
    bool finished_ = false;
    std::vector<std::pair<UINT, std::size_t>> formats_;
    std::unique_ptr<stored_format> shell_formats_;
};

bool win32_display::start_drag(win32_window& window, native_drag drag) {
    if (!ole_initialized || !pressed || &pressed->root() != &window || drag_pending || drag_window || drag.formats.empty() || drag.actions == drop_action::none) {
        return false;
    }

    const DWORD button = (buttons_down & (1u << std::to_underlying(mouse_button::left))) != 0     ? MK_LBUTTON
                         : (buttons_down & (1u << std::to_underlying(mouse_button::right))) != 0  ? MK_RBUTTON
                         : (buttons_down & (1u << std::to_underlying(mouse_button::middle))) != 0 ? MK_MBUTTON
                                                                                                  : 0;

    if (!button) {
        return false;
    }

    const HWND source_window = window.hwnd;
    auto source = std::shared_ptr<drag_source>(new drag_source(*this, source_window, std::move(drag), button), [](drag_source* value) { value->Release(); });
    defer([this, source_window, source = std::move(source)] {
        drag_pending = false;

        if (!find(source_window)) {
            source->finish(DROPEFFECT_NONE);
            return;
        }

        cancel_press();
        dismiss_grabs();
        source->set_image();
        drag_window = source_window;

        if (auto* target = find(source_window)) {
            auto& origin = target->root();

            if (origin.options.follow_drag) {
                carry(origin);
            }
        }

        SetTimer(helper, drag_timer_id, modal_timer_period(), nullptr);
        DWORD effect = DROPEFFECT_NONE;
        const HRESULT result = DoDragDrop(source.get(), source.get(), source->effects(), &effect);
        KillTimer(helper, drag_timer_id);
        drag_window = nullptr;

        if (const HWND carried = std::exchange(carried_window, nullptr); carried && carried_enabled) {
            EnableWindow(carried, TRUE);
        }

        source->finish(result == DRAGDROP_S_DROP ? effect : DROPEFFECT_NONE);
    });
    drag_pending = true;
    return true;
}

void win32_display::carry(win32_window& window) {
    carried_window = window.hwnd;
    carry_offset = *window.options.follow_drag;
    carried_enabled = IsWindowEnabled(carried_window) != FALSE;

    if (carried_enabled) {
        EnableWindow(carried_window, FALSE);
    }

    move_carried_window();
}

void win32_display::move_carried_window() {
    auto* target = find(carried_window);
    POINT cursor{};

    if (target && GetCursorPos(&cursor)) {
        SetWindowPos(carried_window, nullptr, cursor.x - to_pixels(carry_offset.x, target->pixel_scale), cursor.y - to_pixels(carry_offset.y, target->pixel_scale), 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
    }
}

class drop_target final : public IDropTarget {
public:
    explicit drop_target(win32_window* target) : window(target) {}
    drop_target(const drop_target&) = delete;
    drop_target& operator=(const drop_target&) = delete;
    ~drop_target() = default;

    win32_window* window;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interface_id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        if (interface_id == __uuidof(IUnknown) || interface_id == __uuidof(IDropTarget)) {
            *object = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }

        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;

        if (left == 0) {
            delete this;
        }

        return left;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        return guard(effect, [&] {
            paths_ = read_paths(data);
            types_ = offered_types(data);

            if (!paths_.empty() && !std::ranges::contains(types_, uri_list_mime_type)) {
                types_.emplace_back(uri_list_mime_type);
            }

            update(drop_phase::enter, keys, at, *effect);
        });
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD* effect) override {
        return guard(effect, [&] { update(drop_phase::move, keys, at, *effect); });
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        deliver(drop_phase::leave, last_);
        reset();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override {
        return guard(effect, [&] {
            allowed_ = drop_actions(*effect);
            selected_ = select(keys);
            const auto phase = selected_ != drop_action::none ? drop_phase::drop : drop_phase::leave;
            const auto answer = deliver(phase, at, data);
            *effect = answer ? native_effects(selected_ & answer->actions) : DROPEFFECT_NONE;
            reset();
        });
    }

private:
    static std::vector<std::filesystem::path> read_paths(IDataObject* data) {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        std::vector<std::filesystem::path> paths;

        if (!data || FAILED(data->GetData(&format, &medium))) {
            return paths;
        }

        if (auto* files = static_cast<HDROP>(GlobalLock(medium.hGlobal))) {
            const UINT count = DragQueryFileW(files, 0xFFFFFFFF, nullptr, 0);

            for (UINT index = 0; index < count; ++index) {
                std::wstring path(DragQueryFileW(files, index, nullptr, 0), L'\0');
                DragQueryFileW(files, index, path.data(), static_cast<UINT>(path.size() + 1));
                paths.emplace_back(path);
            }

            GlobalUnlock(medium.hGlobal);
        }

        ReleaseStgMedium(&medium);
        return paths;
    }

    static std::vector<std::string> offered_types(IDataObject* data) {
        std::vector<std::string> types;
        IEnumFORMATETC* raw = nullptr;

        if (!data || FAILED(data->EnumFormatEtc(DATADIR_GET, &raw)) || !raw) {
            return types;
        }

        const std::unique_ptr<IEnumFORMATETC, decltype([](IEnumFORMATETC* value) { value->Release(); })> formats(raw);
        FORMATETC format{};

        while (formats->Next(1, &format, nullptr) == S_OK) {
            const bool supported = format.lindex == -1 && format.dwAspect == DVASPECT_CONTENT && (format.tymed & TYMED_HGLOBAL) != 0;
            CoTaskMemFree(std::exchange(format.ptd, nullptr));

            if (supported) {
                auto mime = win32_display::mime_type_of(format.cfFormat);

                if (!mime.empty() && !std::ranges::contains(types, mime)) {
                    types.push_back(std::move(mime));
                }
            }
        }

        return types;
    }

    std::optional<std::vector<std::byte>> read(IDataObject* data, std::string_view mime) const {
        FORMATETC format = drag_format(win32_display::clipboard_id(mime));
        STGMEDIUM medium{};

        HRESULT status = data && format.cfFormat ? data->GetData(&format, &medium) : DV_E_FORMATETC;

        if (data && FAILED(status) && mime == png_mime_type) {
            format = drag_format(CF_DIBV5);
            status = data->GetData(&format, &medium);

            if (FAILED(status)) {
                format = drag_format(CF_DIB);
                status = data->GetData(&format, &medium);
            }
        }

        if (SUCCEEDED(status)) {
            const auto release = [](STGMEDIUM* value) { ReleaseStgMedium(value); };
            const std::unique_ptr<STGMEDIUM, decltype(release)> owned(&medium, release);

            if (medium.tymed != TYMED_HGLOBAL) {
                return std::nullopt;
            }

            if (const void* memory = GlobalLock(medium.hGlobal)) {
                const auto unlock = [handle = medium.hGlobal](const void*) { GlobalUnlock(handle); };
                const std::unique_ptr<const void, decltype(unlock)> locked(memory, unlock);
                const std::size_t size = GlobalSize(medium.hGlobal);

                if (format.cfFormat == CF_UNICODETEXT) {
                    const std::wstring_view native(static_cast<const wchar_t*>(memory), size / sizeof(wchar_t));
                    const std::string text = from_crlf(narrow(native.substr(0, native.find(L'\0'))));
                    const auto bytes = std::as_bytes(std::span(text));
                    return std::vector<std::byte>(bytes.begin(), bytes.end());
                }

                const auto* bytes = static_cast<const std::byte*>(memory);
                if (format.cfFormat == CF_DIBV5 || format.cfFormat == CF_DIB) {
                    auto png = win32_dib_to_png({bytes, size});
                    return png.empty() ? std::nullopt : std::optional(std::move(png));
                }

                return std::vector<std::byte>(bytes, bytes + size);
            }
        }

        if (mime == uri_list_mime_type && !paths_.empty()) {
            std::string list;

            for (const auto& path : paths_) {
                std::wstring uri(32768, L'\0');
                DWORD length = static_cast<DWORD>(uri.size());

                if (SUCCEEDED(UrlCreateFromPathW(path.c_str(), uri.data(), &length, 0))) {
                    list += narrow(uri.c_str());
                    list += "\r\n";
                }
            }

            const auto bytes = std::as_bytes(std::span(list));
            return std::vector<std::byte>(bytes.begin(), bytes.end());
        }

        return std::nullopt;
    }

    drop_action select(DWORD keys) const {
        if (!answer_) {
            return drop_action::none;
        }

        const drop_action available = answer_->actions & allowed_;
        const bool shift = (keys & MK_SHIFT) != 0;
        const bool control = (keys & MK_CONTROL) != 0;

        if (shift || control || held_modifiers().alt) {
            const drop_action requested = (shift && control) || held_modifiers().alt ? drop_action::link : shift ? drop_action::move
                                                                                                                 : drop_action::copy;
            return requested & available;
        }

        return chosen_action(available, answer_->preferred, drop_action::copy);
    }

    void update(drop_phase phase, DWORD keys, POINTL at, DWORD& effects) {
        allowed_ = drop_actions(effects);
        answer_ = deliver(phase, at);
        selected_ = select(keys);
        effects = native_effects(selected_);
    }

    void reset() {
        paths_.clear();
        types_.clear();
        allowed_ = drop_action::none;
        selected_ = drop_action::none;
        answer_.reset();
    }

    template <class Work>
    HRESULT guard(DWORD* effect, Work work) noexcept {
        if (!effect) {
            return E_POINTER;
        }

        work();

        return S_OK;
    }

    std::optional<drop_answer> deliver(drop_phase phase, POINTL at, IDataObject* data = nullptr) noexcept;

    std::atomic<ULONG> references_ = 1;
    std::vector<std::filesystem::path> paths_;
    std::vector<std::string> types_;
    drop_action allowed_ = drop_action::none;
    drop_action selected_ = drop_action::none;
    std::optional<drop_answer> answer_;
    POINTL last_{};
};

// DirectManipulation supplies precision touchpad gestures as content transforms. Without it,
// Windows reports touchpad scroll as wheel input and pinch as Control-wheel input.
class touchpad_gestures final : public IDirectManipulationViewportEventHandler {
public:
    explicit touchpad_gestures(win32_window& window) : window_(&window) {}
    touchpad_gestures(const touchpad_gestures&) = delete;
    touchpad_gestures& operator=(const touchpad_gestures&) = delete;
    ~touchpad_gestures() = default;

    static touchpad_gestures* create(win32_window& window);
    void destroy();

    void hit_test(WPARAM wparam);
    void tick();
    bool pointer_input(UINT32 id);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interface_id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        if (interface_id == __uuidof(IUnknown) || interface_id == __uuidof(IDirectManipulationViewportEventHandler)) {
            *object = static_cast<IDirectManipulationViewportEventHandler*>(this);
            AddRef();
            return S_OK;
        }

        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;

        if (left == 0) {
            delete this;
        }

        return left;
    }

    HRESULT STDMETHODCALLTYPE OnViewportStatusChanged(IDirectManipulationViewport*, DIRECTMANIPULATION_STATUS current, DIRECTMANIPULATION_STATUS) noexcept override;
    HRESULT STDMETHODCALLTYPE OnViewportUpdated(IDirectManipulationViewport*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnContentUpdated(IDirectManipulationViewport*, IDirectManipulationContent* content) noexcept override;

private:
    enum class gesture {
        none,
        pan,
        pinch,
    };

    bool start_pointer_input();
    static void CALLBACK interaction_output(void* context, const INTERACTION_CONTEXT_OUTPUT* output) noexcept;
    win32_target* target() const;
    void update_gesture(point offset, float scale, float rotation);
    void end_gesture(gesture_phase phase = gesture_phase::end);

    using register_touchpad = BOOL(WINAPI*)(HWND, BOOL);
    using touchpad_history = BOOL(WINAPI*)(UINT32, UINT32*, UINT32*, POINTER_TOUCH_INFO*);
    using process_frames = HRESULT(WINAPI*)(HINTERACTIONCONTEXT, UINT32, UINT32, const POINTER_TYPE_INFO*);
    HINTERACTIONCONTEXT interaction_ = nullptr;
    register_touchpad registration_ = nullptr;
    touchpad_history history_ = nullptr;
    process_frames frames_ = nullptr;

    std::atomic<ULONG> references_ = 1;
    win32_window* window_;
    IDirectManipulationManager* manager_ = nullptr;
    IDirectManipulationUpdateManager* updates_ = nullptr;
    IDirectManipulationViewport* viewport_ = nullptr;
    DWORD cookie_ = 0;
    DIRECTMANIPULATION_STATUS status_ = DIRECTMANIPULATION_READY;
    gesture current_ = gesture::none;
    point offset_;
    float scale_ = 1;
    float pending_rotation_ = 0;
    HWND target_ = nullptr;
    point gesture_at_;
    bool claimed_ = false;
    bool scrolling_ = false;
    bool ticking_ = false;
    std::chrono::steady_clock::time_point active_until_;
};

touchpad_gestures* touchpad_gestures::create(win32_window& window) {
    auto* gestures = new touchpad_gestures(window);
    const auto failed = [gestures] {
        gestures->destroy();
        gestures->Release();
        return nullptr;
    };

    if (gestures->start_pointer_input()) {
        return gestures;
    }

    if (FAILED(CoCreateInstance(__uuidof(DirectManipulationManager), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&gestures->manager_)))) {
        return failed();
    }

    if (FAILED(gestures->manager_->GetUpdateManager(IID_PPV_ARGS(&gestures->updates_))) ||
        FAILED(gestures->manager_->CreateViewport(nullptr, window.hwnd, IID_PPV_ARGS(&gestures->viewport_)))) {
        return failed();
    }

    constexpr DIRECTMANIPULATION_CONFIGURATION configuration =
        DIRECTMANIPULATION_CONFIGURATION_INTERACTION | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_X | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_Y |
        DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_INERTIA | DIRECTMANIPULATION_CONFIGURATION_RAILS_X | DIRECTMANIPULATION_CONFIGURATION_RAILS_Y |
        DIRECTMANIPULATION_CONFIGURATION_SCALING;

    if (FAILED(gestures->viewport_->ActivateConfiguration(configuration)) ||
        FAILED(gestures->viewport_->SetViewportOptions(DIRECTMANIPULATION_VIEWPORT_OPTIONS_MANUALUPDATE)) ||
        FAILED(gestures->viewport_->AddEventHandler(window.hwnd, gestures, &gestures->cookie_)) ||
        FAILED(gestures->viewport_->SetViewportRect(&touchpad_viewport)) || FAILED(gestures->manager_->Activate(window.hwnd)) ||
        FAILED(gestures->viewport_->Enable())) {
        return failed();
    }

    return gestures;
}

void touchpad_gestures::destroy() {
    if (interaction_) {
        registration_(window_->hwnd, FALSE);
        DestroyInteractionContext(std::exchange(interaction_, nullptr));
    }

    window_ = nullptr;

    if (viewport_) {
        viewport_->Stop();

        if (cookie_) {
            viewport_->RemoveEventHandler(cookie_);
        }

        viewport_->Abandon();
        viewport_->Release();
        viewport_ = nullptr;
    }

    if (updates_) {
        updates_->Release();
        updates_ = nullptr;
    }

    if (manager_) {
        manager_->Release();
        manager_ = nullptr;
    }
}

void touchpad_gestures::hit_test(WPARAM wparam) {
    const UINT32 id = GET_POINTERID_WPARAM(wparam);
    POINTER_INPUT_TYPE type = PT_POINTER;

    if (!window_ || !viewport_ || !GetPointerType(id, &type) || type != PT_TOUCHPAD) {
        return;
    }

    viewport_->SetContact(id);
    active_until_ = std::chrono::steady_clock::now() + touchpad_idle_time;

    if (!ticking_) {
        ticking_ = true;
        SetTimer(window_->hwnd, touchpad_timer_id, window_->connection->modal_timer_period(), nullptr);
    }
}

void touchpad_gestures::tick() {
    if (!window_ || !updates_) {
        return;
    }

    updates_->Update(nullptr);

    if (window_ && status_ == DIRECTMANIPULATION_READY && std::chrono::steady_clock::now() > active_until_) {
        ticking_ = false;
        KillTimer(window_->hwnd, touchpad_timer_id);
    }
}

bool touchpad_gestures::start_pointer_input() {
    const auto user = GetModuleHandleW(L"user32.dll");
    const auto input = GetModuleHandleW(L"ninput.dll");
    const auto registration = reinterpret_cast<register_touchpad>(GetProcAddress(user, MAKEINTRESOURCEA(2689)));
    const auto history = reinterpret_cast<touchpad_history>(GetProcAddress(user, MAKEINTRESOURCEA(2694)));
    const auto frames = reinterpret_cast<process_frames>(GetProcAddress(input, MAKEINTRESOURCEA(2507)));

    if (!registration || !history || !frames || FAILED(CreateInteractionContext(&interaction_))) {
        return false;
    }

    const INTERACTION_CONTEXT_CONFIGURATION settings{
        .interactionId = INTERACTION_ID_MANIPULATION,
        .enable = INTERACTION_CONFIGURATION_FLAG_MANIPULATION | INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X |
                  INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y | INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING |
                  INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION,
    };

    if (FAILED(SetInteractionConfigurationInteractionContext(interaction_, 1, &settings)) ||
        FAILED(SetPropertyInteractionContext(interaction_, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, 0)) ||
        FAILED(RegisterOutputCallbackInteractionContext(interaction_, interaction_output, this)) || !registration(window_->hwnd, TRUE)) {
        DestroyInteractionContext(std::exchange(interaction_, nullptr));
        return false;
    }

    registration_ = registration;
    history_ = history;
    frames_ = frames;
    return true;
}

bool touchpad_gestures::pointer_input(UINT32 id) {
    if (!interaction_) {
        return false;
    }

    UINT32 frames = 0;
    UINT32 pointers = 0;

    if (!history_(id, &frames, &pointers, nullptr) || frames == 0 || pointers == 0 || static_cast<std::uint64_t>(frames) * pointers > 65536) {
        return false;
    }

    std::vector<POINTER_TOUCH_INFO> history(static_cast<std::size_t>(frames) * pointers);

    if (!history_(id, &frames, &pointers, history.data())) {
        return false;
    }

    std::vector<POINTER_TYPE_INFO> packets(static_cast<std::size_t>(frames) * pointers);

    for (std::size_t index = 0; index < packets.size(); ++index) {
        packets[index].type = history[index].pointerInfo.pointerType;
        packets[index].touchInfo = history[index];
    }

    if (FAILED(frames_(interaction_, frames, pointers, packets.data()))) {
        return false;
    }

    SkipPointerFrameMessages(id);
    return true;
}

void CALLBACK touchpad_gestures::interaction_output(void* context, const INTERACTION_CONTEXT_OUTPUT* output) noexcept {
    auto& self = *static_cast<touchpad_gestures*>(context);

    if (!self.window_ || output->interactionId != INTERACTION_ID_MANIPULATION) {
        return;
    }

    const auto connection = self.window_->connection;

    if ((output->interactionFlags & INTERACTION_FLAG_CANCEL) != 0) {
        self.end_gesture(gesture_phase::cancel);
        return;
    }

    if ((output->interactionFlags & INTERACTION_FLAG_BEGIN) != 0 && self.current_ != gesture::none) {
        self.end_gesture(gesture_phase::cancel);
    }

    const auto& change = output->arguments.manipulation;
    const float dpi = self.window_->pixel_scale;
    const float rotation = change.delta.rotation * (180.0f / std::numbers::pi_v<float>);
    self.update_gesture({change.cumulative.translationX / dpi, change.cumulative.translationY / dpi}, change.cumulative.scale, rotation);

    if ((output->interactionFlags & INTERACTION_FLAG_END) != 0) {
        self.end_gesture();
    }
}

win32_target* touchpad_gestures::target() const {
    return window_->connection->find(target_);
}

void touchpad_gestures::end_gesture(gesture_phase phase) {
    if (auto* surface = target()) {
        if (current_ == gesture::pinch) {
            surface->send(pinch_event{.phase = phase, .position = gesture_at_, .delta = {}, .scale = scale_, .rotation = 0, .fingers = 2});
        } else if (current_ == gesture::pan && !scrolling_) {
            surface->send_pan(pan_event{.phase = phase, .position = gesture_at_, .delta = {}, .translation = offset_, .fingers = 2});

            if (phase == gesture_phase::end && !claimed_ && (offset_.x != 0 || offset_.y != 0)) {
                window_->connection->deliver_scroll(*surface, {-offset_.x, -offset_.y});
            }
        }
    }

    current_ = gesture::none;
    offset_ = {};
    scale_ = 1;
    pending_rotation_ = 0;
    target_ = nullptr;
    claimed_ = false;
    scrolling_ = false;
}

void touchpad_gestures::update_gesture(point offset, float scale, float rotation) {
    const point delta{offset.x - offset_.x, offset.y - offset_.y};
    pending_rotation_ += rotation;
    const bool pinch = std::abs(scale - 1) > 0.01f || std::abs(pending_rotation_) >= 1;

    if (current_ == gesture::none && (pinch || delta.x != 0 || delta.y != 0)) {
        POINT screen{};
        GetCursorPos(&screen);
        auto* surface = window_->connection->target_at(screen);

        if (!surface) {
            surface = window_;
        }

        target_ = surface->hwnd;
        ScreenToClient(target_, &screen);
        gesture_at_ = surface->to_logical(screen);
    }

    if (auto* surface = target()) {
        if (pinch && current_ != gesture::pinch && !claimed_ && !scrolling_) {
            if (current_ == gesture::pan && !scrolling_) {
                surface->send_pan(pan_event{.phase = gesture_phase::cancel, .position = gesture_at_, .delta = {}, .translation = offset_, .fingers = 2});
            }

            current_ = gesture::pinch;
            rotation = pending_rotation_;
            surface->send(pinch_event{.phase = gesture_phase::begin, .position = gesture_at_, .delta = {}, .scale = 1, .rotation = 0, .fingers = 2});
        }

        if (current_ == gesture::pinch) {
            surface->send(pinch_event{.phase = gesture_phase::update, .position = gesture_at_, .delta = delta, .scale = scale, .rotation = rotation, .fingers = 2});
        } else if (delta.x != 0 || delta.y != 0) {
            if (current_ == gesture::none) {
                current_ = gesture::pan;
                claimed_ = surface->send_pan(pan_event{.phase = gesture_phase::begin, .position = gesture_at_, .delta = {}, .translation = {}, .fingers = 2});
            }

            if (scrolling_) {
                window_->connection->deliver_scroll(*surface, {-delta.x, -delta.y});
            } else {
                claimed_ = surface->send_pan(pan_event{.phase = gesture_phase::update, .position = gesture_at_, .delta = delta, .translation = offset, .fingers = 2}) || claimed_;
                const float threshold = static_cast<float>(GetSystemMetricsForDpi(SM_CXDRAG, USER_DEFAULT_SCREEN_DPI));

                if (!claimed_ && std::hypot(offset.x, offset.y) >= threshold) {
                    scrolling_ = true;
                    surface->send_pan(pan_event{.phase = gesture_phase::cancel, .position = gesture_at_, .delta = {}, .translation = offset, .fingers = 2});
                    window_->connection->deliver_scroll(*surface, {-offset.x, -offset.y});
                }
            }
        }
    }

    offset_ = offset;
    scale_ = scale;
}

bool win32_window::touchpad_pointer(UINT32 id) {
    return touchpad && touchpad->pointer_input(id);
}

HRESULT STDMETHODCALLTYPE touchpad_gestures::OnViewportStatusChanged(IDirectManipulationViewport*, DIRECTMANIPULATION_STATUS current, DIRECTMANIPULATION_STATUS) noexcept {
    status_ = current;

    if (!window_) {
        return S_OK;
    }

    if (current == DIRECTMANIPULATION_RUNNING || current == DIRECTMANIPULATION_INERTIA) {
        active_until_ = std::chrono::steady_clock::now() + touchpad_idle_time;
    }

    if (current == DIRECTMANIPULATION_READY) {
        end_gesture();
        viewport_->ZoomToRect(
            static_cast<float>(touchpad_viewport.left), static_cast<float>(touchpad_viewport.top), static_cast<float>(touchpad_viewport.right),
            static_cast<float>(touchpad_viewport.bottom), FALSE
        );
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE touchpad_gestures::OnContentUpdated(IDirectManipulationViewport*, IDirectManipulationContent* content) noexcept {
    if (!window_ || (status_ != DIRECTMANIPULATION_RUNNING && status_ != DIRECTMANIPULATION_INERTIA)) {
        return S_OK;
    }

    std::array<float, 6> transform{};

    if (FAILED(content->GetContentTransform(transform.data(), static_cast<DWORD>(transform.size())))) {
        return S_OK;
    }

    const float pixels = window_->pixel_scale;
    const float scale = transform[0];
    update_gesture({transform[4] / pixels, transform[5] / pixels}, scale, 0);

    return S_OK;
}

std::optional<drop_answer> drop_target::deliver(drop_phase phase, POINTL at, IDataObject* data) noexcept {
    last_ = at;

    if (!window || !window->options.on_drop || types_.empty()) {
        return std::nullopt;
    }

    POINT client{at.x, at.y};
    ScreenToClient(window->hwnd, &client);
    const auto connection = window->connection;
    drop_request request;

    if (phase == drop_phase::drop) {
        request = [this, data](std::string_view mime, std::function<void(std::optional<std::vector<std::byte>>)> on_data) {
            invoke_callback(on_data, read(data, mime));
        };
    }

    const auto callback = window->options.on_drop;
    const drop_event event{
        .phase = phase,
        .position = window->to_logical(client),
        .mime_types = types_,
        .files = !paths_.empty(),
        .paths = paths_,
        .actions = allowed_,
        .action = selected_,
        .request = std::move(request),
    };
    return callback(event);
}

void win32_window::touchpad_release::operator()(touchpad_gestures* gestures) const {
    gestures->Release();
}

std::optional<std::string> placement_key(std::string_view name) {
    BCRYPT_ALG_HANDLE provider = nullptr;

    if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return std::nullopt;
    }

    std::array<UCHAR, 32> digest{};
    const auto result = BCryptHash(provider, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(name.data())), static_cast<ULONG>(name.size()), digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(provider, 0);

    if (result != 0) {
        return std::nullopt;
    }

    std::string key;

    for (const auto byte : digest) {
        key += std::format("{:02x}", byte);
    }

    return key;
}

std::filesystem::path win32_placement_file(std::string_view app_id, std::string_view name) {
    std::array<wchar_t, MAX_PATH> directory{};

    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, directory.data()))) {
        return {};
    }

    const auto app = placement_key(app_id);
    const auto window = placement_key(name);

    if (!app || !window) {
        return {};
    }

    return std::filesystem::path(directory.data()) / "AquariTK" / *app / "placement" / (*window + ".txt");
}

std::optional<window_placement> win32_window::load_placement(const win32_window* parent) {
    const auto& app = options.app_id;
    const auto& name = options.session_name;

    if (app.empty() || name.empty() || !connection->named_windows.emplace(app, name).second) {
        return std::nullopt;
    }

    owns_placement = true;
    placement_path = win32_placement_file(app, name);

    if (placement_path.empty()) {
        return std::nullopt;
    }

    std::ifstream input(placement_path, std::ios::binary);
    std::array<char, 8192> buffer{};
    input.read(buffer.data(), buffer.size());

    if (input.bad() || std::cmp_equal(input.gcount(), buffer.size())) {
        return std::nullopt;
    }

    auto saved = parse_placements({buffer.data(), static_cast<std::size_t>(input.gcount())}, "aqr-win32-placement 1");
    const auto found = saved.find(name);

    if (found == saved.end() || found->second.relative != (parent != nullptr)) {
        return std::nullopt;
    }

    return found->second;
}

void win32_window::remember_placement() {
    if (placement_path.empty()) {
        return;
    }

    const auto previous = placement;

    if (!windowed && !IsZoomed(hwnd) && !IsIconic(hwnd)) {
        RECT bounds{};
        RECT client{};
        const HWND owner = GetWindow(hwnd, GW_OWNER);
        const auto info = monitor_info(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));

        if (info && GetWindowRect(hwnd, &bounds) && GetClientRect(hwnd, &client) && client.right > 0 && client.bottom > 0) {
            RECT origin = info->rcWork;

            if (owner) {
                GetWindowRect(owner, &origin);
            }

            const float scale = dpi_scale(GetDpiForWindow(hwnd));
            placement = window_placement{
                .monitor = monitor_name(*info),
                .x = bounds.left - origin.left,
                .y = bounds.top - origin.top,
                .size = {static_cast<float>(client.right) / scale, static_cast<float>(client.bottom) / scale},
                .relative = owner != nullptr,
            };
        }
    }

    if (placement) {
        if (!IsIconic(hwnd)) {
            placement->maximized = windowed ? windowed->placement.showCmd == SW_SHOWMAXIMIZED : IsZoomed(hwnd) != FALSE;
        }

        placement->fullscreen = windowed.has_value();

        if (previous != placement) {
            placement_dirty = true;
            SetTimer(hwnd, placement_timer_id, 300, nullptr);
        }
    }
}

void win32_window::save_placement() {
    KillTimer(hwnd, placement_timer_id);

    if (!placement || !placement_dirty) {
        return;
    }

    std::error_code error;
    std::filesystem::create_directories(placement_path.parent_path(), error);

    if (error) {
        return;
    }

    auto partial = placement_path;
    partial += std::format(".{}.{}.tmp", GetCurrentProcessId(), GetCurrentThreadId());

    {
        std::ofstream output(partial, std::ios::binary | std::ios::trunc);
        output << format_placements({{options.session_name, *placement}}, "aqr-win32-placement 1");
        output.close();

        if (!output) {
            std::filesystem::remove(partial, error);
            return;
        }
    }

    if (MoveFileExW(partial.c_str(), placement_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        placement_dirty = false;
    } else {
        std::filesystem::remove(partial, error);
    }
}

void win32_window::restore_placement(const window_placement& saved, const win32_window* parent, RECT& bounds) {
    const auto preferred = find_monitor(saved.monitor);
    const auto monitor = parent      ? MonitorFromWindow(parent->hwnd, MONITOR_DEFAULTTONEAREST)
                         : preferred ? preferred
                                     : MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    const auto info = monitor_info(monitor);

    if (!info) {
        return;
    }

    UINT dpi_x = USER_DEFAULT_SCREEN_DPI;
    UINT dpi_y = USER_DEFAULT_SCREEN_DPI;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y);
    const float scale = dpi_scale(dpi_x);
    const RECT work = info->rcWork;
    RECT origin = work;

    if (parent) {
        GetWindowRect(parent->hwnd, &origin);
    }

    RECT frame{};

    if (options.decorations) {
        AdjustWindowRectExForDpi(&frame, style(), FALSE, 0, dpi_x);
    }

    const LONG area_width = work.right - work.left;
    const LONG area_height = work.bottom - work.top;
    const LONG width = std::clamp(to_pixels(std::min(saved.size.width, static_cast<float>(area_width) / scale), scale) + frame.right - frame.left, 1L, area_width);
    const LONG height = std::clamp(to_pixels(std::min(saved.size.height, static_cast<float>(area_height) / scale), scale) + frame.bottom - frame.top, 1L, area_height);
    const auto x = std::clamp(static_cast<long long>(origin.left) + saved.x, static_cast<long long>(work.left), static_cast<long long>(work.right - width));
    const auto y = std::clamp(static_cast<long long>(origin.top) + saved.y, static_cast<long long>(work.top), static_cast<long long>(work.bottom - height));
    bounds = {static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x) + width, static_cast<LONG>(y) + height};
}

win32_window::~win32_window() {
    if (hwnd) {
        save_placement();

        if (!tag_property.empty()) {
            RemovePropW(hwnd, tag_property.c_str());
        }
    }

    if (owns_placement) {
        connection->named_windows.erase({options.app_id, options.session_name});
    }

    if (touchpad) {
        touchpad->destroy();
    }

    if (hwnd && drops) {
        drops->window = nullptr;
        RevokeDragDrop(hwnd);
    }

    if (hwnd && !options.app_id.empty()) {
        set_app_id(hwnd, {});
    }

    destroy();

    if (icon) {
        DestroyIcon(icon);
    }
}

void win32_target::destroy() {
    if (!hwnd) {
        return;
    }

    SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);

    if (connection) {
        connection->forget(*this);
    }

    DestroyWindow(hwnd);
    hwnd = nullptr;
}

void win32_target::apply_cursor(cursor_shape shape) {
    cursor = shape;

    if (connection->hovered == this) {
        show_cursor(shape);
    }
}

void win32_target::apply_text_input(std::optional<text_input_state> state) {
    const bool reset = state && text_input && state->resets != text_input->resets;
    const bool was_password = text_input && text_input->password;
    text_input = std::move(state);
    win32_display& display = *connection;

    if (display.keyboard_target != this || !display.focused) {
        return;
    }

    const HWND window = display.focused->hwnd;
    const bool password = text_input && text_input->password;

    if (reset || password != was_password) {
        ++display.ime_generation;
    }

    if (display.text_services) {
        const rect area = text_input ? text_input->caret : rect{};
        const POINT start = to_screen({area.x, area.y});
        const POINT end = to_screen({area.x + area.width, area.y + area.height});
        const auto generation = display.ime_generation;
        display.tsf_active = sync_win32_text_services(*display.text_services, window, hwnd, text_input, {start.x, start.y, end.x, end.y}, [next = &display, target = hwnd, generation](text_input_event event) {
            next->defer([next, target, generation, event = std::move(event)] {
                if (next->ime_generation == generation && next->keyboard_target && next->keyboard_target->hwnd == target) {
                    next->keyboard_target->send(event);
                }
            });
        });

        if (display.tsf_active) {
            ImmAssociateContextEx(window, nullptr, password ? 0 : IACE_DEFAULT);
            return;
        }
    }

    if (!text_input || text_input->password) {
        if (HIMC context = ImmGetContext(window)) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
            ImmReleaseContext(window, context);
        }

        // A null input context disables the Windows input method.
        ImmAssociateContextEx(window, nullptr, 0);
        return;
    }

    ImmAssociateContextEx(window, nullptr, IACE_DEFAULT);
    HIMC context = ImmGetContext(window);

    if (!context) {
        return;
    }

    if (reset) {
        ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    }

    const rect& caret = text_input->caret;
    POINT top_left = to_screen({caret.x, caret.y});
    POINT bottom_right = to_screen({caret.x + caret.width, caret.y + caret.height});
    ScreenToClient(window, &top_left);
    ScreenToClient(window, &bottom_right);
    COMPOSITIONFORM composition{};
    composition.dwStyle = CFS_POINT;
    composition.ptCurrentPos = top_left;
    ImmSetCompositionWindow(context, &composition);
    CANDIDATEFORM candidate{};
    candidate.dwStyle = CFS_EXCLUDE;
    candidate.ptCurrentPos = {top_left.x, bottom_right.y};
    candidate.rcArea = {top_left.x, top_left.y, bottom_right.x, bottom_right.y};
    ImmSetCandidateWindow(context, &candidate);
    ImmReleaseContext(window, context);
}

LRESULT win32_target::handle(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERCAPTURECHANGED:
        return handle_touch(message, wparam, lparam);
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        connection->route_mouse(*this, message, wparam, lparam);
        return 0;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
        connection->route_mouse(*this, message, wparam, lparam);
        return TRUE;
    case WM_MOUSELEAVE:
        if (connection->hovered == this && !connection->pressed && connection->grabs.empty()) {
            POINT screen{};
            GetCursorPos(&screen);
            connection->hover(nullptr, screen);
        }

        return 0;
    case WM_CAPTURECHANGED:
        if (!connection->changing_capture && !connection->find(reinterpret_cast<HWND>(lparam))) {
            connection->cancel_press();
            connection->dismiss_grabs();
        }

        return 0;
    case WM_SETCURSOR:
        // Mouse capture sends cursor messages to the capture owner.
        if (LOWORD(lparam) == HTCLIENT) {
            show_cursor(connection->hovered ? connection->hovered->cursor : cursor);
            return TRUE;
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (software_paint) {
            PAINTSTRUCT paint{};
            HDC destination = BeginPaint(hwnd, &paint);
            software_paint(destination);
            EndPaint(hwnd, &paint);
        } else {
            ValidateRect(hwnd, nullptr);
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

LRESULT win32_window::handle(UINT message, WPARAM wparam, LPARAM lparam) {
    if (intercept) {
        if (const auto handled = intercept(message, wparam, lparam)) {
            return *handled;
        }
    }

    switch (message) {
    case WM_CLOSE:
        close_pending = true;
        return 0;
    case DM_POINTERHITTEST:
        if (touchpad) {
            touchpad->hit_test(wparam);
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SETTINGCHANGE:
        if (lparam && std::wstring_view(reinterpret_cast<const wchar_t*>(lparam)) == L"ImmersiveColorSet") {
            follow_system_theme(hwnd);
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_GETOBJECT:
        if (const auto answered = answer_object_request(hwnd, wparam, lparam)) {
            return static_cast<LRESULT>(*answered);
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SETFOCUS:
        connection->focused = this;
        connection->update_keyboard();
        connection->update_key_locks();
        return 0;
    case WM_KILLFOCUS:
        if (connection->focused == this) {
            connection->focused = nullptr;
            connection->update_keyboard();
        }

        return 0;
    case WM_ACTIVATEAPP:
        if (!wparam) {
            connection->dismiss_grabs();
        }

        return 0;
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) {
            follow_client_size(LOWORD(lparam), HIWORD(lparam));
            set_state({.maximized = wparam == SIZE_MAXIMIZED, .fullscreen = windowed.has_value(), .server_decorated = options.decorations});
        }

        if (connection->modal_loops > 0) {
            connection->modal_tick();
        }

        return 0;
    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
        ++connection->modal_loops;
        SetTimer(hwnd, modal_timer_id, connection->modal_timer_period(), nullptr);
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
        connection->modal_loops = std::max(connection->modal_loops - 1, 0);
        KillTimer(hwnd, modal_timer_id);
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_TIMER:
        if (wparam == modal_timer_id) {
            connection->modal_tick();
            return 0;
        }

        if (wparam == placement_timer_id) {
            save_placement();
            return 0;
        }

        if (wparam == touchpad_timer_id && touchpad) {
            touchpad->tick();
            return 0;
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_WINDOWPOSCHANGED:
        follow_monitors();
        remember_placement();
        // DefWindowProc sends WM_SIZE and WM_MOVE.
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_DPICHANGED: {
        pixel_scale = dpi_scale(HIWORD(wparam));
        scale_pending = true;
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(
            hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE
        );
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(lparam);
        const SIZE frame = frame_size();

        if (min_size.width > 0) {
            limits->ptMinTrackSize.x = to_pixels(min_size.width, pixel_scale) + frame.cx;
        }

        if (min_size.height > 0) {
            limits->ptMinTrackSize.y = to_pixels(min_size.height, pixel_scale) + frame.cy;
        }

        if (max_size.width > 0) {
            limits->ptMaxTrackSize.x = to_pixels(max_size.width, pixel_scale) + frame.cx;
        }

        if (max_size.height > 0) {
            limits->ptMaxTrackSize.y = to_pixels(max_size.height, pixel_scale) + frame.cy;
        }

        return 0;
    }
    case WM_NCCALCSIZE:
        // Maximized Win32 frames extend beyond the monitor edges. Extending the client area over the frame
        // retains system resize, snap, and minimize behavior.
        if (wparam && !options.decorations && !windowed) {
            if (IsZoomed(hwnd)) {
                const UINT dpi = GetDpiForWindow(hwnd);
                const int border = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                auto& client = reinterpret_cast<NCCALCSIZE_PARAMS*>(lparam)->rgrc[0];
                client.left += border;
                client.top += border;
                client.right -= border;
                client.bottom -= border;
            }

            return 0;
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        connection->deliver_key(*this, message, wparam, lparam);

        // Windows handles Alt+F4 and Alt+Space. Other system keys enter menu bar mode.
        if (message == WM_SYSKEYDOWN && (wparam == VK_F4 || wparam == VK_SPACE)) {
            return DefWindowProcW(hwnd, message, wparam, lparam);
        }

        return 0;
    case WM_CHAR:
    case WM_SYSCHAR:
        // Input methods can send characters without a key event.
        if (message == WM_SYSCHAR && wparam == VK_SPACE) {
            return DefWindowProcW(hwnd, message, wparam, lparam);
        }

        if (auto* target = connection->keyboard_target) {
            const wchar_t character = static_cast<wchar_t>(wparam);

            if (auto text = typed_text({&character, 1}); !text.empty()) {
                target->send(key_event{.type = key_event_type::press, .key = key::unknown, .modifiers = held_modifiers(), .text = std::move(text)});
            }
        }

        return 0;
    case WM_IME_SETCONTEXT:
        return DefWindowProcW(hwnd, message, wparam, lparam & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW));
    case WM_IME_STARTCOMPOSITION:
        return connection->keyboard_target && connection->keyboard_target->text_input ? 0 : DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_IME_COMPOSITION:
        if (connection->tsf_active) {
            return 0;
        }

        if (connection->keyboard_target && connection->keyboard_target->text_input) {
            if (connection->keyboard_target->text_input->password) {
                return 0;
            }

            return connection->deliver_composition(*this, lparam);
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_IME_ENDCOMPOSITION:
        if (connection->tsf_active) {
            return 0;
        }

        if (auto* target = connection->keyboard_target; target && target->text_input && !target->text_input->password) {
            target->send(text_input_event{});
            return 0;
        }

        return DefWindowProcW(hwnd, message, wparam, lparam);
    default:
        return win32_target::handle(message, wparam, lparam);
    }
}

void win32_window::set_fullscreen(bool fullscreen, const std::string& monitor) {
    if (fullscreen == windowed.has_value()) {
        return;
    }

    if (!fullscreen) {
        const restore_point previous = *std::exchange(windowed, std::nullopt);
        SetWindowLongPtrW(hwnd, GWL_STYLE, previous.style);
        SetWindowPlacement(hwnd, &previous.placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        set_state({.maximized = IsZoomed(hwnd) != FALSE, .fullscreen = false, .server_decorated = options.decorations});
        return;
    }

    restore_point previous{.style = GetWindowLongPtrW(hwnd, GWL_STYLE)};
    previous.placement.length = sizeof previous.placement;
    GetWindowPlacement(hwnd, &previous.placement);
    HMONITOR chosen = monitor.empty() ? nullptr : find_monitor(monitor);
    const auto info = monitor_info(chosen ? chosen : MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));

    if (!info) {
        return;
    }

    windowed = previous;
    const RECT& area = info->rcMonitor;
    SetWindowLongPtrW(hwnd, GWL_STYLE, (previous.style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW)) | WS_POPUP);
    SetWindowPos(
        hwnd, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER
    );
    set_state({.maximized = false, .fullscreen = true, .server_decorated = options.decorations});
}

bool win32_target::edit_menu(point position, std::vector<edit_menu_item> items) {
    if (items.empty()) {
        return false;
    }

    const auto screen = to_screen(position);
    connection->defer([display = connection.get(), window = hwnd, screen, items = std::move(items)]() mutable {
        if (!display->find(window)) {
            return;
        }

        display->cancel_press();
        const HMENU menu = CreatePopupMenu();

        if (!menu) {
            return;
        }

        for (std::size_t index = 0; index < items.size(); ++index) {
            const auto& item = items[index];
            AppendMenuW(menu, MF_STRING | (item.enabled ? MF_ENABLED : MF_GRAYED), index + 1, widen(item.label).c_str());
        }

        const UINT selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, screen.x, screen.y, 0, window, nullptr);
        DestroyMenu(menu);

        if (selected > 0 && selected <= items.size() && items[selected - 1].enabled && display->find(window)) {
            invoke_callback(items[selected - 1].action);
        }
    });
    return true;
}

void win32_window::show_window_menu(point position) {
    const POINT at = to_screen(position);
    const bool resizable = offered_actions.maximize;
    connection->defer([display = connection.get(), window = hwnd, at, resizable] {
        if (!display->find(window)) {
            return;
        }

        HMENU menu = GetSystemMenu(window, FALSE);

        if (!menu) {
            return;
        }

        display->cancel_press();
        const bool maximized = IsZoomed(window) != FALSE;
        const auto enable = [menu](UINT item, bool enabled) { EnableMenuItem(menu, item, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED)); };
        enable(SC_RESTORE, maximized);
        enable(SC_MOVE, !maximized);
        enable(SC_SIZE, !maximized && resizable);
        enable(SC_MINIMIZE, true);
        enable(SC_MAXIMIZE, !maximized && resizable);
        enable(SC_CLOSE, true);
        const auto command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window, nullptr);

        if (command != 0) {
            PostMessageW(window, WM_SYSCOMMAND, static_cast<WPARAM>(command), 0);
        }
    });
}

void win32_window::set_icon(int width, int height, std::span<const std::uint8_t> rgba) {
    HICON next = nullptr;

    if (!rgba.empty()) {
        BITMAPV5HEADER header{};
        header.bV5Size = sizeof header;
        header.bV5Width = width;
        // A negative bitmap height selects top-to-bottom rows.
        header.bV5Height = -height;
        header.bV5Planes = 1;
        header.bV5BitCount = 32;
        header.bV5Compression = BI_BITFIELDS;
        header.bV5RedMask = 0x00FF0000;
        header.bV5GreenMask = 0x0000FF00;
        header.bV5BlueMask = 0x000000FF;
        header.bV5AlphaMask = 0xFF000000;
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HBITMAP color = CreateDIBSection(screen, reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);

        if (!color) {
            return;
        }

        // Windows icons require straight alpha.
        const std::span pixels(static_cast<std::uint8_t*>(bits), rgba.size());

        for (std::size_t index = 0; index < rgba.size(); index += 4) {
            const unsigned alpha = rgba[index + 3];
            const auto straight = [alpha](unsigned channel) {
                return static_cast<std::uint8_t>(alpha == 0 ? 0 : std::min(255u, (channel * 255 + alpha / 2) / alpha));
            };
            pixels[index] = straight(rgba[index + 2]);
            pixels[index + 1] = straight(rgba[index + 1]);
            pixels[index + 2] = straight(rgba[index]);
            pixels[index + 3] = static_cast<std::uint8_t>(alpha);
        }

        const std::vector<std::uint8_t> mask_bits(static_cast<std::size_t>((width + 15) / 16 * 2 * height), 0);
        HBITMAP mask = CreateBitmap(width, height, 1, 1, mask_bits.data());
        ICONINFO info{.fIcon = TRUE, .xHotspot = 0, .yHotspot = 0, .hbmMask = mask, .hbmColor = color};
        next = CreateIconIndirect(&info);
        DeleteObject(mask);
        DeleteObject(color);

        if (!next) {
            return;
        }
    }

    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(next));
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(next));

    if (icon) {
        DestroyIcon(icon);
    }

    icon = next;
}

bool win32_display::frame_due(const win32_target& target) const {
    return target.frame_requested && !IsIconic(const_cast<win32_target&>(target).root().hwnd);
}

void win32_display::hover(win32_target* target, POINT screen) {
    // Mouse capture suppresses leave events and ends mouse tracking.
    if (target && GetCapture() != target->hwnd) {
        TRACKMOUSEEVENT tracking{.cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE, .hwndTrack = target->hwnd, .dwHoverTime = 0};
        TrackMouseEvent(&tracking);
    }

    if (target == hovered) {
        return;
    }

    if (win32_target* previous = std::exchange(hovered, target)) {
        POINT client = screen;
        ScreenToClient(previous->hwnd, &client);
        previous->last_pointer.reset();
        previous->send(mouse_event{.type = mouse_event_type::leave, .position = previous->to_logical(client), .modifiers = held_modifiers()});
    }

    if (!target) {
        return;
    }

    show_cursor(target->cursor);
    POINT client = screen;
    ScreenToClient(target->hwnd, &client);
    target->send(mouse_event{.type = mouse_event_type::enter, .position = target->to_logical(client), .modifiers = held_modifiers()});
}

void win32_display::deliver_scroll(win32_target& receiver, point scroll) {
    POINT screen{};
    GetCursorPos(&screen);
    win32_target* target = pressed ? pressed : target_at(screen);

    if (!target || !target->takes_pointer()) {
        target = &receiver;
    }

    POINT client = screen;
    ScreenToClient(target->hwnd, &client);
    target->send(mouse_event{.type = mouse_event_type::scroll, .position = target->to_logical(client), .scroll = scroll, .modifiers = held_modifiers()});
}

void win32_display::route_mouse(win32_target& receiver, UINT message, WPARAM wparam, LPARAM lparam) {
    const bool wheel = message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL;
    POINT screen = lparam_point(lparam);

    // Wheel messages come in screen coordinates, and the others in the receiver's.
    if (!wheel) {
        ClientToScreen(receiver.hwnd, &screen);
    }

    win32_target* target = &receiver;

    if (pressed) {
        target = pressed;
    } else if (!grabs.empty() || wheel) {
        target = target_at(screen);

        if (target && !target->takes_pointer()) {
            target = wheel ? &receiver : nullptr;
        }
    }

    if (!wheel) {
        hover(target, screen);
    }

    mouse_event event{.modifiers = held_modifiers()};
    event.from_touch = (GetMessageExtraInfo() & touch_signature_mask) == touch_signature;
    unsigned button_bit = 0;

    switch (message) {
    case WM_MOUSEMOVE:
        event.type = mouse_event_type::move;
        break;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA;
        const float distance = notches * static_cast<float>(lines == WHEEL_PAGESCROLL ? 3 : lines) * wheel_notch_per_line;
        event.type = mouse_event_type::scroll;
        // Positive wheel deltas scroll up or right.
        event.scroll = message == WM_MOUSEWHEEL ? point{0, -distance} : point{distance, 0};
        break;
    }
    default: {
        const bool press = message == WM_LBUTTONDOWN || message == WM_MBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_XBUTTONDOWN;
        event.type = press ? mouse_event_type::press : mouse_event_type::release;

        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) {
            event.button = mouse_button::left;
        } else if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP) {
            event.button = mouse_button::middle;
        } else if (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) {
            event.button = mouse_button::right;
        } else {
            event.button = GET_XBUTTON_WPARAM(wparam) == XBUTTON1 ? mouse_button::back : mouse_button::forward;
        }

        button_bit = 1u << std::to_underlying(event.button);
        break;
    }
    }

    if (event.type == mouse_event_type::press && !target) {
        dismiss_grabs();
        return;
    }

    if (!target) {
        return;
    }

    POINT client = screen;
    ScreenToClient(target->hwnd, &client);
    event.position = target->to_logical(client);

    // Windows repeats moves without motion, such as when the cursor changes.
    if (event.type == mouse_event_type::move) {
        if (target->last_pointer && target->last_pointer->x == event.position.x && target->last_pointer->y == event.position.y) {
            return;
        }

        target->last_pointer = event.position;
    }

    if (event.type == mouse_event_type::press) {
        if (buttons_down == 0) {
            pressed = target;
            update_capture();
        }

        buttons_down |= button_bit;
    }

    if (event.type == mouse_event_type::release) {
        if ((buttons_down & button_bit) == 0) {
            return;
        }

        buttons_down &= ~button_bit;
    }

    target->send(event);

    if (event.type == mouse_event_type::release && buttons_down == 0) {
        pressed = nullptr;
        update_capture();
        hover(target_at(screen), screen);
    }
}

void win32_display::cancel_press() {
    if (win32_target* target = std::exchange(pressed, nullptr)) {
        buttons_down = 0;
        target->send(mouse_event{.type = mouse_event_type::cancel, .modifiers = held_modifiers()});
    }

    update_capture();
}

void win32_display::update_capture() {
    HWND wanted = nullptr;

    if (pressed) {
        wanted = pressed->hwnd;
    } else if (!grabs.empty()) {
        wanted = grabs.back()->hwnd;
    }

    changing_capture = true;

    if (wanted && GetCapture() != wanted) {
        SetCapture(wanted);
    } else if (!wanted && find(GetCapture())) {
        ReleaseCapture();
    }

    changing_capture = false;
}

void win32_display::dismiss_grabs() {
    const auto dismissed = std::exchange(grabs, {});

    for (win32_popup* popup : std::views::reverse(dismissed)) {
        popup->close_pending = true;
    }

    if (!dismissed.empty()) {
        update_capture();
        update_keyboard();
    }
}

void win32_display::update_keyboard() {
    win32_target* next = focused;

    if (focused) {
        for (win32_popup* popup : std::views::reverse(grabs)) {
            if (&popup->root() == focused) {
                next = popup;
                break;
            }
        }
    }

    if (next == keyboard_target) {
        return;
    }

    if (keyboard_target) {
        keyboard_target->focus_pending = false;
    }

    keyboard_target = next;
    ++ime_generation;

    if (text_services) {
        tsf_active = false;
        clear_win32_text_services(*text_services);
    }

    if (next) {
        next->focus_pending = true;
        next->apply_text_input(next->text_input);
    }
}

void win32_display::forget(win32_target& target) {
    if (carried_window == target.hwnd) {
        carried_window = nullptr;
    }

    targets.erase(target.hwnd);
    std::erase(grabs, &target);

    if (hovered == &target) {
        hovered = nullptr;
    }

    if (pressed == &target) {
        pressed = nullptr;
        buttons_down = 0;
    }

    if (focused == &target) {
        focused = nullptr;
    }

    if (keyboard_target == &target) {
        keyboard_target = nullptr;
        ++ime_generation;

        if (text_services) {
            tsf_active = false;
            clear_win32_text_services(*text_services);
        }
    }

    update_capture();
    update_keyboard();
}

void win32_display::deliver_key(win32_window& window, UINT message, WPARAM wparam, LPARAM lparam) {
    const auto virtual_key = static_cast<UINT>(wparam);

    update_key_locks();

    if (virtual_key == VK_PROCESSKEY) {
        return;
    }

    const bool release = message == WM_KEYUP || message == WM_SYSKEYUP;
    const bool extended = (lparam & (1 << 24)) != 0;
    UINT scancode = (static_cast<UINT>(lparam) >> 16) & 0xFF;

    if (scancode == 0) {
        scancode = MapVirtualKeyW(virtual_key, MAPVK_VK_TO_VSC);
    }

    key_event event{
        .type = release ? key_event_type::release : ((lparam & (1 << 30)) != 0 ? key_event_type::repeat : key_event_type::press),
        .key = named_key(virtual_key),
        .modifiers = held_modifiers(),
        .text = {},
        .code = virtual_key == VK_NUMLOCK ? physical_key::num_lock : physical_key_from_scancode(scancode, extended),
        .native_code = extended ? (0xE000 | scancode) : scancode,
        .location = key_location::standard,
    };
    event.location = location_of(event.code);

    if (event.key == key::unknown) {
        event.key = symbol_key(virtual_key, scancode, event.modifiers);
    }

    if (!release) {
        // TranslateMessage posts typed characters after the key event.
        std::wstring typed;
        bool dead = false;
        MSG next{};

        while (PeekMessageW(&next, window.hwnd, 0, 0, PM_NOREMOVE)) {
            if (next.message == WM_DEADCHAR || next.message == WM_SYSDEADCHAR) {
                dead = true;
            } else if (next.message == WM_CHAR || (next.message == WM_SYSCHAR && next.wParam != VK_SPACE)) {
                typed += static_cast<wchar_t>(next.wParam);
            } else {
                break;
            }

            PeekMessageW(&next, window.hwnd, next.message, next.message, PM_REMOVE);
        }

        event.text = dead ? std::string() : typed_text(typed);

        // AltGr holds Control and Alt, but types a symbol rather than a shortcut.
        if (!event.text.empty() && event.modifiers.control && event.modifiers.alt && (GetKeyState(VK_RMENU) & 0x8000) != 0) {
            event.modifiers.control = false;
            event.modifiers.alt = false;
        }
    }

    if (win32_target* target = keyboard_target ? keyboard_target : &window) {
        target->send(event);
    }
}

LRESULT win32_display::deliver_composition(win32_window& window, LPARAM lparam) {
    HIMC context = ImmGetContext(window.hwnd);

    if (!context) {
        return 0;
    }

    const auto read = [context](DWORD kind) {
        const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
        std::wstring text(static_cast<std::size_t>(std::max<LONG>(bytes, 0)) / sizeof(wchar_t), L'\0');

        if (bytes > 0) {
            ImmGetCompositionStringW(context, kind, text.data(), static_cast<DWORD>(bytes));
        }

        return text;
    };
    text_input_event event;

    if ((lparam & GCS_RESULTSTR) != 0) {
        event.commit = narrow(read(GCS_RESULTSTR));
    }

    if ((lparam & GCS_COMPSTR) != 0) {
        const std::wstring preedit = read(GCS_COMPSTR);
        event.preedit = narrow(preedit);

        if ((lparam & GCS_CURSORPOS) != 0) {
            const LONG cursor = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
            const auto offset = narrow(std::wstring_view(preedit).substr(0, std::clamp<std::size_t>(static_cast<std::size_t>(std::max<LONG>(cursor, 0)), 0, preedit.size()))).size();
            event.preedit_cursor = std::pair{offset, offset};
        }
    }

    ImmReleaseContext(window.hwnd, context);

    if (keyboard_target) {
        keyboard_target->send(event);
    }

    return 0;
}

std::vector<monitor> win32_display::monitors() const {
    const auto friendly = friendly_monitor_names();
    std::vector<monitor> result;

    for (const HMONITOR handle : monitor_handles(nullptr)) {
        const auto info = monitor_info(handle);

        if (!info) {
            continue;
        }

        UINT dpi_x = USER_DEFAULT_SCREEN_DPI;
        UINT dpi_y = USER_DEFAULT_SCREEN_DPI;
        GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y);
        const float scale = dpi_scale(dpi_x);
        const RECT& area = info->rcMonitor;
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        const bool has_mode = EnumDisplaySettingsW(info->szDevice, ENUM_CURRENT_SETTINGS, &mode) != FALSE;
        const auto named = friendly.find(info->szDevice);
        result.push_back({
            .name = monitor_name(*info),
            .description = named == friendly.end() ? std::string() : narrow(named->second),
            .make = {},
            .model = {},
            // Windows places monitors in device pixels, which is the desktop's only shared space
            // when monitors have different scales.
            .position = point{static_cast<float>(area.left), static_cast<float>(area.top)},
            .size = {static_cast<float>(width) / scale, static_cast<float>(height) / scale},
            .pixel_width = width,
            .pixel_height = height,
            .scale = scale,
            // 0 and 1 stand for the hardware's default rate.
            .refresh_rate = has_mode && mode.dmDisplayFrequency > 1 ? static_cast<float>(mode.dmDisplayFrequency) : 0,
            .physical_size = {},
        });
    }

    return result;
}

std::string win32_display::label(physical_key value) const {
    if (value == physical_key::unidentified) {
        return {};
    }

    const HKL layout = GetKeyboardLayout(0);

    for (const bool extended : {false, true}) {
        for (UINT code = 1; code < 0x80; ++code) {
            if (physical_key_from_scancode(code, extended) != value) {
                continue;
            }

            const UINT virtual_key = MapVirtualKeyExW(extended ? (0xE000 | code) : code, MAPVK_VSC_TO_VK_EX, layout);
            const std::array<BYTE, 256> state{};
            std::array<wchar_t, 4> buffer{};
            const int length = ToUnicodeEx(virtual_key, code, state.data(), buffer.data(), static_cast<int>(buffer.size()), keep_keyboard_state, layout);

            // ToUnicodeEx returns a negative length for a dead key spacing character.
            if (length == 0 || buffer[0] <= 0x20 || buffer[0] == 0x7f) {
                return {};
            }

            CharUpperBuffW(buffer.data(), 1);
            return narrow({buffer.data(), 1});
        }
    }

    return {};
}

class win32_layer_surface final : public layer_surface_backend {
public:
    std::unique_ptr<win32_window> window;
    native_layer_options options;
    aqr::size requested;
    std::string placed_on;
    bool appbar = false;
    UINT appbar_message = 0;

    win32_layer_surface() = default;
    win32_layer_surface(const win32_layer_surface&) = delete;
    win32_layer_surface& operator=(const win32_layer_surface&) = delete;

    ~win32_layer_surface() override {
        remove_appbar();

        if (window) {
            window->intercept = nullptr;
        }
    }

    bool configured() const override { return window->configured(); }
    bool show_edit_menu(point position, std::vector<edit_menu_item> items) override { return window->edit_menu(position, std::move(items)); }
    aqr::size size() const override { return window->size(); }
    float scale() const override { return window->scale(); }
    void set_buffer_scale(float scale) override { window->set_buffer_scale(scale); }
    std::expected<std::unique_ptr<software_surface_backend>, std::string> create_software_surface(bool alpha) override {
        return window->create_software_surface(alpha);
    }
    void request_frame() override { window->request_frame(); }
    void set_cursor(cursor_shape shape) override { window->set_cursor(shape); }
    native_handles handles() const override { return window->handles(); }
    std::expected<std::unique_ptr<popup_backend>, std::string> create_popup(native_popup_options popup_options) override {
        return window->create_popup(std::move(popup_options));
    }
    std::expected<std::unique_ptr<child_surface_backend>, std::string> create_child() override { return window->create_child(); }

    void set_clipboard(std::vector<clipboard_format> formats) override { window->set_clipboard(std::move(formats)); }
    std::vector<std::string> clipboard_mime_types() const override { return window->clipboard_mime_types(); }
    void request_clipboard(std::string_view mime_type, std::function<void(std::optional<std::vector<std::byte>>)> on_data) override {
        window->request_clipboard(mime_type, std::move(on_data));
    }
    bool start_drag(native_drag drag) override { return window->start_drag(std::move(drag)); }
    void set_primary_selection_text(std::string text) override { window->set_primary_selection_text(std::move(text)); }
    void request_primary_selection_text(std::function<void(std::string)> on_text) override {
        window->request_primary_selection_text(std::move(on_text));
    }
    void set_text_input(std::optional<text_input_state> state) override { window->set_text_input(std::move(state)); }

    void activate() override {
        if (options.settings.keyboard != layer_keyboard::none) {
            SetForegroundWindow(window->hwnd);
        }
    }

    void set_settings(const layer_settings& settings) override {
        const layer_settings previous = std::exchange(options.settings, settings);

        if (settings == previous) {
            return;
        }

        apply_styles();
        place();

        if (settings.keyboard == layer_keyboard::exclusive && previous.keyboard != layer_keyboard::exclusive) {
            activate();
        }
    }

    void request_size(aqr::size size) override {
        if (size.width == requested.width && size.height == requested.height) {
            return;
        }

        requested = size;
        place();
    }

    DWORD extended_style() const {
        const auto& settings = options.settings;
        DWORD style = WS_EX_TOOLWINDOW;

        if (settings.layer == shell_layer::top || settings.layer == shell_layer::overlay) {
            style |= WS_EX_TOPMOST;
        }

        if (settings.keyboard == layer_keyboard::none) {
            style |= WS_EX_NOACTIVATE;
        }

        // Only layered windows let clicks through to other applications.
        if (settings.click_through) {
            style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
        }

        return style;
    }

    void apply_styles() {
        const HWND hwnd = window->hwnd;
        const LONG_PTR current = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        const LONG_PTR kept = current & WS_EX_LAYERED && !(current & WS_EX_TRANSPARENT) ? WS_EX_LAYERED : 0;
        const LONG_PTR next = static_cast<LONG_PTR>(extended_style()) | kept;

        if (next == current) {
            return;
        }

        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, next);

        // A layered window without attributes or UpdateLayeredWindow shows nothing.
        if ((next & WS_EX_LAYERED) && !(current & WS_EX_LAYERED)) {
            SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
        }
    }

    HMONITOR chosen_monitor() const {
        if (const HMONITOR named = options.monitor.empty() ? nullptr : find_monitor(options.monitor)) {
            return named;
        }

        return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    }

    void remove_appbar() {
        if (!appbar) {
            return;
        }

        APPBARDATA data{};
        data.cbSize = sizeof data;
        data.hWnd = window->hwnd;
        SHAppBarMessage(ABM_REMOVE, &data);
        appbar = false;
    }

    // The shell places this toolbar inward of existing toolbars such as the taskbar.
    LONG reserve(UINT edge, const RECT& monitor, LONG thickness) {
        APPBARDATA data{};
        data.cbSize = sizeof data;
        data.hWnd = window->hwnd;

        if (!appbar) {
            data.uCallbackMessage = appbar_message;
            appbar = SHAppBarMessage(ABM_NEW, &data) != FALSE;
        }

        data.uEdge = edge;
        data.rc = monitor;
        SHAppBarMessage(ABM_QUERYPOS, &data);

        switch (edge) {
        case ABE_TOP:
            data.rc.bottom = data.rc.top + thickness;
            break;
        case ABE_BOTTOM:
            data.rc.top = data.rc.bottom - thickness;
            break;
        case ABE_LEFT:
            data.rc.right = data.rc.left + thickness;
            break;
        default:
            data.rc.left = data.rc.right - thickness;
            break;
        }

        SHAppBarMessage(ABM_SETPOS, &data);

        switch (edge) {
        case ABE_TOP:
            return data.rc.top;
        case ABE_BOTTOM:
            return data.rc.bottom;
        case ABE_LEFT:
            return data.rc.left;
        default:
            return data.rc.right;
        }
    }

    void place() {
        const HMONITOR handle = chosen_monitor();
        const auto info = monitor_info(handle);

        if (!info) {
            return;
        }

        placed_on = monitor_name(*info);
        UINT dpi_x = USER_DEFAULT_SCREEN_DPI;
        UINT dpi_y = USER_DEFAULT_SCREEN_DPI;
        GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y);
        const float scale = dpi_scale(dpi_x);

        if (scale != window->pixel_scale) {
            window->pixel_scale = scale;
            window->scale_pending = true;
        }

        const auto& settings = options.settings;
        const auto& anchors = settings.anchors;
        const auto& margins = settings.margins;
        const auto pixels = [scale](float value) { return static_cast<LONG>(std::lround(value * scale)); };
        const LONG left = pixels(margins.left);
        const LONG right = pixels(margins.right);
        const LONG top = pixels(margins.top);
        const LONG bottom = pixels(margins.bottom);
        const RECT& whole = info->rcMonitor;
        RECT area = settings.exclusive_zone < 0 && !settings.auto_exclusive_zone ? whole : info->rcWork;
        const LONG width = anchors.left && anchors.right ? std::max<LONG>(1, area.right - area.left - left - right) : to_pixels(requested.width, scale);
        const LONG height = anchors.top && anchors.bottom ? std::max<LONG>(1, area.bottom - area.top - top - bottom) : to_pixels(requested.height, scale);
        const bool vertical_edge = anchors.top != anchors.bottom && anchors.left == anchors.right;
        const bool horizontal_edge = anchors.left != anchors.right && anchors.top == anchors.bottom;
        float zone = settings.exclusive_zone;

        if (settings.auto_exclusive_zone) {
            zone = vertical_edge ? static_cast<float>(height) / scale : horizontal_edge ? static_cast<float>(width) / scale
                                                                                        : 0;
        }

        if (zone > 0 && (vertical_edge || horizontal_edge)) {
            if (anchors.top && vertical_edge) {
                area.top = reserve(ABE_TOP, whole, pixels(zone) + top);
            } else if (anchors.bottom && vertical_edge) {
                area.bottom = reserve(ABE_BOTTOM, whole, pixels(zone) + bottom);
            } else if (anchors.left) {
                area.left = reserve(ABE_LEFT, whole, pixels(zone) + left);
            } else {
                area.right = reserve(ABE_RIGHT, whole, pixels(zone) + right);
            }
        } else {
            remove_appbar();
        }

        const auto along = [](bool start, bool end, LONG low, LONG high, LONG size, LONG before, LONG after) {
            if (start) {
                return low + before;
            }

            if (end) {
                return high - size - after;
            }

            return low + (high - low - size) / 2;
        };
        const LONG x = along(anchors.left, anchors.right, area.left, area.right, width, left, right);
        const LONG y = along(anchors.top, anchors.bottom, area.top, area.bottom, height, top, bottom);
        const bool below = settings.layer == shell_layer::background || settings.layer == shell_layer::bottom;
        SetWindowPos(window->hwnd, below ? HWND_BOTTOM : HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
    }

    std::optional<LRESULT> handle(UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == appbar_message && appbar_message != 0) {
            if (wparam == ABN_POSCHANGED) {
                place();
            }

            return 0;
        }

        switch (message) {
        case WM_MOUSEACTIVATE:
            if (options.settings.keyboard == layer_keyboard::none) {
                return MA_NOACTIVATE;
            }

            return std::nullopt;
        case WM_WINDOWPOSCHANGING: {
            const shell_layer value = options.settings.layer;

            if (value == shell_layer::background || value == shell_layer::bottom) {
                reinterpret_cast<WINDOWPOS*>(lparam)->hwndInsertAfter = HWND_BOTTOM;
            }

            return std::nullopt;
        }
        case WM_DPICHANGED:
            place();
            return 0;
        case WM_DISPLAYCHANGE:
            if (!placed_on.empty() && !find_monitor(placed_on)) {
                window->close_pending = true;
                return 0;
            }

            place();
            return 0;
        case WM_SETTINGCHANGE:
            if (wparam == SPI_SETWORKAREA) {
                place();
            }

            return std::nullopt;
        default:
            return std::nullopt;
        }
    }
};

std::expected<std::unique_ptr<window_backend>, std::string> win32_display::create_window(
    native_window_options options, const window_backend* parent
) {
    auto window = std::make_unique<win32_window>();
    window->connection = shared_from_this();
    window->options = std::move(options);
    window->current_state.server_decorated = window->options.decorations;
    window->reported_state = window->current_state;
    window->options.parent = nullptr;
    const auto* owner = static_cast<const win32_window*>(parent);
    const HWND created = CreateWindowExW(
        0, surface_class_name, widen(window->options.title).c_str(), window->style(), CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, owner ? owner->hwnd : nullptr, nullptr, instance, static_cast<win32_target*>(window.get())
    );

    if (!created) {
        window->connection = nullptr;
        return std::unexpected("Can't create a window: " + last_error());
    }

    targets.emplace(created, window.get());
    window->pixel_scale = dpi_scale(GetDpiForWindow(created));
    window->logical_size = window->options.size;
    const SIZE frame = window->frame_size();
    const LONG width = to_pixels(window->logical_size.width, window->pixel_scale) + frame.cx;
    const LONG height = to_pixels(window->logical_size.height, window->pixel_scale) + frame.cy;
    RECT bounds{};
    GetWindowRect(created, &bounds);

    if (owner) {
        RECT around{};
        GetWindowRect(owner->hwnd, &around);
        bounds.left = around.left + (around.right - around.left - width) / 2;
        bounds.top = around.top + (around.bottom - around.top - height) / 2;
    }

    if (!window->options.decorations) {
        SetWindowPos(created, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bounds.right = bounds.left + width;
    bounds.bottom = bounds.top + height;
    const auto saved = window->load_placement(owner);

    if (saved) {
        window->restore_placement(*saved, owner, bounds);
    }

    if (!window->options.tag.empty()) {
        window->tag_property = L"AquariTK.Tag." + widen(window->options.tag);
        SetPropW(created, window->tag_property.c_str(), reinterpret_cast<HANDLE>(1));
    }

    SetWindowPos(created, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
    follow_system_theme(created);

    if (window->options.follow_drag && drag_window && !carried_window) {
        carry(*window);
        ShowWindow(created, SW_SHOWNOACTIVATE);
    } else {
        ShowWindow(created, saved && saved->maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);

        if (saved && saved->fullscreen) {
            window->set_fullscreen(true, saved->monitor);
        }
    }

    window->follow_monitors();
    window->resize_pending = true;
    window->scale_pending = window->pixel_scale != 1;

    if (!window->options.app_id.empty()) {
        set_app_id(created, window->options.app_id);
    }

    attach_input(*window);
    return window;
}

void win32_display::attach_input(win32_window& window) {
    if (!ole_initialized) {
        return;
    }

    window.touchpad.reset(touchpad_gestures::create(window));
    auto* drops = new drop_target(&window);

    if (SUCCEEDED(RegisterDragDrop(window.hwnd, drops))) {
        window.drops = drops;
    }

    drops->Release();
}

std::expected<std::unique_ptr<layer_surface_backend>, std::string> win32_display::create_layer_surface(native_layer_options options) {
    auto shown = std::make_unique<win32_layer_surface>();
    auto window = std::make_unique<win32_window>();
    window->connection = shared_from_this();
    window->options = {
        .title = options.layer_namespace,
        .size = options.size,
        .decorations = false,
        .on_resize = std::move(options.on_resize),
        .on_scale = std::move(options.on_scale),
        .on_close = std::move(options.on_close),
        .on_mouse = std::move(options.on_mouse),
        .on_touch = std::move(options.on_touch),
        .on_pan = std::move(options.on_pan),
        .on_pinch = std::move(options.on_pinch),
        .on_drop = std::move(options.on_drop),
        .on_key = std::move(options.on_key),
        .on_focus = std::move(options.on_focus),
        .on_text_input = std::move(options.on_text_input),
        .on_frame = std::move(options.on_frame),
        .on_monitors = std::move(options.on_monitors),
        .on_pan_or_scroll = std::move(options.on_pan_or_scroll),
    };
    shown->options = std::move(options);
    shown->requested = shown->options.size;
    shown->appbar_message = RegisterWindowMessageW(L"AquariTK.LayerSurface");
    const HWND created = CreateWindowExW(
        shown->extended_style(), surface_class_name, widen(window->options.title).c_str(), WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1,
        1, nullptr, nullptr, instance, static_cast<win32_target*>(window.get())
    );

    if (!created) {
        window->connection = nullptr;
        return std::unexpected("Can't create a window: " + last_error());
    }

    targets.emplace(created, window.get());

    if (shown->options.settings.click_through) {
        SetLayeredWindowAttributes(created, 0, 255, LWA_ALPHA);
    }

    window->pixel_scale = dpi_scale(GetDpiForWindow(created));
    window->logical_size = shown->options.size;
    window->intercept = [layer = shown.get()](UINT message, WPARAM wparam, LPARAM lparam) { return layer->handle(message, wparam, lparam); };
    shown->window = std::move(window);
    shown->place();
    follow_system_theme(created);
    const bool takes_focus = shown->options.settings.keyboard == layer_keyboard::exclusive;
    ShowWindow(created, takes_focus ? SW_SHOW : SW_SHOWNOACTIVATE);

    if (takes_focus) {
        SetForegroundWindow(created);
    }

    shown->window->follow_monitors();
    shown->window->resize_pending = true;
    shown->window->scale_pending = shown->window->pixel_scale != 1;
    attach_input(*shown->window);
    return shown;
}
}

std::expected<std::shared_ptr<display_backend>, std::string> connect_win32(const std::string& name) {
    if (!name.empty()) {
        return std::unexpected("Windows has a single display, which takes no name");
    }

    // Fails when the process has set its awareness already, as with a manifest.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    auto connection = std::make_shared<win32_display>();
    connection->instance = this_module();
    const auto register_class = [&](const wchar_t* class_name, WNDPROC procedure) {
        WNDCLASSEXW description{};
        description.cbSize = sizeof description;
        description.lpfnWndProc = procedure;
        description.hInstance = connection->instance;
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.lpszClassName = class_name;
        return RegisterClassExW(&description) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    };

    if (!register_class(surface_class_name, surface_procedure) || !register_class(child_class_name, child_procedure) ||
        !register_class(helper_class_name, helper_procedure)) {
        return std::unexpected("Can't register a window class: " + last_error());
    }

    // Only top-level windows receive broadcasts such as WM_DISPLAYCHANGE.
    connection->helper = CreateWindowExW(
        0, helper_class_name, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, connection->instance, connection.get()
    );

    if (!connection->helper) {
        return std::unexpected("Can't create a window: " + last_error());
    }

    connection->ole_initialized = SUCCEEDED(OleInitialize(nullptr));

    if (connection->ole_initialized) {
        connection->text_services = create_win32_text_services();
    }
    active_keyboard_layout() = connection.get();
    return connection;
}

}
