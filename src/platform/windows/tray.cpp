module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <shellapi.h>

module aqr.platform;

import std;

namespace aqr::detail {

HBITMAP win32_png_to_bitmap(std::span<const std::byte> bytes);

namespace {

constexpr UINT tray_callback = WM_APP + 1;
constexpr UINT tray_icon_id = 1;
constexpr const wchar_t* tray_window_class = L"AquariTKTray";

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

// Win32 menus read an ampersand as the mark of an access key, and two as a literal one.
std::wstring menu_text(const tray_menu_entry& entry) {
    std::wstring text;

    for (const wchar_t character : widen(entry.label)) {
        text += character;

        if (character == L'&') {
            text += L'&';
        }
    }

    if (!entry.shortcut_text.empty()) {
        text += L'\t';
        text += widen(entry.shortcut_text);
    }

    return text;
}

const tray_pixmap* closest_pixmap(const std::vector<tray_pixmap>& pixmaps, int size) {
    const tray_pixmap* best = nullptr;

    for (const auto& pixmap : pixmaps) {
        const int longest = std::max(pixmap.width, pixmap.height);
        const int best_longest = best ? std::max(best->width, best->height) : 0;

        if (!best || (best_longest < size && longest > best_longest) || (longest >= size && longest < best_longest)) {
            best = &pixmap;
        }
    }

    return best;
}

HICON create_icon(const tray_pixmap& pixmap) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = pixmap.width;
    header.bV5Height = -pixmap.height;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);

    if (!color) {
        return nullptr;
    }

    auto* pixels = static_cast<std::uint8_t*>(bits);

    for (std::size_t index = 0; index + 3 < pixmap.argb.size(); index += 4) {
        pixels[index] = pixmap.argb[index + 3];
        pixels[index + 1] = pixmap.argb[index + 2];
        pixels[index + 2] = pixmap.argb[index + 1];
        pixels[index + 3] = pixmap.argb[index];
    }

    HBITMAP mask = CreateBitmap(pixmap.width, pixmap.height, 1, 1, nullptr);
    ICONINFO info{.fIcon = TRUE, .xHotspot = 0, .yHotspot = 0, .hbmMask = mask, .hbmColor = color};
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

void fill_menu(HMENU menu, const std::vector<tray_menu_entry>& entries, std::vector<std::int32_t>& commands, std::vector<HBITMAP>& bitmaps) {
    for (const auto& entry : entries) {
        if (!entry.visible) {
            continue;
        }

        if (entry.kind == tray_entry_kind::separator) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }

        const std::wstring text = menu_text(entry);
        MENUITEMINFOW item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_STRING | MIIM_ID;
        item.fType = entry.kind == tray_entry_kind::radio ? MFT_RADIOCHECK : MFT_STRING;
        item.fState = (entry.enabled ? MFS_ENABLED : MFS_DISABLED) | (entry.checked ? MFS_CHECKED : MFS_UNCHECKED);
        item.dwTypeData = const_cast<wchar_t*>(text.c_str());

        if (!entry.icon_png.empty()) {
            if (const HBITMAP bitmap = win32_png_to_bitmap(entry.icon_png)) {
                bitmaps.push_back(bitmap);
                item.fMask |= MIIM_BITMAP;
                item.hbmpItem = bitmap;
            }
        }

        if (entry.kind == tray_entry_kind::submenu) {
            item.fMask |= MIIM_SUBMENU;
            item.hSubMenu = CreatePopupMenu();
            fill_menu(item.hSubMenu, entry.children, commands, bitmaps);
        } else {
            commands.push_back(entry.id);
            item.wID = static_cast<UINT>(commands.size());
        }

        InsertMenuItemW(menu, GetMenuItemCount(menu), TRUE, &item);
    }
}

class win32_tray final : public tray_backend {
public:
    explicit win32_tray(tray_appearance appearance) : appearance_(std::move(appearance)) {}

    win32_tray(const win32_tray&) = delete;
    win32_tray& operator=(const win32_tray&) = delete;

    ~win32_tray() override {
        if (added_) {
            NOTIFYICONDATAW data = icon_data(0);
            Shell_NotifyIconW(NIM_DELETE, &data);
        }

        if (hwnd_) {
            DestroyWindow(hwnd_);
        }

        if (icon_) {
            DestroyIcon(icon_);
        }
    }

    std::expected<void, std::string> start() {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = window_procedure;
        description.hInstance = instance;
        description.lpszClassName = tray_window_class;

        if (!RegisterClassExW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return std::unexpected(std::format("Can't register the tray window class: error {}", GetLastError()));
        }

        // The shell broadcasts TaskbarCreated to top-level windows when it restarts.
        hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, tray_window_class, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);

