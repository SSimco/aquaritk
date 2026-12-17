module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE

#ifdef __MINGW32__
// mingw-w64's windows.foundation.h specializes both IReference<BYTE> and IReference<boolean>,
// which are the same type, unsigned char. Skip the second; nothing here uses it.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif

#include <windows.h>

#include <appmodel.h>
#include <bcrypt.h>
#include <roapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <unknwn.h>
#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>
#include <winstring.h>
#include <wrl/client.h>

#include <propkey.h>

#if __has_include(<notificationactivationcallback.h>)
#include <notificationactivationcallback.h>
#else
struct NOTIFICATION_USER_INPUT_DATA;

struct INotificationActivationCallback : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Activate(LPCWSTR app, LPCWSTR arguments, const NOTIFICATION_USER_INPUT_DATA* input, ULONG input_count) = 0;
};

__CRT_UUID_DECL(INotificationActivationCallback, 0x53e31837, 0x6600, 0x4a81, 0x93, 0x95, 0x75, 0xcf, 0xfe, 0x74, 0x6f, 0x94)
#endif

module aqr.platform;

import std;
import aqr.core;
import :standard_paths;

namespace aqr::detail {

namespace {

using namespace ABI::Windows::UI::Notifications;
using ABI::Windows::Data::Xml::Dom::IXmlDocument;
using ABI::Windows::Data::Xml::Dom::IXmlDocumentIO;
using Microsoft::WRL::ComPtr;

constexpr log_category toast_log{"aqr.platform.notifications"};
constexpr wchar_t toast_group[] = L"AquariTK";

class runtime_string {
public:
    runtime_string() = default;
    runtime_string(const runtime_string&) = delete;
    runtime_string& operator=(const runtime_string&) = delete;
    ~runtime_string() { WindowsDeleteString(value_); }

    HRESULT assign(std::wstring_view text) noexcept {
        if (text.size() > std::numeric_limits<UINT32>::max()) {
            return E_INVALIDARG;
        }

        HSTRING next = nullptr;
        const HRESULT status = WindowsCreateString(text.data(), static_cast<UINT32>(text.size()), &next);

        if (SUCCEEDED(status)) {
            WindowsDeleteString(std::exchange(value_, next));
        }

        return status;
    }

    HSTRING get() const { return value_; }

private:
    HSTRING value_ = nullptr;
};

template <class Interface>
HRESULT activation_factory(std::wstring_view name, ComPtr<Interface>& factory) {
    runtime_string class_id;
    const HRESULT status = class_id.assign(name);
    return FAILED(status) ? status : RoGetActivationFactory(class_id.get(), IID_PPV_ARGS(factory.GetAddressOf()));
}

std::expected<std::wstring, HRESULT> wide_utf8(std::string_view text) {
    if (text.empty()) {
        return std::wstring();
    }

    if (text.size() > INT_MAX) {
        return std::unexpected(E_INVALIDARG);
    }

    const auto length = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);

    if (!count) {
        return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
    }

    std::wstring result(static_cast<std::size_t>(count), L'\0');

    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), count)) {
        return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
    }

    return result;
}

std::string utf8_text(std::wstring_view text) {
    if (text.empty() || text.size() > INT_MAX) {
        return {};
    }

    const auto length = static_cast<int>(text.size());
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(count), '\0');

    if (count && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, result.data(), count, nullptr, nullptr)) {
        return {};
    }

    return result;
}

std::string error_message(HRESULT status) {
    const auto code = HRESULT_FACILITY(status) == FACILITY_WIN32 ? HRESULT_CODE(status) : status;
    return std::format("{} (0x{:08X})", std::system_category().message(code), static_cast<std::uint32_t>(status));
}

