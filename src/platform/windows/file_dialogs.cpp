module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

HWND window_of(const native_window_token& token) {
    const auto handles = token.handles();
    const auto* win32 = handles ? std::get_if<win32_handles>(&*handles) : nullptr;
    return win32 ? static_cast<HWND>(win32->window) : nullptr;
}

template <class Interface>
class com_ptr {
public:
    com_ptr() = default;
    com_ptr(const com_ptr&) = delete;
    com_ptr& operator=(const com_ptr&) = delete;

    ~com_ptr() {
        if (pointer_) {
            pointer_->Release();
        }
    }

    Interface* operator->() const { return pointer_; }
    Interface* get() const { return pointer_; }
    Interface** put() { return &pointer_; }
    void** put_void() { return reinterpret_cast<void**>(&pointer_); }
    explicit operator bool() const { return pointer_ != nullptr; }

private:
    Interface* pointer_ = nullptr;
};

class com_scope {
public:
    com_scope() : initialized_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {}
    ~com_scope() {
        if (initialized_) {
            CoUninitialize();
        }
    }
    com_scope(const com_scope&) = delete;
    com_scope& operator=(const com_scope&) = delete;

    bool initialized() const { return initialized_; }

private:
    bool initialized_;
};

std::optional<std::filesystem::path> path_of(IShellItem* item) {
    PWSTR name = nullptr;

    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
        return std::nullopt;
    }

    std::filesystem::path path(name);
    CoTaskMemFree(name);
    return path;
}

struct dialog_state {
    std::atomic<bool> cancelled = false;
    std::atomic<HWND> window = nullptr;
};

class dialog_events final : public IFileDialogEvents {
public:
    explicit dialog_events(std::shared_ptr<dialog_state> state) : state_(std::move(state)) {}
    dialog_events(const dialog_events&) = delete;
    dialog_events& operator=(const dialog_events&) = delete;
    virtual ~dialog_events() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IFileDialogEvents)) {
            *object = static_cast<IFileDialogEvents*>(this);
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

    HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog*, IShellItem*) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog* dialog) override {
        com_ptr<IOleWindow> window;
        HWND found = nullptr;

        if (SUCCEEDED(dialog->QueryInterface(__uuidof(IOleWindow), window.put_void())) && SUCCEEDED(window->GetWindow(&found))) {
            state_->window = found;

            if (state_->cancelled) {
                PostMessageW(found, WM_CLOSE, 0, 0);
            }
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog*, IShellItem*, FDE_SHAREVIOLATION_RESPONSE*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog*, IShellItem*, FDE_OVERWRITE_RESPONSE*) override { return S_OK; }

private:
    std::atomic<ULONG> references_ = 1;
    std::shared_ptr<dialog_state> state_;
};

class win32_dialog_request final : public file_dialog_request {
public:
    explicit win32_dialog_request(std::shared_ptr<dialog_state> state) : state_(std::move(state)) {}
    win32_dialog_request(const win32_dialog_request&) = delete;
    win32_dialog_request& operator=(const win32_dialog_request&) = delete;

    ~win32_dialog_request() override {
        state_->cancelled = true;

        if (HWND window = state_->window) {
            PostMessageW(window, WM_CLOSE, 0, 0);
        }
    }

private:
    std::shared_ptr<dialog_state> state_;
};

