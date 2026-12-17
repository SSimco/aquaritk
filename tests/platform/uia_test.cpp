#include <catch2/catch_test_macros.hpp>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <ole2.h>
#include <uiautomation.h>

import std;
import aqr.core;
import aqr.a11y;
import aqr.platform;
#include "display_fixture.hpp"

namespace {

struct uia_ids {
    aqr::a11y::node_id application = aqr::a11y::new_node_id();
    aqr::a11y::node_id window = aqr::a11y::new_node_id();
    aqr::a11y::node_id button = aqr::a11y::new_node_id();
    aqr::a11y::node_id checkbox = aqr::a11y::new_node_id();
    aqr::a11y::node_id slider = aqr::a11y::new_node_id();
    aqr::a11y::node_id field = aqr::a11y::new_node_id();
    aqr::a11y::node_id list = aqr::a11y::new_node_id();
    aqr::a11y::node_id apple = aqr::a11y::new_node_id();
    aqr::a11y::node_id pear = aqr::a11y::new_node_id();
};

aqr::a11y::tree_update uia_tree(const uia_ids& ids) {
    using namespace aqr::a11y;
    tree_update update{.nodes = {}, .root = ids.application, .focus = ids.button};
    const auto add = [&](node_id id, node value) { update.nodes.emplace_back(id, std::move(value)); };
    add(ids.application, {.role = role::application, .name = "uia test", .children = {ids.window}});
    add(ids.window, {.role = role::window, .name = "UIA window", .bounds = {0, 0, 300, 200}, .children = {ids.button, ids.checkbox, ids.slider, ids.field, ids.list}});
    add(ids.button, {.role = role::button, .name = "OK", .focusable = true, .bounds = {10, 10, 80, 24}, .actions = {action::click, action::focus}});
    add(ids.checkbox, {.role = role::checkbox, .name = "Bold", .checked = checked_state::checked, .bounds = {10, 40, 80, 24}, .actions = {action::click}});
    add(ids.slider, {.role = role::slider, .name = "Volume", .value = range_value{.current = 30, .min = 0, .max = 100, .step = 1}, .bounds = {10, 70, 120, 24}, .actions = {action::set_value}});
    add(ids.field, {
                       .role = role::text_box,
                       .name = "Name",
                       .bounds = {10, 100, 120, 24},
                       .actions = {action::replace_text, action::set_selection},
                       .text = text_content{.value = "hello world", .caret = 5, .selection_start = 5, .selection_end = 5, .words = {{0, 5}, {6, 11}}},
                   });
    add(ids.list, {.role = role::list_box, .name = "Fruit", .bounds = {150, 10, 100, 60}, .children = {ids.apple, ids.pear}});
    add(ids.apple, {.role = role::option, .name = "Apple", .bounds = {150, 10, 100, 20}, .actions = {action::click}, .selected = true});
    add(ids.pear, {.role = role::option, .name = "Pear", .bounds = {150, 30, 100, 20}, .actions = {action::click}, .selected = false});
    return update;
}

struct uia_findings {
    std::wstring window_name;
    std::vector<std::wstring> child_names;
    std::vector<int> child_types;
    std::wstring first_option;
    HRESULT failure = S_OK;
};

template <class Interface>
struct client_ptr {
    Interface* pointer = nullptr;

    client_ptr() = default;
    client_ptr(client_ptr&& other) noexcept : pointer(std::exchange(other.pointer, nullptr)) {}
    client_ptr& operator=(client_ptr&&) = delete;

    ~client_ptr() {
        if (pointer) {
            pointer->Release();
        }
    }

