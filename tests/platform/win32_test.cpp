#include <catch2/catch_test_macros.hpp>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imm.h>
#include <ole2.h>
#include <propsys.h>
#include <shellapi.h>
#include <shlobj.h>

import std;
import aqr.platform;
#include "display_fixture.hpp"

namespace {

void dispatch_for(const aqr::native_display& display, std::chrono::milliseconds time) {
    const auto deadline = std::chrono::steady_clock::now() + time;

    while (std::chrono::steady_clock::now() < deadline) {
        display.wait(deadline);
        REQUIRE(display.dispatch().has_value());
    }
}

}

TEST_CASE("win32.window", "[display]") {
    const auto display = test_display();
    std::vector<aqr::size> resizes;
    auto created = aqr::native_window::create(
        display, {.title = "AquariTK test", .size = {320, 240}, .on_resize = [&](aqr::size size) { resizes.push_back(size); }}
    );
    REQUIRE(created.has_value());

    const auto handles = std::get<aqr::win32_handles>(created->handles());
    CHECK(handles.instance != nullptr);
    CHECK(handles.window != nullptr);
    CHECK(!created->configured());
    CHECK(created->size().width == 320);
    CHECK(created->size().height == 240);
    CHECK(created->scale() > 0);
    CHECK(resizes.empty());

    CHECK(display.dispatch().has_value());
    CHECK(created->configured());
    REQUIRE(resizes.size() == 1);
    CHECK(resizes[0].width == 320);
    CHECK(resizes[0].height == 240);

    CHECK(created->resize({400, 300}));
    CHECK(created->size().width == 400);
    CHECK(created->size().height == 300);

    created->set_size_limits({500, 0}, {});
    dispatch_for(display, std::chrono::milliseconds(50));
    CHECK(created->size().width >= 500);
    REQUIRE(resizes.size() >= 2);
    CHECK(resizes.back().width == created->size().width);
    CHECK(resizes.back().height == created->size().height);
}

TEST_CASE("win32.named_window_placement", "[display]") {
    const auto display = test_display();
    const aqr::native_window_options options{
        .app_id = "org.aquaritk.windows-tests",
        .session_name = "placement",
        .tag = "placement-test",
        .size = {280, 190},
    };

    {
        auto created = aqr::native_window::create(display, options);
        REQUIRE(created.has_value());
        const HWND handle = static_cast<HWND>(std::get<aqr::win32_handles>(created->handles()).window);
        CHECK(GetPropW(handle, L"AquariTK.Tag.placement-test") != nullptr);

        if (created->state().maximized || created->state().fullscreen) {
            created->set_fullscreen(false);
            created->set_maximized(false);
        }

        REQUIRE(created->resize({420, 260}));
        REQUIRE(display.dispatch().has_value());
    }

    auto restored = aqr::native_window::create(display, options);
    REQUIRE(restored.has_value());
    REQUIRE(display.dispatch().has_value());
    CHECK(restored->size().width == 420);
    CHECK(restored->size().height == 260);
}

TEST_CASE("win32.fixed_size_actions", "[display]") {
    const auto display = test_display();
    std::optional<aqr::window_actions> offered;
    auto created = aqr::native_window::create(display, {.size = {200, 100}, .on_actions = [&](aqr::window_actions actions) { offered = actions; }});
    REQUIRE(created.has_value());
    CHECK(created->actions().maximize);

    created->set_size_limits({200, 100}, {200, 100});
    CHECK(display.dispatch().has_value());
    REQUIRE(offered.has_value());
    CHECK(!offered->maximize);
    CHECK(offered->minimize);
}

