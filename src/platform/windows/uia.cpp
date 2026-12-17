module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <ole2.h>
#include <uiautomation.h>

module aqr.platform;

import std;

namespace aqr::detail {

namespace {

class uia_bridge;
class node_provider;

struct bridge_link {
    uia_bridge* bridge = nullptr;
};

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

void set_string(VARIANT* into, std::string_view text) {
    into->vt = VT_BSTR;
    into->bstrVal = SysAllocString(widen(text).c_str());
}

void set_bool(VARIANT* into, bool value) {
    into->vt = VT_BOOL;
    into->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
}

void set_int(VARIANT* into, int value) {
    into->vt = VT_I4;
    into->lVal = value;
}

bool is_window(a11y::role role) {
    return role == a11y::role::window || role == a11y::role::dialog;
}

bool has_action(const a11y::node& target, a11y::action action) {
    return std::ranges::contains(target.actions, action);
}

long control_type(a11y::role role) {
    using enum a11y::role;

    switch (role) {
    case application:
        return UIA_PaneControlTypeId;
    case window:
    case dialog:
        return UIA_WindowControlTypeId;
    case group:
    case radio_group:
        return UIA_GroupControlTypeId;
    case label:
        return UIA_TextControlTypeId;
    case button:
    case toggle_switch:
        return UIA_ButtonControlTypeId;
    case checkbox:
        return UIA_CheckBoxControlTypeId;
    case radio_button:
        return UIA_RadioButtonControlTypeId;
    case slider:
        return UIA_SliderControlTypeId;
    case progress_bar:
        return UIA_ProgressBarControlTypeId;
    case separator:
        return UIA_SeparatorControlTypeId;
    case text_box:
        return UIA_EditControlTypeId;
    case menu_bar:
        return UIA_MenuBarControlTypeId;
    case menu:
        return UIA_MenuControlTypeId;
    case menu_item:
    case check_menu_item:
    case radio_menu_item:
        return UIA_MenuItemControlTypeId;
    case combo_box:
        return UIA_ComboBoxControlTypeId;
    case list_box:
    case list:
        return UIA_ListControlTypeId;
    case option:
    case list_item:
        return UIA_ListItemControlTypeId;
    case table:
        return UIA_TableControlTypeId;
    case row:
        return UIA_DataItemControlTypeId;
    case cell:
        return UIA_TextControlTypeId;
    case column_header:
        return UIA_HeaderItemControlTypeId;
    case tool_tip:
        return UIA_ToolTipControlTypeId;
    case spin_button:
        return UIA_SpinnerControlTypeId;
    case tab_list:
        return UIA_TabControlTypeId;
    case tab:
        return UIA_TabItemControlTypeId;
    case tab_panel:
        return UIA_PaneControlTypeId;
    case document:
        return UIA_DocumentControlTypeId;
    case heading:
        return UIA_TextControlTypeId;
    case link:
        return UIA_HyperlinkControlTypeId;
    case calendar:
        return UIA_CalendarControlTypeId;
    }

    return UIA_CustomControlTypeId;
}

std::string_view localized_control_type(a11y::role role) {
    switch (role) {
    case a11y::role::toggle_switch:
        return "toggle switch";
    case a11y::role::tab_panel:
        return "tab panel";
    default:
        return {};
    }
}

bool supports_toggle(const a11y::node& target) {
    return target.checked && target.role != a11y::role::radio_button && target.role != a11y::role::radio_menu_item;
}

bool supports_selection_item(const a11y::node& target) {
    using enum a11y::role;

    if (target.role == radio_button || target.role == radio_menu_item) {
        return true;
    }

    return target.selected.has_value() && (target.role == option || target.role == tab || target.role == list_item || target.role == row);
}

bool is_item_selected(const a11y::node& target) {
    if (target.role == a11y::role::radio_button || target.role == a11y::role::radio_menu_item) {
        return target.checked == a11y::checked_state::checked;
    }

    return target.selected == true;
}

bool supports_selection(const a11y::node& target) {
    using enum a11y::role;
    return target.role == radio_group || target.role == list_box || target.role == tab_list || target.role == list || target.selection;
}

bool supports_invoke(const a11y::node& target) {
    return has_action(target, a11y::action::click) && !supports_toggle(target) && !supports_selection_item(target);
}

bool supports_value(const a11y::node& target) {
    if (target.value) {
        return false;
    }

    return (target.text && target.role != a11y::role::label) || !target.value_text.empty();
}

std::vector<std::size_t> unit_starts(const a11y::text_content& text, TextUnit unit) {
    const std::string_view value = text.value;
    std::vector<std::size_t> starts{0};

    if (unit == TextUnit_Page || unit == TextUnit_Document || value.empty()) {
        if (!value.empty()) {
            starts.push_back(value.size());
        }

        return starts;
    }

    if (unit == TextUnit_Character) {
        for (std::size_t offset = a11y::next_character(value, 0); offset <= value.size(); offset = a11y::next_character(value, offset)) {
            starts.push_back(offset);

            if (offset == value.size()) {
                break;
            }
        }

        return starts;
    }

    std::size_t offset = 0;

    while (offset < value.size()) {
        std::size_t end = 0;

        if (unit == TextUnit_Format) {
            end = a11y::attributes_at(text, offset).end;
        } else {
            const auto kind = unit == TextUnit_Word   ? a11y::text_unit::word
                              : unit == TextUnit_Line ? a11y::text_unit::line
                                                      : a11y::text_unit::paragraph;
            end = a11y::unit_at(text, offset, kind).second;
        }

        offset = std::max(end, a11y::next_character(value, offset));
        starts.push_back(std::min(offset, value.size()));
    }

    return starts;
}

std::pair<std::size_t, std::size_t> enclosing_unit(const a11y::text_content& text, std::size_t offset, TextUnit unit) {
    const auto starts = unit_starts(text, unit);
    const auto after = std::ranges::upper_bound(starts, offset);

    if (after == starts.end()) {
        return starts.size() >= 2 ? std::pair{starts[starts.size() - 2], starts.back()} : std::pair{offset, offset};
    }

    return {after == starts.begin() ? 0 : *std::prev(after), *after};
}

template <class Interface>
SAFEARRAY* provider_array(const std::vector<Interface*>& items) {
    SAFEARRAY* array = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(items.size()));

    for (LONG index = 0; index < static_cast<LONG>(items.size()); ++index) {
        // SafeArrayPutElement acquires its own reference.
        SafeArrayPutElement(array, &index, items[static_cast<std::size_t>(index)]);
    }