std::vector<std::wstring> shell_patterns(const file_filter& filter) {
    std::vector<std::wstring> patterns;

    for (const auto& pattern : filter.patterns) {
        patterns.push_back(widen(pattern));
    }

    const auto add_extension = [&](std::wstring_view extension) {
        if (extension.starts_with(L'.') && extension.find_first_of(L"*?;\\/") == std::wstring_view::npos) {
            const std::wstring pattern = L"*" + std::wstring(extension);

            if (std::ranges::none_of(patterns, [&](const auto& existing) { return _wcsicmp(existing.c_str(), pattern.c_str()) == 0; })) {
                patterns.push_back(pattern);
            }
        }
    };

    for (const auto& mime : filter.mime_types) {
        const std::wstring type = widen(mime);
        constexpr std::wstring_view root = L"MIME\\Database\\Content Type";
        std::array<wchar_t, 256> extension{};
        DWORD size = sizeof extension;
        const std::wstring key = std::wstring(root) + L'\\' + type;

        if (RegGetValueW(HKEY_CLASSES_ROOT, key.c_str(), L"Extension", RRF_RT_REG_SZ, nullptr, extension.data(), &size) == ERROR_SUCCESS) {
            add_extension(extension.data());
        }

        if (!type.ends_with(L"/*")) {
            continue;
        }

        HKEY raw = nullptr;

        if (RegOpenKeyExW(HKEY_CLASSES_ROOT, root.data(), 0, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, &raw) != ERROR_SUCCESS) {
            continue;
        }

        const auto close = [](HKEY key) { RegCloseKey(key); };
        const std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(close)> registry(raw, close);
        const std::wstring_view prefix(type.data(), type.size() - 1);

        for (DWORD index = 0;; ++index) {
            std::array<wchar_t, 256> name{};
            DWORD length = static_cast<DWORD>(name.size());
            const LONG status = RegEnumKeyExW(raw, index, name.data(), &length, nullptr, nullptr, nullptr, nullptr);

            if (status != ERROR_SUCCESS && status != ERROR_MORE_DATA) {
                break;
            }

            if (status == ERROR_SUCCESS && std::wstring_view(name.data(), length).starts_with(prefix)) {
                size = sizeof extension;

                if (RegGetValueW(raw, name.data(), L"Extension", RRF_RT_REG_SZ, nullptr, extension.data(), &size) == ERROR_SUCCESS) {
                    add_extension(extension.data());
                }
            }
        }
    }

    return patterns;
}

std::wstring default_extension(const std::vector<file_filter>& filters) {
    for (const auto& filter : filters) {
        for (const auto& pattern : shell_patterns(filter)) {
            if (pattern.starts_with(L"*.") && pattern.find_first_of(L"*?[", 2) == std::wstring::npos) {
                return pattern.substr(2);
            }
        }
    }

    return {};
}