TEST_CASE("win32.clipboard", "[display]") {
    const auto display = test_display();
    auto created = aqr::native_window::create(display, {.title = "Clipboard"});
    REQUIRE(created.has_value());

    int made = 0;
    const auto custom = std::vector<std::byte>{std::byte{1}, std::byte{0}, std::byte{2}};
    created->set_clipboard({
        {.mime_type = std::string(aqr::text_mime_type), .data = [&] {
             ++made;
             const auto text = std::as_bytes(std::span(std::string_view("one\ntwo")));
             return std::vector<std::byte>(text.begin(), text.end());
         }},
        {.mime_type = "application/x-aqr-test", .data = [&] { return custom; }},
    });
    CHECK(made == 0);

    const auto types = created->clipboard_mime_types();
    CHECK(std::ranges::contains(types, std::string(aqr::text_mime_type)));
    CHECK(std::ranges::contains(types, std::string("application/x-aqr-test")));

    std::optional<std::string> text;
    created->request_clipboard_text([&](std::string value) { text = std::move(value); });
    CHECK(text == "one\ntwo");
    CHECK(made == 1);

    std::optional<std::optional<std::vector<std::byte>>> bytes;
    created->request_clipboard("application/x-aqr-test", [&](std::optional<std::vector<std::byte>> value) { bytes = std::move(value); });
    REQUIRE(bytes.has_value());
    CHECK(*bytes == custom);

    bytes.reset();
    created->request_clipboard("application/x-aqr-missing", [&](std::optional<std::vector<std::byte>> value) { bytes = std::move(value); });
    REQUIRE(bytes.has_value());
    CHECK(!bytes->has_value());

    std::optional<std::string> primary;
    created->request_primary_selection_text([&](std::string value) { primary = std::move(value); });
    CHECK(primary == "");

    auto other = aqr::native_window::create(display, {.title = "Other clipboard window"});
    REQUIRE(other.has_value());
    created->set_primary_selection_text("Selected text");
    other->request_primary_selection_text([&](std::string value) { primary = std::move(value); });
    CHECK(primary == "Selected text");
    other->request_clipboard_text([&](std::string value) { text = std::move(value); });
    CHECK(text == "one\ntwo");
}

TEST_CASE("win32.bitmap_clipboard", "[display]") {
    const auto display = test_display();
    auto window = aqr::native_window::create(display, {});
    REQUIRE(window.has_value());
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    HGLOBAL dib = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + 4);
    REQUIRE(dib != nullptr);
    auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(dib));
    REQUIRE(header != nullptr);
    header->biSize = sizeof(BITMAPINFOHEADER);
    header->biWidth = 1;
    header->biHeight = 1;
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    GlobalUnlock(dib);
    REQUIRE(OpenClipboard(hwnd) != FALSE);
    EmptyClipboard();
    const bool copied = SetClipboardData(CF_DIB, dib) != nullptr;
    CloseClipboard();
    REQUIRE(copied);
    CHECK(std::ranges::contains(window->clipboard_mime_types(), "image/png"));

    std::optional<std::vector<std::byte>> png;
    window->request_clipboard("image/png", [&](std::optional<std::vector<std::byte>> bytes) { png = std::move(bytes); });
    REQUIRE(png.has_value());
    REQUIRE(png->size() > 8);
    CHECK((*png)[0] == std::byte{0x89});
    CHECK((*png)[1] == std::byte{'P'});
}

TEST_CASE("win32.popup", "[display]") {
    const auto display = test_display();
    auto window = aqr::native_window::create(display, {.title = "Popup parent", .size = {400, 300}});
    REQUIRE(window.has_value());
    std::vector<aqr::size> resizes;
    auto popup = aqr::native_popup::create(
        *window, {.anchor = {20, 30, 100, 20}, .size = {120, 80}, .on_resize = [&](aqr::size size) { resizes.push_back(size); }}
    );
    REQUIRE(popup.has_value());
    CHECK(!popup->configured());
    CHECK(popup->size().width == 120);
    CHECK(popup->scale() == window->scale());
    CHECK(std::holds_alternative<aqr::win32_handles>(popup->handles()));

    const auto placed = popup->position();
    CHECK(placed.x <= 20);
    CHECK((placed.y == 50 || placed.y + 80 <= 30));

    CHECK(display.dispatch().has_value());
    REQUIRE(resizes.size() == 1);

    popup->reposition({20, 30, 100, 20}, {150, 90});
    CHECK(popup->size().width == 120);
    CHECK(display.dispatch().has_value());
    CHECK(popup->size().width == 150);
    REQUIRE(resizes.size() == 2);
    CHECK(resizes[1].height == 90);

    auto child = aqr::native_child_surface::create(*popup);
    REQUIRE(child.has_value());
    CHECK(std::get<aqr::win32_handles>(child->handles()).window != nullptr);
    child->place({10, 10, 50, 40});
    child->hide();
}