std::optional<GUID> activator_id(std::string_view app_id) {
    constexpr std::array<UCHAR, 16> name_space{
        0x6b,
        0xa7,
        0xb8,
        0x11,
        0x9d,
        0xad,
        0x11,
        0xd1,
        0x80,
        0xb4,
        0x00,
        0xc0,
        0x4f,
        0xd4,
        0x30,
        0xc8,
    };
    std::vector<UCHAR> name(name_space.begin(), name_space.end());
    constexpr std::string_view prefix = "urn:aquaritk:win32:toast-activator:";
    name.insert(name.end(), prefix.begin(), prefix.end());
    name.insert(name.end(), app_id.begin(), app_id.end());
    BCRYPT_ALG_HANDLE algorithm = nullptr;

    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0) != 0) {
        return std::nullopt;
    }

    std::array<UCHAR, 20> hash{};
    const auto status = BCryptHash(algorithm, nullptr, 0, name.data(), static_cast<ULONG>(name.size()), hash.data(), static_cast<ULONG>(hash.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);

    if (status != 0) {
        return std::nullopt;
    }

    hash[6] = (hash[6] & 0x0f) | 0x50;
    hash[8] = (hash[8] & 0x3f) | 0x80;
    const auto id = std::format("{:02x}{:02x}{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}", hash[0], hash[1], hash[2], hash[3], hash[4], hash[5], hash[6], hash[7], hash[8], hash[9], hash[10], hash[11], hash[12], hash[13], hash[14], hash[15]);
    const std::wstring wide = L"{" + std::wstring(id.begin(), id.end()) + L"}";
    GUID result{};

    if (FAILED(CLSIDFromString(wide.c_str(), &result))) {
        return std::nullopt;
    }

    return result;
}

std::wstring guid_text(const GUID& value) {
    std::array<wchar_t, 39> text{};
    StringFromGUID2(value, text.data(), static_cast<int>(text.size()));
    return text.data();
}

std::wstring registry_text(HKEY hive, const std::wstring& key, const wchar_t* name) {
    constexpr DWORD types = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    DWORD bytes = 0;

    if (RegGetValueW(hive, key.c_str(), name, types, nullptr, nullptr, &bytes) != ERROR_SUCCESS) {
        return {};
    }

    if (bytes == 0 || bytes % sizeof(wchar_t) != 0) {
        return {};
    }

    std::wstring value(bytes / sizeof(wchar_t), L'\0');

    if (RegGetValueW(hive, key.c_str(), name, types, nullptr, value.data(), &bytes) != ERROR_SUCCESS) {
        return {};
    }

    if (const auto end = value.find(L'\0'); end != std::wstring::npos) {
        value.resize(end);
    }

    return value;
}

LONG set_registry_text(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

std::wstring notification_shortcut(const std::wstring& app) {
    std::array<wchar_t, MAX_PATH> programs{};

    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, SHGFP_TYPE_CURRENT, programs.data()))) {
        return {};
    }

    return (std::filesystem::path(programs.data()) / (app + L".lnk")).wstring();
}

HRESULT install_notification_shortcut(const std::wstring& path, const std::wstring& app, const GUID& activator, const std::wstring& executable) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    ComPtr<IPropertyStore> properties;
    HRESULT status = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.GetAddressOf()));

    if (FAILED(status) || FAILED(status = link.As(&file)) || FAILED(status = link.As(&properties))) {
        return status;
    }

    const bool existing = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;

    if (existing) {
        if (FAILED(status = file->Load(path.c_str(), STGM_READWRITE))) {
            return status;
        }

        PROPVARIANT app_id{};
        PROPVARIANT clsid{};
        const HRESULT read_app = properties->GetValue(PKEY_AppUserModel_ID, &app_id);
        const HRESULT read_clsid = properties->GetValue(PKEY_AppUserModel_ToastActivatorCLSID, &clsid);
        const bool same_app = SUCCEEDED(read_app) && app_id.vt == VT_LPWSTR && app_id.pwszVal && app == app_id.pwszVal;
        const bool same_activator = SUCCEEDED(read_clsid) && clsid.vt == VT_CLSID && clsid.puuid && *clsid.puuid == activator;
        PropVariantClear(&app_id);
        PropVariantClear(&clsid);

        if (!same_app || !same_activator) {
            return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
        }

        std::array<wchar_t, MAX_PATH> target{};

        if (SUCCEEDED(link->GetPath(target.data(), static_cast<int>(target.size()), nullptr, SLGP_RAWPATH)) &&
            _wcsicmp(executable.c_str(), target.data()) == 0) {
            return S_OK;
        }
    }

    const auto directory = std::filesystem::path(executable).parent_path();

    PROPVARIANT app_id{};
    app_id.vt = VT_LPWSTR;
    app_id.pwszVal = const_cast<wchar_t*>(app.c_str());
    PROPVARIANT clsid{};
    clsid.vt = VT_CLSID;
    clsid.puuid = const_cast<GUID*>(&activator);

    if (FAILED(status = link->SetPath(executable.c_str())) || FAILED(status = link->SetWorkingDirectory(directory.c_str())) ||
        FAILED(status = properties->SetValue(PKEY_AppUserModel_ID, app_id)) || FAILED(status = properties->SetValue(PKEY_AppUserModel_ToastActivatorCLSID, clsid)) ||
        FAILED(status = properties->Commit()) || FAILED(status = file->Save(path.c_str(), TRUE))) {
        return status;
    }

    SHChangeNotify(existing ? SHCNE_UPDATEITEM : SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, path.c_str(), nullptr);
    return S_OK;
}