    Interface* operator->() const { return pointer; }
    Interface** put() { return &pointer; }
    void** put_void() { return reinterpret_cast<void**>(&pointer); }
};

std::wstring take(BSTR text) {
    std::wstring result = text ? text : L"";
    SysFreeString(text);
    return result;
}

void explore(HWND window, uia_findings& found) {
    client_ptr<IUIAutomation> automation;

    if (FAILED(found.failure = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), automation.put_void()))) {
        return;
    }

    client_ptr<IUIAutomationElement> root;

    if (FAILED(found.failure = automation->ElementFromHandle(window, root.put()))) {
        return;
    }

    BSTR name = nullptr;
    root->get_CurrentName(&name);
    found.window_name = take(name);

    client_ptr<IUIAutomationCondition> all;
    automation->CreateTrueCondition(all.put());
    client_ptr<IUIAutomationElementArray> children;

    if (FAILED(found.failure = root->FindAll(TreeScope_Children, all.pointer, children.put())) || !children.pointer) {
        return;
    }

    int count = 0;
    children->get_Length(&count);
    std::vector<IUIAutomationElement*> elements;

    for (int index = 0; index < count; ++index) {
        IUIAutomationElement* element = nullptr;
        children->GetElement(index, &element);
        CONTROLTYPEID type = 0;
        element->get_CurrentControlType(&type);

        if (type == UIA_TitleBarControlTypeId) {
            element->Release();
            continue;
        }

        elements.push_back(element);
        BSTR child_name = nullptr;
        element->get_CurrentName(&child_name);
        found.child_names.push_back(take(child_name));
        found.child_types.push_back(type);
    }

    if (elements.size() == 5) {
        client_ptr<IUIAutomationElementArray> options;

        if (SUCCEEDED(elements[4]->FindAll(TreeScope_Children, all.pointer, options.put())) && options.pointer) {
            client_ptr<IUIAutomationElement> apple;

            if (SUCCEEDED(options->GetElement(0, apple.put())) && apple.pointer) {
                BSTR option = nullptr;
                apple->get_CurrentName(&option);
                found.first_option = take(option);
            }
        }
    }

    for (auto* element : elements) {
        element->Release();
    }
}

}

TEST_CASE("uia.client", "[display]") {
    const auto display = test_display();
    const uia_ids ids;
    auto connected = aqr::detail::connect_accessibility([&ids] { return uia_tree(ids); });
    REQUIRE(connected.has_value());
    auto& backend = **connected;
    CHECK(!aqr::detail::connect_accessibility([&ids] { return uia_tree(ids); }).has_value());

    auto window = aqr::native_window::create(display, {.title = "UIA window", .size = {300, 200}});
    REQUIRE(window.has_value());
    backend.attach_window(ids.window, window->token());
    const HWND hwnd = static_cast<HWND>(std::get<aqr::win32_handles>(window->handles()).window);
    CHECK(!backend.active());

    // UIA calls providers on the window thread.
    uia_findings found;
    std::atomic<bool> done = false;
    std::jthread client([&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        explore(hwnd, found);
        CoUninitialize();
        done = true;
    });
    std::vector<aqr::a11y::action_request> requests;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

    while (!done && std::chrono::steady_clock::now() < deadline) {
        display.wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(10));
        REQUIRE(display.dispatch().has_value());
        std::ranges::move(backend.dispatch(), std::back_inserter(requests));
    }

    client.join();
    std::ranges::move(backend.dispatch(), std::back_inserter(requests));

    CHECK(found.failure == S_OK);
    CHECK(backend.active());
    CHECK(found.window_name == L"UIA window");
    CHECK(found.child_names == std::vector<std::wstring>{L"OK", L"Bold", L"Volume", L"Name", L"Fruit"});
    CHECK(found.child_types == std::vector<int>{UIA_ButtonControlTypeId, UIA_CheckBoxControlTypeId, UIA_SliderControlTypeId, UIA_EditControlTypeId, UIA_ListControlTypeId});
    CHECK(found.first_option == L"Apple");
    CHECK(requests.empty());

    auto changed = uia_tree(ids);
    std::get<1>(changed.nodes[2]).name = "Okay";
    std::get<1>(changed.nodes[2]).announcement = "Saved";
    changed.focus = ids.field;
    backend.update(std::move(changed));
    backend.detach_window(ids.window);
}