TEST_CASE("win32.monitors", "[display]") {
    const auto display = test_display();
    const auto monitors = display.monitors();
    REQUIRE(!monitors.empty());

    for (const auto& monitor : monitors) {
        CHECK(!monitor.name.empty());
        CHECK(monitor.pixel_width > 0);
        CHECK(monitor.scale > 0);
    }

    std::vector<std::string> shown_on;
    auto window = aqr::native_window::create(display, {.on_monitors = [&](std::vector<std::string> names) { shown_on = std::move(names); }});
    REQUIRE(window.has_value());
    CHECK(display.dispatch().has_value());
    REQUIRE(!shown_on.empty());
    CHECK(std::ranges::any_of(monitors, [&](const aqr::monitor& monitor) { return monitor.name == shown_on.front(); }));
}

TEST_CASE("win32.maximize", "[display]") {
    const auto display = test_display();
    std::vector<aqr::window_state> states;
    auto window = aqr::native_window::create(
        display, {.size = {300, 200}, .decorations = false, .on_state = [&](aqr::window_state state) { states.push_back(state); }}
    );
    REQUIRE(window.has_value());
    dispatch_for(display, std::chrono::milliseconds(50));
    window->set_decorations(true);
    dispatch_for(display, std::chrono::milliseconds(50));

    window->set_maximized(true);
    dispatch_for(display, std::chrono::milliseconds(300));
    CHECK(window->state().maximized);

    window->set_maximized(false);
    dispatch_for(display, std::chrono::milliseconds(300));
    INFO("States: " << [&] {
        std::string listed;
        for (const auto state : states) {
            listed += state.maximized ? "max " : "normal ";
        }
        return listed;
    }());
    CHECK(!window->state().maximized);
    REQUIRE(!states.empty());
    CHECK(!states.back().maximized);
}