std::expected<void, std::string> register_notification_app(const std::wstring& app, const GUID& activator) {
    constexpr wchar_t managed[] = L"AquariTK.Command";
    const auto clsid = guid_text(activator);
    const std::wstring server = L"CLSID\\" + clsid + L"\\LocalServer32";
    const std::wstring user_server = L"Software\\Classes\\" + server;
    const auto installed = registry_text(HKEY_CLASSES_ROOT, server, nullptr);
    const auto previous = registry_text(HKEY_CURRENT_USER, user_server, managed);
    const bool own_server = !installed.empty() && installed == previous &&
                            installed == registry_text(HKEY_CURRENT_USER, user_server, nullptr);

    if (!installed.empty() && !own_server) {
        return {};
    }

    UINT32 package_length = 0;

    if (GetCurrentPackageFullName(&package_length, nullptr) != APPMODEL_ERROR_NO_PACKAGE) {
        if (installed.empty()) {
            return std::unexpected("The package has no registered Windows toast activator");
        }

        return {};
    }

    const std::wstring identity = L"Software\\Classes\\AppUserModelId\\" + app;
    const auto custom = registry_text(HKEY_CURRENT_USER, identity, L"CustomActivator");
    GUID registered{};

    if (!custom.empty() && (FAILED(CLSIDFromString(custom.c_str(), &registered)) || registered != activator)) {
        return std::unexpected("The Windows notification app ID already belongs to another activator");
    }

    const auto executable = process_executable_path();

    if (executable.empty()) {
        return std::unexpected("Can't locate the executable for Windows toast activation");
    }

    if (registry_text(HKEY_CURRENT_USER, identity, L"DisplayName").empty()) {
        const auto name = executable.stem().wstring();
        const LONG status = set_registry_text(identity, L"DisplayName", name.empty() ? app : name);

        if (status != ERROR_SUCCESS) {
            return std::unexpected("Can't register the Windows notification app name: " + std::system_category().message(status));
        }
    }

    const std::wstring launch = L"\"" + executable.native() + L"\"";

    if (installed != launch) {
        if (const LONG status = set_registry_text(user_server, managed, launch); status != ERROR_SUCCESS) {
            return std::unexpected("Can't record the Windows toast activator owner: " + std::system_category().message(status));
        }

        if (const LONG status = set_registry_text(user_server, nullptr, launch); status != ERROR_SUCCESS) {
            if (previous.empty()) {
                RegDeleteKeyValueW(HKEY_CURRENT_USER, user_server.c_str(), managed);
            } else {
                set_registry_text(user_server, managed, previous);
            }

            return std::unexpected("Can't register the Windows toast activator: " + std::system_category().message(status));
        }
    }

    if (custom.empty()) {
        const LONG status = set_registry_text(identity, L"CustomActivator", clsid);

        if (status != ERROR_SUCCESS) {
            return std::unexpected("Can't associate the Windows toast activator with the app: " + std::system_category().message(status));
        }
    }

    const auto shortcut = notification_shortcut(app);

    if (shortcut.empty()) {
        return std::unexpected("Can't locate the Start menu for Windows notifications");
    }

    if (const HRESULT status = install_notification_shortcut(shortcut, app, activator, executable); FAILED(status)) {
        return std::unexpected("Can't install the Windows notification shortcut: " + error_message(status));
    }

    return {};
}

std::wstring action_key(const GUID& id) {
    return L"Software\\AquariTK\\Notifications\\" + guid_text(id);
}

