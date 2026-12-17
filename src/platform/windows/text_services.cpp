module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <inputscope.h>
#include <msctf.h>
#include <olectl.h>
#include <textstor.h>
#include <wrl/client.h>

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

using Microsoft::WRL::ComPtr;

std::wstring wide_text(std::string_view text) {
    if (text.empty() || text.size() > INT_MAX) {
        return {};
    }

    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(count), L'\0');

    if (count) {
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), count);
    }

    return result;
}

std::optional<int> utf8_size(std::wstring_view text) noexcept {
    if (text.empty()) {
        return 0;
    }

    if (text.size() > INT_MAX) {
        return std::nullopt;
    }

    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    return count ? std::optional(count) : std::nullopt;
}

void set_scope(HWND window, InputScope scope) {
    const auto module = GetModuleHandleW(L"msctf.dll");
    const auto set = module ? reinterpret_cast<decltype(&SetInputScope)>(GetProcAddress(module, "SetInputScope")) : nullptr;

    if (set) {
        set(window, scope);
    }
}

bool boundary(std::wstring_view value, std::size_t position) {
    return position <= value.size() && (position == value.size() || !IS_LOW_SURROGATE(value[position]));
}

class text_buffer {
public:
    std::wstring_view view() const noexcept { return {data_ ? data_.get() : L"", size_}; }

    bool assign(std::wstring_view text) noexcept { return replace(0, size_, text); }

    bool replace(std::size_t first, std::size_t last, std::wstring_view text) noexcept {
        const auto size = first + text.size() + (size_ - last);

        if (size == 0) {
            clear();
            return true;
        }

        if (size > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(wchar_t)) {
            return false;
        }

        std::unique_ptr<wchar_t[]> next(new (std::nothrow) wchar_t[size]);

        if (!next) {
            return false;
        }

        const auto current = view();
        std::copy_n(current.data(), first, next.get());

        if (!text.empty()) {
            std::copy_n(text.data(), text.size(), next.get() + first);
        }

        std::copy_n(current.data() + last, size_ - last, next.get() + first + text.size());
        data_ = std::move(next);
        size_ = size;
        return true;
    }

    void clear() noexcept {
        data_.reset();
        size_ = 0;
    }

private:
    std::unique_ptr<wchar_t[]> data_;
    std::size_t size_ = 0;
};

struct pending_text_input {
    text_input_event event;
    std::unique_ptr<char[]> text;
    std::size_t size = 0;
    std::unique_ptr<pending_text_input> next;
};

class text_store final : public ITextStoreACP, public ITfContextOwnerCompositionSink {
public:
    HWND window = nullptr;
    HWND target = nullptr;
    RECT caret{};
    bool password = false;
    std::size_t context_offset = 0;
    std::size_t resets = 0;
    std::function<void(text_input_event)> send;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        *object = nullptr;