extern "C" void* aqr_test_uia_provider(std::uint64_t node);

namespace {

template <class Interface>
client_ptr<Interface> provider_of(aqr::a11y::node_id node) {
    client_ptr<Interface> result;
    auto* simple = static_cast<IRawElementProviderSimple*>(aqr_test_uia_provider(node));

    if (simple) {
        simple->QueryInterface(__uuidof(Interface), result.put_void());
        simple->Release();
    }

    return result;
}

template <class Interface>
client_ptr<Interface> pattern(aqr::a11y::node_id node, PATTERNID id) {
    client_ptr<Interface> result;
    const auto simple = provider_of<IRawElementProviderSimple>(node);
    IUnknown* found = nullptr;

    if (simple.pointer && SUCCEEDED(simple->GetPatternProvider(id, &found)) && found) {
        found->QueryInterface(__uuidof(Interface), result.put_void());
        found->Release();
    }

    return result;
}

bool supports(aqr::a11y::node_id node, PATTERNID id) {
    const auto simple = provider_of<IRawElementProviderSimple>(node);
    IUnknown* found = nullptr;
    const bool supported = simple.pointer && SUCCEEDED(simple->GetPatternProvider(id, &found)) && found;

    if (found) {
        found->Release();
    }

    return supported;
}

std::wstring range_text(ITextRangeProvider* range) {
    BSTR text = nullptr;
    range->GetText(-1, &text);
    return take(text);
}

}

// UIA can call a provider from inside the event loop's wait, so a queued action must wake the loop.
TEST_CASE("uia.requests_wake_the_loop", "[display]") {
    const auto display = test_display();
    const uia_ids ids;
    auto connected = aqr::detail::connect_accessibility([&ids] { return uia_tree(ids); });
    REQUIRE(connected.has_value());
    auto& backend = **connected;
    auto window = aqr::native_window::create(display, {.title = "UIA wake", .size = {300, 200}});
    REQUIRE(window.has_value());
    backend.attach_window(ids.window, window->token());

    const auto source = backend.source();
    REQUIRE(source.has_value());
    const auto* native = std::get_if<aqr::win32_wait_source>(&*source);
    REQUIRE(native);
    REQUIRE(native->handle);
    const auto signalled = [handle = static_cast<HANDLE>(native->handle)] { return WaitForSingleObject(handle, 0) == WAIT_OBJECT_0; };
    CHECK(!signalled());

    CHECK(pattern<IInvokeProvider>(ids.button, UIA_InvokePatternId)->Invoke() == S_OK);
    CHECK(signalled());

    const auto requests = backend.dispatch();
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].target == ids.button);
    CHECK(requests[0].action == aqr::a11y::action::click);
    CHECK(!signalled());
    backend.detach_window(ids.window);
}