file_dialog_result show_dialog(HWND parent, const file_dialog_options& options, const std::shared_ptr<dialog_state>& state) {
    const com_scope com;

    if (!com.initialized()) {
        return std::unexpected(file_dialog_error::unavailable);
    }

    const bool saving = options.kind == file_dialog_kind::save_file;
    com_ptr<IFileDialog> dialog;

    if (FAILED(CoCreateInstance(
            saving ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileDialog), dialog.put_void()
        ))) {
        return std::unexpected(file_dialog_error::unavailable);
    }

    FILEOPENDIALOGOPTIONS flags = 0;
    dialog->GetOptions(&flags);
    flags |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;

    if (options.kind == file_dialog_kind::open_folder) {
        flags |= FOS_PICKFOLDERS;
    }

    if (options.multiple) {
        flags |= FOS_ALLOWMULTISELECT;
    }

    dialog->SetOptions(flags);

    if (!options.title.empty()) {
        dialog->SetTitle(widen(options.title).c_str());
    }

    if (!options.accept_label.empty()) {
        dialog->SetOkButtonLabel(widen(options.accept_label).c_str());
    }

    std::vector<std::wstring> names;
    std::vector<std::wstring> specs;
    std::vector<std::size_t> shown_filters;

    for (std::size_t index = 0; index < options.filters.size(); ++index) {
        const auto& filter = options.filters[index];

        const auto patterns = shell_patterns(filter);

        if (patterns.empty()) {
            continue;
        }

        std::wstring spec;

        for (const auto& pattern : patterns) {
            spec += spec.empty() ? pattern : L";" + pattern;
        }

        names.push_back(widen(filter.name));
        specs.push_back(std::move(spec));
        shown_filters.push_back(index);
    }

    if (!shown_filters.empty()) {
        std::vector<COMDLG_FILTERSPEC> types;

        for (std::size_t index = 0; index < names.size(); ++index) {
            types.push_back({names[index].c_str(), specs[index].c_str()});
        }

        dialog->SetFileTypes(static_cast<UINT>(types.size()), types.data());
        dialog->SetFileTypeIndex(1);
    }

    if (saving) {
        if (const auto extension = default_extension(options.filters); !extension.empty()) {
            dialog->SetDefaultExtension(extension.c_str());
        }
    }

    std::filesystem::path folder = options.folder;
    std::wstring name = widen(options.name);

    if (!options.file.empty()) {
        folder = options.file.parent_path();
        name = options.file.filename().wstring();
    }

    if (!folder.empty()) {
        com_ptr<IShellItem> item;

        if (SUCCEEDED(SHCreateItemFromParsingName(folder.wstring().c_str(), nullptr, __uuidof(IShellItem), item.put_void()))) {
            dialog->SetFolder(item.get());
        }
    }

    if (!name.empty()) {
        dialog->SetFileName(name.c_str());
    }

    com_ptr<IFileDialogCustomize> customize;

    if (!options.choices.empty()) {
        dialog->QueryInterface(__uuidof(IFileDialogCustomize), customize.put_void());
    }

    if (customize) {
        for (DWORD index = 0; index < options.choices.size(); ++index) {
            const auto& choice = options.choices[index];
            const DWORD id = (index + 1) * 1000;

            if (choice.options.empty()) {
                customize->AddCheckButton(id, widen(choice.label).c_str(), choice.selected == "true");
                continue;
            }

            customize->StartVisualGroup(id + 999, widen(choice.label).c_str());
            customize->AddComboBox(id);
            customize->EndVisualGroup();

            for (DWORD item = 0; item < choice.options.size(); ++item) {
                customize->AddControlItem(id, id + 1 + item, widen(choice.options[item].label).c_str());

                if (choice.options[item].id == choice.selected) {
                    customize->SetSelectedControlItem(id, id + 1 + item);
                }
            }
        }
    }

    auto* events = new dialog_events(state);
    DWORD cookie = 0;
    dialog->Advise(events, &cookie);
    events->Release();

    HRESULT shown = state->cancelled ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : dialog->Show(options.modal ? parent : nullptr);
    dialog->Unadvise(cookie);
    state->window = nullptr;

    file_dialog_result result{std::vector<std::filesystem::path>{}};

    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        return result;
    }

    if (FAILED(shown)) {
        return std::unexpected(file_dialog_error::failed);
    }

    if (options.multiple && !saving) {
        com_ptr<IFileOpenDialog> opening;
        com_ptr<IShellItemArray> items;
        DWORD count = 0;

        if (SUCCEEDED(dialog->QueryInterface(__uuidof(IFileOpenDialog), opening.put_void())) && SUCCEEDED(opening->GetResults(items.put())) &&
            SUCCEEDED(items->GetCount(&count))) {
            for (DWORD index = 0; index < count; ++index) {
                com_ptr<IShellItem> item;

                if (SUCCEEDED(items->GetItemAt(index, item.put()))) {
                    if (auto path = path_of(item.get())) {
                        result->push_back(std::move(*path));
                    }
                }
            }
        }
    } else {
        com_ptr<IShellItem> item;

        if (SUCCEEDED(dialog->GetResult(item.put()))) {
            if (auto path = path_of(item.get())) {
                result->push_back(std::move(*path));
            }
        }
    }

    if (result->empty()) {
        return std::unexpected(file_dialog_error::failed);
    }

    UINT type = 0;

    if (SUCCEEDED(dialog->GetFileTypeIndex(&type)) && type >= 1 && type <= shown_filters.size()) {
        result.filter = shown_filters[type - 1];
    }

    for (DWORD index = 0; index < options.choices.size(); ++index) {
        const auto& choice = options.choices[index];
        std::string value = choice.selected;
        const DWORD id = (index + 1) * 1000;

        if (customize && choice.options.empty()) {
            BOOL checked = FALSE;

            if (SUCCEEDED(customize->GetCheckButtonState(id, &checked))) {
                value = checked ? "true" : "false";
            }
        } else if (customize) {
            DWORD item = 0;

            if (SUCCEEDED(customize->GetSelectedControlItem(id, &item)) && item > id && item - id - 1 < choice.options.size()) {
                value = choice.options[item - id - 1].id;
            }
        }

        result.choices.push_back(std::move(value));
    }

    return result;
}

open_result shell_open(HWND parent, const std::wstring& target) {
    const com_scope com;
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = parent;
    info.lpVerb = L"open";
    info.lpFile = target.c_str();
    info.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&info)) {
        return std::unexpected(open_error::failed);
    }

    return {};
}

open_result select_in_folder(const std::filesystem::path& path) {
    const com_scope com;
    PIDLIST_ABSOLUTE item = nullptr;

    if (FAILED(SHParseDisplayName(path.wstring().c_str(), nullptr, &item, 0, nullptr))) {
        return std::unexpected(open_error::failed);
    }

    const HRESULT shown = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);

    if (FAILED(shown)) {
        return std::unexpected(open_error::failed);
    }

    return {};
}