std::string saved_actions(const std::wstring& key, const std::wstring& tag) {
    DWORD size = 0;

    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), tag.c_str(), RRF_RT_REG_BINARY, nullptr, nullptr, &size) != ERROR_SUCCESS || size > 1024 * 1024) {
        return {};
    }

    std::string value(size, '\0');

    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), tag.c_str(), RRF_RT_REG_BINARY, nullptr, value.data(), &size) != ERROR_SUCCESS) {
        return {};
    }

    value.resize(size);
    return value;
}

bool save_actions(const std::wstring& key, const std::wstring& tag, std::string_view actions) {
    if (actions.empty()) {
        const LONG status = RegDeleteKeyValueW(HKEY_CURRENT_USER, key.c_str(), tag.c_str());
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }

    if (actions.size() > 1024 * 1024) {
        return false;
    }

    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), tag.c_str(), REG_BINARY, actions.data(), static_cast<DWORD>(actions.size())) == ERROR_SUCCESS;
}

std::optional<app_action> activated_action(const std::wstring& key, std::wstring_view arguments) {
    const std::string text = utf8_text(arguments);
    auto parts = text | std::views::split(':');
    std::vector<std::string_view> fields;

    for (const auto part : parts) {
        fields.emplace_back(part.begin(), part.end());
    }

    if (fields.size() != 3 || !fields[0].starts_with("aqr-") || fields[0].size() > 64 || fields[2].size() != 1 || fields[2][0] < '0' || fields[2][0] > '5') {
        return std::nullopt;
    }

    const auto tag = wide_utf8(fields[0]);

    if (!tag) {
        return std::nullopt;
    }

    std::istringstream input(saved_actions(key, *tag));
    std::string generation;
    input >> generation;

    if (generation != fields[1]) {
        return std::nullopt;
    }

    const int slot = fields[2][0] - '0';
    app_action action;

    for (int index = 0; index <= slot; ++index) {
        if (!(input >> std::quoted(action.name) >> std::quoted(action.parameter))) {
            return std::nullopt;
        }
    }

    return action.name.empty() ? std::nullopt : std::optional(std::move(action));
}

std::filesystem::path notification_image_path(const GUID& activator, std::wstring_view generation) {
    std::array<wchar_t, MAX_PATH> local{};

    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local.data()))) {
        return {};
    }

    return std::filesystem::path(local.data()) / "AquariTK" / "Notifications" / guid_text(activator) / (std::wstring(generation) + L".png");
}

void remove_notification_image(const GUID& activator, std::string_view actions) {
    std::istringstream input{std::string(actions)};
    std::string generation;
    input >> generation;
    const auto wide = wide_utf8(generation);
    GUID parsed{};

    if (!generation.empty() && wide && SUCCEEDED(CLSIDFromString(wide->c_str(), &parsed))) {
        std::error_code error;
        std::filesystem::remove(notification_image_path(activator, *wide), error);
    }
}

std::string store_notification_image(const GUID& activator, std::wstring_view generation, const notification_image& image) {
    if (image.png.empty()) {
        return {};
    }

    const auto path = notification_image_path(activator, generation);

    if (path.empty()) {
        return {};
    }

    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);

    if (error) {
        return {};
    }

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(image.png.data()), static_cast<std::streamsize>(image.png.size()));
    file.close();
    std::array<wchar_t, 32768> uri{};
    DWORD size = static_cast<DWORD>(uri.size());

    if (!file || FAILED(UrlCreateFromPathW(path.c_str(), uri.data(), &size, 0))) {
        std::filesystem::remove(path, error);
        return {};
    }

    return utf8_text(uri.data());
}