TEST_CASE("uia.patterns", "[display]") {
    const auto display = test_display();
    const uia_ids ids;
    auto connected = aqr::detail::connect_accessibility([&ids] { return uia_tree(ids); });
    REQUIRE(connected.has_value());
    auto& backend = **connected;
    auto window = aqr::native_window::create(display, {.title = "UIA patterns", .size = {300, 200}});
    REQUIRE(window.has_value());
    backend.attach_window(ids.window, window->token());
    CHECK(!provider_of<IRawElementProviderSimple>(aqr::a11y::new_node_id()).pointer);

    CHECK(supports(ids.button, UIA_InvokePatternId));
    CHECK(!supports(ids.button, UIA_TogglePatternId));
    CHECK(supports(ids.checkbox, UIA_TogglePatternId));
    CHECK(!supports(ids.checkbox, UIA_InvokePatternId));
    CHECK(supports(ids.slider, UIA_RangeValuePatternId));
    CHECK(!supports(ids.slider, UIA_ValuePatternId));
    CHECK(supports(ids.field, UIA_ValuePatternId));
    CHECK(supports(ids.field, UIA_TextPatternId));
    CHECK(supports(ids.list, UIA_SelectionPatternId));
    CHECK(supports(ids.pear, UIA_SelectionItemPatternId));

    pattern<IInvokeProvider>(ids.button, UIA_InvokePatternId)->Invoke();

    const auto toggle = pattern<IToggleProvider>(ids.checkbox, UIA_TogglePatternId);
    ToggleState state = ToggleState_Off;
    toggle->get_ToggleState(&state);
    CHECK(state == ToggleState_On);
    toggle->Toggle();

    const auto range = pattern<IRangeValueProvider>(ids.slider, UIA_RangeValuePatternId);
    double current = 0;
    range->get_Value(&current);
    CHECK(current == 30);
    CHECK(range->SetValue(50) == S_OK);
    CHECK(range->SetValue(500) == E_INVALIDARG);

    const auto value = pattern<IValueProvider>(ids.field, UIA_ValuePatternId);
    BSTR shown = nullptr;
    value->get_Value(&shown);
    CHECK(take(shown) == L"hello world");
    value->SetValue(L"bye");

    const auto text = pattern<ITextProvider>(ids.field, UIA_TextPatternId);
    client_ptr<ITextRangeProvider> document;
    text->get_DocumentRange(document.put());
    CHECK(range_text(document.pointer) == L"hello world");
    client_ptr<ITextRangeProvider> word;
    document->Clone(word.put());
    word->MoveEndpointByRange(TextPatternRangeEndpoint_End, word.pointer, TextPatternRangeEndpoint_Start);
    word->ExpandToEnclosingUnit(TextUnit_Word);
    // As in Windows' own text controls, a word takes the spaces after it.
    CHECK(range_text(word.pointer) == L"hello ");
    int moved = 0;
    word->Move(TextUnit_Word, 1, &moved);
    CHECK(moved == 1);
    CHECK(range_text(word.pointer) == L"world");
    word->Select();

    const auto text2 = pattern<ITextProvider2>(ids.field, UIA_TextPattern2Id);
    REQUIRE(text2.pointer);
    BOOL focused = TRUE;
    client_ptr<ITextRangeProvider> caret;
    text2->GetCaretRange(&focused, caret.put());
    CHECK(!focused);
    REQUIRE(caret.pointer);
    client_ptr<ITextRangeProvider> caret_word;
    caret->Clone(caret_word.put());
    caret_word->ExpandToEnclosingUnit(TextUnit_Character);
    CHECK(range_text(caret_word.pointer) == L" ");

    SAFEARRAY* carets = nullptr;
    text->GetSelection(&carets);
    REQUIRE(carets);
    LONG last = -1;
    SafeArrayGetUBound(carets, 1, &last);
    CHECK(last == 0);
    SafeArrayDestroy(carets);

    const auto selection = pattern<ISelectionProvider>(ids.list, UIA_SelectionPatternId);
    SAFEARRAY* selected = nullptr;
    selection->GetSelection(&selected);
    REQUIRE(selected);
    SafeArrayGetUBound(selected, 1, &last);
    CHECK(last == 0);
    SafeArrayDestroy(selected);
    pattern<ISelectionItemProvider>(ids.pear, UIA_SelectionItemPatternId)->Select();
    pattern<ISelectionItemProvider>(ids.apple, UIA_SelectionItemPatternId)->Select();

    const auto fragment = provider_of<IRawElementProviderFragment>(ids.button);
    UiaRect bounds{};
    fragment->get_BoundingRectangle(&bounds);
    CHECK(bounds.width > 0);
    client_ptr<IRawElementProviderFragment> next;
    fragment->Navigate(NavigateDirection_NextSibling, next.put());
    REQUIRE(next.pointer);
    client_ptr<IRawElementProviderFragment> parent;
    fragment->Navigate(NavigateDirection_Parent, parent.put());
    REQUIRE(parent.pointer);
    client_ptr<IRawElementProviderFragment> above;
    parent->Navigate(NavigateDirection_Parent, above.put());
    CHECK(!above.pointer);

    const auto requests = backend.dispatch();
    const auto asked = [&](aqr::a11y::node_id target, aqr::a11y::action action) {
        return std::ranges::any_of(requests, [&](const auto& request) { return request.target == target && request.action == action; });
    };
    CHECK(asked(ids.button, aqr::a11y::action::click));
    CHECK(asked(ids.checkbox, aqr::a11y::action::click));
    CHECK(asked(ids.pear, aqr::a11y::action::click));
    CHECK(!asked(ids.apple, aqr::a11y::action::click));
    CHECK(std::ranges::count_if(requests, [&](const auto& request) { return request.target == ids.slider; }) == 1);
    CHECK(std::ranges::any_of(requests, [&](const auto& request) {
        return request.target == ids.slider && request.action == aqr::a11y::action::set_value && request.value == 50;
    }));
    CHECK(std::ranges::any_of(requests, [&](const auto& request) {
        return request.target == ids.field && request.action == aqr::a11y::action::replace_text && request.anchor == 0 && request.caret == 11 &&
               request.text == "bye";
    }));
    CHECK(std::ranges::any_of(requests, [&](const auto& request) {
        return request.target == ids.field && request.action == aqr::a11y::action::set_selection && request.anchor == 6 && request.caret == 11;
    }));

    const auto removed = provider_of<IRawElementProviderSimple>(ids.pear);
    auto pruned = uia_tree(ids);
    std::get<1>(pruned.nodes[6]).children = {ids.apple};
    backend.update(std::move(pruned));
    VARIANT name;
    VariantInit(&name);
    CHECK(removed->GetPropertyValue(UIA_NamePropertyId, &name) == static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE));
    backend.detach_window(ids.window);
}