struct screen_picker {
    HDC snapshot = nullptr;
    RECT area{};
    bool finished = false;
    pick_color_result result{std::optional<color>()};

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
        }

        auto* picker = reinterpret_cast<screen_picker*>(GetWindowLongPtrW(window, GWLP_USERDATA));

        if (!picker) {
            return DefWindowProcW(window, message, wparam, lparam);
        }

        switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            const RECT& update = paint.rcPaint;
            BitBlt(dc, update.left, update.top, update.right - update.left, update.bottom - update.top, picker->snapshot, update.left, update.top, SRCCOPY);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_LBUTTONUP: {
            POINT position{};
            GetCursorPos(&position);
            const COLORREF pixel = GetPixel(picker->snapshot, position.x - picker->area.left, position.y - picker->area.top);

            if (pixel != CLR_INVALID && MonitorFromPoint(position, MONITOR_DEFAULTTONULL)) {
                const auto hex = static_cast<unsigned int>(GetRValue(pixel)) << 16 | static_cast<unsigned int>(GetGValue(pixel)) << 8 | GetBValue(pixel);
                picker->result = std::optional(rgb(hex));
            } else {
                picker->result = std::unexpected(pick_color_error::failed);
            }

            picker->finished = true;
            return 0;
        }
        case WM_KEYDOWN:
            if (wparam == VK_ESCAPE) {
                picker->finished = true;
                return 0;
            }

            break;
        case WM_RBUTTONUP:
        case WM_CLOSE:
        case WM_DISPLAYCHANGE:
        case WM_CAPTURECHANGED:
            picker->finished = true;
            return 0;
        default:
            break;
        }

        return DefWindowProcW(window, message, wparam, lparam);
    }
};