    return array;
}

class uia_bridge final : public accessibility_backend {
public:
    explicit uia_bridge(std::function<a11y::tree_update()> build_tree);
    uia_bridge(const uia_bridge&) = delete;
    uia_bridge& operator=(const uia_bridge&) = delete;
    ~uia_bridge() override;

    void attach_window(a11y::node_id id, native_window_token window) override {
        require(id != 0 && window.valid(), "Accessibility registration needs a live window");
        windows_.insert_or_assign(id, std::move(window));
    }

    void detach_window(a11y::node_id id) override {
        if (const auto found = windows_.find(id); found != windows_.end()) {
            if (HWND window = hwnd_of(found->second)) {
                UiaReturnRawElementProvider(window, 0, 0, nullptr);
            }

            windows_.erase(found);
        }
    }

    std::optional<wait_source> source() const override {
        return requested_ ? std::optional<wait_source>(win32_wait_source{.handle = requested_}) : std::nullopt;
    }

    std::optional<std::chrono::steady_clock::time_point> deadline() const override {
        return requests_.empty() ? std::nullopt : std::optional(std::chrono::steady_clock::now());
    }

    std::vector<a11y::action_request> dispatch() override {
        if (requested_) {
            ResetEvent(requested_);
        }

        return std::exchange(requests_, {});
    }

    bool active() const override { return active_; }

    void update(a11y::tree_update changes) override;

    std::optional<LRESULT> answer(HWND window, WPARAM wparam, LPARAM lparam);

    IRawElementProviderSimple* provider_for_tests(a11y::node_id id);

    const a11y::tree& tree() const { return tree_; }
    const a11y::node* find(a11y::node_id id) const { return tree_.find(id); }
    void request(a11y::action_request request) {
        requests_.push_back(std::move(request));

        // UIA can call providers from inside the event loop's wait, which then keeps waiting.
        if (requested_) {
            SetEvent(requested_);
        }
    }

    // Internal callers borrow the cached COM reference.
    node_provider* provider(a11y::node_id id);
    std::optional<a11y::node_id> window_node(a11y::node_id id) const;
    HWND hwnd_for(a11y::node_id id) const;
    float scale_for(a11y::node_id id) const;
    UiaRect to_screen(a11y::node_id id, rect bounds) const;
    std::optional<point> to_window(a11y::node_id id, double x, double y) const;
    std::string name_of(a11y::node_id id) const;
    std::optional<a11y::node_id> selection_container(a11y::node_id id) const;

private:
    static HWND hwnd_of(const native_window_token& token) {
        const auto handles = token.handles();
        const auto* win32 = handles ? std::get_if<win32_handles>(&*handles) : nullptr;
        return win32 ? static_cast<HWND>(win32->window) : nullptr;
    }

    void ensure_tree() {
        if (!active_) {
            active_ = true;
            tree_.apply(build_tree_());
        }
    }

    void raise(const a11y::tree_event& event);
    void forget_removed();