        if (!hwnd_) {
            return std::unexpected(std::format("Can't create the tray window: error {}", GetLastError()));
        }

        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        update_icon();
        add();
        return {};
    }

    void set_appearance(const tray_appearance& appearance) override {
        const tray_appearance previous = std::exchange(appearance_, appearance);

        if (previous.icon != appearance_.icon) {
            update_icon();
        }

        if (added_ && (previous.icon != appearance_.icon || previous.tooltip != appearance_.tooltip || previous.title != appearance_.title)) {
            NOTIFYICONDATAW data = icon_data(NIF_ICON | NIF_TIP | NIF_SHOWTIP);
            Shell_NotifyIconW(NIM_MODIFY, &data);
        }
    }

    void set_menu(std::vector<tray_menu_entry> entries) override { entries_ = std::move(entries); }

    bool available() const override { return added_; }

    std::optional<wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }

    std::vector<tray_request> dispatch() override {
        MSG message{};

        while (PeekMessageW(&message, hwnd_, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        return std::exchange(requests_, {});
    }

private:
    NOTIFYICONDATAW icon_data(UINT flags) const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = hwnd_;
        data.uID = tray_icon_id;
        data.uFlags = flags;
        data.uCallbackMessage = tray_callback;
        data.hIcon = icon_ ? icon_ : LoadIconW(nullptr, IDI_APPLICATION);
        const std::wstring tip = widen(appearance_.tooltip.empty() ? appearance_.title : appearance_.tooltip);
        const std::size_t length = std::min(tip.size(), std::size(data.szTip) - 1);
        std::copy_n(tip.begin(), length, data.szTip);
        return data;
    }

    void update_icon() {
        if (icon_) {
            DestroyIcon(std::exchange(icon_, nullptr));
        }

        const UINT dpi = GetDpiForWindow(hwnd_);
        const int size = GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : USER_DEFAULT_SCREEN_DPI);

        if (const auto* pixmap = closest_pixmap(appearance_.icon, size)) {
            icon_ = create_icon(*pixmap);
        }
    }

    void add() {
        NOTIFYICONDATAW data = icon_data(NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP);
        const bool added = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;

        if (added) {
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        }

        if (std::exchange(added_, added) != added) {
            requests_.push_back({.kind = tray_request_kind::availability});
        }
    }

    void show_menu(int x, int y) {
        if (entries_.empty()) {
            return;
        }

        HMENU menu = CreatePopupMenu();
        std::vector<std::int32_t> commands;
        std::vector<HBITMAP> bitmaps;
        fill_menu(menu, entries_, commands, bitmaps);
        // The menu closes on a click elsewhere only while its owner is the foreground window.
        SetForegroundWindow(hwnd_);
        const UINT alignment = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
        const int chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | alignment, x, y, hwnd_, nullptr);
        PostMessageW(hwnd_, WM_NULL, 0, 0);
        DestroyMenu(menu);

        for (const HBITMAP bitmap : bitmaps) {
            DeleteObject(bitmap);
        }

        if (chosen > 0 && static_cast<std::size_t>(chosen) <= commands.size()) {
            requests_.push_back({.kind = tray_request_kind::menu_click, .entry = commands[static_cast<std::size_t>(chosen) - 1]});
        }
    }

    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == taskbar_created_ && taskbar_created_ != 0) {
            added_ = false;
            update_icon();
            add();
            return 0;
        }

        if (message == WM_DPICHANGED) {
            update_icon();

            if (added_) {
                NOTIFYICONDATAW data = icon_data(NIF_ICON);
                Shell_NotifyIconW(NIM_MODIFY, &data);
            }

            return 0;
        }

        if (message != tray_callback) {
            return DefWindowProcW(hwnd_, message, wparam, lparam);
        }

        // NOTIFYICON_VERSION_4 puts the event in the low word, and the anchor point in wparam.
        switch (LOWORD(lparam)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            requests_.push_back({.kind = tray_request_kind::activate});
            break;
        case WM_MBUTTONUP:
            requests_.push_back({.kind = tray_request_kind::secondary_activate});
            break;
        case WM_CONTEXTMENU:
            show_menu(static_cast<short>(LOWORD(wparam)), static_cast<short>(HIWORD(wparam)));
            break;
        default:
            break;
        }

        return 0;
    }

    static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        auto* self = reinterpret_cast<win32_tray*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self ? self->handle(message, wparam, lparam) : DefWindowProcW(hwnd, message, wparam, lparam);
    }

    tray_appearance appearance_;
    std::vector<tray_menu_entry> entries_;
    std::vector<tray_request> requests_;
    HWND hwnd_ = nullptr;
    HICON icon_ = nullptr;
    UINT taskbar_created_ = 0;
    bool added_ = false;
};

}

std::expected<std::unique_ptr<tray_backend>, std::string> connect_tray(const tray_appearance& appearance, const std::string&) {
    auto tray = std::make_unique<win32_tray>(appearance);

    if (auto started = tray->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return tray;
}

}