pick_color_result pick_screen_color(HWND parent, const std::wstring& title, std::stop_token stop) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HDC screen = GetDC(nullptr);

    if (!screen) {
        return std::unexpected(pick_color_error::unavailable);
    }

    HDC snapshot = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    const HGDIOBJ previous = snapshot && bitmap ? SelectObject(snapshot, bitmap) : nullptr;
    const bool captured = previous && BitBlt(snapshot, 0, 0, width, height, screen, left, top, SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screen);
    const auto release = [&] {
        if (previous) {
            SelectObject(snapshot, previous);
        }

        if (bitmap) {
            DeleteObject(bitmap);
        }

        if (snapshot) {
            DeleteDC(snapshot);
        }
    };

    if (!captured) {
        release();
        return std::unexpected(pick_color_error::failed);
    }

    constexpr wchar_t class_name[] = L"AquariTKScreenPicker";
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = screen_picker::procedure;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    window_class.lpszClassName = class_name;
    const ATOM registered = RegisterClassW(&window_class);

    if (!registered && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        release();
        return std::unexpected(pick_color_error::failed);
    }

    screen_picker picker{.snapshot = snapshot, .area = {left, top, left + width, top + height}};
    const HWND overlay = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        class_name,
        title.c_str(),
        WS_POPUP,
        left,
        top,
        width,
        height,
        parent,
        nullptr,
        instance,
        &picker
    );

    if (!overlay) {
        release();
        return std::unexpected(pick_color_error::failed);
    }

    ShowWindow(overlay, SW_SHOW);
    SetForegroundWindow(overlay);
    SetCapture(overlay);

    while (!picker.finished && !stop.stop_requested() && GetForegroundWindow() == overlay) {
        MsgWaitForMultipleObjectsEx(0, nullptr, 50, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG message{};

        while (!picker.finished && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    ReleaseCapture();
    DestroyWindow(overlay);
    release();
    return std::move(picker.result);
}

// Windows dialogs and shell calls block their thread.
class win32_file_dialogs final : public file_dialog_backend {
public:
    win32_file_dialogs() = default;
    win32_file_dialogs(const win32_file_dialogs&) = delete;
    win32_file_dialogs& operator=(const win32_file_dialogs&) = delete;

    ~win32_file_dialogs() override {
        {
            const std::lock_guard lock(shared_->mutex);
            shared_->closing = true;
        }

        for (const auto& state : open_) {
            if (const auto shown = state.lock()) {
                shown->cancelled = true;

                if (HWND window = shown->window) {
                    PostMessageW(window, WM_CLOSE, 0, 0);
                }
            }
        }

        workers_.clear();
        CloseHandle(shared_->done);
    }

    std::expected<void, std::string> start() {
        shared_->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);

        if (!shared_->done) {
            return std::unexpected("Can't create an event: " + std::system_category().message(static_cast<int>(GetLastError())));
        }

        return {};
    }

    std::optional<wait_source> source() const override { return win32_wait_source{.handle = shared_->done}; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        const std::lock_guard lock(shared_->mutex);
        return shared_->finished.empty() ? std::nullopt : std::optional(std::chrono::steady_clock::now());
    }

    void dispatch() override {
        std::deque<std::function<void()>> finished;

        {
            const std::lock_guard lock(shared_->mutex);
            finished = std::exchange(shared_->finished, {});
            ResetEvent(shared_->done);
        }

        std::erase_if(workers_, [](const worker& running) { return running.done->load(); });
        std::erase_if(open_, [](const auto& state) { return state.expired(); });

        while (!finished.empty()) {
            auto callback = std::move(finished.front());
            finished.pop_front();

            invoke_callback(callback);
        }
    }

    std::unique_ptr<file_dialog_request> show(
        native_window_token parent, file_dialog_options options, std::function<void(file_dialog_result)> on_result
    ) override {
        auto state = std::make_shared<dialog_state>();
        open_.push_back(state);
        run(
            [window = window_of(parent), options = std::move(options), state] { return show_dialog(window, options, state); },
            [state, on_result = std::move(on_result)](file_dialog_result result) {
                if (!state->cancelled) {
                    on_result(std::move(result));
                }
            }
        );
        return std::make_unique<win32_dialog_request>(std::move(state));
    }

    void query_color_picking(std::function<void(bool)> on_result) override { on_result(true); }

    void pick_color(native_window_token parent, pick_color_options options, std::function<void(pick_color_result)> on_result) override {
        run([window = window_of(parent), title = widen(options.title)](std::stop_token stop) { return pick_screen_color(window, title, stop); }, std::move(on_result));
    }

    void open_uri(native_window_token parent, const std::string& uri, std::function<void(open_result)> on_result) override {
        run([window = window_of(parent), target = widen(uri)] { return shell_open(window, target); }, std::move(on_result));
    }

    void open_path(native_window_token parent, const std::filesystem::path& path, std::function<void(open_result)> on_result) override {
        if (missing(path, on_result)) {
            return;
        }

        run([window = window_of(parent), target = path.wstring()] { return shell_open(window, target); }, std::move(on_result));
    }

    void show_in_folder(native_window_token, const std::filesystem::path& path, std::function<void(open_result)> on_result) override {
        if (missing(path, on_result)) {
            return;
        }

        run([path] { return select_in_folder(path); }, std::move(on_result));
    }

private:
    struct shared_state {
        std::mutex mutex;
        HANDLE done = nullptr;
        std::deque<std::function<void()>> finished;
        bool closing = false;
    };

    struct worker {
        std::shared_ptr<std::atomic<bool>> done;
        std::jthread thread;
    };

    bool missing(const std::filesystem::path& path, std::function<void(open_result)>& on_result) {
        std::error_code error;

        if (std::filesystem::exists(path, error)) {
            return false;
        }

        const std::lock_guard lock(shared_->mutex);
        shared_->finished.push_back([on_result = std::move(on_result)] { on_result(std::unexpected(open_error::failed)); });
        SetEvent(shared_->done);
        return true;
    }

    template <class Work, class Callback>
    void run(Work work, Callback on_result) {
        auto done = std::make_shared<std::atomic<bool>>(false);
        workers_.push_back({
            .done = done,
            .thread = std::jthread([shared = shared_, done, work = std::move(work), on_result = std::move(on_result)]([[maybe_unused]] std::stop_token stop) mutable {
                auto result = [&] {
                    if constexpr (std::invocable<Work, std::stop_token>) {
                        return work(stop);
                    } else {
                        return work();
                    }
                }();
                const std::lock_guard lock(shared->mutex);

                if (!shared->closing) {
                    shared->finished.push_back([on_result = std::move(on_result), result = std::move(result)]() mutable { on_result(std::move(result)); });
                    SetEvent(shared->done);
                }

                *done = true;
            }),
        });
    }

    std::shared_ptr<shared_state> shared_ = std::make_shared<shared_state>();
    std::vector<std::weak_ptr<dialog_state>> open_;
    std::vector<worker> workers_;
};

}

std::expected<std::unique_ptr<file_dialog_backend>, std::string> connect_file_dialogs() {
    auto dialogs = std::make_unique<win32_file_dialogs>();

    if (auto started = dialogs->start(); !started) {
        return std::unexpected(std::move(started).error());
    }

    return dialogs;
}

}