    std::shared_ptr<bridge_link> link_ = std::make_shared<bridge_link>();
    std::function<a11y::tree_update()> build_tree_;
    std::unordered_map<a11y::node_id, native_window_token> windows_;
    a11y::tree tree_;
    std::unordered_map<a11y::node_id, node_provider*> providers_;
    std::vector<a11y::action_request> requests_;
    HANDLE requested_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool active_ = false;
};

uia_bridge* current_bridge = nullptr;

class text_range;

// UIA calls providers on the thread of the window that supplies them.
class node_provider final : public IRawElementProviderSimple,
                            public IRawElementProviderFragment,
                            public IRawElementProviderFragmentRoot,
                            public IInvokeProvider,
                            public IToggleProvider,
                            public IValueProvider,
                            public IRangeValueProvider,
                            public ISelectionProvider,
                            public ISelectionItemProvider,
                            public IExpandCollapseProvider,
                            public IGridProvider,
                            public IGridItemProvider,
                            public ITableProvider,
                            public ITableItemProvider,
                            public IScrollItemProvider {
public:
    node_provider(std::shared_ptr<bridge_link> link, a11y::node_id id) : link_(std::move(link)), id_(id) {}
    node_provider(const node_provider&) = delete;
    node_provider& operator=(const node_provider&) = delete;
    virtual ~node_provider() = default;

    a11y::node_id id() const { return id_; }

    IRawElementProviderSimple* simple() { return static_cast<IRawElementProviderSimple*>(this); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interface_id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        if (interface_id == __uuidof(IUnknown) || interface_id == __uuidof(IRawElementProviderSimple)) {
            *object = simple();
        } else if (interface_id == __uuidof(IRawElementProviderFragment)) {
            *object = static_cast<IRawElementProviderFragment*>(this);
        } else if (interface_id == __uuidof(IRawElementProviderFragmentRoot)) {
            *object = static_cast<IRawElementProviderFragmentRoot*>(this);
        } else if (interface_id == __uuidof(IInvokeProvider)) {
            *object = static_cast<IInvokeProvider*>(this);
        } else if (interface_id == __uuidof(IToggleProvider)) {
            *object = static_cast<IToggleProvider*>(this);
        } else if (interface_id == __uuidof(IValueProvider)) {
            *object = static_cast<IValueProvider*>(this);
        } else if (interface_id == __uuidof(IRangeValueProvider)) {
            *object = static_cast<IRangeValueProvider*>(this);
        } else if (interface_id == __uuidof(ISelectionProvider)) {
            *object = static_cast<ISelectionProvider*>(this);
        } else if (interface_id == __uuidof(ISelectionItemProvider)) {
            *object = static_cast<ISelectionItemProvider*>(this);
        } else if (interface_id == __uuidof(IExpandCollapseProvider)) {
            *object = static_cast<IExpandCollapseProvider*>(this);
        } else if (interface_id == __uuidof(IGridProvider)) {
            *object = static_cast<IGridProvider*>(this);
        } else if (interface_id == __uuidof(IGridItemProvider)) {
            *object = static_cast<IGridItemProvider*>(this);
        } else if (interface_id == __uuidof(ITableProvider)) {
            *object = static_cast<ITableProvider*>(this);
        } else if (interface_id == __uuidof(ITableItemProvider)) {
            *object = static_cast<ITableItemProvider*>(this);
        } else if (interface_id == __uuidof(IScrollItemProvider)) {
            *object = static_cast<IScrollItemProvider*>(this);
        } else {
            *object = nullptr;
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

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* options) override {
        *options = ProviderOptions_ServerSideProvider;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** provider) override;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* value) override;

    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** provider) override {
        *provider = nullptr;
        const auto* bridge = link_->bridge;
        const a11y::node* target = bridge ? bridge->find(id_) : nullptr;

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (is_window(target->role)) {
            return UiaHostProviderFromHwnd(bridge->hwnd_for(id_), provider);
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** found) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** id) override;
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* bounds) override;

    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** roots) override {
        *roots = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFocus() override {
        return act([](const a11y::node& target) { return target.focusable && !target.disabled; }, a11y::action::focus);
    }

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** root) override;

    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** found) override;
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** found) override;

    HRESULT STDMETHODCALLTYPE Invoke() override {
        return act([](const a11y::node& target) { return !target.disabled; }, a11y::action::click);
    }

    HRESULT STDMETHODCALLTYPE Toggle() override {
        return act([](const a11y::node& target) { return !target.disabled; }, a11y::action::click);
    }

    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* state) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto checked = target->checked.value_or(a11y::checked_state::unchecked);
        *state = checked == a11y::checked_state::checked ? ToggleState_On : checked == a11y::checked_state::mixed ? ToggleState_Indeterminate
                                                                                                                  : ToggleState_Off;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR text) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (!target->text || target->read_only || target->disabled || !has_action(*target, a11y::action::replace_text)) {
            return UIA_E_ELEMENTNOTENABLED;
        }

        link_->bridge->request({
            .target = id_,
            .action = a11y::action::replace_text,
            .value = 0,
            .anchor = 0,
            .caret = target->text->value.size(),
            .text = narrow(text ? text : L""),
        });
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Value(BSTR* text) override {
        *text = nullptr;
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (target->password) {
            return E_ACCESSDENIED;
        }

        *text = SysAllocString(widen(target->text ? target->text->value : target->value_text).c_str());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* read_only) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto changes = target->value ? a11y::action::set_value : a11y::action::replace_text;
        *read_only = target->read_only || !has_action(*target, changes);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (!target->value || target->disabled || !has_action(*target, a11y::action::set_value)) {
            return UIA_E_ELEMENTNOTENABLED;
        }

        if (value < target->value->min || value > target->value->max) {
            return E_INVALIDARG;
        }

        link_->bridge->request({.target = id_, .action = a11y::action::set_value, .value = value});
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Value(double* value) override {
        return range([value](const a11y::range_value& range) { *value = range.current; });
    }
    HRESULT STDMETHODCALLTYPE get_Maximum(double* value) override {
        return range([value](const a11y::range_value& range) { *value = range.max; });
    }
    HRESULT STDMETHODCALLTYPE get_Minimum(double* value) override {
        return range([value](const a11y::range_value& range) { *value = range.min; });
    }

    HRESULT STDMETHODCALLTYPE get_LargeChange(double* value) override {
        return range([value](const a11y::range_value& range) { *value = range.step > 0 ? range.step * 10 : (range.max - range.min) / 10; });
    }

    HRESULT STDMETHODCALLTYPE get_SmallChange(double* value) override {
        return range([value](const a11y::range_value& range) { *value = range.step > 0 ? range.step : (range.max - range.min) / 100; });
    }

    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** selected) override;

    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* multiple) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *multiple = target->selection && target->selection->multiple;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* required) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *required = target->role == a11y::role::radio_group || target->role == a11y::role::tab_list;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Select() override { return select(true); }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return select(true); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return select(false); }

    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* selected) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *selected = is_item_selected(*target);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** container) override {
        *container = nullptr;
        auto* bridge = link_->bridge;

        if (!bridge || !bridge->find(id_)) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (const auto found = bridge->selection_container(id_)) {
            *container = bridge->provider(*found)->simple();
            (*container)->AddRef();
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Expand() override { return expand(true); }
    HRESULT STDMETHODCALLTYPE Collapse() override { return expand(false); }

    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* state) override {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *state = target->expanded == true ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetItem(int row, int column, IRawElementProviderSimple** item) override;

    HRESULT STDMETHODCALLTYPE get_RowCount(int* count) override {
        return shape([count](const a11y::table_shape& table) { *count = static_cast<int>(table.rows); });
    }

    HRESULT STDMETHODCALLTYPE get_ColumnCount(int* count) override {
        return shape([count](const a11y::table_shape& table) { *count = static_cast<int>(table.columns); });
    }

    HRESULT STDMETHODCALLTYPE get_Row(int* row) override {
        return cell([row](std::size_t found, std::size_t) { *row = static_cast<int>(found); });
    }

    HRESULT STDMETHODCALLTYPE get_Column(int* column) override {
        return cell([column](std::size_t, std::size_t found) { *column = static_cast<int>(found); });
    }

    HRESULT STDMETHODCALLTYPE get_RowSpan(int* span) override {
        *span = 1;
        return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int* span) override {
        *span = 1;
        return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple** grid) override;

    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY** headers) override {
        *headers = provider_array(std::vector<IRawElementProviderSimple*>{});
        return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY** headers) override;

    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor* major) override {
        *major = RowOrColumnMajor_RowMajor;
        return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY** headers) override {
        *headers = provider_array(std::vector<IRawElementProviderSimple*>{});
        return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY** headers) override;

    HRESULT STDMETHODCALLTYPE ScrollIntoView() override { return node() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE; }

private:
    const a11y::node* node() const { return link_->bridge ? link_->bridge->find(id_) : nullptr; }

    HRESULT act(const auto& allowed, a11y::action action) {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (!allowed(*target)) {
            return UIA_E_ELEMENTNOTENABLED;
        }

        link_->bridge->request({.target = id_, .action = action, .value = 0});
        return S_OK;
    }

    HRESULT range(const auto& read) {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (!target->value) {
            return UIA_E_INVALIDOPERATION;
        }

        read(*target->value);
        return S_OK;
    }

    HRESULT shape(const auto& read) {
        const a11y::node* target = node();

        if (!target) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (!target->table) {
            return UIA_E_INVALIDOPERATION;
        }

        read(*target->table);
        return S_OK;
    }

    HRESULT cell(const auto& read) {
        if (!node()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto position = link_->bridge->tree().cell_position(id_);

        if (!position) {
            return UIA_E_INVALIDOPERATION;
        }

        read(position->first, position->second);
        return S_OK;
    }

    HRESULT select(bool selecting);
    HRESULT expand(bool expanding);

    std::atomic<ULONG> references_ = 1;
    std::shared_ptr<bridge_link> link_;
    a11y::node_id id_;
};