TEST_CASE("uia.password", "[display]") {
    const auto display = test_display();
    const uia_ids ids;
    const auto password_tree = [&] {
        auto update = uia_tree(ids);

        for (auto& [id, node] : update.nodes) {
            if (id == ids.field) {
                node.password = true;
                node.text = aqr::a11y::text_content{.value = "\u2022\u2022\u2022"};
            }
        }

        return update;
    };
    auto connected = aqr::detail::connect_accessibility(password_tree);
    REQUIRE(connected.has_value());
    auto window = aqr::native_window::create(display, {.title = "Password accessibility"});
    REQUIRE(window.has_value());
    auto& backend = **connected;
    backend.attach_window(ids.window, window->token());
    const auto provider = provider_of<IRawElementProviderSimple>(ids.field);
    REQUIRE(provider.pointer);
    VARIANT property;
    VariantInit(&property);
    CHECK(provider->GetPropertyValue(UIA_IsPasswordPropertyId, &property) == S_OK);
    CHECK(property.vt == VT_BOOL);
    CHECK(property.boolVal == VARIANT_TRUE);
    VariantClear(&property);
    CHECK(provider->GetPropertyValue(UIA_ValueValuePropertyId, &property) == E_ACCESSDENIED);
    VariantClear(&property);

    const auto value = pattern<IValueProvider>(ids.field, UIA_ValuePatternId);
    REQUIRE(value.pointer);
    BSTR secret = nullptr;
    CHECK(value->get_Value(&secret) == E_ACCESSDENIED);
    CHECK(secret == nullptr);
    CHECK(value->SetValue(L"new") == S_OK);
    const auto requests = backend.dispatch();
    CHECK(std::ranges::any_of(requests, [&](const auto& request) {
        return request.target == ids.field && request.action == aqr::a11y::action::replace_text && request.text == "new";
    }));

    const auto text = pattern<ITextProvider>(ids.field, UIA_TextPatternId);
    REQUIRE(text.pointer);
    client_ptr<ITextRangeProvider> document;
    CHECK(text->get_DocumentRange(document.put()) == S_OK);
    REQUIRE(document.pointer);
    CHECK(range_text(document.pointer) == L"\u2022\u2022\u2022");
    backend.detach_window(ids.window);
}