        if (id == __uuidof(IUnknown) || id == __uuidof(ITextStoreACP)) {
            *object = static_cast<ITextStoreACP*>(this);
        } else if (id == __uuidof(ITfContextOwnerCompositionSink)) {
            *object = static_cast<ITfContextOwnerCompositionSink*>(this);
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

    bool set_document(const text_input_state& state, RECT at) {
        const bool moved = !EqualRect(&caret, &at);
        const auto listener = sink_;

        if (!composition_ && !lock_) {
            const auto next = password ? std::wstring() : wide_text(state.surrounding_text);
            const auto cursor = password ? 0L : static_cast<LONG>(wide_text(std::string_view(state.surrounding_text).substr(0, state.cursor_in_context())).size());
            const auto anchor = password ? 0L : static_cast<LONG>(wide_text(std::string_view(state.surrounding_text).substr(0, state.anchor_in_context())).size());
            const TS_SELECTION_ACP selection{std::min(cursor, anchor), std::max(cursor, anchor), {cursor < anchor ? TS_AE_START : TS_AE_END, FALSE}};
            const bool changed = text_.view() != next;
            const bool selected = selection_.acpStart != selection.acpStart || selection_.acpEnd != selection.acpEnd || selection_.style.ase != selection.style.ase;
            const TS_TEXTCHANGE change{0, end(), static_cast<LONG>(next.size())};
            if (changed || base_.view() != next) {
                text_buffer base, text;

                if (!base.assign(next) || !text.assign(next)) {
                    return false;
                }

                base_ = std::move(base);
                text_ = std::move(text);
            }

            caret = at;
            selection_ = selection;
            context_offset = password ? 0 : state.context_offset;

            if (listener && changed && (sink_mask_ & TS_AS_TEXT_CHANGE) != 0) {
                listener->OnTextChange(0, &change);
            }

            if (listener && selected && (sink_mask_ & TS_AS_SEL_CHANGE) != 0) {
                listener->OnSelectionChange();
            }
        } else {
            caret = at;
        }

        if (listener && moved && (sink_mask_ & TS_AS_LAYOUT_CHANGE) != 0) {
            listener->OnLayoutChange(TS_LC_CHANGE, 1);
        }

        return true;
    }

    ~text_store() {
        while (pending_) {
            auto current = std::move(pending_);
            pending_ = std::move(current->next);
        }
    }

    void dispatch() {
        auto pending = std::move(pending_);
        last_ = nullptr;

        while (pending) {
            auto next = std::move(pending);
            pending = std::move(next->next);

            if (!send) {
                continue;
            }

            const std::string_view text(next->text ? next->text.get() : "", next->size);

            if (next->event.edit) {
                next->event.edit->text = text;
            } else if (next->event.preedit_cursor) {
                next->event.preedit = text;
            } else {
                next->event.commit = text;
            }

            invoke_callback(send, std::move(next->event));
        }
    }

    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID id, IUnknown* unknown, DWORD mask) override {
        if (id != __uuidof(ITextStoreACPSink) || !unknown) {
            return E_INVALIDARG;
        }

        ComPtr<ITextStoreACPSink> next;
        const HRESULT result = unknown->QueryInterface(IID_PPV_ARGS(&next));

        if (FAILED(result)) {
            return result;
        }

        if (sink_ && sink_.Get() != next.Get()) {
            return CONNECT_E_ADVISELIMIT;
        }

        sink_ = std::move(next);
        sink_mask_ = mask;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE UnadviseSink(IUnknown* unknown) override {
        ComPtr<ITextStoreACPSink> candidate;

        if (!unknown || FAILED(unknown->QueryInterface(IID_PPV_ARGS(&candidate))) || candidate.Get() != sink_.Get()) {
            return CONNECT_E_NOCONNECTION;
        }

        sink_.Reset();
        sink_mask_ = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE RequestLock(DWORD flags, HRESULT* result) override {
        if (!result || !sink_) {
            return E_UNEXPECTED;
        }

        if (lock_) {
            if ((flags & TS_LF_SYNC) != 0) {
                *result = TS_E_SYNCHRONOUS;
            } else {
                pending_lock_ = flags;
                *result = TS_S_ASYNC;
            }

            return S_OK;
        }

        const auto listener = sink_;
        lock_ = flags;
        *result = listener->OnLockGranted(flags);
        lock_ = 0;

        while (pending_lock_) {
            lock_ = std::exchange(pending_lock_, 0);
            listener->OnLockGranted(lock_);
            lock_ = 0;
        }

        return publish();
    }

    HRESULT STDMETHODCALLTYPE GetStatus(TS_STATUS* status) override {
        if (!status) {
            return E_POINTER;
        }

        *status = {.dwDynamicFlags = 0, .dwStaticFlags = TS_SS_NOHIDDENTEXT};
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryInsert(LONG first, LONG last, ULONG size, LONG* start, LONG* finish) override {
        if (!start || !finish || !valid_range(first, last) || size > static_cast<ULONG>(LONG_MAX - first)) {
            return E_INVALIDARG;
        }

        *start = first;
        *finish = first + static_cast<LONG>(size);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSelection(ULONG index, ULONG count, TS_SELECTION_ACP* selection, ULONG* fetched) override {
        if (!read_lock()) {
            return TS_E_NOLOCK;
        }

        if (!fetched || (count && !selection)) {
            return E_POINTER;
        }

        *fetched = 0;

        if (count && (index == 0 || index == TS_DEFAULT_SELECTION)) {
            *selection = selection_;
            *fetched = 1;
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSelection(ULONG count, const TS_SELECTION_ACP* selection) override {
        if (!write_lock()) {
            return TS_E_NOLOCK;
        }

        if (count != 1 || !selection || !valid_range(selection->acpStart, selection->acpEnd)) {
            return E_INVALIDARG;
        }

        selection_ = *selection;
        changed_ = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetText(LONG first, LONG last, WCHAR* plain, ULONG limit, ULONG* copied, TS_RUNINFO* runs, ULONG run_limit, ULONG* run_count, LONG* next) override {
        if (!read_lock()) {
            return TS_E_NOLOCK;
        }

        if (last == -1) {
            last = end();
        }

        if (!copied || !run_count || !next || (limit && !plain) || (run_limit && !runs) || first < 0 || last < first || last > end()) {
            return E_INVALIDARG;
        }

        const ULONG length = static_cast<ULONG>(last - first);
        *copied = std::min(limit, length);
        *run_count = 0;

        if (*copied) {
            std::copy_n(text_.view().data() + first, *copied, plain);
        }

        const ULONG covered = limit ? *copied : length;

        if (run_limit && covered) {
            runs[0] = {.uCount = covered, .type = TS_RT_PLAIN};
            *run_count = 1;
        }

        *next = first + static_cast<LONG>(limit || run_limit ? covered : 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetText(DWORD, LONG first, LONG last, const WCHAR* text, ULONG count, TS_TEXTCHANGE* change) override {
        if (!write_lock()) {
            return TS_E_NOLOCK;
        }

        if (!valid_range(first, last) || (count && !text) || count > static_cast<ULONG>(LONG_MAX - end() + (last - first))) {
            return E_INVALIDARG;
        }

        if (!text_.replace(static_cast<std::size_t>(first), static_cast<std::size_t>(last), count ? std::wstring_view(text, count) : std::wstring_view())) {
            return E_OUTOFMEMORY;
        }

        const LONG finish = first + static_cast<LONG>(count);
        selection_ = {finish, finish, {TS_AE_END, FALSE}};
        changed_ = true;

        if (change) {
            *change = {first, last, finish};
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE InsertTextAtSelection(DWORD flags, const WCHAR* text, ULONG count, LONG* first, LONG* last, TS_TEXTCHANGE* change) override {
        if ((flags & TS_IAS_QUERYONLY) != 0) {
            if (!read_lock()) {
                return TS_E_NOLOCK;
            }

            return QueryInsert(selection_.acpStart, selection_.acpEnd, count, first, last);
        }

        const LONG start = selection_.acpStart;
        const HRESULT replaced = SetText(0, start, selection_.acpEnd, text, count, change);

        if (SUCCEEDED(replaced)) {
            if (first) {
                *first = start;
            }

            if (last) {
                *last = selection_.acpEnd;
            }
        }

        return replaced;
    }

    HRESULT STDMETHODCALLTYPE GetFormattedText(LONG, LONG, IDataObject**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetEmbedded(LONG, REFGUID, REFIID, IUnknown**) override { return TS_E_NOOBJECT; }
    HRESULT STDMETHODCALLTYPE QueryInsertEmbedded(const GUID*, const FORMATETC*, BOOL* allowed) override {
        if (!allowed) {
            return E_POINTER;
        }

        *allowed = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE InsertEmbedded(DWORD, LONG, LONG, IDataObject*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE InsertEmbeddedAtSelection(DWORD, IDataObject*, LONG*, LONG*, TS_TEXTCHANGE*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RequestSupportedAttrs(DWORD, ULONG, const TS_ATTRID*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE RequestAttrsAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE RequestAttrsTransitioningAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE FindNextAttrTransition(LONG, LONG halt, ULONG, const TS_ATTRID*, DWORD, LONG* next, BOOL* found, LONG* offset) override {
        if (!next || !found || !offset) {
            return E_POINTER;
        }

        *next = halt;
        *found = FALSE;
        *offset = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE RetrieveRequestedAttrs(ULONG, TS_ATTRVAL*, ULONG* fetched) override {
        if (!fetched) {
            return E_POINTER;
        }

        *fetched = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetEndACP(LONG* index) override {
        if (!read_lock()) {
            return TS_E_NOLOCK;
        }

        if (!index) {
            return E_POINTER;
        }

        *index = end();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetActiveView(TsViewCookie* view) override {
        if (!view) {
            return E_POINTER;
        }

        *view = 1;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetACPFromPoint(TsViewCookie, const POINT*, DWORD, LONG*) override { return TS_E_INVALIDPOINT; }

    HRESULT STDMETHODCALLTYPE GetTextExt(TsViewCookie view, LONG first, LONG last, RECT* result, BOOL* clipped) override {
        if (!read_lock()) {
            return TS_E_NOLOCK;
        }

        if (view != 1 || !result || !clipped || first < 0 || last < first || last > end()) {
            return E_INVALIDARG;
        }

        *result = caret;
        *clipped = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetScreenExt(TsViewCookie view, RECT* result) override {
        return view == 1 && result && GetWindowRect(window, result) ? S_OK : E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetWnd(TsViewCookie view, HWND* result) override {
        if (view != 1 || !result) {
            return E_INVALIDARG;
        }

        *result = window;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnStartComposition(ITfCompositionView* composition, BOOL* accepted) override {
        if (!accepted) {
            return E_POINTER;
        }

        *accepted = composition_ ? FALSE : TRUE;

        if (*accepted) {
            composition_ = composition;
            changed_ = true;
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnUpdateComposition(ITfCompositionView*, ITfRange*) override {
        changed_ = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnEndComposition(ITfCompositionView*) override {
        composition_.Reset();
        changed_ = true;

        return lock_ ? S_OK : publish();
    }

private:
    LONG end() const { return static_cast<LONG>(text_.view().size()); }
    bool read_lock() const { return (lock_ & TS_LF_READ) == TS_LF_READ; }
    bool write_lock() const { return (lock_ & TS_LF_READWRITE) == TS_LF_READWRITE; }

    bool valid_range(LONG first, LONG last) const {
        const auto text = text_.view();
        return first >= 0 && last >= first && boundary(text, static_cast<std::size_t>(first)) && boundary(text, static_cast<std::size_t>(last));
    }

    HRESULT publish() noexcept {
        if (!changed_ || !send) {
            changed_ = false;
            return S_OK;
        }

        const auto base = base_.view();
        const auto text = text_.view();
        std::size_t start = 0;
        const auto shared = std::min(base.size(), text.size());

        while (start < shared && base[start] == text[start]) {
            ++start;
        }

        while (!boundary(base, start) || !boundary(text, start)) {
            --start;
        }

        std::size_t old_end = base.size();
        std::size_t new_end = text.size();

        while (old_end > start && new_end > start && base[old_end - 1] == text[new_end - 1]) {
            --old_end;
            --new_end;
        }

        while (!boundary(base, old_end) || !boundary(text, new_end)) {
            ++old_end;
            ++new_end;
        }

        const auto replacement = text.substr(start, new_end - start);
        const auto size = utf8_size(replacement);
        std::unique_ptr<pending_text_input> next(new (std::nothrow) pending_text_input);

        if (!size || !next) {
            return E_FAIL;
        }

        if (*size) {
            next->text.reset(new (std::nothrow) char[*size]);

            if (!next->text || !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, replacement.data(), static_cast<int>(replacement.size()), next->text.get(), *size, nullptr, nullptr)) {
                return E_FAIL;
            }
        }

        next->size = static_cast<std::size_t>(*size);

        if (composition_) {
            const auto cursor = std::clamp(static_cast<std::size_t>(selection_.acpEnd), start, new_end);
            const auto bytes = utf8_size(text.substr(start, cursor - start));

            if (!bytes) {
                return E_FAIL;
            }

            next->event.preedit_cursor = std::pair{*bytes, *bytes};
        } else if (password) {
            text_.clear();
            base_.clear();
            selection_ = {};
        } else {
            const auto first = utf8_size(base.substr(0, start));
            const auto last = utf8_size(base.substr(0, old_end));
            const auto low = utf8_size(text.substr(0, static_cast<std::size_t>(selection_.acpStart)));
            const auto high = utf8_size(text.substr(0, static_cast<std::size_t>(selection_.acpEnd)));

            if (!first || !last || !low || !high || !base_.assign(text)) {
                return E_FAIL;
            }

            const std::pair range{context_offset + *first, context_offset + *last};
            const std::pair selection{context_offset + *low, context_offset + *high};
            const auto selected = selection_.style.ase == TS_AE_START ? std::pair{selection.second, selection.first} : selection;
            next->event.edit = text_input_event::document_edit{.range = range, .text = {}, .selection = selected};
        }

        auto& tail = last_ ? last_->next : pending_;
        last_ = next.get();
        tail = std::move(next);
        changed_ = false;
        return S_OK;
    }

    std::atomic<ULONG> references_ = 1;
    ComPtr<ITextStoreACPSink> sink_;
    ComPtr<ITfCompositionView> composition_;
    DWORD sink_mask_ = 0;
    DWORD lock_ = 0;
    DWORD pending_lock_ = 0;
    TS_SELECTION_ACP selection_{};
    text_buffer base_;
    text_buffer text_;
    std::unique_ptr<pending_text_input> pending_;
    pending_text_input* last_ = nullptr;
    bool changed_ = false;
};

}

class win32_text_services {
public:
    bool start() {
        if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager_))) ||
            FAILED(manager_->Activate(&client_))) {
            return false;
        }

        manager_.As(&keys_);
        return true;
    }

    ~win32_text_services() {
        clear();

        if (client_) {
            manager_->Deactivate();
        }
    }

    void clear() {
        if (!store_) {
            return;
        }

        store_->send = {};
        const HWND window = store_->window;
        manager_->SetFocus(nullptr);
        document_->Pop(TF_POPF_ALL);
        context_.Reset();
        document_.Reset();
        store_.Reset();
        set_scope(window, IS_DEFAULT);
    }

    bool sync(HWND window, HWND target, const std::optional<text_input_state>& state, RECT caret, std::function<void(text_input_event)> send) {
        if (!state || !manager_) {
            clear();
            return false;
        }

        if (store_ && (store_->window != window || store_->target != target || store_->password != state->password || store_->resets != state->resets)) {
            clear();
        }

        if (!store_) {
            ComPtr<text_store> store;
            store.Attach(new (std::nothrow) text_store);

            if (!store) {
                return false;
            }

            store->window = window;
            store->target = target;
            store->password = state->password;
            store->resets = state->resets;
            store->send = std::move(send);
            TfEditCookie cookie{};
            ComPtr<ITfDocumentMgr> document;
            ComPtr<ITfContext> context;

            if (!store->set_document(*state, caret) || FAILED(manager_->CreateDocumentMgr(&document)) ||
                FAILED(document->CreateContext(client_, 0, static_cast<ITextStoreACP*>(store.Get()), &context, &cookie)) ||
                FAILED(document->Push(context.Get())) || FAILED(manager_->SetFocus(document.Get()))) {
                return false;
            }

            store_ = std::move(store);
            document_ = std::move(document);
            context_ = std::move(context);
            set_scope(window, state->password ? IS_PASSWORD : IS_DEFAULT);
        } else {
            const auto store = store_;

            if (!store->set_document(*state, caret)) {
                clear();
                return false;
            }
        }

        return true;
    }

    void dispatch() {
        if (const auto store = store_) {
            store->dispatch();
        }
    }

    bool key(const MSG& message) const {
        if (!keys_ || !store_ || message.hwnd != store_->window || message.message < WM_KEYDOWN || message.message > WM_SYSKEYUP) {
            return false;
        }

        BOOL eaten = FALSE;

        if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) {
            return SUCCEEDED(keys_->TestKeyDown(message.wParam, message.lParam, &eaten)) && eaten &&
                   SUCCEEDED(keys_->KeyDown(message.wParam, message.lParam, &eaten)) && eaten;
        }

        return (message.message == WM_KEYUP || message.message == WM_SYSKEYUP) &&
               SUCCEEDED(keys_->TestKeyUp(message.wParam, message.lParam, &eaten)) && eaten &&
               SUCCEEDED(keys_->KeyUp(message.wParam, message.lParam, &eaten)) && eaten;
    }

private:
    ComPtr<ITfThreadMgr> manager_;
    ComPtr<ITfKeystrokeMgr> keys_;
    ComPtr<ITfDocumentMgr> document_;
    ComPtr<ITfContext> context_;
    ComPtr<text_store> store_;
    TfClientId client_{};
};

std::shared_ptr<win32_text_services> create_win32_text_services() {
    auto service = std::make_shared<win32_text_services>();
    return service->start() ? service : nullptr;
}

bool sync_win32_text_services(win32_text_services& service, HWND window, HWND target, const std::optional<text_input_state>& state, RECT caret, std::function<void(text_input_event)> send) {
    return service.sync(window, target, state, caret, std::move(send));
}

void clear_win32_text_services(win32_text_services& service) {
    service.clear();
}

void dispatch_win32_text_services(win32_text_services& service) {
    service.dispatch();
}

bool key_win32_text_services(const win32_text_services& service, const MSG& message) {
    return service.key(message);
}

}