TEST_CASE("win32.notification_registration", "[display]") {
    const auto display = test_display();
    constexpr auto app = "org.aqr.Win32NotificationTest";
    constexpr auto identity = L"Software\\Classes\\AppUserModelId\\org.aqr.Win32NotificationTest";
    constexpr auto clsid = L"Software\\Classes\\CLSID\\{E528F3B7-5055-595E-9D61-0DD996B2D215}";
    constexpr auto server = L"Software\\Classes\\CLSID\\{E528F3B7-5055-595E-9D61-0DD996B2D215}\\LocalServer32";

    struct registration_cleanup {
        const wchar_t* identity;
        const wchar_t* clsid;
        const wchar_t* server;
        std::filesystem::path shortcut;

        ~registration_cleanup() {
            if (DeleteFileW(shortcut.c_str())) {
                SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW, shortcut.c_str(), nullptr);
            }

            RegDeleteKeyW(HKEY_CURRENT_USER, identity);
            RegDeleteKeyW(HKEY_CURRENT_USER, server);
            RegDeleteKeyW(HKEY_CURRENT_USER, clsid);
        }
    };

    const auto key_exists = [](HKEY hive, const wchar_t* path) {
        HKEY key = nullptr;

        if (RegOpenKeyExW(hive, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
            return false;
        }

        RegCloseKey(key);
        return true;
    };
    const auto read = [](const wchar_t* path, const wchar_t* name) {
        std::array<wchar_t, 512> value{};
        DWORD size = sizeof value;

        if (RegGetValueW(HKEY_CURRENT_USER, path, name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) {
            return std::wstring();
        }

        return std::wstring(value.data());
    };

    std::array<wchar_t, MAX_PATH> programs{};
    REQUIRE(SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, SHGFP_TYPE_CURRENT, programs.data())));
    const auto shortcut = std::filesystem::path(programs.data()) / L"org.aqr.Win32NotificationTest.lnk";

    if (std::filesystem::exists(shortcut) || key_exists(HKEY_CURRENT_USER, identity) ||
        key_exists(HKEY_CLASSES_ROOT, L"CLSID\\{E528F3B7-5055-595E-9D61-0DD996B2D215}")) {
        SKIP("This user already has a registration for the test app");
    }

    const registration_cleanup cleanup{identity, clsid, server, shortcut};
    const auto actions = aqr::detail::serve_app_actions(app);
    REQUIRE(actions.has_value());
    CHECK_FALSE(key_exists(HKEY_CURRENT_USER, identity));
    CHECK_FALSE(key_exists(HKEY_CURRENT_USER, server));
    CHECK_FALSE(std::filesystem::exists(shortcut));

    const auto notifications = aqr::detail::connect_notifications({.app_id = app});
    INFO((notifications ? "" : notifications.error()));
    REQUIRE((notifications || notifications.error() == "Windows notifications are disabled for the application"));
    REQUIRE(key_exists(HKEY_CURRENT_USER, identity));
    REQUIRE(key_exists(HKEY_CURRENT_USER, server));
    REQUIRE(std::filesystem::exists(shortcut));

    std::array<wchar_t, MAX_PATH> executable{};
    REQUIRE(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())) > 0);
    const std::wstring command = L"\"" + std::wstring(executable.data()) + L"\"";
    CHECK(read(server, nullptr) == command);
    CHECK(read(server, L"AquariTK.Command") == command);
    CHECK(read(identity, L"CustomActivator") == L"{E528F3B7-5055-595E-9D61-0DD996B2D215}");
    CHECK(read(identity, L"DisplayName") == std::filesystem::path(executable.data()).stem().wstring());

    // A shortcut left by a build at another path is pointed at this executable.
    const auto shortcut_target = [&](const wchar_t* replacement) {
        IShellLinkW* link = nullptr;
        IPersistFile* file = nullptr;
        std::array<wchar_t, MAX_PATH> target{};
        REQUIRE(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))));
        REQUIRE(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))));
        REQUIRE(SUCCEEDED(file->Load(shortcut.c_str(), STGM_READWRITE)));

        if (replacement) {
            CHECK(SUCCEEDED(link->SetPath(replacement)));
            CHECK(SUCCEEDED(file->Save(nullptr, TRUE)));
        }

        CHECK(SUCCEEDED(link->GetPath(target.data(), static_cast<int>(target.size()), nullptr, SLGP_RAWPATH)));
        file->Release();
        link->Release();
        return std::wstring(target.data());
    };
    REQUIRE(_wcsicmp(shortcut_target(L"C:\\Old Build\\gallery.exe").c_str(), L"C:\\Old Build\\gallery.exe") == 0);
    const auto moved_notifications = aqr::detail::connect_notifications({.app_id = app});
    INFO((moved_notifications ? "" : moved_notifications.error()));
    CHECK((moved_notifications || moved_notifications.error() == "Windows notifications are disabled for the application"));
    CHECK(_wcsicmp(shortcut_target(nullptr).c_str(), executable.data()) == 0);

    constexpr wchar_t installer_command[] = L"\"C:\\Installed Apps\\gallery.exe\"";
    REQUIRE(RegSetKeyValueW(HKEY_CURRENT_USER, server, nullptr, REG_SZ, installer_command, sizeof installer_command) == ERROR_SUCCESS);
    const auto installer_notifications = aqr::detail::connect_notifications({.app_id = app});
    CHECK(read(server, nullptr) == installer_command);
}

TEST_CASE("win32.can_pick_color", "[display]") {
    const auto dialogs = aqr::detail::connect_file_dialogs();
    REQUIRE(dialogs.has_value());
    std::optional<bool> supported;
    (*dialogs)->query_color_picking([&](bool value) { supported = value; });
    CHECK(supported == true);
}

