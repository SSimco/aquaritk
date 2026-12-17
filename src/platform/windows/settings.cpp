module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

// Windows stores SystemParametersInfo settings under Control Panel.
constexpr std::array<const wchar_t*, 4> watched_keys = {
    L"Control Panel",
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
    L"Software\\Microsoft\\Windows\\DWM",
    L"Software\\Microsoft\\Accessibility",
};

std::optional<DWORD> read_dword(const wchar_t* key, const wchar_t* name) {
    DWORD value = 0;
    DWORD size = sizeof value;

    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }

    return value;
}

std::optional<std::wstring> read_string(const wchar_t* key, const wchar_t* name) {
    DWORD size = 0;

    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return std::nullopt;
    }

    std::wstring value(size / sizeof(wchar_t), L'\0');

    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }

    value.resize(value.find(L'\0'));
    return value;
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

// COLORREF and the DWM's accent hold red in the lowest byte.
color from_bgr(DWORD value) {
    return rgb(((value & 0xff) << 16) | (value & 0xff00) | ((value >> 16) & 0xff));
}

color system_color(int index) {
    return from_bgr(GetSysColor(index));
}

// High contrast themes are the system colors, which applications are expected to draw with.
system_palette high_contrast_palette() {
    const palette_colors active{
        .window = system_color(COLOR_WINDOW),
        .view = system_color(COLOR_WINDOW),
        .button = system_color(COLOR_BTNFACE),
        .text = system_color(COLOR_WINDOWTEXT),
        .muted_text = system_color(COLOR_GRAYTEXT),
        .border = system_color(COLOR_WINDOWTEXT),
        .selection = system_color(COLOR_HIGHLIGHT),
        .selected_text = system_color(COLOR_HIGHLIGHTTEXT),
        .link = system_color(COLOR_HOTLIGHT),
        .error = std::nullopt,
    };
    return {.active = active, .inactive = {}};
}

system_settings read_settings() {
    system_settings settings;
    constexpr const wchar_t* personalize = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

    if (const auto light = read_dword(personalize, L"AppsUseLightTheme")) {
        settings.scheme = *light != 0 ? color_scheme::light : color_scheme::dark;
    }

    HIGHCONTRASTW contrast{.cbSize = sizeof(HIGHCONTRASTW), .dwFlags = 0, .lpszDefaultScheme = nullptr};

    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0)) {
        settings.high_contrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }

    BOOL animations = TRUE;

    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) {
        settings.reduced_motion = !animations;
    }

    // A percentage from Settings > Accessibility > Text size.
    if (const auto scale = read_dword(L"Software\\Microsoft\\Accessibility", L"TextScaleFactor"); scale && *scale >= 100) {
        settings.text_scale = static_cast<float>(*scale) / 100;
    }

    if (const auto accent = read_dword(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor")) {
        settings.accent = from_bgr(*accent);
    }

    // At 96 DPI, so that the size is in logical pixels.
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof metrics;

    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, USER_DEFAULT_SCREEN_DPI)) {
        const LOGFONTW& font = metrics.lfMessageFont;
        // A negative height is the em size, and a positive one includes the internal leading.
        settings.font = system_font{.family = narrow(font.lfFaceName), .size = static_cast<float>(std::abs(font.lfHeight))};
    }

    // GetCaretBlinkTime reports INFINITE when blinking is disabled.
    const UINT blink = GetCaretBlinkTime();
    settings.input.caret_blink_interval = std::chrono::milliseconds(blink == INFINITE ? 0 : blink);

    if (const auto timeout = read_dword(L"Control Panel\\Desktop", L"CaretTimeout")) {
        settings.input.caret_blink_timeout = std::chrono::milliseconds(*timeout);
    }

    settings.input.double_click_interval = std::chrono::milliseconds(GetDoubleClickTime());
    settings.input.drag_threshold = static_cast<float>(GetSystemMetricsForDpi(SM_CXDRAG, USER_DEFAULT_SCREEN_DPI));

    if (settings.high_contrast) {
        settings.palette = high_contrast_palette();
    }

    return settings;
}

class win32_settings final : public settings_backend {
public:
    win32_settings() = default;
    win32_settings(const win32_settings&) = delete;
    win32_settings& operator=(const win32_settings&) = delete;

    ~win32_settings() override {
        for (HKEY key : keys_) {
            RegCloseKey(key);
        }

        if (changed_) {
            CloseHandle(changed_);
        }
    }

    std::expected<void, std::string> start() {
        changed_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);

        if (!changed_) {
            return std::unexpected("Can't create an event: " + std::system_category().message(static_cast<int>(GetLastError())));
        }

        for (const wchar_t* path : watched_keys) {
            HKEY key = nullptr;

            if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_NOTIFY, &key) == ERROR_SUCCESS) {
                keys_.push_back(key);
            }
        }

        watch();
        current_ = read_settings();
        return {};
    }

    std::vector<wait_source> sources() const override { return {win32_wait_source{.handle = changed_}}; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }

    std::optional<system_settings> dispatch() override {
        if (WaitForSingleObject(changed_, 0) != WAIT_OBJECT_0) {
            return std::nullopt;
        }

        ResetEvent(changed_);
        // Windows registry notifications fire once per subscription.
        watch();
        auto next = read_settings();

        if (next == current_) {
            return std::nullopt;
        }

        current_ = std::move(next);
        return current_;
    }

    const system_settings& current() const override { return current_; }

private:
    void watch() {
        for (HKEY key : keys_) {
            RegNotifyChangeKeyValue(key, TRUE, REG_NOTIFY_CHANGE_LAST_SET, changed_, TRUE);
        }
    }

    HANDLE changed_ = nullptr;
    std::vector<HKEY> keys_;
    system_settings current_;
};

}

std::expected<std::unique_ptr<settings_backend>, std::string> connect_settings() {
    auto settings = std::make_unique<win32_settings>();

    if (auto started = settings->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return settings;
}

}