HRESULT prepare_toast(std::string_view xml, std::wstring_view tag, notification_priority priority, ComPtr<IToastNotification>& notification) {
    const auto wide_xml = wide_utf8(xml);

    if (!wide_xml) {
        return wide_xml.error();
    }

    runtime_string class_id, markup, native_tag, group;
    ComPtr<IInspectable> instance;
    ComPtr<IXmlDocument> document;
    ComPtr<IXmlDocumentIO> reader;
    ComPtr<IToastNotificationFactory> factory;
    ComPtr<IToastNotification2> options;
    HRESULT status = class_id.assign(RuntimeClass_Windows_Data_Xml_Dom_XmlDocument);

    if (FAILED(status) || FAILED(status = markup.assign(*wide_xml)) || FAILED(status = native_tag.assign(tag)) || FAILED(status = group.assign(toast_group)) ||
        FAILED(status = RoActivateInstance(class_id.get(), instance.GetAddressOf())) || FAILED(status = instance.As(&reader)) ||
        FAILED(status = reader->LoadXml(markup.get())) || FAILED(status = instance.As(&document)) ||
        FAILED(status = activation_factory(RuntimeClass_Windows_UI_Notifications_ToastNotification, factory)) ||
        FAILED(status = factory->CreateToastNotification(document.Get(), notification.GetAddressOf())) || FAILED(status = notification.As(&options)) ||
        FAILED(status = options->put_Tag(native_tag.get())) || FAILED(status = options->put_Group(group.get())) ||
        FAILED(status = options->put_SuppressPopup(priority == notification_priority::low))) {
        return status;
    }

    if (priority == notification_priority::high || priority == notification_priority::urgent) {
        ComPtr<IToastNotification4> priority_options;
        status = notification.As(&priority_options);
        return FAILED(status) ? status : priority_options->put_Priority(ToastNotificationPriority_High);
    }

    return S_OK;
}

class win32_notifications final : public notification_backend {
public:
    explicit win32_notifications(GUID id) : id_(id), key_(action_key(id)) {}

    ~win32_notifications() override {
        notifier_.Reset();

        if (apartment_) {
            RoUninitialize();
        }
    }

    std::expected<void, std::string> start(const std::wstring& app) {
        HRESULT status = RoInitialize(RO_INIT_SINGLETHREADED);

        if (FAILED(status)) {
            return std::unexpected(error_message(status));
        }

        apartment_ = true;

        if (auto registration = register_notification_app(app, id_); !registration) {
            return registration;
        }

        ComPtr<IToastNotificationManagerStatics> manager;

        if (FAILED(status = app_.assign(app)) || FAILED(status = activation_factory(RuntimeClass_Windows_UI_Notifications_ToastNotificationManager, manager)) ||
            FAILED(status = manager->CreateToastNotifierWithId(app_.get(), notifier_.GetAddressOf()))) {
            return std::unexpected(error_message(status));
        }

        NotificationSetting setting{};
        status = notifier_->get_Setting(&setting);

        // Windows may wait for the first Show call to create a notification settings entry.
        if (FAILED(status) && status != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            return std::unexpected(error_message(status));
        }

        if (SUCCEEDED(status) && setting != NotificationSetting_Enabled) {
            return std::unexpected("Windows notifications are disabled for the application");
        }

        return {};
    }

    void show(const std::string& id, const notification_content& content) override {
        if (const HRESULT status = show_toast(id, content); FAILED(status)) {
            log_warning(toast_log, "Can't show a Windows notification: {}", error_message(status));
        }
    }

    void close(const std::string& id) override {
        if (const HRESULT status = close_toast(id); FAILED(status)) {
            log_warning(toast_log, "Can't close a Windows notification: {}", error_message(status));
        }
    }

    std::optional<wait_source> source() const override { return std::nullopt; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }
    std::vector<notification_event> dispatch() override { return {}; }

private:
    HRESULT close_toast(const std::string& id) {
        const auto tag = wide_utf8(id);

        if (!tag) {
            return tag.error();
        }

        const auto previous = saved_actions(key_, *tag);
        save_actions(key_, *tag, {});
        runtime_string native_tag, group;
        ComPtr<IToastNotificationManagerStatics2> manager;
        ComPtr<IToastNotificationHistory> history;
        HRESULT status = native_tag.assign(*tag);

        if (FAILED(status) || FAILED(status = group.assign(toast_group)) ||
            FAILED(status = activation_factory(RuntimeClass_Windows_UI_Notifications_ToastNotificationManager, manager)) ||
            FAILED(status = manager->get_History(history.GetAddressOf())) || FAILED(status = history->RemoveGroupedTagWithId(native_tag.get(), group.get(), app_.get()))) {
            return status;
        }

        remove_notification_image(id_, previous);
        return S_OK;
    }

