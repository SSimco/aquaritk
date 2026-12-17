module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>

module aqr.platform;

import std;
import :standard_paths;

namespace aqr::detail {

namespace {

std::filesystem::path known_folder(REFKNOWNFOLDERID folder) {
    wchar_t* value = nullptr;
    const HRESULT status = SHGetKnownFolderPath(folder, KF_FLAG_DONT_VERIFY, nullptr, &value);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(value, CoTaskMemFree);
    return SUCCEEDED(status) && path ? std::filesystem::path(path.get()) : std::filesystem::path();
}

std::filesystem::path local_app_directory(std::string_view app_id, std::string_view subdirectory = {}) {
    auto path = app_directory(known_folder(FOLDERID_LocalAppData), app_id);

    if (!path.empty() && !subdirectory.empty()) {
        path /= subdirectory;
    }

    return path;
}

}

std::filesystem::path native_writable_location(standard_location location, std::string_view app_id) {
    switch (location) {
    case standard_location::data:
        return app_directory(known_folder(FOLDERID_RoamingAppData), app_id);
    case standard_location::config:
        return local_app_directory(app_id);
    case standard_location::cache:
        return local_app_directory(app_id, "cache");
    case standard_location::state:
        return local_app_directory(app_id, "State");
    case standard_location::home:
        return known_folder(FOLDERID_Profile);
    case standard_location::desktop:
        return known_folder(FOLDERID_Desktop);
    case standard_location::documents:
        return known_folder(FOLDERID_Documents);
    case standard_location::downloads:
        return known_folder(FOLDERID_Downloads);
    case standard_location::music:
        return known_folder(FOLDERID_Music);
    case standard_location::pictures:
        return known_folder(FOLDERID_Pictures);
    case standard_location::videos:
        return known_folder(FOLDERID_Videos);
    case standard_location::runtime:
    case standard_location::temporary:
        return {};
    }

    return {};
}

std::vector<std::filesystem::path> native_system_locations(standard_location location) {
    if (location == standard_location::data || location == standard_location::config) {
        return {known_folder(FOLDERID_ProgramData)};
    }

    return {};
}

std::filesystem::path process_executable_path() {
    std::wstring path(MAX_PATH, L'\0');

    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));

        if (length == 0) {
            return {};
        }

        if (length < path.size()) {
            path.resize(length);
            return std::filesystem::path(std::move(path));
        }

        path.resize(path.size() * 2);
    }
}

}