TEST_CASE("win32.file_dialog_closed", "[display]") {
    auto dialogs = aqr::detail::connect_file_dialogs();
    REQUIRE(dialogs.has_value());
    bool answered = false;
    auto request = (*dialogs)->show({}, {.title = "Never shown"}, [&](aqr::file_dialog_result) { answered = true; });
    request.reset();

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (std::chrono::steady_clock::now() < deadline) {
        (*dialogs)->dispatch();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    CHECK(!answered);
    dialogs->reset();
}

TEST_CASE("win32.settings", "[display]") {
    auto settings = aqr::detail::connect_settings();
    REQUIRE(settings.has_value());
    const auto& read = (*settings)->current();
    CHECK(read.text_scale >= 1);
    CHECK(read.input.double_click_interval.count() > 0);
    CHECK(read.input.drag_threshold > 0);
    REQUIRE(read.font.has_value());
    CHECK(!read.font->family.empty());
    CHECK(read.font->size > 0);
    const auto sources = (*settings)->sources();
    REQUIRE(sources.size() == 1);
    CHECK(std::holds_alternative<aqr::win32_wait_source>(sources.front()));
}

namespace {

class dropped_files final : public IDataObject {
public:
    explicit dropped_files(std::wstring list, std::wstring text = {}) : list_(std::move(list)), text_(std::move(text)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IDataObject)) {
            *object = static_cast<IDataObject*>(this);
            return S_OK;
        }

        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format, STGMEDIUM* medium) override {
        if (FAILED(QueryGetData(format))) {
            return DV_E_FORMATETC;
        }

        if (format->cfFormat == CF_UNICODETEXT) {
            const std::size_t bytes = (text_.size() + 1) * sizeof(wchar_t);
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
            void* output = memory ? GlobalLock(memory) : nullptr;

            if (!output) {
                GlobalFree(memory);
                return E_OUTOFMEMORY;
            }

            std::memcpy(output, text_.c_str(), bytes);
            GlobalUnlock(memory);
            *medium = {.tymed = TYMED_HGLOBAL, .hGlobal = memory, .pUnkForRelease = nullptr};
            return S_OK;
        }

        const std::size_t bytes = sizeof(DROPFILES) + list_.size() * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
        auto* files = static_cast<DROPFILES*>(GlobalLock(memory));
        files->pFiles = sizeof(DROPFILES);
        files->fWide = TRUE;
        std::memcpy(reinterpret_cast<std::byte*>(files) + sizeof(DROPFILES), list_.data(), list_.size() * sizeof(wchar_t));
        GlobalUnlock(memory);
        *medium = {.tymed = TYMED_HGLOBAL, .hGlobal = memory, .pUnkForRelease = nullptr};
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format) override {
        const bool offered = (format->cfFormat == CF_HDROP && !list_.empty()) || (format->cfFormat == CF_UNICODETEXT && !text_.empty());
        return offered && (format->tymed & TYMED_HGLOBAL) != 0 ? S_OK : DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
        out->ptd = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC** formats) override {
        if (direction != DATADIR_GET) {
            return E_NOTIMPL;
        }

        std::vector<FORMATETC> offered;

        if (!list_.empty()) {
            offered.push_back({CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL});
        }

        if (!text_.empty()) {
            offered.push_back({CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL});
        }

        return SHCreateStdEnumFmtEtc(static_cast<UINT>(offered.size()), offered.data(), formats);
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    std::wstring list_;
    std::wstring text_;
};

struct recorded_drop {
    aqr::drop_phase phase;
    aqr::point position;
    std::vector<std::filesystem::path> paths;
};

}

TEST_CASE("win32.file_drop", "[display]") {
    const auto display = test_display();
    std::vector<recorded_drop> drops;
    auto window = aqr::native_window::create(
        display, {.size = {300, 200}, .on_drop = [&](const aqr::drop_event& event) -> std::optional<aqr::drop_answer> {
                      drops.push_back({event.phase, event.position, {event.paths.begin(), event.paths.end()}});

                      if (event.position.x < 150) {
                          return aqr::drop_answer{};
                      }

                      return std::nullopt;
                  }}
    );
    REQUIRE(window.has_value());
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    // OLE exposes cross-process drop targets through the OleDropTargetInterface window property.
    auto* target = static_cast<IDropTarget*>(GetPropW(hwnd, L"OleDropTargetInterface"));

    if (!target) {
        SKIP("This system keeps drop targets elsewhere");
    }

    const auto screen = [&](float x, float y) {
        POINT at{std::lround(x * window->scale()), std::lround(y * window->scale())};
        ClientToScreen(hwnd, &at);
        return POINTL{at.x, at.y};
    };
    dropped_files files(std::wstring(L"C:\\notes.txt") + L'\0' + L"C:\\photo.png" + L'\0' + L'\0');
    DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    CHECK(target->DragEnter(&files, 0, screen(10, 20), &effect) == S_OK);
    CHECK(effect == DROPEFFECT_COPY);
    REQUIRE(drops.size() == 1);
    CHECK(drops[0].phase == aqr::drop_phase::enter);
    CHECK(drops[0].position.x == 10);
    CHECK(drops[0].position.y == 20);
    CHECK(drops[0].paths == std::vector<std::filesystem::path>{L"C:\\notes.txt", L"C:\\photo.png"});

    effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    target->DragOver(0, screen(200, 20), &effect);
    CHECK(effect == DROPEFFECT_NONE);

    effect = DROPEFFECT_COPY;
    target->Drop(&files, 0, screen(200, 20), &effect);
    CHECK(effect == DROPEFFECT_NONE);
    REQUIRE(drops.size() == 3);
    CHECK(drops[2].phase == aqr::drop_phase::leave);

    effect = DROPEFFECT_COPY;
    target->DragEnter(&files, 0, screen(10, 20), &effect);
    target->DragOver(0, screen(20, 30), &effect);
    target->Drop(&files, 0, screen(20, 30), &effect);
    CHECK(effect == DROPEFFECT_COPY);
    REQUIRE(drops.size() == 6);
    CHECK(drops[5].phase == aqr::drop_phase::drop);
    CHECK(drops[5].position.x == 20);
    CHECK(drops[5].paths.size() == 2);

    effect = DROPEFFECT_COPY;
    target->DragEnter(&files, 0, screen(10, 20), &effect);
    target->DragLeave();
    REQUIRE(drops.size() == 8);
    CHECK(drops[7].phase == aqr::drop_phase::leave);
}