    HRESULT show_toast(const std::string& id, const notification_content& content) {
        GUID generation_id{};
        HRESULT status = CoCreateGuid(&generation_id);

        if (FAILED(status)) {
            return status;
        }

        const auto tag = wide_utf8(id);

        if (!tag) {
            return tag.error();
        }

        const auto generation = guid_text(generation_id);
        const auto generation_text = utf8_text(generation);
        const std::string token = id + ":" + generation_text + ":";
        const auto launch = content.activate ? std::format(" launch=\"{}0\"", token) : std::string();
        const auto image = store_notification_image(id_, generation, content.image);
        const std::string picture = image.empty() ? std::string() : std::format("<image src=\"{}\"/>", escape_notification_markup(image));
        const std::string body = content.body.empty() ? std::string() : std::format("<text>{}</text>", escape_notification_markup(content.body));
        std::string xml = std::format("<toast{}><visual><binding template=\"ToastGeneric\"><text>{}</text>{}{}</binding></visual>", launch, escape_notification_markup(content.title), body, picture);
        std::ostringstream actions;
        const auto primary = content.activate.value_or(app_action{});
        actions << generation_text << '\n'
                << std::quoted(primary.name) << ' ' << std::quoted(primary.parameter) << '\n';

        if (!content.buttons.empty()) {
            xml += "<actions>";

            for (std::size_t index = 0; index < std::min<std::size_t>(5, content.buttons.size()); ++index) {
                const auto& button = content.buttons[index];
                xml += std::format("<action content=\"{}\" arguments=\"{}{}\" activationType=\"foreground\"/>", escape_notification_markup(button.label), token, index + 1);
                actions << std::quoted(button.action.name) << ' ' << std::quoted(button.action.parameter) << '\n';
            }

            xml += "</actions>";
        }

        xml += "</toast>";
        const auto record = std::move(actions).str();
        const auto previous = saved_actions(key_, *tag);
        ComPtr<IToastNotification> notification;
        status = prepare_toast(xml, *tag, content.priority, notification);

        if (FAILED(status) || !save_actions(key_, *tag, record)) {
            remove_notification_image(id_, record);
            return FAILED(status) ? status : E_FAIL;
        }

        if (FAILED(status = notifier_->Show(notification.Get()))) {
            save_actions(key_, *tag, previous);
            remove_notification_image(id_, record);
            return status;
        }

        remove_notification_image(id_, previous);
        return S_OK;
    }

    runtime_string app_;
    GUID id_;
    std::wstring key_;
    bool apartment_ = false;
    ComPtr<IToastNotifier> notifier_;
};

struct activation_argument {
    std::unique_ptr<wchar_t[]> text;
    std::size_t size = 0;
    std::unique_ptr<activation_argument> next;
};

struct activation_queue {
    explicit activation_queue(std::wstring app) : app(std::move(app)) {}

    ~activation_queue() {
        while (arguments) {
            auto current = std::move(arguments);
            arguments = std::move(current->next);
        }

        if (ready) {
            CloseHandle(ready);
        }
    }

    const std::wstring app;
    HANDLE ready = nullptr;
    SRWLOCK mutex = SRWLOCK_INIT;
    std::unique_ptr<activation_argument> arguments;
    activation_argument* last = nullptr;
};

template <class Derived, class Interface>
class activation_object : public Interface {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) noexcept override {
        if (!object) {
            return E_POINTER;
        }

        *object = nullptr;

        if (id != __uuidof(IUnknown) && id != __uuidof(Interface)) {
            return E_NOINTERFACE;
        }

        *object = static_cast<Interface*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() noexcept override {
        const ULONG left = --references_;

        if (!left) {
            delete static_cast<Derived*>(this);
        }

        return left;
    }

private:
    std::atomic<ULONG> references_ = 1;
};

struct activator final : activation_object<activator, INotificationActivationCallback> {
    explicit activator(const std::shared_ptr<activation_queue>& queue) noexcept : queue_(queue) {}