class text_range final : public ITextRangeProvider {
public:
    text_range(std::shared_ptr<bridge_link> link, a11y::node_id id, std::size_t start, std::size_t end)
        : link_(std::move(link)), id_(id), start_(start), end_(end) {}
    text_range(const text_range&) = delete;
    text_range& operator=(const text_range&) = delete;
    virtual ~text_range() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interface_id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        if (interface_id == __uuidof(IUnknown) || interface_id == __uuidof(ITextRangeProvider)) {
            *object = static_cast<ITextRangeProvider*>(this);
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

    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** copy) override {
        if (!text()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *copy = new text_range(link_, id_, start_, end_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* other, BOOL* same) override {
        const auto* range = from(other);
        *same = range && range->id_ == id_ && range->start_ == start_ && range->end_ == end_;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint endpoint, ITextRangeProvider* other, TextPatternRangeEndpoint other_endpoint, int* order) override {
        const auto* range = from(other);
        const a11y::text_content* content = text();

        if (!range || range->id_ != id_ || !content) {
            return E_INVALIDARG;
        }

        const auto mine = static_cast<long long>(clamped(endpoint == TextPatternRangeEndpoint_Start ? start_ : end_));
        const auto theirs = static_cast<long long>(clamped(other_endpoint == TextPatternRangeEndpoint_Start ? range->start_ : range->end_));
        *order = mine < theirs ? -1 : mine > theirs ? 1
                                                    : 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override {
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        std::tie(start_, end_) = enclosing_unit(*content, clamped(start_), unit);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL, ITextRangeProvider** found) override {
        *found = nullptr;
        return text() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE FindText(BSTR wanted, BOOL backward, BOOL ignore_case, ITextRangeProvider** found) override {
        *found = nullptr;
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto fold = [ignore_case](std::string value) {
            if (ignore_case) {
                std::ranges::transform(value, value.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
            }

            return value;
        };
        const std::string within = fold(content->value.substr(clamped(start_), clamped(end_) - clamped(start_)));
        const std::string needle = fold(narrow(wanted ? wanted : L""));

        if (needle.empty()) {
            return S_OK;
        }

        const auto at = backward ? within.rfind(needle) : within.find(needle);

        if (at != std::string::npos) {
            *found = new text_range(link_, id_, clamped(start_) + at, clamped(start_) + at + needle.size());
        }

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID attribute, VARIANT* value) override {
        VariantInit(value);
        const a11y::node* target = node();

        if (!target || !target->text) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (attribute == UIA_IsReadOnlyAttributeId) {
            set_bool(value, target->read_only || !has_action(*target, a11y::action::replace_text));
            return S_OK;
        }

        value->vt = VT_UNKNOWN;
        return UiaGetReservedNotSupportedValue(&value->punkVal);
    }

    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** rectangles) override;

    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** element) override {
        *element = nullptr;

        if (!text()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *element = link_->bridge->provider(id_)->simple();
        (*element)->AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetText(int most, BSTR* result) override {
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        std::wstring wide = widen(std::string_view(content->value).substr(clamped(start_), clamped(end_) - clamped(start_)));

        if (most >= 0 && wide.size() > static_cast<std::size_t>(most)) {
            wide.resize(static_cast<std::size_t>(most));
        }

        *result = SysAllocString(wide.c_str());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* moved) override {
        *moved = 0;
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (count == 0) {
            return S_OK;
        }

        const bool degenerate = start_ == end_;
        const auto starts = unit_starts(*content, unit);
        std::size_t from = degenerate ? clamped(start_) : enclosing_unit(*content, clamped(start_), unit).first;
        from = step(starts, from, count, *moved);
        start_ = from;
        end_ = degenerate ? from : enclosing_unit(*content, from, unit).second;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count, int* moved) override {
        *moved = 0;
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto starts = unit_starts(*content, unit);
        std::size_t& moving = endpoint == TextPatternRangeEndpoint_Start ? start_ : end_;
        moving = step(starts, clamped(moving), count, *moved);
        keep_ordered(endpoint);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint endpoint, ITextRangeProvider* other, TextPatternRangeEndpoint other_endpoint) override {
        const auto* range = from(other);

        if (!range || range->id_ != id_) {
            return E_INVALIDARG;
        }

        (endpoint == TextPatternRangeEndpoint_Start ? start_ : end_) = other_endpoint == TextPatternRangeEndpoint_Start ? range->start_ : range->end_;
        keep_ordered(endpoint);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Select() override {
        if (!text()) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        link_->bridge->request({.target = id_, .action = a11y::action::set_selection, .value = 0, .anchor = clamped(start_), .caret = clamped(end_)});
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE AddToSelection() override { return UIA_E_INVALIDOPERATION; }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL) override { return text() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE; }

    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** children) override {
        *children = provider_array(std::vector<IRawElementProviderSimple*>{});
        return text() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

private:
    static const text_range* from(ITextRangeProvider* other) { return other ? static_cast<const text_range*>(other) : nullptr; }

    const a11y::node* node() const { return link_->bridge ? link_->bridge->find(id_) : nullptr; }

    const a11y::text_content* text() const {
        const a11y::node* target = node();
        return target && target->text ? &*target->text : nullptr;
    }

    std::size_t clamped(std::size_t offset) const {
        const a11y::text_content* content = text();
        return content ? a11y::character_start(content->value, std::min(offset, content->value.size())) : 0;
    }

    void keep_ordered(TextPatternRangeEndpoint moved) {
        if (start_ > end_) {
            (moved == TextPatternRangeEndpoint_Start ? end_ : start_) = moved == TextPatternRangeEndpoint_Start ? start_ : end_;
        }
    }

    static std::size_t step(const std::vector<std::size_t>& starts, std::size_t offset, int count, int& moved) {
        while (count > 0) {
            const auto next = std::ranges::upper_bound(starts, offset);

            if (next == starts.end()) {
                break;
            }

            offset = *next;
            --count;
            ++moved;
        }

        while (count < 0) {
            const auto before = std::ranges::lower_bound(starts, offset);

            if (before == starts.begin()) {
                break;
            }

            offset = *std::prev(before);
            ++count;
            --moved;
        }

        return offset;
    }

    std::atomic<ULONG> references_ = 1;
    std::shared_ptr<bridge_link> link_;
    a11y::node_id id_;
    std::size_t start_;
    std::size_t end_;
};

class text_provider final : public ITextProvider2 {
public:
    text_provider(std::shared_ptr<bridge_link> link, a11y::node_id id) : link_(std::move(link)), id_(id) {}
    text_provider(const text_provider&) = delete;
    text_provider& operator=(const text_provider&) = delete;
    virtual ~text_provider() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID interface_id, void** object) override {
        if (!object) {
            return E_POINTER;
        }

        if (interface_id == __uuidof(IUnknown) || interface_id == __uuidof(ITextProvider) || interface_id == __uuidof(ITextProvider2)) {
            *object = static_cast<ITextProvider2*>(this);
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

    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** ranges) override {
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto start = std::min(content->selection_start, content->selection_end);
        const auto end = std::max(content->selection_start, content->selection_end);
        const bool selected = start != end;
        return one_range(selected ? start : content->caret, selected ? end : content->caret, ranges);
    }

    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** ranges) override {
        const a11y::text_content* content = text();
        return content ? one_range(0, content->value.size(), ranges) : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple*, ITextRangeProvider** range) override {
        *range = nullptr;
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint point, ITextRangeProvider** range) override {
        *range = nullptr;
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const auto at = link_->bridge->to_window(id_, point.x, point.y);
        const auto offset = at ? a11y::offset_at(*content, *at) : std::nullopt;
        const std::size_t found = offset.value_or(content->value.size());
        *range = new text_range(link_, id_, found, found);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** range) override {
        const a11y::text_content* content = text();

        if (!content) {
            *range = nullptr;
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *range = new text_range(link_, id_, 0, content->value.size());
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* supported) override {
        *supported = SupportedTextSelection_Single;
        return text() ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    HRESULT STDMETHODCALLTYPE GetCaretRange(BOOL* active, ITextRangeProvider** range) override {
        *range = nullptr;
        const a11y::text_content* content = text();

        if (!content) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *active = link_->bridge->tree().focus() == id_;
        *range = new text_range(link_, id_, content->caret, content->caret);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE RangeFromAnnotation(IRawElementProviderSimple*, ITextRangeProvider** range) override {
        *range = nullptr;
        return E_INVALIDARG;
    }

private:
    const a11y::text_content* text() const {
        const a11y::node* target = link_->bridge ? link_->bridge->find(id_) : nullptr;
        return target && target->text ? &*target->text : nullptr;
    }

    HRESULT one_range(std::size_t start, std::size_t end, SAFEARRAY** ranges) {
        auto* range = new text_range(link_, id_, start, end);
        *ranges = provider_array(std::vector<ITextRangeProvider*>{range});
        range->Release();
        return S_OK;
    }

    std::atomic<ULONG> references_ = 1;
    std::shared_ptr<bridge_link> link_;
    a11y::node_id id_;
};

HRESULT STDMETHODCALLTYPE node_provider::GetPatternProvider(PATTERNID pattern, IUnknown** provider) {
    *provider = nullptr;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    bool supported = false;

    switch (pattern) {
    case UIA_InvokePatternId:
        supported = supports_invoke(*target);
        break;
    case UIA_TogglePatternId:
        supported = supports_toggle(*target);
        break;
    case UIA_ValuePatternId:
        supported = supports_value(*target);
        break;
    case UIA_RangeValuePatternId:
        supported = target->value.has_value();
        break;
    case UIA_SelectionPatternId:
        supported = supports_selection(*target);
        break;
    case UIA_SelectionItemPatternId:
        supported = supports_selection_item(*target);
        break;
    case UIA_ExpandCollapsePatternId:
        supported = target->expanded.has_value();
        break;
    case UIA_GridPatternId:
    case UIA_TablePatternId:
        supported = target->role == a11y::role::table && target->table;
        break;
    case UIA_GridItemPatternId:
    case UIA_TableItemPatternId:
        supported = link_->bridge->tree().cell_position(id_).has_value();
        break;
    case UIA_ScrollItemPatternId:
        supported = target->role == a11y::role::list_item || target->role == a11y::role::option || target->role == a11y::role::row ||
                    target->role == a11y::role::cell || target->role == a11y::role::tab;
        break;
    case UIA_TextPatternId:
    case UIA_TextPattern2Id:
        if (target->text) {
            *provider = new text_provider(link_, id_);
        }

        return S_OK;
    default:
        break;
    }

    if (supported) {
        *provider = static_cast<IRawElementProviderSimple*>(this);
        AddRef();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetPropertyValue(PROPERTYID property, VARIANT* value) {
    VariantInit(value);
    auto* bridge = link_->bridge;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    switch (property) {
    case UIA_ControlTypePropertyId:
        set_int(value, control_type(target->role));
        break;
    case UIA_LocalizedControlTypePropertyId:
        if (const auto name = localized_control_type(target->role); !name.empty()) {
            set_string(value, name);
        }

        break;
    case UIA_NamePropertyId:
        if (auto name = bridge->name_of(id_); !name.empty()) {
            set_string(value, name);
        }

        break;
    case UIA_HelpTextPropertyId:
        if (!target->description.empty()) {
            set_string(value, target->description);
        }

        break;
    case UIA_AcceleratorKeyPropertyId:
        if (!target->shortcut.empty()) {
            set_string(value, target->shortcut);
        }

        break;
    case UIA_IsEnabledPropertyId:
        set_bool(value, !target->disabled);
        break;
    case UIA_IsKeyboardFocusablePropertyId:
        set_bool(value, target->focusable && !target->disabled);
        break;
    case UIA_HasKeyboardFocusPropertyId:
        set_bool(value, bridge->tree().focus() == id_);
        break;
    case UIA_IsContentElementPropertyId:
    case UIA_IsControlElementPropertyId:
        set_bool(value, true);
        break;
    case UIA_IsOffscreenPropertyId:
        set_bool(value, false);
        break;
    case UIA_IsPasswordPropertyId:
        set_bool(value, target->password);
        break;
    case UIA_IsDataValidForFormPropertyId:
        set_bool(value, !target->invalid_entry);
        break;
    case UIA_ValueValuePropertyId:
        if (target->password) {
            return E_ACCESSDENIED;
        }

        if (supports_value(*target)) {
            set_string(value, target->text ? target->text->value : target->value_text);
        }

        break;
    case UIA_FrameworkIdPropertyId:
        set_string(value, "AquariTK");
        break;
    case UIA_IsDialogPropertyId:
        set_bool(value, target->role == a11y::role::dialog || target->modal);
        break;
    case UIA_OrientationPropertyId:
        if (target->orientation) {
            set_int(value, *target->orientation == a11y::orientation::horizontal ? OrientationType_Horizontal : OrientationType_Vertical);
        }

        break;
    case UIA_PositionInSetPropertyId:
        if (target->position) {
            set_int(value, static_cast<int>(*target->position));
        }

        break;
    case UIA_SizeOfSetPropertyId:
        if (target->set_size) {
            set_int(value, static_cast<int>(*target->set_size));
        }

        break;
    case UIA_LabeledByPropertyId:
        if (const auto labels = bridge->tree().labelled_by(id_); !labels.empty()) {
            value->vt = VT_UNKNOWN;
            value->punkVal = bridge->provider(labels.front())->simple();
            value->punkVal->AddRef();
        }

        break;
    default:
        break;
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::Navigate(NavigateDirection direction, IRawElementProviderFragment** found) {
    *found = nullptr;
    auto* bridge = link_->bridge;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    const a11y::tree& tree = bridge->tree();
    std::optional<a11y::node_id> next;
    // A window's element is the top of its fragment, and UIA finds its parent and siblings from the HWND.
    const bool root = is_window(target->role);

    switch (direction) {
    case NavigateDirection_Parent:
        next = root ? std::nullopt : tree.parent(id_);
        break;
    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
        if (const auto parent = root ? std::nullopt : tree.parent(id_)) {
            const auto& siblings = tree.find(*parent)->children;
            const std::size_t index = tree.index_in_parent(id_);

            if (direction == NavigateDirection_NextSibling && index + 1 < siblings.size()) {
                next = siblings[index + 1];
            } else if (direction == NavigateDirection_PreviousSibling && index > 0 && index <= siblings.size()) {
                next = siblings[index - 1];
            }
        }

        break;
    case NavigateDirection_FirstChild:
        if (!target->children.empty()) {
            next = target->children.front();
        }

        break;
    case NavigateDirection_LastChild:
        if (!target->children.empty()) {
            next = target->children.back();
        }

        break;
    }

    if (next) {
        *found = static_cast<IRawElementProviderFragment*>(bridge->provider(*next));
        (*found)->AddRef();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetRuntimeId(SAFEARRAY** id) {
    *id = nullptr;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    // The host provider gives a window's element the HWND's runtime ID.
    if (is_window(target->role)) {
        return S_OK;
    }

    const std::array<int, 3> parts{UiaAppendRuntimeId, static_cast<int>(id_ & 0xffffffff), static_cast<int>(id_ >> 32)};
    *id = SafeArrayCreateVector(VT_I4, 0, static_cast<ULONG>(parts.size()));

    for (LONG index = 0; index < static_cast<LONG>(parts.size()); ++index) {
        SafeArrayPutElement(*id, &index, const_cast<int*>(&parts[static_cast<std::size_t>(index)]));
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::get_BoundingRectangle(UiaRect* bounds) {
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    *bounds = link_->bridge->to_screen(id_, target->bounds);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::get_FragmentRoot(IRawElementProviderFragmentRoot** root) {
    *root = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (const auto window = bridge->window_node(id_)) {
        *root = static_cast<IRawElementProviderFragmentRoot*>(bridge->provider(*window));
        (*root)->AddRef();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** found) {
    *found = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    const auto at = bridge->to_window(id_, x, y);

    if (!at) {
        return S_OK;
    }

    const auto contains = [&](const a11y::node& candidate) {
        const rect& box = candidate.bounds;
        return at->x >= box.x && at->y >= box.y && at->x < box.x + box.width && at->y < box.y + box.height;
    };
    a11y::node_id deepest = id_;
    bool descended = true;

    while (descended) {
        descended = false;

        for (const a11y::node_id child : std::views::reverse(bridge->find(deepest)->children)) {
            if (contains(*bridge->find(child))) {
                deepest = child;
                descended = true;
                break;
            }
        }
    }

    *found = static_cast<IRawElementProviderFragment*>(bridge->provider(deepest));
    (*found)->AddRef();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetFocus(IRawElementProviderFragment** found) {
    *found = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    auto focus = bridge->tree().focus();

    if (focus) {
        if (const auto descendant = bridge->find(*focus)->active_descendant; descendant && bridge->find(*descendant)) {
            focus = descendant;
        }
    }

    if (focus && *focus != id_ && bridge->window_node(*focus) == id_) {
        *found = static_cast<IRawElementProviderFragment*>(bridge->provider(*focus));
        (*found)->AddRef();
    }

    return S_OK;
}

HRESULT node_provider::select(bool selecting) {
    auto* bridge = link_->bridge;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (target->disabled) {
        return UIA_E_ELEMENTNOTENABLED;
    }

    const auto container = bridge->selection_container(id_);

    if (container && bridge->find(*container)->selection && target->position && *target->position > 0) {
        bridge->request({
            .target = *container,
            .action = selecting ? a11y::action::select_item : a11y::action::deselect_item,
            .value = 0,
            .anchor = *target->position - 1,
        });
        return S_OK;
    }

    if (target->role == a11y::role::row) {
        return UIA_E_INVALIDOPERATION;
    }

    if (!selecting || !has_action(*target, a11y::action::click)) {
        return UIA_E_INVALIDOPERATION;
    }

    if (!is_item_selected(*target)) {
        bridge->request({.target = id_, .action = a11y::action::click, .value = 0});
    }

    return S_OK;
}

HRESULT node_provider::expand(bool expanding) {
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (!target->expanded || !has_action(*target, a11y::action::click) || target->disabled) {
        return UIA_E_INVALIDOPERATION;
    }

    if (*target->expanded != expanding) {
        link_->bridge->request({.target = id_, .action = a11y::action::click, .value = 0});
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetSelection(SAFEARRAY** selected) {
    *selected = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    std::vector<IRawElementProviderSimple*> items;
    std::vector<a11y::node_id> pending(bridge->find(id_)->children);

    while (!pending.empty()) {
        const a11y::node_id candidate = pending.back();
        pending.pop_back();
        const a11y::node& shown = *bridge->find(candidate);

        if (supports_selection_item(shown) && is_item_selected(shown)) {
            items.push_back(bridge->provider(candidate)->simple());
        }

        if (!supports_selection(shown)) {
            pending.insert(pending.end(), shown.children.rbegin(), shown.children.rend());
        }
    }

    *selected = provider_array(items);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetItem(int row, int column, IRawElementProviderSimple** item) {
    *item = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (row < 0 || column < 0) {
        return E_INVALIDARG;
    }

    if (const auto cell = bridge->tree().cell_at(id_, static_cast<std::size_t>(row), static_cast<std::size_t>(column))) {
        *item = bridge->provider(*cell)->simple();
        (*item)->AddRef();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::get_ContainingGrid(IRawElementProviderSimple** grid) {
    *grid = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (const auto table = bridge->tree().table_of(id_)) {
        *grid = bridge->provider(*table)->simple();
        (*grid)->AddRef();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetColumnHeaders(SAFEARRAY** headers) {
    *headers = nullptr;
    auto* bridge = link_->bridge;
    const a11y::node* target = node();

    if (!target) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    std::vector<IRawElementProviderSimple*> found;

    for (std::size_t column = 0; target->table && column < target->table->columns; ++column) {
        if (const auto header = bridge->tree().column_header(id_, column)) {
            found.push_back(bridge->provider(*header)->simple());
        }
    }

    *headers = provider_array(found);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE node_provider::GetColumnHeaderItems(SAFEARRAY** headers) {
    *headers = nullptr;
    auto* bridge = link_->bridge;

    if (!node()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    std::vector<IRawElementProviderSimple*> found;
    const auto table = bridge->tree().table_of(id_);
    const auto position = bridge->tree().cell_position(id_);

    if (table && position) {
        if (const auto header = bridge->tree().column_header(*table, position->second)) {
            found.push_back(bridge->provider(*header)->simple());
        }
    }

    *headers = provider_array(found);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE text_range::GetBoundingRectangles(SAFEARRAY** rectangles) {
    *rectangles = nullptr;
    const a11y::text_content* content = text();

    if (!content) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    const std::size_t start = clamped(start_);
    const std::size_t end = clamped(end_);
    std::vector<rect> found;

    for (const auto& line : content->lines) {
        if (start == end) {
            if (start >= line.start && start <= line.end && line.carets.size() == line.end - line.start + 1) {
                found.push_back({line.carets[start - line.start], line.bounds.y, 1, line.bounds.height});
                break;
            }

            continue;
        }

        const std::size_t from = std::max(start, line.start);
        const std::size_t to = std::min(end, line.end);

        if (from < to) {
            if (const auto box = a11y::range_bounds(*content, from, to)) {
                found.push_back(*box);
            }
        }
    }

    *rectangles = SafeArrayCreateVector(VT_R8, 0, static_cast<ULONG>(found.size() * 4));
    LONG index = 0;

    for (const rect& box : found) {
        const UiaRect screen = link_->bridge->to_screen(id_, box);

        for (double part : {screen.left, screen.top, screen.width, screen.height}) {
            SafeArrayPutElement(*rectangles, &index, &part);
            ++index;
        }
    }

    return S_OK;
}

uia_bridge::uia_bridge(std::function<a11y::tree_update()> build_tree) : build_tree_(std::move(build_tree)) {
    link_->bridge = this;
    current_bridge = this;
}

uia_bridge::~uia_bridge() {
    if (current_bridge == this) {
        current_bridge = nullptr;
    }

    link_->bridge = nullptr;

    for (const auto& [id, window] : windows_) {
        if (HWND hwnd = hwnd_of(window)) {
            UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);
        }
    }

    for (const auto& [id, provider] : providers_) {
        UiaDisconnectProvider(provider->simple());
        provider->Release();
    }

    if (requested_) {
        CloseHandle(requested_);
    }
}

std::optional<LRESULT> uia_bridge::answer(HWND window, WPARAM wparam, LPARAM lparam) {
    const auto attached = std::ranges::find_if(windows_, [window](const auto& entry) { return hwnd_of(entry.second) == window; });

    if (attached == windows_.end()) {
        return std::nullopt;
    }

    ensure_tree();

    if (!tree_.find(attached->first)) {
        return std::nullopt;
    }

    return UiaReturnRawElementProvider(window, wparam, lparam, provider(attached->first)->simple());
}

IRawElementProviderSimple* uia_bridge::provider_for_tests(a11y::node_id id) {
    ensure_tree();

    if (!tree_.find(id)) {
        return nullptr;
    }

    IRawElementProviderSimple* found = provider(id)->simple();
    found->AddRef();
    return found;
}

node_provider* uia_bridge::provider(a11y::node_id id) {
    auto& found = providers_[id];

    if (!found) {
        found = new node_provider(link_, id);
    }

    return found;
}

std::optional<a11y::node_id> uia_bridge::window_node(a11y::node_id id) const {
    for (std::optional<a11y::node_id> current = id; current; current = tree_.parent(*current)) {
        if (windows_.contains(*current)) {
            return current;
        }
    }

    return std::nullopt;
}

HWND uia_bridge::hwnd_for(a11y::node_id id) const {
    const auto window = window_node(id);
    return window ? hwnd_of(windows_.at(*window)) : nullptr;
}

float uia_bridge::scale_for(a11y::node_id id) const {
    HWND window = hwnd_for(id);
    const UINT dpi = window ? GetDpiForWindow(window) : 0;
    return dpi == 0 ? 1.0f : static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI;
}

UiaRect uia_bridge::to_screen(a11y::node_id id, rect bounds) const {
    HWND window = hwnd_for(id);
    POINT origin{0, 0};

    if (window) {
        ClientToScreen(window, &origin);
    }

    const double scale = scale_for(id);
    return {
        .left = origin.x + bounds.x * scale,
        .top = origin.y + bounds.y * scale,
        .width = bounds.width * scale,
        .height = bounds.height * scale,
    };
}

std::optional<point> uia_bridge::to_window(a11y::node_id id, double x, double y) const {
    HWND window = hwnd_for(id);

    if (!window) {
        return std::nullopt;
    }

    POINT origin{0, 0};
    ClientToScreen(window, &origin);
    const double scale = scale_for(id);
    return point{static_cast<float>((x - origin.x) / scale), static_cast<float>((y - origin.y) / scale)};
}

std::string uia_bridge::name_of(a11y::node_id id) const {
    const a11y::node* target = tree_.find(id);

    if (!target) {
        return {};
    }

    if (!target->name.empty()) {
        return target->name;
    }

    std::string joined;

    for (const a11y::node_id label : tree_.labelled_by(id)) {
        const a11y::node& shown = *tree_.find(label);
        const std::string& part = !shown.name.empty() ? shown.name : shown.text ? shown.text->value
                                                                                : shown.name;

        if (!part.empty()) {
            joined += joined.empty() ? part : " " + part;
        }
    }

    if (joined.empty() && target->role == a11y::role::label && target->text) {
        return target->text->value;
    }

    return joined;
}

std::optional<a11y::node_id> uia_bridge::selection_container(a11y::node_id id) const {
    for (auto current = tree_.parent(id); current; current = tree_.parent(*current)) {
        if (supports_selection(*tree_.find(*current))) {
            return current;
        }
    }

    return std::nullopt;
}

void uia_bridge::update(a11y::tree_update changes) {
    if (!active_) {
        return;
    }

    const auto events = tree_.apply(std::move(changes));

    if (UiaClientsAreListening()) {
        for (const auto& event : events) {
            raise(event);
        }
    }

    forget_removed();
}

void uia_bridge::forget_removed() {
    for (auto entry = providers_.begin(); entry != providers_.end();) {
        if (tree_.find(entry->first)) {
            ++entry;
            continue;
        }

        UiaDisconnectProvider(entry->second->simple());
        entry->second->Release();
        entry = providers_.erase(entry);
    }
}

void uia_bridge::raise(const a11y::tree_event& event) {
    const auto changed = [this](a11y::node_id id, PROPERTYID property, VARIANT now) {
        VARIANT before;
        VariantInit(&before);
        UiaRaiseAutomationPropertyChangedEvent(provider(id)->simple(), property, before, now);
        VariantClear(&now);
    };
    const auto event_on = [this](a11y::node_id id, EVENTID which) { UiaRaiseAutomationEvent(provider(id)->simple(), which); };

    if (const auto* child = std::get_if<a11y::child_change>(&event)) {
        if (!tree_.find(child->parent)) {
            return;
        }

        SAFEARRAY* runtime = nullptr;
        provider(child->parent)->GetRuntimeId(&runtime);
        std::vector<int> id;

        if (runtime) {
            LONG upper = -1;
            SafeArrayGetUBound(runtime, 1, &upper);

            for (LONG index = 0; index <= upper; ++index) {
                int part = 0;
                SafeArrayGetElement(runtime, &index, &part);
                id.push_back(part);
            }

            SafeArrayDestroy(runtime);
        }

        UiaRaiseStructureChangedEvent(provider(child->parent)->simple(), StructureChangeType_ChildrenInvalidated, id.data(), static_cast<int>(id.size()));
        return;
    }

    if (const auto* text = std::get_if<a11y::text_change>(&event)) {
        if (tree_.find(text->target)) {
            event_on(text->target, UIA_Text_TextChangedEventId);
        }

        return;
    }

    if (const auto* property = std::get_if<a11y::property_change>(&event)) {
        const a11y::node* target = tree_.find(property->target);

        if (!target) {
            return;
        }

        VARIANT now;
        VariantInit(&now);

        switch (property->property) {
        case a11y::property::password:
            set_bool(&now, target->password);
            changed(property->target, UIA_IsPasswordPropertyId, now);
            break;
        case a11y::property::name:
            set_string(&now, name_of(property->target));
            changed(property->target, UIA_NamePropertyId, now);
            break;
        case a11y::property::description:
            set_string(&now, target->description);
            changed(property->target, UIA_HelpTextPropertyId, now);
            break;
        case a11y::property::value:
            if (target->value) {
                now.vt = VT_R8;
                now.dblVal = target->value->current;
                changed(property->target, UIA_RangeValueValuePropertyId, now);
            } else if (!target->password) {
                set_string(&now, target->text ? target->text->value : target->value_text);
                changed(property->target, UIA_ValueValuePropertyId, now);
            }

            break;
        case a11y::property::caret:
        case a11y::property::selection:
            event_on(property->target, UIA_Text_TextSelectionChangedEventId);
            break;
        case a11y::property::active_descendant:
            // Screen readers follow the active descendant as the focus.
            if (target->active_descendant && tree_.focus() == property->target && tree_.find(*target->active_descendant)) {
                event_on(*target->active_descendant, UIA_AutomationFocusChangedEventId);
            }

            break;
        case a11y::property::announcement: {
            const BSTR text = SysAllocString(widen(target->announcement).c_str());
            const BSTR activity = SysAllocString(L"aqr.announcement");
            UiaRaiseNotificationEvent(provider(property->target)->simple(), NotificationKind_Other, NotificationProcessing_CurrentThenMostRecent, text, activity);
            SysFreeString(activity);
            SysFreeString(text);
            break;
        }
        default:
            break;
        }

        return;
    }

    const auto& state = std::get<a11y::state_change>(event);
    const a11y::node* target = tree_.find(state.target);

    if (!target) {
        return;
    }

    VARIANT now;
    VariantInit(&now);

    switch (state.state) {
    case a11y::state::focused:
        if (state.on) {
            const auto descendant = target->active_descendant;
            event_on(descendant && tree_.find(*descendant) ? *descendant : state.target, UIA_AutomationFocusChangedEventId);
        }

        break;
    case a11y::state::checked:
    case a11y::state::mixed:
        if (supports_toggle(*target)) {
            ToggleState toggled = ToggleState_Off;
            provider(state.target)->get_ToggleState(&toggled);
            set_int(&now, toggled);
            changed(state.target, UIA_ToggleToggleStatePropertyId, now);
        } else if (supports_selection_item(*target)) {
            set_bool(&now, is_item_selected(*target));
            changed(state.target, UIA_SelectionItemIsSelectedPropertyId, now);

            if (state.on) {
                event_on(state.target, UIA_SelectionItem_ElementSelectedEventId);
            }
        }

        break;
    case a11y::state::selected:
        set_bool(&now, state.on);
        changed(state.target, UIA_SelectionItemIsSelectedPropertyId, now);

        if (state.on) {
            event_on(state.target, UIA_SelectionItem_ElementSelectedEventId);
        }

        break;
    case a11y::state::expanded:
        set_int(&now, state.on ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
        changed(state.target, UIA_ExpandCollapseExpandCollapseStatePropertyId, now);
        break;
    case a11y::state::disabled:
        set_bool(&now, !state.on);
        changed(state.target, UIA_IsEnabledPropertyId, now);
        break;
    case a11y::state::invalid_entry:
        set_bool(&now, !state.on);
        changed(state.target, UIA_IsDataValidForFormPropertyId, now);
        break;
    case a11y::state::showing:
        if (target->role == a11y::role::tool_tip) {
            event_on(state.target, UIA_ToolTipOpenedEventId);
        }

        break;
    default:
        break;
    }
}

}

std::optional<std::intptr_t> answer_object_request(void* window, std::uintptr_t wparam, std::intptr_t lparam) {
    if (!current_bridge || static_cast<long>(lparam) != UiaRootObjectId) {
        return std::nullopt;
    }

    return current_bridge->answer(static_cast<HWND>(window), static_cast<WPARAM>(wparam), static_cast<LPARAM>(lparam));
}

std::expected<std::unique_ptr<accessibility_backend>, std::string> connect_accessibility(std::function<a11y::tree_update()> build_tree) {
    if (current_bridge) {
        return std::unexpected("Another accessibility bridge is serving the windows");
    }

    return std::make_unique<uia_bridge>(std::move(build_tree));
}

}

// Wine UIA clients do not expose provider patterns. Tests query the provider directly on the UI thread.
extern "C" void* aqr_test_uia_provider(std::uint64_t node) {
    return aqr::detail::current_bridge ? aqr::detail::current_bridge->provider_for_tests(node) : nullptr;
}