TEST_CASE("win32.ole_text_drop", "[display]") {
    const auto display = test_display();
    std::vector<std::string> offered;
    std::optional<std::string> received;
    auto window = aqr::native_window::create(display, {.on_drop = [&](const aqr::drop_event& event) -> std::optional<aqr::drop_answer> {
                                                 offered.assign(event.mime_types.begin(), event.mime_types.end());

                                                 if (event.phase == aqr::drop_phase::drop && event.request) {
                                                     event.request(aqr::text_mime_type, [&](std::optional<std::vector<std::byte>> data) {
                                                         if (data) {
                                                             received.emplace(reinterpret_cast<const char*>(data->data()), data->size());
                                                         }
                                                     });
                                                 }

                                                 return aqr::drop_answer{.actions = aqr::drop_action::copy | aqr::drop_action::move, .preferred = aqr::drop_action::copy};
                                             }});
    REQUIRE(window.has_value());
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    auto* target = static_cast<IDropTarget*>(GetPropW(hwnd, L"OleDropTargetInterface"));

    if (!target) {
        SKIP("This system keeps drop targets elsewhere");
    }

    POINT origin{};
    ClientToScreen(hwnd, &origin);
    const POINTL at{origin.x, origin.y};
    dropped_files data({}, L"First\r\n\u4f60");
    constexpr DWORD available = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    DWORD effect = available;
    CHECK(target->DragEnter(&data, 0, at, &effect) == S_OK);
    CHECK(effect == DROPEFFECT_COPY);
    CHECK(offered == std::vector<std::string>{std::string(aqr::text_mime_type)});
    CHECK_FALSE(received.has_value());

    effect = available;
    CHECK(target->DragOver(MK_CONTROL | MK_SHIFT, at, &effect) == S_OK);
    CHECK(effect == DROPEFFECT_NONE);

    effect = available;
    CHECK(target->Drop(&data, MK_SHIFT, at, &effect) == S_OK);
    CHECK(effect == DROPEFFECT_MOVE);
    CHECK(received == "First\n\u4f60");
}