    HRESULT STDMETHODCALLTYPE Activate(LPCWSTR app, LPCWSTR arguments, const NOTIFICATION_USER_INPUT_DATA*, ULONG) noexcept override {
        if (!app || queue_->app != app || !arguments || !*arguments) {
            return S_OK;
        }

        const auto length = std::wcslen(arguments);
        std::unique_ptr<activation_argument> entry(new (std::nothrow) activation_argument);

        if (!entry || length > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(wchar_t)) {
            return E_OUTOFMEMORY;
        }

        entry->text.reset(new (std::nothrow) wchar_t[length]);

        if (!entry->text) {
            return E_OUTOFMEMORY;
        }

        std::copy_n(arguments, length, entry->text.get());
        entry->size = length;

        AcquireSRWLockExclusive(&queue_->mutex);
        const HRESULT status = SetEvent(queue_->ready) ? S_OK : HRESULT_FROM_WIN32(GetLastError());

        if (SUCCEEDED(status)) {
            auto& tail = queue_->last ? queue_->last->next : queue_->arguments;
            queue_->last = entry.get();
            tail = std::move(entry);
        }

        ReleaseSRWLockExclusive(&queue_->mutex);
        return status;
    }

private:
    std::shared_ptr<activation_queue> queue_;
};

struct activator_factory final : activation_object<activator_factory, IClassFactory> {
    explicit activator_factory(const std::shared_ptr<activation_queue>& queue) noexcept : queue_(queue) {}

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** object) noexcept override {
        if (!object) {
            return E_POINTER;
        }

        *object = nullptr;

        if (outer) {
            return CLASS_E_NOAGGREGATION;
        }

        ComPtr<activator> instance;
        instance.Attach(new (std::nothrow) activator(queue_));
        return instance ? instance->QueryInterface(id, object) : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }

private:
    std::shared_ptr<activation_queue> queue_;
};

class win32_app_actions final : public app_action_backend {
public:
    win32_app_actions(const GUID& id, std::wstring app) : key_(action_key(id)), queue_(std::make_shared<activation_queue>(std::move(app))) {}

    HRESULT start(const GUID& id) {
        queue_->ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);

        if (!queue_->ready) {
            return HRESULT_FROM_WIN32(GetLastError());
        }

        ComPtr<activator_factory> factory;
        factory.Attach(new (std::nothrow) activator_factory(queue_));
        return factory ? CoRegisterClassObject(id, factory.Get(), CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &registration_) : E_OUTOFMEMORY;
    }

    ~win32_app_actions() override {
        if (registration_) {
            CoRevokeClassObject(registration_);
        }
    }

    std::optional<wait_source> source() const override { return win32_wait_source{.handle = queue_->ready}; }
    std::optional<std::chrono::steady_clock::time_point> deadline() const override { return std::nullopt; }

    std::vector<app_action> dispatch() override {
        AcquireSRWLockExclusive(&queue_->mutex);
        auto pending = std::move(queue_->arguments);
        queue_->last = nullptr;
        ResetEvent(queue_->ready);
        ReleaseSRWLockExclusive(&queue_->mutex);

        std::vector<app_action> actions;

        while (pending) {
            auto entry = std::move(pending);
            pending = std::move(entry->next);

            if (auto action = activated_action(key_, {entry->text.get(), entry->size})) {
                actions.push_back(*std::move(action));
            }
        }

        return actions;
    }

private:
    std::wstring key_;
    std::shared_ptr<activation_queue> queue_;
    DWORD registration_ = 0;
};

}

std::expected<std::unique_ptr<notification_backend>, std::string> connect_notifications(const notification_connection_options& options) {
    if (!valid_app_id(options.app_id) || options.app_id.size() > 128) {
        return std::unexpected("Windows notifications require a valid app_id of at most 128 characters");
    }

    const auto id = activator_id(options.app_id);

    if (!id) {
        return std::unexpected("Can't derive the Windows toast activator ID");
    }

    auto notifications = std::make_unique<win32_notifications>(*id);
    const std::wstring app(options.app_id.begin(), options.app_id.end());

    if (auto started = notifications->start(app); !started) {
        return std::unexpected(std::move(started).error());
    }

    return notifications;
}

std::expected<std::unique_ptr<app_action_backend>, std::string> serve_app_actions(const std::string& app_id, const std::string&) {
    if (!valid_app_id(app_id) || app_id.size() > 128) {
        return std::unexpected("Windows app actions require a valid app_id of at most 128 characters");
    }

    const auto id = activator_id(app_id);

    if (!id) {
        return std::unexpected("Can't derive the Windows toast activator ID");
    }

    auto actions = std::make_unique<win32_app_actions>(*id, std::wstring(app_id.begin(), app_id.end()));

    if (const HRESULT status = actions->start(*id); FAILED(status)) {
        return std::unexpected(error_message(status));
    }

    return actions;
}

}