TEST_CASE("win32.app_id", "[display]") {
    const auto display = test_display();
    auto window = aqr::native_window::create(display, {.app_id = "org.aqr.test"});
    REQUIRE(window.has_value());
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    IPropertyStore* store = nullptr;

    if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store)))) {
        SKIP("This system has no window property stores");
    }

    constexpr PROPERTYKEY app_id_key{{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
    PROPVARIANT value{};
    const HRESULT read = store->GetValue(app_id_key, &value);

    // Wine's window property stores keep nothing.
    if (read == E_NOTIMPL) {
        store->Release();
        SKIP("This system's window property stores keep no values");
    }

    CHECK(SUCCEEDED(read));
    CHECK(value.vt == VT_LPWSTR);
    CHECK((value.vt == VT_LPWSTR && std::wstring_view(value.pwszVal) == L"org.aqr.test"));
    PropVariantClear(&value);
    store->Release();
}

TEST_CASE("win32.modal_loop", "[display]") {
    const auto display = test_display();
    std::vector<std::string> calls;
    auto window = aqr::native_window::create(display, {.size = {300, 200}, .on_resize = [&](aqr::size size) {
                                                           calls.push_back(std::format("resize {}", size.width));
                                                       }});
    REQUIRE(window.has_value());
    display.on_modal_loop([&] { calls.emplace_back("paint"); });
    CHECK(display.dispatch().has_value());
    calls.clear();
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);

    SendMessageW(hwnd, WM_ENTERSIZEMOVE, 0, 0);
    RECT bounds{};
    GetWindowRect(hwnd, &bounds);
    SetWindowPos(hwnd, nullptr, 0, 0, bounds.right - bounds.left + 40, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    REQUIRE(calls.size() >= 2);
    CHECK(calls[0].starts_with("resize"));
    CHECK(calls[1] == "paint");
    CHECK(window->size().width > 300);

    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);

    while (std::chrono::steady_clock::now() < until) {
        MSG message{};

        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    CHECK(std::ranges::count(calls, "paint") >= 3);
    SendMessageW(hwnd, WM_EXITSIZEMOVE, 0, 0);
    calls.clear();
    SetWindowPos(hwnd, nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(std::ranges::count(calls, "paint") == 0);
    CHECK(display.dispatch().has_value());
    CHECK(std::ranges::count(calls, "paint") == 0);
    display.on_modal_loop({});
}

TEST_CASE("win32.password_input_method", "[display]") {
    const auto display = test_display();
    bool focused = false;
    auto window = aqr::native_window::create(display, {.title = "Password input method", .on_focus = [&](bool value) { focused = value; }});
    REQUIRE(window.has_value());
    REQUIRE(display.dispatch().has_value());
    HWND handle = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    SetForegroundWindow(handle);
    SetFocus(handle);
    dispatch_for(display, std::chrono::milliseconds(50));

    if (!focused) {
        SKIP("The window did not receive keyboard focus");
    }

    window->set_text_input(aqr::text_input_state{});
    HIMC normal = ImmGetContext(handle);

    if (!normal) {
        SKIP("No IMM32 context is available");
    }

    ImmReleaseContext(handle, normal);
    window->set_text_input(aqr::text_input_state{.password = true});
    HIMC password = ImmGetContext(handle);
    CHECK(password == nullptr);

    if (password) {
        ImmReleaseContext(handle, password);
    }

    window->set_text_input(aqr::text_input_state{});
    HIMC restored = ImmGetContext(handle);
    CHECK(restored != nullptr);

    if (restored) {
        ImmReleaseContext(handle, restored);
    }
}

TEST_CASE("win32.layer_surface", "[display]") {
    const auto display = test_display();
    auto created = aqr::native_layer_surface::create(
        display,
        {
            .layer_namespace = "panel",
            .settings = {.anchors = {.top = true, .left = true, .right = true}, .auto_exclusive_zone = true},
            .size = {0, 30},
        }
    );
    REQUIRE(created.has_value());
    auto& surface = *created;
    CHECK(display.dispatch().has_value());
    CHECK(surface.configured());
    const auto hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(surface.handles()).window);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    REQUIRE(GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor));
    RECT bounds{};
    REQUIRE(GetWindowRect(hwnd, &bounds));
    CHECK(bounds.right - bounds.left == monitor.rcMonitor.right - monitor.rcMonitor.left);
    CHECK(bounds.bottom - bounds.top == std::lround(30 * surface.scale()));
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    CHECK((style & WS_EX_TOOLWINDOW) != 0);
    CHECK((style & WS_EX_TOPMOST) != 0);
    CHECK((style & WS_EX_NOACTIVATE) != 0);

    surface.set_settings({.layer = aqr::shell_layer::bottom, .anchors = {.bottom = true, .right = true}, .margins = {.bottom = 10, .right = 20}, .click_through = true});
    surface.request_size({100, 50});
    dispatch_for(display, std::chrono::milliseconds(50));
    REQUIRE(GetWindowRect(hwnd, &bounds));
    CHECK(bounds.right == monitor.rcWork.right - std::lround(20 * surface.scale()));
    CHECK(bounds.bottom == monitor.rcWork.bottom - std::lround(10 * surface.scale()));
    CHECK(surface.size().width == 100);
    CHECK(surface.size().height == 50);
    const LONG_PTR moved = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    CHECK((moved & WS_EX_TOPMOST) == 0);
    CHECK((moved & WS_EX_TRANSPARENT) != 0);
}
